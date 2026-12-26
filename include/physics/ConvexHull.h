#pragma once

#include "core/math/AABB.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"

#include <cstdint>
#include <type_traits>

namespace physics
{

// Maximum inline vertex count stored in a fixed-capacity SConvexHull (zero heap allocation).
// Arbitrary larger convex vertex buffers are supported without copying via SConvexHullView.
inline constexpr uint32_t kMaxConvexHullVertices = 64u;

// Default welding distance used when deduplicating input point clouds in SConvexHull::FromPoints.
inline constexpr float kConvexVertexWeldEpsilon = 1.0e-5f;

// Sentinel support vertex/feature identifier for smooth analytical shapes (e.g. spheres).
inline constexpr uint32_t kInvalidSupportVertexId = 0xFFFFFFFFu;

// Rigid + non-negative local-scale transform placing a local-space convex hull in world space
// (Right-Handed Y-Up):
//   P_world = m_v3Position + Normalize(m_qRotation).Rotate(m_v3Scale * P_local)
//
// Adjoint support invariance:
//   For any world direction d and diagonal scale S, <R(S * p), d> == <p, S * (R^T * d)>.
//   Mapping d_local = m_v3Scale * Normalize(m_qRotation).Conjugate().Rotate(d) therefore
//   yields the exact world-space support vertex without transforming the entire vertex array.
struct alignas(16) SConvexTransform
{
  core::math::Quat m_qRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  float m_fReserved0 = 0.0f;
  core::math::Vec3 m_v3Scale = core::math::Vec3::One();
  float m_fReserved1 = 0.0f;

  constexpr SConvexTransform() noexcept = default;

  constexpr SConvexTransform(
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation,
      const core::math::Vec3& _v3Scale = core::math::Vec3::One()) noexcept
    : m_qRotation(_qRotation)
    , m_v3Position(_v3Position)
    , m_fReserved0(0.0f)
    , m_v3Scale(_v3Scale)
    , m_fReserved1(0.0f)
  {
  }

  [[nodiscard]] static constexpr SConvexTransform Identity() noexcept
  {
    return SConvexTransform{};
  }

  [[nodiscard]] static constexpr SConvexTransform FromPosition(
      const core::math::Vec3& _v3Position) noexcept
  {
    return SConvexTransform(_v3Position, core::math::Quat::Identity(), core::math::Vec3::One());
  }

  [[nodiscard]] static SConvexTransform FromPositionRotation(
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation) noexcept;

  [[nodiscard]] static SConvexTransform FromTRS(
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation,
      const core::math::Vec3& _v3Scale) noexcept;

  // Returns true iff position, rotation, and scale are finite, rotation has non-zero norm
  // (LengthSquared > kNormalizeEpsilon^2), and all scale components are >= 0.0f.
  [[nodiscard]] bool IsValid() const noexcept;

  // Transforms _v3LocalPoint to world space using the normalized unit rotation quaternion.
  [[nodiscard]] core::math::Vec3 TransformPoint(
      const core::math::Vec3& _v3LocalPoint) const noexcept;

  // Maps a world-space support direction into local vertex-dot-product space:
  //   d_local = m_v3Scale * (q_unit^* * _v3WorldDirection).
  // Uses the exact same unit quaternion as TransformPoint() to preserve machine-precision
  // adjoint duality <TransformPoint(p) - m_v3Position, d_world> == <p, d_local>.
  [[nodiscard]] core::math::Vec3 InverseTransformSupportDirection(
      const core::math::Vec3& _v3WorldDirection) const noexcept;

