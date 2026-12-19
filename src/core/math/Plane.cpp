#include "core/math/Plane.h"

#include <cmath>

namespace core::math
{

Plane Plane::FromPointNormal(const Vec3& _v3Point, const Vec3& _v3Normal) noexcept
{
  const Vec3 v3UnitNormal = _v3Normal.Normalize();
  return Plane(v3UnitNormal, -Dot(v3UnitNormal, _v3Point));
}

Plane Plane::FromPoints(const Vec3& _v3A, const Vec3& _v3B, const Vec3& _v3C) noexcept
{
  const Vec3 v3Normal = Cross(_v3B - _v3A, _v3C - _v3A).Normalize();
  return Plane(v3Normal, -Dot(v3Normal, _v3A));
}

Plane Plane::Normalize() const noexcept
{
  const float fLenSq = m_v3Normal.LengthSquared();
  if (fLenSq <= kNormalizeEpsilon * kNormalizeEpsilon)
  {
    return *this;
  }
  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  return Plane(m_v3Normal * fInvLen, m_fDistance * fInvLen);
}

float Plane::SignedDistance(const Vec3& _v3Point) const noexcept
{
  return Dot(m_v3Normal, _v3Point) + m_fDistance;
}

Plane Normalize(const Plane& _oPlane) noexcept
{
  return _oPlane.Normalize();
}

bool NearlyEqual(const Plane& _oLhs, const Plane& _oRhs, float _fEpsilon) noexcept
{
  return NearlyEqual(_oLhs.m_v3Normal, _oRhs.m_v3Normal, _fEpsilon) &&
         NearlyEqual(_oLhs.m_fDistance, _oRhs.m_fDistance, _fEpsilon);
}

} // namespace core::math
