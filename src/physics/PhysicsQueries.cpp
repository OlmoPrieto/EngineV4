#include "physics/PhysicsQueries.h"

#include "physics/EPA.h"
#include "physics/GJK.h"
#include "physics/Narrowphase.h"

#include <cmath>
#include <cstdint>
#include <utility>

namespace physics
{

namespace
{

using core::math::Clamp;
using core::math::Dot;
using core::math::Max;
using core::math::Min;
using core::math::Quat;
using core::math::Vec3;

[[nodiscard]] bool IsFiniteVec3(const Vec3& _v3Value) noexcept
{
  return std::isfinite(_v3Value.m_fX) &&
         std::isfinite(_v3Value.m_fY) &&
         std::isfinite(_v3Value.m_fZ);
}

[[nodiscard]] bool IsFiniteQuat(const Quat& _qValue) noexcept
{
  return std::isfinite(_qValue.m_fX) &&
         std::isfinite(_qValue.m_fY) &&
         std::isfinite(_qValue.m_fZ) &&
         std::isfinite(_qValue.m_fW);
}

[[nodiscard]] Vec3 SafeNormalize(const Vec3& _v3Vec, const Vec3& _v3Fallback) noexcept
{
  const float fLenSq = _v3Vec.LengthSquared();
  if (!std::isfinite(fLenSq) || (fLenSq <= kDegenerateAxisEpsilonSq))
  {
    return _v3Fallback;
  }
  return _v3Vec / std::sqrt(fLenSq);
}

[[nodiscard]] float ComputeFraction(float _fDistance, float _fMaxDistance) noexcept
{
  if (_fMaxDistance <= 0.0f)
  {
    return 0.0f;
  }
  return Clamp(_fDistance / _fMaxDistance, 0.0f, 1.0f);
}

[[nodiscard]] bool PrepareRay(
    const SRay& _oRay,
    Vec3& _rv3OutUnitDir,
    float& _rfOutMaxDist) noexcept
{
  if (!_oRay.IsValid())
  {
    return false;
  }

  const float fLenSq = _oRay.m_v3Direction.LengthSquared();
  if (!std::isfinite(fLenSq) || (fLenSq <= kDegenerateAxisEpsilonSq))
  {
    return false;
  }

  const float fLen = std::sqrt(fLenSq);
  _rv3OutUnitDir = _oRay.m_v3Direction / fLen;
  _rfOutMaxDist = _oRay.m_fMaxDistance;
  return true;
}

[[nodiscard]] bool PrepareSweep(
    const SCapsuleSweep& _oSweep,
    SCapsule& _roOutEffectiveCapsule,
    Vec3& _rv3OutUnitDir,
    Vec3& _rv3OutDisplacement) noexcept
{
  if (!_oSweep.IsValid())
  {
    return false;
  }

  _roOutEffectiveCapsule = _oSweep.m_oCapsule;
  if (_oSweep.m_fSkinWidth > 0.0f)
  {
    _roOutEffectiveCapsule.m_fRadius += _oSweep.m_fSkinWidth;
  }

  if (_oSweep.m_fMaxDistance <= 0.0f)
  {
    _rv3OutUnitDir = SafeNormalize(_oSweep.m_v3Direction, Vec3(0.0f, -1.0f, 0.0f));
    _rv3OutDisplacement = Vec3::Zero();
    return true;
  }

  const float fLenSq = _oSweep.m_v3Direction.LengthSquared();
  if (!std::isfinite(fLenSq) || (fLenSq <= kDegenerateAxisEpsilonSq))
  {
    return false;
  }

  const float fLen = std::sqrt(fLenSq);
  _rv3OutUnitDir = _oSweep.m_v3Direction / fLen;
  _rv3OutDisplacement = _rv3OutUnitDir * _oSweep.m_fMaxDistance;
  return IsFiniteVec3(_rv3OutDisplacement);
}

[[nodiscard]] SSphere MakeWorldSphere(
    const SBodyShape& _oShape,
    const Vec3& _v3Pos,
    const Quat& _qRot) noexcept
{
  const Quat qUnit = _qRot.Normalize();
  return SSphere(_v3Pos + qUnit.Rotate(_oShape.m_v3LocalOffset), _oShape.m_fRadius);
}

[[nodiscard]] SOrientedBox MakeWorldOrientedBox(
    const SBodyShape& _oShape,
    const Vec3& _v3Pos,
    const Quat& _qRot) noexcept
{
  const Quat qUnit = _qRot.Normalize();
  return SOrientedBox(
      _v3Pos + qUnit.Rotate(_oShape.m_v3LocalOffset),
      _oShape.m_v3HalfExtents,
      qUnit);
}

[[nodiscard]] SCapsule MakeWorldCapsule(
    const SBodyShape& _oShape,
    const Vec3& _v3Pos,
    const Quat& _qRot) noexcept
{
  const Quat qUnit = _qRot.Normalize();
  const Vec3 v3Center = _v3Pos + qUnit.Rotate(_oShape.m_v3LocalOffset);
  const Vec3 v3Axis = qUnit.Rotate(Vec3::UnitY()) * _oShape.GetCapsuleHalfHeight();
  return SCapsule(v3Center - v3Axis, v3Center + v3Axis, _oShape.m_fRadius);
}

[[nodiscard]] SConvexTransform MakeWorldHullTransform(
    const SBodyShape& _oShape,
    const Vec3& _v3Pos,
    const Quat& _qRot) noexcept
{
  const Quat qUnit = _qRot.Normalize();
  return SConvexTransform(
      _v3Pos + qUnit.Rotate(_oShape.m_v3LocalOffset),
      qUnit,
      Vec3::One());
}

[[nodiscard]] Vec3 ComputeAABBInsideNormal(
    const Vec3& _v3Point,
    const SAABB& _oBox,
    const Vec3& _v3Fallback) noexcept
{
  const float afDistMin[3] = {
      _v3Point.m_fX - _oBox.m_v3Min.m_fX,
      _v3Point.m_fY - _oBox.m_v3Min.m_fY,
      _v3Point.m_fZ - _oBox.m_v3Min.m_fZ};
  const float afDistMax[3] = {
      _oBox.m_v3Max.m_fX - _v3Point.m_fX,
      _oBox.m_v3Max.m_fY - _v3Point.m_fY,
      _oBox.m_v3Max.m_fZ - _v3Point.m_fZ};

  float fBestDist = afDistMin[0];
  uint32_t uBestAxis = 0u;
  float fBestSign = -1.0f;

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    if (afDistMin[uAxis] < fBestDist)
    {
      fBestDist = afDistMin[uAxis];
      uBestAxis = uAxis;
      fBestSign = -1.0f;
    }
    if (afDistMax[uAxis] < fBestDist)
    {
      fBestDist = afDistMax[uAxis];
      uBestAxis = uAxis;
      fBestSign = 1.0f;
    }
  }

