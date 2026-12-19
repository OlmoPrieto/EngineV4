#pragma once

#include "core/math/MathCommon.h"
#include "core/math/Vec3.h"

namespace core::math
{

// 3D plane defined by the implicit equation: Dot(m_v3Normal, P) + m_fDistance = 0.
struct alignas(16) Plane
{
  Vec3 m_v3Normal;
  float m_fDistance;

  constexpr Plane() noexcept
    : m_v3Normal(0.0f, 1.0f, 0.0f)
    , m_fDistance(0.0f)
  {
  }

  constexpr Plane(const Vec3& _v3Normal, float _fDistance) noexcept
    : m_v3Normal(_v3Normal)
    , m_fDistance(_fDistance)
  {
  }

  constexpr Plane(float _fA, float _fB, float _fC, float _fD) noexcept
    : m_v3Normal(_fA, _fB, _fC)
    , m_fDistance(_fD)
  {
  }

  [[nodiscard]] static Plane FromPointNormal(const Vec3& _v3Point, const Vec3& _v3Normal) noexcept;

  // Builds a normalized plane from 3 counter-clockwise points (Right-Handed).
  [[nodiscard]] static Plane FromPoints(const Vec3& _v3A, const Vec3& _v3B, const Vec3& _v3C) noexcept;

  [[nodiscard]] Plane Normalize() const noexcept;
  [[nodiscard]] float SignedDistance(const Vec3& _v3Point) const noexcept;
};

static_assert(sizeof(Plane) == 16, "Plane must be 16 bytes for SIMD culling.");
static_assert(alignof(Plane) == 16, "Plane must be 16-byte aligned.");

[[nodiscard]] Plane Normalize(const Plane& _oPlane) noexcept;
[[nodiscard]] bool NearlyEqual(const Plane& _oLhs, const Plane& _oRhs, float _fEpsilon = kEpsilon) noexcept;

} // namespace core::math