  [[nodiscard]] bool operator==(const SConvexTransform& _oRhs) const noexcept;
  [[nodiscard]] bool operator!=(const SConvexTransform& _oRhs) const noexcept;
};

using ConvexTransform = SConvexTransform;

static_assert(sizeof(SConvexTransform) == 48, "SConvexTransform must be 48 bytes.");
static_assert(alignof(SConvexTransform) == 16, "SConvexTransform must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SConvexTransform>,
              "SConvexTransform must be trivially copyable.");
static_assert(std::is_standard_layout_v<SConvexTransform>,
              "SConvexTransform must have standard layout.");

// Non-owning, zero-allocation contiguous view over a convex hull's local-space vertex cloud.
// - Hot-path friendly: references vertices owned by SConvexHull, MeshAsset, or SoA physics pools.
// - Because a linear functional over conv(P) attains its maximum at an extreme point of P,
//   any finite non-empty point set P defines a valid convex hull for GJK/EPA support queries.
// - Deterministic tie-breaking: support scans [0 .. m_uVertexCount - 1] in ascending order and
//   updates strictly on '>', guaranteeing repeatable vertex indices across platforms/threads.
struct alignas(16) SConvexHullView
{
  const core::math::Vec3* m_pVertices = nullptr;
  uint32_t m_uVertexCount = 0u;
  float m_fMargin = 0.0f;
  core::math::Vec3 m_v3Centroid = core::math::Vec3::Zero();
  uint32_t m_uReserved = 0u;

  constexpr SConvexHullView() noexcept = default;

  constexpr SConvexHullView(
      const core::math::Vec3* _pVertices,
      uint32_t _uVertexCount,
      const core::math::Vec3& _v3Centroid,
      float _fMargin = 0.0f) noexcept
    : m_pVertices(_pVertices)
    , m_uVertexCount(_uVertexCount)
    , m_fMargin(_fMargin)
    , m_v3Centroid(_v3Centroid)
    , m_uReserved(0u)
  {
  }

  // Builds a view from a contiguous vertex slice and computes m_v3Centroid as the arithmetic mean.
  // Returns an empty/invalid view if _pVertices == nullptr, _uVertexCount == 0, _fMargin < 0,
  // or any input coordinate is non-finite.
  [[nodiscard]] static SConvexHullView FromVertices(
      const core::math::Vec3* _pVertices,
      uint32_t _uVertexCount,
      float _fMargin = 0.0f) noexcept;

  // Returns true iff m_pVertices != nullptr, m_uVertexCount >= 1, m_fMargin is finite and >= 0.0f,
  // m_v3Centroid is finite, and all vertex coordinates are finite.
  [[nodiscard]] bool IsValid() const noexcept;

  // Computes the local-space support point along _v3LocalDirection (including m_fMargin if > 0).
  // Writes the winning vertex index [0 .. m_uVertexCount - 1] to *_puOutVertexId when non-null.
  [[nodiscard]] core::math::Vec3 ComputeLocalSupport(
      const core::math::Vec3& _v3LocalDirection,
      uint32_t* _puOutVertexId = nullptr) const noexcept;

  // Computes the world-space support point under _oTransform along _v3WorldDirection.
  // m_fMargin (if > 0) is applied isotropically in world space along Normalize(_v3WorldDirection),
  // falling back deterministically to kDefaultSeparationNormal (+Y) on a near-zero direction.
  [[nodiscard]] core::math::Vec3 ComputeWorldSupport(
      const SConvexTransform& _oTransform,
      const core::math::Vec3& _v3WorldDirection,
      uint32_t* _puOutVertexId = nullptr) const noexcept;

  // Computes the tight local-space AABB expanded by m_fMargin.
  [[nodiscard]] SAABB ComputeLocalBounds() const noexcept;

  // Computes the tight world-space AABB of the transformed hull expanded by m_fMargin.
  [[nodiscard]] SAABB ComputeWorldBounds(const SConvexTransform& _oTransform) const noexcept;
};

using ConvexHullView = SConvexHullView;

static_assert(sizeof(SConvexHullView) == 32, "SConvexHullView must be 32 bytes.");
static_assert(alignof(SConvexHullView) == 16, "SConvexHullView must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SConvexHullView>,
              "SConvexHullView must be trivially copyable.");
static_assert(std::is_standard_layout_v<SConvexHullView>,
              "SConvexHullView must have standard layout.");

// Self-contained, fixed-capacity convex hull collider with zero dynamic memory allocations.
// Suitable for inline storage in ResourcePool/SoA collider arrays and stack-allocated unit tests.
struct alignas(16) SConvexHull
{
  core::math::Vec3 m_av3Vertices[kMaxConvexHullVertices] = {};
  SAABB m_oLocalBounds;
  core::math::Vec3 m_v3Centroid = core::math::Vec3::Zero();
  uint32_t m_uVertexCount = 0u;
  float m_fMargin = 0.0f;
  uint32_t m_uReserved = 0u;

