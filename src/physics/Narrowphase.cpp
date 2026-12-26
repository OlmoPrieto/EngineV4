#include "physics/Narrowphase.h"

#include <cmath>
#include <cstdint>

namespace physics
{

using core::math::Clamp;
using core::math::Dot;
using core::math::Max;
using core::math::Min;
using core::math::Vec3;

namespace
{

constexpr float kSlabParallelEpsilon = 1.0e-12f;
constexpr float kParallelCosineEpsilonSq = 1.0e-10f;

[[nodiscard]] bool IntersectSegmentAABB(
    const Vec3& _v3Origin,
    const Vec3& _v3Delta,
    const SAABB& _oBox,
    float& _fOutTEnter,
    float& _fOutTExit) noexcept
{
  float fTMin = 0.0f;
  float fTMax = 1.0f;

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fOrigin = _v3Origin[uAxis];
    const float fDir = _v3Delta[uAxis];
    const float fBoxMin = _oBox.m_v3Min[uAxis];
    const float fBoxMax = _oBox.m_v3Max[uAxis];

    if (std::fabs(fDir) <= kSlabParallelEpsilon)
    {
      if (fOrigin < fBoxMin || fOrigin > fBoxMax)
      {
        return false;
      }
    }
    else
    {
      const float fInvDir = 1.0f / fDir;
      float fT1 = (fBoxMin - fOrigin) * fInvDir;
      float fT2 = (fBoxMax - fOrigin) * fInvDir;
      if (fT1 > fT2)
      {
        const float fTmp = fT1;
        fT1 = fT2;
        fT2 = fTmp;
      }

      fTMin = Max(fTMin, fT1);
      fTMax = Min(fTMax, fT2);
      if (fTMin > fTMax)
      {
        return false;
      }
    }
  }

  _fOutTEnter = fTMin;
  _fOutTExit = fTMax;
  return true;
}

// Clips a segment [0, 1] against the two tangential slabs of an AABB perpendicular to an
// axis-aligned face normal. Returns true iff the clipped interval has length > kContactEpsilon.
[[nodiscard]] bool ClipSegmentToBoxFaceTangents(
    const Vec3& _v3SegA,
    const Vec3& _v3SegDelta,
    const SAABB& _oBox,
    uint32_t _uNormalAxis,
    float& _fOutT0,
    float& _fOutT1) noexcept
{
  float fTMin = 0.0f;
  float fTMax = 1.0f;

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    if (uAxis == _uNormalAxis)
    {
      continue;
    }

    const float fOrigin = _v3SegA[uAxis];
    const float fDir = _v3SegDelta[uAxis];
    const float fBoxMin = _oBox.m_v3Min[uAxis];
    const float fBoxMax = _oBox.m_v3Max[uAxis];

    if (std::fabs(fDir) <= kSlabParallelEpsilon)
    {
      if (fOrigin < fBoxMin || fOrigin > fBoxMax)
      {
        return false;
      }
    }
    else
    {
      const float fInvDir = 1.0f / fDir;
      float fT1 = (fBoxMin - fOrigin) * fInvDir;
      float fT2 = (fBoxMax - fOrigin) * fInvDir;
      if (fT1 > fT2)
      {
        const float fTmp = fT1;
        fT1 = fT2;
        fT2 = fTmp;
      }

      fTMin = Max(fTMin, fT1);
      fTMax = Min(fTMax, fT2);
      if (fTMin > fTMax)
      {
        return false;
      }
    }
  }

  if ((fTMax - fTMin) <= kContactEpsilon)
  {
    return false;
  }

  _fOutT0 = fTMin;
  _fOutT1 = fTMax;
  return true;
}

// Returns axis index {0, 1, 2} if _v3Normal is aligned with a cardinal axis within tolerance,
// or 3u otherwise.
[[nodiscard]] uint32_t GetCardinalAxisIndex(const Vec3& _v3Normal) noexcept
{
  const float fAbsX = std::fabs(_v3Normal.m_fX);
  const float fAbsY = std::fabs(_v3Normal.m_fY);
  const float fAbsZ = std::fabs(_v3Normal.m_fZ);

  if (fAbsX >= 1.0f - kContactEpsilon)
  {
    return 0u;
  }
  if (fAbsY >= 1.0f - kContactEpsilon)
  {
    return 1u;
  }
  if (fAbsZ >= 1.0f - kContactEpsilon)
  {
    return 2u;
  }
  return 3u;
}

} // namespace

// ============================================================================
// Reusable Closest-Point & Distance Primitives
// ============================================================================

Vec3 ClosestPointOnAABB(const Vec3& _v3Point, const SAABB& _oBox) noexcept
{
  return Vec3(
      Clamp(_v3Point.m_fX, _oBox.m_v3Min.m_fX, _oBox.m_v3Max.m_fX),
      Clamp(_v3Point.m_fY, _oBox.m_v3Min.m_fY, _oBox.m_v3Max.m_fY),
      Clamp(_v3Point.m_fZ, _oBox.m_v3Min.m_fZ, _oBox.m_v3Max.m_fZ));
}

