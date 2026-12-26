#include "physics/ConvexHull.h"

#include "physics/ContactManifold.h"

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

[[nodiscard]] bool IsFiniteQuat(const core::math::Quat& _qQuat) noexcept
{
  return std::isfinite(_qQuat.m_fX) &&
         std::isfinite(_qQuat.m_fY) &&
         std::isfinite(_qQuat.m_fZ) &&
         std::isfinite(_qQuat.m_fW);
}

[[nodiscard]] core::math::Vec3 SafeNormalizeDirection(
    const core::math::Vec3& _v3Direction) noexcept
{
  const float fLenSq = _v3Direction.LengthSquared();
  if (!std::isfinite(fLenSq) || fLenSq <= kDegenerateAxisEpsilonSq)
  {
    return kDefaultSeparationNormal;
  }
  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  return _v3Direction * fInvLen;
}

[[nodiscard]] bool TryAppendWeldedVertex(
    core::math::Vec3* _pDest,
    uint32_t& _uIoCount,
    uint32_t _uCapacity,
    const core::math::Vec3& _v3Candidate,
    float _fWeldEpsilonSq) noexcept
{
  for (uint32_t uIdx = 0u; uIdx < _uIoCount; ++uIdx)
  {
    if (core::math::DistanceSquared(_pDest[uIdx], _v3Candidate) <= _fWeldEpsilonSq)
    {
      return true;
    }
  }

  if (_uIoCount >= _uCapacity)
  {
    return false;
  }

  _pDest[_uIoCount] = _v3Candidate;
  ++_uIoCount;
  return true;
}

[[nodiscard]] core::math::Vec3 SupportConvexHullViewCallback(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const auto* pHull = static_cast<const SConvexHullView*>(_pShapeContext);
  return pHull->ComputeLocalSupport(_v3WorldDirection, _puOutVertexId);
}

[[nodiscard]] core::math::Vec3 SupportConvexHullCallback(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const auto* pHull = static_cast<const SConvexHull*>(_pShapeContext);
  return pHull->ComputeLocalSupport(_v3WorldDirection, _puOutVertexId);
}

[[nodiscard]] core::math::Vec3 SupportTransformedConvexHullCallback(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const auto* pTransformed = static_cast<const STransformedConvexHull*>(_pShapeContext);
  return pTransformed->ComputeSupport(_v3WorldDirection, _puOutVertexId);
}

[[nodiscard]] core::math::Vec3 SupportSphereImpl(
    const SSphere& _oSphere,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  if (_puOutVertexId != nullptr)
  {
    *_puOutVertexId = kInvalidSupportVertexId;
  }

  if (_oSphere.m_fRadius <= 0.0f)
  {
    return _oSphere.m_v3Center;
  }

  const core::math::Vec3 v3UnitDir = SafeNormalizeDirection(_v3WorldDirection);
  return _oSphere.m_v3Center + (v3UnitDir * _oSphere.m_fRadius);
}

[[nodiscard]] core::math::Vec3 SupportAABBImpl(
    const SAABB& _oBox,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const uint32_t uBitX = (_v3WorldDirection.m_fX >= 0.0f) ? 1u : 0u;
  const uint32_t uBitY = (_v3WorldDirection.m_fY >= 0.0f) ? 2u : 0u;
  const uint32_t uBitZ = (_v3WorldDirection.m_fZ >= 0.0f) ? 4u : 0u;

  if (_puOutVertexId != nullptr)
  {
    *_puOutVertexId = uBitX | uBitY | uBitZ;
  }

  return core::math::Vec3(
      (uBitX != 0u) ? _oBox.m_v3Max.m_fX : _oBox.m_v3Min.m_fX,
      (uBitY != 0u) ? _oBox.m_v3Max.m_fY : _oBox.m_v3Min.m_fY,
      (uBitZ != 0u) ? _oBox.m_v3Max.m_fZ : _oBox.m_v3Min.m_fZ);
}

