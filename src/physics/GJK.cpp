#include "physics/GJK.h"

#include <cmath>

namespace physics
{

namespace
{

constexpr float kSimplexDegenerateEpsilon = 1.0e-12f;

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _v3Vec) noexcept
{
  return std::isfinite(_v3Vec.m_fX) &&
         std::isfinite(_v3Vec.m_fY) &&
         std::isfinite(_v3Vec.m_fZ);
}

[[nodiscard]] bool IsValidGJKConfig(const SGJKConfig& _oConfig) noexcept
{
  return std::isfinite(_oConfig.m_fIntersectionEpsilonSq) &&
         (_oConfig.m_fIntersectionEpsilonSq >= 0.0f) &&
         std::isfinite(_oConfig.m_fRelativeProgressEpsilon) &&
         (_oConfig.m_fRelativeProgressEpsilon >= 0.0f) &&
         std::isfinite(_oConfig.m_fDuplicatePointEpsilonSq) &&
         (_oConfig.m_fDuplicatePointEpsilonSq >= 0.0f);
}

[[nodiscard]] core::math::Vec3 SafeNormalizeDirection(
    const core::math::Vec3& _v3Direction) noexcept
{
  const float fLenSq = _v3Direction.LengthSquared();
  if (!std::isfinite(fLenSq) || (fLenSq <= kDegenerateAxisEpsilonSq))
  {
    return kDefaultSeparationNormal;
  }
  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  return _v3Direction * fInvLen;
}

void SolveSimplex1(
    SGJKSimplex& _oIoSimplex,
    core::math::Vec3& _v3OutClosest) noexcept
{
  _oIoSimplex.m_uCount = 1u;
  _oIoSimplex.m_aVertices[0u].m_fBarycentric = 1.0f;
  _v3OutClosest = _oIoSimplex.m_aVertices[0u].m_v3Point;
}

void SolveSimplex2(
    SGJKSimplex& _oIoSimplex,
    core::math::Vec3& _v3OutClosest) noexcept
{
  const SGJKVertex oVertA = _oIoSimplex.m_aVertices[0u];
  const SGJKVertex oVertB = _oIoSimplex.m_aVertices[1u];
  const core::math::Vec3 v3A = oVertA.m_v3Point;
  const core::math::Vec3 v3B = oVertB.m_v3Point;
  const core::math::Vec3 v3AB = v3B - v3A;
  const float fLenSq = v3AB.LengthSquared();

  if (fLenSq <= kSimplexDegenerateEpsilon)
  {
    if (v3B.LengthSquared() < v3A.LengthSquared())
    {
      _oIoSimplex.m_aVertices[0u] = oVertB;
    }
    SolveSimplex1(_oIoSimplex, _v3OutClosest);
    return;
  }

  const float fT = -core::math::Dot(v3A, v3AB) / fLenSq;
  if (fT <= 0.0f)
  {
    _oIoSimplex.m_aVertices[0u] = oVertA;
    SolveSimplex1(_oIoSimplex, _v3OutClosest);
    return;
  }
  if (fT >= 1.0f)
  {
    _oIoSimplex.m_aVertices[0u] = oVertB;
    SolveSimplex1(_oIoSimplex, _v3OutClosest);
    return;
  }

  _oIoSimplex.m_uCount = 2u;
  _oIoSimplex.m_aVertices[0u] = oVertA;
  _oIoSimplex.m_aVertices[1u] = oVertB;
  _oIoSimplex.m_aVertices[0u].m_fBarycentric = 1.0f - fT;
  _oIoSimplex.m_aVertices[1u].m_fBarycentric = fT;
  _v3OutClosest = v3A + (v3AB * fT);
}

void SolveDegenerateTriangleFallback(
    const SGJKVertex& _oVertA,
    const SGJKVertex& _oVertB,
    const SGJKVertex& _oVertC,
    SGJKSimplex& _oOutSimplex,
    core::math::Vec3& _v3OutClosest) noexcept
{
  const SGJKVertex aoEdges[3u][2u] = {
      {_oVertA, _oVertB},
      {_oVertA, _oVertC},
      {_oVertB, _oVertC},
  };

  float fBestDistSq = 0.0f;
  bool bHasBest = false;

  for (uint32_t uEdge = 0u; uEdge < 3u; ++uEdge)
  {
    SGJKSimplex oCandidate;
    oCandidate.m_uCount = 2u;
    oCandidate.m_aVertices[0u] = aoEdges[uEdge][0u];
    oCandidate.m_aVertices[1u] = aoEdges[uEdge][1u];

    core::math::Vec3 v3Closest = core::math::Vec3::Zero();
    SolveSimplex2(oCandidate, v3Closest);

    const float fDistSq = v3Closest.LengthSquared();
    if (!bHasBest || (fDistSq < fBestDistSq))
    {
      bHasBest = true;
      fBestDistSq = fDistSq;
      _oOutSimplex = oCandidate;
      _v3OutClosest = v3Closest;
    }
  }
}

void SolveSimplex3(
    SGJKSimplex& _oIoSimplex,
    core::math::Vec3& _v3OutClosest) noexcept
{
  const SGJKVertex oVertA = _oIoSimplex.m_aVertices[0u];
  const SGJKVertex oVertB = _oIoSimplex.m_aVertices[1u];
  const SGJKVertex oVertC = _oIoSimplex.m_aVertices[2u];

  const core::math::Vec3 v3A = oVertA.m_v3Point;
  const core::math::Vec3 v3B = oVertB.m_v3Point;
  const core::math::Vec3 v3C = oVertC.m_v3Point;

  const core::math::Vec3 v3AB = v3B - v3A;
  const core::math::Vec3 v3AC = v3C - v3A;
  const core::math::Vec3 v3AP = -v3A;

  // Voronoi region of vertex A.
  const float fD1 = core::math::Dot(v3AB, v3AP);
  const float fD2 = core::math::Dot(v3AC, v3AP);
  if ((fD1 <= 0.0f) && (fD2 <= 0.0f))
  {
    _oIoSimplex.m_aVertices[0u] = oVertA;
    SolveSimplex1(_oIoSimplex, _v3OutClosest);
    return;
  }

  // Voronoi region of vertex B.
  const core::math::Vec3 v3BP = -v3B;
  const float fD3 = core::math::Dot(v3AB, v3BP);
  const float fD4 = core::math::Dot(v3AC, v3BP);
  if ((fD3 >= 0.0f) && (fD4 <= fD3))
  {
    _oIoSimplex.m_aVertices[0u] = oVertB;
    SolveSimplex1(_oIoSimplex, _v3OutClosest);
    return;
  }

  // Voronoi region of edge AB.
  const float fVc = (fD1 * fD4) - (fD3 * fD2);
  if ((fVc <= 0.0f) && (fD1 >= 0.0f) && (fD3 <= 0.0f))
  {
    const float fDenom = fD1 - fD3;
    if (fDenom > kSimplexDegenerateEpsilon)
    {
      const float fV = fD1 / fDenom;
      _oIoSimplex.m_uCount = 2u;
      _oIoSimplex.m_aVertices[0u] = oVertA;
      _oIoSimplex.m_aVertices[1u] = oVertB;
      _oIoSimplex.m_aVertices[0u].m_fBarycentric = 1.0f - fV;
      _oIoSimplex.m_aVertices[1u].m_fBarycentric = fV;
      _v3OutClosest = v3A + (v3AB * fV);
      return;
    }
    _oIoSimplex.m_uCount = 2u;
    _oIoSimplex.m_aVertices[0u] = oVertA;
    _oIoSimplex.m_aVertices[1u] = oVertB;
    SolveSimplex2(_oIoSimplex, _v3OutClosest);
    return;
  }

  // Voronoi region of vertex C.
  const core::math::Vec3 v3CP = -v3C;
  const float fD5 = core::math::Dot(v3AB, v3CP);
  const float fD6 = core::math::Dot(v3AC, v3CP);
  if ((fD6 >= 0.0f) && (fD5 <= fD6))
  {
    _oIoSimplex.m_aVertices[0u] = oVertC;
    SolveSimplex1(_oIoSimplex, _v3OutClosest);
    return;
  }

  // Voronoi region of edge AC.
  const float fVb = (fD5 * fD2) - (fD1 * fD6);
  if ((fVb <= 0.0f) && (fD2 >= 0.0f) && (fD6 <= 0.0f))
  {
    const float fDenom = fD2 - fD6;
    if (fDenom > kSimplexDegenerateEpsilon)
    {
      const float fW = fD2 / fDenom;
      _oIoSimplex.m_uCount = 2u;
      _oIoSimplex.m_aVertices[0u] = oVertA;
      _oIoSimplex.m_aVertices[1u] = oVertC;
      _oIoSimplex.m_aVertices[0u].m_fBarycentric = 1.0f - fW;
      _oIoSimplex.m_aVertices[1u].m_fBarycentric = fW;
      _v3OutClosest = v3A + (v3AC * fW);
      return;
    }
    _oIoSimplex.m_uCount = 2u;
    _oIoSimplex.m_aVertices[0u] = oVertA;
    _oIoSimplex.m_aVertices[1u] = oVertC;
    SolveSimplex2(_oIoSimplex, _v3OutClosest);
    return;
  }

  // Voronoi region of edge BC.
  const float fVa = (fD3 * fD6) - (fD5 * fD4);
  if ((fVa <= 0.0f) && ((fD4 - fD3) >= 0.0f) && ((fD5 - fD6) >= 0.0f))
  {
    const float fNum = fD4 - fD3;
    const float fDenom = fNum + (fD5 - fD6);
    if (fDenom > kSimplexDegenerateEpsilon)
    {
      const float fW = fNum / fDenom;
      _oIoSimplex.m_uCount = 2u;
      _oIoSimplex.m_aVertices[0u] = oVertB;
      _oIoSimplex.m_aVertices[1u] = oVertC;
      _oIoSimplex.m_aVertices[0u].m_fBarycentric = 1.0f - fW;
      _oIoSimplex.m_aVertices[1u].m_fBarycentric = fW;
      _v3OutClosest = v3B + ((v3C - v3B) * fW);
      return;
    }
    _oIoSimplex.m_uCount = 2u;
    _oIoSimplex.m_aVertices[0u] = oVertB;
    _oIoSimplex.m_aVertices[1u] = oVertC;
    SolveSimplex2(_oIoSimplex, _v3OutClosest);
    return;
  }

  // Interior of triangle face ABC (guard against collinear degenerate triangles).
  const float fSum = fVa + fVb + fVc;
  const float fAreaSq = core::math::Cross(v3AB, v3AC).LengthSquared();
  if ((fSum <= kSimplexDegenerateEpsilon) || (fAreaSq <= kSimplexDegenerateEpsilon))
  {
    SolveDegenerateTriangleFallback(oVertA, oVertB, oVertC, _oIoSimplex, _v3OutClosest);
    return;
  }

  const float fInvSum = 1.0f / fSum;
  const float fWeightA = fVa * fInvSum;
  const float fWeightB = fVb * fInvSum;
  const float fWeightC = fVc * fInvSum;

  _oIoSimplex.m_uCount = 3u;
  _oIoSimplex.m_aVertices[0u] = oVertA;
  _oIoSimplex.m_aVertices[1u] = oVertB;
  _oIoSimplex.m_aVertices[2u] = oVertC;
  _oIoSimplex.m_aVertices[0u].m_fBarycentric = fWeightA;
  _oIoSimplex.m_aVertices[1u].m_fBarycentric = fWeightB;
  _oIoSimplex.m_aVertices[2u].m_fBarycentric = fWeightC;
  _v3OutClosest = (v3A * fWeightA) + (v3B * fWeightB) + (v3C * fWeightC);
}

[[nodiscard]] bool IsOriginOutsideFace(
    const core::math::Vec3& _v3P0,
    const core::math::Vec3& _v3P1,
    const core::math::Vec3& _v3P2,
    const core::math::Vec3& _v3Opposite) noexcept
{
  const core::math::Vec3 v3Normal = core::math::Cross(_v3P1 - _v3P0, _v3P2 - _v3P0);
  const float fSignOrigin = core::math::Dot(-_v3P0, v3Normal);
  const float fSignOpp = core::math::Dot(_v3Opposite - _v3P0, v3Normal);
  return (fSignOrigin * fSignOpp) < 0.0f;
}

void FinalizeSeparatedResult(
    SGJKResult& _oIoResult,
    EGJKStatus _eStatus,
    const core::math::Vec3& _v3FallbackSeparatingAxis) noexcept
{
  core::math::Vec3 v3ClosestMinkowski = core::math::Vec3::Zero();
  _oIoResult.m_oSimplex.ComputeWitnessPoints(
      v3ClosestMinkowski,
      _oIoResult.m_v3ClosestPointA,
      _oIoResult.m_v3ClosestPointB);

  _oIoResult.m_fDistanceSquared = v3ClosestMinkowski.LengthSquared();
  if (_oIoResult.m_fDistanceSquared > kDegenerateAxisEpsilonSq)
  {
    _oIoResult.m_v3SeparatingAxis = SafeNormalizeDirection(-v3ClosestMinkowski);
  }
  else
  {
    _oIoResult.m_v3SeparatingAxis = SafeNormalizeDirection(_v3FallbackSeparatingAxis);
  }
  _oIoResult.m_eStatus = _eStatus;
  _oIoResult.m_bIntersecting = false;
}

void FinalizeIntersectingResult(
    SGJKResult& _oIoResult,
    EGJKStatus _eStatus) noexcept
{
  core::math::Vec3 v3ClosestMinkowski = core::math::Vec3::Zero();
  _oIoResult.m_oSimplex.ComputeWitnessPoints(
      v3ClosestMinkowski,
      _oIoResult.m_v3ClosestPointA,
      _oIoResult.m_v3ClosestPointB);

  _oIoResult.m_fDistanceSquared = 0.0f;
  _oIoResult.m_v3SeparatingAxis = core::math::Vec3::Zero();
  _oIoResult.m_eStatus = _eStatus;
  _oIoResult.m_bIntersecting = true;
}

} // namespace

