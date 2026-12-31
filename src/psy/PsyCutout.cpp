#include "psy/PsyCutout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace psy
{

namespace
{

constexpr float kCutoutCoordEps = 1e-6f;
constexpr float kCutoutAreaEps = 1e-5f;
constexpr float kCutoutEdgeLenSqEps = 1e-10f;
constexpr float kCutoutCrossEps = 1e-6f;
constexpr float kCutoutParallelEps = 1e-8f;

void SetCutoutError(std::string* _pOutError, const char* _pMsg) noexcept
{
  if ((_pOutError != nullptr) && (_pMsg != nullptr))
  {
    *_pOutError = _pMsg;
  }
}

[[nodiscard]] inline float Cross2D(
    const core::math::Vec2& _rv2A,
    const core::math::Vec2& _rv2B) noexcept
{
  return (_rv2A.m_fX * _rv2B.m_fY) - (_rv2A.m_fY * _rv2B.m_fX);
}

[[nodiscard]] inline float Cross2D(
    const core::math::Vec2& _rv2O,
    const core::math::Vec2& _rv2A,
    const core::math::Vec2& _rv2B) noexcept
{
  return Cross2D(_rv2A - _rv2O, _rv2B - _rv2O);
}

[[nodiscard]] inline bool IsFiniteVec2(const core::math::Vec2& _rv2V) noexcept
{
  return std::isfinite(_rv2V.m_fX) && std::isfinite(_rv2V.m_fY);
}

[[nodiscard]] inline bool IsInUnitSquare(
    const core::math::Vec2& _rv2V,
    float _fTol = 0.0f) noexcept
{
  return (_rv2V.m_fX >= -_fTol) && (_rv2V.m_fX <= (1.0f + _fTol)) &&
         (_rv2V.m_fY >= -_fTol) && (_rv2V.m_fY <= (1.0f + _fTol));
}

// Andrew's monotone chain 2D convex hull returning vertices in strictly CCW UV order.
[[nodiscard]] std::vector<core::math::Vec2> BuildConvexHullMonotoneChain(
    std::vector<core::math::Vec2>& _rvctPoints) noexcept
{
  if (_rvctPoints.size() < 3u)
  {
    return _rvctPoints;
  }

  std::sort(
      _rvctPoints.begin(),
      _rvctPoints.end(),
      [](const core::math::Vec2& _rv2A, const core::math::Vec2& _rv2B) noexcept {
        if (std::fabs(_rv2A.m_fX - _rv2B.m_fX) > kCutoutCoordEps)
        {
          return _rv2A.m_fX < _rv2B.m_fX;
        }
        return _rv2A.m_fY < _rv2B.m_fY;
      });

  // Deduplicate near-identical points.
  size_t uUniqueCount = 0u;
  for (size_t uIdx = 0u; uIdx < _rvctPoints.size(); ++uIdx)
  {
    if ((uUniqueCount == 0u) ||
        ((_rvctPoints[uIdx] - _rvctPoints[uUniqueCount - 1u]).LengthSquared() > kCutoutEdgeLenSqEps))
    {
      _rvctPoints[uUniqueCount++] = _rvctPoints[uIdx];
    }
  }
  _rvctPoints.resize(uUniqueCount);

  if (uUniqueCount < 3u)
  {
    return _rvctPoints;
  }

  std::vector<core::math::Vec2> vctHull;
  vctHull.reserve(uUniqueCount * 2u);

  // Lower hull.
  for (size_t uIdx = 0u; uIdx < uUniqueCount; ++uIdx)
  {
    while ((vctHull.size() >= 2u) &&
           (Cross2D(vctHull[vctHull.size() - 2u], vctHull.back(), _rvctPoints[uIdx]) <= kCutoutParallelEps))
    {
      vctHull.pop_back();
    }
    vctHull.push_back(_rvctPoints[uIdx]);
  }

  // Upper hull.
  const size_t uLowerSize = vctHull.size() + 1u;
  for (size_t uRev = uUniqueCount - 1u; uRev > 0u; --uRev)
  {
    const core::math::Vec2& rv2Pt = _rvctPoints[uRev - 1u];
    while ((vctHull.size() >= uLowerSize) &&
           (Cross2D(vctHull[vctHull.size() - 2u], vctHull.back(), rv2Pt) <= kCutoutParallelEps))
    {
      vctHull.pop_back();
    }
    vctHull.push_back(rv2Pt);
  }

  if (!vctHull.empty())
  {
    vctHull.pop_back(); // Last point duplicates the first point.
  }

  return vctHull;
}

// Sutherland-Hodgman clip of a CCW UV polygon against a single half-plane: dot(p, normal) >= d.
void ClipPolygonHalfPlane(
    std::vector<core::math::Vec2>& _rvctPoly,
    const core::math::Vec2& _rv2Normal,
    float _fDist) noexcept
{
  if (_rvctPoly.empty())
  {
    return;
  }

  std::vector<core::math::Vec2> vctOut;
  vctOut.reserve(_rvctPoly.size() + 2u);

  const size_t uCount = _rvctPoly.size();
  for (size_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const core::math::Vec2& rv2A = _rvctPoly[uIdx];
    const core::math::Vec2& rv2B = _rvctPoly[(uIdx + 1u) % uCount];
    const float fSideA = core::math::Dot(rv2A, _rv2Normal) - _fDist;
    const float fSideB = core::math::Dot(rv2B, _rv2Normal) - _fDist;
    const bool bInsideA = (fSideA >= -kCutoutCoordEps);
    const bool bInsideB = (fSideB >= -kCutoutCoordEps);

    if (bInsideA && bInsideB)
    {
      vctOut.push_back(rv2B);
    }
    else if (bInsideA && !bInsideB)
    {
      const float fDenom = fSideA - fSideB;
      if (std::fabs(fDenom) > kCutoutParallelEps)
      {
        const float fT = std::clamp(fSideA / fDenom, 0.0f, 1.0f);
        vctOut.push_back(rv2A + ((rv2B - rv2A) * fT));
      }
    }
    else if (!bInsideA && bInsideB)
    {
      const float fDenom = fSideA - fSideB;
      if (std::fabs(fDenom) > kCutoutParallelEps)
      {
        const float fT = std::clamp(fSideA / fDenom, 0.0f, 1.0f);
        vctOut.push_back(rv2A + ((rv2B - rv2A) * fT));
      }
      vctOut.push_back(rv2B);
    }
  }

  // Deduplicate adjacent identical vertices introduced at corners.
  _rvctPoly.clear();
  for (const core::math::Vec2& rv2Pt : vctOut)
  {
    if (_rvctPoly.empty() || ((rv2Pt - _rvctPoly.back()).LengthSquared() > kCutoutEdgeLenSqEps))
    {
      _rvctPoly.push_back(rv2Pt);
    }
  }
  while ((_rvctPoly.size() >= 2u) &&
         ((_rvctPoly.front() - _rvctPoly.back()).LengthSquared() <= kCutoutEdgeLenSqEps))
  {
    _rvctPoly.pop_back();
  }
}

void ClipPolygonToUnitSquare(std::vector<core::math::Vec2>& _rvctPoly) noexcept
{
  ClipPolygonHalfPlane(_rvctPoly, core::math::Vec2(1.0f, 0.0f), 0.0f);   // u >= 0
  ClipPolygonHalfPlane(_rvctPoly, core::math::Vec2(-1.0f, 0.0f), -1.0f); // u <= 1
  ClipPolygonHalfPlane(_rvctPoly, core::math::Vec2(0.0f, 1.0f), 0.0f);   // v >= 0
  ClipPolygonHalfPlane(_rvctPoly, core::math::Vec2(0.0f, -1.0f), -1.0f); // v <= 1

  for (core::math::Vec2& rv2Pt : _rvctPoly)
  {
    rv2Pt.m_fX = std::clamp(rv2Pt.m_fX, 0.0f, 1.0f);
    rv2Pt.m_fY = std::clamp(rv2Pt.m_fY, 0.0f, 1.0f);
  }
}

// Removes one edge from a CCW UV convex polygon by intersecting its two adjacent edges outward.
// Prefers intersections strictly inside [0, 1]^2; falls back to minimum added area if none lie in-bounds.
[[nodiscard]] bool ReduceHullOnceConservative(std::vector<core::math::Vec2>& _rvctHull) noexcept
{
  const size_t uN = _rvctHull.size();
  if (uN <= kPsyMinCutoutVertices)
  {
    return false;
  }

  size_t uBestInBoundsIdx = uN;
  float fBestInBoundsArea = std::numeric_limits<float>::max();
  core::math::Vec2 v2BestInBoundsPt{};

  size_t uBestAnyIdx = uN;
  float fBestAnyArea = std::numeric_limits<float>::max();
  core::math::Vec2 v2BestAnyPt{};

  for (size_t uIdx = 0u; uIdx < uN; ++uIdx)
  {
    const core::math::Vec2& rv2A = _rvctHull[(uIdx + uN - 1u) % uN];
    const core::math::Vec2& rv2B = _rvctHull[uIdx];
    const core::math::Vec2& rv2C = _rvctHull[(uIdx + 1u) % uN];
    const core::math::Vec2& rv2D = _rvctHull[(uIdx + 2u) % uN];

    const core::math::Vec2 v2Dir1 = rv2B - rv2A;
    const core::math::Vec2 v2Dir2 = rv2D - rv2C;
    const float fDenom = Cross2D(v2Dir1, v2Dir2);

    // Adjacent edges must converge strictly on the outside of edge (B -> C).
    if (fDenom <= kCutoutParallelEps)
    {
      continue;
    }

    const core::math::Vec2 v2Edge = rv2C - rv2B;
    const float fT = Cross2D(v2Edge, v2Dir2) / fDenom;
    const float fS = Cross2D(v2Dir1, v2Edge) / fDenom;
    if (!std::isfinite(fT) || !std::isfinite(fS) || (fT < -kCutoutCoordEps) || (fS < -kCutoutCoordEps))
    {
      continue;
    }

    const float fSafeT = std::max(fT, 0.0f);
    const core::math::Vec2 v2Intersect = rv2B + (v2Dir1 * fSafeT);
    if (!IsFiniteVec2(v2Intersect))
    {
      continue;
    }

    const float fAddedArea = 0.5f * std::fabs(Cross2D(v2Intersect - rv2B, v2Edge));
    if (!std::isfinite(fAddedArea))
    {
      continue;
    }

    if (IsInUnitSquare(v2Intersect, 0.0f))
    {
      if (fAddedArea < fBestInBoundsArea)
      {
        fBestInBoundsArea = fAddedArea;
        uBestInBoundsIdx = uIdx;
        v2BestInBoundsPt = v2Intersect;
      }
    }
    if (fAddedArea < fBestAnyArea)
    {
      fBestAnyArea = fAddedArea;
      uBestAnyIdx = uIdx;
      v2BestAnyPt = v2Intersect;
    }
  }

  const bool bUseInBounds = (uBestInBoundsIdx < uN);
  const size_t uChosenIdx = bUseInBounds ? uBestInBoundsIdx : uBestAnyIdx;
  if (uChosenIdx >= uN)
  {
    return false;
  }

  const core::math::Vec2 v2Replacement = bUseInBounds ? v2BestInBoundsPt : v2BestAnyPt;
  const size_t uNextIdx = (uChosenIdx + 1u) % uN;

  // Replace vertices (uChosenIdx, uNextIdx) with the single outward intersection vertex.
  if (uNextIdx > uChosenIdx)
  {
    _rvctHull[uChosenIdx] = v2Replacement;
    _rvctHull.erase(_rvctHull.begin() + static_cast<std::ptrdiff_t>(uNextIdx));
  }
  else
  {
    // Wrap-around edge (uN - 1 -> 0): replace last vertex and remove vertex 0.
    _rvctHull[uChosenIdx] = v2Replacement;
    _rvctHull.erase(_rvctHull.begin());
  }

  return true;
}

} // namespace

float ComputePolygonSignedAreaUv(
    const core::math::Vec2* _pVertices,
    uint32_t _uVertexCount) noexcept
{
  if ((_pVertices == nullptr) || (_uVertexCount < kPsyMinCutoutVertices))
  {
    return 0.0f;
  }

  double dTwiceArea = 0.0;
  for (uint32_t uIdx = 0u; uIdx < _uVertexCount; ++uIdx)
  {
    const core::math::Vec2& rv2A = _pVertices[uIdx];
    const core::math::Vec2& rv2B = _pVertices[(uIdx + 1u) % _uVertexCount];
    dTwiceArea += (static_cast<double>(rv2A.m_fX) * static_cast<double>(rv2B.m_fY)) -
                  (static_cast<double>(rv2B.m_fX) * static_cast<double>(rv2A.m_fY));
  }
  return static_cast<float>(0.5 * dTwiceArea);
}

float ComputePolygonAreaUv(
    const core::math::Vec2* _pVertices,
    uint32_t _uVertexCount) noexcept
{
  return std::fabs(ComputePolygonSignedAreaUv(_pVertices, _uVertexCount));
}

bool IsPointInsideCutoutPolygon(
    const SPsyCutoutPolygon& _roPolygon,
    const core::math::Vec2& _rv2Point,
    float _fEpsilon) noexcept
{
  if (!IsFiniteVec2(_rv2Point))
  {
    return false;
  }

  const uint32_t uN = _roPolygon.GetVertexCount();
  // Stored polygon is canonicalized to CW in top-down UV space (signedAreaUv < 0),
  // which means the interior lies to the RIGHT of each directed edge (Cross2D(edge, pt - v0) <= eps).
  const float fSignedArea = ComputePolygonSignedAreaUv(_roPolygon.m_av2Vertices, uN);
  const float fSign = (fSignedArea >= 0.0f) ? 1.0f : -1.0f;

  for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
  {
    const core::math::Vec2& rv2A = _roPolygon.m_av2Vertices[uIdx];
    const core::math::Vec2& rv2B = _roPolygon.m_av2Vertices[(uIdx + 1u) % uN];
    const float fCross = Cross2D(rv2B - rv2A, _rv2Point - rv2A) * fSign;
    if (fCross < -_fEpsilon)
    {
      return false;
    }
  }
  return true;
}

bool ValidateAndBuildCutoutPolygon(
    const core::math::Vec2* _pVertices,
    uint32_t _uVertexCount,
    SPsyCutoutPolygon& _roOutPolygon,
    std::string* _pOutError) noexcept
{
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }

  if ((_pVertices == nullptr) ||
      (_uVertexCount < kPsyMinCutoutVertices) ||
      (_uVertexCount > kPsyMaxCutoutVertices))
  {
    SetCutoutError(_pOutError, "Cutout polygon must contain between 3 and 8 vertices.");
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < _uVertexCount; ++uIdx)
  {
    if (!IsFiniteVec2(_pVertices[uIdx]))
    {
      SetCutoutError(_pOutError, "Cutout polygon vertex coordinates must be finite.");
      return false;
    }
    if (!IsInUnitSquare(_pVertices[uIdx], 0.0f))
    {
      SetCutoutError(_pOutError, "Cutout polygon vertex coordinates must lie within [0.0, 1.0].");
      return false;
    }
  }

  // Reject duplicate/degenerate edges and verify strict convexity + consistent winding.
  int32_t iWindingSign = 0;
  for (uint32_t uIdx = 0u; uIdx < _uVertexCount; ++uIdx)
  {
    const core::math::Vec2& rv2Prev = _pVertices[uIdx];
    const core::math::Vec2& rv2Curr = _pVertices[(uIdx + 1u) % _uVertexCount];
    const core::math::Vec2& rv2Next = _pVertices[(uIdx + 2u) % _uVertexCount];

    const core::math::Vec2 v2E0 = rv2Curr - rv2Prev;
    const core::math::Vec2 v2E1 = rv2Next - rv2Curr;
    if (v2E0.LengthSquared() <= kCutoutEdgeLenSqEps)
    {
      SetCutoutError(_pOutError, "Cutout polygon contains duplicate or zero-length edges.");
      return false;
    }

    const float fCross = Cross2D(v2E0, v2E1);
    if (std::fabs(fCross) > kCutoutCrossEps)
    {
      const int32_t iSign = (fCross > 0.0f) ? 1 : -1;
      if (iWindingSign == 0)
      {
        iWindingSign = iSign;
      }
      else if (iWindingSign != iSign)
      {
        SetCutoutError(_pOutError, "Cutout polygon must be convex with consistent winding.");
        return false;
      }
    }
  }

  if (iWindingSign == 0)
  {
    SetCutoutError(_pOutError, "Cutout polygon vertices are collinear (zero area).");
    return false;
  }

  const float fSignedAreaUv = ComputePolygonSignedAreaUv(_pVertices, _uVertexCount);
  const float fAbsArea = std::fabs(fSignedAreaUv);
  if (!std::isfinite(fAbsArea) || (fAbsArea <= kCutoutAreaEps))
  {
    SetCutoutError(_pOutError, "Cutout polygon area is degenerate or too small.");
    return false;
  }

  // Half-plane check: for every directed edge, all other vertices must lie on the same side.
  // This rejects self-intersecting polygons (e.g. star/pentagram) that have consistent turn signs.
  const float fExpectedSign = static_cast<float>(iWindingSign);
  for (uint32_t uEdge = 0u; uEdge < _uVertexCount; ++uEdge)
  {
    const core::math::Vec2& rv2A = _pVertices[uEdge];
    const core::math::Vec2& rv2B = _pVertices[(uEdge + 1u) % _uVertexCount];
    const core::math::Vec2 v2Dir = rv2B - rv2A;

    for (uint32_t uOther = 0u; uOther < _uVertexCount; ++uOther)
    {
      if ((uOther == uEdge) || (uOther == ((uEdge + 1u) % _uVertexCount)))
      {
        continue;
      }
      const float fSide = Cross2D(v2Dir, _pVertices[uOther] - rv2A) * fExpectedSign;
      if (fSide < -kCutoutCrossEps)
      {
        SetCutoutError(_pOutError, "Cutout polygon is self-intersecting or non-convex.");
        return false;
      }
    }
  }

  // Build canonicalized polygon: CCW in local billboard XY space == CW in top-down UV space
  // (signedAreaUv < 0). If input was CCW in UV space (signedAreaUv > 0), reverse vertex order.
  SPsyCutoutPolygon oOut = SPsyCutoutPolygon::MakeDefaultQuad();
  oOut.m_uVertexCount = _uVertexCount;
  oOut.m_fArea = fAbsArea;
  oOut.m_bIsCustomCutout = 1u;

  const bool bNeedsReverse = (fSignedAreaUv > 0.0f);
  for (uint32_t uIdx = 0u; uIdx < _uVertexCount; ++uIdx)
  {
    const uint32_t uSrcIdx = bNeedsReverse ? (_uVertexCount - 1u - uIdx) : uIdx;
    oOut.m_av2Vertices[uIdx] = _pVertices[uSrcIdx];
  }
  for (uint32_t uIdx = _uVertexCount; uIdx < kPsyMaxCutoutVertices; ++uIdx)
  {
    oOut.m_av2Vertices[uIdx] = core::math::Vec2(0.0f, 0.0f);
  }

  _roOutPolygon = oOut;
  return true;
}