[[nodiscard]] core::math::Vec3 SupportCapsuleImpl(
    const SCapsule& _oCapsule,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  if (_puOutVertexId != nullptr)
  {
    *_puOutVertexId = kInvalidSupportVertexId;
  }

  const float fDotA = core::math::Dot(_oCapsule.m_v3PointA, _v3WorldDirection);
  const float fDotB = core::math::Dot(_oCapsule.m_v3PointB, _v3WorldDirection);
  const core::math::Vec3 v3Endpoint = (fDotB > fDotA) ? _oCapsule.m_v3PointB : _oCapsule.m_v3PointA;

  if (_oCapsule.m_fRadius <= 0.0f)
  {
    return v3Endpoint;
  }

  const core::math::Vec3 v3UnitDir = SafeNormalizeDirection(_v3WorldDirection);
  return v3Endpoint + (v3UnitDir * _oCapsule.m_fRadius);
}

[[nodiscard]] core::math::Vec3 SupportSphereCallback(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const auto* pSphere = static_cast<const SSphere*>(_pShapeContext);
  return SupportSphereImpl(*pSphere, _v3WorldDirection, _puOutVertexId);
}

[[nodiscard]] core::math::Vec3 SupportAABBCallback(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const auto* pBox = static_cast<const SAABB*>(_pShapeContext);
  return SupportAABBImpl(*pBox, _v3WorldDirection, _puOutVertexId);
}

[[nodiscard]] core::math::Vec3 SupportCapsuleCallback(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const auto* pCapsule = static_cast<const SCapsule*>(_pShapeContext);
  return SupportCapsuleImpl(*pCapsule, _v3WorldDirection, _puOutVertexId);
}

[[nodiscard]] core::math::Vec3 SupportCollisionPrimitiveCallback(
    const void* _pShapeContext,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) noexcept
{
  const auto* pPrimitive = static_cast<const SCollisionPrimitive*>(_pShapeContext);
  switch (pPrimitive->m_eType)
  {
    case EColliderType::Sphere:
      return SupportSphereImpl(pPrimitive->m_uData.m_oSphere, _v3WorldDirection, _puOutVertexId);
    case EColliderType::AABB:
      return SupportAABBImpl(pPrimitive->m_uData.m_oAABB, _v3WorldDirection, _puOutVertexId);
    case EColliderType::Capsule:
      return SupportCapsuleImpl(pPrimitive->m_uData.m_oCapsule, _v3WorldDirection, _puOutVertexId);
  }

  if (_puOutVertexId != nullptr)
  {
    *_puOutVertexId = kInvalidSupportVertexId;
  }
  return core::math::Vec3::Zero();
}

} // namespace

// ============================================================================
// SConvexTransform
// ============================================================================

SConvexTransform SConvexTransform::FromPositionRotation(
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation) noexcept
{
  return FromTRS(_v3Position, _qRotation, core::math::Vec3::One());
}

SConvexTransform SConvexTransform::FromTRS(
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation,
    const core::math::Vec3& _v3Scale) noexcept
{
  core::math::Quat qStoredRotation = _qRotation;
  if (IsFiniteQuat(_qRotation) &&
      (_qRotation.LengthSquared() > core::math::kNormalizeEpsilon * core::math::kNormalizeEpsilon))
  {
    qStoredRotation = _qRotation.Normalize();
  }
  return SConvexTransform(_v3Position, qStoredRotation, _v3Scale);
}

bool SConvexTransform::IsValid() const noexcept
{
  if (!IsFiniteVec3(m_v3Position) || !IsFiniteQuat(m_qRotation) || !IsFiniteVec3(m_v3Scale))
  {
    return false;
  }

  const float fNormSq = m_qRotation.LengthSquared();
  if (!std::isfinite(fNormSq) ||
      (fNormSq <= core::math::kNormalizeEpsilon * core::math::kNormalizeEpsilon))
  {
    return false;
  }

  return (m_v3Scale.m_fX >= 0.0f) &&
         (m_v3Scale.m_fY >= 0.0f) &&
         (m_v3Scale.m_fZ >= 0.0f);
}

core::math::Vec3 SConvexTransform::TransformPoint(
    const core::math::Vec3& _v3LocalPoint) const noexcept
{
  const core::math::Quat qUnit = m_qRotation.Normalize();
  const core::math::Vec3 v3Scaled = m_v3Scale * _v3LocalPoint;
  return m_v3Position + qUnit.Rotate(v3Scaled);
}