// ============================================================================
// SGJKSimplex
// ============================================================================

bool SGJKSimplex::ContainsSupportPair(
    uint32_t _uVertexIdA,
    uint32_t _uVertexIdB) const noexcept
{
  if ((_uVertexIdA == kInvalidSupportVertexId) || (_uVertexIdB == kInvalidSupportVertexId))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < m_uCount; ++uIdx)
  {
    if ((m_aVertices[uIdx].m_uVertexIdA == _uVertexIdA) &&
        (m_aVertices[uIdx].m_uVertexIdB == _uVertexIdB))
    {
      return true;
    }
  }
  return false;
}

bool SGJKSimplex::ContainsPointApprox(
    const core::math::Vec3& _v3Point,
    float _fEpsilonSq) const noexcept
{
  for (uint32_t uIdx = 0u; uIdx < m_uCount; ++uIdx)
  {
    if (core::math::DistanceSquared(m_aVertices[uIdx].m_v3Point, _v3Point) <= _fEpsilonSq)
    {
      return true;
    }
  }
  return false;
}

void SGJKSimplex::ComputeWitnessPoints(
    core::math::Vec3& _v3OutClosestMinkowski,
    core::math::Vec3& _v3OutClosestPointA,
    core::math::Vec3& _v3OutClosestPointB) const noexcept
{
  _v3OutClosestMinkowski = core::math::Vec3::Zero();
  _v3OutClosestPointA = core::math::Vec3::Zero();
  _v3OutClosestPointB = core::math::Vec3::Zero();

  for (uint32_t uIdx = 0u; uIdx < m_uCount; ++uIdx)
  {
    const SGJKVertex& rVertex = m_aVertices[uIdx];
    const float fW = rVertex.m_fBarycentric;
    _v3OutClosestMinkowski += rVertex.m_v3Point * fW;
    _v3OutClosestPointA += rVertex.m_v3SupportA * fW;
    _v3OutClosestPointB += rVertex.m_v3SupportB * fW;
  }
}

