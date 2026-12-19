#include "core/math/Frustum.h"

#include <cassert>

namespace core::math
{

Frustum Frustum::FromViewProj(const Mat4& _m4ViewProj, bool _bNormalizePlanes) noexcept
{
  const Vec4 v4Row0 = _m4ViewProj.Row(0u);
  const Vec4 v4Row1 = _m4ViewProj.Row(1u);
  const Vec4 v4Row2 = _m4ViewProj.Row(2u);
  const Vec4 v4Row3 = _m4ViewProj.Row(3u);

  const Vec4 v4Left = v4Row3 + v4Row0;
  const Vec4 v4Right = v4Row3 - v4Row0;
  const Vec4 v4Bottom = v4Row3 + v4Row1;
  const Vec4 v4Top = v4Row3 - v4Row1;
  const Vec4 v4Near = v4Row3 - v4Row2;
  const Vec4 v4Far = v4Row2;

  Frustum oFrustum;
  oFrustum.m_aoPlanes[static_cast<uint32_t>(EFrustumPlane::Left)] = Plane(v4Left.XYZ(), v4Left.m_fW);
  oFrustum.m_aoPlanes[static_cast<uint32_t>(EFrustumPlane::Right)] = Plane(v4Right.XYZ(), v4Right.m_fW);
  oFrustum.m_aoPlanes[static_cast<uint32_t>(EFrustumPlane::Bottom)] = Plane(v4Bottom.XYZ(), v4Bottom.m_fW);
  oFrustum.m_aoPlanes[static_cast<uint32_t>(EFrustumPlane::Top)] = Plane(v4Top.XYZ(), v4Top.m_fW);
  oFrustum.m_aoPlanes[static_cast<uint32_t>(EFrustumPlane::Near)] = Plane(v4Near.XYZ(), v4Near.m_fW);
  oFrustum.m_aoPlanes[static_cast<uint32_t>(EFrustumPlane::Far)] = Plane(v4Far.XYZ(), v4Far.m_fW);

  if (_bNormalizePlanes)
  {
    for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(EFrustumPlane::Count); ++uIdx)
    {
      oFrustum.m_aoPlanes[uIdx] = oFrustum.m_aoPlanes[uIdx].Normalize();
    }
  }

  return oFrustum;
}

const Plane& Frustum::GetPlane(EFrustumPlane _ePlane) const noexcept
{
  const uint32_t uIdx = static_cast<uint32_t>(_ePlane);
  assert(uIdx < static_cast<uint32_t>(EFrustumPlane::Count));
  return m_aoPlanes[uIdx];
}

Plane& Frustum::GetPlane(EFrustumPlane _ePlane) noexcept
{
  const uint32_t uIdx = static_cast<uint32_t>(_ePlane);
  assert(uIdx < static_cast<uint32_t>(EFrustumPlane::Count));
  return m_aoPlanes[uIdx];
}

bool Frustum::ContainsPoint(const Vec3& _v3Point) const noexcept
{
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(EFrustumPlane::Count); ++uIdx)
  {
    if (m_aoPlanes[uIdx].SignedDistance(_v3Point) < 0.0f)
    {
      return false;
    }
  }
  return true;
}

bool Frustum::IntersectsSphere(const Vec3& _v3Center, float _fRadius) const noexcept
{
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(EFrustumPlane::Count); ++uIdx)
  {
    if (m_aoPlanes[uIdx].SignedDistance(_v3Center) < -_fRadius)
    {
      return false;
    }
  }
  return true;
}

bool Frustum::IntersectsAABB(const AABB& _oBox) const noexcept
{
  if (!_oBox.IsValid())
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(EFrustumPlane::Count); ++uIdx)
  {
    const Plane& oPlane = m_aoPlanes[uIdx];
    const Vec3 v3Positive(
      (oPlane.m_v3Normal.m_fX >= 0.0f) ? _oBox.m_v3Max.m_fX : _oBox.m_v3Min.m_fX,
      (oPlane.m_v3Normal.m_fY >= 0.0f) ? _oBox.m_v3Max.m_fY : _oBox.m_v3Min.m_fY,
      (oPlane.m_v3Normal.m_fZ >= 0.0f) ? _oBox.m_v3Max.m_fZ : _oBox.m_v3Min.m_fZ);

    if (oPlane.SignedDistance(v3Positive) < 0.0f)
    {
      return false;
    }
  }

  return true;
}

} // namespace core::math
