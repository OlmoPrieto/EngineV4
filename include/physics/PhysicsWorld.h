#pragma once

#include "core/math/AABB.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "physics/CollisionLayer.h"
#include "physics/ContactSolver.h"
#include "physics/ConvexHull.h"
#include "physics/DynamicBVH.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsQueries.h"
#include "physics/RigidBodyPool.h"

#include <cstdint>
#if __cplusplus >= 202002L
#include <span>
#endif
#include <type_traits>
#include <vector>

namespace core::jobs
{
class CJobSystem;
} // namespace core::jobs

namespace ecs
{
class CRegistry;
} // namespace ecs

namespace physics
{

// Configuration for CPhysicsWorld fixed-timestep simulation, broadphase, and solver parameters.
struct SPhysicsWorldConfig
{
  // World-space gravity vector (Right-Handed Y-Up, m/s^2).
  core::math::Vec3 m_v3Gravity = core::math::Vec3(0.0f, kDefaultGravityY, 0.0f);

  // Fixed simulation substep duration in seconds (default: 1/60s).
  float m_fFixedTimeStep = kDefaultFixedTimeStep;

  // Upper clamp on incoming frame delta time to prevent spiral-of-death on frame hitches.
  float m_fMaxFrameDeltaTime = 0.25f;

  // Maximum number of fixed substeps executed within a single Step() call.
  uint32_t m_uMaxSubSteps = 4u;

  // Initial pool reservations to eliminate heap allocations during hot simulation loops.
  uint32_t m_uInitialBodyCapacity = 256u;
  uint32_t m_uInitialConvexHullCapacity = 32u;

  // Broadphase Dynamic BVH configuration (fat AABB margin & predictive displacement).
  BVHConfig m_oBVHConfig = BVHConfig{};

  // Sequential impulse solver parameters (consumed in F4-04b).
  uint32_t m_uVelocitySolverIterations = 8u;
  uint32_t m_uPositionSolverIterations = 3u;
  float m_fBaumgarteBeta = 0.2f;
  float m_fPenetrationSlop = 0.005f;
  float m_fRestitutionVelocityThreshold = kDefaultRestitutionVelocityThreshold;
  float m_fMaxDepenetrationVelocity = kDefaultMaxDepenetrationVelocity;
  float m_fPositionSteeringFactor = kDefaultPositionSteeringFactor;
  float m_fMaxPositionCorrection = kDefaultMaxPositionCorrection;
  float m_fWarmStartFactor = kDefaultWarmStartFactor;
  bool m_bEnableWarmStarting = true;
};

using PhysicsWorldConfig = SPhysicsWorldConfig;

// Telemetry snapshot populated after each Step() or StepFixed() invocation.
struct SPhysicsStepStats
{
  uint32_t m_uSubStepsExecuted = 0u;
  uint32_t m_uActiveBodyCount = 0u;
  uint32_t m_uDynamicBodyCount = 0u;
  uint32_t m_uBroadphasePairCount = 0u;
  uint32_t m_uContactManifoldCount = 0u;
  uint32_t m_uContactPointCount = 0u;
  uint32_t m_uWarmStartedPointCount = 0u;
  float m_fMaxPenetration = 0.0f;
  float m_fInterpolationAlpha = 0.0f;
};

using PhysicsStepStats = SPhysicsStepStats;

// Headless-first, DOD rigid body simulation world.
//
// Responsibilities (F4-04a):
// - Owns the SoA CRigidBodyPool, shared SConvexHull pool, and CDynamicBVH broadphase.
// - Manages rigid body lifetimes via 32-bit generational PhysicsBodyHandle (zero raw pointers).
// - Runs deterministic fixed-timestep (1/60s) accumulation, gravity, force/torque integration,
//   damping, semi-implicit Euler pose integration, and incremental BVH proxy updates.
// - Synchronizes poses bidirectionally with ecs::CRegistry (scene::Transform + scene::RigidBody).
// - Completely decoupled from rendering backends (Vulkan/Metal/raylib).
//
// Extension points prepared for subsequent tasks:
// - F4-04b: Narrowphase + sequential impulse solver consuming m_vctBroadphasePairs & CRigidBodyPool.
// - F4-05a: Raycast & capsule sweep queries against GetBroadphase() + ResolveProxyBody().
class CPhysicsWorld
{
public:
  static constexpr uint32_t kDefaultParallelRayBatchSize = 32u;

