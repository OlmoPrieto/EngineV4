#pragma once

#include "core/math/Vec3.h"

#include <cstdint>
#include <type_traits>

namespace physics
{

// Maximum contact points stored inline in a single narrowphase manifold (zero heap allocation).
inline constexpr uint32_t kMaxManifoldPoints = 4u;

// Tolerance used for tangent/grazing contact checks and near-zero geometric thresholds.
inline constexpr float kContactEpsilon = 1.0e-5f;

// Squared distance threshold below which two centers or closest points are treated as
// coincident, falling back deterministically to kDefaultSeparationNormal.
inline constexpr float kDegenerateAxisEpsilonSq = 1.0e-12f;

// Deterministic unit separation normal used when shapes have coincident centers or
// completely degenerate separation vectors (Right-Handed Y-Up: +Y).
inline constexpr core::math::Vec3 kDefaultSeparationNormal = core::math::Vec3::UnitY();

// Single world-space contact point belonging to a SContactManifold.
//
// Geometric invariants (for manifold unit normal N pointing A -> B):
// - m_fPenetration >= 0.0f (> 0.0f on proper overlap, == 0.0f on exact tangent contact).
// - m_v3PositionOnA lies on the surface of primitive A (deepest penetrating point of A).
// - m_v3PositionOnB lies on the surface of primitive B (deepest penetrating point of B).
// - Separating B from A moves B by +(N * m_fPenetration) and A by -(N * m_fPenetration).
// - Dot(m_v3PositionOnA - m_v3PositionOnB, N) ~= m_fPenetration.
// - m_v3WorldPosition = 0.5f * (m_v3PositionOnA + m_v3PositionOnB).
struct alignas(16) SContactPoint
{
  core::math::Vec3 m_v3PositionOnA = core::math::Vec3::Zero();
  float m_fPenetration = 0.0f;

  core::math::Vec3 m_v3PositionOnB = core::math::Vec3::Zero();
  uint32_t m_uFeatureId = 0u;

  core::math::Vec3 m_v3WorldPosition = core::math::Vec3::Zero();
  uint32_t m_uReserved = 0u;

  constexpr SContactPoint() noexcept = default;

  constexpr SContactPoint(
      const core::math::Vec3& _v3PositionOnA,
      const core::math::Vec3& _v3PositionOnB,
      const core::math::Vec3& _v3WorldPosition,
      float _fPenetration,
      uint32_t _uFeatureId = 0u) noexcept
    : m_v3PositionOnA(_v3PositionOnA)
    , m_fPenetration(_fPenetration)
    , m_v3PositionOnB(_v3PositionOnB)
    , m_uFeatureId(_uFeatureId)
    , m_v3WorldPosition(_v3WorldPosition)
    , m_uReserved(0u)
  {
  }
};

using ContactPoint = SContactPoint;

static_assert(sizeof(SContactPoint) == 48, "SContactPoint must be 48 bytes.");
static_assert(alignof(SContactPoint) == 16, "SContactPoint must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SContactPoint>,
              "SContactPoint must be trivially copyable.");
static_assert(std::is_standard_layout_v<SContactPoint>,
              "SContactPoint must have standard layout.");

// Fixed-capacity contact manifold between two primitives A and B.
// - Zero dynamic allocations (inline array of up to kMaxManifoldPoints = 4 points).
// - Trivially copyable and 16-byte aligned for cache-friendly solver batches (F4-04b).
// - Unified normal convention across all narrowphase pairs:
//     m_v3Normal is always a unit vector pointing from A -> B.
//     To resolve overlap, displace B by +m_v3Normal and A by -m_v3Normal.
struct alignas(16) SContactManifold
{
  // Shared unit contact normal pointing from A -> B (Zero when m_uPointCount == 0).
  core::math::Vec3 m_v3Normal = core::math::Vec3::Zero();
  uint32_t m_uPointCount = 0u;

  SContactPoint m_aPoints[kMaxManifoldPoints];

  constexpr SContactManifold() noexcept = default;

  constexpr void Clear() noexcept
  {
    m_v3Normal = core::math::Vec3::Zero();
    m_uPointCount = 0u;
  }

  [[nodiscard]] constexpr bool HasContact() const noexcept
  {
    return m_uPointCount > 0u;
  }

  [[nodiscard]] constexpr bool IsEmpty() const noexcept
  {
    return m_uPointCount == 0u;
  }

  // Appends a contact point if capacity remains. Returns false if the manifold is full.
  constexpr bool AddPoint(const SContactPoint& _oPoint) noexcept
  {
    if (m_uPointCount >= kMaxManifoldPoints)
    {
      return false;
    }

    m_aPoints[m_uPointCount] = _oPoint;
    ++m_uPointCount;
    return true;
  }

  // Returns the maximum penetration depth across all active points (0.0f if empty).
  [[nodiscard]] constexpr float GetDeepestPenetration() const noexcept
  {
    float fMaxDepth = 0.0f;
    for (uint32_t uIdx = 0u; uIdx < m_uPointCount; ++uIdx)
    {
      if (m_aPoints[uIdx].m_fPenetration > fMaxDepth)
      {
        fMaxDepth = m_aPoints[uIdx].m_fPenetration;
      }
    }
    return fMaxDepth;
  }

  // Swaps A and B roles in-place: negates m_v3Normal and swaps m_v3PositionOnA <-> m_v3PositionOnB
  // on every active contact point while preserving m_fPenetration and m_v3WorldPosition.
  constexpr void Flip() noexcept
  {
    m_v3Normal.m_fX = -m_v3Normal.m_fX;
    m_v3Normal.m_fY = -m_v3Normal.m_fY;
    m_v3Normal.m_fZ = -m_v3Normal.m_fZ;

    for (uint32_t uIdx = 0u; uIdx < m_uPointCount; ++uIdx)
    {
      const core::math::Vec3 v3Temp = m_aPoints[uIdx].m_v3PositionOnA;
      m_aPoints[uIdx].m_v3PositionOnA = m_aPoints[uIdx].m_v3PositionOnB;
      m_aPoints[uIdx].m_v3PositionOnB = v3Temp;
    }
  }
};

using ContactManifold = SContactManifold;

static_assert(sizeof(SContactManifold) == 208,
              "SContactManifold must be 208 bytes (16B header + 4 * 48B points).");
static_assert(alignof(SContactManifold) == 16, "SContactManifold must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SContactManifold>,
              "SContactManifold must be trivially copyable.");
static_assert(std::is_standard_layout_v<SContactManifold>,
              "SContactManifold must have standard layout.");

} // namespace physics