SPsyCutoutPolygon ComputeCutoutFromAlphaMask(
    const uint8_t* _pRgba,
    uint32_t _uWidth,
    uint32_t _uHeight,
    const SPsyCutoutBuildConfig& _roConfig,
    SPsyCutoutBuildResult* _pOutResult) noexcept
{
  SPsyCutoutPolygon oFallback = SPsyCutoutPolygon::MakeDefaultQuad();
  oFallback.m_uAlphaThreshold = _roConfig.m_uAlphaThreshold;
  oFallback.m_uMaxVertices = static_cast<uint8_t>(std::clamp(
      static_cast<uint32_t>(_roConfig.m_uMaxVertices),
      kPsyMinCutoutVertices,
      kPsyMaxCutoutVertices));
  oFallback.m_fMinAreaSavings = std::isfinite(_roConfig.m_fMinAreaSavings)
                                    ? std::clamp(_roConfig.m_fMinAreaSavings, 0.0f, 0.99f)
                                    : kPsyDefaultCutoutMinAreaSavings;

  SPsyCutoutBuildResult oRes{};
  oRes.m_bSuccess = true;
  oRes.m_bUsedQuadFallback = true;
  oRes.m_fPolygonArea = 1.0f;

  if ((_pRgba == nullptr) || (_uWidth == 0u) || (_uHeight == 0u))
  {
    oRes.m_bSuccess = false;
    oRes.m_sReason = "Invalid RGBA8 image buffer or zero dimensions; falling back to unit quad.";
    if (_pOutResult != nullptr)
    {
      *_pOutResult = oRes;
    }
    return oFallback;
  }

  const uint32_t uMaxVerts = oFallback.m_uMaxVertices;
  const float fInvW = 1.0f / static_cast<float>(_uWidth);
  const float fInvH = 1.0f / static_cast<float>(_uHeight);

  // Collect the 4 extreme corners of each scanline's visible pixel span [xMin, xMax + 1] x [y, y + 1].
  // Because every visible pixel on row y lies inside that span, the convex hull of these corners
  // strictly contains 100% of all visible pixels' full texel footprints.
  std::vector<core::math::Vec2> vctPoints;
  vctPoints.reserve(static_cast<size_t>(_uHeight) * 4u);

  uint32_t uVisibleCount = 0u;
  for (uint32_t uY = 0u; uY < _uHeight; ++uY)
  {
    uint32_t uMinX = _uWidth;
    uint32_t uMaxX = 0u;
    const size_t uRowBase = static_cast<size_t>(uY) * static_cast<size_t>(_uWidth) * 4u;

    for (uint32_t uX = 0u; uX < _uWidth; ++uX)
    {
      const uint8_t uAlpha = _pRgba[uRowBase + (static_cast<size_t>(uX) * 4u) + 3u];
      if (uAlpha > _roConfig.m_uAlphaThreshold)
      {
        ++uVisibleCount;
        if (uX < uMinX)
        {
          uMinX = uX;
        }
        if (uX > uMaxX)
        {
          uMaxX = uX;
        }
      }
    }

    if (uMinX < _uWidth)
    {
      const float fU0 = static_cast<float>(uMinX) * fInvW;
      const float fU1 = static_cast<float>(uMaxX + 1u) * fInvW;
      const float fV0 = static_cast<float>(uY) * fInvH;
      const float fV1 = static_cast<float>(uY + 1u) * fInvH;
      vctPoints.emplace_back(fU0, fV0);
      vctPoints.emplace_back(fU1, fV0);
      vctPoints.emplace_back(fU0, fV1);
      vctPoints.emplace_back(fU1, fV1);
    }
  }

  oRes.m_uVisiblePixelCount = uVisibleCount;
  if (uVisibleCount == 0u)
  {
    oRes.m_sReason = "No pixels above alpha threshold; falling back to unit quad.";
    if (_pOutResult != nullptr)
    {
      *_pOutResult = oRes;
    }
    return oFallback;
  }

  std::vector<core::math::Vec2> vctHull = BuildConvexHullMonotoneChain(vctPoints);
  oRes.m_uRawHullVertexCount = static_cast<uint32_t>(vctHull.size());

  if (vctHull.size() < kPsyMinCutoutVertices)
  {
    oRes.m_sReason = "Degenerate convex hull (< 3 vertices); falling back to unit quad.";
    if (_pOutResult != nullptr)
    {
      *_pOutResult = oRes;
    }
    return oFallback;
  }

  // Conservatively reduce to <= uMaxVerts while keeping vertices inside [0, 1]^2.
  bool bReductionValid = true;
  for (uint32_t uPass = 0u; uPass < 4u; ++uPass)
  {
    while (vctHull.size() > uMaxVerts)
    {
      if (!ReduceHullOnceConservative(vctHull))
      {
        bReductionValid = false;
        break;
      }
    }

    if (!bReductionValid)
    {
      break;
    }

    bool bAnyOutOfBounds = false;
    for (const core::math::Vec2& rv2Pt : vctHull)
    {
      if (!IsInUnitSquare(rv2Pt, 0.0f))
      {
        bAnyOutOfBounds = true;
        break;
      }
    }

    if (!bAnyOutOfBounds)
    {
      break;
    }

    ClipPolygonToUnitSquare(vctHull);
    if (vctHull.size() < kPsyMinCutoutVertices)
    {
      bReductionValid = false;
      break;
    }
    if (vctHull.size() <= uMaxVerts)
    {
      break;
    }
  }

  if (!bReductionValid || (vctHull.size() < kPsyMinCutoutVertices) || (vctHull.size() > uMaxVerts))
  {
    oRes.m_sReason = "Conservative reduction could not converge within vertex budget; falling back to unit quad.";
    if (_pOutResult != nullptr)
    {
      *_pOutResult = oRes;
    }
    return oFallback;
  }

  SPsyCutoutPolygon oBuilt{};
  std::string sValidateErr;
  if (!ValidateAndBuildCutoutPolygon(
          vctHull.data(),
          static_cast<uint32_t>(vctHull.size()),
          oBuilt,
          &sValidateErr))
  {
    oRes.m_sReason = "Reduced cutout failed validation (" + sValidateErr + "); falling back to unit quad.";
    if (_pOutResult != nullptr)
    {
      *_pOutResult = oRes;
    }
    return oFallback;
  }

  oBuilt.m_uAlphaThreshold = _roConfig.m_uAlphaThreshold;
  oBuilt.m_uMaxVertices = static_cast<uint8_t>(uMaxVerts);
  oBuilt.m_fMinAreaSavings = oFallback.m_fMinAreaSavings;

  const float fSavings = 1.0f - oBuilt.m_fArea;
  oRes.m_fPolygonArea = oBuilt.m_fArea;

  if (fSavings < oFallback.m_fMinAreaSavings)
  {
    oRes.m_bUsedQuadFallback = true;
    oRes.m_sReason = "Area savings below threshold; falling back to unit quad.";
    if (_pOutResult != nullptr)
    {
      *_pOutResult = oRes;
    }
    return oFallback;
  }

  oRes.m_bUsedQuadFallback = false;
  oRes.m_sReason = "Computed conservative convex cutout polygon.";
  if (_pOutResult != nullptr)
  {
    *_pOutResult = oRes;
  }
  return oBuilt;
}

} // namespace psy