  explicit CPhysicsWorld(const SPhysicsWorldConfig& _oConfig = SPhysicsWorldConfig{});
  ~CPhysicsWorld() noexcept = default;

  CPhysicsWorld(const CPhysicsWorld&) = delete;
  CPhysicsWorld& operator=(const CPhysicsWorld&) = delete;

  CPhysicsWorld(CPhysicsWorld&&) noexcept = default;
  CPhysicsWorld& operator=(CPhysicsWorld&&) noexcept = default;

  // Preallocates body SoA storage, BVH node pool, broadphase pair scratch, and convex hull pool.
  void Reserve(uint32_t _uBodyCapacity, uint32_t _uConvexHullCapacity = 32u);

  // Destroys all bodies and resets broadphase/accumulator while retaining allocated capacities.
  void Clear() noexcept;

  // --- World Configuration ---

  void SetConfig(const SPhysicsWorldConfig& _oConfig) noexcept;
  [[nodiscard]] const SPhysicsWorldConfig& GetConfig() const noexcept;

  void SetGravity(const core::math::Vec3& _v3Gravity) noexcept;
  [[nodiscard]] const core::math::Vec3& GetGravity() const noexcept;

  void SetFixedTimeStep(float _fFixedTimeStep) noexcept;
  [[nodiscard]] float GetFixedTimeStep() const noexcept;

  // --- Shared Convex Hull Pool ---

  // Registers a copy of a valid SConvexHull and returns its pool index for SBodyShape::MakeConvexHull.
  // Returns kInvalidConvexHullIndex if _oHull is invalid or the 16-bit index table is full.
  [[nodiscard]] uint16_t RegisterConvexHull(const SConvexHull& _oHull);
  [[nodiscard]] const SConvexHull* GetConvexHull(uint16_t _uIndex) const noexcept;
  [[nodiscard]] uint32_t GetConvexHullCount() const noexcept;

  // --- Rigid Body Lifecycle (Generational Handles) ---

  // Creates a rigid body in the SoA pool and inserts its broadphase proxy (if Enabled).
  // Returns PhysicsBodyHandle::Invalid() if the descriptor/shape is invalid or pool is full.
  [[nodiscard]] PhysicsBodyHandle CreateBody(const SPhysicsBodyDesc& _oDesc);

  // Removes the body from the broadphase and frees its SoA slot (advancing generation).
  // Returns false if _hBody is invalid or stale.
  bool DestroyBody(PhysicsBodyHandle _hBody) noexcept;

  [[nodiscard]] bool IsValidBody(PhysicsBodyHandle _hBody) const noexcept;
  [[nodiscard]] uint32_t GetBodyCount() const noexcept;

  // --- Per-Body State Accessors & Mutators (O(1), safe on stale handles) ---

  bool SetPosition(PhysicsBodyHandle _hBody, const core::math::Vec3& _v3Position) noexcept;
  [[nodiscard]] bool GetPosition(
      PhysicsBodyHandle _hBody,
      core::math::Vec3& _rv3OutPosition) const noexcept;

  bool SetRotation(PhysicsBodyHandle _hBody, const core::math::Quat& _qRotation) noexcept;
  [[nodiscard]] bool GetRotation(
      PhysicsBodyHandle _hBody,
      core::math::Quat& _rqOutRotation) const noexcept;

