#include "physics/CollisionShapes.h"

#include <cmath>

namespace physics
{

namespace
{

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _v3Vec) noexcept
{
  return std::isfinite(_v3Vec.m_fX) &&
         std::isfinite(_v3Vec.m_fY) &&
         std::isfinite(_v3Vec.m_fZ);
}

} // namespace

// ============================================================================
// SSphere
// ============================================================================

bool SSphere::IsValid() const noexcept
{
  return IsFiniteVec3(m_v3Center) &&
         std::isfinite(m_fRadius) &&
         (m_fRadius >= 0.0f);
}

SAABB SSphere::ComputeBounds() const noexcept
{
  if (!IsValid())
  {
    return SAABB::Empty();
  }

  const core::math::Vec3 v3Extents(m_fRadius);
  return SAABB(m_v3Center - v3Extents, m_v3Center + v3Extents);
}

bool SSphere::operator==(const SSphere& _oRhs) const noexcept
{
  return (m_v3Center == _oRhs.m_v3Center) && (m_fRadius == _oRhs.m_fRadius);
}

bool SSphere::operator!=(const SSphere& _oRhs) const noexcept
{
  return !(*this == _oRhs);
}

// ============================================================================
// SCapsule
// ============================================================================

SCapsule SCapsule::FromCenterSegmentHeight(
    const core::math::Vec3& _v3Center,
    float _fSegmentHeight,
    float _fRadius) noexcept
{
  const float fHalfSegment = (_fSegmentHeight > 0.0f) ? (0.5f * _fSegmentHeight) : 0.0f;
  const core::math::Vec3 v3PointA(_v3Center.m_fX, _v3Center.m_fY - fHalfSegment, _v3Center.m_fZ);
  const core::math::Vec3 v3PointB(_v3Center.m_fX, _v3Center.m_fY + fHalfSegment, _v3Center.m_fZ);
  return SCapsule(v3PointA, v3PointB, _fRadius);
}

SCapsule SCapsule::FromBaseTotalHeight(
    const core::math::Vec3& _v3BasePoint,
    float _fTotalHeight,
    float _fRadius) noexcept
{
  const float fTwoRadius = 2.0f * _fRadius;
  const float fSegmentHeight = (_fTotalHeight > fTwoRadius) ? (_fTotalHeight - fTwoRadius) : 0.0f;
  const core::math::Vec3 v3PointA(_v3BasePoint.m_fX, _v3BasePoint.m_fY + _fRadius, _v3BasePoint.m_fZ);
  const core::math::Vec3 v3PointB(
      _v3BasePoint.m_fX,
      _v3BasePoint.m_fY + _fRadius + fSegmentHeight,
      _v3BasePoint.m_fZ);
  return SCapsule(v3PointA, v3PointB, _fRadius);
}

core::math::Vec3 SCapsule::Center() const noexcept
{
  return (m_v3PointA + m_v3PointB) * 0.5f;
}

float SCapsule::SegmentLength() const noexcept
{
  return (m_v3PointB - m_v3PointA).Length();
}

float SCapsule::SegmentLengthSquared() const noexcept
{
  return (m_v3PointB - m_v3PointA).LengthSquared();
}

bool SCapsule::IsDegenerate(float _fEpsilon) const noexcept
{
  const float fEps = (_fEpsilon >= 0.0f) ? _fEpsilon : 0.0f;
  return SegmentLengthSquared() <= (fEps * fEps);
}

bool SCapsule::IsValid() const noexcept
{
  return IsFiniteVec3(m_v3PointA) &&
         IsFiniteVec3(m_v3PointB) &&
         std::isfinite(m_fRadius) &&
         (m_fRadius >= 0.0f);
}

SAABB SCapsule::ComputeBounds() const noexcept
{
  if (!IsValid())
  {
    return SAABB::Empty();
  }

  const core::math::Vec3 v3Extents(m_fRadius);
  const core::math::Vec3 v3Min = core::math::Min(m_v3PointA, m_v3PointB) - v3Extents;
  const core::math::Vec3 v3Max = core::math::Max(m_v3PointA, m_v3PointB) + v3Extents;
  return SAABB(v3Min, v3Max);
}

bool SCapsule::operator==(const SCapsule& _oRhs) const noexcept
{
  return (m_v3PointA == _oRhs.m_v3PointA) &&
         (m_v3PointB == _oRhs.m_v3PointB) &&
         (m_fRadius == _oRhs.m_fRadius);
}

bool SCapsule::operator!=(const SCapsule& _oRhs) const noexcept
{
  return !(*this == _oRhs);
}

// ============================================================================
// SCollisionPrimitive
// ============================================================================

bool SCollisionPrimitive::IsValid() const noexcept
{
  switch (m_eType)
  {
    case EColliderType::Sphere:
      return m_uData.m_oSphere.IsValid();
    case EColliderType::AABB:
      return IsValidAABB(m_uData.m_oAABB);
    case EColliderType::Capsule:
      return m_uData.m_oCapsule.IsValid();
  }
  return false;
}

SAABB SCollisionPrimitive::ComputeBounds() const noexcept
{
  switch (m_eType)
  {
    case EColliderType::Sphere:
      return m_uData.m_oSphere.ComputeBounds();
    case EColliderType::AABB:
      return physics::ComputeBounds(m_uData.m_oAABB);
    case EColliderType::Capsule:
      return m_uData.m_oCapsule.ComputeBounds();
  }
  return SAABB::Empty();
}

// ============================================================================
// AABB Helpers
// ============================================================================

bool IsValidAABB(const SAABB& _oBox) noexcept
{
  return IsFiniteVec3(_oBox.m_v3Min) &&
         IsFiniteVec3(_oBox.m_v3Max) &&
         _oBox.IsValid();
}

SAABB ComputeBounds(const SAABB& _oBox) noexcept
{
  return IsValidAABB(_oBox) ? _oBox : SAABB::Empty();
}

} // namespace physics