  if (!std::isfinite(fBestDist))
  {
    return _v3Fallback;
  }

  Vec3 v3Normal = Vec3::Zero();
  v3Normal[uBestAxis] = fBestSign;
  return v3Normal;
}

void PopulateInitialOverlapFromManifold(
    const SContactManifold& _oManifold,
    SSweepHit& _roOutHit) noexcept
{
  // Manifold normal points A (sweeping capsule) -> B (target); SSweepHit normal points B -> A.
  _roOutHit.m_v3Normal = -_oManifold.m_v3Normal;
  if (_oManifold.m_uPointCount > 0u)
  {
    _roOutHit.m_v3Point = _oManifold.m_aPoints[0u].m_v3PositionOnB;
    _roOutHit.m_fPenetrationDepth = Max(0.0f, _oManifold.m_aPoints[0u].m_fPenetration);
  }
  else
  {
    _roOutHit.m_v3Point = Vec3::Zero();
    _roOutHit.m_fPenetrationDepth = 0.0f;
  }
  _roOutHit.m_fDistance = 0.0f;
  _roOutHit.m_fFraction = 0.0f;
  _roOutHit.m_uFlags = kQueryHitFlagInitialOverlap;
}

} // namespace

// ============================================================================
// SRay Methods
// ============================================================================

SRay SRay::FromSegment(
    const Vec3& _v3Start,
    const Vec3& _v3End) noexcept
{
  if (!IsFiniteVec3(_v3Start) || !IsFiniteVec3(_v3End))
  {
    return SRay(_v3Start, Vec3::Zero(), -1.0f);
  }

  const Vec3 v3Delta = _v3End - _v3Start;
  const float fLenSq = v3Delta.LengthSquared();
  if (!std::isfinite(fLenSq))
  {
    return SRay(_v3Start, Vec3::Zero(), -1.0f);
  }

  if (fLenSq <= kDegenerateAxisEpsilonSq)
  {
    return SRay(_v3Start, Vec3(0.0f, 0.0f, -1.0f), 0.0f);
  }

  const float fLen = std::sqrt(fLenSq);
  return SRay(_v3Start, v3Delta / fLen, fLen);
}

Vec3 SRay::PointAt(float _fDistance) const noexcept
{
  return m_v3Origin + (m_v3Direction * _fDistance);
}

bool SRay::IsValid() const noexcept
{
  return IsFiniteVec3(m_v3Origin) &&
         IsFiniteVec3(m_v3Direction) &&
         std::isfinite(m_fMaxDistance) &&
         (m_fMaxDistance >= 0.0f) &&
         (m_v3Direction.LengthSquared() > kDegenerateAxisEpsilonSq);
}

// ============================================================================
// SCapsuleSweep & SSweepHit Methods
// ============================================================================

SCapsuleSweep SCapsuleSweep::FromDisplacement(
    const SCapsule& _oCapsule,
    const Vec3& _v3Displacement,
    float _fSkinWidth) noexcept
{
  if (!IsFiniteVec3(_v3Displacement))
  {
    return SCapsuleSweep(_oCapsule, _v3Displacement, -1.0f, _fSkinWidth);
  }

  const float fLenSq = _v3Displacement.LengthSquared();
  if (!std::isfinite(fLenSq))
  {
    return SCapsuleSweep(_oCapsule, _v3Displacement, -1.0f, _fSkinWidth);
  }

  if (fLenSq <= kDegenerateAxisEpsilonSq)
  {
    return SCapsuleSweep(_oCapsule, Vec3(0.0f, -1.0f, 0.0f), 0.0f, _fSkinWidth);
  }

  const float fLen = std::sqrt(fLenSq);
  return SCapsuleSweep(_oCapsule, _v3Displacement / fLen, fLen, _fSkinWidth);
}

