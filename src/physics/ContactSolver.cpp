#include "physics/ContactSolver.h"

#include "physics/EPA.h"
#include "physics/GJK.h"
#include "physics/Narrowphase.h"
#include "physics/RigidBodyPool.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>

namespace physics
{

namespace
{

using core::math::AABB;
using core::math::Clamp;
using core::math::Cross;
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

[[nodiscard]] Vec3 ApplyRotationLockMask(const Vec3& _v3AngularVel, uint32_t _uFlags) noexcept
{
  return Vec3(
      ((_uFlags & EBodyFlags::LockRotationX) != 0u) ? 0.0f : _v3AngularVel.m_fX,
      ((_uFlags & EBodyFlags::LockRotationY) != 0u) ? 0.0f : _v3AngularVel.m_fY,
      ((_uFlags & EBodyFlags::LockRotationZ) != 0u) ? 0.0f : _v3AngularVel.m_fZ);
}

// Builds a clipped polygon vertex carrying a deterministic warm-start feature ID.
struct SClipVertex
{
  Vec3 m_v3Pos = Vec3::Zero();
  uint32_t m_uFeatureId = 0u;
};

// Clips polygon [_pIn .. _pIn + _uInCount) against half-space:
//   Dot(P - _v3PlaneOrigin, _v3PlaneNormal) <= _fPlaneExtent
// Returns output vertex count (clamped to max 8).
[[nodiscard]] uint32_t ClipPolygonAgainstPlane(
    const SClipVertex* _pIn,
    uint32_t _uInCount,
    const Vec3& _v3PlaneOrigin,
    const Vec3& _v3PlaneNormal,
    float _fPlaneExtent,
    uint32_t _uPlaneTag,
    SClipVertex* _pOut) noexcept
{
  if (_uInCount == 0u)
  {
    return 0u;
  }

  constexpr uint32_t kMaxClipVerts = 8u;
  uint32_t uOutCount = 0u;

  for (uint32_t uI = 0u; uI < _uInCount; ++uI)
  {
    const SClipVertex& rA = _pIn[uI];
    const SClipVertex& rB = _pIn[(uI + 1u) % _uInCount];

    const float fDistA = Dot(rA.m_v3Pos - _v3PlaneOrigin, _v3PlaneNormal) - _fPlaneExtent;
    const float fDistB = Dot(rB.m_v3Pos - _v3PlaneOrigin, _v3PlaneNormal) - _fPlaneExtent;
    const bool bInsideA = (fDistA <= 0.0f);
    const bool bInsideB = (fDistB <= 0.0f);

    if (bInsideA && (uOutCount < kMaxClipVerts))
    {
      _pOut[uOutCount++] = rA;
    }

    if ((bInsideA != bInsideB) && (uOutCount < kMaxClipVerts))
    {
      const float fDenom = fDistA - fDistB;
      const float fT = (std::fabs(fDenom) > 1.0e-12f) ? Clamp(fDistA / fDenom, 0.0f, 1.0f) : 0.0f;

      SClipVertex oHit;
      oHit.m_v3Pos = rA.m_v3Pos + (rB.m_v3Pos - rA.m_v3Pos) * fT;
      // Deterministic edge-plane intersection feature tag.
      const uint32_t uEdgeBase = bInsideA ? rA.m_uFeatureId : rB.m_uFeatureId;
      oHit.m_uFeatureId = (uEdgeBase & 0x00FFFFFFu) ^ (_uPlaneTag << 20u) ^ (uI << 16u);
      _pOut[uOutCount++] = oHit;
    }
  }

  return uOutCount;
}

[[nodiscard]] float Cross2D(
    float _fAx,
    float _fAy,
    float _fBx,
    float _fBy) noexcept
{
  return (_fAx * _fBy) - (_fAy * _fBx);
}

// Reduces >4 coplanar contact candidates to kMaxManifoldPoints (4) maximizing support quad area.
void ReduceContactPointsToFour(
    const SContactPoint* _pCandidates,
    uint32_t _uCandidateCount,
    const Vec3& _v3PlaneOrigin,
    const Vec3& _v3AxisU,
    const Vec3& _v3AxisV,
    SContactManifold& _roOutManifold) noexcept
{
  if (_uCandidateCount <= kMaxManifoldPoints)
  {
    for (uint32_t uI = 0u; uI < _uCandidateCount; ++uI)
    {
      (void)_roOutManifold.AddPoint(_pCandidates[uI]);
    }
    return;
  }

  float afU[8] = {};
  float afV[8] = {};
  const uint32_t uCount = Min(_uCandidateCount, 8u);
  for (uint32_t uI = 0u; uI < uCount; ++uI)
  {
    const Vec3 v3Rel = _pCandidates[uI].m_v3WorldPosition - _v3PlaneOrigin;
    afU[uI] = Dot(v3Rel, _v3AxisU);
    afV[uI] = Dot(v3Rel, _v3AxisV);
  }

  // Point 0: deepest penetration (deterministic tie-break by lowest index).
  uint32_t uIdx0 = 0u;
  float fBestDepth = _pCandidates[0u].m_fPenetration;
  for (uint32_t uI = 1u; uI < uCount; ++uI)
  {
    if (_pCandidates[uI].m_fPenetration > fBestDepth)
    {
      fBestDepth = _pCandidates[uI].m_fPenetration;
      uIdx0 = uI;
    }
  }

  // Point 1: farthest 2D point from Point 0.
  uint32_t uIdx1 = (uIdx0 == 0u) ? 1u : 0u;
  float fBestDistSq = -1.0f;
  for (uint32_t uI = 0u; uI < uCount; ++uI)
  {
    if (uI == uIdx0)
    {
      continue;
    }
    const float fDu = afU[uI] - afU[uIdx0];
    const float fDv = afV[uI] - afV[uIdx0];
    const float fDistSq = (fDu * fDu) + (fDv * fDv);
    if (fDistSq > fBestDistSq)
    {
      fBestDistSq = fDistSq;
      uIdx1 = uI;
    }
  }

  // Point 2: maximizes triangle area with (Point 0, Point 1).
  uint32_t uIdx2 = uIdx0;
  float fBestTriArea = -1.0f;
  const float fE01u = afU[uIdx1] - afU[uIdx0];
  const float fE01v = afV[uIdx1] - afV[uIdx0];
  for (uint32_t uI = 0u; uI < uCount; ++uI)
  {
    if ((uI == uIdx0) || (uI == uIdx1))
    {
      continue;
    }
    const float fArea = std::fabs(Cross2D(fE01u, fE01v, afU[uI] - afU[uIdx0], afV[uI] - afV[uIdx0]));
    if (fArea > fBestTriArea)
    {
      fBestTriArea = fArea;
      uIdx2 = uI;
    }
  }

  // Order triangle (q0, q1, q2) CCW in 2D for quad area maximization.
  uint32_t uQ0 = uIdx0;
  uint32_t uQ1 = uIdx1;
  uint32_t uQ2 = uIdx2;
  if (Cross2D(afU[uQ1] - afU[uQ0], afV[uQ1] - afV[uQ0],
              afU[uQ2] - afU[uQ0], afV[uQ2] - afV[uQ0]) < 0.0f)
  {
    std::swap(uQ1, uQ2);
  }

  // Point 3: maximizes external area added to CCW triangle (q0, q1, q2).
  uint32_t uIdx3 = uIdx0;
  float fBestQuadGain = -1.0f;
  for (uint32_t uI = 0u; uI < uCount; ++uI)
  {
    if ((uI == uIdx0) || (uI == uIdx1) || (uI == uIdx2))
    {
      continue;
    }
    const float fA0 = Cross2D(afU[uI] - afU[uQ0], afV[uI] - afV[uQ0],
                              afU[uQ1] - afU[uQ0], afV[uQ1] - afV[uQ0]);
    const float fA1 = Cross2D(afU[uI] - afU[uQ1], afV[uI] - afV[uQ1],
                              afU[uQ2] - afU[uQ1], afV[uQ2] - afV[uQ1]);
    const float fA2 = Cross2D(afU[uI] - afU[uQ2], afV[uI] - afV[uQ2],
                              afU[uQ0] - afU[uQ2], afV[uQ0] - afV[uQ2]);
    const float fGain = Max(fA0, Max(fA1, fA2));
    if (fGain > fBestQuadGain)
    {
      fBestQuadGain = fGain;
      uIdx3 = uI;
    }
  }

  // Fallback if all remaining candidates lay strictly inside the triangle.
  if (fBestQuadGain <= 0.0f)
  {
    float fBestFallback = -1.0f;
    for (uint32_t uI = 0u; uI < uCount; ++uI)
    {
      if ((uI == uIdx0) || (uI == uIdx1) || (uI == uIdx2))
      {
        continue;
      }
      const float fDu = afU[uI] - afU[uIdx2];
      const float fDv = afV[uI] - afV[uIdx2];
      const float fDistSq = (fDu * fDu) + (fDv * fDv);
      if (fDistSq > fBestFallback)
      {
        fBestFallback = fDistSq;
        uIdx3 = uI;
      }
    }
  }

  (void)_roOutManifold.AddPoint(_pCandidates[uIdx0]);
  (void)_roOutManifold.AddPoint(_pCandidates[uIdx1]);
  (void)_roOutManifold.AddPoint(_pCandidates[uIdx2]);
  (void)_roOutManifold.AddPoint(_pCandidates[uIdx3]);
}

// Computes the symmetric 3x3 world-space inverse inertia tensor I_w^-1 = R * diag(I_l^-1) * R^T,
// zeroing out locked world rotation rows and columns.
void ComputeWorldInverseInertia(
    const Quat& _qRot,
    const Vec3& _v3LocalInvInertia,
    uint32_t _uFlags,
    Vec3& _rv3OutDiag,
    float& _rfOutXY,
    float& _rfOutXZ,
    float& _rfOutYZ) noexcept
{
  const Quat qUnit = _qRot.Normalize();
  const Vec3 v3R0 = qUnit.Rotate(Vec3::UnitX());
  const Vec3 v3R1 = qUnit.Rotate(Vec3::UnitY());
  const Vec3 v3R2 = qUnit.Rotate(Vec3::UnitZ());

  const float fIx = _v3LocalInvInertia.m_fX;
  const float fIy = _v3LocalInvInertia.m_fY;
  const float fIz = _v3LocalInvInertia.m_fZ;

  float fM00 = (v3R0.m_fX * v3R0.m_fX * fIx) + (v3R1.m_fX * v3R1.m_fX * fIy) +
               (v3R2.m_fX * v3R2.m_fX * fIz);
  float fM11 = (v3R0.m_fY * v3R0.m_fY * fIx) + (v3R1.m_fY * v3R1.m_fY * fIy) +
               (v3R2.m_fY * v3R2.m_fY * fIz);
  float fM22 = (v3R0.m_fZ * v3R0.m_fZ * fIx) + (v3R1.m_fZ * v3R1.m_fZ * fIy) +
               (v3R2.m_fZ * v3R2.m_fZ * fIz);

  float fM01 = (v3R0.m_fX * v3R0.m_fY * fIx) + (v3R1.m_fX * v3R1.m_fY * fIy) +
               (v3R2.m_fX * v3R2.m_fY * fIz);
  float fM02 = (v3R0.m_fX * v3R0.m_fZ * fIx) + (v3R1.m_fX * v3R1.m_fZ * fIy) +
               (v3R2.m_fX * v3R2.m_fZ * fIz);
  float fM12 = (v3R0.m_fY * v3R0.m_fZ * fIx) + (v3R1.m_fY * v3R1.m_fZ * fIy) +
               (v3R2.m_fY * v3R2.m_fZ * fIz);

  if ((_uFlags & EBodyFlags::LockRotationX) != 0u)
  {
    fM00 = 0.0f;
    fM01 = 0.0f;
    fM02 = 0.0f;
  }
  if ((_uFlags & EBodyFlags::LockRotationY) != 0u)
  {
    fM11 = 0.0f;
    fM01 = 0.0f;
    fM12 = 0.0f;
  }
  if ((_uFlags & EBodyFlags::LockRotationZ) != 0u)
  {
    fM22 = 0.0f;
    fM02 = 0.0f;
    fM12 = 0.0f;
  }

  _rv3OutDiag = Vec3(fM00, fM11, fM22);
  _rfOutXY = fM01;
  _rfOutXZ = fM02;
  _rfOutYZ = fM12;
}

[[nodiscard]] float ComputeEffectiveMass(
    const SSolverBody& _rBodyA,
    const SSolverBody& _rBodyB,
    const Vec3& _v3LeverArmA,
    const Vec3& _v3LeverArmB,
    const Vec3& _v3Axis) noexcept
{
  const Vec3 v3RnA = Cross(_v3LeverArmA, _v3Axis);
  const Vec3 v3RnB = Cross(_v3LeverArmB, _v3Axis);
  const float fK = _rBodyA.m_fInvMass + _rBodyB.m_fInvMass +
                   Dot(v3RnA, _rBodyA.MultiplyWorldInvInertia(v3RnA)) +
                   Dot(v3RnB, _rBodyB.MultiplyWorldInvInertia(v3RnB));
  return (fK > kEffectiveMassEpsilon) ? (1.0f / fK) : 0.0f;
}

inline void ApplyImpulsePair(
    SSolverBody& _rBodyA,
    SSolverBody& _rBodyB,
    const Vec3& _v3LeverArmA,
    const Vec3& _v3LeverArmB,
    const Vec3& _v3Impulse) noexcept
{
  _rBodyA.m_v3LinearVelocity -= _v3Impulse * _rBodyA.m_fInvMass;
  _rBodyA.m_v3AngularVelocity -= _rBodyA.MultiplyWorldInvInertia(Cross(_v3LeverArmA, _v3Impulse));

  _rBodyB.m_v3LinearVelocity += _v3Impulse * _rBodyB.m_fInvMass;
  _rBodyB.m_v3AngularVelocity += _rBodyB.MultiplyWorldInvInertia(Cross(_v3LeverArmB, _v3Impulse));
}

// Extracts 2D convex hull of coplanar world points projected onto (_v3AxisU, _v3AxisV)
// using Andrew's monotone chain (stack-only, max 64 input points -> max 8 clipped output).
[[nodiscard]] uint32_t ExtractSupportFacePolygon(
    const SConvexHull& _oHull,
    const SConvexTransform& _oTransform,
    const Vec3& _v3SupportDir,
    const Vec3& _v3AxisU,
    const Vec3& _v3AxisV,
    SClipVertex* _pOutPoly,
    uint32_t _uMaxOut) noexcept
{
  if ((_oHull.m_uVertexCount == 0u) || (_uMaxOut == 0u))
  {
    return 0u;
  }

  const Vec3 v3LocalDir = _oTransform.InverseTransformSupportDirection(_v3SupportDir);
  float fMaxDot = -FLT_MAX;
  for (uint32_t uI = 0u; uI < _oHull.m_uVertexCount; ++uI)
  {
    const float fD = Dot(_oHull.m_av3Vertices[uI], v3LocalDir);
    if (fD > fMaxDot)
    {
      fMaxDot = fD;
    }
  }

  // Collect all vertices lying within coplanar tolerance of the extreme support plane.
  constexpr float kCoplanarSupportEps = 1.0e-3f;
  struct SProjVert
  {
    Vec3 m_v3World;
    float m_fU;
    float m_fV;
    uint32_t m_uIdx;
  };

  SProjVert aCoplanar[kMaxConvexHullVertices];
  uint32_t uCoplanarCount = 0u;
  for (uint32_t uI = 0u; uI < _oHull.m_uVertexCount; ++uI)
  {
    const float fD = Dot(_oHull.m_av3Vertices[uI], v3LocalDir);
    if ((fMaxDot - fD) <= kCoplanarSupportEps)
    {
      const Vec3 v3W = _oTransform.TransformPoint(_oHull.m_av3Vertices[uI]);
      aCoplanar[uCoplanarCount++] = SProjVert{v3W, Dot(v3W, _v3AxisU), Dot(v3W, _v3AxisV), uI};
    }
  }

  if (uCoplanarCount < 3u)
  {
    return 0u;
  }

  std::sort(
      aCoplanar,
      aCoplanar + uCoplanarCount,
      [](const SProjVert& _rA, const SProjVert& _rB) noexcept
      {
        if (_rA.m_fU != _rB.m_fU)
        {
          return _rA.m_fU < _rB.m_fU;
        }
        return _rA.m_fV < _rB.m_fV;
      });

  SProjVert aHull[kMaxConvexHullVertices * 2u];
  uint32_t uK = 0u;
  for (uint32_t uI = 0u; uI < uCoplanarCount; ++uI)
  {
    while ((uK >= 2u) &&
           (Cross2D(aHull[uK - 1u].m_fU - aHull[uK - 2u].m_fU,
                    aHull[uK - 1u].m_fV - aHull[uK - 2u].m_fV,
                    aCoplanar[uI].m_fU - aHull[uK - 2u].m_fU,
                    aCoplanar[uI].m_fV - aHull[uK - 2u].m_fV) <= 1.0e-6f))
    {
      --uK;
    }
    aHull[uK++] = aCoplanar[uI];
  }
  const uint32_t uLower = uK + 1u;
  for (int32_t iI = static_cast<int32_t>(uCoplanarCount) - 2; iI >= 0; --iI)
  {
    while ((uK >= uLower) &&
           (Cross2D(aHull[uK - 1u].m_fU - aHull[uK - 2u].m_fU,
                    aHull[uK - 1u].m_fV - aHull[uK - 2u].m_fV,
                    aCoplanar[iI].m_fU - aHull[uK - 2u].m_fU,
                    aCoplanar[iI].m_fV - aHull[uK - 2u].m_fV) <= 1.0e-6f))
    {
      --uK;
    }
    aHull[uK++] = aCoplanar[iI];
  }
  if (uK > 0u)
  {
    --uK; // Remove duplicated start vertex.
  }
  if (uK < 3u)
  {
    return 0u;
  }

  const uint32_t uOutCount = Min(uK, _uMaxOut);
  for (uint32_t uI = 0u; uI < uOutCount; ++uI)
  {
    _pOutPoly[uI].m_v3Pos = aHull[uI].m_v3World;
    _pOutPoly[uI].m_uFeatureId = aHull[uI].m_uIdx;
  }
  return uOutCount;
}

// Enriches a GJK+EPA single-point manifold between two convex hulls with up to 4 clipped
// coplanar face points when both hulls present parallel support faces along the contact normal.
void TryEnrichConvexHullManifold(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB,
    SContactManifold& _roIoManifold) noexcept
{
  if (!_roIoManifold.HasContact())
  {
    return;
  }

  const Vec3 v3N = _roIoManifold.m_v3Normal;
  Vec3 v3AxisU = Vec3::Zero();
  Vec3 v3AxisV = Vec3::Zero();
  ComputeContactTangentBasis(v3N, v3AxisU, v3AxisV);

  SClipVertex aFaceA[8];
  SClipVertex aFaceB[8];
  const uint32_t uCountA = ExtractSupportFacePolygon(
      _oHullA, _oTransformA, v3N, v3AxisU, v3AxisV, aFaceA, 8u);
  const uint32_t uCountB = ExtractSupportFacePolygon(
      _oHullB, _oTransformB, -v3N, v3AxisU, v3AxisV, aFaceB, 8u);

  if ((uCountA < 3u) || (uCountB < 3u))
  {
    return;
  }

  // Clip face B against all CCW edge planes of face A in 2D.
  SClipVertex aBuf0[8];
  SClipVertex aBuf1[8];
  uint32_t uPolyCount = uCountB;
  for (uint32_t uI = 0u; uI < uPolyCount; ++uI)
  {
    aBuf0[uI] = aFaceB[uI];
  }

  for (uint32_t uE = 0u; uE < uCountA; ++uE)
  {
    const Vec3 v3P0 = aFaceA[uE].m_v3Pos;
    const Vec3 v3P1 = aFaceA[(uE + 1u) % uCountA].m_v3Pos;
    const Vec3 v3Edge = v3P1 - v3P0;
    // Outward normal of CCW edge in plane orthogonal to v3N: Cross(edge, v3N).
    const Vec3 v3OutNormal = SafeNormalize(Cross(v3Edge, v3N), Vec3::Zero());
    if (v3OutNormal.LengthSquared() <= kDegenerateAxisEpsilonSq)
    {
      continue;
    }

    uPolyCount = ClipPolygonAgainstPlane(
        aBuf0, uPolyCount, v3P0, v3OutNormal, 0.0f, uE, aBuf1);
    if (uPolyCount == 0u)
    {
      return;
    }
    for (uint32_t uI = 0u; uI < uPolyCount; ++uI)
    {
      aBuf0[uI] = aBuf1[uI];
    }
  }

  const float fPlaneA = Dot(aFaceA[0u].m_v3Pos, v3N);
  SContactPoint aCandidates[8];
  uint32_t uKept = 0u;
  for (uint32_t uI = 0u; uI < uPolyCount; ++uI)
  {
    const float fPen = fPlaneA - Dot(aBuf0[uI].m_v3Pos, v3N);
    if (fPen >= -kContactEpsilon)
    {
      const float fClampedPen = Max(0.0f, fPen);
      const Vec3 v3PosB = aBuf0[uI].m_v3Pos;
      const Vec3 v3PosA = v3PosB + v3N * fClampedPen;
      aCandidates[uKept++] = SContactPoint(
          v3PosA,
          v3PosB,
          0.5f * (v3PosA + v3PosB),
          fClampedPen,
          aBuf0[uI].m_uFeatureId);
    }
  }

  if (uKept >= 2u)
  {
    _roIoManifold.m_uPointCount = 0u;
    ReduceContactPointsToFour(
        aCandidates, uKept, aFaceA[0u].m_v3Pos, v3AxisU, v3AxisV, _roIoManifold);
  }
}

[[nodiscard]] SCapsule MakeWorldCapsule(
    const SBodyShape& _oShape,
    const Vec3& _v3Pos,
    const Quat& _qRot) noexcept
{
  const Quat qUnit = _qRot.Normalize();
  const Vec3 v3Center = _v3Pos + qUnit.Rotate(_oShape.m_v3LocalOffset);
  const Vec3 v3AxisY = qUnit.Rotate(Vec3::UnitY()) * _oShape.GetCapsuleHalfHeight();
  return SCapsule(v3Center - v3AxisY, v3Center + v3AxisY, _oShape.m_fRadius);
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
  return SOrientedBox(_v3Pos + qUnit.Rotate(_oShape.m_v3LocalOffset), _oShape.m_v3HalfExtents, qUnit);
}

[[nodiscard]] SConvexTransform MakeWorldHullTransform(
    const SBodyShape& _oShape,
    const Vec3& _v3Pos,
    const Quat& _qRot) noexcept
{
  const Quat qUnit = _qRot.Normalize();
  return SConvexTransform(_v3Pos + qUnit.Rotate(_oShape.m_v3LocalOffset), qUnit, Vec3::One());
}

} // namespace

// ============================================================================
// Orthonormal Basis Helper (Duff et al., JCGT 2017)
// ============================================================================

void ComputeContactTangentBasis(
    const Vec3& _v3UnitNormal,
    Vec3& _rv3OutTangent1,
    Vec3& _rv3OutTangent2) noexcept
{
  const Vec3 v3N = SafeNormalize(_v3UnitNormal, kDefaultSeparationNormal);
  const float fSign = std::copysign(1.0f, v3N.m_fZ);
  const float fA = -1.0f / (fSign + v3N.m_fZ);
  const float fB = v3N.m_fX * v3N.m_fY * fA;

  _rv3OutTangent1 = Vec3(
      1.0f + (fSign * v3N.m_fX * v3N.m_fX * fA),
      fSign * fB,
      -fSign * v3N.m_fX);
  _rv3OutTangent2 = Vec3(
      fB,
      fSign + (v3N.m_fY * v3N.m_fY * fA),
      -v3N.m_fY);
}

// ============================================================================
// SOrientedBox Methods
// ============================================================================

bool SOrientedBox::IsValid() const noexcept
{
  return IsFiniteVec3(m_v3Center) &&
         IsFiniteQuat(m_qRotation) &&
         (m_qRotation.LengthSquared() > (core::math::kNormalizeEpsilon * core::math::kNormalizeEpsilon)) &&
         IsFiniteVec3(m_v3HalfExtents) &&
         (m_v3HalfExtents.m_fX > 0.0f) &&
         (m_v3HalfExtents.m_fY > 0.0f) &&
         (m_v3HalfExtents.m_fZ > 0.0f);
}

SAABB SOrientedBox::ComputeBounds() const noexcept
{
  if (!IsValid())
  {
    return SAABB(m_v3Center, m_v3Center);
  }

  const Quat qUnit = m_qRotation.Normalize();
  const Vec3 v3AxisX = qUnit.Rotate(Vec3::UnitX());
  const Vec3 v3AxisY = qUnit.Rotate(Vec3::UnitY());
  const Vec3 v3AxisZ = qUnit.Rotate(Vec3::UnitZ());

  const Vec3 v3WorldExtents(
      std::fabs(v3AxisX.m_fX) * m_v3HalfExtents.m_fX +
          std::fabs(v3AxisY.m_fX) * m_v3HalfExtents.m_fY +
          std::fabs(v3AxisZ.m_fX) * m_v3HalfExtents.m_fZ,
      std::fabs(v3AxisX.m_fY) * m_v3HalfExtents.m_fX +
          std::fabs(v3AxisY.m_fY) * m_v3HalfExtents.m_fY +
          std::fabs(v3AxisZ.m_fY) * m_v3HalfExtents.m_fZ,
      std::fabs(v3AxisX.m_fZ) * m_v3HalfExtents.m_fX +
          std::fabs(v3AxisY.m_fZ) * m_v3HalfExtents.m_fY +
          std::fabs(v3AxisZ.m_fZ) * m_v3HalfExtents.m_fZ);

  return SAABB(m_v3Center - v3WorldExtents, m_v3Center + v3WorldExtents);
}

// ============================================================================
// Oriented Box Narrowphase Tests
// ============================================================================

bool TestSphereBox(
    const SSphere& _oSphereA,
    const SOrientedBox& _oBoxB,
    SContactManifold& _roOutManifold) noexcept
{
  _roOutManifold.Clear();
  if (!_oSphereA.IsValid() || !_oBoxB.IsValid())
  {
    return false;
  }

  const Quat qB = _oBoxB.m_qRotation.Normalize();
  const Quat qBInv = qB.Conjugate();

  const SSphere oLocalSphere(
      qBInv.Rotate(_oSphereA.m_v3Center - _oBoxB.m_v3Center),
      _oSphereA.m_fRadius);
  const SAABB oLocalBox(-_oBoxB.m_v3HalfExtents, _oBoxB.m_v3HalfExtents);

  SContactManifold oLocalManifold;
  if (!TestSphereAABB(oLocalSphere, oLocalBox, oLocalManifold))
  {
    return false;
  }

  _roOutManifold.m_v3Normal = SafeNormalize(qB.Rotate(oLocalManifold.m_v3Normal), kDefaultSeparationNormal);
  for (uint32_t uI = 0u; uI < oLocalManifold.m_uPointCount; ++uI)
  {
    const SContactPoint& rPt = oLocalManifold.m_aPoints[uI];
    const Vec3 v3WorldA = _oBoxB.m_v3Center + qB.Rotate(rPt.m_v3PositionOnA);
    const Vec3 v3WorldB = _oBoxB.m_v3Center + qB.Rotate(rPt.m_v3PositionOnB);
    (void)_roOutManifold.AddPoint(SContactPoint(
        v3WorldA,
        v3WorldB,
        0.5f * (v3WorldA + v3WorldB),
        rPt.m_fPenetration,
        rPt.m_uFeatureId));
  }
  return _roOutManifold.HasContact();
}

bool TestBoxSphere(
    const SOrientedBox& _oBoxA,
    const SSphere& _oSphereB,
    SContactManifold& _roOutManifold) noexcept
{
  if (!TestSphereBox(_oSphereB, _oBoxA, _roOutManifold))
  {
    return false;
  }
  _roOutManifold.Flip();
  return true;
}

bool TestCapsuleBox(
    const SCapsule& _oCapsuleA,
    const SOrientedBox& _oBoxB,
    SContactManifold& _roOutManifold) noexcept
{
  _roOutManifold.Clear();
  if (!_oCapsuleA.IsValid() || !_oBoxB.IsValid())
  {
    return false;
  }

  const Quat qB = _oBoxB.m_qRotation.Normalize();
  const Quat qBInv = qB.Conjugate();

  const SCapsule oLocalCapsule(
      qBInv.Rotate(_oCapsuleA.m_v3PointA - _oBoxB.m_v3Center),
      qBInv.Rotate(_oCapsuleA.m_v3PointB - _oBoxB.m_v3Center),
      _oCapsuleA.m_fRadius);
  const SAABB oLocalBox(-_oBoxB.m_v3HalfExtents, _oBoxB.m_v3HalfExtents);

  SContactManifold oLocalManifold;
  if (!TestCapsuleAABB(oLocalCapsule, oLocalBox, oLocalManifold))
  {
    return false;
  }

  _roOutManifold.m_v3Normal = SafeNormalize(qB.Rotate(oLocalManifold.m_v3Normal), kDefaultSeparationNormal);
  for (uint32_t uI = 0u; uI < oLocalManifold.m_uPointCount; ++uI)
  {
    const SContactPoint& rPt = oLocalManifold.m_aPoints[uI];
    const Vec3 v3WorldA = _oBoxB.m_v3Center + qB.Rotate(rPt.m_v3PositionOnA);
    const Vec3 v3WorldB = _oBoxB.m_v3Center + qB.Rotate(rPt.m_v3PositionOnB);
    (void)_roOutManifold.AddPoint(SContactPoint(
        v3WorldA,
        v3WorldB,
        0.5f * (v3WorldA + v3WorldB),
        rPt.m_fPenetration,
        rPt.m_uFeatureId));
  }
  return _roOutManifold.HasContact();
}

bool TestBoxCapsule(
    const SOrientedBox& _oBoxA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _roOutManifold) noexcept
{
  if (!TestCapsuleBox(_oCapsuleB, _oBoxA, _roOutManifold))
  {
    return false;
  }
  _roOutManifold.Flip();
  return true;
}

bool TestBoxBox(
    const SOrientedBox& _oBoxA,
    const SOrientedBox& _oBoxB,
    SContactManifold& _roOutManifold) noexcept
{
  _roOutManifold.Clear();
  if (!_oBoxA.IsValid() || !_oBoxB.IsValid())
  {
    return false;
  }

  const Quat qA = _oBoxA.m_qRotation.Normalize();
  const Quat qB = _oBoxB.m_qRotation.Normalize();

  const Vec3 av3AxisA[3] = {
      qA.Rotate(Vec3::UnitX()),
      qA.Rotate(Vec3::UnitY()),
      qA.Rotate(Vec3::UnitZ())};
  const Vec3 av3AxisB[3] = {
      qB.Rotate(Vec3::UnitX()),
      qB.Rotate(Vec3::UnitY()),
      qB.Rotate(Vec3::UnitZ())};

  const float afHalfA[3] = {
      _oBoxA.m_v3HalfExtents.m_fX,
      _oBoxA.m_v3HalfExtents.m_fY,
      _oBoxA.m_v3HalfExtents.m_fZ};
  const float afHalfB[3] = {
      _oBoxB.m_v3HalfExtents.m_fX,
      _oBoxB.m_v3HalfExtents.m_fY,
      _oBoxB.m_v3HalfExtents.m_fZ};

  const Vec3 v3T = _oBoxB.m_v3Center - _oBoxA.m_v3Center;

  float afAbsR[3][3] = {};
  for (uint32_t uI = 0u; uI < 3u; ++uI)
  {
    for (uint32_t uJ = 0u; uJ < 3u; ++uJ)
    {
      afAbsR[uI][uJ] = std::fabs(Dot(av3AxisA[uI], av3AxisB[uJ]));
    }
  }

  // Test 6 face axes (check Y first so coincident concentric boxes break ties toward +Y).
  constexpr uint32_t kAxisOrder[3] = {1u, 0u, 2u};
  float fMinFacePen = FLT_MAX;
  uint32_t uBestFaceAxis = 0u;
  Vec3 v3BestFaceNormal = kDefaultSeparationNormal;

  for (uint32_t uOrder = 0u; uOrder < 3u; ++uOrder)
  {
    const uint32_t uI = kAxisOrder[uOrder];
    const float fProjT = Dot(v3T, av3AxisA[uI]);
    const float fRa = afHalfA[uI];
    const float fRb = (afHalfB[0u] * afAbsR[uI][0u]) +
                      (afHalfB[1u] * afAbsR[uI][1u]) +
                      (afHalfB[2u] * afAbsR[uI][2u]);
    const float fPen = (fRa + fRb) - std::fabs(fProjT);
    if (fPen < 0.0f)
    {
      return false;
    }
    if (fPen < fMinFacePen)
    {
      fMinFacePen = fPen;
      uBestFaceAxis = uI;
      v3BestFaceNormal = (fProjT >= 0.0f) ? av3AxisA[uI] : -av3AxisA[uI];
    }
  }

  for (uint32_t uOrder = 0u; uOrder < 3u; ++uOrder)
  {
    const uint32_t uJ = kAxisOrder[uOrder];
    const float fProjT = Dot(v3T, av3AxisB[uJ]);
    const float fRa = (afHalfA[0u] * afAbsR[0u][uJ]) +
                      (afHalfA[1u] * afAbsR[1u][uJ]) +
                      (afHalfA[2u] * afAbsR[2u][uJ]);
    const float fRb = afHalfB[uJ];
    const float fPen = (fRa + fRb) - std::fabs(fProjT);
    if (fPen < 0.0f)
    {
      return false;
    }
    if (fPen < fMinFacePen)
    {
      fMinFacePen = fPen;
      uBestFaceAxis = 3u + uJ;
      v3BestFaceNormal = (fProjT >= 0.0f) ? av3AxisB[uJ] : -av3AxisB[uJ];
    }
  }

  // Test 9 edge-edge cross-product axes.
  float fMinEdgePen = FLT_MAX;
  int32_t iBestEdgeI = -1;
  int32_t iBestEdgeJ = -1;
  Vec3 v3BestEdgeNormal = kDefaultSeparationNormal;

  for (uint32_t uI = 0u; uI < 3u; ++uI)
  {
    for (uint32_t uJ = 0u; uJ < 3u; ++uJ)
    {
      const Vec3 v3Cross = Cross(av3AxisA[uI], av3AxisB[uJ]);
      const float fLenSq = v3Cross.LengthSquared();
      if (fLenSq <= 1.0e-6f)
      {
        continue; // Parallel edges are already covered by face axes.
      }

      const Vec3 v3Axis = v3Cross / std::sqrt(fLenSq);
      const float fProjT = Dot(v3T, v3Axis);
      const float fRa = (afHalfA[0u] * std::fabs(Dot(av3AxisA[0u], v3Axis))) +
                        (afHalfA[1u] * std::fabs(Dot(av3AxisA[1u], v3Axis))) +
                        (afHalfA[2u] * std::fabs(Dot(av3AxisA[2u], v3Axis)));
      const float fRb = (afHalfB[0u] * std::fabs(Dot(av3AxisB[0u], v3Axis))) +
                        (afHalfB[1u] * std::fabs(Dot(av3AxisB[1u], v3Axis))) +
                        (afHalfB[2u] * std::fabs(Dot(av3AxisB[2u], v3Axis)));
      const float fPen = (fRa + fRb) - std::fabs(fProjT);
      if (fPen < 0.0f)
      {
        return false;
      }

      if (fPen < fMinEdgePen)
      {
        fMinEdgePen = fPen;
        iBestEdgeI = static_cast<int32_t>(uI);
        iBestEdgeJ = static_cast<int32_t>(uJ);
        v3BestEdgeNormal = (fProjT >= 0.0f) ? v3Axis : -v3Axis;
      }
    }
  }

  // Prefer face axes over edge-edge axes for stable 4-point stacking manifolds.
  const bool bUseEdgeAxis =
      (iBestEdgeI >= 0) &&
      (fMinEdgePen < ((fMinFacePen * kBoxSatFaceAxisRelativeBias) - kBoxSatFaceAxisAbsoluteBias));

  if (bUseEdgeAxis)
  {
    const uint32_t uEdgeI = static_cast<uint32_t>(iBestEdgeI);
    const uint32_t uEdgeJ = static_cast<uint32_t>(iBestEdgeJ);
    const Vec3 v3N = v3BestEdgeNormal;

    // Supporting edge on A along +N.
    Vec3 v3EdgeCenterA = _oBoxA.m_v3Center;
    for (uint32_t uK = 0u; uK < 3u; ++uK)
    {
      if (uK != uEdgeI)
      {
        const float fSign = (Dot(av3AxisA[uK], v3N) >= 0.0f) ? 1.0f : -1.0f;
        v3EdgeCenterA += av3AxisA[uK] * (fSign * afHalfA[uK]);
      }
    }
    const Vec3 v3A0 = v3EdgeCenterA - (av3AxisA[uEdgeI] * afHalfA[uEdgeI]);
    const Vec3 v3A1 = v3EdgeCenterA + (av3AxisA[uEdgeI] * afHalfA[uEdgeI]);

    // Supporting edge on B along -N.
    Vec3 v3EdgeCenterB = _oBoxB.m_v3Center;
    for (uint32_t uK = 0u; uK < 3u; ++uK)
    {
      if (uK != uEdgeJ)
      {
        const float fSign = (Dot(av3AxisB[uK], -v3N) >= 0.0f) ? 1.0f : -1.0f;
        v3EdgeCenterB += av3AxisB[uK] * (fSign * afHalfB[uK]);
      }
    }
    const Vec3 v3B0 = v3EdgeCenterB - (av3AxisB[uEdgeJ] * afHalfB[uEdgeJ]);
    const Vec3 v3B1 = v3EdgeCenterB + (av3AxisB[uEdgeJ] * afHalfB[uEdgeJ]);

    const SSegmentClosestResult oSeg = ClosestSegmentSegment(v3A0, v3A1, v3B0, v3B1);
    const float fPen = Max(0.0f, fMinEdgePen);
    const uint32_t uFeatureId = (1u << 24u) | (uEdgeI << 8u) | uEdgeJ;

    _roOutManifold.m_v3Normal = v3N;
    (void)_roOutManifold.AddPoint(SContactPoint(
        oSeg.m_v3PointOnA,
        oSeg.m_v3PointOnB,
        0.5f * (oSeg.m_v3PointOnA + oSeg.m_v3PointOnB),
        fPen,
        uFeatureId));
    return true;
  }

  // Face contact: identify reference box vs incident box.
  const bool bRefIsA = (uBestFaceAxis < 3u);
  const uint32_t uRefAxisIdx = bRefIsA ? uBestFaceAxis : (uBestFaceAxis - 3u);
  const Vec3* pRefAxes = bRefIsA ? av3AxisA : av3AxisB;
  const float* pRefHalf = bRefIsA ? afHalfA : afHalfB;
  const Vec3 v3RefCenter = bRefIsA ? _oBoxA.m_v3Center : _oBoxB.m_v3Center;

  const Vec3* pIncAxes = bRefIsA ? av3AxisB : av3AxisA;
  const float* pIncHalf = bRefIsA ? afHalfB : afHalfA;
  const Vec3 v3IncCenter = bRefIsA ? _oBoxB.m_v3Center : _oBoxA.m_v3Center;

  // Reference face outward normal pointing from Reference box -> Incident box.
  const Vec3 v3RefNormal = bRefIsA ? v3BestFaceNormal : -v3BestFaceNormal;

  // Locate incident face most anti-parallel to v3RefNormal.
  uint32_t uIncAxisIdx = 0u;
  float fMaxAbsDot = -1.0f;
  float fIncSign = 1.0f;
  for (uint32_t uK = 0u; uK < 3u; ++uK)
  {
    const float fD = Dot(pIncAxes[uK], v3RefNormal);
    const float fAbsD = std::fabs(fD);
    if (fAbsD > fMaxAbsDot)
    {
      fMaxAbsDot = fAbsD;
      uIncAxisIdx = uK;
      fIncSign = (fD > 0.0f) ? -1.0f : 1.0f;
    }
  }

  const uint32_t uIncU = (uIncAxisIdx + 1u) % 3u;
  const uint32_t uIncV = (uIncAxisIdx + 2u) % 3u;
  const Vec3 v3IncFaceCenter =
      v3IncCenter + (pIncAxes[uIncAxisIdx] * (fIncSign * pIncHalf[uIncAxisIdx]));
  const Vec3 v3IncExtU = pIncAxes[uIncU] * pIncHalf[uIncU];
  const Vec3 v3IncExtV = pIncAxes[uIncV] * pIncHalf[uIncV];

  const uint32_t uFaceBaseTag =
      (uBestFaceAxis << 12u) | (uIncAxisIdx << 8u) | ((fIncSign > 0.0f) ? 0x10u : 0x00u);

  SClipVertex aPoly0[8];
  SClipVertex aPoly1[8];
  aPoly0[0u] = SClipVertex{v3IncFaceCenter + v3IncExtU + v3IncExtV, uFaceBaseTag | 0u};
  aPoly0[1u] = SClipVertex{v3IncFaceCenter - v3IncExtU + v3IncExtV, uFaceBaseTag | 1u};
  aPoly0[2u] = SClipVertex{v3IncFaceCenter - v3IncExtU - v3IncExtV, uFaceBaseTag | 2u};
  aPoly0[3u] = SClipVertex{v3IncFaceCenter + v3IncExtU - v3IncExtV, uFaceBaseTag | 3u};
  uint32_t uPolyCount = 4u;

  // Clip incident quad against the 4 side planes of the reference face.
  const uint32_t uRefU = (uRefAxisIdx + 1u) % 3u;
  const uint32_t uRefV = (uRefAxisIdx + 2u) % 3u;
  const Vec3 v3RefAxisU = pRefAxes[uRefU];
  const Vec3 v3RefAxisV = pRefAxes[uRefV];

  uPolyCount = ClipPolygonAgainstPlane(
      aPoly0, uPolyCount, v3RefCenter, v3RefAxisU, pRefHalf[uRefU], 1u, aPoly1);
  uPolyCount = ClipPolygonAgainstPlane(
      aPoly1, uPolyCount, v3RefCenter, -v3RefAxisU, pRefHalf[uRefU], 2u, aPoly0);
  uPolyCount = ClipPolygonAgainstPlane(
      aPoly0, uPolyCount, v3RefCenter, v3RefAxisV, pRefHalf[uRefV], 3u, aPoly1);
  uPolyCount = ClipPolygonAgainstPlane(
      aPoly1, uPolyCount, v3RefCenter, -v3RefAxisV, pRefHalf[uRefV], 4u, aPoly0);

  const Vec3 v3RefFaceCenter = v3RefCenter + (v3RefNormal * pRefHalf[uRefAxisIdx]);
  SContactPoint aCandidates[8];
  uint32_t uKeptCount = 0u;

  for (uint32_t uI = 0u; uI < uPolyCount; ++uI)
  {
    const float fSeparation = Dot(aPoly0[uI].m_v3Pos - v3RefFaceCenter, v3RefNormal);
    const float fPen = -fSeparation;
    if (fPen >= -kContactEpsilon)
    {
      const float fClampedPen = Max(0.0f, fPen);
      const Vec3 v3OnInc = aPoly0[uI].m_v3Pos;
      const Vec3 v3OnRef = v3OnInc + (v3RefNormal * fClampedPen);
      const Vec3 v3PosA = bRefIsA ? v3OnRef : v3OnInc;
      const Vec3 v3PosB = bRefIsA ? v3OnInc : v3OnRef;

      aCandidates[uKeptCount++] = SContactPoint(
          v3PosA,
          v3PosB,
          0.5f * (v3PosA + v3PosB),
          fClampedPen,
          aPoly0[uI].m_uFeatureId);
    }
  }

  _roOutManifold.m_v3Normal = v3BestFaceNormal;

  if (uKeptCount == 0u)
  {
    // Numerical fallback on exact tangent contact.
    const float fPen = Max(0.0f, fMinFacePen);
    const Vec3 v3OnInc = v3IncFaceCenter;
    const Vec3 v3OnRef = v3OnInc + (v3RefNormal * fPen);
    const Vec3 v3PosA = bRefIsA ? v3OnRef : v3OnInc;
    const Vec3 v3PosB = bRefIsA ? v3OnInc : v3OnRef;
    (void)_roOutManifold.AddPoint(SContactPoint(
        v3PosA,
        v3PosB,
        0.5f * (v3PosA + v3PosB),
        fPen,
        uFaceBaseTag));
    return true;
  }

  ReduceContactPointsToFour(
      aCandidates,
      uKeptCount,
      v3RefFaceCenter,
      v3RefAxisU,
      v3RefAxisV,
      _roOutManifold);
  return _roOutManifold.HasContact();
}

// ============================================================================
// Unified Body-Shape Narrowphase Dispatch
// ============================================================================

bool GenerateBodyShapeManifold(
    const SBodyShape& _oShapeA,
    const Vec3& _v3PosA,
    const Quat& _qRotA,
    const SConvexHull* _pHullA,
    const SBodyShape& _oShapeB,
    const Vec3& _v3PosB,
    const Quat& _qRotB,
    const SConvexHull* _pHullB,
    SContactManifold& _roOutManifold) noexcept
{
  _roOutManifold.Clear();
  if (!_oShapeA.IsValid() || !_oShapeB.IsValid() ||
      !IsFiniteVec3(_v3PosA) || !IsFiniteVec3(_v3PosB) ||
      !IsFiniteQuat(_qRotA) || !IsFiniteQuat(_qRotB) ||
      (_qRotA.LengthSquared() <= core::math::kNormalizeEpsilon) ||
      (_qRotB.LengthSquared() <= core::math::kNormalizeEpsilon))
  {
    return false;
  }

  const EBodyShapeType eTypeA = _oShapeA.m_eType;
  const EBodyShapeType eTypeB = _oShapeB.m_eType;

  // Analytical pairs (fast path, zero GJK/EPA overhead).
  if ((eTypeA == EBodyShapeType::Sphere) && (eTypeB == EBodyShapeType::Sphere))
  {
    return TestSphereSphere(
        MakeWorldSphere(_oShapeA, _v3PosA, _qRotA),
        MakeWorldSphere(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Sphere) && (eTypeB == EBodyShapeType::Box))
  {
    return TestSphereBox(
        MakeWorldSphere(_oShapeA, _v3PosA, _qRotA),
        MakeWorldOrientedBox(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Box) && (eTypeB == EBodyShapeType::Sphere))
  {
    return TestBoxSphere(
        MakeWorldOrientedBox(_oShapeA, _v3PosA, _qRotA),
        MakeWorldSphere(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Sphere) && (eTypeB == EBodyShapeType::Capsule))
  {
    return TestSphereCapsule(
        MakeWorldSphere(_oShapeA, _v3PosA, _qRotA),
        MakeWorldCapsule(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Capsule) && (eTypeB == EBodyShapeType::Sphere))
  {
    return TestCapsuleSphere(
        MakeWorldCapsule(_oShapeA, _v3PosA, _qRotA),
        MakeWorldSphere(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Box) && (eTypeB == EBodyShapeType::Box))
  {
    return TestBoxBox(
        MakeWorldOrientedBox(_oShapeA, _v3PosA, _qRotA),
        MakeWorldOrientedBox(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Capsule) && (eTypeB == EBodyShapeType::Box))
  {
    return TestCapsuleBox(
        MakeWorldCapsule(_oShapeA, _v3PosA, _qRotA),
        MakeWorldOrientedBox(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Box) && (eTypeB == EBodyShapeType::Capsule))
  {
    return TestBoxCapsule(
        MakeWorldOrientedBox(_oShapeA, _v3PosA, _qRotA),
        MakeWorldCapsule(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }
  if ((eTypeA == EBodyShapeType::Capsule) && (eTypeB == EBodyShapeType::Capsule))
  {
    return TestCapsuleCapsule(
        MakeWorldCapsule(_oShapeA, _v3PosA, _qRotA),
        MakeWorldCapsule(_oShapeB, _v3PosB, _qRotB),
        _roOutManifold);
  }

  // ConvexHull pairs (GJK + EPA + coplanar face clipping for polyhedral stacking).
  if ((eTypeA == EBodyShapeType::ConvexHull) && (eTypeB == EBodyShapeType::ConvexHull))
  {
    if ((_pHullA == nullptr) || (_pHullB == nullptr) || !_pHullA->IsValid() || !_pHullB->IsValid())
    {
      return false;
    }
    const SConvexTransform oTrA = MakeWorldHullTransform(_oShapeA, _v3PosA, _qRotA);
    const SConvexTransform oTrB = MakeWorldHullTransform(_oShapeB, _v3PosB, _qRotB);
    if (!TestConvexHullPair(*_pHullA, oTrA, *_pHullB, oTrB, _roOutManifold))
    {
      return false;
    }
    TryEnrichConvexHullManifold(*_pHullA, oTrA, *_pHullB, oTrB, _roOutManifold);
    return _roOutManifold.HasContact();
  }

  // Normalize so A is ConvexHull and B is Sphere/Box/Capsule (flipping at the end if swapped).
  const bool bSwap = (eTypeB == EBodyShapeType::ConvexHull);
  const SBodyShape& rHullShape = bSwap ? _oShapeB : _oShapeA;
  const Vec3& rv3HullPos = bSwap ? _v3PosB : _v3PosA;
  const Quat& rqHullRot = bSwap ? _qRotB : _qRotA;
  const SConvexHull* pHull = bSwap ? _pHullB : _pHullA;

  const SBodyShape& rOtherShape = bSwap ? _oShapeA : _oShapeB;
  const Vec3& rv3OtherPos = bSwap ? _v3PosA : _v3PosB;
  const Quat& rqOtherRot = bSwap ? _qRotA : _qRotB;

  if ((pHull == nullptr) || !pHull->IsValid())
  {
    return false;
  }

  const SConvexTransform oHullTr = MakeWorldHullTransform(rHullShape, rv3HullPos, rqHullRot);
  bool bHit = false;

  if (rOtherShape.m_eType == EBodyShapeType::Sphere)
  {
    const SCollisionPrimitive oPrim =
        SCollisionPrimitive::FromSphere(MakeWorldSphere(rOtherShape, rv3OtherPos, rqOtherRot));
    bHit = TestConvexHullPrimitive(pHull->GetView(), oHullTr, oPrim, _roOutManifold);
  }
  else if (rOtherShape.m_eType == EBodyShapeType::Capsule)
  {
    const SCollisionPrimitive oPrim =
        SCollisionPrimitive::FromCapsule(MakeWorldCapsule(rOtherShape, rv3OtherPos, rqOtherRot));
    bHit = TestConvexHullPrimitive(pHull->GetView(), oHullTr, oPrim, _roOutManifold);
  }
  else if (rOtherShape.m_eType == EBodyShapeType::Box)
  {
    const SConvexHull oBoxHull = SConvexHull::MakeBox(rOtherShape.m_v3HalfExtents);
    const SConvexTransform oBoxTr = MakeWorldHullTransform(rOtherShape, rv3OtherPos, rqOtherRot);
    bHit = TestConvexHullPair(*pHull, oHullTr, oBoxHull, oBoxTr, _roOutManifold);
    if (bHit)
    {
      TryEnrichConvexHullManifold(*pHull, oHullTr, oBoxHull, oBoxTr, _roOutManifold);
    }
  }

  if (bHit && bSwap)
  {
    _roOutManifold.Flip();
  }
  return bHit && _roOutManifold.HasContact();
}

// ============================================================================
// CContactSolver Implementation
// ============================================================================

void CContactSolver::Reserve(uint32_t _uBodyCapacity, uint32_t _uManifoldCapacity)
{
  m_vctSolverBodies.reserve(_uBodyCapacity);
  m_vctDenseToSolverBody.reserve(_uBodyCapacity);
  m_vctConstraints.reserve(_uManifoldCapacity);
  m_vctPrevCache.reserve(_uManifoldCapacity);
  m_vctCurrCache.reserve(_uManifoldCapacity);
}

void CContactSolver::Clear() noexcept
{
  m_vctSolverBodies.clear();
  m_vctDenseToSolverBody.clear();
  m_vctConstraints.clear();
  m_vctPrevCache.clear();
  m_vctCurrCache.clear();
  m_oLastStats = SContactSolverStats{};
}

void CContactSolver::ResetWarmStartCache() noexcept
{
  m_vctPrevCache.clear();
  m_vctCurrCache.clear();
}

void CContactSolver::BuildConstraints(
    const CRigidBodyPool& _rBodies,
    const SBodyContactManifold* _pManifolds,
    uint32_t _uManifoldCount,
    float _fFixedDt,
    const SContactSolverConfig& _oConfig)
{
  m_oLastStats = SContactSolverStats{};
  m_vctSolverBodies.clear();
  m_vctConstraints.clear();

  const uint32_t uBodyCount = _rBodies.Size();
  if ((_pManifolds == nullptr) || (_uManifoldCount == 0u) || (uBodyCount == 0u) ||
      !std::isfinite(_fFixedDt) || (_fFixedDt <= 0.0f))
  {
    return;
  }

  m_vctDenseToSolverBody.assign(uBodyCount, kInvalidSolverBodyIndex);

  const Vec3* pPositions = _rBodies.Positions();
  const Quat* pRotations = _rBodies.Rotations();
  const Vec3* pLinVels = _rBodies.LinearVelocities();
  const Vec3* pAngVels = _rBodies.AngularVelocities();
  const float* pInvMasses = _rBodies.InverseMasses();
  const Vec3* pLocalInvInertias = _rBodies.LocalInvInertias();
  const EBodyType* pBodyTypes = _rBodies.BodyTypes();
  const uint32_t* pFlags = _rBodies.Flags();

  auto RegisterSolverBody = [&](uint32_t _uDenseIdx) -> uint32_t
  {
    uint32_t& ruSlot = m_vctDenseToSolverBody[_uDenseIdx];
    if (ruSlot != kInvalidSolverBodyIndex)
    {
      return ruSlot;
    }

    SSolverBody oBody;
    oBody.m_uDenseBodyIndex = _uDenseIdx;
    const uint32_t uBodyFlags = pFlags[_uDenseIdx];
    const EBodyType eType = pBodyTypes[_uDenseIdx];
    oBody.m_uRotationLockFlags = uBodyFlags & ToBodyFlags(EBodyFlags::LockRotationAll);

    const bool bIsAwakeDynamic =
        (eType == EBodyType::Dynamic) &&
        ((uBodyFlags & EBodyFlags::Sleeping) == 0u) &&
        (pInvMasses[_uDenseIdx] > 0.0f);

    if (bIsAwakeDynamic)
    {
      oBody.m_v3LinearVelocity = pLinVels[_uDenseIdx];
      oBody.m_v3AngularVelocity = ApplyRotationLockMask(pAngVels[_uDenseIdx], uBodyFlags);
      oBody.m_fInvMass = pInvMasses[_uDenseIdx];
      ComputeWorldInverseInertia(
          pRotations[_uDenseIdx],
          pLocalInvInertias[_uDenseIdx],
          uBodyFlags,
          oBody.m_v3WorldInvInertiaDiag,
          oBody.m_fWorldInvInertiaXY,
          oBody.m_fWorldInvInertiaXZ,
          oBody.m_fWorldInvInertiaYZ);
    }
    else if (eType == EBodyType::Kinematic)
    {
      // Preserve kinematic surface velocity for moving platforms while keeping invMass == 0.
      oBody.m_v3LinearVelocity = pLinVels[_uDenseIdx];
      oBody.m_v3AngularVelocity = pAngVels[_uDenseIdx];
      oBody.m_fInvMass = 0.0f;
    }
    else
    {
      // Static or Sleeping Dynamic: zero velocity and zero inverse mass/inertia.
      oBody.m_v3LinearVelocity = Vec3::Zero();
      oBody.m_v3AngularVelocity = Vec3::Zero();
      oBody.m_fInvMass = 0.0f;
    }

    ruSlot = static_cast<uint32_t>(m_vctSolverBodies.size());
    m_vctSolverBodies.push_back(oBody);
    return ruSlot;
  };

  const float fInvDt = 1.0f / _fFixedDt;
  const float fWarmScale = Clamp(_oConfig.m_fWarmStartFactor, 0.0f, 1.0f);
  size_t uCacheCursor = 0u;
  const size_t uCacheCount = m_vctPrevCache.size();

  for (uint32_t uM = 0u; uM < _uManifoldCount; ++uM)
  {
    const SBodyContactManifold& rM = _pManifolds[uM];
    const uint32_t uPtCount = Min(rM.m_oManifold.m_uPointCount, kMaxManifoldPoints);
    if ((uPtCount == 0u) || (rM.m_uDenseIndexA >= uBodyCount) || (rM.m_uDenseIndexB >= uBodyCount))
    {
      continue;
    }

    const uint32_t uSolverA = RegisterSolverBody(rM.m_uDenseIndexA);
    const uint32_t uSolverB = RegisterSolverBody(rM.m_uDenseIndexB);
    const SSolverBody& rBodyA = m_vctSolverBodies[uSolverA];
    const SSolverBody& rBodyB = m_vctSolverBodies[uSolverB];

    if ((rBodyA.m_fInvMass == 0.0f) && (rBodyB.m_fInvMass == 0.0f))
    {
      continue;
    }

    // Linear-merge lookup into sorted warm-start cache.
    while ((uCacheCursor < uCacheCount) && (m_vctPrevCache[uCacheCursor].m_uPairKey < rM.m_uPairKey))
    {
      ++uCacheCursor;
    }

    const SCachedContactManifold* pCached = nullptr;
    if (_oConfig.m_bEnableWarmStarting &&
        (uCacheCursor < uCacheCount) &&
        (m_vctPrevCache[uCacheCursor].m_uPairKey == rM.m_uPairKey))
    {
      const SCachedContactManifold& rCandidate = m_vctPrevCache[uCacheCursor];
      if ((rCandidate.m_hBodyA == rM.m_hBodyA) &&
          (rCandidate.m_hBodyB == rM.m_hBodyB) &&
          (Dot(rM.m_oManifold.m_v3Normal, rCandidate.m_v3Normal) >=
           _oConfig.m_fWarmStartNormalDotThreshold))
      {
        pCached = &rCandidate;
      }
    }

    SSolverContactConstraint oConstraint;
    oConstraint.m_v3Normal =
        SafeNormalize(rM.m_oManifold.m_v3Normal, kDefaultSeparationNormal);
    oConstraint.m_fFriction = Max(0.0f, rM.m_fCombinedFriction);
    oConstraint.m_fRestitution = Clamp(rM.m_fCombinedRestitution, 0.0f, 1.0f);
    ComputeContactTangentBasis(
        oConstraint.m_v3Normal,
        oConstraint.m_v3Tangent1,
        oConstraint.m_v3Tangent2);
    oConstraint.m_uPointCount = uPtCount;
    oConstraint.m_uPairKey = rM.m_uPairKey;
    oConstraint.m_uSolverBodyA = uSolverA;
    oConstraint.m_uSolverBodyB = uSolverB;
    oConstraint.m_hBodyA = rM.m_hBodyA;
    oConstraint.m_hBodyB = rM.m_hBodyB;
    oConstraint.m_uDenseBodyA = rM.m_uDenseIndexA;
    oConstraint.m_uDenseBodyB = rM.m_uDenseIndexB;

    const Vec3 v3PosA = pPositions[rM.m_uDenseIndexA];
    const Vec3 v3PosB = pPositions[rM.m_uDenseIndexB];
    const Quat qInvRotA = pRotations[rM.m_uDenseIndexA].Normalize().Conjugate();
    const Quat qInvRotB = pRotations[rM.m_uDenseIndexB].Normalize().Conjugate();

    bool abCachedUsed[kMaxManifoldPoints] = {};

    for (uint32_t uP = 0u; uP < uPtCount; ++uP)
    {
      const SContactPoint& rSrcPt = rM.m_oManifold.m_aPoints[uP];
      SSolverContactPoint& rDstPt = oConstraint.m_aPoints[uP];

      const Vec3 v3LeverA = rSrcPt.m_v3WorldPosition - v3PosA;
      const Vec3 v3LeverB = rSrcPt.m_v3WorldPosition - v3PosB;

      rDstPt.m_v3LeverArmA = v3LeverA;
      rDstPt.m_v3LeverArmB = v3LeverB;
      rDstPt.m_v3LocalAnchorA = qInvRotA.Rotate(rSrcPt.m_v3PositionOnA - v3PosA);
      rDstPt.m_v3LocalAnchorB = qInvRotB.Rotate(rSrcPt.m_v3PositionOnB - v3PosB);
      rDstPt.m_v3WorldPosition = rSrcPt.m_v3WorldPosition;
      rDstPt.m_fInitialPenetration = Max(0.0f, rSrcPt.m_fPenetration);
      rDstPt.m_v3InitialSeparationVec = rSrcPt.m_v3PositionOnA - rSrcPt.m_v3PositionOnB;
      rDstPt.m_uFeatureId = rSrcPt.m_uFeatureId;

      rDstPt.m_fNormalEffectiveMass = ComputeEffectiveMass(
          rBodyA, rBodyB, v3LeverA, v3LeverB, oConstraint.m_v3Normal);
      rDstPt.m_fTangentEffectiveMass1 = ComputeEffectiveMass(
          rBodyA, rBodyB, v3LeverA, v3LeverB, oConstraint.m_v3Tangent1);
      rDstPt.m_fTangentEffectiveMass2 = ComputeEffectiveMass(
          rBodyA, rBodyB, v3LeverA, v3LeverB, oConstraint.m_v3Tangent2);

      // Relative velocity at contact point (v_cB - v_cA).
      const Vec3 v3VelA = rBodyA.m_v3LinearVelocity + Cross(rBodyA.m_v3AngularVelocity, v3LeverA);
      const Vec3 v3VelB = rBodyB.m_v3LinearVelocity + Cross(rBodyB.m_v3AngularVelocity, v3LeverB);
      const float fVn = Dot(v3VelB - v3VelA, oConstraint.m_v3Normal);

      // Restitution bias (only when approaching faster than threshold) + clamped Baumgarte bias.
      const float fRestitutionBias =
          (fVn < -_oConfig.m_fRestitutionVelocityThreshold)
              ? (-oConstraint.m_fRestitution * fVn)
              : 0.0f;
      const float fPenExcess = Max(0.0f, rDstPt.m_fInitialPenetration - _oConfig.m_fPenetrationSlop);
      const float fBaumgarteBias = Min(
          _oConfig.m_fMaxDepenetrationVelocity,
          (_oConfig.m_fBaumgarteBeta * fInvDt) * fPenExcess);

      rDstPt.m_fVelocityBias = Max(fRestitutionBias, fBaumgarteBias);
      rDstPt.m_fNormalImpulse = 0.0f;
      rDstPt.m_fTangentImpulse1 = 0.0f;
      rDstPt.m_fTangentImpulse2 = 0.0f;
      rDstPt.m_bWarmStarted = false;

      if (pCached != nullptr)
      {
        int32_t iMatchIdx = -1;

        // Pass 1: exact feature ID match.
        if (rSrcPt.m_uFeatureId != kInvalidContactFeatureId)
        {
          for (uint32_t uC = 0u; uC < pCached->m_uPointCount; ++uC)
          {
            if (!abCachedUsed[uC] &&
                (pCached->m_aPoints[uC].m_uFeatureId == rSrcPt.m_uFeatureId))
            {
              iMatchIdx = static_cast<int32_t>(uC);
              break;
            }
          }
        }

        // Pass 2: spatial proximity fallback.
        if (iMatchIdx < 0)
        {
          float fBestDistSq = _oConfig.m_fWarmStartMatchDistanceSq;
          for (uint32_t uC = 0u; uC < pCached->m_uPointCount; ++uC)
          {
            if (abCachedUsed[uC])
            {
              continue;
            }
            const float fDistSq =
                (pCached->m_aPoints[uC].m_v3WorldPosition - rSrcPt.m_v3WorldPosition).LengthSquared();
            if (fDistSq <= fBestDistSq)
            {
              fBestDistSq = fDistSq;
              iMatchIdx = static_cast<int32_t>(uC);
            }
          }
        }

        if (iMatchIdx >= 0)
        {
          abCachedUsed[iMatchIdx] = true;
          const SCachedContactPoint& rCachedPt = pCached->m_aPoints[iMatchIdx];
          rDstPt.m_fNormalImpulse = Max(0.0f, rCachedPt.m_fNormalImpulse * fWarmScale);

          const Vec3 v3ScaledTan = rCachedPt.m_v3WorldTangentImpulse * fWarmScale;
          float fT1 = Dot(v3ScaledTan, oConstraint.m_v3Tangent1);
          float fT2 = Dot(v3ScaledTan, oConstraint.m_v3Tangent2);

          // Keep warm-started tangent impulse inside the isotropic Coulomb cone.
          const float fMaxFriction = oConstraint.m_fFriction * rDstPt.m_fNormalImpulse;
          const float fMagSq = (fT1 * fT1) + (fT2 * fT2);
          if (fMagSq > (fMaxFriction * fMaxFriction))
          {
            const float fScale = (fMagSq > 1.0e-20f) ? (fMaxFriction / std::sqrt(fMagSq)) : 0.0f;
            fT1 *= fScale;
            fT2 *= fScale;
          }

          rDstPt.m_fTangentImpulse1 = fT1;
          rDstPt.m_fTangentImpulse2 = fT2;
          rDstPt.m_bWarmStarted = true;
          ++m_oLastStats.m_uWarmStartedPointCount;
        }
      }

      if (rDstPt.m_fInitialPenetration > m_oLastStats.m_fMaxPenetration)
      {
        m_oLastStats.m_fMaxPenetration = rDstPt.m_fInitialPenetration;
      }
      ++m_oLastStats.m_uContactPointCount;
    }

    m_vctConstraints.push_back(oConstraint);
    ++m_oLastStats.m_uManifoldCount;
  }

  m_oLastStats.m_uSolverBodyCount = static_cast<uint32_t>(m_vctSolverBodies.size());
}

void CContactSolver::WarmStart(const SContactSolverConfig& _oConfig) noexcept
{
  if (!_oConfig.m_bEnableWarmStarting)
  {
    return;
  }

  for (const SSolverContactConstraint& rC : m_vctConstraints)
  {
    SSolverBody& rBodyA = m_vctSolverBodies[rC.m_uSolverBodyA];
    SSolverBody& rBodyB = m_vctSolverBodies[rC.m_uSolverBodyB];

    for (uint32_t uP = 0u; uP < rC.m_uPointCount; ++uP)
    {
      const SSolverContactPoint& rPt = rC.m_aPoints[uP];
      if (!rPt.m_bWarmStarted)
      {
        continue;
      }

      const Vec3 v3Impulse =
          (rC.m_v3Normal * rPt.m_fNormalImpulse) +
          (rC.m_v3Tangent1 * rPt.m_fTangentImpulse1) +
          (rC.m_v3Tangent2 * rPt.m_fTangentImpulse2);

      ApplyImpulsePair(rBodyA, rBodyB, rPt.m_v3LeverArmA, rPt.m_v3LeverArmB, v3Impulse);
    }
  }
}

void CContactSolver::SolveVelocities(
    CRigidBodyPool& _rBodies,
    const SContactSolverConfig& _oConfig)
{
  const uint32_t uIterations = _oConfig.m_uVelocityIterations;
  const uint32_t uConstraintCount = static_cast<uint32_t>(m_vctConstraints.size());

  for (uint32_t uIter = 0u; uIter < uIterations; ++uIter)
  {
    for (uint32_t uC = 0u; uC < uConstraintCount; ++uC)
    {
      SSolverContactConstraint& rC = m_vctConstraints[uC];
      SSolverBody& rBodyA = m_vctSolverBodies[rC.m_uSolverBodyA];
      SSolverBody& rBodyB = m_vctSolverBodies[rC.m_uSolverBodyB];

      // 1. Solve unilateral normal impulses (lambda_n >= 0).
      for (uint32_t uP = 0u; uP < rC.m_uPointCount; ++uP)
      {
        SSolverContactPoint& rPt = rC.m_aPoints[uP];
        if (rPt.m_fNormalEffectiveMass <= 0.0f)
        {
          continue;
        }

        const Vec3 v3VelA =
            rBodyA.m_v3LinearVelocity + Cross(rBodyA.m_v3AngularVelocity, rPt.m_v3LeverArmA);
        const Vec3 v3VelB =
            rBodyB.m_v3LinearVelocity + Cross(rBodyB.m_v3AngularVelocity, rPt.m_v3LeverArmB);
        const float fVn = Dot(v3VelB - v3VelA, rC.m_v3Normal);

        const float fDeltaLambda = (-fVn + rPt.m_fVelocityBias) * rPt.m_fNormalEffectiveMass;
        const float fOldImpulse = rPt.m_fNormalImpulse;
        const float fNewImpulse = Max(0.0f, fOldImpulse + fDeltaLambda);
        const float fApplied = fNewImpulse - fOldImpulse;
        rPt.m_fNormalImpulse = fNewImpulse;

        if (fApplied != 0.0f)
        {
          ApplyImpulsePair(
              rBodyA,
              rBodyB,
              rPt.m_v3LeverArmA,
              rPt.m_v3LeverArmB,
              rC.m_v3Normal * fApplied);
        }
      }

      // 2. Solve isotropic 2D Coulomb friction impulses (||lambda_t||_2 <= mu * lambda_n).
      if (rC.m_fFriction > 0.0f)
      {
        for (uint32_t uP = 0u; uP < rC.m_uPointCount; ++uP)
        {
          SSolverContactPoint& rPt = rC.m_aPoints[uP];
          const float fMaxFriction = rC.m_fFriction * rPt.m_fNormalImpulse;
          if ((fMaxFriction <= 0.0f) &&
              (rPt.m_fTangentImpulse1 == 0.0f) &&
              (rPt.m_fTangentImpulse2 == 0.0f))
          {
            continue;
          }

          const Vec3 v3VelA =
              rBodyA.m_v3LinearVelocity + Cross(rBodyA.m_v3AngularVelocity, rPt.m_v3LeverArmA);
          const Vec3 v3VelB =
              rBodyB.m_v3LinearVelocity + Cross(rBodyB.m_v3AngularVelocity, rPt.m_v3LeverArmB);
          const Vec3 v3RelVel = v3VelB - v3VelA;

          const float fDelta1 = -Dot(v3RelVel, rC.m_v3Tangent1) * rPt.m_fTangentEffectiveMass1;
          const float fDelta2 = -Dot(v3RelVel, rC.m_v3Tangent2) * rPt.m_fTangentEffectiveMass2;

          float fNew1 = rPt.m_fTangentImpulse1 + fDelta1;
          float fNew2 = rPt.m_fTangentImpulse2 + fDelta2;

          const float fMagSq = (fNew1 * fNew1) + (fNew2 * fNew2);
          if (fMagSq > (fMaxFriction * fMaxFriction))
          {
            const float fScale = (fMagSq > 1.0e-20f) ? (fMaxFriction / std::sqrt(fMagSq)) : 0.0f;
            fNew1 *= fScale;
            fNew2 *= fScale;
          }

          const float fApplied1 = fNew1 - rPt.m_fTangentImpulse1;
          const float fApplied2 = fNew2 - rPt.m_fTangentImpulse2;
          rPt.m_fTangentImpulse1 = fNew1;
          rPt.m_fTangentImpulse2 = fNew2;

          if ((fApplied1 != 0.0f) || (fApplied2 != 0.0f))
          {
            const Vec3 v3TanImpulse =
                (rC.m_v3Tangent1 * fApplied1) + (rC.m_v3Tangent2 * fApplied2);
            ApplyImpulsePair(
                rBodyA,
                rBodyB,
                rPt.m_v3LeverArmA,
                rPt.m_v3LeverArmB,
                v3TanImpulse);
          }
        }
      }
    }
  }

  // Write constrained velocities back to awake dynamic bodies in CRigidBodyPool.
  Vec3* pLinVels = _rBodies.LinearVelocities();
  Vec3* pAngVels = _rBodies.AngularVelocities();
  const uint32_t uBodyCount = _rBodies.Size();
  for (const SSolverBody& rBody : m_vctSolverBodies)
  {
    if ((rBody.m_fInvMass > 0.0f) && (rBody.m_uDenseBodyIndex < uBodyCount))
    {
      pLinVels[rBody.m_uDenseBodyIndex] = rBody.m_v3LinearVelocity;
      pAngVels[rBody.m_uDenseBodyIndex] =
          ApplyRotationLockMask(rBody.m_v3AngularVelocity, rBody.m_uRotationLockFlags);
    }
  }

  // Populate next-step warm-start cache (already sorted by ascending m_uPairKey) and swap in O(1).
  m_vctCurrCache.clear();
  float fTotalNormalImpulse = 0.0f;
  for (const SSolverContactConstraint& rC : m_vctConstraints)
  {
    SCachedContactManifold oCacheEntry;
    oCacheEntry.m_uPairKey = rC.m_uPairKey;
    oCacheEntry.m_hBodyA = rC.m_hBodyA;
    oCacheEntry.m_hBodyB = rC.m_hBodyB;
    oCacheEntry.m_v3Normal = rC.m_v3Normal;
    oCacheEntry.m_uPointCount = rC.m_uPointCount;

    for (uint32_t uP = 0u; uP < rC.m_uPointCount; ++uP)
    {
      const SSolverContactPoint& rPt = rC.m_aPoints[uP];
      SCachedContactPoint& rDst = oCacheEntry.m_aPoints[uP];
      rDst.m_v3WorldPosition = rPt.m_v3WorldPosition;
      rDst.m_fNormalImpulse = rPt.m_fNormalImpulse;
      rDst.m_v3WorldTangentImpulse =
          (rC.m_v3Tangent1 * rPt.m_fTangentImpulse1) +
          (rC.m_v3Tangent2 * rPt.m_fTangentImpulse2);
      rDst.m_uFeatureId = rPt.m_uFeatureId;
      fTotalNormalImpulse += rPt.m_fNormalImpulse;
    }

    m_vctCurrCache.push_back(oCacheEntry);
  }

  m_vctPrevCache.swap(m_vctCurrCache);
  m_oLastStats.m_uVelocityIterationsExecuted = uIterations;
  m_oLastStats.m_fTotalNormalImpulse = fTotalNormalImpulse;
}

void CContactSolver::SolvePositions(
    CRigidBodyPool& _rBodies,
    const SContactSolverConfig& _oConfig) noexcept
{
  const uint32_t uMaxIters = _oConfig.m_uPositionIterations;
  if ((uMaxIters == 0u) || m_vctConstraints.empty())
  {
    m_oLastStats.m_uPositionIterationsExecuted = 0u;
    return;
  }

  Vec3* pPositions = _rBodies.Positions();
  Quat* pRotations = _rBodies.Rotations();
  const uint32_t uBodyCount = _rBodies.Size();
  const float fSlop = Max(0.0f, _oConfig.m_fPenetrationSlop);
  const float fSteering = Clamp(_oConfig.m_fPositionSteeringFactor, 0.0f, 1.0f);
  const float fMaxCorr = Max(0.0f, _oConfig.m_fMaxPositionCorrection);

  uint32_t uExecuted = 0u;

  for (uint32_t uIter = 0u; uIter < uMaxIters; ++uIter)
  {
    float fMaxResidualPen = 0.0f;

    for (const SSolverContactConstraint& rC : m_vctConstraints)
    {
      if ((rC.m_uDenseBodyA >= uBodyCount) || (rC.m_uDenseBodyB >= uBodyCount))
      {
        continue;
      }

      const SSolverBody& rBodyA = m_vctSolverBodies[rC.m_uSolverBodyA];
      const SSolverBody& rBodyB = m_vctSolverBodies[rC.m_uSolverBodyB];
      const float fInvMassA = rBodyA.m_fInvMass;
      const float fInvMassB = rBodyB.m_fInvMass;
      if ((fInvMassA == 0.0f) && (fInvMassB == 0.0f))
      {
        continue;
      }

      Vec3& rv3PosA = pPositions[rC.m_uDenseBodyA];
      Quat& rqRotA = pRotations[rC.m_uDenseBodyA];
      Vec3& rv3PosB = pPositions[rC.m_uDenseBodyB];
      Quat& rqRotB = pRotations[rC.m_uDenseBodyB];

      for (uint32_t uP = 0u; uP < rC.m_uPointCount; ++uP)
      {
        const SSolverContactPoint& rPt = rC.m_aPoints[uP];
        const Vec3 v3LeverA = rqRotA.Rotate(rPt.m_v3LocalAnchorA);
        const Vec3 v3LeverB = rqRotB.Rotate(rPt.m_v3LocalAnchorB);
        const Vec3 v3WorldA = rv3PosA + v3LeverA;
        const Vec3 v3WorldB = rv3PosB + v3LeverB;

        // Current penetration depth along N (Dot(PosA - PosB, N)).
        const float fPen = Dot(v3WorldA - v3WorldB, rC.m_v3Normal);
        if (fPen <= fSlop)
        {
          continue;
        }

        if (fPen > fMaxResidualPen)
        {
          fMaxResidualPen = fPen;
        }

        const float fCorrection = Clamp(fSteering * (fPen - fSlop), 0.0f, fMaxCorr);
        if (fCorrection <= 0.0f)
        {
          continue;
        }

        const float fEffMass = ComputeEffectiveMass(
            rBodyA, rBodyB, v3LeverA, v3LeverB, rC.m_v3Normal);
        if (fEffMass <= 0.0f)
        {
          continue;
        }

        const Vec3 v3PseudoImpulse = rC.m_v3Normal * (fCorrection * fEffMass);

        if (fInvMassA > 0.0f)
        {
          rv3PosA -= v3PseudoImpulse * fInvMassA;
          const Vec3 v3DThetaA =
              -rBodyA.MultiplyWorldInvInertia(Cross(v3LeverA, v3PseudoImpulse));
          if (v3DThetaA.LengthSquared() > 0.0f)
          {
            const Quat qOmega(v3DThetaA.m_fX, v3DThetaA.m_fY, v3DThetaA.m_fZ, 0.0f);
            rqRotA = (rqRotA + ((qOmega * rqRotA) * 0.5f)).Normalize();
          }
        }

        if (fInvMassB > 0.0f)
        {
          rv3PosB += v3PseudoImpulse * fInvMassB;
          const Vec3 v3DThetaB =
              rBodyB.MultiplyWorldInvInertia(Cross(v3LeverB, v3PseudoImpulse));
          if (v3DThetaB.LengthSquared() > 0.0f)
          {
            const Quat qOmega(v3DThetaB.m_fX, v3DThetaB.m_fY, v3DThetaB.m_fZ, 0.0f);
            rqRotB = (rqRotB + ((qOmega * rqRotB) * 0.5f)).Normalize();
          }
        }
      }
    }

    ++uExecuted;
    if (fMaxResidualPen <= fSlop)
    {
      break;
    }
  }

  m_oLastStats.m_uPositionIterationsExecuted = uExecuted;
}

const SContactSolverStats& CContactSolver::GetLastStats() const noexcept
{
  return m_oLastStats;
}

const std::vector<SSolverContactConstraint>& CContactSolver::GetConstraints() const noexcept
{
  return m_vctConstraints;
}

const std::vector<SCachedContactManifold>& CContactSolver::GetWarmStartCache() const noexcept
{
  return m_vctPrevCache;
}

} // namespace physics