  constexpr SConvexHull() noexcept = default;

  // Builds a convex hull from an arbitrary point cloud:
  // - Rejects null/empty inputs, negative/non-finite margin, or any NaN/Inf point (returns invalid hull).
  // - Welds near-duplicate vertices within _fWeldEpsilon.
  // - If unique points exceed kMaxConvexHullVertices, deterministically selects an extremal
  //   64-vertex subset (26 cardinal/diagonal directions + furthest-point sampling) without heap allocation.
  [[nodiscard]] static SConvexHull FromPoints(
      const core::math::Vec3* _pPoints,
      uint32_t _uCount,
      float _fMargin = 0.0f,
      float _fWeldEpsilon = kConvexVertexWeldEpsilon) noexcept;

  // Builds an origin-centered box hull [-HalfExtents, +HalfExtents] (up to 8 welded vertices).
  // Supports zero half-extents on 1..3 axes (planar quad, line segment, or point hull);
  // returns an invalid hull if any half-extent is negative or non-finite.
  [[nodiscard]] static SConvexHull MakeBox(
      const core::math::Vec3& _v3HalfExtents,
      float _fMargin = 0.0f) noexcept;

  // Builds a convex hull from 4 vertices (welding duplicates if degenerate).
  [[nodiscard]] static SConvexHull MakeTetrahedron(
      const core::math::Vec3& _v3A,
      const core::math::Vec3& _v3B,
      const core::math::Vec3& _v3C,
      const core::math::Vec3& _v3D,
      float _fMargin = 0.0f) noexcept;

  [[nodiscard]] bool IsValid() const noexcept;

  // Borrows a non-owning view over this hull's inline vertex buffer.
  // Rvalue overload is deleted to prevent dangling views to temporary SConvexHull instances.
  [[nodiscard]] SConvexHullView GetView() const& noexcept;
  SConvexHullView GetView() && = delete;

  [[nodiscard]] SAABB ComputeLocalBounds() const noexcept;
  [[nodiscard]] SAABB ComputeWorldBounds(const SConvexTransform& _oTransform) const noexcept;

  [[nodiscard]] core::math::Vec3 ComputeLocalSupport(
      const core::math::Vec3& _v3LocalDirection,
      uint32_t* _puOutVertexId = nullptr) const noexcept;

  [[nodiscard]] core::math::Vec3 ComputeWorldSupport(
      const SConvexTransform& _oTransform,
      const core::math::Vec3& _v3WorldDirection,
      uint32_t* _puOutVertexId = nullptr) const noexcept;
};

using ConvexHull = SConvexHull;

static_assert(sizeof(SConvexHull) == 816, "SConvexHull must be 816 bytes.");
static_assert(alignof(SConvexHull) == 16, "SConvexHull must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SConvexHull>,
              "SConvexHull must be trivially copyable.");
static_assert(std::is_standard_layout_v<SConvexHull>,
              "SConvexHull must have standard layout.");

// Stack-friendly bundle pairing a non-owning SConvexHullView with its world SConvexTransform.
struct alignas(16) STransformedConvexHull
{
  SConvexHullView m_oHull;
  SConvexTransform m_oTransform;

  constexpr STransformedConvexHull() noexcept = default;

  constexpr STransformedConvexHull(
      const SConvexHullView& _oHull,
      const SConvexTransform& _oTransform = SConvexTransform::Identity()) noexcept
    : m_oHull(_oHull)
    , m_oTransform(_oTransform)
  {
  }

  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] core::math::Vec3 GetWorldCenter() const noexcept;
  [[nodiscard]] SAABB ComputeBounds() const noexcept;

  [[nodiscard]] core::math::Vec3 ComputeSupport(
      const core::math::Vec3& _v3WorldDirection,
      uint32_t* _puOutVertexId = nullptr) const noexcept;
};

using TransformedConvexHull = STransformedConvexHull;

static_assert(sizeof(STransformedConvexHull) == 80, "STransformedConvexHull must be 80 bytes.");
static_assert(alignof(STransformedConvexHull) == 16,
              "STransformedConvexHull must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<STransformedConvexHull>,
              "STransformedConvexHull must be trivially copyable.");