SCapsule SCapsuleSweep::ComputeSweptCapsule(float _fDistance) const noexcept
{
  const Vec3 v3UnitDir = SafeNormalize(m_v3Direction, Vec3::Zero());
  const Vec3 v3Offset = v3UnitDir * _fDistance;
  return SCapsule(
      m_oCapsule.m_v3PointA + v3Offset,
      m_oCapsule.m_v3PointB + v3Offset,
      m_oCapsule.m_fRadius);
}

void SCapsuleSweep::ComputeBroadphaseOriginAndExtents(
    Vec3& _rv3OutOrigin,
    Vec3& _rv3OutHalfExtents) const noexcept
{
  SCapsule oInflated = m_oCapsule;
  if (std::isfinite(m_fSkinWidth) && (m_fSkinWidth > 0.0f))
  {
    oInflated.m_fRadius += m_fSkinWidth;
  }

  const SAABB oBounds = oInflated.ComputeBounds();
  _rv3OutOrigin = oBounds.Center();
  _rv3OutHalfExtents = oBounds.Extents();
}

bool SCapsuleSweep::IsValid() const noexcept
{
  if (!m_oCapsule.IsValid() ||
      !IsFiniteVec3(m_v3Direction) ||
      !std::isfinite(m_fMaxDistance) ||
      (m_fMaxDistance < 0.0f) ||
      !std::isfinite(m_fSkinWidth) ||
      (m_fSkinWidth < 0.0f))
  {
    return false;
  }

  if (m_fMaxDistance > 0.0f)
  {
    return m_v3Direction.LengthSquared() > kDegenerateAxisEpsilonSq;
  }

  return true;
}

SCapsule SSweepHit::ComputeSweptCapsule(
    const SCapsule& _oStartCapsule,
    const Vec3& _v3UnitDirection) const noexcept
{
  const Vec3 v3Offset = _v3UnitDirection * m_fDistance;
  return SCapsule(
      _oStartCapsule.m_v3PointA + v3Offset,
      _oStartCapsule.m_v3PointB + v3Offset,
      _oStartCapsule.m_fRadius);
}

// ============================================================================
// Standalone Narrowphase Raycast Tests
// ============================================================================

bool RaycastSphere(
    const SRay& _oRay,
    const SSphere& _oSphere,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  Vec3 v3Dir;
  float fMaxDist = 0.0f;
  if (!_oSphere.IsValid() || !PrepareRay(_oRay, v3Dir, fMaxDist))
  {
    return false;
  }

  const Vec3 v3M = _oRay.m_v3Origin - _oSphere.m_v3Center;
  const float fR = _oSphere.m_fRadius;
  const float fC = Dot(v3M, v3M) - (fR * fR);

  if (fC <= 0.0f)
  {
    if (!_bHitInitialOverlap)
    {
      return false;
    }

    _roOutHit.m_v3Point = _oRay.m_v3Origin;
    _roOutHit.m_fDistance = 0.0f;
    _roOutHit.m_fFraction = 0.0f;
    _roOutHit.m_v3Normal = SafeNormalize(v3M, -v3Dir);
    _roOutHit.m_uFlags = kQueryHitFlagInitialOverlap;
    return true;
  }

  const float fB = Dot(v3M, v3Dir);
  if (fB > 0.0f)
  {
    return false;
  }

  const float fDisc = (fB * fB) - fC;
  if (fDisc < 0.0f)
  {
    return false;
  }

  float fT = -fB - std::sqrt(Max(0.0f, fDisc));
  if (fT < 0.0f)
  {
    fT = 0.0f;
  }
  if (fT > fMaxDist)
  {
    return false;
  }

  const Vec3 v3Point = _oRay.m_v3Origin + (v3Dir * fT);
  Vec3 v3Normal = SafeNormalize(v3Point - _oSphere.m_v3Center, -v3Dir);
  if (Dot(v3Normal, v3Dir) > 0.0f)
  {
    v3Normal = -v3Normal;
  }

  _roOutHit.m_v3Point = v3Point;
  _roOutHit.m_fDistance = fT;
  _roOutHit.m_fFraction = ComputeFraction(fT, fMaxDist);
  _roOutHit.m_v3Normal = v3Normal;
  _roOutHit.m_uFlags = kQueryHitFlagNone;
  return true;
}