  // Teleports a body to (_v3Position, _qRotation), resetting prev pose so interpolation and
  // broadphase predictive displacement do not streak across the teleport.
  bool SetPose(
      PhysicsBodyHandle _hBody,
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation) noexcept;

  // Computes linearly/slerp-interpolated pose between previous and current fixed step using _fAlpha in [0, 1].
  [[nodiscard]] bool GetInterpolatedPose(
      PhysicsBodyHandle _hBody,
      float _fAlpha,
      core::math::Vec3& _rv3OutPosition,
      core::math::Quat& _rqOutRotation) const noexcept;

  bool SetLinearVelocity(PhysicsBodyHandle _hBody, const core::math::Vec3& _v3Velocity) noexcept;
  [[nodiscard]] bool GetLinearVelocity(
      PhysicsBodyHandle _hBody,
      core::math::Vec3& _rv3OutVelocity) const noexcept;

  bool SetAngularVelocity(
      PhysicsBodyHandle _hBody,
      const core::math::Vec3& _v3AngularVelocity) noexcept;
  [[nodiscard]] bool GetAngularVelocity(
      PhysicsBodyHandle _hBody,
      core::math::Vec3& _rv3OutAngularVelocity) const noexcept;

  bool ApplyForce(PhysicsBodyHandle _hBody, const core::math::Vec3& _v3Force) noexcept;
  bool ApplyTorque(PhysicsBodyHandle _hBody, const core::math::Vec3& _v3Torque) noexcept;
  bool ApplyImpulse(PhysicsBodyHandle _hBody, const core::math::Vec3& _v3Impulse) noexcept;
  bool ApplyAngularImpulse(
      PhysicsBodyHandle _hBody,
      const core::math::Vec3& _v3AngularImpulse) noexcept;
  bool ClearForces(PhysicsBodyHandle _hBody) noexcept;

  // Updates collision layer/mask in both CRigidBodyPool and CDynamicBVH.
  bool SetCollisionFilter(PhysicsBodyHandle _hBody, const CollisionFilter& _oFilter) noexcept;
  [[nodiscard]] bool GetCollisionFilter(
      PhysicsBodyHandle _hBody,
      CollisionFilter& _roOutFilter) const noexcept;

  bool SetBodyType(PhysicsBodyHandle _hBody, EBodyType _eType, float _fMass = 1.0f) noexcept;
  [[nodiscard]] bool GetBodyType(PhysicsBodyHandle _hBody, EBodyType& _reOutType) const noexcept;

  bool SetBodyEnabled(PhysicsBodyHandle _hBody, bool _bEnabled) noexcept;
  [[nodiscard]] bool IsBodyEnabled(PhysicsBodyHandle _hBody) const noexcept;

  bool SetGravityScale(PhysicsBodyHandle _hBody, float _fGravityScale) noexcept;
  [[nodiscard]] bool GetGravityScale(
      PhysicsBodyHandle _hBody,
      float& _rfOutGravityScale) const noexcept;

  bool SetMaterial(PhysicsBodyHandle _hBody, const SPhysicsMaterial& _oMaterial) noexcept;
  [[nodiscard]] bool GetMaterial(
      PhysicsBodyHandle _hBody,
      SPhysicsMaterial& _roOutMaterial) const noexcept;

  bool SetShape(PhysicsBodyHandle _hBody, const SBodyShape& _oShape, float _fMass = 1.0f) noexcept;
  [[nodiscard]] bool GetShape(PhysicsBodyHandle _hBody, SBodyShape& _roOutShape) const noexcept;

  bool SetUserEntity(PhysicsBodyHandle _hBody, ecs::Entity _hEntity) noexcept;
  [[nodiscard]] ecs::Entity GetUserEntity(PhysicsBodyHandle _hBody) const noexcept;

  [[nodiscard]] bool GetBodyWorldBounds(
      PhysicsBodyHandle _hBody,
      core::math::AABB& _roOutBounds) const noexcept;

