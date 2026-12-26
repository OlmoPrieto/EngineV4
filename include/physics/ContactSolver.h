#pragma once

#include "core/math/AABB.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"
#include "physics/ContactManifold.h"
#include "physics/ConvexHull.h"
#include "physics/PhysicsBody.h"

#include <cmath>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace physics
{

class CRigidBodyPool;

// ============================================================================
// Sequential Impulse Solver Numerical Constants & Defaults
// ============================================================================

// Sentinel index indicating a body is not registered in the current step's active solver batch.
inline constexpr uint32_t kInvalidSolverBodyIndex = 0xFFFFFFFFu;

// Sentinel contact feature identifier meaning "unmatched / rely on spatial warm-start fallback".
inline constexpr uint32_t kInvalidContactFeatureId = 0xFFFFFFFFu;

// Minimum approaching normal speed |v_n| (m/s) required to apply elastic restitution.
// Contacts with |v_n| <= threshold resolve inelastically (e_eff = 0) to eliminate infinite
// micro-bouncing on resting contacts under gravity (|g| * dt ~= 0.1635 m/s at 60 Hz).
inline constexpr float kDefaultRestitutionVelocityThreshold = 1.0f;

// Upper clamp (m/s) on Baumgarte depenetration velocity bias so deeply overlapping spawned bodies
// separate smoothly without explosive velocity spikes.
inline constexpr float kDefaultMaxDepenetrationVelocity = 5.0f;

// Fraction [0, 1] of residual penetration above slop corrected per post-integration NGS pass.
inline constexpr float kDefaultPositionSteeringFactor = 0.2f;

// Maximum linear correction (meters) applied per contact point in a single NGS position pass.
inline constexpr float kDefaultMaxPositionCorrection = 0.02f;

// Impulse scaling factor [0, 1] applied when warm-starting cached normal/tangent impulses.
inline constexpr float kDefaultWarmStartFactor = 0.9f;

// Squared world-space distance threshold (m^2) for spatial contact-point matching fallback (2 cm).
inline constexpr float kDefaultWarmStartMatchDistanceSq = 0.0004f;

// Minimum Dot(currNormal, cachedNormal) required to reuse a cached manifold across fixed steps.
inline constexpr float kDefaultWarmStartNormalDotThreshold = 0.7f;

// Minimum generalized inverse mass denominator K = J * M^-1 * J^T required to invert effective mass.
inline constexpr float kEffectiveMassEpsilon = 1.0e-10f;

// Relative SAT bias favoring face-normal axes over edge-edge cross-product axes in Box-Box tests
// so resting/stacked boxes stably select 4-point face manifolds instead of 1-point edge contacts.
inline constexpr float kBoxSatFaceAxisRelativeBias = 0.95f;
inline constexpr float kBoxSatFaceAxisAbsoluteBias = 1.0e-3f;

// ============================================================================
// Material Combination & Orthonormal Basis Helpers
// ============================================================================

// Packs two canonicalized generational body handles (A.Raw() < B.Raw()) into a deterministic
// 64-bit pair key. Embedding the 12-bit slot generations prevents warm-start aliasing across
// destroyed/reallocated body slots.
[[nodiscard]] constexpr uint64_t MakeBodyPairKey(
    PhysicsBodyHandle _hBodyA,
    PhysicsBodyHandle _hBodyB) noexcept
{
  return (static_cast<uint64_t>(_hBodyA.Raw()) << 32u) | static_cast<uint64_t>(_hBodyB.Raw());
}

// Geometric-mean Coulomb friction mixing: zero if either surface is frictionless; equals mu when
// both surfaces share mu.
[[nodiscard]] inline float CombineFriction(float _fFrictionA, float _fFrictionB) noexcept
{
  const float fSafeA = (_fFrictionA > 0.0f) ? _fFrictionA : 0.0f;
  const float fSafeB = (_fFrictionB > 0.0f) ? _fFrictionB : 0.0f;
  return std::sqrt(fSafeA * fSafeB);
}

// Max-rule restitution mixing in [0, 1]: a bouncy projectile retains bounce against a default
// inelastic (restitution = 0) static floor while two inelastic boxes stay at 0.
[[nodiscard]] constexpr float CombineRestitution(
    float _fRestitutionA,
    float _fRestitutionB) noexcept
{
  const float fClampedA = core::math::Clamp(_fRestitutionA, 0.0f, 1.0f);
  const float fClampedB = core::math::Clamp(_fRestitutionB, 0.0f, 1.0f);
  return core::math::Max(fClampedA, fClampedB);
}

// Builds a deterministic, singularity-free right-handed orthonormal tangent basis (_rv3OutTangent1,
// _rv3OutTangent2) perpendicular to unit normal _v3UnitNormal (Duff et al., JCGT 2017).
void ComputeContactTangentBasis(
    const core::math::Vec3& _v3UnitNormal,
    core::math::Vec3& _rv3OutTangent1,
    core::math::Vec3& _rv3OutTangent2) noexcept;

// ============================================================================
// World-Space Oriented Box (OBB) & Body-Pair Narrowphase Manifolds
// ============================================================================

// World-space Oriented Bounding Box (Right-Handed Y-Up, 48 bytes, 16-byte aligned).
// Represents EBodyShapeType::Box under arbitrary 3D rigid body rotation.
struct alignas(16) SOrientedBox
{
  core::math::Quat m_qRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3Center = core::math::Vec3::Zero();
  float m_fReserved0 = 0.0f;
  core::math::Vec3 m_v3HalfExtents = core::math::Vec3(0.5f, 0.5f, 0.5f);
  float m_fReserved1 = 0.0f;

  constexpr SOrientedBox() noexcept = default;

  constexpr SOrientedBox(
      const core::math::Vec3& _v3Center,
      const core::math::Vec3& _v3HalfExtents,
      const core::math::Quat& _qRotation = core::math::Quat::Identity()) noexcept
    : m_qRotation(_qRotation)
    , m_v3Center(_v3Center)
    , m_fReserved0(0.0f)
    , m_v3HalfExtents(_v3HalfExtents)
    , m_fReserved1(0.0f)
  {
  }

  // Returns true iff center, rotation (non-zero norm), and strictly positive half-extents are finite.
  [[nodiscard]] bool IsValid() const noexcept;

  // Computes the tight world-space AABB enclosing this rotated box.
  [[nodiscard]] SAABB ComputeBounds() const noexcept;
};

using OrientedBox = SOrientedBox;

static_assert(sizeof(SOrientedBox) == 48, "SOrientedBox must be 48 bytes.");
static_assert(alignof(SOrientedBox) == 16, "SOrientedBox must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SOrientedBox>,
              "SOrientedBox must be trivially copyable.");
static_assert(std::is_standard_layout_v<SOrientedBox>,
              "SOrientedBox must have standard layout.");

// Narrowphase OBB tests adhering strictly to the unified Narrowphase.h Test* contract:
// - Always clears _roOutManifold on entry; returns false if separated or invalid.
// - _roOutManifold.m_v3Normal is unit length pointing A -> B (separating B moves B along +Normal).
// - m_fPenetration >= 0.0f (inclusive tangent touch == 0.0f).
// - TestBoxBox uses 15-axis SAT (with face-axis preference for stacking stability) + Sutherland-Hodgman
//   incident-face clipping + deterministic 4-point contact patch reduction (maximizing support quad
//   area) and deterministic m_uFeatureId tags for warm-starting, falling back to closest segment-segment
//   on genuine edge-edge contacts.
[[nodiscard]] bool TestSphereBox(
    const SSphere& _oSphereA,
    const SOrientedBox& _oBoxB,
    SContactManifold& _roOutManifold) noexcept;

[[nodiscard]] bool TestBoxSphere(
    const SOrientedBox& _oBoxA,
    const SSphere& _oSphereB,
    SContactManifold& _roOutManifold) noexcept;

[[nodiscard]] bool TestCapsuleBox(
    const SCapsule& _oCapsuleA,
    const SOrientedBox& _oBoxB,
    SContactManifold& _roOutManifold) noexcept;

[[nodiscard]] bool TestBoxCapsule(
    const SOrientedBox& _oBoxA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _roOutManifold) noexcept;

[[nodiscard]] bool TestBoxBox(
    const SOrientedBox& _oBoxA,
    const SOrientedBox& _oBoxB,
    SContactManifold& _roOutManifold) noexcept;

// Unified zero-allocation narrowphase manifold generator for any pair of rigid body shapes
// (Sphere, Box/OBB, Capsule, ConvexHull) placed at (_v3PosA, _qRotA) and (_v3PosB, _qRotB),
// respecting SBodyShape::m_v3LocalOffset and generating up to kMaxManifoldPoints (4) clipped
// contact points on Box-Box and coplanar ConvexHull face contacts for stable stacking.
// _pHullA / _pHullB are required only when the corresponding shape has m_eType == ConvexHull.
[[nodiscard]] bool GenerateBodyShapeManifold(
    const SBodyShape& _oShapeA,
    const core::math::Vec3& _v3PosA,
    const core::math::Quat& _qRotA,
    const SConvexHull* _pHullA,
    const SBodyShape& _oShapeB,
    const core::math::Vec3& _v3PosB,
    const core::math::Quat& _qRotB,
    const SConvexHull* _pHullB,
    SContactManifold& _roOutManifold) noexcept;

// ============================================================================
// World-Level Body Contact Manifold & Solver Data Structures (Zero Heap per Step)
// ============================================================================

// Canonical contact manifold linking two live rigid bodies (m_hBodyA.Raw() < m_hBodyB.Raw()).
// Stored in a preallocated contiguous array in CPhysicsWorld and sorted by m_uPairKey for
// deterministic PGS solving and O(M) linear-merge warm-start lookup.
struct alignas(16) SBodyContactManifold
{
  SContactManifold m_oManifold;
  uint64_t m_uPairKey = 0ull;
  PhysicsBodyHandle m_hBodyA = PhysicsBodyHandle::Invalid();
  PhysicsBodyHandle m_hBodyB = PhysicsBodyHandle::Invalid();
  uint32_t m_uDenseIndexA = 0u;
  uint32_t m_uDenseIndexB = 0u;
  float m_fCombinedFriction = 0.0f;
  float m_fCombinedRestitution = 0.0f;
};

using BodyContactManifold = SBodyContactManifold;

static_assert(sizeof(SBodyContactManifold) == 240, "SBodyContactManifold must be 240 bytes.");
static_assert(alignof(SBodyContactManifold) == 16,
              "SBodyContactManifold must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SBodyContactManifold>,
              "SBodyContactManifold must be trivially copyable.");
static_assert(std::is_standard_layout_v<SBodyContactManifold>,
              "SBodyContactManifold must have standard layout.");

// Configuration parameters for the Sequential Impulse (Projected Gauss-Seidel) contact solver.
struct alignas(16) SContactSolverConfig
{
  uint32_t m_uVelocityIterations = 8u;
  uint32_t m_uPositionIterations = 3u;
  float m_fBaumgarteBeta = 0.2f;
  float m_fPenetrationSlop = 0.005f;

  float m_fRestitutionVelocityThreshold = kDefaultRestitutionVelocityThreshold;
  float m_fMaxDepenetrationVelocity = kDefaultMaxDepenetrationVelocity;
  float m_fPositionSteeringFactor = kDefaultPositionSteeringFactor;
  float m_fMaxPositionCorrection = kDefaultMaxPositionCorrection;

  float m_fWarmStartFactor = kDefaultWarmStartFactor;
  float m_fWarmStartMatchDistanceSq = kDefaultWarmStartMatchDistanceSq;
  float m_fWarmStartNormalDotThreshold = kDefaultWarmStartNormalDotThreshold;
  bool m_bEnableWarmStarting = true;
  uint8_t m_auReserved[3] = {};
};

using ContactSolverConfig = SContactSolverConfig;

static_assert(sizeof(SContactSolverConfig) == 48, "SContactSolverConfig must be 48 bytes.");
static_assert(alignof(SContactSolverConfig) == 16,
              "SContactSolverConfig must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SContactSolverConfig>,
              "SContactSolverConfig must be trivially copyable.");
static_assert(std::is_standard_layout_v<SContactSolverConfig>,
              "SContactSolverConfig must have standard layout.");

// Hot 64-byte (single cache line) solver body proxy gathered from CRigidBodyPool before PGS.
//
// Invariants:
// - Static and Kinematic bodies (or Dynamic bodies still marked Sleeping) have m_fInvMass == 0.0f
//   and all 6 entries of the symmetric 3x3 world inverse inertia tensor set to 0.0f, allowing the
//   inner PGS loop to process Dynamic-Static and Dynamic-Kinematic pairs completely branch-free
//   while still reading Kinematic surface velocities for friction/moving platforms.
// - World-space rotation locks (EBodyFlags::LockRotationX/Y/Z) zero out the corresponding rows and
//   columns of I_world^-1 = R * diag(I_local^-1) * R^T at prestep time so effective masses and
//   angular impulse updates strictly preserve world axis locks under arbitrary 3D orientation.
struct alignas(16) SSolverBody
{
  core::math::Vec3 m_v3LinearVelocity = core::math::Vec3::Zero();
  float m_fInvMass = 0.0f;

  core::math::Vec3 m_v3AngularVelocity = core::math::Vec3::Zero();
  uint32_t m_uDenseBodyIndex = 0u;

  core::math::Vec3 m_v3WorldInvInertiaDiag = core::math::Vec3::Zero();
  float m_fWorldInvInertiaXY = 0.0f;

  float m_fWorldInvInertiaXZ = 0.0f;
  float m_fWorldInvInertiaYZ = 0.0f;
  uint32_t m_uRotationLockFlags = 0u;
  uint32_t m_uReserved = 0u;

  // Evaluates I_world^-1 * _v3AngularImpulse using the symmetric 3x3 world inverse inertia tensor.
  [[nodiscard]] constexpr core::math::Vec3 MultiplyWorldInvInertia(
      const core::math::Vec3& _v3AngularImpulse) const noexcept
  {
    return core::math::Vec3(
        m_v3WorldInvInertiaDiag.m_fX * _v3AngularImpulse.m_fX +
            m_fWorldInvInertiaXY * _v3AngularImpulse.m_fY +
            m_fWorldInvInertiaXZ * _v3AngularImpulse.m_fZ,
        m_fWorldInvInertiaXY * _v3AngularImpulse.m_fX +
            m_v3WorldInvInertiaDiag.m_fY * _v3AngularImpulse.m_fY +
            m_fWorldInvInertiaYZ * _v3AngularImpulse.m_fZ,
        m_fWorldInvInertiaXZ * _v3AngularImpulse.m_fX +
            m_fWorldInvInertiaYZ * _v3AngularImpulse.m_fY +
            m_v3WorldInvInertiaDiag.m_fZ * _v3AngularImpulse.m_fZ);
  }
};

using SolverBody = SSolverBody;

static_assert(sizeof(SSolverBody) == 64,
              "SSolverBody must be 64 bytes (1 exact 64-byte cache line).");
static_assert(alignof(SSolverBody) == 16, "SSolverBody must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSolverBody>,
              "SSolverBody must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSolverBody>,
              "SSolverBody must have standard layout.");

// Precomputed per-contact-point constraint state (128 bytes = 2 exact 64-byte cache lines).
//
// Impulse & Sign Invariants (normal N pointing A -> B, relative velocity v_rel = v_cB - v_cA):
// - Approaching contacts satisfy Dot(v_rel, N) < 0.0f.
// - Applying impulse P = dLambda * u pushes B by +P and A by -P:
//     v_A -= invMassA * P,   w_A -= I_wA^-1 * (r_A x P)
//     v_B += invMassB * P,   w_B += I_wB^-1 * (r_B x P)
// - Accumulated normal impulse satisfies m_fNormalImpulse >= 0.0f (unilateral non-penetration).
// - Accumulated 2D tangent impulse satisfies isotropic Coulomb friction cone clamping:
//     sqrt(m_fTangentImpulse1^2 + m_fTangentImpulse2^2) <= mu * m_fNormalImpulse
//   (which implies both |lambda_t1| <= mu * lambda_n and |lambda_t2| <= mu * lambda_n).
// - m_fVelocityBias = max(v_restitution, v_baumgarte) >= 0.0f avoids super-elastic energy gain.
struct alignas(16) SSolverContactPoint
{
  core::math::Vec3 m_v3LeverArmA = core::math::Vec3::Zero();
  float m_fNormalEffectiveMass = 0.0f;

  core::math::Vec3 m_v3LeverArmB = core::math::Vec3::Zero();
  float m_fTangentEffectiveMass1 = 0.0f;

  core::math::Vec3 m_v3LocalAnchorA = core::math::Vec3::Zero();
  float m_fTangentEffectiveMass2 = 0.0f;

  core::math::Vec3 m_v3LocalAnchorB = core::math::Vec3::Zero();
  float m_fVelocityBias = 0.0f;

  core::math::Vec3 m_v3WorldPosition = core::math::Vec3::Zero();
  float m_fInitialPenetration = 0.0f;

  core::math::Vec3 m_v3InitialSeparationVec = core::math::Vec3::Zero();
  float m_fNormalImpulse = 0.0f;

  float m_fTangentImpulse1 = 0.0f;
  float m_fTangentImpulse2 = 0.0f;
  uint32_t m_uFeatureId = 0u;
  bool m_bWarmStarted = false;
  uint8_t m_auReserved0[3] = {};

  uint32_t m_auReserved1[4] = {};
};

using SolverContactPoint = SSolverContactPoint;

static_assert(sizeof(SSolverContactPoint) == 128,
              "SSolverContactPoint must be 128 bytes (2 exact 64-byte cache lines).");
static_assert(alignof(SSolverContactPoint) == 16,
              "SSolverContactPoint must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSolverContactPoint>,
              "SSolverContactPoint must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSolverContactPoint>,
              "SSolverContactPoint must have standard layout.");

// Precomputed manifold constraint grouping up to kMaxManifoldPoints (4) contact points sharing
// a common orthonormal contact frame (m_v3Normal, m_v3Tangent1, m_v3Tangent2) and body pair.
struct alignas(16) SSolverContactConstraint
{
  core::math::Vec3 m_v3Normal = core::math::Vec3::Zero();
  float m_fFriction = 0.0f;

  core::math::Vec3 m_v3Tangent1 = core::math::Vec3::Zero();
  float m_fRestitution = 0.0f;

  core::math::Vec3 m_v3Tangent2 = core::math::Vec3::Zero();
  uint32_t m_uPointCount = 0u;

  uint64_t m_uPairKey = 0ull;
  uint32_t m_uSolverBodyA = kInvalidSolverBodyIndex;
  uint32_t m_uSolverBodyB = kInvalidSolverBodyIndex;

  PhysicsBodyHandle m_hBodyA = PhysicsBodyHandle::Invalid();
  PhysicsBodyHandle m_hBodyB = PhysicsBodyHandle::Invalid();
  uint32_t m_uDenseBodyA = 0u;
  uint32_t m_uDenseBodyB = 0u;

  SSolverContactPoint m_aPoints[kMaxManifoldPoints];
};

using SolverContactConstraint = SSolverContactConstraint;

static_assert(sizeof(SSolverContactConstraint) == 592,
              "SSolverContactConstraint must be 592 bytes.");
static_assert(alignof(SSolverContactConstraint) == 16,
              "SSolverContactConstraint must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSolverContactConstraint>,
              "SSolverContactConstraint must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSolverContactConstraint>,
              "SSolverContactConstraint must have standard layout.");

// Compact cached impulse record per contact point retained across fixed steps for warm-starting.
// Storing the 3D world-space tangent impulse (lambda_t1 * t1 + lambda_t2 * t2) allows seamless
// re-projection onto the next step's tangent basis even when the contact normal rotates.
struct alignas(16) SCachedContactPoint
{
  core::math::Vec3 m_v3WorldPosition = core::math::Vec3::Zero();
  float m_fNormalImpulse = 0.0f;

  core::math::Vec3 m_v3WorldTangentImpulse = core::math::Vec3::Zero();
  uint32_t m_uFeatureId = kInvalidContactFeatureId;
};

using CachedContactPoint = SCachedContactPoint;

static_assert(sizeof(SCachedContactPoint) == 32, "SCachedContactPoint must be 32 bytes.");
static_assert(alignof(SCachedContactPoint) == 16,
              "SCachedContactPoint must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SCachedContactPoint>,
              "SCachedContactPoint must be trivially copyable.");
static_assert(std::is_standard_layout_v<SCachedContactPoint>,
              "SCachedContactPoint must have standard layout.");

// Flat sorted warm-start cache entry keyed by canonical 64-bit generational m_uPairKey.
struct alignas(16) SCachedContactManifold
{
  uint64_t m_uPairKey = 0ull;
  PhysicsBodyHandle m_hBodyA = PhysicsBodyHandle::Invalid();
  PhysicsBodyHandle m_hBodyB = PhysicsBodyHandle::Invalid();

  core::math::Vec3 m_v3Normal = core::math::Vec3::Zero();
  uint32_t m_uPointCount = 0u;

  SCachedContactPoint m_aPoints[kMaxManifoldPoints];
};

using CachedContactManifold = SCachedContactManifold;

static_assert(sizeof(SCachedContactManifold) == 160,
              "SCachedContactManifold must be 160 bytes.");
static_assert(alignof(SCachedContactManifold) == 16,
              "SCachedContactManifold must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SCachedContactManifold>,
              "SCachedContactManifold must be trivially copyable.");
static_assert(std::is_standard_layout_v<SCachedContactManifold>,
              "SCachedContactManifold must have standard layout.");

// Per-substep telemetry produced by CContactSolver.
struct SContactSolverStats
{
  uint32_t m_uManifoldCount = 0u;
  uint32_t m_uContactPointCount = 0u;
  uint32_t m_uWarmStartedPointCount = 0u;
  uint32_t m_uSolverBodyCount = 0u;
  uint32_t m_uVelocityIterationsExecuted = 0u;
  uint32_t m_uPositionIterationsExecuted = 0u;
  float m_fMaxPenetration = 0.0f;
  float m_fTotalNormalImpulse = 0.0f;
};

using ContactSolverStats = SContactSolverStats;

static_assert(sizeof(SContactSolverStats) == 32, "SContactSolverStats must be 32 bytes.");
static_assert(std::is_trivially_copyable_v<SContactSolverStats>,
              "SContactSolverStats must be trivially copyable.");
static_assert(std::is_standard_layout_v<SContactSolverStats>,
              "SContactSolverStats must have standard layout.");

// ============================================================================
// Sequential Impulse (Projected Gauss-Seidel) Rigid Body Contact Solver
// ============================================================================
//
// Memory Ownership & Zero-Allocation Contract:
// - Owns preallocated flat vectors for hot solver body proxies (m_vctSolverBodies), dense-to-solver
//   remap table (m_vctDenseToSolverBody), active constraints (m_vctConstraints), and double-buffered
//   sorted warm-start caches (m_vctPrevCache, m_vctCurrCache).
// - Zero std::unordered_map, zero heap nodes, zero virtual dispatch, zero RTTI, zero GPU dependency.
// - After Reserve(bodyCap, manifoldCap), steady-state simulation steps perform zero heap allocations.
class CContactSolver
{
public:
  CContactSolver() noexcept = default;
  ~CContactSolver() noexcept = default;

  CContactSolver(const CContactSolver&) = delete;
  CContactSolver& operator=(const CContactSolver&) = delete;

  CContactSolver(CContactSolver&&) noexcept = default;
  CContactSolver& operator=(CContactSolver&&) noexcept = default;

  // Preallocates all internal solver and warm-start buffers for zero-allocation simulation steps.
  void Reserve(uint32_t _uBodyCapacity, uint32_t _uManifoldCapacity);

  // Clears active constraints, solver body scratch, and warm-start history while keeping capacity.
  void Clear() noexcept;

  // Clears only cached warm-start impulses while retaining buffer capacities.
  void ResetWarmStartCache() noexcept;

  // Phase 1 (Prestep):
  // - Gathers participating bodies from _rBodies into contiguous 64-byte SSolverBody entries with
  //   pre-rotated, lock-masked symmetric world inverse inertia tensors.
  // - Computes orthonormal tangent bases, effective masses (normal + 2 tangents), and velocity
  //   biases (restitution above m_fRestitutionVelocityThreshold + Baumgarte above m_fPenetrationSlop).
  // - Matches contact points against m_vctPrevCache (sorted by m_uPairKey; exact m_uFeatureId match
  //   first, then world-position proximity fallback within m_fWarmStartMatchDistanceSq).
  // Prerequisite: [_pManifolds .. _pManifolds + _uManifoldCount) are canonicalized and sorted in
  // ascending order of SBodyContactManifold::m_uPairKey.
  void BuildConstraints(
      const CRigidBodyPool& _rBodies,
      const SBodyContactManifold* _pManifolds,
      uint32_t _uManifoldCount,
      float _fFixedDt,
      const SContactSolverConfig& _oConfig);

  // Phase 2 (Warm Start):
  // Applies cached normal and 2D tangent impulses (scaled by m_fWarmStartFactor) loaded during
  // BuildConstraints() to m_vctSolverBodies when _oConfig.m_bEnableWarmStarting is true.
  void WarmStart(const SContactSolverConfig& _oConfig) noexcept;

  // Phase 3 (Projected Gauss-Seidel Velocity Solver):
  // Iterates _oConfig.m_uVelocityIterations times solving normal impulses (lambda_n >= 0) and
  // 2-axis isotropic Coulomb friction impulses (||lambda_t||_2 <= mu * lambda_n), writes updated
  // LinearVelocities and AngularVelocities back to _rBodies, and swaps the new warm-start cache
  // into m_vctPrevCache in O(1) without allocations.
  void SolveVelocities(
      CRigidBodyPool& _rBodies,
      const SContactSolverConfig& _oConfig);

  // Phase 4 (Post-Integration NGS Position Stabilization):
  // Re-evaluates transformed local contact anchors after pose integration and applies up to
  // _oConfig.m_uPositionIterations position/orientation-only pseudo-impulses whenever residual
  // penetration exceeds _oConfig.m_fPenetrationSlop, eliminating stack sinking without adding
  // kinetic energy to LinearVelocities / AngularVelocities.
  void SolvePositions(
      CRigidBodyPool& _rBodies,
      const SContactSolverConfig& _oConfig) noexcept;

  // --- Inspection & Telemetry ---

  [[nodiscard]] const SContactSolverStats& GetLastStats() const noexcept;
  [[nodiscard]] const std::vector<SSolverContactConstraint>& GetConstraints() const noexcept;
  [[nodiscard]] const std::vector<SCachedContactManifold>& GetWarmStartCache() const noexcept;

private:
  std::vector<SSolverBody> m_vctSolverBodies;
  std::vector<uint32_t> m_vctDenseToSolverBody;
  std::vector<SSolverContactConstraint> m_vctConstraints;
  std::vector<SCachedContactManifold> m_vctPrevCache;
  std::vector<SCachedContactManifold> m_vctCurrCache;
  SContactSolverStats m_oLastStats;
};

using ContactSolver = CContactSolver;

} // namespace physics
