#include "physics/EPA.h"

#include "core/math/MathCommon.h"

#include <cmath>
#include <cstdint>

namespace physics
{

namespace
{

constexpr float kTetrahedronVolumeEpsilon = 1.0e-12f;
constexpr float kBarycentricInsideRelEpsilon = 1.0e-5f;
constexpr float kHexahedronConvexityEpsilon = 1.0e-5f;
constexpr float kSqrt3Over2 = 0.86602540378443864676f;

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _v3Vec) noexcept
{
  return std::isfinite(_v3Vec.m_fX) &&
         std::isfinite(_v3Vec.m_fY) &&
         std::isfinite(_v3Vec.m_fZ);
}

[[nodiscard]] bool IsFiniteVertex(const SGJKVertex& _oVertex) noexcept
{
  return IsFiniteVec3(_oVertex.m_v3Point) &&
         IsFiniteVec3(_oVertex.m_v3SupportA) &&
         IsFiniteVec3(_oVertex.m_v3SupportB);
}

[[nodiscard]] bool IsValidEPAConfig(const SEPAConfig& _oConfig) noexcept
{
  return std::isfinite(_oConfig.m_fAbsoluteConvergenceEpsilon) &&
         (_oConfig.m_fAbsoluteConvergenceEpsilon >= 0.0f) &&
         std::isfinite(_oConfig.m_fRelativeConvergenceEpsilon) &&
         (_oConfig.m_fRelativeConvergenceEpsilon >= 0.0f) &&
         std::isfinite(_oConfig.m_fTouchingEpsilon) &&
         (_oConfig.m_fTouchingEpsilon >= 0.0f) &&
         std::isfinite(_oConfig.m_fDuplicateVertexEpsilonSq) &&
         (_oConfig.m_fDuplicateVertexEpsilonSq >= 0.0f) &&
         std::isfinite(_oConfig.m_fMinFaceAreaEpsilonSq) &&
         (_oConfig.m_fMinFaceAreaEpsilonSq >= 0.0f);
}

[[nodiscard]] core::math::Vec3 SafeNormalizeNormal(
    const core::math::Vec3& _v3Vec) noexcept
{
  const float fLenSq = _v3Vec.LengthSquared();
  if (!std::isfinite(fLenSq) || (fLenSq <= kDegenerateAxisEpsilonSq))
  {
    return kDefaultSeparationNormal;
  }
  return _v3Vec * (1.0f / std::sqrt(fLenSq));
}

void ComputeOrthonormalBasis(
    const core::math::Vec3& _v3AxisUnit,
    core::math::Vec3& _v3OutU,
    core::math::Vec3& _v3OutW) noexcept
{
  const float fAbsX = std::fabs(_v3AxisUnit.m_fX);
  const float fAbsY = std::fabs(_v3AxisUnit.m_fY);
  const float fAbsZ = std::fabs(_v3AxisUnit.m_fZ);

  core::math::Vec3 v3Ref = core::math::Vec3::UnitX();
  if ((fAbsY <= fAbsX) && (fAbsY <= fAbsZ))
  {
    v3Ref = core::math::Vec3::UnitY();
  }
  else if ((fAbsZ <= fAbsX) && (fAbsZ <= fAbsY))
  {
    v3Ref = core::math::Vec3::UnitZ();
  }

  _v3OutU = SafeNormalizeNormal(core::math::Cross(_v3AxisUnit, v3Ref));
  _v3OutW = SafeNormalizeNormal(core::math::Cross(_v3AxisUnit, _v3OutU));
}

[[nodiscard]] uint32_t HashFeatureIds(
    const SGJKVertex& _oV0,
    const SGJKVertex& _oV1,
    const SGJKVertex& _oV2) noexcept
{
  const uint32_t auIds[6u] = {
      _oV0.m_uVertexIdA,
      _oV0.m_uVertexIdB,
      _oV1.m_uVertexIdA,
      _oV1.m_uVertexIdB,
      _oV2.m_uVertexIdA,
      _oV2.m_uVertexIdB,
  };

  uint32_t uHash = 2166136261u;
  for (uint32_t uIdx = 0u; uIdx < 6u; ++uIdx)
  {
    uHash ^= auIds[uIdx];
    uHash *= 16777619u;
  }
  return uHash;
}

// Populates geometric fields of _oOutFace for outward CCW triangle (_uI0, _uI1, _uI2).
// Rejects faces whose squared unnormalized normal area is <= _fMinFaceAreaEpsilonSq or
// whose outward normal does not point away from _oPolytope.m_v3InteriorPoint.
[[nodiscard]] bool BuildEPAFace(
    const SEPAPolytope& _oPolytope,
    uint16_t _uI0,
    uint16_t _uI1,
    uint16_t _uI2,
    float _fMinFaceAreaEpsilonSq,
    SEPAFace& _oOutFace) noexcept
{
  const core::math::Vec3 v3A = _oPolytope.m_aVertices[_uI0].m_v3Point;
  const core::math::Vec3 v3B = _oPolytope.m_aVertices[_uI1].m_v3Point;
  const core::math::Vec3 v3C = _oPolytope.m_aVertices[_uI2].m_v3Point;

  const core::math::Vec3 v3AB = v3B - v3A;
  const core::math::Vec3 v3AC = v3C - v3A;
  const core::math::Vec3 v3Cross = core::math::Cross(v3AB, v3AC);
  const float fAreaSq = v3Cross.LengthSquared();

  if (!std::isfinite(fAreaSq) || (fAreaSq <= _fMinFaceAreaEpsilonSq))
  {
    return false;
  }

  const float fInvLen = 1.0f / std::sqrt(fAreaSq);
  const core::math::Vec3 v3Normal = v3Cross * fInvLen;
  if (!IsFiniteVec3(v3Normal))
  {
    return false;
  }

  // Enforce outward CCW orientation against the strictly interior reference point.
  const float fInteriorOffset = core::math::Dot(v3Normal, v3A - _oPolytope.m_v3InteriorPoint);
  if (!std::isfinite(fInteriorOffset) || (fInteriorOffset <= 0.0f))
  {
    return false;
  }

  const float fPlaneDist = core::math::Dot(v3Normal, v3A);
  if (!std::isfinite(fPlaneDist))
  {
    return false;
  }

  // Compute exact Voronoi closest point on triangle (A, B, C) to origin and check whether
  // the origin's orthogonal projection onto the face plane lies inside conv(A, B, C).
  const core::math::Vec3 v3AP = -v3A;
  const core::math::Vec3 v3BP = -v3B;
  const core::math::Vec3 v3CP = -v3C;

  const float fD1 = core::math::Dot(v3AB, v3AP);
  const float fD2 = core::math::Dot(v3AC, v3AP);
  const float fD3 = core::math::Dot(v3AB, v3BP);
  const float fD4 = core::math::Dot(v3AC, v3BP);
  const float fD5 = core::math::Dot(v3AB, v3CP);
  const float fD6 = core::math::Dot(v3AC, v3CP);

  const float fVc = (fD1 * fD4) - (fD3 * fD2);
  const float fVb = (fD5 * fD2) - (fD1 * fD6);
  const float fVa = (fD3 * fD6) - (fD5 * fD4);
  const float fSum = fVa + fVb + fVc;
  const float fInsideEps = kBarycentricInsideRelEpsilon * std::fmax(fSum, fAreaSq);
  const bool bOriginInside =
      (fSum > 0.0f) &&
      (fVa >= -fInsideEps) &&
      (fVb >= -fInsideEps) &&
      (fVc >= -fInsideEps);

  float fU = 1.0f;
  float fV = 0.0f;
  core::math::Vec3 v3Closest = v3A;

  if ((fD1 <= 0.0f) && (fD2 <= 0.0f))
  {
    fU = 1.0f;
    fV = 0.0f;
    v3Closest = v3A;
  }
  else if ((fD3 >= 0.0f) && (fD4 <= fD3))
  {
    fU = 0.0f;
    fV = 1.0f;
    v3Closest = v3B;
  }
  else if ((fVc <= 0.0f) && (fD1 >= 0.0f) && (fD3 <= 0.0f))
  {
    const float fDenom = fD1 - fD3;
    const float fT = (fDenom > kTetrahedronVolumeEpsilon) ? (fD1 / fDenom) : 0.0f;
    fU = 1.0f - fT;
    fV = fT;
    v3Closest = v3A + (v3AB * fT);
  }
  else if ((fD6 >= 0.0f) && (fD5 <= fD6))
  {
    fU = 0.0f;
    fV = 0.0f;
    v3Closest = v3C;
  }
  else if ((fVb <= 0.0f) && (fD2 >= 0.0f) && (fD6 <= 0.0f))
  {
    const float fDenom = fD2 - fD6;
    const float fT = (fDenom > kTetrahedronVolumeEpsilon) ? (fD2 / fDenom) : 0.0f;
    fU = 1.0f - fT;
    fV = 0.0f;
    v3Closest = v3A + (v3AC * fT);
  }
  else if ((fVa <= 0.0f) && ((fD4 - fD3) >= 0.0f) && ((fD5 - fD6) >= 0.0f))
  {
    const float fNum = fD4 - fD3;
    const float fDenom = fNum + (fD5 - fD6);
    const float fT = (fDenom > kTetrahedronVolumeEpsilon) ? (fNum / fDenom) : 0.0f;
    fU = 0.0f;
    fV = 1.0f - fT;
    v3Closest = v3B + ((v3C - v3B) * fT);
  }
  else
  {
    const float fInvSum = 1.0f / fSum;
    fU = fVa * fInvSum;
    fV = fVb * fInvSum;
    const float fW = 1.0f - fU - fV;
    v3Closest = (v3A * fU) + (v3B * fV) + (v3C * fW);
  }

  _oOutFace.m_v3Normal = v3Normal;
  _oOutFace.m_fPlaneDistance = fPlaneDist;
  _oOutFace.m_fClosestDistanceSq = v3Closest.LengthSquared();
  _oOutFace.m_fBarycentricU = fU;
  _oOutFace.m_fBarycentricV = fV;
  _oOutFace.m_uFlags = EEPAFaceFlags::Active |
                       (bOriginInside ? EEPAFaceFlags::OriginProjectionInside : EEPAFaceFlags::None);
  _oOutFace.m_auVertexIndices[0u] = _uI0;
  _oOutFace.m_auVertexIndices[1u] = _uI1;
  _oOutFace.m_auVertexIndices[2u] = _uI2;
  _oOutFace.m_auAdjacentFaces[0u] = kInvalidEPAFaceIndex;
  _oOutFace.m_auAdjacentFaces[1u] = kInvalidEPAFaceIndex;
  _oOutFace.m_auAdjacentFaces[2u] = kInvalidEPAFaceIndex;
  _oOutFace.m_auAdjacentEdges[0u] = 0u;
  _oOutFace.m_auAdjacentEdges[1u] = 0u;
  _oOutFace.m_auAdjacentEdges[2u] = 0u;
  _oOutFace.m_uVisitedStamp = 0u;
  return true;
}

void LinkHalfEdgePair(
    SEPAPolytope& _oPolytope,
    uint16_t _uFaceA,
    uint8_t _uEdgeA,
    uint16_t _uFaceB,
    uint8_t _uEdgeB) noexcept
{
  _oPolytope.m_aFaces[_uFaceA].m_auAdjacentFaces[_uEdgeA] = _uFaceB;
  _oPolytope.m_aFaces[_uFaceA].m_auAdjacentEdges[_uEdgeA] = _uEdgeB;
  _oPolytope.m_aFaces[_uFaceB].m_auAdjacentFaces[_uEdgeB] = _uFaceA;
  _oPolytope.m_aFaces[_uFaceB].m_auAdjacentEdges[_uEdgeB] = _uEdgeA;
}

[[nodiscard]] bool BuildTetrahedronPolytope(
    const SGJKVertex& _oV0,
    const SGJKVertex& _oV1,
    const SGJKVertex& _oV2,
    const SGJKVertex& _oV3,
    const SEPAConfig& _oConfig,
    SEPAPolytope& _oOutPolytope) noexcept
{
  const float fDet = core::math::Dot(
      _oV1.m_v3Point - _oV0.m_v3Point,
      core::math::Cross(_oV2.m_v3Point - _oV0.m_v3Point, _oV3.m_v3Point - _oV0.m_v3Point));
  if (!std::isfinite(fDet) || (std::fabs(fDet) <= kTetrahedronVolumeEpsilon))
  {
    return false;
  }

  _oOutPolytope.Clear();
  _oOutPolytope.m_aVertices[0u] = _oV0;
  _oOutPolytope.m_aVertices[1u] = _oV1;
  if (fDet > 0.0f)
  {
    _oOutPolytope.m_aVertices[2u] = _oV2;
    _oOutPolytope.m_aVertices[3u] = _oV3;
  }
  else
  {
    _oOutPolytope.m_aVertices[2u] = _oV3;
    _oOutPolytope.m_aVertices[3u] = _oV2;
  }
  _oOutPolytope.m_uVertexCount = 4u;
  _oOutPolytope.m_v3InteriorPoint =
      (_oOutPolytope.m_aVertices[0u].m_v3Point +
       _oOutPolytope.m_aVertices[1u].m_v3Point +
       _oOutPolytope.m_aVertices[2u].m_v3Point +
       _oOutPolytope.m_aVertices[3u].m_v3Point) * 0.25f;

  // Outward CCW faces for positive signed volume det(V1-V0, V2-V0, V3-V0) > 0:
  //   F0: (0, 2, 1), F1: (0, 1, 3), F2: (0, 3, 2), F3: (1, 2, 3)
  const uint16_t aauFaceVerts[4u][3u] = {
      {0u, 2u, 1u},
      {0u, 1u, 3u},
      {0u, 3u, 2u},
      {1u, 2u, 3u},
  };

  for (uint32_t uFace = 0u; uFace < 4u; ++uFace)
  {
    if (!BuildEPAFace(
            _oOutPolytope,
            aauFaceVerts[uFace][0u],
            aauFaceVerts[uFace][1u],
            aauFaceVerts[uFace][2u],
            _oConfig.m_fMinFaceAreaEpsilonSq,
            _oOutPolytope.m_aFaces[uFace]))
    {
      _oOutPolytope.Clear();
      return false;
    }
  }

  // Link the 6 undirected edges (12 directed twin half-edges).
  LinkHalfEdgePair(_oOutPolytope, 0u, 0u, 2u, 2u); // 0->2 <-> 2->0
  LinkHalfEdgePair(_oOutPolytope, 0u, 1u, 3u, 0u); // 2->1 <-> 1->2
  LinkHalfEdgePair(_oOutPolytope, 0u, 2u, 1u, 0u); // 1->0 <-> 0->1
  LinkHalfEdgePair(_oOutPolytope, 1u, 1u, 3u, 2u); // 1->3 <-> 3->1
  LinkHalfEdgePair(_oOutPolytope, 1u, 2u, 2u, 0u); // 3->0 <-> 0->3
  LinkHalfEdgePair(_oOutPolytope, 2u, 1u, 3u, 1u); // 3->2 <-> 2->3

  _oOutPolytope.m_uFacePoolHighWater = 4u;
  _oOutPolytope.m_uActiveFaceCount = 4u;
  _oOutPolytope.m_uFreeFaceCount = 0u;
  return true;
}

[[nodiscard]] bool BuildHexahedronPolytope(
    const SGJKVertex& _oApexTop,
    const SGJKVertex& _oApexBottom,
    const SGJKVertex& _oRing0,
    const SGJKVertex& _oRing1,
    const SGJKVertex& _oRing2,
    const SEPAConfig& _oConfig,
    SEPAPolytope& _oOutPolytope) noexcept
{
  const core::math::Vec3 v3RingN = core::math::Cross(
      _oRing1.m_v3Point - _oRing0.m_v3Point,
      _oRing2.m_v3Point - _oRing0.m_v3Point);
  const float fRingAreaSq = v3RingN.LengthSquared();
  if (!std::isfinite(fRingAreaSq) || (fRingAreaSq <= _oConfig.m_fMinFaceAreaEpsilonSq))
  {
    return false;
  }

  const float fTopSide = core::math::Dot(v3RingN, _oApexTop.m_v3Point - _oRing0.m_v3Point);
  const float fBotSide = core::math::Dot(v3RingN, _oApexBottom.m_v3Point - _oRing0.m_v3Point);
  if (!std::isfinite(fTopSide) || !std::isfinite(fBotSide) || ((fTopSide * fBotSide) >= 0.0f))
  {
    return false;
  }

  _oOutPolytope.Clear();
  _oOutPolytope.m_aVertices[0u] = _oApexTop;
  _oOutPolytope.m_aVertices[1u] = _oApexBottom;
  _oOutPolytope.m_aVertices[2u] = _oRing0;
  if (fTopSide > 0.0f)
  {
    _oOutPolytope.m_aVertices[3u] = _oRing1;
    _oOutPolytope.m_aVertices[4u] = _oRing2;
  }
  else
  {
    _oOutPolytope.m_aVertices[3u] = _oRing2;
    _oOutPolytope.m_aVertices[4u] = _oRing1;
  }
  _oOutPolytope.m_uVertexCount = 5u;
  _oOutPolytope.m_v3InteriorPoint =
      (_oOutPolytope.m_aVertices[0u].m_v3Point +
       _oOutPolytope.m_aVertices[1u].m_v3Point +
       _oOutPolytope.m_aVertices[2u].m_v3Point +
       _oOutPolytope.m_aVertices[3u].m_v3Point +
       _oOutPolytope.m_aVertices[4u].m_v3Point) * 0.2f;

  // Outward CCW faces for triangular dipyramid with Cross(R1-R0, R2-R0) pointing toward ApexTop:
  //   Top cap:    F0 (0, 2, 3), F1 (0, 3, 4), F2 (0, 4, 2)
  //   Bottom cap: F3 (1, 3, 2), F4 (1, 4, 3), F5 (1, 2, 4)
  const uint16_t aauFaceVerts[6u][3u] = {
      {0u, 2u, 3u},
      {0u, 3u, 4u},
      {0u, 4u, 2u},
      {1u, 3u, 2u},
      {1u, 4u, 3u},
      {1u, 2u, 4u},
  };

  for (uint32_t uFace = 0u; uFace < 6u; ++uFace)
  {
    if (!BuildEPAFace(
            _oOutPolytope,
            aauFaceVerts[uFace][0u],
            aauFaceVerts[uFace][1u],
            aauFaceVerts[uFace][2u],
            _oConfig.m_fMinFaceAreaEpsilonSq,
            _oOutPolytope.m_aFaces[uFace]))
    {
      _oOutPolytope.Clear();
      return false;
    }

    // Verify convexity: all 5 vertices must lie on or behind every face plane.
    const SEPAFace& rFace = _oOutPolytope.m_aFaces[uFace];
    const core::math::Vec3 v3F0 = _oOutPolytope.m_aVertices[rFace.m_auVertexIndices[0u]].m_v3Point;
    for (uint32_t uV = 0u; uV < 5u; ++uV)
    {
      const float fOffset = core::math::Dot(
          rFace.m_v3Normal,
          _oOutPolytope.m_aVertices[uV].m_v3Point - v3F0);
      if (fOffset > kHexahedronConvexityEpsilon)
      {
        _oOutPolytope.Clear();
        return false;
      }
    }
  }

  // Link the 9 undirected edges (18 directed twin half-edges).
  LinkHalfEdgePair(_oOutPolytope, 0u, 0u, 2u, 2u); // 0->2 <-> 2->0
  LinkHalfEdgePair(_oOutPolytope, 0u, 1u, 3u, 1u); // 2->3 <-> 3->2
  LinkHalfEdgePair(_oOutPolytope, 0u, 2u, 1u, 0u); // 3->0 <-> 0->3
  LinkHalfEdgePair(_oOutPolytope, 1u, 1u, 4u, 1u); // 3->4 <-> 4->3
  LinkHalfEdgePair(_oOutPolytope, 1u, 2u, 2u, 0u); // 4->0 <-> 0->4
  LinkHalfEdgePair(_oOutPolytope, 2u, 1u, 5u, 1u); // 4->2 <-> 2->4
  LinkHalfEdgePair(_oOutPolytope, 3u, 0u, 4u, 2u); // 1->3 <-> 3->1
  LinkHalfEdgePair(_oOutPolytope, 3u, 2u, 5u, 0u); // 2->1 <-> 1->2
  LinkHalfEdgePair(_oOutPolytope, 4u, 0u, 5u, 2u); // 1->4 <-> 4->1

  _oOutPolytope.m_uFacePoolHighWater = 6u;
  _oOutPolytope.m_uActiveFaceCount = 6u;
  _oOutPolytope.m_uFreeFaceCount = 0u;
  return true;
}

[[nodiscard]] bool PolytopeContainsOrigin(
    const SEPAPolytope& _oPolytope,
    float _fTolerance) noexcept
{
  const uint32_t uCount = _oPolytope.m_uFacePoolHighWater;
  for (uint32_t uFace = 0u; uFace < uCount; ++uFace)
  {
    const SEPAFace& rFace = _oPolytope.m_aFaces[uFace];
    if (!rFace.IsActive())
    {
      continue;
    }
    if (rFace.m_fPlaneDistance < -_fTolerance)
    {
      return false;
    }
  }
  return true;
}

void BuildEarlyResultFromSimplex(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKSimplex& _oSimplex,
    const core::math::Vec3& _v3PreferredNormal,
    const SEPAConfig& _oConfig,
    SEPAResult* _pOutEarlyResult) noexcept
{
  if (_pOutEarlyResult == nullptr)
  {
    return;
  }

  SGJKSimplex oReduced = _oSimplex;
  core::math::Vec3 v3ClosestMinkowski = core::math::Vec3::Zero();
  bool bContains = false;
  SolveSimplexClosestToOrigin(
      oReduced,
      v3ClosestMinkowski,
      bContains,
      _oConfig.m_fTouchingEpsilon * _oConfig.m_fTouchingEpsilon);

  core::math::Vec3 v3ClosestA = core::math::Vec3::Zero();
  core::math::Vec3 v3ClosestB = core::math::Vec3::Zero();
  oReduced.ComputeWitnessPoints(v3ClosestMinkowski, v3ClosestA, v3ClosestB);

  core::math::Vec3 v3Normal = _v3PreferredNormal;
  if (v3Normal.LengthSquared() <= kDegenerateAxisEpsilonSq)
  {
    v3Normal = _oShapeB.m_v3Center - _oShapeA.m_v3Center;
  }
  v3Normal = SafeNormalizeNormal(v3Normal);

  // Orient normal consistently from A -> B when shape centers are separated.
  const core::math::Vec3 v3CenterDelta = _oShapeB.m_v3Center - _oShapeA.m_v3Center;
  if ((v3CenterDelta.LengthSquared() > kDegenerateAxisEpsilonSq) &&
      (core::math::Dot(v3Normal, v3CenterDelta) < 0.0f))
  {
    v3Normal = -v3Normal;
  }

  const float fOriginDistSq = v3ClosestMinkowski.LengthSquared();
  const bool bTouching = fOriginDistSq <= (_oConfig.m_fTouchingEpsilon * _oConfig.m_fTouchingEpsilon);

  SEPAResult oRes;
  oRes.m_v3Normal = v3Normal;
  oRes.m_fPenetrationDepth = 0.0f;
  oRes.m_v3ContactPointA = v3ClosestA;
  oRes.m_v3ContactPointB = v3ClosestB;
  oRes.m_v3WorldContactPoint = (v3ClosestA + v3ClosestB) * 0.5f;
  oRes.m_uFeatureId = (oReduced.m_uCount >= 1u)
                          ? HashFeatureIds(
                                oReduced.m_aVertices[0u],
                                oReduced.m_aVertices[(oReduced.m_uCount > 1u) ? 1u : 0u],
                                oReduced.m_aVertices[(oReduced.m_uCount > 2u) ? 2u : 0u])
                          : 0u;
  oRes.m_uIterations = 0u;
  oRes.m_eStatus = bTouching ? EEPAStatus::Touching : EEPAStatus::DegenerateHull;
  oRes.m_bValid = true;
  oRes.m_uPolytopeVertexCount = 0u;
  oRes.m_uPolytopeFaceCount = 0u;
  *_pOutEarlyResult = oRes;
}

[[nodiscard]] SEPAResult FinalizeResultFromFace(
    const SEPAPolytope& _oPolytope,
    uint16_t _uFaceIndex,
    EEPAStatus _eStatus,
    uint32_t _uIterations,
    const SEPAConfig& _oConfig) noexcept
{
  SEPAResult oRes;
  if (_uFaceIndex == kInvalidEPAFaceIndex)
  {
    oRes.m_eStatus = EEPAStatus::DegenerateHull;
    oRes.m_bValid = false;
    return oRes;
  }

  const SEPAFace& rFace = _oPolytope.m_aFaces[_uFaceIndex];
  const SGJKVertex& rV0 = _oPolytope.m_aVertices[rFace.m_auVertexIndices[0u]];
  const SGJKVertex& rV1 = _oPolytope.m_aVertices[rFace.m_auVertexIndices[1u]];
  const SGJKVertex& rV2 = _oPolytope.m_aVertices[rFace.m_auVertexIndices[2u]];

  const float fU = rFace.m_fBarycentricU;
  const float fV = rFace.m_fBarycentricV;
  const float fW = 1.0f - fU - fV;

  const core::math::Vec3 v3ContactA =
      (rV0.m_v3SupportA * fU) + (rV1.m_v3SupportA * fV) + (rV2.m_v3SupportA * fW);
  const core::math::Vec3 v3ContactB =
      (rV0.m_v3SupportB * fU) + (rV1.m_v3SupportB * fV) + (rV2.m_v3SupportB * fW);

  float fDepth = rFace.m_fPlaneDistance;
  if ((_eStatus == EEPAStatus::Touching) || (fDepth <= _oConfig.m_fTouchingEpsilon))
  {
    fDepth = 0.0f;
  }

  oRes.m_v3Normal = SafeNormalizeNormal(rFace.m_v3Normal);
  oRes.m_fPenetrationDepth = (fDepth > 0.0f) ? fDepth : 0.0f;
  oRes.m_v3ContactPointA = v3ContactA;
  oRes.m_v3ContactPointB = v3ContactB;
  oRes.m_v3WorldContactPoint = (v3ContactA + v3ContactB) * 0.5f;
  oRes.m_uFeatureId = HashFeatureIds(rV0, rV1, rV2);
  oRes.m_uIterations = _uIterations;
  oRes.m_eStatus = _eStatus;
  oRes.m_bValid = true;
  oRes.m_uPolytopeVertexCount = static_cast<uint8_t>(_oPolytope.m_uVertexCount);
  oRes.m_uPolytopeFaceCount = static_cast<uint8_t>(_oPolytope.m_uActiveFaceCount);
  return oRes;
}

[[nodiscard]] bool InflateFromTriangle(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKVertex& _oV0,
    const SGJKVertex& _oV1,
    const SGJKVertex& _oV2,
    const SEPAConfig& _oConfig,
    SEPAPolytope& _oOutPolytope,
    core::math::Vec3& _v3OutNormal) noexcept
{
  const core::math::Vec3 v3Cross = core::math::Cross(
      _oV1.m_v3Point - _oV0.m_v3Point,
      _oV2.m_v3Point - _oV0.m_v3Point);
  const float fAreaSq = v3Cross.LengthSquared();
  if (!std::isfinite(fAreaSq) || (fAreaSq <= _oConfig.m_fMinFaceAreaEpsilonSq))
  {
    return false;
  }

  const core::math::Vec3 v3Normal = v3Cross * (1.0f / std::sqrt(fAreaSq));
  _v3OutNormal = v3Normal;

  const SGJKVertex oPos = ComputeMinkowskiSupport(_oShapeA, _oShapeB, v3Normal);
  const SGJKVertex oNeg = ComputeMinkowskiSupport(_oShapeA, _oShapeB, -v3Normal);
  if (!IsFiniteVertex(oPos) || !IsFiniteVertex(oNeg))
  {
    return false;
  }

  const float fHeightPos = core::math::Dot(oPos.m_v3Point - _oV0.m_v3Point, v3Normal);
  const float fHeightNeg = core::math::Dot(_oV0.m_v3Point - oNeg.m_v3Point, v3Normal);

  // If both half-spaces extend past the triangle, prefer a 6-face hexahedron (dipyramid).
  if ((fHeightPos > 0.0f) && (fHeightNeg > 0.0f))
  {
    if (BuildHexahedronPolytope(oPos, oNeg, _oV0, _oV1, _oV2, _oConfig, _oOutPolytope) &&
        PolytopeContainsOrigin(_oOutPolytope, _oConfig.m_fTouchingEpsilon))
    {
      return true;
    }
    _oOutPolytope.Clear();
  }

  // Otherwise build a 4-face tetrahedron using the side with greater extension first.
  const SGJKVertex& rFirstApex = (fHeightPos >= fHeightNeg) ? oPos : oNeg;
  const SGJKVertex& rSecondApex = (fHeightPos >= fHeightNeg) ? oNeg : oPos;

  if (BuildTetrahedronPolytope(_oV0, _oV1, _oV2, rFirstApex, _oConfig, _oOutPolytope) &&
      PolytopeContainsOrigin(_oOutPolytope, _oConfig.m_fTouchingEpsilon))
  {
    return true;
  }
  _oOutPolytope.Clear();

  if (BuildTetrahedronPolytope(_oV0, _oV1, _oV2, rSecondApex, _oConfig, _oOutPolytope) &&
      PolytopeContainsOrigin(_oOutPolytope, _oConfig.m_fTouchingEpsilon))
  {
    return true;
  }
  _oOutPolytope.Clear();

  // Accept a valid tetrahedron even if numerical drift puts origin slightly outside a face.
  if (BuildTetrahedronPolytope(_oV0, _oV1, _oV2, rFirstApex, _oConfig, _oOutPolytope))
  {
    return true;
  }
  if (BuildTetrahedronPolytope(_oV0, _oV1, _oV2, rSecondApex, _oConfig, _oOutPolytope))
  {
    return true;
  }

  return false;
}

[[nodiscard]] bool InflateFromSegment(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKVertex& _oV0,
    const SGJKVertex& _oV1,
    const SEPAConfig& _oConfig,
    SEPAPolytope& _oOutPolytope,
    core::math::Vec3& _v3OutNormal) noexcept
{
  const core::math::Vec3 v3Axis = _oV1.m_v3Point - _oV0.m_v3Point;
  const float fAxisLenSq = v3Axis.LengthSquared();
  if (!std::isfinite(fAxisLenSq) || (fAxisLenSq <= _oConfig.m_fDuplicateVertexEpsilonSq))
  {
    return false;
  }

  const core::math::Vec3 v3AxisUnit = v3Axis * (1.0f / std::sqrt(fAxisLenSq));
  core::math::Vec3 v3U = core::math::Vec3::Zero();
  core::math::Vec3 v3W = core::math::Vec3::Zero();
  ComputeOrthonormalBasis(v3AxisUnit, v3U, v3W);
  _v3OutNormal = v3U;

  // Sample 3 radial directions spaced by 120 degrees in the plane orthogonal to (V1 - V0).
  const core::math::Vec3 av3Dirs[3u] = {
      v3U,
      (v3U * -0.5f) + (v3W * kSqrt3Over2),
      (v3U * -0.5f) - (v3W * kSqrt3Over2),
  };

  SGJKVertex aoRing[3u];
  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    aoRing[uIdx] = ComputeMinkowskiSupport(_oShapeA, _oShapeB, av3Dirs[uIdx]);
    if (!IsFiniteVertex(aoRing[uIdx]))
    {
      return false;
    }
  }