bool RaycastAABB(
    const SRay& _oRay,
    const SAABB& _oBox,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  Vec3 v3Dir;
  float fMaxDist = 0.0f;
  if (!IsValidAABB(_oBox) || !PrepareRay(_oRay, v3Dir, fMaxDist))
  {
    return false;
  }

  const Vec3& rv3Orig = _oRay.m_v3Origin;
  const bool bInside =
      (rv3Orig.m_fX >= _oBox.m_v3Min.m_fX) && (rv3Orig.m_fX <= _oBox.m_v3Max.m_fX) &&
      (rv3Orig.m_fY >= _oBox.m_v3Min.m_fY) && (rv3Orig.m_fY <= _oBox.m_v3Max.m_fY) &&
      (rv3Orig.m_fZ >= _oBox.m_v3Min.m_fZ) && (rv3Orig.m_fZ <= _oBox.m_v3Max.m_fZ);

  if (bInside)
  {
    if (!_bHitInitialOverlap)
    {
      return false;
    }

    _roOutHit.m_v3Point = rv3Orig;
    _roOutHit.m_fDistance = 0.0f;
    _roOutHit.m_fFraction = 0.0f;
    _roOutHit.m_v3Normal = ComputeAABBInsideNormal(rv3Orig, _oBox, -v3Dir);
    _roOutHit.m_uFlags = kQueryHitFlagInitialOverlap;
    return true;
  }

  float fTMin = 0.0f;
  float fTMax = fMaxDist;
  int32_t iHitAxis = -1;
  float fHitSign = 0.0f;

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fOrig = rv3Orig[uAxis];
    const float fDir = v3Dir[uAxis];
    const float fSlabMin = _oBox.m_v3Min[uAxis];
    const float fSlabMax = _oBox.m_v3Max[uAxis];

    if (std::fabs(fDir) < 1.0e-12f)
    {
      if ((fOrig < fSlabMin) || (fOrig > fSlabMax))
      {
        return false;
      }
    }
    else
    {
      const float fInvDir = 1.0f / fDir;
      float fT1 = (fSlabMin - fOrig) * fInvDir;
      float fT2 = (fSlabMax - fOrig) * fInvDir;
      float fSign = -1.0f;

      if (fT1 > fT2)
      {
        std::swap(fT1, fT2);
        fSign = 1.0f;
      }

      if (fT1 > fTMin)
      {
        fTMin = fT1;
        iHitAxis = static_cast<int32_t>(uAxis);
        fHitSign = fSign;
      }
      if (fT2 < fTMax)
      {
        fTMax = fT2;
      }
      if (fTMin > fTMax)
      {
        return false;
      }
    }
  }

  if ((fTMin < 0.0f) || (fTMin > fMaxDist))
  {
    return false;
  }

  Vec3 v3Normal = -v3Dir;
  if (iHitAxis >= 0)
  {
    v3Normal = Vec3::Zero();
    v3Normal[static_cast<uint32_t>(iHitAxis)] = fHitSign;
  }

  _roOutHit.m_v3Point = rv3Orig + (v3Dir * fTMin);
  _roOutHit.m_fDistance = fTMin;
  _roOutHit.m_fFraction = ComputeFraction(fTMin, fMaxDist);
  _roOutHit.m_v3Normal = v3Normal;
  _roOutHit.m_uFlags = kQueryHitFlagNone;
  return true;
}

bool RaycastOrientedBox(
    const SRay& _oRay,
    const SOrientedBox& _oBox,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  Vec3 v3Dir;
  float fMaxDist = 0.0f;
  if (!_oBox.IsValid() || !PrepareRay(_oRay, v3Dir, fMaxDist))
  {
    return false;
  }

  const Quat qUnit = _oBox.m_qRotation.Normalize();
  const Quat qInv = qUnit.Conjugate();

  const Vec3 v3LocalOrigin = qInv.Rotate(_oRay.m_v3Origin - _oBox.m_v3Center);
  const Vec3 v3LocalDir = qInv.Rotate(v3Dir);
  const SRay oLocalRay(v3LocalOrigin, v3LocalDir, fMaxDist);
  const SAABB oLocalBox(-_oBox.m_v3HalfExtents, _oBox.m_v3HalfExtents);

  if (!RaycastAABB(oLocalRay, oLocalBox, _roOutHit, _bHitInitialOverlap))
  {
    return false;
  }

  _roOutHit.m_v3Point = _oRay.m_v3Origin + (v3Dir * _roOutHit.m_fDistance);
  _roOutHit.m_v3Normal = SafeNormalize(qUnit.Rotate(_roOutHit.m_v3Normal), -v3Dir);
  if (!_roOutHit.IsInitialOverlap() && (Dot(_roOutHit.m_v3Normal, v3Dir) > 0.0f))
  {
    _roOutHit.m_v3Normal = -_roOutHit.m_v3Normal;
  }
  return true;
}