core::math::Vec3 SConvexTransform::InverseTransformSupportDirection(
    const core::math::Vec3& _v3WorldDirection) const noexcept
{
  const core::math::Quat qUnit = m_qRotation.Normalize();
  const core::math::Vec3 v3Unrotated = qUnit.Conjugate().Rotate(_v3WorldDirection);
  return m_v3Scale * v3Unrotated;
}

bool SConvexTransform::operator==(const SConvexTransform& _oRhs) const noexcept
{
  return (m_qRotation == _oRhs.m_qRotation) &&
         (m_v3Position == _oRhs.m_v3Position) &&
         (m_v3Scale == _oRhs.m_v3Scale);
}

bool SConvexTransform::operator!=(const SConvexTransform& _oRhs) const noexcept
{
  return !(*this == _oRhs);
}

// ============================================================================
// SConvexHullView
// ============================================================================

SConvexHullView SConvexHullView::FromVertices(
    const core::math::Vec3* _pVertices,
    uint32_t _uVertexCount,
    float _fMargin) noexcept
{
  if ((_pVertices == nullptr) ||
      (_uVertexCount == 0u) ||
      !std::isfinite(_fMargin) ||
      (_fMargin < 0.0f))
  {
    return SConvexHullView{};
  }

  double dSumX = 0.0;
  double dSumY = 0.0;
  double dSumZ = 0.0;
  for (uint32_t uIdx = 0u; uIdx < _uVertexCount; ++uIdx)
  {
    const core::math::Vec3& rVertex = _pVertices[uIdx];
    if (!IsFiniteVec3(rVertex))
    {
      return SConvexHullView{};
    }
    dSumX += static_cast<double>(rVertex.m_fX);
    dSumY += static_cast<double>(rVertex.m_fY);
    dSumZ += static_cast<double>(rVertex.m_fZ);
  }

  const double dInvCount = 1.0 / static_cast<double>(_uVertexCount);
  const core::math::Vec3 v3Centroid(
      static_cast<float>(dSumX * dInvCount),
      static_cast<float>(dSumY * dInvCount),
      static_cast<float>(dSumZ * dInvCount));

  return SConvexHullView(_pVertices, _uVertexCount, v3Centroid, _fMargin);
}

bool SConvexHullView::IsValid() const noexcept
{
  if ((m_pVertices == nullptr) ||
      (m_uVertexCount == 0u) ||
      !std::isfinite(m_fMargin) ||
      (m_fMargin < 0.0f) ||
      !IsFiniteVec3(m_v3Centroid))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < m_uVertexCount; ++uIdx)
  {
    if (!IsFiniteVec3(m_pVertices[uIdx]))
    {
      return false;
    }
  }
  return true;
}

core::math::Vec3 SConvexHullView::ComputeLocalSupport(
    const core::math::Vec3& _v3LocalDirection,
    uint32_t* _puOutVertexId) const noexcept
{
  if ((m_pVertices == nullptr) || (m_uVertexCount == 0u))
  {
    if (_puOutVertexId != nullptr)
    {
      *_puOutVertexId = kInvalidSupportVertexId;
    }
    return core::math::Vec3::Zero();
  }

  uint32_t uBestIdx = 0u;
  float fBestDot = core::math::Dot(m_pVertices[0u], _v3LocalDirection);
  for (uint32_t uIdx = 1u; uIdx < m_uVertexCount; ++uIdx)
  {
    const float fDot = core::math::Dot(m_pVertices[uIdx], _v3LocalDirection);
    if (fDot > fBestDot)
    {
      fBestDot = fDot;
      uBestIdx = uIdx;
    }
  }

  if (_puOutVertexId != nullptr)
  {
    *_puOutVertexId = uBestIdx;
  }

  core::math::Vec3 v3Support = m_pVertices[uBestIdx];
  if (m_fMargin > 0.0f)
  {
    const core::math::Vec3 v3UnitDir = SafeNormalizeDirection(_v3LocalDirection);
    v3Support += v3UnitDir * m_fMargin;
  }
  return v3Support;
}