Vec3 ClosestPointOnSegment(
    const Vec3& _v3Point,
    const Vec3& _v3SegA,
    const Vec3& _v3SegB,
    float* _pfOutParam) noexcept
{
  const Vec3 v3Ab = _v3SegB - _v3SegA;
  const float fLenSq = v3Ab.LengthSquared();
  if (fLenSq <= kDegenerateAxisEpsilonSq)
  {
    if (_pfOutParam != nullptr)
    {
      *_pfOutParam = 0.0f;
    }
    return _v3SegA;
  }

  const float fT = Clamp(Dot(_v3Point - _v3SegA, v3Ab) / fLenSq, 0.0f, 1.0f);
  if (_pfOutParam != nullptr)
  {
    *_pfOutParam = fT;
  }
  return _v3SegA + v3Ab * fT;
}

SSegmentClosestResult ClosestSegmentSegment(
    const Vec3& _v3SegA0,
    const Vec3& _v3SegA1,
    const Vec3& _v3SegB0,
    const Vec3& _v3SegB1) noexcept
{
  SSegmentClosestResult oResult;

  const Vec3 v3D1 = _v3SegA1 - _v3SegA0;
  const Vec3 v3D2 = _v3SegB1 - _v3SegB0;
  const Vec3 v3R = _v3SegA0 - _v3SegB0;

  const float fA = Dot(v3D1, v3D1);
  const float fE = Dot(v3D2, v3D2);
  const float fF = Dot(v3D2, v3R);

  float fS = 0.0f;
  float fT = 0.0f;

  if (fA <= kDegenerateAxisEpsilonSq && fE <= kDegenerateAxisEpsilonSq)
  {
    // Both segments degenerate into points.
    fS = 0.0f;
    fT = 0.0f;
  }
  else if (fA <= kDegenerateAxisEpsilonSq)
  {
    // First segment degenerates into a point.
    fS = 0.0f;
    fT = Clamp(fF / fE, 0.0f, 1.0f);
  }
  else
  {
    const float fC = Dot(v3D1, v3R);
    if (fE <= kDegenerateAxisEpsilonSq)
    {
      // Second segment degenerates into a point.
      fT = 0.0f;
      fS = Clamp(-fC / fA, 0.0f, 1.0f);
    }
    else
    {
      // General non-degenerate case.
      const float fB = Dot(v3D1, v3D2);
      const float fDenom = fA * fE - fB * fB;
      const float fParallelThreshold = Max(kDegenerateAxisEpsilonSq, kParallelCosineEpsilonSq * fA * fE);

      if (fDenom > fParallelThreshold)
      {
        fS = Clamp((fB * fF - fC * fE) / fDenom, 0.0f, 1.0f);
      }
      else
      {
        // Parallel or collinear segments: pick the symmetric midpoint of the overlapping
        // projection interval on segment A, or the nearest endpoint if disjoint.
        const float fSB0 = Dot(_v3SegB0 - _v3SegA0, v3D1) / fA;
        const float fSB1 = Dot(_v3SegB1 - _v3SegA0, v3D1) / fA;
        const float fSMin = Min(fSB0, fSB1);
        const float fSMax = Max(fSB0, fSB1);
        const float fOMin = Max(0.0f, fSMin);
        const float fOMax = Min(1.0f, fSMax);

        if (fOMin <= fOMax)
        {
          fS = 0.5f * (fOMin + fOMax);
        }
        else if (fSMax < 0.0f)
        {
          fS = 0.0f;
        }
        else
        {
          fS = 1.0f;
        }
      }

      // Compute point on segment B closest to S1(fS), clamping and re-projecting onto A if needed.
      const float fTNom = fB * fS + fF;
      if (fTNom < 0.0f)
      {
        fT = 0.0f;
        fS = Clamp(-fC / fA, 0.0f, 1.0f);
      }
      else if (fTNom > fE)
      {
        fT = 1.0f;
        fS = Clamp((fB - fC) / fA, 0.0f, 1.0f);
      }
      else
      {
        fT = fTNom / fE;
      }
    }
  }

  oResult.m_fParamA = fS;
  oResult.m_fParamB = fT;
  oResult.m_v3PointOnA = _v3SegA0 + v3D1 * fS;
  oResult.m_v3PointOnB = _v3SegB0 + v3D2 * fT;
  oResult.m_fDistanceSquared = (oResult.m_v3PointOnA - oResult.m_v3PointOnB).LengthSquared();
  return oResult;
}