  // Primary path: 5-vertex, 6-face hexahedron (dipyramid) keeping chord V0-V1 strictly internal.
  if (BuildHexahedronPolytope(
          _oV0,
          _oV1,
          aoRing[0u],
          aoRing[1u],
          aoRing[2u],
          _oConfig,
          _oOutPolytope) &&
      PolytopeContainsOrigin(_oOutPolytope, _oConfig.m_fTouchingEpsilon))
  {
    return true;
  }
  _oOutPolytope.Clear();

  // Fallback: pick the radial sample forming the largest-area triangle with (V0, V1)
  // (also checking opposite directions in case the 120 deg samples collapsed).
  SGJKVertex oBestV2 = aoRing[0u];
  float fBestAreaSq = 0.0f;

  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    const float fAreaSq =
        core::math::Cross(v3Axis, aoRing[uIdx].m_v3Point - _oV0.m_v3Point).LengthSquared();
    if (fAreaSq > fBestAreaSq)
    {
      fBestAreaSq = fAreaSq;
      oBestV2 = aoRing[uIdx];
    }
  }

  if (fBestAreaSq <= _oConfig.m_fMinFaceAreaEpsilonSq)
  {
    for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
    {
      const SGJKVertex oOpp = ComputeMinkowskiSupport(_oShapeA, _oShapeB, -av3Dirs[uIdx]);
      if (!IsFiniteVertex(oOpp))
      {
        return false;
      }
      const float fAreaSq =
          core::math::Cross(v3Axis, oOpp.m_v3Point - _oV0.m_v3Point).LengthSquared();
      if (fAreaSq > fBestAreaSq)
      {
        fBestAreaSq = fAreaSq;
        oBestV2 = oOpp;
      }
    }
  }

  if (fBestAreaSq <= _oConfig.m_fMinFaceAreaEpsilonSq)
  {
    return false;
  }

  return InflateFromTriangle(
      _oShapeA,
      _oShapeB,
      _oV0,
      _oV1,
      oBestV2,
      _oConfig,
      _oOutPolytope,
      _v3OutNormal);
}

