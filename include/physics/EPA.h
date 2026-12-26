#pragma once

#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"
#include "physics/ContactManifold.h"
#include "physics/ConvexHull.h"
#include "physics/GJK.h"

#include <cstdint>
#include <type_traits>

namespace physics
{

// ============================================================================
// Fixed-Capacity EPA Budgets & Numerical Constants (Zero Heap Allocation)
// ============================================================================

// Default hard upper bound on EPA polytope expansion iterations.
inline constexpr uint32_t kDefaultEPAMaxIterations = 64u;

// Maximum Minkowski vertices stored inline in SEPAPolytope (up to 6 initial + 64 expansions + margin).
inline constexpr uint32_t kMaxEPAVertices = 72u;

// Maximum triangle faces stored inline in SEPAPolytope.
// By Euler's closed-manifold formula (F = 2V - 4), 72 active vertices yield at most 140 active faces;
// 192 slots with free-list recycling guarantees zero heap allocation with generous headroom.
inline constexpr uint32_t kMaxEPAFaces = 192u;

// Maximum directed boundary edges in a single visibility horizon cycle.
inline constexpr uint32_t kMaxEPAHorizonEdges = 128u;

static_assert(kMaxEPAVertices <= 255u,
              "kMaxEPAVertices must fit in uint8_t diagnostic counters of SEPAResult.");
static_assert(kMaxEPAFaces <= 255u,
              "kMaxEPAFaces must fit in uint8_t diagnostic counters of SEPAResult.");

// Sentinel 16-bit indices for unassigned polytope vertices and faces.
inline constexpr uint16_t kInvalidEPAVertexIndex = 0xFFFFu;
inline constexpr uint16_t kInvalidEPAFaceIndex = 0xFFFFu;

// Absolute duality-gap tolerance (meters) for EPA support convergence along the closest face normal.
inline constexpr float kDefaultEPAAbsoluteConvergenceEpsilon = 1.0e-4f;

// Relative duality-gap tolerance (dimensionless) scaling with penetration depth.
inline constexpr float kDefaultEPARelativeConvergenceEpsilon = 1.0e-3f;

// Distance threshold (meters) below which the origin is treated as lying on the Minkowski boundary
// (exact grazing/tangent contact with penetration depth == 0.0f, matching kContactEpsilon).
inline constexpr float kDefaultEPATouchingEpsilon = kContactEpsilon;

// Squared distance threshold (m^2) used to reject duplicate Minkowski support vertices.
inline constexpr float kDefaultEPADuplicateVertexEpsilonSq = 1.0e-10f;

// Minimum squared norm ||(V1 - V0) x (V2 - V0)||^2 required for a non-degenerate polytope triangle.
inline constexpr float kDefaultEPAMinFaceAreaEpsilonSq = 1.0e-12f;

// Signed plane-offset tolerance used when testing whether a face is visible from a new support point W:
// visible iff Dot(face.m_v3Normal, W - V0) > kDefaultEPAVisibilityEpsilon.
inline constexpr float kDefaultEPAVisibilityEpsilon = 1.0e-7f;

// ============================================================================
// EPA Status, Configuration & Polytope Data Structures
// ============================================================================

// Bitflags stored in SEPAFace::m_uFlags.
namespace EEPAFaceFlags
{
  inline constexpr uint32_t None                   = 0u;
  inline constexpr uint32_t Active                 = 1u << 0u; // Slot holds a live polytope face.
  inline constexpr uint32_t OriginProjectionInside = 1u << 1u; // Origin projects inside conv(V0, V1, V2).
} // namespace EEPAFaceFlags

// Deterministic termination reason reported by ComputeEPA / ComputePenetrationGJKEPA.
enum class EEPAStatus : uint8_t
{
  Converged       = 0u, // Duality gap closed within tolerance; optimal MTV normal and depth found.
  Touching        = 1u, // Origin lies on boundary of A - B; depth == 0.0f and unit A -> B normal valid.
  MaxIterations   = 2u, // Iteration budget reached; best valid face approximation returned.
  PolytopeFull    = 3u, // Fixed vertex/face/horizon buffer saturated; best valid face returned.
  DegenerateHull  = 4u, // Flat/collinear hull or horizon stall; best valid fallback normal/depth returned.
  NotIntersecting = 5u, // Shapes are separated (GJK reported non-intersecting); m_bValid == false.
  InvalidInput    = 6u  // Invalid shape proxy, empty simplex, NaN/Inf, or negative scale; m_bValid == false.
};

using EPAStatus = EEPAStatus;

// Numerical tolerances and iteration budget for deterministic EPA queries.
struct SEPAConfig
{
  // Absolute duality-gap convergence threshold (meters):
  // stops when (Dot(W, N) - planeDist) <= max(m_fAbsoluteConvergenceEpsilon,
  //                                           m_fRelativeConvergenceEpsilon * max(Dot(W, N), 0.0f)).
  float m_fAbsoluteConvergenceEpsilon = kDefaultEPAAbsoluteConvergenceEpsilon;