bool RaycastCapsule(
    const SRay& _oRay,
    const SCapsule& _oCapsule,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  Vec3 v3Dir;
  float fMaxDist = 0.0f;
  if (!_oCapsule.IsValid() || !PrepareRay(_oRay, v3Dir, fMaxDist))
  {
    return false;
  }

  if (_oCapsule.IsDegenerate())
  {
    return RaycastSphere(
        _oRay,
        SSphere(_oCapsule.m_v3PointA, _oCapsule.m_fRadius),
        _roOutHit,
        _bHitInitialOverlap);
  }

  const float fR = _oCapsule.m_fRadius;
  const float fRSq = fR * fR;
  const Vec3 v3ClosestOnSeg = ClosestPointOnSegment(
      _oRay.m_v3Origin,
      _oCapsule.m_v3PointA,
      _oCapsule.m_v3PointB);
  const Vec3 v3FromAxis = _oRay.m_v3Origin - v3ClosestOnSeg;

  if (v3FromAxis.LengthSquared() <= fRSq)
  {
    if (!_bHitInitialOverlap)
    {
      return false;
    }

    _roOutHit.m_v3Point = _oRay.m_v3Origin;
    _roOutHit.m_fDistance = 0.0f;
    _roOutHit.m_fFraction = 0.0f;
    _roOutHit.m_v3Normal = SafeNormalize(v3FromAxis, -v3Dir);
    _roOutHit.m_uFlags = kQueryHitFlagInitialOverlap;
    return true;
  }

  const Vec3 v3AB = _oCapsule.m_v3PointB - _oCapsule.m_v3PointA;
  const float fABLenSq = Dot(v3AB, v3AB);
  const Vec3 v3AO = _oRay.m_v3Origin - _oCapsule.m_v3PointA;

  bool bHit = false;
  float fBestT = fMaxDist;
  Vec3 v3BestNormal = -v3Dir;

  // 1. Finite open cylinder body between PointA and PointB.
  const float fDDotAB = Dot(v3Dir, v3AB);
  const float fAODotAB = Dot(v3AO, v3AB);
  const float fInvABLenSq = 1.0f / fABLenSq;

  const Vec3 v3DPerp = v3Dir - (v3AB * (fDDotAB * fInvABLenSq));
  const Vec3 v3AOPerp = v3AO - (v3AB * (fAODotAB * fInvABLenSq));

  const float fA = Dot(v3DPerp, v3DPerp);
  if (fA > 1.0e-12f)
  {
    const float fB = Dot(v3AOPerp, v3DPerp);
    const float fC = Dot(v3AOPerp, v3AOPerp) - fRSq;
    const float fDisc = (fB * fB) - (fA * fC);
    if (fDisc >= 0.0f)
    {
      const float fT = (-fB - std::sqrt(Max(0.0f, fDisc))) / fA;
      if ((fT >= 0.0f) && (fT <= fBestT))
      {
        const float fS = fAODotAB + (fT * fDDotAB);
        if ((fS >= 0.0f) && (fS <= fABLenSq))
        {
          const Vec3 v3HitPt = _oRay.m_v3Origin + (v3Dir * fT);
          const Vec3 v3AxisPt = _oCapsule.m_v3PointA + (v3AB * (fS * fInvABLenSq));
          bHit = true;
          fBestT = fT;
          v3BestNormal = SafeNormalize(v3HitPt - v3AxisPt, -v3Dir);
        }
      }
    }
  }

  // 2. Hemisphere endcaps at PointA and PointB.
  const SRay oNormRay(_oRay.m_v3Origin, v3Dir, fBestT);
  SRaycastHit oCapHit;
  if (RaycastSphere(oNormRay, SSphere(_oCapsule.m_v3PointA, fR), oCapHit, false) &&
      (!bHit || (oCapHit.m_fDistance < fBestT)))
  {
    bHit = true;
    fBestT = oCapHit.m_fDistance;
    v3BestNormal = oCapHit.m_v3Normal;
  }

  const SRay oNormRayB(_oRay.m_v3Origin, v3Dir, fBestT);
  if (RaycastSphere(oNormRayB, SSphere(_oCapsule.m_v3PointB, fR), oCapHit, false) &&
      (!bHit || (oCapHit.m_fDistance < fBestT)))
  {
    bHit = true;
    fBestT = oCapHit.m_fDistance;
    v3BestNormal = oCapHit.m_v3Normal;
  }

  if (!bHit || (fBestT > fMaxDist))
  {
    return false;
  }

  if (Dot(v3BestNormal, v3Dir) > 0.0f)
  {
    v3BestNormal = -v3BestNormal;
  }

  _roOutHit.m_v3Point = _oRay.m_v3Origin + (v3Dir * fBestT);
  _roOutHit.m_fDistance = fBestT;
  _roOutHit.m_fFraction = ComputeFraction(fBestT, fMaxDist);
  _roOutHit.m_v3Normal = v3BestNormal;
  _roOutHit.m_uFlags = kQueryHitFlagNone;
  return true;
}

bool RaycastConvexHull(
    const SRay& _oRay,
    const STransformedConvexHull& _oHull,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  Vec3 v3Dir;
  float fMaxDist = 0.0f;
  if (!_oHull.IsValid() || !PrepareRay(_oRay, v3Dir, fMaxDist))
  {
    return false;
  }

  const SSphere oPointSphere(_oRay.m_v3Origin, 0.0f);
  const SConvexSupportProxy oPointProxy = MakeSupportProxy(oPointSphere);
  const SConvexSupportProxy oHullProxy = MakeSupportProxy(_oHull);

  SSweepHit oSweepHit;
  if (!ConvexCastGJK(
          oPointProxy,
          v3Dir * fMaxDist,
          oHullProxy,
          oSweepHit,
          _bHitInitialOverlap,
          kDefaultConvexCastMaxIterations))
  {
    return false;
  }

  _roOutHit.m_fDistance = oSweepHit.m_fDistance;
  _roOutHit.m_fFraction = ComputeFraction(oSweepHit.m_fDistance, fMaxDist);
  _roOutHit.m_v3Point = _oRay.m_v3Origin + (v3Dir * oSweepHit.m_fDistance);
  _roOutHit.m_v3Normal = oSweepHit.m_v3Normal;
  _roOutHit.m_uFlags = oSweepHit.m_uFlags;
  return true;
}

bool RaycastBodyShape(
    const SRay& _oRay,
    const SBodyShape& _oShape,
    const Vec3& _v3BodyPosition,
    const Quat& _qBodyRotation,
    const SConvexHull* _pConvexHull,
    SRaycastHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  if (!_oShape.IsValid() ||
      !IsFiniteVec3(_v3BodyPosition) ||
      !IsFiniteQuat(_qBodyRotation) ||
      (_qBodyRotation.LengthSquared() <= core::math::kNormalizeEpsilon))
  {
    return false;
  }

  switch (_oShape.m_eType)
  {
  case EBodyShapeType::Sphere:
    return RaycastSphere(
        _oRay,
        MakeWorldSphere(_oShape, _v3BodyPosition, _qBodyRotation),
        _roOutHit,
        _bHitInitialOverlap);

  case EBodyShapeType::Box:
    return RaycastOrientedBox(
        _oRay,
        MakeWorldOrientedBox(_oShape, _v3BodyPosition, _qBodyRotation),
        _roOutHit,
        _bHitInitialOverlap);

  case EBodyShapeType::Capsule:
    return RaycastCapsule(
        _oRay,
        MakeWorldCapsule(_oShape, _v3BodyPosition, _qBodyRotation),
        _roOutHit,
        _bHitInitialOverlap);

  case EBodyShapeType::ConvexHull:
  {
    if ((_pConvexHull == nullptr) || !_pConvexHull->IsValid())
    {
      return false;
    }
    const STransformedConvexHull oWorldHull(
        _pConvexHull->GetView(),
        MakeWorldHullTransform(_oShape, _v3BodyPosition, _qBodyRotation));
    return RaycastConvexHull(_oRay, oWorldHull, _roOutHit, _bHitInitialOverlap);
  }
  }

  return false;
}