  // --- Fixed-Timestep Simulation (1/60s) ---

  // Accumulates clamped _fFrameDeltaTime and executes up to m_uMaxSubSteps fixed substeps.
  // Returns the number of fixed substeps executed during this call.
  uint32_t Step(float _fFrameDeltaTime);

  // Executes a single deterministic fixed simulation substep of duration _fFixedDt (> 0):
  // 1. Snapshots previous poses for interpolation & predictive BVH displacement.
  // 2. Integrates gravity, accumulated forces/torques, damping, and rotation locks into velocities;
  //    clears per-step force & torque accumulators.
  // 3. Gathers broadphase overlap pairs from CDynamicBVH, wakes sleeping dynamic bodies touched by
  //    active moving bodies, and generates canonical narrowphase SBodyContactManifolds sorted by
  //    m_uPairKey (skipping IsTrigger bodies and pairs with zero total inverse mass).
  // 4. Builds contact constraints, warm-starts cached impulses, and solves sequential impulses
  //    (restitution, 2-axis Coulomb friction, Baumgarte velocity bias) via CContactSolver.
  // 5. Integrates constrained velocities into positions & normalized quaternions (semi-implicit Euler).
  // 6. Runs post-integration NGS position stabilization for residual penetration > m_fPenetrationSlop.
  // 7. Incrementally updates moved body proxies in CDynamicBVH.
  void StepFixed(float _fFixedDt);

  void ResetAccumulator() noexcept;
  [[nodiscard]] float GetAccumulator() const noexcept;
  [[nodiscard]] float GetInterpolationAlpha() const noexcept;
  [[nodiscard]] uint64_t GetTotalFixedSteps() const noexcept;
  [[nodiscard]] const SPhysicsStepStats& GetLastStepStats() const noexcept;

  // --- Bidirectional ECS Synchronization (CPhysicsWorld <-> ecs::CRegistry) ---

  // Copies poses from ECS scene::Transform -> CPhysicsWorld for entities carrying scene::RigidBody
  // with m_bSyncFromTransform == true (e.g. Kinematic bodies or editor-moved transforms).
  void SyncFromECS(ecs::CRegistry& _rRegistry) noexcept;

  // Writes simulated poses from CPhysicsWorld -> ECS scene::Transform for entities carrying
  // scene::RigidBody with m_bSyncToTransform == true (e.g. Dynamic bodies), preserving local scale
  // and marking Transform dirty flags for CTransformHierarchy.
  // Simulated dynamic rigid bodies are expected to be root transforms (!HasParent()).
  void SyncToECS(ecs::CRegistry& _rRegistry, bool _bUseInterpolation = false) noexcept;

  // Convenience frame update: SyncFromECS -> Step(_fFrameDeltaTime) -> SyncToECS.
  uint32_t Update(
      ecs::CRegistry& _rRegistry,
      float _fFrameDeltaTime,
      bool _bUseInterpolation = false);

  // --- Spatial Queries (const, thread-safe for concurrent reads, F4-05a) ---
  //
  // All world queries traverse CDynamicBVH using conservative subtree layer-mask pruning
  // (CollisionFilter::Union), narrowphase-test each candidate body's SBodyShape (Sphere,
  // Box/OBB, Capsule, ConvexHull), and respect SQueryFilter (m_uLayerMask, m_hIgnoreBody,
  // m_bHitTriggers, m_bHitInitialOverlap).
  // Closest-hit, Any-hit, Raw, Template-callback, and std::span overloads perform ZERO
  // heap allocations in the hot path.