  // Relative duality-gap convergence threshold (dimensionless).
  float m_fRelativeConvergenceEpsilon = kDefaultEPARelativeConvergenceEpsilon;

  // Boundary touch threshold (meters): penetration depths <= m_fTouchingEpsilon clamp to 0.0f
  // when the Minkowski boundary cannot expand past the origin.
  float m_fTouchingEpsilon = kDefaultEPATouchingEpsilon;

  // Squared distance threshold rejecting duplicate Minkowski vertices in SEPAPolytope.
  float m_fDuplicateVertexEpsilonSq = kDefaultEPADuplicateVertexEpsilonSq;

  // Minimum squared unnormalized normal length ||(V1 - V0) x (V2 - V0)||^2 for valid faces.
  float m_fMinFaceAreaEpsilonSq = kDefaultEPAMinFaceAreaEpsilonSq;

  // Maximum expansion iterations (>= 1; clamped internally to [1, kMaxEPAVertices - 4]).
  uint32_t m_uMaxIterations = kDefaultEPAMaxIterations;
};

using EPAConfig = SEPAConfig;

static_assert(sizeof(SEPAConfig) == 24, "SEPAConfig must be 24 bytes.");
static_assert(std::is_trivially_copyable_v<SEPAConfig>,
              "SEPAConfig must be trivially copyable.");
static_assert(std::is_standard_layout_v<SEPAConfig>,
              "SEPAConfig must have standard layout.");

// Single outward-oriented CCW triangle face of the expanding Minkowski polytope (48 bytes = 3 x 16B).
//
// Orientation & Topology Invariants:
// - Winding (m_auVertexIndices[0], [1], [2]) is strictly counter-clockwise viewed from outside the
//   polytope, verified against SEPAPolytope::m_v3InteriorPoint C:
//     Dot(m_v3Normal, V0 - C) > 0.0f.
//   Orienting against C (instead of the origin) avoids sign ambiguity when the origin lies directly
//   on an initial simplex face or edge.
// - In Minkowski space M = A - B, an outward unit face normal m_v3Normal points directly from A -> B,
//   matching SContactManifold::m_v3Normal without sign inversion:
//     translating B by +(m_v3Normal * m_fPlaneDistance) shifts M -> M - (m_v3Normal * m_fPlaneDistance),
//     moving the origin onto the boundary of M.
// - Half-edge twin invariant: for every active face F and edge e in {0, 1, 2} connecting
//   V_a = F.m_auVertexIndices[e] -> V_b = F.m_auVertexIndices[(e + 1) % 3], neighbor face
//   N = F.m_auAdjacentFaces[e] at edge ne = F.m_auAdjacentEdges[e] is active and connects V_b -> V_a.
struct alignas(16) SEPAFace
{
  // Unit outward normal pointing away from the polytope interior (equals A -> B contact normal).
  core::math::Vec3 m_v3Normal = core::math::Vec3::Zero();
  // Signed perpendicular distance from origin to the face plane: Dot(m_v3Normal, V0).
  float m_fPlaneDistance = 0.0f;

