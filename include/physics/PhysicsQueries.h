#pragma once

#include "core/math/AABB.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "physics/CollisionLayer.h"
#include "physics/CollisionShapes.h"
#include "physics/ContactSolver.h"
#include "physics/ConvexHull.h"
#include "physics/DynamicBVH.h"
#include "physics/PhysicsBody.h"

#include <cstdint>
#include <type_traits>

namespace physics
{

// ============================================================================
// Spatial Query Constants & Flags (F4-05a)
// ============================================================================

inline constexpr float kDefaultQueryMaxDistance = 10000.0f;
inline constexpr uint32_t kDefaultConvexCastMaxIterations = 64u;
inline constexpr float kDefaultConvexCastTolerance = 1.0e-4f;

// Hit result status flags stored in SRaycastHit::m_uFlags and SSweepHit::m_uFlags.
inline constexpr uint32_t kQueryHitFlagNone           = 0u;
inline constexpr uint32_t kQueryHitFlagInitialOverlap = 1u << 0u;
inline constexpr uint32_t kQueryHitFlagTrigger        = 1u << 1u;

// ============================================================================
// Query Filter
// ============================================================================

// Filtering parameters shared by world-level raycasts and capsule sweeps.
// - m_uLayerMask: one-way layer mask tested against each body's m_uCategoryBits.
// - m_hIgnoreBody: optional generational handle excluded from results (e.g. self-body).
// - m_bHitTriggers: when false (default), bodies carrying EBodyFlags::IsTrigger are skipped.
// - m_bHitInitialOverlap: when true (default), shapes already containing the ray origin or
//   overlapping the starting capsule at t == 0 report a hit at m_fDistance == 0 with
//   kQueryHitFlagInitialOverlap set; when false, initially overlapping shapes are ignored.
struct SQueryFilter
{
  CollisionMask m_uLayerMask = kCollisionMaskAll;
  PhysicsBodyHandle m_hIgnoreBody = PhysicsBodyHandle::Invalid();
  bool m_bHitTriggers = false;
  bool m_bHitInitialOverlap = true;
  uint8_t m_auReserved[2] = {};

  constexpr SQueryFilter() noexcept = default;

  constexpr SQueryFilter(
      CollisionMask _uLayerMask,
      PhysicsBodyHandle _hIgnoreBody = PhysicsBodyHandle::Invalid(),
      bool _bHitTriggers = false,
      bool _bHitInitialOverlap = true) noexcept
    : m_uLayerMask(_uLayerMask)
    , m_hIgnoreBody(_hIgnoreBody)
    , m_bHitTriggers(_bHitTriggers)
    , m_bHitInitialOverlap(_bHitInitialOverlap)
    , m_auReserved{}
  {
  }

  [[nodiscard]] static constexpr SQueryFilter Default() noexcept
  {
    return SQueryFilter{};
  }

  [[nodiscard]] static constexpr SQueryFilter All() noexcept
  {
    return SQueryFilter(kCollisionMaskAll, PhysicsBodyHandle::Invalid(), true, true);
  }

  [[nodiscard]] static constexpr SQueryFilter FromLayer(
      ECollisionLayer _eLayer,
      PhysicsBodyHandle _hIgnoreBody = PhysicsBodyHandle::Invalid(),
      bool _bHitTriggers = false,
      bool _bHitInitialOverlap = true) noexcept
  {
    return SQueryFilter(
        ToMask(_eLayer),
        _hIgnoreBody,
        _bHitTriggers,
        _bHitInitialOverlap);
  }