  // Casts _oRay against the world and writes the closest hit to _roOutHit.
  // Dynamically shrinks BVH traversal distance as closer hits are found.
  [[nodiscard]] bool Raycast(
      const SRay& _oRay,
      SRaycastHit& _roOutHit,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  // Returns true as soon as any matching body intersects _oRay (early-out traversal).
  [[nodiscard]] bool RaycastAny(
      const SRay& _oRay,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  // Visits all matching ray hits via a non-virtual noexcept callback (no heap allocations).
  // Returns the number of hits reported before traversal finished or stopped early.
  uint32_t RaycastAllRaw(
      const SRay& _oRay,
      RaycastHitCallbackFn _pfncCallback,
      void* _pUserContext,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  template <
      typename TCallback,
      std::enable_if_t<std::is_invocable_v<TCallback&, const SRaycastHit&>, int> = 0>
  uint32_t RaycastAll(
      const SRay& _oRay,
      TCallback&& _fnCallback,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  // Allocation-free fixed-capacity hit collection into [_pOutHits, _pOutHits + _uMaxHits)
  // (sorted ascending by m_fDistance when _bSortByDistance is true). Returns the number of
  // hits written (<= _uMaxHits).
  uint32_t RaycastAll(
      const SRay& _oRay,
      SRaycastHit* _pOutHits,
      uint32_t _uMaxHits,
      const SQueryFilter& _oFilter = SQueryFilter{},
      bool _bSortByDistance = true) const noexcept;

#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
  uint32_t RaycastAll(
      const SRay& _oRay,
      std::span<SRaycastHit> _spnOutHits,
      const SQueryFilter& _oFilter = SQueryFilter{},
      bool _bSortByDistance = true) const noexcept
  {
    return RaycastAll(
        _oRay,
        _spnOutHits.data(),
        static_cast<uint32_t>(_spnOutHits.size()),
        _oFilter,
        _bSortByDistance);
  }
#endif

  // Clears _vctOutHits (preserving capacity) and appends all matching hits (optionally
  // sorted ascending by m_fDistance).
  void RaycastAll(
      const SRay& _oRay,
      std::vector<SRaycastHit>& _vctOutHits,
      const SQueryFilter& _oFilter = SQueryFilter{},
      bool _bSortByDistance = true) const;

  // Sequential batch closest-hit world raycasts for _uCount rays into _pOutHits[0.._uCount).
  // On miss, _pOutHits[i] is reset (m_hBody.IsValid() == false). If _pOutHitFlags is non-null,
  // writes 1 on hit and 0 on miss. Returns total number of hits. Zero heap allocations.
  uint32_t RaycastBatch(
      const SRay* _pRays,
      SRaycastHit* _pOutHits,
      uint32_t _uCount,
      const SQueryFilter& _oFilter = SQueryFilter{},
      uint8_t* _pOutHitFlags = nullptr) const noexcept;

  // Parallel batch closest-hit world raycasts dispatched over _rJobSystem::ParallelFor.
  // Produces 100% bit-identical results to the sequential RaycastBatch overload.
  // Zero heap allocations; thread-safe as long as CPhysicsWorld is not mutated concurrently.
  uint32_t RaycastBatch(
      const SRay* _pRays,
      SRaycastHit* _pOutHits,
      uint32_t _uCount,
      core::jobs::CJobSystem& _rJobSystem,
      const SQueryFilter& _oFilter = SQueryFilter{},
      uint8_t* _pOutHitFlags = nullptr,
      uint32_t _uBatchSize = kDefaultParallelRayBatchSize) const noexcept;

#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
  uint32_t RaycastBatch(
      std::span<const SRay> _spnRays,
      std::span<SRaycastHit> _spnOutHits,
      const SQueryFilter& _oFilter = SQueryFilter{},
      std::span<uint8_t> _spnOutHitFlags = {}) const noexcept
  {
    const uint32_t uCount = static_cast<uint32_t>(
        _spnRays.size() < _spnOutHits.size() ? _spnRays.size() : _spnOutHits.size());
    uint8_t* pHitFlags = (_spnOutHitFlags.size() >= uCount) ? _spnOutHitFlags.data() : nullptr;
    return RaycastBatch(_spnRays.data(), _spnOutHits.data(), uCount, _oFilter, pHitFlags);
  }

  uint32_t RaycastBatch(
      std::span<const SRay> _spnRays,
      std::span<SRaycastHit> _spnOutHits,
      core::jobs::CJobSystem& _rJobSystem,
      const SQueryFilter& _oFilter = SQueryFilter{},
      std::span<uint8_t> _spnOutHitFlags = {},
      uint32_t _uBatchSize = kDefaultParallelRayBatchSize) const noexcept
  {
    const uint32_t uCount = static_cast<uint32_t>(
        _spnRays.size() < _spnOutHits.size() ? _spnRays.size() : _spnOutHits.size());
    uint8_t* pHitFlags = (_spnOutHitFlags.size() >= uCount) ? _spnOutHitFlags.data() : nullptr;
    return RaycastBatch(
        _spnRays.data(),
        _spnOutHits.data(),
        uCount,
        _rJobSystem,
        _oFilter,
        pHitFlags,
        _uBatchSize);
  }
#endif

  // Sweeps _oSweep.m_oCapsule linearly through the world and writes the closest time-of-impact
  // hit to _roOutHit. Uses CDynamicBVH::QuerySweptAABB with dynamic distance shrinking.
  [[nodiscard]] bool SweepCapsule(
      const SCapsuleSweep& _oSweep,
      SSweepHit& _roOutHit,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  // Returns true as soon as any matching body intersects _oSweep (early-out traversal).
  [[nodiscard]] bool SweepCapsuleAny(
      const SCapsuleSweep& _oSweep,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  // Visits all matching capsule sweep hits via a non-virtual noexcept callback (no heap allocations).
  // Returns the number of hits reported before traversal finished or stopped early.
  uint32_t SweepCapsuleAllRaw(
      const SCapsuleSweep& _oSweep,
      SweepHitCallbackFn _pfncCallback,
      void* _pUserContext,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  template <
      typename TCallback,
      std::enable_if_t<std::is_invocable_v<TCallback&, const SSweepHit&>, int> = 0>
  uint32_t SweepCapsuleAll(
      const SCapsuleSweep& _oSweep,
      TCallback&& _fnCallback,
      const SQueryFilter& _oFilter = SQueryFilter{}) const noexcept;

  // Allocation-free fixed-capacity sweep hit collection into [_pOutHits, _pOutHits + _uMaxHits)
  // (sorted ascending by m_fDistance when _bSortByDistance is true). Returns the number of
  // hits written (<= _uMaxHits).
  uint32_t SweepCapsuleAll(
      const SCapsuleSweep& _oSweep,
      SSweepHit* _pOutHits,
      uint32_t _uMaxHits,
      const SQueryFilter& _oFilter = SQueryFilter{},
      bool _bSortByDistance = true) const noexcept;

#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
  uint32_t SweepCapsuleAll(
      const SCapsuleSweep& _oSweep,
      std::span<SSweepHit> _spnOutHits,
      const SQueryFilter& _oFilter = SQueryFilter{},
      bool _bSortByDistance = true) const noexcept
  {
    return SweepCapsuleAll(
        _oSweep,
        _spnOutHits.data(),
        static_cast<uint32_t>(_spnOutHits.size()),
        _oFilter,
        _bSortByDistance);
  }
#endif

  // Clears _vctOutHits (preserving capacity) and appends all matching sweep hits (optionally
  // sorted ascending by m_fDistance).
  void SweepCapsuleAll(
      const SCapsuleSweep& _oSweep,
      std::vector<SSweepHit>& _vctOutHits,
      const SQueryFilter& _oFilter = SQueryFilter{},
      bool _bSortByDistance = true) const;

  // --- Internal Subsystem Accessors (for F4-04b Solver, F4-05a Queries, F4-05b Debug) ---

  [[nodiscard]] const CDynamicBVH& GetBroadphase() const noexcept;
  [[nodiscard]] const CRigidBodyPool& GetBodyPool() const noexcept;
  [[nodiscard]] CRigidBodyPool& GetBodyPool() noexcept;
  [[nodiscard]] const std::vector<BVHOverlapPair>& GetBroadphasePairs() const noexcept;
  [[nodiscard]] const std::vector<SBodyContactManifold>& GetContactManifolds() const noexcept;
  [[nodiscard]] const CContactSolver& GetContactSolver() const noexcept;
  [[nodiscard]] SContactSolverConfig BuildSolverConfig() const noexcept;

  // Resolves a BVH leaf ProxyId back to its live PhysicsBodyHandle in O(1).
  // Returns PhysicsBodyHandle::Invalid() if _iProxyId is invalid or stale.
  [[nodiscard]] PhysicsBodyHandle ResolveProxyBody(ProxyId _iProxyId) const noexcept;

private:
  void UpdateBodyProxyByDenseIndex(
      uint32_t _uDenseIndex,
      const core::math::Vec3& _v3Displacement,
      bool _bForceReinsert) noexcept;

  [[nodiscard]] core::math::AABB ComputeBodyBoundsByDenseIndex(
      uint32_t _uDenseIndex) const noexcept;

  void GenerateContactManifolds();

  CRigidBodyPool m_oBodies;
  CDynamicBVH m_oBroadphase;
  CContactSolver m_oContactSolver;
  std::vector<SConvexHull> m_vctConvexHulls;
  std::vector<BVHOverlapPair> m_vctBroadphasePairs;
  std::vector<SBodyContactManifold> m_vctContactManifolds;

  SPhysicsWorldConfig m_oConfig;
  float m_fAccumulator = 0.0f;
  uint64_t m_uTotalFixedSteps = 0ull;
  SPhysicsStepStats m_oLastStepStats;
};

using PhysicsWorld = CPhysicsWorld;

// --- Inline template wrappers forwarding to non-virtual raw query entry points ---

template <
    typename TCallback,
    std::enable_if_t<std::is_invocable_v<TCallback&, const SRaycastHit&>, int>>
inline uint32_t CPhysicsWorld::RaycastAll(
    const SRay& _oRay,
    TCallback&& _fnCallback,
    const SQueryFilter& _oFilter) const noexcept
{
  using CallbackType = std::remove_reference_t<TCallback>;
  return RaycastAllRaw(
      _oRay,
      [](const SRaycastHit& _oHit, void* _pContext) noexcept -> bool
      {
        auto& rFn = *static_cast<CallbackType*>(_pContext);
        if constexpr (std::is_same_v<std::invoke_result_t<CallbackType&, const SRaycastHit&>, bool>)
        {
          return rFn(_oHit);
        }
        else
        {
          rFn(_oHit);
          return true;
        }
      },
      const_cast<void*>(static_cast<const void*>(&_fnCallback)),
      _oFilter);
}

template <
    typename TCallback,
    std::enable_if_t<std::is_invocable_v<TCallback&, const SSweepHit&>, int>>
inline uint32_t CPhysicsWorld::SweepCapsuleAll(
    const SCapsuleSweep& _oSweep,
    TCallback&& _fnCallback,
    const SQueryFilter& _oFilter) const noexcept
{
  using CallbackType = std::remove_reference_t<TCallback>;
  return SweepCapsuleAllRaw(
      _oSweep,
      [](const SSweepHit& _oHit, void* _pContext) noexcept -> bool
      {
        auto& rFn = *static_cast<CallbackType*>(_pContext);
        if constexpr (std::is_same_v<std::invoke_result_t<CallbackType&, const SSweepHit&>, bool>)
        {
          return rFn(_oHit);
        }
        else
        {
          rFn(_oHit);
          return true;
        }
      },
      const_cast<void*>(static_cast<const void*>(&_fnCallback)),
      _oFilter);
}

} // namespace physics