[[nodiscard]] bool InflateFromPoint(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKVertex& _oV0,
    const SEPAConfig& _oConfig,
    SEPAPolytope& _oOutPolytope,
    core::math::Vec3& _v3OutNormal) noexcept
{
  const core::math::Vec3 av3Axes[6u] = {
      core::math::Vec3::UnitX(),
      -core::math::Vec3::UnitX(),
      core::math::Vec3::UnitY(),
      -core::math::Vec3::UnitY(),
      core::math::Vec3::UnitZ(),
      -core::math::Vec3::UnitZ(),
  };

  SGJKVertex oBestV1;
  float fBestDistSq = 0.0f;

  for (uint32_t uIdx = 0u; uIdx < 6u; ++uIdx)
  {
    const SGJKVertex oCandidate = ComputeMinkowskiSupport(_oShapeA, _oShapeB, av3Axes[uIdx]);
    if (!IsFiniteVertex(oCandidate))
    {
      return false;
    }
    const float fDistSq = core::math::DistanceSquared(oCandidate.m_v3Point, _oV0.m_v3Point);
    if (fDistSq > fBestDistSq)
    {
      fBestDistSq = fDistSq;
      oBestV1 = oCandidate;
    }
  }

  if (fBestDistSq <= _oConfig.m_fDuplicateVertexEpsilonSq)
  {
    _v3OutNormal = kDefaultSeparationNormal;
    return false;
  }

  return InflateFromSegment(
      _oShapeA,
      _oShapeB,
      _oV0,
      oBestV1,
      _oConfig,
      _oOutPolytope,
      _v3OutNormal);
}