  [[nodiscard]] constexpr bool MatchesBody(
      PhysicsBodyHandle _hBody,
      const CollisionFilter& _oBodyFilter,
      uint32_t _uBodyFlags) const noexcept
  {
    if ((_uBodyFlags & ToBodyFlags(EBodyFlags::Enabled)) == 0u)
    {
      return false;
    }

    if (m_hIgnoreBody.IsValid() && _hBody == m_hIgnoreBody)
    {
      return false;
    }

    if (!m_bHitTriggers && (_uBodyFlags & ToBodyFlags(EBodyFlags::IsTrigger)) != 0u)
    {
      return false;
    }

    return _oBodyFilter.MatchesMask(m_uLayerMask);
  }
};

using QueryFilter = SQueryFilter;

static_assert(sizeof(SQueryFilter) == 12, "SQueryFilter must be 12 bytes.");
static_assert(alignof(SQueryFilter) == 4, "SQueryFilter alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<SQueryFilter>,
              "SQueryFilter must be trivially copyable.");
static_assert(std::is_standard_layout_v<SQueryFilter>,
              "SQueryFilter must have standard layout.");

// ============================================================================
// Query Input Descriptors
// ============================================================================

// World-space ray query descriptor (Right-Handed Y-Up, 32 bytes, 16-byte aligned).
// - m_v3Direction should be unit length; query functions normalize finite non-zero directions
//   internally so m_fMaxDistance is always measured in world-space meters.
// - Rays with non-finite components, zero-length direction, or negative m_fMaxDistance fail
//   IsValid() and cleanly report no hit without NaNs.
struct alignas(16) SRay
{
  core::math::Vec3 m_v3Origin = core::math::Vec3::Zero();
  float m_fMaxDistance = kDefaultQueryMaxDistance;
  core::math::Vec3 m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
  float m_fReserved = 0.0f;

  constexpr SRay() noexcept = default;

  constexpr SRay(
      const core::math::Vec3& _v3Origin,
      const core::math::Vec3& _v3Direction,
      float _fMaxDistance = kDefaultQueryMaxDistance) noexcept
    : m_v3Origin(_v3Origin)
    , m_fMaxDistance(_fMaxDistance)
    , m_v3Direction(_v3Direction)
    , m_fReserved(0.0f)
  {
  }

  // Builds a ray from _v3Start to _v3End with unit direction and exact segment length.
  // If _v3Start == _v3End, produces a zero-distance ray with default forward direction.
  [[nodiscard]] static SRay FromSegment(
      const core::math::Vec3& _v3Start,
      const core::math::Vec3& _v3End) noexcept;

  // Evaluates m_v3Origin + m_v3Direction * _fDistance.
  [[nodiscard]] core::math::Vec3 PointAt(float _fDistance) const noexcept;