// ============================================================================
// Standalone Narrowphase Capsule Sweep & Convex Cast Tests
// ============================================================================

bool ConvexCastGJK(
    const SConvexSupportProxy& _oMovingA,
    const Vec3& _v3DisplacementA,
    const SConvexSupportProxy& _oStaticB,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap,
    uint32_t _uMaxIterations) noexcept
{
  _roOutHit.Reset();

  if (!_oMovingA.IsValid() || !_oStaticB.IsValid() || !IsFiniteVec3(_v3DisplacementA))
  {
    return false;
  }

  const float fDispLenSq = _v3DisplacementA.LengthSquared();
  if (!std::isfinite(fDispLenSq))
  {
    return false;
  }

  const float fDispLen = (fDispLenSq > kDegenerateAxisEpsilonSq) ? std::sqrt(fDispLenSq) : 0.0f;
  const Vec3 v3UnitDir = (fDispLen > 0.0f)
      ? (_v3DisplacementA / fDispLen)
      : Vec3(0.0f, -1.0f, 0.0f);

  // 1. Check initial state at t == 0 using GJK (with closest-point refinement).
  SGJKConfig oGjkConfig;
  oGjkConfig.m_bComputeClosestPoints = true;
  const SGJKResult oInitialGJK = IntersectGJK(_oMovingA, _oStaticB, oGjkConfig);
  if (oInitialGJK.m_eStatus == EGJKStatus::InvalidInput)
  {
    return false;
  }

  if (oInitialGJK.m_bIntersecting)
  {
    if (!_bHitInitialOverlap)
    {
      return false;
    }

    const SEPAResult oEPA = ComputeEPA(_oMovingA, _oStaticB, oInitialGJK);
    if (oEPA.IsValid())
    {
      // EPA normal points A -> B; SSweepHit normal points B -> A (surface towards capsule A).
      _roOutHit.m_v3Normal = -oEPA.m_v3Normal;
      _roOutHit.m_v3Point = oEPA.m_v3ContactPointB;
      _roOutHit.m_fPenetrationDepth = Max(0.0f, oEPA.m_fPenetrationDepth);
    }
    else
    {
      _roOutHit.m_v3Normal = SafeNormalize(
          _oMovingA.m_v3Center - _oStaticB.m_v3Center,
          kDefaultSeparationNormal);
      _roOutHit.m_v3Point = _oStaticB.m_v3Center;
      _roOutHit.m_fPenetrationDepth = 0.0f;
    }

    _roOutHit.m_fDistance = 0.0f;
    _roOutHit.m_fFraction = 0.0f;
    _roOutHit.m_uFlags = kQueryHitFlagInitialOverlap;
    return true;
  }

  // Zero-displacement query with no initial overlap cannot intersect.
  if (fDispLen <= 0.0f)
  {
    return false;
  }

  // 2. GJK-Raycast (van den Bergen conservative advancement) on Minkowski difference M = A - B.
  //    At time lambda in [0, 1], shifted Minkowski space is M(lambda) = (A - B) + lambda * r.
  constexpr float kTol = kDefaultConvexCastTolerance;
  constexpr float kTolSq = kTol * kTol;
  const uint32_t uMaxIters = (_uMaxIterations > 0u) ? _uMaxIterations : 1u;

  float fLambda = 0.0f;
  SGJKSimplex oSimplex = oInitialGJK.m_oSimplex;
  Vec3 v3V = oInitialGJK.m_v3ClosestPointA - oInitialGJK.m_v3ClosestPointB;
  Vec3 v3Normal = SafeNormalize(v3V, -v3UnitDir);

  // Near-touching start (distance <= kTol): hit immediately if approaching, miss if receding.
  if (v3V.LengthSquared() <= kTolSq)
  {
    if (Dot(v3V, _v3DisplacementA) >= 0.0f)
    {
      return false;
    }

    _roOutHit.m_v3Point = oInitialGJK.m_v3ClosestPointB;
    _roOutHit.m_v3Normal = (Dot(v3Normal, v3UnitDir) > 0.0f) ? -v3Normal : v3Normal;
    _roOutHit.m_fDistance = 0.0f;
    _roOutHit.m_fFraction = 0.0f;
    _roOutHit.m_fPenetrationDepth = 0.0f;
    _roOutHit.m_uFlags = kQueryHitFlagNone;
    return true;
  }

  bool bConverged = false;
  for (uint32_t uIter = 0u; uIter < uMaxIters; ++uIter)
  {
    const float fVLenSq = v3V.LengthSquared();
    if (fVLenSq <= kTolSq)
    {
      bConverged = true;
      break;
    }

    SGJKVertex oSupport = ComputeMinkowskiSupport(_oMovingA, _oStaticB, -v3V);
    oSupport.m_v3Point += _v3DisplacementA * fLambda;

    const float fVDotW = Dot(v3V, oSupport.m_v3Point);
    if (fVDotW > 0.0f)
    {
      const float fVDotR = Dot(v3V, _v3DisplacementA);
      if (fVDotR >= -1.0e-12f)
      {
        // Separating hyperplane is never crossed along +displacement.
        return false;
      }

      const float fDeltaLambda = -fVDotW / fVDotR;
      if (!std::isfinite(fDeltaLambda) || (fDeltaLambda < 0.0f))
      {
        return false;
      }

      fLambda += fDeltaLambda;
      if (fLambda > 1.0f)
      {
        return false;
      }

      v3Normal = SafeNormalize(v3V, v3Normal);

      // Reset simplex at the advanced time lambda with the shifted support point.
      oSimplex.Clear();
      oSupport.m_v3Point =
          (oSupport.m_v3SupportA - oSupport.m_v3SupportB) + (_v3DisplacementA * fLambda);
      oSupport.m_fBarycentric = 1.0f;
      (void)oSimplex.PushVertex(oSupport);
      v3V = oSupport.m_v3Point;
      continue;
    }

    // Refine simplex at current lambda towards origin.
    if (oSimplex.IsFullTetrahedron() ||
        oSimplex.ContainsSupportPair(oSupport.m_uVertexIdA, oSupport.m_uVertexIdB) ||
        oSimplex.ContainsPointApprox(oSupport.m_v3Point))
    {
      bConverged = (fVLenSq <= (16.0f * kTolSq));
      break;
    }

    (void)oSimplex.PushVertex(oSupport);

    bool bContainsOrigin = false;
    SolveSimplexClosestToOrigin(oSimplex, v3V, bContainsOrigin, kTolSq);
    if (bContainsOrigin || (v3V.LengthSquared() <= kTolSq))
    {
      bConverged = true;
      break;
    }
  }

  if (!bConverged && (v3V.LengthSquared() > (16.0f * kTolSq)))
  {
    return false;
  }

  const float fClampedLambda = Clamp(fLambda, 0.0f, 1.0f);
  Vec3 v3ClosestMinkowski = Vec3::Zero();
  Vec3 v3ClosestA = Vec3::Zero();
  Vec3 v3ClosestB = Vec3::Zero();
  oSimplex.ComputeWitnessPoints(v3ClosestMinkowski, v3ClosestA, v3ClosestB);

  v3Normal = SafeNormalize(v3Normal, -v3UnitDir);
  if (Dot(v3Normal, v3UnitDir) > 0.0f)
  {
    v3Normal = -v3Normal;
  }

  _roOutHit.m_v3Point = v3ClosestB;
  _roOutHit.m_v3Normal = v3Normal;
  _roOutHit.m_fFraction = fClampedLambda;
  _roOutHit.m_fDistance = fClampedLambda * fDispLen;
  _roOutHit.m_fPenetrationDepth = 0.0f;
  _roOutHit.m_uFlags = kQueryHitFlagNone;
  return true;
}