SSegmentAABBClosestResult ClosestSegmentAABB(
    const Vec3& _v3SegA,
    const Vec3& _v3SegB,
    const SAABB& _oBox) noexcept
{
  SSegmentAABBClosestResult oResult;

  const Vec3 v3Delta = _v3SegB - _v3SegA;
  const float fLenSq = v3Delta.LengthSquared();
  if (fLenSq <= kDegenerateAxisEpsilonSq)
  {
    const Vec3 v3BoxPt = ClosestPointOnAABB(_v3SegA, _oBox);
    oResult.m_v3PointOnSegment = _v3SegA;
    oResult.m_v3PointOnAABB = v3BoxPt;
    oResult.m_fSegmentParam = 0.0f;
    oResult.m_fDistanceSquared = (_v3SegA - v3BoxPt).LengthSquared();
    return oResult;
  }

  // Fast exact check: if segment intersects the AABB, distance is 0 at the interior midpoint.
  float fTEnter = 0.0f;
  float fTExit = 1.0f;
  if (IntersectSegmentAABB(_v3SegA, v3Delta, _oBox, fTEnter, fTExit))
  {
    const float fTMid = 0.5f * (fTEnter + fTExit);
    const Vec3 v3SegPt = _v3SegA + v3Delta * fTMid;
    oResult.m_v3PointOnSegment = v3SegPt;
    oResult.m_v3PointOnAABB = ClosestPointOnAABB(v3SegPt, _oBox);
    oResult.m_fSegmentParam = fTMid;
    oResult.m_fDistanceSquared = 0.0f;
    return oResult;
  }

  // Segment is strictly outside the AABB.
  // f(t) = DistanceSquaredPointAABB(A + t * D, Box) is piecewise quadratic with breakpoints
  // only where the segment crosses any of the 6 AABB boundary planes.
  float afSplits[8] = {0.0f, 1.0f};
  uint32_t uSplitCount = 2u;

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fDir = v3Delta[uAxis];
    if (std::fabs(fDir) > kSlabParallelEpsilon)
    {
      const float fInvDir = 1.0f / fDir;
      const float fTMin = (_oBox.m_v3Min[uAxis] - _v3SegA[uAxis]) * fInvDir;
      const float fTMax = (_oBox.m_v3Max[uAxis] - _v3SegA[uAxis]) * fInvDir;

      if (fTMin > 0.0f && fTMin < 1.0f)
      {
        afSplits[uSplitCount++] = fTMin;
      }
      if (fTMax > 0.0f && fTMax < 1.0f)
      {
        afSplits[uSplitCount++] = fTMax;
      }
    }
  }

  // Insertion sort the <= 8 split parameters.
  for (uint32_t uI = 1u; uI < uSplitCount; ++uI)
  {
    const float fKey = afSplits[uI];
    uint32_t uJ = uI;
    while (uJ > 0u && afSplits[uJ - 1u] > fKey)
    {
      afSplits[uJ] = afSplits[uJ - 1u];
      --uJ;
    }
    afSplits[uJ] = fKey;
  }

  float fBestT = 0.0f;
  Vec3 v3BestSegPt = _v3SegA;
  Vec3 v3BestBoxPt = ClosestPointOnAABB(_v3SegA, _oBox);
  float fBestDistSq = (v3BestSegPt - v3BestBoxPt).LengthSquared();
  bool bBestIsParallelMid = false;

  auto TryCandidate = [&](float _fCandidateT, bool _bIsParallelMid) noexcept
  {
    const Vec3 v3SegPt = _v3SegA + v3Delta * _fCandidateT;
    const Vec3 v3BoxPt = ClosestPointOnAABB(v3SegPt, _oBox);
    const float fDistSq = (v3SegPt - v3BoxPt).LengthSquared();

    const bool bStrictlyCloser = fDistSq < fBestDistSq;
    const bool bPreferParallelTie =
        _bIsParallelMid && !bBestIsParallelMid && (std::fabs(fDistSq - fBestDistSq) <= 1.0e-12f);

    if (bStrictlyCloser || bPreferParallelTie)
    {
      fBestT = _fCandidateT;
      v3BestSegPt = v3SegPt;
      v3BestBoxPt = v3BoxPt;
      fBestDistSq = fDistSq;
      bBestIsParallelMid = _bIsParallelMid;
    }
  };

  TryCandidate(1.0f, false);

  // Minimize the active quadratic on each sub-interval [afSplits[k], afSplits[k + 1]].
  for (uint32_t uK = 0u; uK + 1u < uSplitCount; ++uK)
  {
    const float fT0 = afSplits[uK];
    const float fT1 = afSplits[uK + 1u];
    if ((fT1 - fT0) <= kSlabParallelEpsilon)
    {
      continue;
    }

    const float fTMid = 0.5f * (fT0 + fT1);
    const Vec3 v3MidPt = _v3SegA + v3Delta * fTMid;

    float fQuadA = 0.0f;
    float fQuadB = 0.0f;

    for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
    {
      const float fMidCoord = v3MidPt[uAxis];
      if (fMidCoord < _oBox.m_v3Min[uAxis])
      {
        const float fD = v3Delta[uAxis];
        fQuadA += fD * fD;
        fQuadB += fD * (_v3SegA[uAxis] - _oBox.m_v3Min[uAxis]);
      }
      else if (fMidCoord > _oBox.m_v3Max[uAxis])
      {
        const float fD = v3Delta[uAxis];
        fQuadA += fD * fD;
        fQuadB += fD * (_v3SegA[uAxis] - _oBox.m_v3Max[uAxis]);
      }
    }

    if (fQuadA > kDegenerateAxisEpsilonSq)
    {
      const float fTStar = Clamp(-fQuadB / fQuadA, fT0, fT1);
      TryCandidate(fTStar, false);
    }
    else
    {
      // Distance is constant on [fT0, fT1] (segment parallel to active face/edge): use midpoint.
      TryCandidate(fTMid, true);
    }
  }

  oResult.m_v3PointOnSegment = v3BestSegPt;
  oResult.m_v3PointOnAABB = v3BestBoxPt;
  oResult.m_fSegmentParam = fBestT;
  oResult.m_fDistanceSquared = fBestDistSq;
  return oResult;
}