[[nodiscard]] uint16_t AllocateFaceSlot(SEPAPolytope& _oPolytope) noexcept
{
  if (_oPolytope.m_uFreeFaceCount > 0u)
  {
    --_oPolytope.m_uFreeFaceCount;
    return _oPolytope.m_auFreeFaces[_oPolytope.m_uFreeFaceCount];
  }
  const uint16_t uSlot = static_cast<uint16_t>(_oPolytope.m_uFacePoolHighWater);
  ++_oPolytope.m_uFacePoolHighWater;
  return uSlot;
}

} // namespace

// ============================================================================
// SEPAPolytope
// ============================================================================

bool SEPAPolytope::ContainsVertex(
    const core::math::Vec3& _v3MinkowskiPoint,
    uint32_t _uVertexIdA,
    uint32_t _uVertexIdB,
    float _fEpsilonSq) const noexcept
{
  const bool bHasValidIds =
      (_uVertexIdA != kInvalidSupportVertexId) &&
      (_uVertexIdB != kInvalidSupportVertexId);
  const uint32_t uCount = (m_uVertexCount <= kMaxEPAVertices) ? m_uVertexCount : kMaxEPAVertices;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const SGJKVertex& rVert = m_aVertices[uIdx];
    if (bHasValidIds &&
        (rVert.m_uVertexIdA == _uVertexIdA) &&
        (rVert.m_uVertexIdB == _uVertexIdB))
    {
      return true;
    }
    if (core::math::DistanceSquared(rVert.m_v3Point, _v3MinkowskiPoint) <= _fEpsilonSq)
    {
      return true;
    }
  }
  return false;
}

