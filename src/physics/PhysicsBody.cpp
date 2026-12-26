#include "physics/PhysicsBody.h"

#include "core/math/MathCommon.h"

#include <cmath>

namespace physics
{

namespace
{

[[nodiscard]] bool IsFiniteFloat(float _fValue) noexcept
{
  return std::isfinite(_fValue);
}

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _v3Value) noexcept
{
  return std::isfinite(_v3Value.m_fX) &&
         std::isfinite(_v3Value.m_fY) &&
         std::isfinite(_v3Value.m_fZ);
}

[[nodiscard]] bool IsFiniteQuat(const core::math::Quat& _qValue) noexcept
{
  return std::isfinite(_qValue.m_fX) &&
         std::isfinite(_qValue.m_fY) &&
         std::isfinite(_qValue.m_fZ) &&
         std::isfinite(_qValue.m_fW);
}

[[nodiscard]] core::math::Quat SafeNormalizeQuat(const core::math::Quat& _qValue) noexcept
{
  if (!IsFiniteQuat(_qValue) || (_qValue.LengthSquared() <= core::math::kNormalizeEpsilon))
  {
    return core::math::Quat::Identity();
  }
  return _qValue.Normalize();
}

} // namespace

bool SBodyShape::IsValid() const noexcept
{
  if (!IsFiniteVec3(m_v3LocalOffset))
  {
    return false;
  }

  switch (m_eType)
  {
    case EBodyShapeType::Sphere:
      return IsFiniteFloat(m_fRadius) && (m_fRadius > 0.0f);

    case EBodyShapeType::Box:
      return IsFiniteVec3(m_v3HalfExtents) &&
             (m_v3HalfExtents.m_fX > 0.0f) &&
             (m_v3HalfExtents.m_fY > 0.0f) &&
             (m_v3HalfExtents.m_fZ > 0.0f);

    case EBodyShapeType::Capsule:
      return IsFiniteFloat(m_fRadius) &&
             (m_fRadius > 0.0f) &&
             IsFiniteFloat(m_v3HalfExtents.m_fY) &&
             (m_v3HalfExtents.m_fY >= 0.0f);

    case EBodyShapeType::ConvexHull:
      return m_uConvexHullIndex != kInvalidConvexHullIndex;

    default:
      return false;
  }
}

bool SPhysicsMaterial::IsValid() const noexcept
{
  return IsFiniteFloat(m_fFriction) && (m_fFriction >= 0.0f) &&
         IsFiniteFloat(m_fRestitution) && (m_fRestitution >= 0.0f) && (m_fRestitution <= 1.0f) &&
         IsFiniteFloat(m_fLinearDamping) && (m_fLinearDamping >= 0.0f) &&
         IsFiniteFloat(m_fAngularDamping) && (m_fAngularDamping >= 0.0f);
}

core::math::Vec3 ComputeLocalInertiaDiagonal(
    const SBodyShape& _oShape,
    float _fMass,
    const SConvexHull* _pConvexHull) noexcept
{
  if (!_oShape.IsValid() || !IsFiniteFloat(_fMass) || (_fMass <= 0.0f))
  {
    return core::math::Vec3::Zero();
  }

  switch (_oShape.m_eType)
  {
    case EBodyShapeType::Sphere:
    {
      const float fR = _oShape.m_fRadius;
      const float fI = 0.4f * _fMass * fR * fR;
      return core::math::Vec3(fI, fI, fI);
    }

    case EBodyShapeType::Box:
    {
      // Full dimensions are 2 * halfExtents -> (1/12) * m * ((2a)^2 + (2b)^2) = (1/3) * m * (a^2 + b^2).
      const float fHx2 = _oShape.m_v3HalfExtents.m_fX * _oShape.m_v3HalfExtents.m_fX;
      const float fHy2 = _oShape.m_v3HalfExtents.m_fY * _oShape.m_v3HalfExtents.m_fY;
      const float fHz2 = _oShape.m_v3HalfExtents.m_fZ * _oShape.m_v3HalfExtents.m_fZ;
      const float fFactor = _fMass / 3.0f;
      return core::math::Vec3(
          fFactor * (fHy2 + fHz2),
          fFactor * (fHx2 + fHz2),
          fFactor * (fHx2 + fHy2));
    }

    case EBodyShapeType::Capsule:
    {
      const float fR = _oShape.m_fRadius;
      const float fR2 = fR * fR;
      const float fHalfH = _oShape.GetCapsuleHalfHeight();
      const float fCylHeight = 2.0f * fHalfH;

      const float fCylVol = core::math::kPi * fR2 * fCylHeight;
      const float fSphereVol = (4.0f / 3.0f) * core::math::kPi * fR2 * fR;
      const float fTotalVol = fCylVol + fSphereVol;
      if (fTotalVol <= core::math::kNormalizeEpsilon)
      {
        return core::math::Vec3::Zero();
      }

      const float fCylMass = _fMass * (fCylVol / fTotalVol);
      const float fSphereMass = _fMass * (fSphereVol / fTotalVol);

      const float fIy = (0.5f * fCylMass * fR2) + (0.4f * fSphereMass * fR2);
      const float fCylIxz = fCylMass * ((fCylHeight * fCylHeight) / 12.0f + 0.25f * fR2);
      const float fSphereIxz = fSphereMass * ((0.4f * fR2) + (fHalfH * fHalfH) + (0.75f * fHalfH * fR));
      const float fIxz = fCylIxz + fSphereIxz;

      return core::math::Vec3(fIxz, fIy, fIxz);
    }

    case EBodyShapeType::ConvexHull:
    {
      if ((_pConvexHull == nullptr) || !_pConvexHull->IsValid())
      {
        return core::math::Vec3::Zero();
      }

      const core::math::Vec3 v3Extents = _pConvexHull->m_oLocalBounds.Extents();
      const float fHx = core::math::Max(v3Extents.m_fX, 1.0e-3f);
      const float fHy = core::math::Max(v3Extents.m_fY, 1.0e-3f);
      const float fHz = core::math::Max(v3Extents.m_fZ, 1.0e-3f);
      const float fFactor = _fMass / 3.0f;
      return core::math::Vec3(
          fFactor * (fHy * fHy + fHz * fHz),
          fFactor * (fHx * fHx + fHz * fHz),
          fFactor * (fHx * fHx + fHy * fHy));
    }

    default:
      return core::math::Vec3::Zero();
  }
}