core::math::Vec3 SConvexHullView::ComputeWorldSupport(
    const SConvexTransform& _oTransform,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) const noexcept
{
  if ((m_pVertices == nullptr) || (m_uVertexCount == 0u))
  {
    if (_puOutVertexId != nullptr)
    {
      *_puOutVertexId = kInvalidSupportVertexId;
    }
    return core::math::Vec3::Zero();
  }

  const core::math::Vec3 v3LocalDir =
      _oTransform.InverseTransformSupportDirection(_v3WorldDirection);

  uint32_t uBestIdx = 0u;
  float fBestDot = core::math::Dot(m_pVertices[0u], v3LocalDir);
  for (uint32_t uIdx = 1u; uIdx < m_uVertexCount; ++uIdx)
  {
    const float fDot = core::math::Dot(m_pVertices[uIdx], v3LocalDir);
    if (fDot > fBestDot)
    {
      fBestDot = fDot;
      uBestIdx = uIdx;
    }
  }

  if (_puOutVertexId != nullptr)
  {
    *_puOutVertexId = uBestIdx;
  }

  core::math::Vec3 v3WorldSupport = _oTransform.TransformPoint(m_pVertices[uBestIdx]);
  if (m_fMargin > 0.0f)
  {
    const core::math::Vec3 v3UnitDir = SafeNormalizeDirection(_v3WorldDirection);
    v3WorldSupport += v3UnitDir * m_fMargin;
  }
  return v3WorldSupport;
}

SAABB SConvexHullView::ComputeLocalBounds() const noexcept
{
  if (!IsValid())
  {
    return SAABB::Empty();
  }

  core::math::Vec3 v3Min = m_pVertices[0u];
  core::math::Vec3 v3Max = m_pVertices[0u];
  for (uint32_t uIdx = 1u; uIdx < m_uVertexCount; ++uIdx)
  {
    v3Min = core::math::Min(v3Min, m_pVertices[uIdx]);
    v3Max = core::math::Max(v3Max, m_pVertices[uIdx]);
  }

  if (m_fMargin > 0.0f)
  {
    const core::math::Vec3 v3Margin(m_fMargin);
    v3Min -= v3Margin;
    v3Max += v3Margin;
  }
  return SAABB(v3Min, v3Max);
}

SAABB SConvexHullView::ComputeWorldBounds(const SConvexTransform& _oTransform) const noexcept
{
  if (!IsValid() || !_oTransform.IsValid())
  {
    return SAABB::Empty();
  }

  const core::math::Vec3 v3First = _oTransform.TransformPoint(m_pVertices[0u]);
  core::math::Vec3 v3Min = v3First;
  core::math::Vec3 v3Max = v3First;
  for (uint32_t uIdx = 1u; uIdx < m_uVertexCount; ++uIdx)
  {
    const core::math::Vec3 v3World = _oTransform.TransformPoint(m_pVertices[uIdx]);
    v3Min = core::math::Min(v3Min, v3World);
    v3Max = core::math::Max(v3Max, v3World);
  }

  if (m_fMargin > 0.0f)
  {
    const core::math::Vec3 v3Margin(m_fMargin);
    v3Min -= v3Margin;
    v3Max += v3Margin;
  }
  return SAABB(v3Min, v3Max);
}

// ============================================================================
// SConvexHull
// ============================================================================

