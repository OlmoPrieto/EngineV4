#pragma once

#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Vec3.h"

namespace core::math
{

struct AABB
{
  Vec3 m_v3Min;
  Vec3 m_v3Max;

  constexpr AABB() noexcept
    : m_v3Min(0.0f, 0.0f, 0.0f)
    , m_v3Max(0.0f, 0.0f, 0.0f)
  {
  }

  constexpr AABB(const Vec3& _v3Min, const Vec3& _v3Max) noexcept
    : m_v3Min(_v3Min)
    , m_v3Max(_v3Max)
  {
  }

  // Returns an inverted AABB (+inf, -inf) suitable as an accumulator seed for Expand().
  [[nodiscard]] static AABB Empty() noexcept;
  [[nodiscard]] static AABB FromMinMax(const Vec3& _v3Min, const Vec3& _v3Max) noexcept;
  [[nodiscard]] static AABB FromCenterExtents(const Vec3& _v3Center, const Vec3& _v3HalfExtents) noexcept;

  [[nodiscard]] Vec3 Center() const noexcept;
  [[nodiscard]] Vec3 Extents() const noexcept;
  [[nodiscard]] Vec3 Size() const noexcept;
  [[nodiscard]] float SurfaceArea() const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;

  void Expand(const Vec3& _v3Point) noexcept;
  void Expand(const AABB& _oOther) noexcept;

  [[nodiscard]] static AABB Merge(const AABB& _oLhs, const AABB& _oRhs) noexcept;

  [[nodiscard]] bool Contains(const Vec3& _v3Point) const noexcept;
  [[nodiscard]] bool Contains(const AABB& _oOther) const noexcept;
  [[nodiscard]] bool Intersects(const AABB& _oOther) const noexcept;

  [[nodiscard]] AABB Transform(const Mat4& _m4Transform) const noexcept;

  [[nodiscard]] bool operator==(const AABB& _oRhs) const noexcept;
  [[nodiscard]] bool operator!=(const AABB& _oRhs) const noexcept;
};

static_assert(sizeof(AABB) == 24, "AABB must be tightly packed to 24 bytes.");
static_assert(alignof(AABB) == 4, "AABB alignment must be 4 bytes.");

[[nodiscard]] bool NearlyEqual(const AABB& _oLhs, const AABB& _oRhs, float _fEpsilon = kEpsilon) noexcept;

} // namespace core::math