float DistanceSquaredPointAABB(const Vec3& _v3Point, const SAABB& _oBox) noexcept
{
  const Vec3 v3Closest = ClosestPointOnAABB(_v3Point, _oBox);
  return (_v3Point - v3Closest).LengthSquared();
}

float DistanceSquaredPointSegment(
    const Vec3& _v3Point,
    const Vec3& _v3SegA,
    const Vec3& _v3SegB) noexcept
{
  const Vec3 v3Closest = ClosestPointOnSegment(_v3Point, _v3SegA, _v3SegB, nullptr);
  return (_v3Point - v3Closest).LengthSquared();
}

// ============================================================================
// Primitive Narrowphase Intersection Tests (6 Canonical Pairs)
// ============================================================================

bool TestSphereSphere(
    const SSphere& _oSphereA,
    const SSphere& _oSphereB,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();

  if (!_oSphereA.IsValid() || !_oSphereB.IsValid())
  {
    return false;
  }

  const Vec3 v3Delta = _oSphereB.m_v3Center - _oSphereA.m_v3Center;
  const float fRadiusSum = _oSphereA.m_fRadius + _oSphereB.m_fRadius;
  const float fDistSq = v3Delta.LengthSquared();

  if (fDistSq > fRadiusSum * fRadiusSum)
  {
    return false;
  }

  Vec3 v3Normal = kDefaultSeparationNormal;
  float fPenetration = fRadiusSum;

  if (fDistSq > kDegenerateAxisEpsilonSq)
  {
    const float fDist = std::sqrt(fDistSq);
    v3Normal = v3Delta / fDist;
    fPenetration = Max(0.0f, fRadiusSum - fDist);
  }

  const Vec3 v3PosA = _oSphereA.m_v3Center + v3Normal * _oSphereA.m_fRadius;
  const Vec3 v3PosB = _oSphereB.m_v3Center - v3Normal * _oSphereB.m_fRadius;
  const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;

  _oOutManifold.m_v3Normal = v3Normal;
  _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, 0u));
  return true;
}

bool TestSphereAABB(
    const SSphere& _oSphereA,
    const SAABB& _oBoxB,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();

  if (!_oSphereA.IsValid() || !IsValidAABB(_oBoxB))
  {
    return false;
  }

  const Vec3 v3Closest = ClosestPointOnAABB(_oSphereA.m_v3Center, _oBoxB);
  const Vec3 v3Delta = v3Closest - _oSphereA.m_v3Center;
  const float fDistSq = v3Delta.LengthSquared();
  const float fRadius = _oSphereA.m_fRadius;

  if (fDistSq > fRadius * fRadius)
  {
    return false;
  }

  Vec3 v3Normal = kDefaultSeparationNormal;
  float fPenetration = 0.0f;
  Vec3 v3PosB = v3Closest;

  if (fDistSq > kDegenerateAxisEpsilonSq)
  {
    // Sphere center is strictly outside the AABB.
    const float fDist = std::sqrt(fDistSq);
    v3Normal = v3Delta / fDist;
    fPenetration = Max(0.0f, fRadius - fDist);
  }
  else
  {
    // Sphere center is inside (or on the boundary of) the AABB.
    // Choose the face with minimum exit distance; check -Y face first so exact ties
    // at the box center resolve deterministically along +Y (kDefaultSeparationNormal).
    const Vec3& v3C = _oSphereA.m_v3Center;

    float fBestDist = v3C.m_fY - _oBoxB.m_v3Min.m_fY;
    v3Normal = Vec3(0.0f, 1.0f, 0.0f);
    v3PosB = Vec3(v3C.m_fX, _oBoxB.m_v3Min.m_fY, v3C.m_fZ);

    const float fDistMaxY = _oBoxB.m_v3Max.m_fY - v3C.m_fY;
    if (fDistMaxY < fBestDist)
    {
      fBestDist = fDistMaxY;
      v3Normal = Vec3(0.0f, -1.0f, 0.0f);
      v3PosB = Vec3(v3C.m_fX, _oBoxB.m_v3Max.m_fY, v3C.m_fZ);
    }

    const float fDistMinX = v3C.m_fX - _oBoxB.m_v3Min.m_fX;
    if (fDistMinX < fBestDist)
    {
      fBestDist = fDistMinX;
      v3Normal = Vec3(1.0f, 0.0f, 0.0f);
      v3PosB = Vec3(_oBoxB.m_v3Min.m_fX, v3C.m_fY, v3C.m_fZ);
    }

    const float fDistMaxX = _oBoxB.m_v3Max.m_fX - v3C.m_fX;
    if (fDistMaxX < fBestDist)
    {
      fBestDist = fDistMaxX;
      v3Normal = Vec3(-1.0f, 0.0f, 0.0f);
      v3PosB = Vec3(_oBoxB.m_v3Max.m_fX, v3C.m_fY, v3C.m_fZ);
    }

    const float fDistMinZ = v3C.m_fZ - _oBoxB.m_v3Min.m_fZ;
    if (fDistMinZ < fBestDist)
    {
      fBestDist = fDistMinZ;
      v3Normal = Vec3(0.0f, 0.0f, 1.0f);
      v3PosB = Vec3(v3C.m_fX, v3C.m_fY, _oBoxB.m_v3Min.m_fZ);
    }

    const float fDistMaxZ = _oBoxB.m_v3Max.m_fZ - v3C.m_fZ;
    if (fDistMaxZ < fBestDist)
    {
      fBestDist = fDistMaxZ;
      v3Normal = Vec3(0.0f, 0.0f, -1.0f);
      v3PosB = Vec3(v3C.m_fX, v3C.m_fY, _oBoxB.m_v3Max.m_fZ);
    }

    v3PosB = ClosestPointOnAABB(v3PosB, _oBoxB);
    fPenetration = Max(0.0f, fBestDist) + fRadius;
  }

  const Vec3 v3PosA = _oSphereA.m_v3Center + v3Normal * fRadius;
  const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;

  _oOutManifold.m_v3Normal = v3Normal;
  _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, 0u));
  return true;
}