SConvexHull SConvexHull::FromPoints(
    const core::math::Vec3* _pPoints,
    uint32_t _uCount,
    float _fMargin,
    float _fWeldEpsilon) noexcept
{
  if ((_pPoints == nullptr) ||
      (_uCount == 0u) ||
      !std::isfinite(_fMargin) ||
      (_fMargin < 0.0f) ||
      !std::isfinite(_fWeldEpsilon) ||
      (_fWeldEpsilon < 0.0f))
  {
    return SConvexHull{};
  }

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    if (!IsFiniteVec3(_pPoints[uIdx]))
    {
      return SConvexHull{};
    }
  }

  const float fWeldEpsSq = _fWeldEpsilon * _fWeldEpsilon;
  SConvexHull oHull;
  bool bOverflowed = false;

  // First pass: weld unique points directly if they fit within kMaxConvexHullVertices.
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    if (!TryAppendWeldedVertex(
            oHull.m_av3Vertices,
            oHull.m_uVertexCount,
            kMaxConvexHullVertices,
            _pPoints[uIdx],
            fWeldEpsSq))
    {
      bOverflowed = true;
      break;
    }
  }

  // Second pass (only if unique points > kMaxConvexHullVertices):
  // Deterministic 26-direction extremal seed + furthest-point sampling, zero heap allocation.
  if (bOverflowed)
  {
    oHull.m_uVertexCount = 0u;

    for (int32_t iDz = -1; iDz <= 1; ++iDz)
    {
      for (int32_t iDy = -1; iDy <= 1; ++iDy)
      {
        for (int32_t iDx = -1; iDx <= 1; ++iDx)
        {
          if ((iDx == 0) && (iDy == 0) && (iDz == 0))
          {
            continue;
          }

          const core::math::Vec3 v3Dir(
              static_cast<float>(iDx),
              static_cast<float>(iDy),
              static_cast<float>(iDz));
          uint32_t uBestIdx = 0u;
          float fBestDot = core::math::Dot(_pPoints[0u], v3Dir);
          for (uint32_t uIdx = 1u; uIdx < _uCount; ++uIdx)
          {
            const float fDot = core::math::Dot(_pPoints[uIdx], v3Dir);
            if (fDot > fBestDot)
            {
              fBestDot = fDot;
              uBestIdx = uIdx;
            }
          }

          (void)TryAppendWeldedVertex(
              oHull.m_av3Vertices,
              oHull.m_uVertexCount,
              kMaxConvexHullVertices,
              _pPoints[uBestIdx],
              fWeldEpsSq);
        }
      }
    }

    while (oHull.m_uVertexCount < kMaxConvexHullVertices)
    {
      uint32_t uFurthestIdx = 0u;
      float fBestMinDistSq = -1.0f;

      for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
      {
        float fMinDistSq = core::math::DistanceSquared(_pPoints[uIdx], oHull.m_av3Vertices[0u]);
        for (uint32_t uSel = 1u; uSel < oHull.m_uVertexCount; ++uSel)
        {
          const float fDistSq =
              core::math::DistanceSquared(_pPoints[uIdx], oHull.m_av3Vertices[uSel]);
          if (fDistSq < fMinDistSq)
          {
            fMinDistSq = fDistSq;
          }
        }

        if (fMinDistSq > fBestMinDistSq)
        {
          fBestMinDistSq = fMinDistSq;
          uFurthestIdx = uIdx;
        }
      }

      if (fBestMinDistSq <= fWeldEpsSq)
      {
        break;
      }

      oHull.m_av3Vertices[oHull.m_uVertexCount] = _pPoints[uFurthestIdx];
      ++oHull.m_uVertexCount;
    }
  }

  if (oHull.m_uVertexCount == 0u)
  {
    return SConvexHull{};
  }

  double dSumX = 0.0;
  double dSumY = 0.0;
  double dSumZ = 0.0;
  core::math::Vec3 v3Min = oHull.m_av3Vertices[0u];
  core::math::Vec3 v3Max = oHull.m_av3Vertices[0u];
  for (uint32_t uIdx = 0u; uIdx < oHull.m_uVertexCount; ++uIdx)
  {
    const core::math::Vec3& rV = oHull.m_av3Vertices[uIdx];
    dSumX += static_cast<double>(rV.m_fX);
    dSumY += static_cast<double>(rV.m_fY);
    dSumZ += static_cast<double>(rV.m_fZ);
    v3Min = core::math::Min(v3Min, rV);
    v3Max = core::math::Max(v3Max, rV);
  }

  const double dInvCount = 1.0 / static_cast<double>(oHull.m_uVertexCount);
  oHull.m_v3Centroid = core::math::Vec3(
      static_cast<float>(dSumX * dInvCount),
      static_cast<float>(dSumY * dInvCount),
      static_cast<float>(dSumZ * dInvCount));

  oHull.m_fMargin = _fMargin;
  if (_fMargin > 0.0f)
  {
    const core::math::Vec3 v3Margin(_fMargin);
    v3Min -= v3Margin;
    v3Max += v3Margin;
  }
  oHull.m_oLocalBounds = SAABB(v3Min, v3Max);

  return oHull;
}

