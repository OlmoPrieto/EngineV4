#include "core/math/AABB.h"

#include <limits>

namespace core::math
{

AABB AABB::Empty() noexcept
{
  constexpr float fInf = std::numeric_limits<float>::infinity();
  return AABB(Vec3(fInf), Vec3(-fInf));
}

AABB AABB::FromMinMax(const Vec3& _v3Min, const Vec3& _v3Max) noexcept
{
  return AABB(_v3Min, _v3Max);
}

AABB AABB::FromCenterExtents(const Vec3& _v3Center, const Vec3& _v3HalfExtents) noexcept
{
  return AABB(_v3Center - _v3HalfExtents, _v3Center + _v3HalfExtents);
}

Vec3 AABB::Center() const noexcept
{
  return (m_v3Min + m_v3Max) * 0.5f;
}

Vec3 AABB::Extents() const noexcept
{
  return (m_v3Max - m_v3Min) * 0.5f;
}

Vec3 AABB::Size() const noexcept
{
  return m_v3Max - m_v3Min;
}

float AABB::SurfaceArea() const noexcept
{
  if (!IsValid())
  {
    return 0.0f;
  }
  const Vec3 v3Size = Size();
  return 2.0f * (v3Size.m_fX * v3Size.m_fY + v3Size.m_fY * v3Size.m_fZ + v3Size.m_fZ * v3Size.m_fX);
}

bool AABB::IsValid() const noexcept
{
  return (m_v3Min.m_fX <= m_v3Max.m_fX) &&
         (m_v3Min.m_fY <= m_v3Max.m_fY) &&
         (m_v3Min.m_fZ <= m_v3Max.m_fZ);
}

void AABB::Expand(const Vec3& _v3Point) noexcept
{
  m_v3Min = Min(m_v3Min, _v3Point);
  m_v3Max = Max(m_v3Max, _v3Point);
}

void AABB::Expand(const AABB& _oOther) noexcept
{
  m_v3Min = Min(m_v3Min, _oOther.m_v3Min);
  m_v3Max = Max(m_v3Max, _oOther.m_v3Max);
}

AABB AABB::Merge(const AABB& _oLhs, const AABB& _oRhs) noexcept
{
  return AABB(
    Min(_oLhs.m_v3Min, _oRhs.m_v3Min),
    Max(_oLhs.m_v3Max, _oRhs.m_v3Max));
}

bool AABB::Contains(const Vec3& _v3Point) const noexcept
{
  return (_v3Point.m_fX >= m_v3Min.m_fX && _v3Point.m_fX <= m_v3Max.m_fX) &&
         (_v3Point.m_fY >= m_v3Min.m_fY && _v3Point.m_fY <= m_v3Max.m_fY) &&
         (_v3Point.m_fZ >= m_v3Min.m_fZ && _v3Point.m_fZ <= m_v3Max.m_fZ);
}

bool AABB::Contains(const AABB& _oOther) const noexcept
{
  if (!IsValid() || !_oOther.IsValid())
  {
    return false;
  }
  return (_oOther.m_v3Min.m_fX >= m_v3Min.m_fX && _oOther.m_v3Max.m_fX <= m_v3Max.m_fX) &&
         (_oOther.m_v3Min.m_fY >= m_v3Min.m_fY && _oOther.m_v3Max.m_fY <= m_v3Max.m_fY) &&
         (_oOther.m_v3Min.m_fZ >= m_v3Min.m_fZ && _oOther.m_v3Max.m_fZ <= m_v3Max.m_fZ);
}

bool AABB::Intersects(const AABB& _oOther) const noexcept
{
  if (!IsValid() || !_oOther.IsValid())
  {
    return false;
  }
  return (m_v3Min.m_fX <= _oOther.m_v3Max.m_fX && m_v3Max.m_fX >= _oOther.m_v3Min.m_fX) &&
         (m_v3Min.m_fY <= _oOther.m_v3Max.m_fY && m_v3Max.m_fY >= _oOther.m_v3Min.m_fY) &&
         (m_v3Min.m_fZ <= _oOther.m_v3Max.m_fZ && m_v3Max.m_fZ >= _oOther.m_v3Min.m_fZ);
}

AABB AABB::Transform(const Mat4& _m4Transform) const noexcept
{
  if (!IsValid())
  {
    return *this;
  }

  const bool bIsAffine =
    (_m4Transform(0u, 3u) == 0.0f) &&
    (_m4Transform(1u, 3u) == 0.0f) &&
    (_m4Transform(2u, 3u) == 0.0f) &&
    (_m4Transform(3u, 3u) == 1.0f);

  if (bIsAffine)
  {
    // Arvo's method for affine transformations.
    Vec3 v3NewMin = _m4Transform[3].XYZ();
    Vec3 v3NewMax = v3NewMin;

    for (uint32_t uRow = 0u; uRow < 3u; ++uRow)
    {
      for (uint32_t uCol = 0u; uCol < 3u; ++uCol)
      {
        const float fElem = _m4Transform(uCol, uRow);
        const float fA = fElem * m_v3Min[uCol];
        const float fB = fElem * m_v3Max[uCol];
        v3NewMin[uRow] += Min(fA, fB);
        v3NewMax[uRow] += Max(fA, fB);
      }
    }

    return AABB(v3NewMin, v3NewMax);
  }

  AABB oResult = AABB::Empty();
  for (uint32_t uCorner = 0u; uCorner < 8u; ++uCorner)
  {
    const Vec3 v3Corner(
      ((uCorner & 1u) != 0u) ? m_v3Max.m_fX : m_v3Min.m_fX,
      ((uCorner & 2u) != 0u) ? m_v3Max.m_fY : m_v3Min.m_fY,
      ((uCorner & 4u) != 0u) ? m_v3Max.m_fZ : m_v3Min.m_fZ);
    oResult.Expand(_m4Transform.TransformPoint(v3Corner));
  }
  return oResult;
}

bool AABB::operator==(const AABB& _oRhs) const noexcept
{
  return (m_v3Min == _oRhs.m_v3Min) && (m_v3Max == _oRhs.m_v3Max);
}

bool AABB::operator!=(const AABB& _oRhs) const noexcept
{
  return !(*this == _oRhs);
}

bool NearlyEqual(const AABB& _oLhs, const AABB& _oRhs, float _fEpsilon) noexcept
{
  return NearlyEqual(_oLhs.m_v3Min, _oRhs.m_v3Min, _fEpsilon) &&
         NearlyEqual(_oLhs.m_v3Max, _oRhs.m_v3Max, _fEpsilon);
}

} // namespace core::math