bool TestAABBAABB(
    const SAABB& _oBoxA,
    const SAABB& _oBoxB,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();

  if (!IsValidAABB(_oBoxA) || !IsValidAABB(_oBoxB))
  {
    return false;
  }

  // Per-axis separation distances: pushing B in +axis needs (A.max - B.min),
  // pushing B in -axis needs (B.max - A.min). Both must be >= 0 for inclusive overlap.
  float afPen[3];
  float afSign[3];

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fDPos = _oBoxA.m_v3Max[uAxis] - _oBoxB.m_v3Min[uAxis];
    const float fDNeg = _oBoxB.m_v3Max[uAxis] - _oBoxA.m_v3Min[uAxis];
    if (fDPos < 0.0f || fDNeg < 0.0f)
    {
      return false;
    }

    if (fDPos <= fDNeg)
    {
      afPen[uAxis] = fDPos;
      afSign[uAxis] = 1.0f;
    }
    else
    {
      afPen[uAxis] = fDNeg;
      afSign[uAxis] = -1.0f;
    }
  }

  // Prefer Y axis on exact ties so concentric cubes resolve along +Y (kDefaultSeparationNormal).
  uint32_t uBestAxis = 1u;
  float fMinPen = afPen[1u];

  if (afPen[0u] < fMinPen)
  {
    uBestAxis = 0u;
    fMinPen = afPen[0u];
  }
  if (afPen[2u] < fMinPen)
  {
    uBestAxis = 2u;
    fMinPen = afPen[2u];
  }

  const float fSign = afSign[uBestAxis];
  Vec3 v3Normal = Vec3::Zero();
  v3Normal[uBestAxis] = fSign;

  Vec3 v3PosA = Vec3::Zero();
  Vec3 v3PosB = Vec3::Zero();

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    if (uAxis == uBestAxis)
    {
      if (fSign > 0.0f)
      {
        v3PosA[uAxis] = _oBoxA.m_v3Max[uAxis];
        v3PosB[uAxis] = _oBoxB.m_v3Min[uAxis];
      }
      else
      {
        v3PosA[uAxis] = _oBoxA.m_v3Min[uAxis];
        v3PosB[uAxis] = _oBoxB.m_v3Max[uAxis];
      }
    }
    else
    {
      const float fOverlapMin = Max(_oBoxA.m_v3Min[uAxis], _oBoxB.m_v3Min[uAxis]);
      const float fOverlapMax = Min(_oBoxA.m_v3Max[uAxis], _oBoxB.m_v3Max[uAxis]);
      const float fOverlapMid = 0.5f * (fOverlapMin + fOverlapMax);
      v3PosA[uAxis] = fOverlapMid;
      v3PosB[uAxis] = fOverlapMid;
    }
  }

  const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;

  _oOutManifold.m_v3Normal = v3Normal;
  _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, Max(0.0f, fMinPen), uBestAxis));
  return true;
}

