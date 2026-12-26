#pragma once

#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"
#include "physics/ContactManifold.h"
#include "physics/ConvexHull.h"

#include <cstdint>
#include <type_traits>

namespace physics
{

// Maximum vertex capacity of a 3D GJK simplex (1 = point, 2 = segment, 3 = triangle, 4 = tetrahedron).
inline constexpr uint32_t kMaxSimplexVertices = 4u;

// Default upper bound on GJK main-loop iterations (guarantees O(1) bounded termination).
inline constexpr uint32_t kDefaultGJKMaxIterations = 64u;

// Squared origin-distance threshold matching kContactEpsilon (1e-5 m -> 1e-10 m^2) for inclusive
// boundary/grazing contact detection consistent with Narrowphase.h.
inline constexpr float kDefaultGJKIntersectionEpsilonSq =
    kContactEpsilon * kContactEpsilon;

// Frank-Wolfe / van den Bergen relative duality-gap tolerance for closest-point convergence.
inline constexpr float kDefaultGJKRelativeProgressEpsilon = 1.0e-4f;

// Squared distance tolerance used to detect duplicate Minkowski difference vertices.
inline constexpr float kDefaultGJKDuplicatePointEpsilonSq = 1.0e-12f;

// Single Minkowski-difference support sample V = SupportA(d) - SupportB(-d).
// Stores world-space witness points on A and B plus feature/vertex IDs and barycentric weight
// so both separated witness reconstruction (F4-03a) and EPA polytope expansion (F4-03b) operate
// with zero heap allocations and zero redundant support queries.
struct alignas(16) SGJKVertex
{
  // Point in Minkowski difference space A - B: m_v3Point = m_v3SupportA - m_v3SupportB.
  core::math::Vec3 m_v3Point = core::math::Vec3::Zero();
  // Normalized barycentric weight in [0, 1] for the closest point on the active simplex to origin.
  float m_fBarycentric = 0.0f;

  // World-space furthest point on shape A along +searchDir.
  core::math::Vec3 m_v3SupportA = core::math::Vec3::Zero();
  uint32_t m_uVertexIdA = kInvalidSupportVertexId;

  // World-space furthest point on shape B along -searchDir.
  core::math::Vec3 m_v3SupportB = core::math::Vec3::Zero();
  uint32_t m_uVertexIdB = kInvalidSupportVertexId;

  constexpr SGJKVertex() noexcept = default;

  constexpr SGJKVertex(
      const core::math::Vec3& _v3SupportA,
      const core::math::Vec3& _v3SupportB,
      uint32_t _uVertexIdA = kInvalidSupportVertexId,
      uint32_t _uVertexIdB = kInvalidSupportVertexId,
      float _fBarycentric = 0.0f) noexcept
    : m_v3Point(
          _v3SupportA.m_fX - _v3SupportB.m_fX,
          _v3SupportA.m_fY - _v3SupportB.m_fY,
          _v3SupportA.m_fZ - _v3SupportB.m_fZ)
    , m_fBarycentric(_fBarycentric)
    , m_v3SupportA(_v3SupportA)
    , m_uVertexIdA(_uVertexIdA)
    , m_v3SupportB(_v3SupportB)
    , m_uVertexIdB(_uVertexIdB)
  {
  }
};

using GJKVertex = SGJKVertex;

static_assert(sizeof(SGJKVertex) == 48, "SGJKVertex must be 48 bytes (3 x 16B SIMD lanes).");
static_assert(alignof(SGJKVertex) == 16, "SGJKVertex must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGJKVertex>,
              "SGJKVertex must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGJKVertex>,
              "SGJKVertex must have standard layout.");

// Fixed-capacity 3D simplex (up to 4 vertices, zero dynamic allocation).
// Active vertices occupy [0 .. m_uCount - 1], with m_aVertices[m_uCount - 1] holding the most
// recently added support point prior to Voronoi reduction.
struct alignas(16) SGJKSimplex
{
  SGJKVertex m_aVertices[kMaxSimplexVertices] = {};
  uint32_t m_uCount = 0u;
  uint32_t m_auReserved[3] = {};

  constexpr SGJKSimplex() noexcept = default;

  constexpr void Clear() noexcept
  {
    m_uCount = 0u;
  }

  [[nodiscard]] constexpr bool IsEmpty() const noexcept
  {
    return m_uCount == 0u;
  }

  [[nodiscard]] constexpr bool IsFullTetrahedron() const noexcept
  {
    return m_uCount == kMaxSimplexVertices;
  }

  constexpr bool PushVertex(const SGJKVertex& _oVertex) noexcept
  {
    if (m_uCount >= kMaxSimplexVertices)
    {
      return false;
    }
    m_aVertices[m_uCount] = _oVertex;
    ++m_uCount;
    return true;
  }