static_assert(std::is_standard_layout_v<STransformedConvexHull>,
              "STransformedConvexHull must have standard layout.");

// Non-virtual, zero-heap support mapping callback signature used by GJK (F4-03a) and EPA (F4-03b).
// Contract:
// - Returns the world-space point x in Shape maximizing Dot(x, _v3WorldDirection).
// - _v3WorldDirection is finite and need not be pre-normalized.
// - If _puOutVertexId != nullptr, writes a deterministic feature/vertex index (or
//   kInvalidSupportVertexId for smooth analytical surfaces such as spheres).
using ConvexSupportFn = core::math::Vec3 (*)(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept;

// Type-erased, non-virtual convex support proxy (zero RTTI, zero vtables, zero heap).
// Lifetime invariant: m_pShapeContext borrows the underlying shape for the duration of the
// narrowphase query and must never outlive the referenced lvalue shape.
struct alignas(16) SConvexSupportProxy
{
  ConvexSupportFn m_pfncSupport = nullptr;
  const void* m_pShapeContext = nullptr;
  core::math::Vec3 m_v3Center = core::math::Vec3::Zero();
  bool m_bIsValid = false;
  uint8_t m_auReserved[3] = {};

  constexpr SConvexSupportProxy() noexcept = default;

  constexpr SConvexSupportProxy(
      ConvexSupportFn _pfncSupport,
      const void* _pShapeContext,
      const core::math::Vec3& _v3Center,
      bool _bIsValid = true) noexcept
    : m_pfncSupport(_pfncSupport)
    , m_pShapeContext(_pShapeContext)
    , m_v3Center(_v3Center)
    , m_bIsValid(_bIsValid)
  {
  }

  [[nodiscard]] bool IsValid() const noexcept;

  [[nodiscard]] core::math::Vec3 ComputeSupport(
      const core::math::Vec3& _v3WorldDirection,
      uint32_t* _puOutVertexId = nullptr) const noexcept;
};

using ConvexSupportProxy = SConvexSupportProxy;

static_assert(sizeof(SConvexSupportProxy) == 32, "SConvexSupportProxy must be 32 bytes.");
static_assert(alignof(SConvexSupportProxy) == 16,
              "SConvexSupportProxy must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SConvexSupportProxy>,
              "SConvexSupportProxy must be trivially copyable.");
static_assert(std::is_standard_layout_v<SConvexSupportProxy>,
              "SConvexSupportProxy must have standard layout.");

// Support proxy factories for convex hulls and analytical narrowphase primitives.
// Rvalue overloads are explicitly deleted to prevent dangling m_pShapeContext pointers at compile time.
[[nodiscard]] SConvexSupportProxy MakeSupportProxy(const SConvexHullView& _oWorldHull) noexcept;
SConvexSupportProxy MakeSupportProxy(SConvexHullView&&) = delete;

[[nodiscard]] SConvexSupportProxy MakeSupportProxy(const SConvexHull& _oWorldHull) noexcept;
SConvexSupportProxy MakeSupportProxy(SConvexHull&&) = delete;

[[nodiscard]] SConvexSupportProxy MakeSupportProxy(
    const STransformedConvexHull& _oTransformedHull) noexcept;
SConvexSupportProxy MakeSupportProxy(STransformedConvexHull&&) = delete;

[[nodiscard]] SConvexSupportProxy MakeSupportProxy(const SSphere& _oSphere) noexcept;
SConvexSupportProxy MakeSupportProxy(SSphere&&) = delete;

[[nodiscard]] SConvexSupportProxy MakeSupportProxy(const SAABB& _oBox) noexcept;
SConvexSupportProxy MakeSupportProxy(SAABB&&) = delete;

[[nodiscard]] SConvexSupportProxy MakeSupportProxy(const SCapsule& _oCapsule) noexcept;
SConvexSupportProxy MakeSupportProxy(SCapsule&&) = delete;

[[nodiscard]] SConvexSupportProxy MakeSupportProxy(const SCollisionPrimitive& _oPrimitive) noexcept;
SConvexSupportProxy MakeSupportProxy(SCollisionPrimitive&&) = delete;

} // namespace physics