bool TestCapsuleSphere(
    const SCapsule& _oCapsuleA,
    const SSphere& _oSphereB,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();

  if (!_oCapsuleA.IsValid() || !_oSphereB.IsValid())
  {
    return false;
  }

  const Vec3 v3ClosestOnSeg = ClosestPointOnSegment(
      _oSphereB.m_v3Center,
      _oCapsuleA.m_v3PointA,
      _oCapsuleA.m_v3PointB,
      nullptr);

  const Vec3 v3Delta = _oSphereB.m_v3Center - v3ClosestOnSeg;
  const float fRadiusSum = _oCapsuleA.m_fRadius + _oSphereB.m_fRadius;
  const float fDistSq = v3Delta.LengthSquared();

  if (fDistSq > fRadiusSum * fRadiusSum)
  {
    return false;
  }

  Vec3 v3Normal = kDefaultSeparationNormal;
  Vec3 v3PosA = Vec3::Zero();
  Vec3 v3PosB = Vec3::Zero();
  float fPenetration = 0.0f;

  if (fDistSq > kDegenerateAxisEpsilonSq)
  {
    const float fDist = std::sqrt(fDistSq);
    v3Normal = v3Delta / fDist;
    fPenetration = Max(0.0f, fRadiusSum - fDist);
    v3PosA = v3ClosestOnSeg + v3Normal * _oCapsuleA.m_fRadius;
    v3PosB = _oSphereB.m_v3Center - v3Normal * _oSphereB.m_fRadius;
  }
  else
  {
    // Sphere center lies on the capsule segment: resolve deterministically along +Y.
    v3Normal = kDefaultSeparationNormal;
    const float fProjA0 = Dot(_oCapsuleA.m_v3PointA, v3Normal);
    const float fProjA1 = Dot(_oCapsuleA.m_v3PointB, v3Normal);
    Vec3 v3BaseA = v3ClosestOnSeg;
    if (std::fabs(fProjA1 - fProjA0) > kContactEpsilon)
    {
      v3BaseA = (fProjA1 > fProjA0) ? _oCapsuleA.m_v3PointB : _oCapsuleA.m_v3PointA;
    }

    v3PosA = v3BaseA + v3Normal * _oCapsuleA.m_fRadius;
    v3PosB = _oSphereB.m_v3Center - v3Normal * _oSphereB.m_fRadius;
    fPenetration = Max(0.0f, Dot(v3PosA - v3PosB, v3Normal));
  }

  const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;

  _oOutManifold.m_v3Normal = v3Normal;
  _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, 0u));
  return true;
}

bool TestCapsuleAABB(
    const SCapsule& _oCapsuleA,
    const SAABB& _oBoxB,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();

  if (!_oCapsuleA.IsValid() || !IsValidAABB(_oBoxB))
  {
    return false;
  }

  if (_oCapsuleA.IsDegenerate(core::math::kEpsilon))
  {
    return TestSphereAABB(
        SSphere(_oCapsuleA.m_v3PointA, _oCapsuleA.m_fRadius),
        _oBoxB,
        _oOutManifold);
  }

  const SSegmentAABBClosestResult oClosest = ClosestSegmentAABB(
      _oCapsuleA.m_v3PointA,
      _oCapsuleA.m_v3PointB,
      _oBoxB);

  const float fRadius = _oCapsuleA.m_fRadius;
  if (oClosest.m_fDistanceSquared > fRadius * fRadius)
  {
    return false;
  }

  if (oClosest.m_fDistanceSquared > kDegenerateAxisEpsilonSq)
  {
    // Segment is strictly outside the AABB.
    const Vec3 v3Delta = oClosest.m_v3PointOnAABB - oClosest.m_v3PointOnSegment;
    const float fDist = std::sqrt(oClosest.m_fDistanceSquared);
    const Vec3 v3Normal = v3Delta / fDist;
    const float fPenetration = Max(0.0f, fRadius - fDist);

    _oOutManifold.m_v3Normal = v3Normal;

    // If the capsule segment is parallel to an AABB face, emit up to 2 clipped endpoints.
    const Vec3 v3SegDelta = _oCapsuleA.m_v3PointB - _oCapsuleA.m_v3PointA;
    const float fSegLen = v3SegDelta.Length();
    const uint32_t uNormalAxis = GetCardinalAxisIndex(v3Normal);
    if (uNormalAxis < 3u && std::fabs(Dot(v3SegDelta, v3Normal)) <= kContactEpsilon * fSegLen)
    {
      float fT0 = 0.0f;
      float fT1 = 1.0f;
      if (ClipSegmentToBoxFaceTangents(_oCapsuleA.m_v3PointA, v3SegDelta, _oBoxB, uNormalAxis, fT0, fT1))
      {
        const float afParams[2] = {fT0, fT1};
        for (uint32_t uIdx = 0u; uIdx < 2u; ++uIdx)
        {
          const Vec3 v3SegPt = _oCapsuleA.m_v3PointA + v3SegDelta * afParams[uIdx];
          const Vec3 v3PosB = ClosestPointOnAABB(v3SegPt, _oBoxB);
          const Vec3 v3PosA = v3SegPt + v3Normal * fRadius;
          const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;
          _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, uIdx));
        }
        return true;
      }
    }

    const Vec3 v3PosA = oClosest.m_v3PointOnSegment + v3Normal * fRadius;
    const Vec3 v3PosB = oClosest.m_v3PointOnAABB;
    const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;
    _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, 0u));
    return true;
  }

  // Segment intersects or lies inside the AABB: select the AABB face axis with minimum
  // full separation distance, preferring +Y on exact ties.
  const SAABB oCapBounds = _oCapsuleA.ComputeBounds();

  float afPen[3];
  float afSign[3];

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fDPos = oCapBounds.m_v3Max[uAxis] - _oBoxB.m_v3Min[uAxis];
    const float fDNeg = _oBoxB.m_v3Max[uAxis] - oCapBounds.m_v3Min[uAxis];

    if (fDPos <= fDNeg)
    {
      afPen[uAxis] = Max(0.0f, fDPos);
      afSign[uAxis] = 1.0f;
    }
    else
    {
      afPen[uAxis] = Max(0.0f, fDNeg);
      afSign[uAxis] = -1.0f;
    }
  }

  uint32_t uBestAxis = 1u;
  float fMinPen = afPen[1u];

  if (afPen[0u] < fMinPen)
  {
    uBestAxis = 0u;
    fMinPen = afPen[0u];
  }
  if (afPen[2u] < fMinPen)
  {
    uBestAxis = 2u;
    fMinPen = afPen[2u];
  }

  const float fSign = afSign[uBestAxis];
  Vec3 v3Normal = Vec3::Zero();
  v3Normal[uBestAxis] = fSign;

  const float fProjA0 = Dot(_oCapsuleA.m_v3PointA, v3Normal);
  const float fProjA1 = Dot(_oCapsuleA.m_v3PointB, v3Normal);
  Vec3 v3CapExtreme = oClosest.m_v3PointOnSegment;
  if (std::fabs(fProjA1 - fProjA0) > kContactEpsilon)
  {
    v3CapExtreme = (fProjA1 > fProjA0) ? _oCapsuleA.m_v3PointB : _oCapsuleA.m_v3PointA;
  }

  const Vec3 v3PosA = v3CapExtreme + v3Normal * fRadius;
  Vec3 v3PosB = ClosestPointOnAABB(v3PosA, _oBoxB);
  v3PosB[uBestAxis] = (fSign > 0.0f) ? _oBoxB.m_v3Min[uBestAxis] : _oBoxB.m_v3Max[uBestAxis];

  const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;

  _oOutManifold.m_v3Normal = v3Normal;
  _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fMinPen, uBestAxis));
  return true;
}