  // Returns true iff origin, direction, and maxDistance are finite, m_fMaxDistance >= 0.0f,
  // and m_v3Direction has non-zero length (> kDegenerateAxisEpsilon).
  [[nodiscard]] bool IsValid() const noexcept;
};

using Ray = SRay;

static_assert(sizeof(SRay) == 32, "SRay must be 32 bytes.");
static_assert(alignof(SRay) == 16, "SRay must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SRay>, "SRay must be trivially copyable.");
static_assert(std::is_standard_layout_v<SRay>, "SRay must have standard layout.");

// World-space capsule sweep (linear cast) descriptor (64 bytes, 1 cache line, 16-byte aligned).
// Sweeps m_oCapsule linearly along unit m_v3Direction up to m_fMaxDistance meters.
// - m_fSkinWidth (>= 0.0f) inflates the capsule radius during the sweep query if desired.
// - Sweeps with m_fMaxDistance == 0.0f perform an instantaneous overlap check at t == 0.
struct alignas(16) SCapsuleSweep
{
  SCapsule m_oCapsule;
  core::math::Vec3 m_v3Direction = core::math::Vec3(0.0f, -1.0f, 0.0f);
  float m_fMaxDistance = 1.0f;
  float m_fSkinWidth = 0.0f;
  uint32_t m_auReserved[3] = {};

  constexpr SCapsuleSweep() noexcept = default;

  constexpr SCapsuleSweep(
      const SCapsule& _oCapsule,
      const core::math::Vec3& _v3Direction,
      float _fMaxDistance,
      float _fSkinWidth = 0.0f) noexcept
    : m_oCapsule(_oCapsule)
    , m_v3Direction(_v3Direction)
    , m_fMaxDistance(_fMaxDistance)
    , m_fSkinWidth(_fSkinWidth)
    , m_auReserved{}
  {
  }

  // Builds a capsule sweep from an arbitrary world-space displacement vector.
  // If _v3Displacement is zero-length, sets m_fMaxDistance = 0.0f and a valid unit direction.
  [[nodiscard]] static SCapsuleSweep FromDisplacement(
      const SCapsule& _oCapsule,
      const core::math::Vec3& _v3Displacement,
      float _fSkinWidth = 0.0f) noexcept;

  // Returns m_oCapsule translated along unit direction by _fDistance meters.
  [[nodiscard]] SCapsule ComputeSweptCapsule(float _fDistance) const noexcept;

  // Computes the center and half-extents of the starting capsule AABB (including m_fSkinWidth)
  // for CDynamicBVH::QuerySweptAABB traversal.
  void ComputeBroadphaseOriginAndExtents(
      core::math::Vec3& _rv3OutOrigin,
      core::math::Vec3& _rv3OutHalfExtents) const noexcept;

  // Returns true iff m_oCapsule is valid, all scalar/vector fields are finite,
  // m_fMaxDistance >= 0.0f, m_fSkinWidth >= 0.0f, and m_v3Direction is non-zero when
  // m_fMaxDistance > 0.0f.
  [[nodiscard]] bool IsValid() const noexcept;
};

using CapsuleSweep = SCapsuleSweep;

static_assert(sizeof(SCapsuleSweep) == 64,
              "SCapsuleSweep must occupy exactly one 64-byte cache line.");
static_assert(alignof(SCapsuleSweep) == 16, "SCapsuleSweep must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SCapsuleSweep>,
              "SCapsuleSweep must be trivially copyable.");
static_assert(std::is_standard_layout_v<SCapsuleSweep>,
              "SCapsuleSweep must have standard layout.");

// ============================================================================
// Query Result Structures (64-byte Cache-Line Friendly, Zero Raw Pointers)
// ============================================================================

// Result of a raycast query against a shape or CPhysicsWorld (64 bytes, 16-byte aligned).
// Invariants when a raycast returns true:
// - m_fDistance is finite and in [0.0f, ray.m_fMaxDistance].
// - m_fFraction is in [0.0f, 1.0f] (m_fDistance / ray.m_fMaxDistance, or 0.0f if maxDist == 0).
// - m_v3Point == ray.m_v3Origin + unitDir * m_fDistance.
// - m_v3Normal is a finite unit vector pointing outward from the struck surface
//   (Dot(m_v3Normal, unitDir) <= 0 for non-overlapping surface hits).
// - When the ray starts inside the shape and m_bHitInitialOverlap is true:
//   m_fDistance == 0.0f, m_fFraction == 0.0f, m_v3Point == ray.m_v3Origin, and
//   IsInitialOverlap() == true.
struct alignas(16) SRaycastHit
{
  core::math::Vec3 m_v3Point = core::math::Vec3::Zero();
  float m_fDistance = 0.0f;

  core::math::Vec3 m_v3Normal = core::math::Vec3::UnitY();
  float m_fFraction = 0.0f;

  PhysicsBodyHandle m_hBody = PhysicsBodyHandle::Invalid();
  ecs::Entity m_hEntity = ecs::Entity::Invalid();
  ProxyId m_iProxyId = kNullProxy;
  CollisionMask m_uLayerBits = kCollisionMaskNone;

  uint32_t m_uFlags = kQueryHitFlagNone;
  uint32_t m_auReserved[3] = {};

  constexpr SRaycastHit() noexcept = default;

  constexpr void Reset() noexcept
  {
    m_v3Point = core::math::Vec3::Zero();
    m_fDistance = 0.0f;
    m_v3Normal = core::math::Vec3::UnitY();
    m_fFraction = 0.0f;
    m_hBody = PhysicsBodyHandle::Invalid();
    m_hEntity = ecs::Entity::Invalid();
    m_iProxyId = kNullProxy;
    m_uLayerBits = kCollisionMaskNone;
    m_uFlags = kQueryHitFlagNone;
    m_auReserved[0] = 0u;
    m_auReserved[1] = 0u;
    m_auReserved[2] = 0u;
  }

  [[nodiscard]] constexpr bool IsInitialOverlap() const noexcept
  {
    return (m_uFlags & kQueryHitFlagInitialOverlap) != 0u;
  }

  [[nodiscard]] constexpr bool IsTrigger() const noexcept
  {
    return (m_uFlags & kQueryHitFlagTrigger) != 0u;
  }
};

using RaycastHit = SRaycastHit;

static_assert(sizeof(SRaycastHit) == 64,
              "SRaycastHit must occupy exactly one 64-byte cache line.");
static_assert(alignof(SRaycastHit) == 16, "SRaycastHit must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SRaycastHit>,
              "SRaycastHit must be trivially copyable.");
static_assert(std::is_standard_layout_v<SRaycastHit>,
              "SRaycastHit must have standard layout.");

// Result of a capsule sweep (or convex cast) query against a shape or CPhysicsWorld
// (64 bytes, 16-byte aligned).
// Invariants when a sweep returns true:
// - m_fDistance is finite and in [0.0f, sweep.m_fMaxDistance].
// - m_fFraction is in [0.0f, 1.0f] (time of impact t = m_fDistance / sweep.m_fMaxDistance).
// - m_v3Point is the world-space contact point on the struck surface at time of impact.
// - m_v3Normal is a finite unit surface normal pointing from the struck surface TOWARDS the
//   sweeping capsule (so Dot(m_v3Normal, unitSweepDir) <= 0 on time-of-impact hits, and
//   translating the capsule by +m_v3Normal * m_fPenetrationDepth resolves initial overlaps).
// - m_fPenetrationDepth is 0.0f for regular time-of-impact hits and >= 0.0f when
//   IsInitialOverlap() is true.
struct alignas(16) SSweepHit
{
  core::math::Vec3 m_v3Point = core::math::Vec3::Zero();
  float m_fDistance = 0.0f;

  core::math::Vec3 m_v3Normal = core::math::Vec3::UnitY();
  float m_fFraction = 0.0f;

  float m_fPenetrationDepth = 0.0f;
  PhysicsBodyHandle m_hBody = PhysicsBodyHandle::Invalid();
  ecs::Entity m_hEntity = ecs::Entity::Invalid();
  ProxyId m_iProxyId = kNullProxy;

  CollisionMask m_uLayerBits = kCollisionMaskNone;
  uint32_t m_uFlags = kQueryHitFlagNone;
  uint32_t m_auReserved[2] = {};

  constexpr SSweepHit() noexcept = default;

  constexpr void Reset() noexcept
  {
    m_v3Point = core::math::Vec3::Zero();
    m_fDistance = 0.0f;
    m_v3Normal = core::math::Vec3::UnitY();
    m_fFraction = 0.0f;
    m_fPenetrationDepth = 0.0f;
    m_hBody = PhysicsBodyHandle::Invalid();
    m_hEntity = ecs::Entity::Invalid();
    m_iProxyId = kNullProxy;
    m_uLayerBits = kCollisionMaskNone;
    m_uFlags = kQueryHitFlagNone;
    m_auReserved[0] = 0u;
    m_auReserved[1] = 0u;
  }

  [[nodiscard]] constexpr bool IsInitialOverlap() const noexcept
  {
    return (m_uFlags & kQueryHitFlagInitialOverlap) != 0u;
  }

  [[nodiscard]] constexpr bool IsTrigger() const noexcept
  {
    return (m_uFlags & kQueryHitFlagTrigger) != 0u;
  }

  // Returns the sweeping capsule translated to its impact pose (_v3UnitDirection * m_fDistance).
  [[nodiscard]] SCapsule ComputeSweptCapsule(
      const SCapsule& _oStartCapsule,
      const core::math::Vec3& _v3UnitDirection) const noexcept;
};

using SweepHit = SSweepHit;
using CapsuleSweepHit = SSweepHit;

static_assert(sizeof(SSweepHit) == 64,
              "SSweepHit must occupy exactly one 64-byte cache line.");
static_assert(alignof(SSweepHit) == 16, "SSweepHit must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSweepHit>,
              "SSweepHit must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSweepHit>,
              "SSweepHit must have standard layout.");

// ============================================================================
// Non-Virtual, Allocation-Free Query Callbacks
// ============================================================================

// Return true to continue visiting further hits; return false to stop traversal early.
using RaycastHitCallbackFn = bool (*)(const SRaycastHit& _oHit, void* _pUserContext) noexcept;
using SweepHitCallbackFn = bool (*)(const SSweepHit& _oHit, void* _pUserContext) noexcept;

// ============================================================================
// Standalone Narrowphase Raycast Tests (Zero Heap Allocations, Thread-Safe)
// ============================================================================
//
// All Raycast* functions clear _roOutHit on entry and leave m_hBody/m_hEntity/m_iProxyId
// as invalid sentinels (populated by CPhysicsWorld during world-level queries).

[[nodiscard]] bool RaycastSphere(
    const SRay& _oRay,
    const SSphere& _oSphere,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool RaycastAABB(
    const SRay& _oRay,
    const SAABB& _oBox,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool RaycastOrientedBox(
    const SRay& _oRay,
    const SOrientedBox& _oBox,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool RaycastCapsule(
    const SRay& _oRay,
    const SCapsule& _oCapsule,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool RaycastConvexHull(
    const SRay& _oRay,
    const STransformedConvexHull& _oHull,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

// Dispatches a raycast against any SBodyShape placed at (_v3BodyPosition, _qBodyRotation),
// applying SBodyShape::m_v3LocalOffset in body-local space.
[[nodiscard]] bool RaycastBodyShape(
    const SRay& _oRay,
    const SBodyShape& _oShape,
    const core::math::Vec3& _v3BodyPosition,
    const core::math::Quat& _qBodyRotation,
    const SConvexHull* _pConvexHull,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

// ============================================================================
// Standalone Narrowphase Capsule Sweep & Convex Cast Tests (Zero Heap Allocations)
// ============================================================================
//
// All SweepCapsule* functions clear _roOutHit on entry and guarantee:
// - m_v3Normal is unit length pointing from the struck surface towards the sweeping capsule.
// - On initial overlap (t == 0), if _bHitInitialOverlap is true, returns true with
//   m_fDistance == 0.0f, kQueryHitFlagInitialOverlap set, and m_fPenetrationDepth >= 0.0f.

// General GJK-Raycast (van den Bergen conservative advancement) sweeping convex support
// _oMovingA along _v3DisplacementA against stationary convex support _oStaticB.
// Falls back to GJK+EPA when _oMovingA and _oStaticB already overlap at t == 0.
[[nodiscard]] bool ConvexCastGJK(
    const SConvexSupportProxy& _oMovingA,
    const core::math::Vec3& _v3DisplacementA,
    const SConvexSupportProxy& _oStaticB,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap = true,
    uint32_t _uMaxIterations = kDefaultConvexCastMaxIterations) noexcept;

[[nodiscard]] bool SweepCapsuleSphere(
    const SCapsuleSweep& _oSweep,
    const SSphere& _oSphere,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool SweepCapsuleAABB(
    const SCapsuleSweep& _oSweep,
    const SAABB& _oBox,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool SweepCapsuleOrientedBox(
    const SCapsuleSweep& _oSweep,
    const SOrientedBox& _oBox,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool SweepCapsuleCapsule(
    const SCapsuleSweep& _oSweep,
    const SCapsule& _oTargetCapsule,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

[[nodiscard]] bool SweepCapsuleConvexHull(
    const SCapsuleSweep& _oSweep,
    const STransformedConvexHull& _oHull,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

// Dispatches a capsule sweep against any SBodyShape placed at (_v3BodyPosition, _qBodyRotation),
// applying SBodyShape::m_v3LocalOffset in body-local space.
[[nodiscard]] bool SweepCapsuleBodyShape(
    const SCapsuleSweep& _oSweep,
    const SBodyShape& _oShape,
    const core::math::Vec3& _v3BodyPosition,
    const core::math::Quat& _qBodyRotation,
    const SConvexHull* _pConvexHull,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap = true) noexcept;

} // namespace physics