// ============================================================================
// Low-Level Polytope Initialization & Horizon Primitives
// ============================================================================

bool InitializeEPAPolytope(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKSimplex& _oInitialSimplex,
    const SEPAConfig& _oConfig,
    SEPAPolytope& _oOutPolytope,
    SEPAResult* _pOutEarlyResult) noexcept
{
  _oOutPolytope.Clear();

  if (!_oShapeA.IsValid() ||
      !_oShapeB.IsValid() ||
      !IsValidEPAConfig(_oConfig) ||
      (_oInitialSimplex.m_uCount == 0u) ||
      (_oInitialSimplex.m_uCount > kMaxSimplexVertices))
  {
    if (_pOutEarlyResult != nullptr)
    {
      *_pOutEarlyResult = SEPAResult{};
    }
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < _oInitialSimplex.m_uCount; ++uIdx)
  {
    if (!IsFiniteVertex(_oInitialSimplex.m_aVertices[uIdx]))
    {
      if (_pOutEarlyResult != nullptr)
      {
        *_pOutEarlyResult = SEPAResult{};
      }
      return false;
    }
  }

  // Deduplicate initial simplex vertices into a compact local array.
  SGJKVertex aoUnique[kMaxSimplexVertices];
  uint32_t uUniqueCount = 0u;
  for (uint32_t uIdx = 0u; uIdx < _oInitialSimplex.m_uCount; ++uIdx)
  {
    const SGJKVertex& rCand = _oInitialSimplex.m_aVertices[uIdx];
    bool bDuplicate = false;
    for (uint32_t uPrev = 0u; uPrev < uUniqueCount; ++uPrev)
    {
      if (core::math::DistanceSquared(aoUnique[uPrev].m_v3Point, rCand.m_v3Point) <=
          _oConfig.m_fDuplicateVertexEpsilonSq)
      {
        bDuplicate = true;
        break;
      }
    }
    if (!bDuplicate)
    {
      aoUnique[uUniqueCount] = rCand;
      ++uUniqueCount;
    }
  }

  core::math::Vec3 v3FallbackNormal = kDefaultSeparationNormal;

  if (uUniqueCount == 4u)
  {
    if (BuildTetrahedronPolytope(
            aoUnique[0u],
            aoUnique[1u],
            aoUnique[2u],
            aoUnique[3u],
            _oConfig,
            _oOutPolytope))
    {
      return true;
    }

    // Deflate degenerate/coplanar 4-simplex to the largest-area 3-vertex sub-triangle.
    const uint32_t aauSubTris[4u][3u] = {
        {0u, 1u, 2u},
        {0u, 1u, 3u},
        {0u, 2u, 3u},
        {1u, 2u, 3u},
    };
    uint32_t uBestTri = 0u;
    float fBestAreaSq = 0.0f;
    for (uint32_t uTri = 0u; uTri < 4u; ++uTri)
    {
      const core::math::Vec3 v3A = aoUnique[aauSubTris[uTri][0u]].m_v3Point;
      const core::math::Vec3 v3B = aoUnique[aauSubTris[uTri][1u]].m_v3Point;
      const core::math::Vec3 v3C = aoUnique[aauSubTris[uTri][2u]].m_v3Point;
      const float fAreaSq = core::math::Cross(v3B - v3A, v3C - v3A).LengthSquared();
      if (fAreaSq > fBestAreaSq)
      {
        fBestAreaSq = fAreaSq;
        uBestTri = uTri;
      }
    }

    if (fBestAreaSq > _oConfig.m_fMinFaceAreaEpsilonSq)
    {
      if (InflateFromTriangle(
              _oShapeA,
              _oShapeB,
              aoUnique[aauSubTris[uBestTri][0u]],
              aoUnique[aauSubTris[uBestTri][1u]],
              aoUnique[aauSubTris[uBestTri][2u]],
              _oConfig,
              _oOutPolytope,
              v3FallbackNormal))
      {
        return true;
      }
    }
    else
    {
      // All 4 vertices are collinear; deflate to the longest segment.
      uint32_t uBestA = 0u;
      uint32_t uBestB = 1u;
      float fBestLenSq = 0.0f;
      for (uint32_t uA = 0u; uA < 4u; ++uA)
      {
        for (uint32_t uB = uA + 1u; uB < 4u; ++uB)
        {
          const float fLenSq =
              core::math::DistanceSquared(aoUnique[uA].m_v3Point, aoUnique[uB].m_v3Point);
          if (fLenSq > fBestLenSq)
          {
            fBestLenSq = fLenSq;
            uBestA = uA;
            uBestB = uB;
          }
        }
      }
      if (fBestLenSq > _oConfig.m_fDuplicateVertexEpsilonSq)
      {
        if (InflateFromSegment(
                _oShapeA,
                _oShapeB,
                aoUnique[uBestA],
                aoUnique[uBestB],
                _oConfig,
                _oOutPolytope,
                v3FallbackNormal))
        {
          return true;
        }
      }
      else if (InflateFromPoint(
                   _oShapeA,
                   _oShapeB,
                   aoUnique[0u],
                   _oConfig,
                   _oOutPolytope,
                   v3FallbackNormal))
      {
        return true;
      }
    }
  }
  else if (uUniqueCount == 3u)
  {
    const float fAreaSq = core::math::Cross(
                              aoUnique[1u].m_v3Point - aoUnique[0u].m_v3Point,
                              aoUnique[2u].m_v3Point - aoUnique[0u].m_v3Point)
                              .LengthSquared();
    if (fAreaSq > _oConfig.m_fMinFaceAreaEpsilonSq)
    {
      if (InflateFromTriangle(
              _oShapeA,
              _oShapeB,
              aoUnique[0u],
              aoUnique[1u],
              aoUnique[2u],
              _oConfig,
              _oOutPolytope,
              v3FallbackNormal))
      {
        return true;
      }
    }
    else
    {
      // Collinear 3-simplex: deflate to longest edge.
      const uint32_t aauEdges[3u][2u] = {{0u, 1u}, {0u, 2u}, {1u, 2u}};
      uint32_t uBestEdge = 0u;
      float fBestLenSq = 0.0f;
      for (uint32_t uE = 0u; uE < 3u; ++uE)
      {
        const float fLenSq = core::math::DistanceSquared(
            aoUnique[aauEdges[uE][0u]].m_v3Point,
            aoUnique[aauEdges[uE][1u]].m_v3Point);
        if (fLenSq > fBestLenSq)
        {
          fBestLenSq = fLenSq;
          uBestEdge = uE;
        }
      }
      if (InflateFromSegment(
              _oShapeA,
              _oShapeB,
              aoUnique[aauEdges[uBestEdge][0u]],
              aoUnique[aauEdges[uBestEdge][1u]],
              _oConfig,
              _oOutPolytope,
              v3FallbackNormal))
      {
        return true;
      }
    }
  }
  else if (uUniqueCount == 2u)
  {
    if (InflateFromSegment(
            _oShapeA,
            _oShapeB,
            aoUnique[0u],
            aoUnique[1u],
            _oConfig,
            _oOutPolytope,
            v3FallbackNormal))
    {
      return true;
    }
  }
  else if (uUniqueCount == 1u)
  {
    if (InflateFromPoint(
            _oShapeA,
            _oShapeB,
            aoUnique[0u],
            _oConfig,
            _oOutPolytope,
            v3FallbackNormal))
    {
      return true;
    }
  }

  _oOutPolytope.Clear();
  BuildEarlyResultFromSimplex(
      _oShapeA,
      _oShapeB,
      _oInitialSimplex,
      v3FallbackNormal,
      _oConfig,
      _pOutEarlyResult);
  return false;
}