core::math::Vec3 ComputeLocalInverseInertiaDiagonal(
    EBodyType _eType,
    const SBodyShape& _oShape,
    float _fMass,
    uint32_t _uFlags,
    const SConvexHull* _pConvexHull) noexcept
{
  if (_eType != EBodyType::Dynamic)
  {
    return core::math::Vec3::Zero();
  }

  const core::math::Vec3 v3Inertia = ComputeLocalInertiaDiagonal(_oShape, _fMass, _pConvexHull);

  const float fInvX =
      (((_uFlags & EBodyFlags::LockRotationX) == 0u) && (v3Inertia.m_fX > core::math::kNormalizeEpsilon))
          ? (1.0f / v3Inertia.m_fX)
          : 0.0f;
  const float fInvY =
      (((_uFlags & EBodyFlags::LockRotationY) == 0u) && (v3Inertia.m_fY > core::math::kNormalizeEpsilon))
          ? (1.0f / v3Inertia.m_fY)
          : 0.0f;
  const float fInvZ =
      (((_uFlags & EBodyFlags::LockRotationZ) == 0u) && (v3Inertia.m_fZ > core::math::kNormalizeEpsilon))
          ? (1.0f / v3Inertia.m_fZ)
          : 0.0f;

  return core::math::Vec3(fInvX, fInvY, fInvZ);
}

core::math::AABB ComputeBodyWorldBounds(
    const SBodyShape& _oShape,
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation,
    const SConvexHull* _pConvexHull) noexcept
{
  const core::math::Quat qUnit = SafeNormalizeQuat(_qRotation);
  const core::math::Vec3 v3WorldCenter = _v3Position + qUnit.Rotate(_oShape.m_v3LocalOffset);

  switch (_oShape.m_eType)
  {
    case EBodyShapeType::Sphere:
    {
      const float fRadius = core::math::Max(0.0f, _oShape.m_fRadius);
      return core::math::AABB::FromCenterExtents(
          v3WorldCenter,
          core::math::Vec3(fRadius, fRadius, fRadius));
    }

    case EBodyShapeType::Box:
    {
      const core::math::Vec3 v3AxisX = qUnit.Rotate(core::math::Vec3::UnitX());
      const core::math::Vec3 v3AxisY = qUnit.Rotate(core::math::Vec3::UnitY());
      const core::math::Vec3 v3AxisZ = qUnit.Rotate(core::math::Vec3::UnitZ());

      const float fHx = core::math::Max(0.0f, _oShape.m_v3HalfExtents.m_fX);
      const float fHy = core::math::Max(0.0f, _oShape.m_v3HalfExtents.m_fY);
      const float fHz = core::math::Max(0.0f, _oShape.m_v3HalfExtents.m_fZ);

      const core::math::Vec3 v3WorldExtents(
          std::fabs(v3AxisX.m_fX) * fHx + std::fabs(v3AxisY.m_fX) * fHy + std::fabs(v3AxisZ.m_fX) * fHz,
          std::fabs(v3AxisX.m_fY) * fHx + std::fabs(v3AxisY.m_fY) * fHy + std::fabs(v3AxisZ.m_fY) * fHz,
          std::fabs(v3AxisX.m_fZ) * fHx + std::fabs(v3AxisY.m_fZ) * fHy + std::fabs(v3AxisZ.m_fZ) * fHz);

      return core::math::AABB::FromCenterExtents(v3WorldCenter, v3WorldExtents);
    }

    case EBodyShapeType::Capsule:
    {
      const float fRadius = core::math::Max(0.0f, _oShape.m_fRadius);
      const float fHalfHeight = core::math::Max(0.0f, _oShape.GetCapsuleHalfHeight());
      const core::math::Vec3 v3UpOffset = qUnit.Rotate(core::math::Vec3::UnitY()) * fHalfHeight;
      const core::math::Vec3 v3P0 = v3WorldCenter - v3UpOffset;
      const core::math::Vec3 v3P1 = v3WorldCenter + v3UpOffset;
      const core::math::Vec3 v3RadiusVec(fRadius, fRadius, fRadius);

      return core::math::AABB(
          core::math::Min(v3P0, v3P1) - v3RadiusVec,
          core::math::Max(v3P0, v3P1) + v3RadiusVec);
    }

    case EBodyShapeType::ConvexHull:
    {
      if ((_pConvexHull != nullptr) && _pConvexHull->IsValid())
      {
        const SConvexTransform oTransform(v3WorldCenter, qUnit, core::math::Vec3::One());
        return _pConvexHull->ComputeWorldBounds(oTransform);
      }
      return core::math::AABB(v3WorldCenter, v3WorldCenter);
    }

    default:
      return core::math::AABB(v3WorldCenter, v3WorldCenter);
  }
}

} // namespace physics