SConvexHull SConvexHull::MakeBox(
    const core::math::Vec3& _v3HalfExtents,
    float _fMargin) noexcept
{
  if (!IsFiniteVec3(_v3HalfExtents) ||
      (_v3HalfExtents.m_fX < 0.0f) ||
      (_v3HalfExtents.m_fY < 0.0f) ||
      (_v3HalfExtents.m_fZ < 0.0f) ||
      !std::isfinite(_fMargin) ||
      (_fMargin < 0.0f))
  {
    return SConvexHull{};
  }

  const float fHx = _v3HalfExtents.m_fX;
  const float fHy = _v3HalfExtents.m_fY;
  const float fHz = _v3HalfExtents.m_fZ;

  const core::math::Vec3 av3Corners[8u] = {
      core::math::Vec3(-fHx, -fHy, -fHz),
      core::math::Vec3( fHx, -fHy, -fHz),
      core::math::Vec3(-fHx,  fHy, -fHz),
      core::math::Vec3( fHx,  fHy, -fHz),
      core::math::Vec3(-fHx, -fHy,  fHz),
      core::math::Vec3( fHx, -fHy,  fHz),
      core::math::Vec3(-fHx,  fHy,  fHz),
      core::math::Vec3( fHx,  fHy,  fHz),
  };

  return FromPoints(av3Corners, 8u, _fMargin, kConvexVertexWeldEpsilon);
}

SConvexHull SConvexHull::MakeTetrahedron(
    const core::math::Vec3& _v3A,
    const core::math::Vec3& _v3B,
    const core::math::Vec3& _v3C,
    const core::math::Vec3& _v3D,
    float _fMargin) noexcept
{
  const core::math::Vec3 av3Points[4u] = {_v3A, _v3B, _v3C, _v3D};
  return FromPoints(av3Points, 4u, _fMargin, kConvexVertexWeldEpsilon);
}

bool SConvexHull::IsValid() const noexcept
{
  if ((m_uVertexCount == 0u) ||
      (m_uVertexCount > kMaxConvexHullVertices) ||
      !std::isfinite(m_fMargin) ||
      (m_fMargin < 0.0f) ||
      !IsFiniteVec3(m_v3Centroid) ||
      !IsValidAABB(m_oLocalBounds))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < m_uVertexCount; ++uIdx)
  {
    if (!IsFiniteVec3(m_av3Vertices[uIdx]))
    {
      return false;
    }
  }
  return true;
}

SConvexHullView SConvexHull::GetView() const& noexcept
{
  if (m_uVertexCount == 0u)
  {
    return SConvexHullView{};
  }
  return SConvexHullView(m_av3Vertices, m_uVertexCount, m_v3Centroid, m_fMargin);
}

SAABB SConvexHull::ComputeLocalBounds() const noexcept
{
  return GetView().ComputeLocalBounds();
}

SAABB SConvexHull::ComputeWorldBounds(const SConvexTransform& _oTransform) const noexcept
{
  return GetView().ComputeWorldBounds(_oTransform);
}

core::math::Vec3 SConvexHull::ComputeLocalSupport(
    const core::math::Vec3& _v3LocalDirection,
    uint32_t* _puOutVertexId) const noexcept
{
  return GetView().ComputeLocalSupport(_v3LocalDirection, _puOutVertexId);
}

core::math::Vec3 SConvexHull::ComputeWorldSupport(
    const SConvexTransform& _oTransform,
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) const noexcept
{
  return GetView().ComputeWorldSupport(_oTransform, _v3WorldDirection, _puOutVertexId);
}

// ============================================================================
// STransformedConvexHull
// ============================================================================

bool STransformedConvexHull::IsValid() const noexcept
{
  return m_oHull.IsValid() && m_oTransform.IsValid();
}

core::math::Vec3 STransformedConvexHull::GetWorldCenter() const noexcept
{
  return m_oTransform.TransformPoint(m_oHull.m_v3Centroid);
}

SAABB STransformedConvexHull::ComputeBounds() const noexcept
{
  return m_oHull.ComputeWorldBounds(m_oTransform);
}