  // Returns true if both vertex IDs are valid (!= kInvalidSupportVertexId) and an active simplex
  // vertex already stores the exact same (m_uVertexIdA, m_uVertexIdB) support pair.
  [[nodiscard]] bool ContainsSupportPair(
      uint32_t _uVertexIdA,
      uint32_t _uVertexIdB) const noexcept;

  // Returns true if any active simplex vertex lies within squared distance _fEpsilonSq of _v3Point.
  [[nodiscard]] bool ContainsPointApprox(
      const core::math::Vec3& _v3Point,
      float _fEpsilonSq = kDefaultGJKDuplicatePointEpsilonSq) const noexcept;

  // Reconstructs the closest Minkowski point and world-space witness points on A and B from the
  // stored barycentric weights of active vertices [0 .. m_uCount - 1].
  void ComputeWitnessPoints(
      core::math::Vec3& _v3OutClosestMinkowski,
      core::math::Vec3& _v3OutClosestPointA,
      core::math::Vec3& _v3OutClosestPointB) const noexcept;
};

using GJKSimplex = SGJKSimplex;

static_assert(sizeof(SGJKSimplex) == 208,
              "SGJKSimplex must be 208 bytes (4 * 48B vertices + 16B header).");
static_assert(alignof(SGJKSimplex) == 16, "SGJKSimplex must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGJKSimplex>,
              "SGJKSimplex must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGJKSimplex>,
              "SGJKSimplex must have standard layout.");

// Termination status reported by IntersectGJK.
enum class EGJKStatus : uint8_t
{
  Separated         = 0u, // Origin proven outside A - B; separating axis / closest points valid.
  Intersecting      = 1u, // Origin lies inside or within inclusive touch tolerance of A - B.
  MaxIterations     = 2u, // Iteration cap reached; m_bIntersecting resolved conservatively by distance.
  DegenerateSimplex = 3u, // Collinear/coplanar/duplicate simplex stalled before analytic optimum.
  InvalidInput      = 4u  // Invalid shape proxy, empty hull, non-finite coordinates, or negative scale.
};

using GJKStatus = EGJKStatus;

// Numerical and termination configuration for deterministic GJK queries.
struct SGJKConfig
{
  // Squared distance threshold below which the origin is treated as contained in A - B
  // (inclusive boundary policy: touching faces/edges/vertices report m_bIntersecting == true).
  float m_fIntersectionEpsilonSq = kDefaultGJKIntersectionEpsilonSq;

  // Relative duality-gap tolerance: stops when (||P||^2 - Dot(P, W)) <= eps * ||P||^2
  // for current closest point P and new support point W along d = -P.
  float m_fRelativeProgressEpsilon = kDefaultGJKRelativeProgressEpsilon;

  // Squared distance threshold treating a newly sampled Minkowski vertex W as a duplicate.
  float m_fDuplicatePointEpsilonSq = kDefaultGJKDuplicatePointEpsilonSq;

  // Hard iteration budget (>= 1; clamped to 1 internally if 0 is passed).
  uint32_t m_uMaxIterations = kDefaultGJKMaxIterations;

  // When false, exits immediately on the first strict separating hyperplane Dot(W, d) < -eps * ||d||.
  // When true (default), refines the simplex to the exact closest witness points on A and B.
  bool m_bComputeClosestPoints = true;
  uint8_t m_auReserved[3] = {};
};

using GJKConfig = SGJKConfig;

static_assert(sizeof(SGJKConfig) == 20, "SGJKConfig must be 20 bytes.");
static_assert(std::is_trivially_copyable_v<SGJKConfig>,
              "SGJKConfig must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGJKConfig>,
              "SGJKConfig must have standard layout.");

// Full deterministic GJK output designed for both F4-03a intersection/distance queries and direct
// handoff of m_oSimplex into EPA penetration solver in F4-03b (zero heap, 256 bytes = 4 cache lines).
//
// Invariants:
// - If m_eStatus == InvalidInput: m_bIntersecting == false, m_oSimplex.m_uCount == 0.
// - If m_bIntersecting == true:
//     * 1 <= m_oSimplex.m_uCount <= 4 (preserving all support points & IDs for EPA inflation/expansion).
//     * m_fDistanceSquared == 0.0f.
// - If m_bIntersecting == false && m_eStatus != InvalidInput:
//     * m_fDistanceSquared > 0.0f (equals ||m_v3ClosestPointA - m_v3ClosestPointB||^2 when
//       m_bComputeClosestPoints == true).
//     * m_v3SeparatingAxis is a unit vector pointing A -> B (i.e. along ClosestPointB - ClosestPointA,
//       consistent with SContactManifold::m_v3Normal convention).
struct alignas(16) SGJKResult
{
  SGJKSimplex m_oSimplex;