bool TestCapsuleCapsule(
    const SCapsule& _oCapsuleA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();

  if (!_oCapsuleA.IsValid() || !_oCapsuleB.IsValid())
  {
    return false;
  }

  const SSegmentClosestResult oClosest = ClosestSegmentSegment(
      _oCapsuleA.m_v3PointA,
      _oCapsuleA.m_v3PointB,
      _oCapsuleB.m_v3PointA,
      _oCapsuleB.m_v3PointB);

  const float fRadiusSum = _oCapsuleA.m_fRadius + _oCapsuleB.m_fRadius;
  if (oClosest.m_fDistanceSquared > fRadiusSum * fRadiusSum)
  {
    return false;
  }

  if (oClosest.m_fDistanceSquared > kDegenerateAxisEpsilonSq)
  {
    const Vec3 v3Delta = oClosest.m_v3PointOnB - oClosest.m_v3PointOnA;
    const float fDist = std::sqrt(oClosest.m_fDistanceSquared);
    const Vec3 v3Normal = v3Delta / fDist;
    const float fPenetration = Max(0.0f, fRadiusSum - fDist);

    _oOutManifold.m_v3Normal = v3Normal;

    // Parallel overlapping capsules: emit up to 2 clipped contact points.
    const Vec3 v3D1 = _oCapsuleA.m_v3PointB - _oCapsuleA.m_v3PointA;
    const Vec3 v3D2 = _oCapsuleB.m_v3PointB - _oCapsuleB.m_v3PointA;
    const float fA = v3D1.LengthSquared();
    const float fE = v3D2.LengthSquared();

    if (fA > kDegenerateAxisEpsilonSq && fE > kDegenerateAxisEpsilonSq)
    {
      const float fB = Dot(v3D1, v3D2);
      const float fDenom = fA * fE - fB * fB;
      const float fParallelThreshold = Max(kDegenerateAxisEpsilonSq, kParallelCosineEpsilonSq * fA * fE);

      if (fDenom <= fParallelThreshold)
      {
        const float fSB0 = Dot(_oCapsuleB.m_v3PointA - _oCapsuleA.m_v3PointA, v3D1) / fA;
        const float fSB1 = Dot(_oCapsuleB.m_v3PointB - _oCapsuleA.m_v3PointA, v3D1) / fA;
        const float fOMin = Max(0.0f, Min(fSB0, fSB1));
        const float fOMax = Min(1.0f, Max(fSB0, fSB1));

        if ((fOMax - fOMin) > kContactEpsilon)
        {
          const float afParams[2] = {fOMin, fOMax};
          for (uint32_t uIdx = 0u; uIdx < 2u; ++uIdx)
          {
            const Vec3 v3PtA = _oCapsuleA.m_v3PointA + v3D1 * afParams[uIdx];
            const Vec3 v3PtB = ClosestPointOnSegment(
                v3PtA,
                _oCapsuleB.m_v3PointA,
                _oCapsuleB.m_v3PointB,
                nullptr);
            const Vec3 v3PosA = v3PtA + v3Normal * _oCapsuleA.m_fRadius;
            const Vec3 v3PosB = v3PtB - v3Normal * _oCapsuleB.m_fRadius;
            const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;
            _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, uIdx));
          }
          return true;
        }
      }
    }

    const Vec3 v3PosA = oClosest.m_v3PointOnA + v3Normal * _oCapsuleA.m_fRadius;
    const Vec3 v3PosB = oClosest.m_v3PointOnB - v3Normal * _oCapsuleB.m_fRadius;
    const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;
    _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, 0u));
    return true;
  }

  // Segments intersect or are coincident: resolve deterministically along +Y.
  const Vec3 v3Normal = kDefaultSeparationNormal;

  const float fProjA0 = Dot(_oCapsuleA.m_v3PointA, v3Normal);
  const float fProjA1 = Dot(_oCapsuleA.m_v3PointB, v3Normal);
  Vec3 v3BaseA = oClosest.m_v3PointOnA;
  if (std::fabs(fProjA1 - fProjA0) > kContactEpsilon)
  {
    v3BaseA = (fProjA1 > fProjA0) ? _oCapsuleA.m_v3PointB : _oCapsuleA.m_v3PointA;
  }

  const float fProjB0 = Dot(_oCapsuleB.m_v3PointA, v3Normal);
  const float fProjB1 = Dot(_oCapsuleB.m_v3PointB, v3Normal);
  Vec3 v3BaseB = oClosest.m_v3PointOnB;
  if (std::fabs(fProjB1 - fProjB0) > kContactEpsilon)
  {
    v3BaseB = (fProjB1 < fProjB0) ? _oCapsuleB.m_v3PointB : _oCapsuleB.m_v3PointA;
  }

  const Vec3 v3PosA = v3BaseA + v3Normal * _oCapsuleA.m_fRadius;
  const Vec3 v3PosB = v3BaseB - v3Normal * _oCapsuleB.m_fRadius;
  const float fPenetration = Max(0.0f, Dot(v3PosA - v3PosB, v3Normal));
  const Vec3 v3World = (v3PosA + v3PosB) * 0.5f;

  _oOutManifold.m_v3Normal = v3Normal;
  _oOutManifold.AddPoint(SContactPoint(v3PosA, v3PosB, v3World, fPenetration, 0u));
  return true;
}