core::math::Vec3 STransformedConvexHull::ComputeSupport(
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) const noexcept
{
  return m_oHull.ComputeWorldSupport(m_oTransform, _v3WorldDirection, _puOutVertexId);
}

// ============================================================================
// SConvexSupportProxy
// ============================================================================

bool SConvexSupportProxy::IsValid() const noexcept
{
  return m_bIsValid &&
         (m_pfncSupport != nullptr) &&
         (m_pShapeContext != nullptr) &&
         IsFiniteVec3(m_v3Center);
}

core::math::Vec3 SConvexSupportProxy::ComputeSupport(
    const core::math::Vec3& _v3WorldDirection,
    uint32_t* _puOutVertexId) const noexcept
{
  if (!IsValid())
  {
    if (_puOutVertexId != nullptr)
    {
      *_puOutVertexId = kInvalidSupportVertexId;
    }
    return core::math::Vec3::Zero();
  }
  return m_pfncSupport(m_pShapeContext, _v3WorldDirection, _puOutVertexId);
}

// ============================================================================
// Support Proxy Factories
// ============================================================================

SConvexSupportProxy MakeSupportProxy(const SConvexHullView& _oWorldHull) noexcept
{
  if (!_oWorldHull.IsValid())
  {
    return SConvexSupportProxy{};
  }
  return SConvexSupportProxy(
      &SupportConvexHullViewCallback,
      &_oWorldHull,
      _oWorldHull.m_v3Centroid,
      true);
}

SConvexSupportProxy MakeSupportProxy(const SConvexHull& _oWorldHull) noexcept
{
  if (!_oWorldHull.IsValid())
  {
    return SConvexSupportProxy{};
  }
  return SConvexSupportProxy(
      &SupportConvexHullCallback,
      &_oWorldHull,
      _oWorldHull.m_v3Centroid,
      true);
}

SConvexSupportProxy MakeSupportProxy(
    const STransformedConvexHull& _oTransformedHull) noexcept
{
  if (!_oTransformedHull.IsValid())
  {
    return SConvexSupportProxy{};
  }
  return SConvexSupportProxy(
      &SupportTransformedConvexHullCallback,
      &_oTransformedHull,
      _oTransformedHull.GetWorldCenter(),
      true);
}

SConvexSupportProxy MakeSupportProxy(const SSphere& _oSphere) noexcept
{
  if (!_oSphere.IsValid())
  {
    return SConvexSupportProxy{};
  }
  return SConvexSupportProxy(
      &SupportSphereCallback,
      &_oSphere,
      _oSphere.m_v3Center,
      true);
}

SConvexSupportProxy MakeSupportProxy(const SAABB& _oBox) noexcept
{
  if (!IsValidAABB(_oBox))
  {
    return SConvexSupportProxy{};
  }
  return SConvexSupportProxy(
      &SupportAABBCallback,
      &_oBox,
      _oBox.Center(),
      true);
}

SConvexSupportProxy MakeSupportProxy(const SCapsule& _oCapsule) noexcept
{
  if (!_oCapsule.IsValid())
  {
    return SConvexSupportProxy{};
  }
  return SConvexSupportProxy(
      &SupportCapsuleCallback,
      &_oCapsule,
      _oCapsule.Center(),
      true);
}

SConvexSupportProxy MakeSupportProxy(const SCollisionPrimitive& _oPrimitive) noexcept
{
  if (!_oPrimitive.IsValid())
  {
    return SConvexSupportProxy{};
  }

  core::math::Vec3 v3Center = core::math::Vec3::Zero();
  switch (_oPrimitive.m_eType)
  {
    case EColliderType::Sphere:
      v3Center = _oPrimitive.m_uData.m_oSphere.m_v3Center;
      break;
    case EColliderType::AABB:
      v3Center = _oPrimitive.m_uData.m_oAABB.Center();
      break;
    case EColliderType::Capsule:
      v3Center = _oPrimitive.m_uData.m_oCapsule.Center();
      break;
  }

  return SConvexSupportProxy(
      &SupportCollisionPrimitiveCallback,
      &_oPrimitive,
      v3Center,
      true);
}

} // namespace physics