bool SweepCapsuleSphere(
    const SCapsuleSweep& _oSweep,
    const SSphere& _oSphere,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  SCapsule oEffectiveCapsule;
  Vec3 v3UnitDir;
  Vec3 v3Disp;
  if (!_oSphere.IsValid() || !PrepareSweep(_oSweep, oEffectiveCapsule, v3UnitDir, v3Disp))
  {
    return false;
  }

  SContactManifold oManifold;
  if (TestCapsuleSphere(oEffectiveCapsule, _oSphere, oManifold))
  {
    if (!_bHitInitialOverlap)
    {
      return false;
    }
    PopulateInitialOverlapFromManifold(oManifold, _roOutHit);
    return true;
  }

  if (_oSweep.m_fMaxDistance <= 0.0f)
  {
    return false;
  }

  return ConvexCastGJK(
      MakeSupportProxy(oEffectiveCapsule),
      v3Disp,
      MakeSupportProxy(_oSphere),
      _roOutHit,
      false,
      kDefaultConvexCastMaxIterations);
}

bool SweepCapsuleAABB(
    const SCapsuleSweep& _oSweep,
    const SAABB& _oBox,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  SCapsule oEffectiveCapsule;
  Vec3 v3UnitDir;
  Vec3 v3Disp;
  if (!IsValidAABB(_oBox) || !PrepareSweep(_oSweep, oEffectiveCapsule, v3UnitDir, v3Disp))
  {
    return false;
  }

  SContactManifold oManifold;
  if (TestCapsuleAABB(oEffectiveCapsule, _oBox, oManifold))
  {
    if (!_bHitInitialOverlap)
    {
      return false;
    }
    PopulateInitialOverlapFromManifold(oManifold, _roOutHit);
    return true;
  }

  if (_oSweep.m_fMaxDistance <= 0.0f)
  {
    return false;
  }

  return ConvexCastGJK(
      MakeSupportProxy(oEffectiveCapsule),
      v3Disp,
      MakeSupportProxy(_oBox),
      _roOutHit,
      false,
      kDefaultConvexCastMaxIterations);
}