// ============================================================================
// Symmetric Reversed-Order Helpers & Generic Dispatch
// ============================================================================

bool TestAABBSphere(
    const SAABB& _oBoxA,
    const SSphere& _oSphereB,
    SContactManifold& _oOutManifold) noexcept
{
  if (!TestSphereAABB(_oSphereB, _oBoxA, _oOutManifold))
  {
    return false;
  }
  _oOutManifold.Flip();
  return true;
}

bool TestSphereCapsule(
    const SSphere& _oSphereA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _oOutManifold) noexcept
{
  if (!TestCapsuleSphere(_oCapsuleB, _oSphereA, _oOutManifold))
  {
    return false;
  }
  _oOutManifold.Flip();
  return true;
}

bool TestAABBCapsule(
    const SAABB& _oBoxA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _oOutManifold) noexcept
{
  if (!TestCapsuleAABB(_oCapsuleB, _oBoxA, _oOutManifold))
  {
    return false;
  }
  _oOutManifold.Flip();
  return true;
}

bool TestPrimitivePair(
    const SCollisionPrimitive& _oPrimitiveA,
    const SCollisionPrimitive& _oPrimitiveB,
    SContactManifold& _oOutManifold) noexcept
{
  _oOutManifold.Clear();

  switch (_oPrimitiveA.m_eType)
  {
    case EColliderType::Sphere:
      switch (_oPrimitiveB.m_eType)
      {
        case EColliderType::Sphere:
          return TestSphereSphere(
              _oPrimitiveA.m_uData.m_oSphere,
              _oPrimitiveB.m_uData.m_oSphere,
              _oOutManifold);
        case EColliderType::AABB:
          return TestSphereAABB(
              _oPrimitiveA.m_uData.m_oSphere,
              _oPrimitiveB.m_uData.m_oAABB,
              _oOutManifold);
        case EColliderType::Capsule:
          return TestSphereCapsule(
              _oPrimitiveA.m_uData.m_oSphere,
              _oPrimitiveB.m_uData.m_oCapsule,
              _oOutManifold);
      }
      break;

    case EColliderType::AABB:
      switch (_oPrimitiveB.m_eType)
      {
        case EColliderType::Sphere:
          return TestAABBSphere(
              _oPrimitiveA.m_uData.m_oAABB,
              _oPrimitiveB.m_uData.m_oSphere,
              _oOutManifold);
        case EColliderType::AABB:
          return TestAABBAABB(
              _oPrimitiveA.m_uData.m_oAABB,
              _oPrimitiveB.m_uData.m_oAABB,
              _oOutManifold);
        case EColliderType::Capsule:
          return TestAABBCapsule(
              _oPrimitiveA.m_uData.m_oAABB,
              _oPrimitiveB.m_uData.m_oCapsule,
              _oOutManifold);
      }
      break;

    case EColliderType::Capsule:
      switch (_oPrimitiveB.m_eType)
      {
        case EColliderType::Sphere:
          return TestCapsuleSphere(
              _oPrimitiveA.m_uData.m_oCapsule,
              _oPrimitiveB.m_uData.m_oSphere,
              _oOutManifold);
        case EColliderType::AABB:
          return TestCapsuleAABB(
              _oPrimitiveA.m_uData.m_oCapsule,
              _oPrimitiveB.m_uData.m_oAABB,
              _oOutManifold);
        case EColliderType::Capsule:
          return TestCapsuleCapsule(
              _oPrimitiveA.m_uData.m_oCapsule,
              _oPrimitiveB.m_uData.m_oCapsule,
              _oOutManifold);
      }
      break;
  }

  return false;
}

} // namespace physics