  core::math::Vec3 m_v3ClosestPointA = core::math::Vec3::Zero();
  float m_fDistanceSquared = 0.0f;

  core::math::Vec3 m_v3ClosestPointB = core::math::Vec3::Zero();
  uint32_t m_uIterations = 0u;

  core::math::Vec3 m_v3SeparatingAxis = core::math::Vec3::Zero();
  EGJKStatus m_eStatus = EGJKStatus::InvalidInput;
  bool m_bIntersecting = false;
  uint8_t m_auReserved[2] = {};

  [[nodiscard]] constexpr bool IsIntersecting() const noexcept
  {
    return m_bIntersecting;
  }

  [[nodiscard]] constexpr explicit operator bool() const noexcept
  {
    return m_bIntersecting;
  }
};

using GJKResult = SGJKResult;

static_assert(sizeof(SGJKResult) == 256,
              "SGJKResult must be 256 bytes (4 exact 64-byte cache lines).");
static_assert(alignof(SGJKResult) == 16, "SGJKResult must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGJKResult>,
              "SGJKResult must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGJKResult>,
              "SGJKResult must have standard layout.");

// ============================================================================
// Reusable Minkowski & Voronoi Sub-Simplex Primitives (Shared with EPA F4-03b)
// ============================================================================

// Evaluates V = SupportA(+_v3Direction) - SupportB(-_v3Direction) and records both world-space
// support points and vertex IDs into an SGJKVertex.
[[nodiscard]] SGJKVertex ComputeMinkowskiSupport(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const core::math::Vec3& _v3Direction) noexcept;

// Reduces _oIoSimplex (1 <= m_uCount <= 4) to the minimal Voronoi feature (vertex, edge, face,
// or interior tetrahedron) closest to the origin in Minkowski space:
// - Prunes inactive vertices in-place and writes normalized barycentric weights into surviving ones.
// - Writes the closest point P on conv(_oIoSimplex) to the origin into _v3OutClosestToOrigin.
// - Sets _bOutContainsOrigin = true iff the origin lies inside the tetrahedron or within
//   _fOriginEpsilonSq of the reduced simplex (degenerate collinear/coplanar simplices fall back
//   safely to their lowest-distance lower-dimensional sub-features without NaNs or divisions by zero).
void SolveSimplexClosestToOrigin(
    SGJKSimplex& _oIoSimplex,
    core::math::Vec3& _v3OutClosestToOrigin,
    bool& _bOutContainsOrigin,
    float _fOriginEpsilonSq = kDefaultGJKIntersectionEpsilonSq) noexcept;

// ============================================================================
// Deterministic GJK Intersection & Closest-Point Queries
// ============================================================================

// Generic non-virtual GJK query between any two convex shapes exposed via SConvexSupportProxy.
// Initial search direction is (CenterB - CenterA), falling back deterministically to
// kDefaultSeparationNormal (+Y) when shape centers coincide.
[[nodiscard]] SGJKResult IntersectGJK(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKConfig& _oConfig = SGJKConfig{}) noexcept;

// Untransformed (world-space) convex hull views.
[[nodiscard]] SGJKResult IntersectGJK(
    const SConvexHullView& _oHullA,
    const SConvexHullView& _oHullB,
    const SGJKConfig& _oConfig = SGJKConfig{}) noexcept;

// Transformed convex hull views (supports rigid pose + non-negative local scale).
[[nodiscard]] SGJKResult IntersectGJK(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oConfig = SGJKConfig{}) noexcept;

// Inline fixed-capacity SConvexHull convenience overloads (zero heap allocation).
[[nodiscard]] SGJKResult IntersectGJK(
    const SConvexHull& _oHullA,
    const SConvexHull& _oHullB,
    const SGJKConfig& _oConfig = SGJKConfig{}) noexcept;

[[nodiscard]] SGJKResult IntersectGJK(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oConfig = SGJKConfig{}) noexcept;

// Mixed ConvexHull <-> Analytical Primitive (Sphere / AABB / Capsule) overloads.
[[nodiscard]] SGJKResult IntersectGJK(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SCollisionPrimitive& _oPrimitiveB,
    const SGJKConfig& _oConfig = SGJKConfig{}) noexcept;

[[nodiscard]] SGJKResult IntersectGJK(
    const SCollisionPrimitive& _oPrimitiveA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oConfig = SGJKConfig{}) noexcept;

// Fast boolean intersection wrappers (disable closest-point refinement on separated shapes for
// immediate exit on the first strict separating hyperplane).
[[nodiscard]] bool TestGJK(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB) noexcept;

[[nodiscard]] bool TestGJK(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB) noexcept;

[[nodiscard]] bool TestGJK(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB) noexcept;

} // namespace physics