uint16_t FindClosestEPAFace(const SEPAPolytope& _oPolytope) noexcept
{
  const uint32_t uHighWater =
      (_oPolytope.m_uFacePoolHighWater <= kMaxEPAFaces)
          ? _oPolytope.m_uFacePoolHighWater
          : kMaxEPAFaces;

  uint16_t uBestInsideFace = kInvalidEPAFaceIndex;
  float fBestInsideDist = 0.0f;

  uint16_t uBestFallbackFace = kInvalidEPAFaceIndex;
  float fBestFallbackDistSq = 0.0f;

  for (uint32_t uIdx = 0u; uIdx < uHighWater; ++uIdx)
  {
    const SEPAFace& rFace = _oPolytope.m_aFaces[uIdx];
    if (!rFace.IsActive())
    {
      continue;
    }

    if (rFace.IsOriginProjectionInside())
    {
      if ((uBestInsideFace == kInvalidEPAFaceIndex) ||
          (rFace.m_fPlaneDistance < fBestInsideDist))
      {
        uBestInsideFace = static_cast<uint16_t>(uIdx);
        fBestInsideDist = rFace.m_fPlaneDistance;
      }
    }

    if ((uBestFallbackFace == kInvalidEPAFaceIndex) ||
        (rFace.m_fClosestDistanceSq < fBestFallbackDistSq))
    {
      uBestFallbackFace = static_cast<uint16_t>(uIdx);
      fBestFallbackDistSq = rFace.m_fClosestDistanceSq;
    }
  }

  return (uBestInsideFace != kInvalidEPAFaceIndex) ? uBestInsideFace : uBestFallbackFace;
}