// ============================================================================
// Minkowski & Voronoi Primitives
// ============================================================================

SGJKVertex ComputeMinkowskiSupport(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const core::math::Vec3& _v3Direction) noexcept
{
  uint32_t uVertexIdA = kInvalidSupportVertexId;
  uint32_t uVertexIdB = kInvalidSupportVertexId;
  const core::math::Vec3 v3SupportA = _oShapeA.ComputeSupport(_v3Direction, &uVertexIdA);
  const core::math::Vec3 v3SupportB = _oShapeB.ComputeSupport(-_v3Direction, &uVertexIdB);
  return SGJKVertex(v3SupportA, v3SupportB, uVertexIdA, uVertexIdB, 0.0f);
}

void SolveSimplexClosestToOrigin(
    SGJKSimplex& _oIoSimplex,
    core::math::Vec3& _v3OutClosestToOrigin,
    bool& _bOutContainsOrigin,
    float _fOriginEpsilonSq) noexcept
{
  const float fEpsSq =
      (std::isfinite(_fOriginEpsilonSq) && (_fOriginEpsilonSq >= 0.0f))
          ? _fOriginEpsilonSq
          : kDefaultGJKIntersectionEpsilonSq;

  _v3OutClosestToOrigin = core::math::Vec3::Zero();
  _bOutContainsOrigin = false;

  if (_oIoSimplex.m_uCount == 0u)
  {
    return;
  }

  if (_oIoSimplex.m_uCount == 1u)
  {
    SolveSimplex1(_oIoSimplex, _v3OutClosestToOrigin);
    _bOutContainsOrigin = (_v3OutClosestToOrigin.LengthSquared() <= fEpsSq);
    return;
  }

  if (_oIoSimplex.m_uCount == 2u)
  {
    SolveSimplex2(_oIoSimplex, _v3OutClosestToOrigin);
    _bOutContainsOrigin = (_v3OutClosestToOrigin.LengthSquared() <= fEpsSq);
    return;
  }

  if (_oIoSimplex.m_uCount == 3u)
  {
    SolveSimplex3(_oIoSimplex, _v3OutClosestToOrigin);
    _bOutContainsOrigin = (_v3OutClosestToOrigin.LengthSquared() <= fEpsSq);
    return;
  }

  // 4-vertex tetrahedron case:
  const SGJKVertex oVertA = _oIoSimplex.m_aVertices[0u];
  const SGJKVertex oVertB = _oIoSimplex.m_aVertices[1u];
  const SGJKVertex oVertC = _oIoSimplex.m_aVertices[2u];
  const SGJKVertex oVertD = _oIoSimplex.m_aVertices[3u];

  const core::math::Vec3 v3A = oVertA.m_v3Point;
  const core::math::Vec3 v3B = oVertB.m_v3Point;
  const core::math::Vec3 v3C = oVertC.m_v3Point;
  const core::math::Vec3 v3D = oVertD.m_v3Point;

  const float fDet = core::math::Dot(v3B - v3A, core::math::Cross(v3C - v3A, v3D - v3A));
  const bool bNonDegenerate = std::fabs(fDet) > kSimplexDegenerateEpsilon;

  bool abTestFace[4u] = {true, true, true, true};
  if (bNonDegenerate)
  {
    abTestFace[0u] = IsOriginOutsideFace(v3A, v3B, v3C, v3D);
    abTestFace[1u] = IsOriginOutsideFace(v3A, v3C, v3D, v3B);
    abTestFace[2u] = IsOriginOutsideFace(v3A, v3D, v3B, v3C);
    abTestFace[3u] = IsOriginOutsideFace(v3B, v3C, v3D, v3A);

    if (!abTestFace[0u] && !abTestFace[1u] && !abTestFace[2u] && !abTestFace[3u])
    {
      // Origin lies inside or on the boundary of the non-degenerate tetrahedron.
      // Preserve all 4 vertices for direct EPA polytope handoff (F4-03b).
      const float fInvDet = 1.0f / fDet;
      float fWa = core::math::Dot(v3B, core::math::Cross(v3C, v3D)) * fInvDet;
      float fWb = -core::math::Dot(v3A, core::math::Cross(v3C, v3D)) * fInvDet;
      float fWc = core::math::Dot(v3A, core::math::Cross(v3B, v3D)) * fInvDet;
      float fWd = -core::math::Dot(v3A, core::math::Cross(v3B, v3C)) * fInvDet;

      fWa = core::math::Clamp(fWa, 0.0f, 1.0f);
      fWb = core::math::Clamp(fWb, 0.0f, 1.0f);
      fWc = core::math::Clamp(fWc, 0.0f, 1.0f);
      fWd = core::math::Clamp(fWd, 0.0f, 1.0f);
      const float fWeightSum = fWa + fWb + fWc + fWd;
      if (fWeightSum > kSimplexDegenerateEpsilon)
      {
        const float fInvSum = 1.0f / fWeightSum;
        fWa *= fInvSum;
        fWb *= fInvSum;
        fWc *= fInvSum;
        fWd *= fInvSum;
      }
      else
      {
        fWa = 0.25f;
        fWb = 0.25f;
        fWc = 0.25f;
        fWd = 0.25f;
      }

      _oIoSimplex.m_uCount = 4u;
      _oIoSimplex.m_aVertices[0u].m_fBarycentric = fWa;
      _oIoSimplex.m_aVertices[1u].m_fBarycentric = fWb;
      _oIoSimplex.m_aVertices[2u].m_fBarycentric = fWc;
      _oIoSimplex.m_aVertices[3u].m_fBarycentric = fWd;
      _v3OutClosestToOrigin = core::math::Vec3::Zero();
      _bOutContainsOrigin = true;
      return;
    }
  }

  // Evaluate candidate faces and keep the reduced sub-simplex closest to the origin.
  const SGJKVertex aoFaces[4u][3u] = {
      {oVertA, oVertB, oVertC},
      {oVertA, oVertC, oVertD},
      {oVertA, oVertD, oVertB},
      {oVertB, oVertC, oVertD},
  };

  SGJKSimplex oBestSimplex;
  core::math::Vec3 v3BestClosest = core::math::Vec3::Zero();
  float fBestDistSq = 0.0f;
  bool bHasBest = false;

  for (uint32_t uFace = 0u; uFace < 4u; ++uFace)
  {
    if (!abTestFace[uFace])
    {
      continue;
    }

    SGJKSimplex oCandidate;
    oCandidate.m_uCount = 3u;
    oCandidate.m_aVertices[0u] = aoFaces[uFace][0u];
    oCandidate.m_aVertices[1u] = aoFaces[uFace][1u];
    oCandidate.m_aVertices[2u] = aoFaces[uFace][2u];

    core::math::Vec3 v3Closest = core::math::Vec3::Zero();
    SolveSimplex3(oCandidate, v3Closest);

    const float fDistSq = v3Closest.LengthSquared();
    if (!bHasBest || (fDistSq < fBestDistSq))
    {
      bHasBest = true;
      fBestDistSq = fDistSq;
      oBestSimplex = oCandidate;
      v3BestClosest = v3Closest;
    }
  }

  _oIoSimplex = oBestSimplex;
  _v3OutClosestToOrigin = v3BestClosest;
  _bOutContainsOrigin = (fBestDistSq <= fEpsSq);
}