  // Squared Euclidean distance from the origin to the closest clamped point on triangle (V0, V1, V2).
  float m_fClosestDistanceSq = 0.0f;
  // Barycentric weights (u, v) on (V0, V1, V2) for the closest point to origin; w = 1.0f - u - v.
  float m_fBarycentricU = 1.0f;
  float m_fBarycentricV = 0.0f;
  // Bitmask of EEPAFaceFlags.
  uint32_t m_uFlags = EEPAFaceFlags::None;

  // Outward CCW vertex indices into SEPAPolytope::m_aVertices.
  uint16_t m_auVertexIndices[3] = {
      kInvalidEPAVertexIndex,
      kInvalidEPAVertexIndex,
      kInvalidEPAVertexIndex};
  // Neighbor face indices across edges (0: V0->V1, 1: V1->V2, 2: V2->V0).
  uint16_t m_auAdjacentFaces[3] = {
      kInvalidEPAFaceIndex,
      kInvalidEPAFaceIndex,
      kInvalidEPAFaceIndex};
  // Twin edge slot [0..2] inside each corresponding neighbor face.
  uint8_t m_auAdjacentEdges[3] = {0u, 0u, 0u};
  // Monotonic flood-fill stamp avoiding O(kMaxEPAFaces) visited-array clears per iteration.
  uint8_t m_uVisitedStamp = 0u;

  [[nodiscard]] constexpr bool IsActive() const noexcept
  {
    return (m_uFlags & EEPAFaceFlags::Active) != 0u;
  }

  [[nodiscard]] constexpr bool IsOriginProjectionInside() const noexcept
  {
    return (m_uFlags & EEPAFaceFlags::OriginProjectionInside) != 0u;
  }
};

using EPAFace = SEPAFace;

static_assert(sizeof(SEPAFace) == 48, "SEPAFace must be 48 bytes (3 x 16B SIMD lanes).");
static_assert(alignof(SEPAFace) == 16, "SEPAFace must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SEPAFace>,
              "SEPAFace must be trivially copyable.");
static_assert(std::is_standard_layout_v<SEPAFace>,
              "SEPAFace must have standard layout.");

// Single directed boundary edge on the visibility horizon around a new Minkowski support vertex W.
// Ordered cyclically in CCW order around W so stitching cone triangle (m_uVertexA, m_uVertexB, uW)
// preserves outward CCW orientation and links consecutive cone faces in O(H) time.
struct SEPAHorizonEdge
{
  uint16_t m_uVertexA = kInvalidEPAVertexIndex;
  uint16_t m_uVertexB = kInvalidEPAVertexIndex;
  uint16_t m_uSurvivingFace = kInvalidEPAFaceIndex;
  uint8_t m_uSurvivingEdge = 0u;
  uint8_t m_uReserved = 0u;
};

using EPAHorizonEdge = SEPAHorizonEdge;

static_assert(sizeof(SEPAHorizonEdge) == 8, "SEPAHorizonEdge must be 8 bytes.");
static_assert(std::is_trivially_copyable_v<SEPAHorizonEdge>,
              "SEPAHorizonEdge must be trivially copyable.");
static_assert(std::is_standard_layout_v<SEPAHorizonEdge>,
              "SEPAHorizonEdge must have standard layout.");

// Fixed-capacity cyclic horizon buffer (zero heap allocation).
struct alignas(16) SEPAHorizon
{
  SEPAHorizonEdge m_aEdges[kMaxEPAHorizonEdges] = {};
  uint32_t m_uEdgeCount = 0u;
  uint32_t m_auReserved[3] = {};

  constexpr void Clear() noexcept
  {
    m_uEdgeCount = 0u;
  }
};

using EPAHorizon = SEPAHorizon;

static_assert(sizeof(SEPAHorizon) == 1040, "SEPAHorizon must be 1040 bytes.");
static_assert(alignof(SEPAHorizon) == 16, "SEPAHorizon must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SEPAHorizon>,
              "SEPAHorizon must be trivially copyable.");
static_assert(std::is_standard_layout_v<SEPAHorizon>,
              "SEPAHorizon must have standard layout.");

// Self-contained, stack-allocated 3D convex polytope for EPA expansion.
// Memory Ownership:
// - 100% inline fixed arrays (13,088 bytes on stack); owns no heap memory and borrows no pointers.
// - Thread-safe per query (pure stack value state; ready for parallel narrowphase jobs in F5-00b).
struct alignas(16) SEPAPolytope
{
  SGJKVertex m_aVertices[kMaxEPAVertices] = {};
  SEPAFace m_aFaces[kMaxEPAFaces] = {};
  uint16_t m_auFreeFaces[kMaxEPAFaces] = {};