bool ExpandEPAPolytope(
    SEPAPolytope& _oIoPolytope,
    uint16_t _uEntryFaceIndex,
    const SGJKVertex& _oNewVertex,
    SEPAHorizon& _oOutHorizon,
    const SEPAConfig& _oConfig,
    float _fVisibilityEpsilon) noexcept
{
  _oOutHorizon.Clear();

  if (!IsValidEPAConfig(_oConfig) ||
      !std::isfinite(_fVisibilityEpsilon) ||
      !IsFiniteVertex(_oNewVertex) ||
      (_oIoPolytope.m_uVertexCount >= kMaxEPAVertices) ||
      (_uEntryFaceIndex >= _oIoPolytope.m_uFacePoolHighWater) ||
      (_uEntryFaceIndex >= kMaxEPAFaces))
  {
    return false;
  }

  const SEPAFace& rEntryFace = _oIoPolytope.m_aFaces[_uEntryFaceIndex];
  if (!rEntryFace.IsActive())
  {
    return false;
  }

  if (_oIoPolytope.ContainsVertex(
          _oNewVertex.m_v3Point,
          _oNewVertex.m_uVertexIdA,
          _oNewVertex.m_uVertexIdB,
          _oConfig.m_fDuplicateVertexEpsilonSq))
  {
    return false;
  }

  const core::math::Vec3 v3NewPoint = _oNewVertex.m_v3Point;
  const core::math::Vec3 v3EntryV0 =
      _oIoPolytope.m_aVertices[rEntryFace.m_auVertexIndices[0u]].m_v3Point;
  if (core::math::Dot(rEntryFace.m_v3Normal, v3NewPoint - v3EntryV0) <= _fVisibilityEpsilon)
  {
    return false;
  }

  // Allocate a fresh monotonic DFS stamp without clearing the entire face array unless wrapped.
  ++_oIoPolytope.m_uCurrentVisitStamp;
  if (_oIoPolytope.m_uCurrentVisitStamp == 0u)
  {
    const uint32_t uHighWater =
        (_oIoPolytope.m_uFacePoolHighWater <= kMaxEPAFaces)
            ? _oIoPolytope.m_uFacePoolHighWater
            : kMaxEPAFaces;
    for (uint32_t uIdx = 0u; uIdx < uHighWater; ++uIdx)
    {
      _oIoPolytope.m_aFaces[uIdx].m_uVisitedStamp = 0u;
    }
    _oIoPolytope.m_uCurrentVisitStamp = 1u;
  }
  const uint8_t uStamp = _oIoPolytope.m_uCurrentVisitStamp;

  // Phase 1: Read/Stamp only — iterative DFS over twin half-edges in CCW edge order.
  struct SDFSFrame
  {
    uint16_t m_uFaceIndex = kInvalidEPAFaceIndex;
    uint8_t m_uFirstEdge = 0u;
    uint8_t m_uEdgeOffset = 0u;
    uint8_t m_uEdgeLimit = 3u;
  };

  SDFSFrame aoStack[kMaxEPAFaces];
  uint32_t uStackTop = 0u;

  uint16_t auVisibleFaces[kMaxEPAFaces];
  uint32_t uVisibleFaceCount = 0u;

  _oIoPolytope.m_aFaces[_uEntryFaceIndex].m_uVisitedStamp = uStamp;
  auVisibleFaces[uVisibleFaceCount++] = _uEntryFaceIndex;

  aoStack[uStackTop++] = SDFSFrame{_uEntryFaceIndex, 0u, 0u, 3u};

  while (uStackTop > 0u)
  {
    SDFSFrame& rFrame = aoStack[uStackTop - 1u];
    if (rFrame.m_uEdgeOffset >= rFrame.m_uEdgeLimit)
    {
      --uStackTop;
      continue;
    }

    const uint8_t uEdge = static_cast<uint8_t>((rFrame.m_uFirstEdge + rFrame.m_uEdgeOffset) % 3u);
    ++rFrame.m_uEdgeOffset;

    const SEPAFace& rCurFace = _oIoPolytope.m_aFaces[rFrame.m_uFaceIndex];
    const uint16_t uNeighborIdx = rCurFace.m_auAdjacentFaces[uEdge];
    const uint8_t uNeighborEdge = rCurFace.m_auAdjacentEdges[uEdge];

    if ((uNeighborIdx >= _oIoPolytope.m_uFacePoolHighWater) ||
        (uNeighborIdx >= kMaxEPAFaces) ||
        (uNeighborEdge >= 3u) ||
        !_oIoPolytope.m_aFaces[uNeighborIdx].IsActive())
    {
      return false;
    }

    SEPAFace& rNeighbor = _oIoPolytope.m_aFaces[uNeighborIdx];
    if (rNeighbor.m_uVisitedStamp == uStamp)
    {
      continue;
    }

    const core::math::Vec3 v3NeighborV0 =
        _oIoPolytope.m_aVertices[rNeighbor.m_auVertexIndices[0u]].m_v3Point;
    const float fVisOffset = core::math::Dot(rNeighbor.m_v3Normal, v3NewPoint - v3NeighborV0);
    if (fVisOffset > _fVisibilityEpsilon)
    {
      if ((uVisibleFaceCount >= kMaxEPAFaces) || (uStackTop >= kMaxEPAFaces))
      {
        return false;
      }
      rNeighbor.m_uVisitedStamp = uStamp;
      auVisibleFaces[uVisibleFaceCount++] = uNeighborIdx;
      aoStack[uStackTop++] = SDFSFrame{
          uNeighborIdx,
          static_cast<uint8_t>((uNeighborEdge + 1u) % 3u),
          0u,
          2u};
    }
    else
    {
      if (_oOutHorizon.m_uEdgeCount >= kMaxEPAHorizonEdges)
      {
        return false;
      }
      SEPAHorizonEdge& rHorizonEdge = _oOutHorizon.m_aEdges[_oOutHorizon.m_uEdgeCount];
      rHorizonEdge.m_uVertexA = rCurFace.m_auVertexIndices[uEdge];
      rHorizonEdge.m_uVertexB = rCurFace.m_auVertexIndices[(uEdge + 1u) % 3u];
      rHorizonEdge.m_uSurvivingFace = uNeighborIdx;
      rHorizonEdge.m_uSurvivingEdge = uNeighborEdge;
      rHorizonEdge.m_uReserved = 0u;
      ++_oOutHorizon.m_uEdgeCount;
    }
  }

  // Validate horizon cycle cardinality, closed simple loop connectivity, and face budget.
  const uint32_t uHorizonCount = _oOutHorizon.m_uEdgeCount;
  if ((uHorizonCount < 3u) || (uHorizonCount > kMaxEPAHorizonEdges))
  {
    return false;
  }

  const uint32_t uAvailableFaces =
      (kMaxEPAFaces - _oIoPolytope.m_uFacePoolHighWater) +
      _oIoPolytope.m_uFreeFaceCount +
      uVisibleFaceCount;
  if (uAvailableFaces < uHorizonCount)
  {
    return false;
  }

  bool abUsedVertex[kMaxEPAVertices] = {};
  for (uint32_t uIdx = 0u; uIdx < uHorizonCount; ++uIdx)
  {
    const SEPAHorizonEdge& rEdge = _oOutHorizon.m_aEdges[uIdx];
    const SEPAHorizonEdge& rNext = _oOutHorizon.m_aEdges[(uIdx + 1u) % uHorizonCount];
    if ((rEdge.m_uVertexA >= _oIoPolytope.m_uVertexCount) ||
        (rEdge.m_uVertexB >= _oIoPolytope.m_uVertexCount) ||
        (rEdge.m_uVertexB != rNext.m_uVertexA) ||
        abUsedVertex[rEdge.m_uVertexA])
    {
      return false;
    }
    abUsedVertex[rEdge.m_uVertexA] = true;

    // Validate non-degenerate cone triangle geometry before mutating topology.
    const core::math::Vec3 v3A = _oIoPolytope.m_aVertices[rEdge.m_uVertexA].m_v3Point;
    const core::math::Vec3 v3B = _oIoPolytope.m_aVertices[rEdge.m_uVertexB].m_v3Point;
    const core::math::Vec3 v3Cross = core::math::Cross(v3B - v3A, v3NewPoint - v3A);
    const float fAreaSq = v3Cross.LengthSquared();
    if (!std::isfinite(fAreaSq) || (fAreaSq <= _oConfig.m_fMinFaceAreaEpsilonSq))
    {
      return false;
    }
    if (core::math::Dot(v3Cross, v3A - _oIoPolytope.m_v3InteriorPoint) <= 0.0f)
    {
      return false;
    }
  }

  // Phase 2: Atomic commit — append new vertex, recycle visible faces, stitch H cone faces.
  const uint16_t uNewVertexIdx = static_cast<uint16_t>(_oIoPolytope.m_uVertexCount);
  _oIoPolytope.m_aVertices[uNewVertexIdx] = _oNewVertex;
  ++_oIoPolytope.m_uVertexCount;

  for (uint32_t uIdx = 0u; uIdx < uVisibleFaceCount; ++uIdx)
  {
    const uint16_t uFaceIdx = auVisibleFaces[uIdx];
    _oIoPolytope.m_aFaces[uFaceIdx].m_uFlags = EEPAFaceFlags::None;
    _oIoPolytope.m_auFreeFaces[_oIoPolytope.m_uFreeFaceCount] = uFaceIdx;
    ++_oIoPolytope.m_uFreeFaceCount;
    --_oIoPolytope.m_uActiveFaceCount;
  }

  uint16_t auNewFaceIndices[kMaxEPAHorizonEdges];
  for (uint32_t uIdx = 0u; uIdx < uHorizonCount; ++uIdx)
  {
    auNewFaceIndices[uIdx] = AllocateFaceSlot(_oIoPolytope);
  }

  for (uint32_t uIdx = 0u; uIdx < uHorizonCount; ++uIdx)
  {
    const SEPAHorizonEdge& rEdge = _oOutHorizon.m_aEdges[uIdx];
    const uint16_t uFaceIdx = auNewFaceIndices[uIdx];

    SEPAFace& rConeFace = _oIoPolytope.m_aFaces[uFaceIdx];
    (void)BuildEPAFace(
        _oIoPolytope,
        rEdge.m_uVertexA,
        rEdge.m_uVertexB,
        uNewVertexIdx,
        _oConfig.m_fMinFaceAreaEpsilonSq,
        rConeFace);

    // Edge 0 (Va -> Vb) links to the surviving face across the horizon.
    LinkHalfEdgePair(
        _oIoPolytope,
        uFaceIdx,
        0u,
        rEdge.m_uSurvivingFace,
        rEdge.m_uSurvivingEdge);

    // Edge 1 (Vb -> W) links to next cone face's edge 2 (W -> Vb).
    const uint16_t uNextFaceIdx = auNewFaceIndices[(uIdx + 1u) % uHorizonCount];
    rConeFace.m_auAdjacentFaces[1u] = uNextFaceIdx;
    rConeFace.m_auAdjacentEdges[1u] = 2u;

    // Edge 2 (W -> Va) links to previous cone face's edge 1 (Va -> W).
    const uint16_t uPrevFaceIdx = auNewFaceIndices[(uIdx + uHorizonCount - 1u) % uHorizonCount];
    rConeFace.m_auAdjacentFaces[2u] = uPrevFaceIdx;
    rConeFace.m_auAdjacentEdges[2u] = 1u;
  }

  _oIoPolytope.m_uActiveFaceCount += uHorizonCount;
  return true;
}

// ============================================================================
// Core EPA Penetration Depth & Contact Queries
// ============================================================================