// ============================================================================
// GJK Queries
// ============================================================================

SGJKResult IntersectGJK(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB,
    const SGJKConfig& _oConfig) noexcept
{
  SGJKResult oResult;
  if (!_oShapeA.IsValid() || !_oShapeB.IsValid() || !IsValidGJKConfig(_oConfig))
  {
    return oResult;
  }

  const uint32_t uMaxIterations =
      (_oConfig.m_uMaxIterations == 0u) ? 1u : _oConfig.m_uMaxIterations;
  const float fIntersectEpsSq = _oConfig.m_fIntersectionEpsilonSq;
  const float fIntersectEps = std::sqrt(fIntersectEpsSq);

  // Initial search direction: CenterB - CenterA (points from Center(A - B) toward origin).
  core::math::Vec3 v3SearchDir = _oShapeB.m_v3Center - _oShapeA.m_v3Center;
  if (v3SearchDir.LengthSquared() <= kDegenerateAxisEpsilonSq)
  {
    v3SearchDir = kDefaultSeparationNormal;
  }

  const SGJKVertex oInitialVertex = ComputeMinkowskiSupport(_oShapeA, _oShapeB, v3SearchDir);
  if (!IsFiniteVec3(oInitialVertex.m_v3Point) ||
      !IsFiniteVec3(oInitialVertex.m_v3SupportA) ||
      !IsFiniteVec3(oInitialVertex.m_v3SupportB))
  {
    return oResult;
  }

  oResult.m_oSimplex.PushVertex(oInitialVertex);
  oResult.m_oSimplex.m_aVertices[0u].m_fBarycentric = 1.0f;

  core::math::Vec3 v3Closest = oInitialVertex.m_v3Point;
  float fClosestDistSq = v3Closest.LengthSquared();

  if (fClosestDistSq <= fIntersectEpsSq)
  {
    oResult.m_uIterations = 1u;
    FinalizeIntersectingResult(oResult, EGJKStatus::Intersecting);
    return oResult;
  }

  if (!_oConfig.m_bComputeClosestPoints)
  {
    const float fDirLen = std::sqrt(v3SearchDir.LengthSquared());
    const float fDotWD = core::math::Dot(oInitialVertex.m_v3Point, v3SearchDir);
    if (fDotWD < (-fIntersectEps * fDirLen))
    {
      oResult.m_uIterations = 1u;
      FinalizeSeparatedResult(oResult, EGJKStatus::Separated, v3SearchDir);
      return oResult;
    }
  }

  v3SearchDir = -v3Closest;

  for (uint32_t uIter = 1u; uIter <= uMaxIterations; ++uIter)
  {
    oResult.m_uIterations = uIter;

    const SGJKVertex oNewVertex = ComputeMinkowskiSupport(_oShapeA, _oShapeB, v3SearchDir);
    if (!IsFiniteVec3(oNewVertex.m_v3Point) ||
        !IsFiniteVec3(oNewVertex.m_v3SupportA) ||
        !IsFiniteVec3(oNewVertex.m_v3SupportB))
    {
      oResult = SGJKResult{};
      return oResult;
    }

    const core::math::Vec3 v3W = oNewVertex.m_v3Point;
    const float fDotWD = core::math::Dot(v3W, v3SearchDir);

    // Fast exit on strict separating hyperplane when closest points are not requested.
    if (!_oConfig.m_bComputeClosestPoints)
    {
      const float fDirLen = std::sqrt(v3SearchDir.LengthSquared());
      if (fDotWD < (-fIntersectEps * fDirLen))
      {
        FinalizeSeparatedResult(oResult, EGJKStatus::Separated, v3SearchDir);
        return oResult;
      }
    }

    // Frank-Wolfe / van den Bergen relative duality-gap convergence check.
    // Since v3SearchDir == -v3Closest, Dot(v3Closest, v3W) == -fDotWD.
    const float fDualityGap = fClosestDistSq + fDotWD;
    if (fDualityGap <= (_oConfig.m_fRelativeProgressEpsilon * fClosestDistSq))
    {
      if (fClosestDistSq <= fIntersectEpsSq)
      {
        FinalizeIntersectingResult(oResult, EGJKStatus::Intersecting);
      }
      else
      {
        FinalizeSeparatedResult(oResult, EGJKStatus::Separated, v3SearchDir);
      }
      return oResult;
    }

    // Detect duplicate support pair or duplicate Minkowski vertex to prevent cycling.
    if (oResult.m_oSimplex.ContainsSupportPair(
            oNewVertex.m_uVertexIdA,
            oNewVertex.m_uVertexIdB) ||
        oResult.m_oSimplex.ContainsPointApprox(v3W, _oConfig.m_fDuplicatePointEpsilonSq))
    {
      if (fClosestDistSq <= fIntersectEpsSq)
      {
        FinalizeIntersectingResult(oResult, EGJKStatus::Intersecting);
      }
      else
      {
        FinalizeSeparatedResult(oResult, EGJKStatus::DegenerateSimplex, v3SearchDir);
      }
      return oResult;
    }

    if (!oResult.m_oSimplex.PushVertex(oNewVertex))
    {
      FinalizeSeparatedResult(oResult, EGJKStatus::DegenerateSimplex, v3SearchDir);
      return oResult;
    }

    bool bContainsOrigin = false;
    core::math::Vec3 v3NextClosest = core::math::Vec3::Zero();
    SolveSimplexClosestToOrigin(
        oResult.m_oSimplex,
        v3NextClosest,
        bContainsOrigin,
        fIntersectEpsSq);

    if (bContainsOrigin)
    {
      FinalizeIntersectingResult(oResult, EGJKStatus::Intersecting);
      return oResult;
    }

    v3Closest = v3NextClosest;
    fClosestDistSq = v3Closest.LengthSquared();

    if (fClosestDistSq <= fIntersectEpsSq)
    {
      FinalizeIntersectingResult(oResult, EGJKStatus::Intersecting);
      return oResult;
    }

    v3SearchDir = -v3Closest;
  }

  // Iteration budget exhausted: resolve conservatively from best simplex distance.
  if (fClosestDistSq <= fIntersectEpsSq)
  {
    FinalizeIntersectingResult(oResult, EGJKStatus::MaxIterations);
  }
  else
  {
    FinalizeSeparatedResult(oResult, EGJKStatus::MaxIterations, v3SearchDir);
  }
  return oResult;
}