bool SweepCapsuleOrientedBox(
    const SCapsuleSweep& _oSweep,
    const SOrientedBox& _oBox,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  SCapsule oEffectiveCapsule;
  Vec3 v3UnitDir;
  Vec3 v3Disp;
  if (!_oBox.IsValid() || !PrepareSweep(_oSweep, oEffectiveCapsule, v3UnitDir, v3Disp))
  {
    return false;
  }

  const Quat qUnit = _oBox.m_qRotation.Normalize();
  const Quat qInv = qUnit.Conjugate();

  const SCapsule oLocalCapsule(
      qInv.Rotate(oEffectiveCapsule.m_v3PointA - _oBox.m_v3Center),
      qInv.Rotate(oEffectiveCapsule.m_v3PointB - _oBox.m_v3Center),
      oEffectiveCapsule.m_fRadius);
  const Vec3 v3LocalDir = qInv.Rotate(v3UnitDir);
  const SCapsuleSweep oLocalSweep(oLocalCapsule, v3LocalDir, _oSweep.m_fMaxDistance, 0.0f);
  const SAABB oLocalBox(-_oBox.m_v3HalfExtents, _oBox.m_v3HalfExtents);

  if (!SweepCapsuleAABB(oLocalSweep, oLocalBox, _roOutHit, _bHitInitialOverlap))
  {
    return false;
  }

  _roOutHit.m_v3Point = _oBox.m_v3Center + qUnit.Rotate(_roOutHit.m_v3Point);
  _roOutHit.m_v3Normal = SafeNormalize(qUnit.Rotate(_roOutHit.m_v3Normal), -v3UnitDir);
  if (!_roOutHit.IsInitialOverlap() && (Dot(_roOutHit.m_v3Normal, v3UnitDir) > 0.0f))
  {
    _roOutHit.m_v3Normal = -_roOutHit.m_v3Normal;
  }
  return true;
}

bool SweepCapsuleCapsule(
    const SCapsuleSweep& _oSweep,
    const SCapsule& _oTargetCapsule,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  SCapsule oEffectiveCapsule;
  Vec3 v3UnitDir;
  Vec3 v3Disp;
  if (!_oTargetCapsule.IsValid() || !PrepareSweep(_oSweep, oEffectiveCapsule, v3UnitDir, v3Disp))
  {
    return false;
  }

  SContactManifold oManifold;
  if (TestCapsuleCapsule(oEffectiveCapsule, _oTargetCapsule, oManifold))
  {
    if (!_bHitInitialOverlap)
    {
      return false;
    }
    PopulateInitialOverlapFromManifold(oManifold, _roOutHit);
    return true;
  }

  if (_oSweep.m_fMaxDistance <= 0.0f)
  {
    return false;
  }

  return ConvexCastGJK(
      MakeSupportProxy(oEffectiveCapsule),
      v3Disp,
      MakeSupportProxy(_oTargetCapsule),
      _roOutHit,
      false,
      kDefaultConvexCastMaxIterations);
}

bool SweepCapsuleConvexHull(
    const SCapsuleSweep& _oSweep,
    const STransformedConvexHull& _oHull,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  SCapsule oEffectiveCapsule;
  Vec3 v3UnitDir;
  Vec3 v3Disp;
  if (!_oHull.IsValid() || !PrepareSweep(_oSweep, oEffectiveCapsule, v3UnitDir, v3Disp))
  {
    return false;
  }

  return ConvexCastGJK(
      MakeSupportProxy(oEffectiveCapsule),
      v3Disp,
      MakeSupportProxy(_oHull),
      _roOutHit,
      _bHitInitialOverlap,
      kDefaultConvexCastMaxIterations);
}

bool SweepCapsuleBodyShape(
    const SCapsuleSweep& _oSweep,
    const SBodyShape& _oShape,
    const Vec3& _v3BodyPosition,
    const Quat& _qBodyRotation,
    const SConvexHull* _pConvexHull,
    SSweepHit& _roOutHit,
    bool _bHitInitialOverlap) noexcept
{
  _roOutHit.Reset();

  if (!_oShape.IsValid() ||
      !IsFiniteVec3(_v3BodyPosition) ||
      !IsFiniteQuat(_qBodyRotation) ||
      (_qBodyRotation.LengthSquared() <= core::math::kNormalizeEpsilon))
  {
    return false;
  }

  switch (_oShape.m_eType)
  {
  case EBodyShapeType::Sphere:
    return SweepCapsuleSphere(
        _oSweep,
        MakeWorldSphere(_oShape, _v3BodyPosition, _qBodyRotation),
        _roOutHit,
        _bHitInitialOverlap);

  case EBodyShapeType::Box:
    return SweepCapsuleOrientedBox(
        _oSweep,
        MakeWorldOrientedBox(_oShape, _v3BodyPosition, _qBodyRotation),
        _roOutHit,
        _bHitInitialOverlap);

  case EBodyShapeType::Capsule:
    return SweepCapsuleCapsule(
        _oSweep,
        MakeWorldCapsule(_oShape, _v3BodyPosition, _qBodyRotation),
        _roOutHit,
        _bHitInitialOverlap);

  case EBodyShapeType::ConvexHull:
  {
    if ((_pConvexHull == nullptr) || !_pConvexHull->IsValid())
    {
      return false;
    }
    const STransformedConvexHull oWorldHull(
        _pConvexHull->GetView(),
        MakeWorldHullTransform(_oShape, _v3BodyPosition, _qBodyRotation));
    return SweepCapsuleConvexHull(_oSweep, oWorldHull, _roOutHit, _bHitInitialOverlap);
  }
  }

  return false;
}

} // namespace physics