  // Strictly interior reference point (centroid of initial non-degenerate 3D simplex) used to
  // enforce outward CCW winding unambiguously even when the origin lies on a boundary face/edge.
  core::math::Vec3 m_v3InteriorPoint = core::math::Vec3::Zero();
  uint32_t m_uVertexCount = 0u;

  uint32_t m_uFacePoolHighWater = 0u;
  uint32_t m_uActiveFaceCount = 0u;
  uint32_t m_uFreeFaceCount = 0u;
  uint8_t m_uCurrentVisitStamp = 0u;
  uint8_t m_auReserved[3] = {};

  constexpr SEPAPolytope() noexcept = default;

  constexpr void Clear() noexcept
  {
    m_v3InteriorPoint = core::math::Vec3::Zero();
    m_uVertexCount = 0u;
    m_uFacePoolHighWater = 0u;
    m_uActiveFaceCount = 0u;
    m_uFreeFaceCount = 0u;
    m_uCurrentVisitStamp = 0u;
  }

  // Returns true if an existing polytope vertex matches (_uVertexIdA, _uVertexIdB) (when both IDs
  // are valid) or lies within squared Euclidean distance _fEpsilonSq of _v3MinkowskiPoint.
  [[nodiscard]] bool ContainsVertex(
      const core::math::Vec3& _v3MinkowskiPoint,
      uint32_t _uVertexIdA,
      uint32_t _uVertexIdB,
      float _fEpsilonSq = kDefaultEPADuplicateVertexEpsilonSq) const noexcept;
};

using EPAPolytope = SEPAPolytope;

static_assert(sizeof(SEPAPolytope) == 13088, "SEPAPolytope must be 13088 bytes.");
static_assert(alignof(SEPAPolytope) == 16, "SEPAPolytope must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SEPAPolytope>,
              "SEPAPolytope must be trivially copyable.");
static_assert(std::is_standard_layout_v<SEPAPolytope>,
              "SEPAPolytope must have standard layout.");

// Deterministic penetration depth and witness contact output of EPA (64 bytes = 1 exact cache line).
//
// Numerical & Geometric Invariants (whenever m_bValid == true):
// 1. m_v3Normal is finite and unit length (||m_v3Normal|| == 1 within float precision), pointing A -> B.
//    If penetration depth is ~0 on a degenerate coincident contact, falls back deterministically
//    to kDefaultSeparationNormal (+Y, Right-Handed Y-Up).
// 2. m_fPenetrationDepth >= 0.0f and finite (== 0.0f when m_eStatus == EEPAStatus::Touching).
// 3. m_v3ContactPointA and m_v3ContactPointB are finite world-space surface witness points reconstructed
//    by barycentric interpolation (w0, w1, w2) of the closest polytope face's SGJKVertex supports, so:
//      Dot(m_v3ContactPointA - m_v3ContactPointB, m_v3Normal) ~= m_fPenetrationDepth.
// 4. m_v3WorldContactPoint == 0.5f * (m_v3ContactPointA + m_v3ContactPointB).
struct alignas(16) SEPAResult
{
  core::math::Vec3 m_v3Normal = core::math::Vec3::Zero();
  float m_fPenetrationDepth = 0.0f;

  core::math::Vec3 m_v3ContactPointA = core::math::Vec3::Zero();
  uint32_t m_uFeatureId = 0u;

  core::math::Vec3 m_v3ContactPointB = core::math::Vec3::Zero();
  uint32_t m_uIterations = 0u;

  core::math::Vec3 m_v3WorldContactPoint = core::math::Vec3::Zero();
  EEPAStatus m_eStatus = EEPAStatus::InvalidInput;
  bool m_bValid = false;
  uint8_t m_uPolytopeVertexCount = 0u;
  uint8_t m_uPolytopeFaceCount = 0u;