SEPAResult ComputeEPA(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKSimplex& _oInitialSimplex,
    const SEPAConfig& _oConfig,
    SEPAPolytope* _pOutDebugPolytope) noexcept
{
  SEPAResult oEarlyResult;
  SEPAPolytope oPolytope;

  if (!InitializeEPAPolytope(
          _oShapeA,
          _oShapeB,
          _oInitialSimplex,
          _oConfig,
          oPolytope,
          &oEarlyResult))
  {
    if (_pOutDebugPolytope != nullptr)
    {
      *_pOutDebugPolytope = oPolytope;
    }
    return oEarlyResult;
  }

  const uint32_t uMaxAllowedIterations = kMaxEPAVertices - 4u;
  uint32_t uMaxIterations = (_oConfig.m_uMaxIterations == 0u) ? 1u : _oConfig.m_uMaxIterations;
  if (uMaxIterations > uMaxAllowedIterations)
  {
    uMaxIterations = uMaxAllowedIterations;
  }

  SEPAHorizon oHorizon;
  uint32_t uIterationsDone = 0u;

  for (uint32_t uIter = 1u; uIter <= uMaxIterations; ++uIter)
  {
    uIterationsDone = uIter;

    const uint16_t uClosestFaceIdx = FindClosestEPAFace(oPolytope);
    if (uClosestFaceIdx == kInvalidEPAFaceIndex)
    {
      if (_pOutDebugPolytope != nullptr)
      {
        *_pOutDebugPolytope = oPolytope;
      }
      return FinalizeResultFromFace(
          oPolytope,
          uClosestFaceIdx,
          EEPAStatus::DegenerateHull,
          uIterationsDone,
          _oConfig);
    }

    const SEPAFace& rClosestFace = oPolytope.m_aFaces[uClosestFaceIdx];
    const core::math::Vec3 v3SearchDir = rClosestFace.m_v3Normal;
    const float fFaceDist = rClosestFace.m_fPlaneDistance;

    const SGJKVertex oNewVertex = ComputeMinkowskiSupport(_oShapeA, _oShapeB, v3SearchDir);
    if (!IsFiniteVertex(oNewVertex))
    {
      if (_pOutDebugPolytope != nullptr)
      {
        *_pOutDebugPolytope = oPolytope;
      }
      return SEPAResult{};
    }

    const float fSupportDist = core::math::Dot(oNewVertex.m_v3Point, v3SearchDir);
    const float fDualityGap = fSupportDist - fFaceDist;
    const float fTolerance = std::fmax(
        _oConfig.m_fAbsoluteConvergenceEpsilon,
        _oConfig.m_fRelativeConvergenceEpsilon * std::fmax(fSupportDist, 0.0f));

    if ((fDualityGap <= fTolerance) ||
        oPolytope.ContainsVertex(
            oNewVertex.m_v3Point,
            oNewVertex.m_uVertexIdA,
            oNewVertex.m_uVertexIdB,
            _oConfig.m_fDuplicateVertexEpsilonSq))
    {
      const EEPAStatus eStatus =
          (fFaceDist <= _oConfig.m_fTouchingEpsilon)
              ? EEPAStatus::Touching
              : EEPAStatus::Converged;
      if (_pOutDebugPolytope != nullptr)
      {
        *_pOutDebugPolytope = oPolytope;
      }
      return FinalizeResultFromFace(
          oPolytope,
          uClosestFaceIdx,
          eStatus,
          uIterationsDone,
          _oConfig);
    }

    if (oPolytope.m_uVertexCount >= kMaxEPAVertices)
    {
      if (_pOutDebugPolytope != nullptr)
      {
        *_pOutDebugPolytope = oPolytope;
      }
      return FinalizeResultFromFace(
          oPolytope,
          uClosestFaceIdx,
          EEPAStatus::PolytopeFull,
          uIterationsDone,
          _oConfig);
    }

    if (!ExpandEPAPolytope(
            oPolytope,
            uClosestFaceIdx,
            oNewVertex,
            oHorizon,
            _oConfig,
            kDefaultEPAVisibilityEpsilon))
    {
      const bool bBufferFull =
          (oHorizon.m_uEdgeCount >= kMaxEPAHorizonEdges) ||
          ((oPolytope.m_uActiveFaceCount + oHorizon.m_uEdgeCount) >= kMaxEPAFaces);
      const EEPAStatus eStatus =
          bBufferFull ? EEPAStatus::PolytopeFull : EEPAStatus::DegenerateHull;
      if (_pOutDebugPolytope != nullptr)
      {
        *_pOutDebugPolytope = oPolytope;
      }
      return FinalizeResultFromFace(
          oPolytope,
          uClosestFaceIdx,
          eStatus,
          uIterationsDone,
          _oConfig);
    }
  }

  const uint16_t uFinalFaceIdx = FindClosestEPAFace(oPolytope);
  if (_pOutDebugPolytope != nullptr)
  {
    *_pOutDebugPolytope = oPolytope;
  }
  return FinalizeResultFromFace(
      oPolytope,
      uFinalFaceIdx,
      EEPAStatus::MaxIterations,
      uIterationsDone,
      _oConfig);
}

SEPAResult ComputeEPA(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKResult& _oGJKResult,
    const SEPAConfig& _oConfig,
    SEPAPolytope* _pOutDebugPolytope) noexcept
{
  if (_oGJKResult.m_eStatus == EGJKStatus::InvalidInput)
  {
    return SEPAResult{};
  }

  if (!_oGJKResult.m_bIntersecting)
  {
    SEPAResult oRes;
    oRes.m_eStatus = EEPAStatus::NotIntersecting;
    oRes.m_bValid = false;
    return oRes;
  }

  return ComputeEPA(
      _oShapeA,
      _oShapeB,
      _oGJKResult.m_oSimplex,
      _oConfig,
      _pOutDebugPolytope);
}

SEPAResult ComputePenetrationGJKEPA(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  const SGJKResult oGJK = IntersectGJK(_oShapeA, _oShapeB, _oGJKConfig);
  return ComputeEPA(_oShapeA, _oShapeB, oGJK, _oEPAConfig);
}

SEPAResult ComputePenetrationGJKEPA(
    const SConvexHullView& _oHullA,
    const SConvexHullView& _oHullB,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  const SConvexSupportProxy oProxyA = MakeSupportProxy(_oHullA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(_oHullB);
  return ComputePenetrationGJKEPA(oProxyA, oProxyB, _oGJKConfig, _oEPAConfig);
}

SEPAResult ComputePenetrationGJKEPA(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  const STransformedConvexHull oTransformedA(_oHullA, _oTransformA);
  const STransformedConvexHull oTransformedB(_oHullB, _oTransformB);
  const SConvexSupportProxy oProxyA = MakeSupportProxy(oTransformedA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(oTransformedB);
  return ComputePenetrationGJKEPA(oProxyA, oProxyB, _oGJKConfig, _oEPAConfig);
}

SEPAResult ComputePenetrationGJKEPA(
    const SConvexHull& _oHullA,
    const SConvexHull& _oHullB,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  const SConvexSupportProxy oProxyA = MakeSupportProxy(_oHullA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(_oHullB);
  return ComputePenetrationGJKEPA(oProxyA, oProxyB, _oGJKConfig, _oEPAConfig);
}

SEPAResult ComputePenetrationGJKEPA(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  return ComputePenetrationGJKEPA(
      _oHullA.GetView(),
      _oTransformA,
      _oHullB.GetView(),
      _oTransformB,
      _oGJKConfig,
      _oEPAConfig);
}

SEPAResult ComputePenetrationGJKEPA(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SCollisionPrimitive& _oPrimitiveB,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  const STransformedConvexHull oTransformedA(_oHullA, _oTransformA);
  const SConvexSupportProxy oProxyA = MakeSupportProxy(oTransformedA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(_oPrimitiveB);
  return ComputePenetrationGJKEPA(oProxyA, oProxyB, _oGJKConfig, _oEPAConfig);
}

SEPAResult ComputePenetrationGJKEPA(
    const SCollisionPrimitive& _oPrimitiveA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  const STransformedConvexHull oTransformedB(_oHullB, _oTransformB);
  const SConvexSupportProxy oProxyA = MakeSupportProxy(_oPrimitiveA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(oTransformedB);
  return ComputePenetrationGJKEPA(oProxyA, oProxyB, _oGJKConfig, _oEPAConfig);
}

// ============================================================================
// Narrowphase SContactManifold Integration
// ============================================================================

bool PopulateManifoldFromEPA(
    const SEPAResult& _oEPAResult,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();
  if (!_oEPAResult.m_bValid)
  {
    return false;
  }

  _oOutManifold.m_v3Normal = _oEPAResult.m_v3Normal;
  const SContactPoint oPoint(
      _oEPAResult.m_v3ContactPointA,
      _oEPAResult.m_v3ContactPointB,
      _oEPAResult.m_v3WorldContactPoint,
      _oEPAResult.m_fPenetrationDepth,
      _oEPAResult.m_uFeatureId);
  return _oOutManifold.AddPoint(oPoint);
}

bool TestConvexSupportPair(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  _oOutManifold.Clear();
  const SEPAResult oEPA = ComputePenetrationGJKEPA(_oShapeA, _oShapeB, _oGJKConfig, _oEPAConfig);
  return PopulateManifoldFromEPA(oEPA, _oOutManifold);
}

bool TestConvexHullPair(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  _oOutManifold.Clear();
  const SEPAResult oEPA = ComputePenetrationGJKEPA(
      _oHullA,
      _oTransformA,
      _oHullB,
      _oTransformB,
      _oGJKConfig,
      _oEPAConfig);
  return PopulateManifoldFromEPA(oEPA, _oOutManifold);
}

bool TestConvexHullPair(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  return TestConvexHullPair(
      _oHullA.GetView(),
      _oTransformA,
      _oHullB.GetView(),
      _oTransformB,
      _oOutManifold,
      _oGJKConfig,
      _oEPAConfig);
}

bool TestConvexHullPrimitive(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SCollisionPrimitive& _oPrimitiveB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  _oOutManifold.Clear();
  const SEPAResult oEPA = ComputePenetrationGJKEPA(
      _oHullA,
      _oTransformA,
      _oPrimitiveB,
      _oGJKConfig,
      _oEPAConfig);
  return PopulateManifoldFromEPA(oEPA, _oOutManifold);
}

bool TestPrimitiveConvexHull(
    const SCollisionPrimitive& _oPrimitiveA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    SContactManifold& _oOutManifold,
    const SGJKConfig& _oGJKConfig,
    const SEPAConfig& _oEPAConfig) noexcept
{
  _oOutManifold.Clear();
  const SEPAResult oEPA = ComputePenetrationGJKEPA(
      _oPrimitiveA,
      _oHullB,
      _oTransformB,
      _oGJKConfig,
      _oEPAConfig);
  return PopulateManifoldFromEPA(oEPA, _oOutManifold);
}

} // namespace physics