SGJKResult IntersectGJK(
    const SConvexHullView& _oHullA,
    const SConvexHullView& _oHullB,
    const SGJKConfig& _oConfig) noexcept
{
  const SConvexSupportProxy oProxyA = MakeSupportProxy(_oHullA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(_oHullB);
  return IntersectGJK(oProxyA, oProxyB, _oConfig);
}

SGJKResult IntersectGJK(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oConfig) noexcept
{
  const STransformedConvexHull oTransformedA(_oHullA, _oTransformA);
  const STransformedConvexHull oTransformedB(_oHullB, _oTransformB);
  const SConvexSupportProxy oProxyA = MakeSupportProxy(oTransformedA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(oTransformedB);
  return IntersectGJK(oProxyA, oProxyB, _oConfig);
}

SGJKResult IntersectGJK(
    const SConvexHull& _oHullA,
    const SConvexHull& _oHullB,
    const SGJKConfig& _oConfig) noexcept
{
  const SConvexSupportProxy oProxyA = MakeSupportProxy(_oHullA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(_oHullB);
  return IntersectGJK(oProxyA, oProxyB, _oConfig);
}

SGJKResult IntersectGJK(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oConfig) noexcept
{
  return IntersectGJK(
      _oHullA.GetView(),
      _oTransformA,
      _oHullB.GetView(),
      _oTransformB,
      _oConfig);
}

SGJKResult IntersectGJK(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SCollisionPrimitive& _oPrimitiveB,
    const SGJKConfig& _oConfig) noexcept
{
  const STransformedConvexHull oTransformedA(_oHullA, _oTransformA);
  const SConvexSupportProxy oProxyA = MakeSupportProxy(oTransformedA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(_oPrimitiveB);
  return IntersectGJK(oProxyA, oProxyB, _oConfig);
}

SGJKResult IntersectGJK(
    const SCollisionPrimitive& _oPrimitiveA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB,
    const SGJKConfig& _oConfig) noexcept
{
  const STransformedConvexHull oTransformedB(_oHullB, _oTransformB);
  const SConvexSupportProxy oProxyA = MakeSupportProxy(_oPrimitiveA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(oTransformedB);
  return IntersectGJK(oProxyA, oProxyB, _oConfig);
}

bool TestGJK(
    const SConvexSupportProxy& _oShapeA,
    const SConvexSupportProxy& _oShapeB) noexcept
{
  SGJKConfig oConfig;
  oConfig.m_bComputeClosestPoints = false;
  return IntersectGJK(_oShapeA, _oShapeB, oConfig).IsIntersecting();
}

bool TestGJK(
    const SConvexHullView& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHullView& _oHullB,
    const SConvexTransform& _oTransformB) noexcept
{
  SGJKConfig oConfig;
  oConfig.m_bComputeClosestPoints = false;
  return IntersectGJK(_oHullA, _oTransformA, _oHullB, _oTransformB, oConfig).IsIntersecting();
}

bool TestGJK(
    const SConvexHull& _oHullA,
    const SConvexTransform& _oTransformA,
    const SConvexHull& _oHullB,
    const SConvexTransform& _oTransformB) noexcept
{
  SGJKConfig oConfig;
  oConfig.m_bComputeClosestPoints = false;
  return IntersectGJK(_oHullA, _oTransformA, _oHullB, _oTransformB, oConfig).IsIntersecting();
}

} // namespace physics