  [[nodiscard]] constexpr bool IsValid() const noexcept
  {
    return m_bValid;
  }

  [[nodiscard]] constexpr explicit operator bool() const noexcept
  {
    return m_bValid;
  }
};

using EPAResult = SEPAResult;

static_assert(sizeof(SEPAResult) == 64,
              "SEPAResult must be 64 bytes (1 exact 64-byte cache line).");
static_assert(alignof(SEPAResult) == 16, "SEPAResult must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SEPAResult>,
              "SEPAResult must be trivially copyable.");
static_assert(std::is_standard_layout_v<SEPAResult>,
              "SEPAResult must have standard layout.");

// ============================================================================
// Low-Level Polytope Initialization & Horizon Primitives
// ============================================================================

// Inflates an intersecting GJK simplex (1 <= _oInitialSimplex.m_uCount <= 4) into a valid closed
// outward-CCW 3D polytope (4-face tetrahedron or 6-face hexahedron/dipyramid) enclosing or touching
// the origin:
// - 1-simplex (point near origin): probes orthogonal world axes (+X/-X/+Y/-Y/+Z/-Z) to locate a
//   non-collinear segment, triangle, and 3D volume.
// - 2-simplex (segment containing origin): samples 3 directions spaced by 120 deg in the plane
//   orthogonal to (V1 - V0) to build a 5-vertex, 6-face hexahedron (dipyramid) where chord V0-V1
//   is strictly internal, avoiding boundary-edge degeneracy when the origin lies on V0-V1
//   (falls back to a 4-vertex tetrahedron if one radial sample collapses).
// - 3-simplex (triangle containing origin): samples +N and -N along face normal N = (V1 - V0) x (V2 - V0)
//   to build a 6-face hexahedron (when both sides extend) or 4-face tetrahedron (when one side lies on
//   the Minkowski boundary).
// - 4-simplex (tetrahedron): validates non-zero signed volume; deflates coplanar/degenerate 4-simplices
//   to the best lower-dimensional sub-simplex and re-inflates cleanly, then enforces outward CCW winding.
// - Boundary/flat early exit: if the Minkowski difference is genuinely flat or the origin lies on the
//   outer boundary such that no 3D volume can enclose it, returns false and (when _pOutEarlyResult != nullptr)
//   populates *_pOutEarlyResult with a valid EEPAStatus::Touching (depth == 0.0f) or DegenerateHull result.
[[nodiscard]] bool InitializeEPAPolytope(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKSimplex& _oInitialSimplex,
    const SEPAConfig& _oConfig,
    SEPAPolytope& _oOutPolytope,
    SEPAResult* _pOutEarlyResult = nullptr) noexcept;

// Finds the active face in _oPolytope closest to the origin.
// Prioritizes active faces whose triangle Voronoi interior contains the origin's orthogonal projection
// (EEPAFaceFlags::OriginProjectionInside), breaking ties deterministically by lowest face slot index,
// and falls back to minimum m_fClosestDistanceSq if numerical drift leaves no direct interior projection.
// Returns kInvalidEPAFaceIndex if _oPolytope has no active faces.
[[nodiscard]] uint16_t FindClosestEPAFace(const SEPAPolytope& _oPolytope) noexcept;

// Extracts the connected visibility horizon from _uEntryFaceIndex as seen from _v3NewPoint and
// expands _oIoPolytope in two atomic phases:
//   Phase 1 (Read/Stamp only): Iterative DFS across twin half-edges from _uEntryFaceIndex marks
//     connected faces satisfying Dot(face.m_v3Normal, _v3NewPoint - V0) > _fVisibilityEpsilon with a
//     fresh m_uVisitedStamp and records boundary edges in exact CCW cyclic order into _oOutHorizon.
//     Validates 3 <= _oOutHorizon.m_uEdgeCount <= kMaxEPAHorizonEdges, simple closed cycle connectivity,
//     non-degenerate cone triangle areas, and remaining vertex/face capacity BEFORE mutating topology.
//   Phase 2 (Commit): Appends _oNewVertex, recycles stamped visible faces into m_auFreeFaces, and
//     stitches H outward-CCW cone faces linked in O(H) time.
// If Phase 1 rejects the expansion, _oIoPolytope remains 100% unmodified and false is returned.
[[nodiscard]] bool ExpandEPAPolytope(
    SEPAPolytope& _oIoPolytope,
    uint16_t _uEntryFaceIndex,
    const SGJKVertex& _oNewVertex,
    SEPAHorizon& _oOutHorizon,
    const SEPAConfig& _oConfig = SEPAConfig{},
    float _fVisibilityEpsilon = kDefaultEPAVisibilityEpsilon) noexcept;

// ============================================================================
// Core EPA Penetration Depth & Contact Queries
// ============================================================================

// Computes penetration depth, unit A -> B normal, and world-space contact points on A and B from
// an intersecting GJK simplex (1 <= _oInitialSimplex.m_uCount <= 4).
// If _pOutDebugPolytope != nullptr, writes the final expanded polytope for diagnostic/test inspection.
[[nodiscard]] SEPAResult ComputeEPA(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKSimplex& _oInitialSimplex,
    const SEPAConfig& _oConfig = SEPAConfig{},
    SEPAPolytope* _pOutDebugPolytope = nullptr) noexcept;

// Convenience overload accepting an SGJKResult directly from IntersectGJK.
// Returns EEPAStatus::InvalidInput if _oGJKResult.m_eStatus == EGJKStatus::InvalidInput, or
// EEPAStatus::NotIntersecting if !_oGJKResult.m_bIntersecting.
[[nodiscard]] SEPAResult ComputeEPA(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKResult& _oGJKResult,
    const SEPAConfig& _oConfig = SEPAConfig{},
    SEPAPolytope* _pOutDebugPolytope = nullptr) noexcept;

// Runs IntersectGJK followed by ComputeEPA when shapes intersect (zero heap allocation).
[[nodiscard]] SEPAResult ComputePenetrationGJKEPA(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] SEPAResult ComputePenetrationGJKEPA(
    const SConvexHullView& _oHullA,
    const SConvexHullView& _oHullB,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] SEPAResult ComputePenetrationGJKEPA(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] SEPAResult ComputePenetrationGJKEPA(
    const SConvexHull& _oHullA,
    const SConvexHull& _oHullB,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] SEPAResult ComputePenetrationGJKEPA(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] SEPAResult ComputePenetrationGJKEPA(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SCollisionPrimitive& _oPrimitiveB,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] SEPAResult ComputePenetrationGJKEPA(
    const SCollisionPrimitive& _oPrimitiveA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

// ============================================================================
// Narrowphase SContactManifold Integration (Matches Narrowphase.h Test* Contract)
// ============================================================================

// Converts a valid SEPAResult into a cleared SContactManifold preserving the unified A -> B
// normal convention, penetration depth >= 0.0f, witness points on A and B, midpoint world position,
// and deterministic m_uFeatureId. Clears _oOutManifold and returns false if !_oEPAResult.m_bValid.
[[nodiscard]] bool PopulateManifoldFromEPA(
    const SEPAResult& _oEPAResult,
    SContactManifold& _oOutManifold) noexcept;

// Unified GJK + EPA narrowphase contact generation following the exact Narrowphase.h Test* contract:
// - Always clears _oOutManifold at entry.
// - Returns false (with _oOutManifold.m_uPointCount == 0) on separation or invalid shape inputs.
// - Returns true (with _oOutManifold.m_uPointCount == 1, unit normal A -> B, m_fPenetration >= 0.0f)
//   on overlap or inclusive boundary/grazing touch.
[[nodiscard]] bool TestConvexSupportPair(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] bool TestConvexHullPair(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] bool TestConvexHullPair(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] bool TestConvexHullPrimitive(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SCollisionPrimitive& _oPrimitiveB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

[[nodiscard]] bool TestPrimitiveConvexHull(
    const SCollisionPrimitive& _oPrimitiveA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig = SGJKConfig{},
    const SEPAConfig& _oEPAConfig = SEPAConfig{}) noexcept;

} // namespace physics
