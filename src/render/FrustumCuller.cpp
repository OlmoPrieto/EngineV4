#include "render/FrustumCuller.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#if defined(__aarch64__) || defined(_M_ARM64)
  #include <arm_neon.h>
  #define ENGINE_FRUSTUM_SIMD_NEON 1
#elif defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
  #include <emmintrin.h>
  #define ENGINE_FRUSTUM_SIMD_SSE2 1
#endif

namespace render
{

namespace
{

constexpr std::uint32_t kFrustumPlaneCount = 6u;
constexpr float kMaxFiniteBound = 1.0e18f;

[[nodiscard]] constexpr std::uint32_t AlignBatchSizeTo4(std::uint32_t _uBatchSize) noexcept
{
  const std::uint32_t uClamped = (_uBatchSize < 4u) ? 4u : _uBatchSize;
  return (uClamped + 3u) & ~3u;
}

[[nodiscard]] inline float ClampInfiniteBound(float _fValue) noexcept
{
  if (_fValue > kMaxFiniteBound)
  {
    return kMaxFiniteBound;
  }
  if (_fValue < -kMaxFiniteBound)
  {
    return -kMaxFiniteBound;
  }
  return _fValue;
}

inline void PackAABBToCenterExtents(const core::math::AABB& _rBox,
                                    float& _rfCenterX,
                                    float& _rfCenterY,
                                    float& _rfCenterZ,
                                    float& _rfExtentX,
                                    float& _rfExtentY,
                                    float& _rfExtentZ) noexcept
{
  const float fMinX = _rBox.m_v3Min.m_fX;
  const float fMinY = _rBox.m_v3Min.m_fY;
  const float fMinZ = _rBox.m_v3Min.m_fZ;
  const float fMaxX = _rBox.m_v3Max.m_fX;
  const float fMaxY = _rBox.m_v3Max.m_fY;
  const float fMaxZ = _rBox.m_v3Max.m_fZ;

  // Reject inverted AABBs (including AABB::Empty()) and any NaN coordinates.
  if (!(fMinX <= fMaxX) || !(fMinY <= fMaxY) || !(fMinZ <= fMaxZ))
  {
    _rfCenterX = 0.0f;
    _rfCenterY = 0.0f;
    _rfCenterZ = 0.0f;
    _rfExtentX = -1.0f;
    _rfExtentY = -1.0f;
    _rfExtentZ = -1.0f;
    return;
  }

  // Fast path: all finite coordinates.
  if (std::isfinite(fMinX) && std::isfinite(fMinY) && std::isfinite(fMinZ) &&
      std::isfinite(fMaxX) && std::isfinite(fMaxY) && std::isfinite(fMaxZ))
  {
    _rfCenterX = (fMinX + fMaxX) * 0.5f;
    _rfCenterY = (fMinY + fMaxY) * 0.5f;
    _rfCenterZ = (fMinZ + fMaxZ) * 0.5f;
    _rfExtentX = (fMaxX - fMinX) * 0.5f;
    _rfExtentY = (fMaxY - fMinY) * 0.5f;
    _rfExtentZ = (fMaxZ - fMinZ) * 0.5f;
    return;
  }

  // Valid AABB with +/-inf bounds: clamp to huge finite range to prevent 0 * inf = NaN.
  const float fClampedMinX = ClampInfiniteBound(fMinX);
  const float fClampedMinY = ClampInfiniteBound(fMinY);
  const float fClampedMinZ = ClampInfiniteBound(fMinZ);
  const float fClampedMaxX = ClampInfiniteBound(fMaxX);
  const float fClampedMaxY = ClampInfiniteBound(fMaxY);
  const float fClampedMaxZ = ClampInfiniteBound(fMaxZ);

  _rfCenterX = (fClampedMinX + fClampedMaxX) * 0.5f;
  _rfCenterY = (fClampedMinY + fClampedMaxY) * 0.5f;
  _rfCenterZ = (fClampedMinZ + fClampedMaxZ) * 0.5f;
  _rfExtentX = (fClampedMaxX - fClampedMinX) * 0.5f;
  _rfExtentY = (fClampedMaxY - fClampedMinY) * 0.5f;
  _rfExtentZ = (fClampedMaxZ - fClampedMinZ) * 0.5f;
}

[[nodiscard]] inline std::uint8_t EvaluateSingleAABB(const SCullFrustum& _rFrustum,
                                                     float _fCx,
                                                     float _fCy,
                                                     float _fCz,
                                                     float _fEx,
                                                     float _fEy,
                                                     float _fEz) noexcept
{
  const bool bValid = (_fEx >= 0.0f) && (_fEy >= 0.0f) && (_fEz >= 0.0f);
  std::uint32_t uVisible = bValid ? 1u : 0u;

  for (std::uint32_t uPlane = 0u; uPlane < kFrustumPlaneCount; ++uPlane)
  {
    const float fCenterDist =
        (_rFrustum.m_afNormalX[uPlane] * _fCx + _rFrustum.m_afNormalY[uPlane] * _fCy) +
        (_rFrustum.m_afNormalZ[uPlane] * _fCz + _rFrustum.m_afDistance[uPlane]);
    const float fRadius =
        (_rFrustum.m_afAbsNormalX[uPlane] * _fEx + _rFrustum.m_afAbsNormalY[uPlane] * _fEy) +
        (_rFrustum.m_afAbsNormalZ[uPlane] * _fEz);
    uVisible &= static_cast<std::uint32_t>((fCenterDist + fRadius) >= 0.0f);
  }

  return static_cast<std::uint8_t>(uVisible);
}

inline void Evaluate4AABBs(const SCullFrustum& _rFrustum,
                           const float* _pCx,
                           const float* _pCy,
                           const float* _pCz,
                           const float* _pEx,
                           const float* _pEy,
                           const float* _pEz,
                           std::uint8_t* _pOutVisibility) noexcept
{
#if defined(ENGINE_FRUSTUM_SIMD_NEON)
  const float32x4_t vCx = vld1q_f32(_pCx);
  const float32x4_t vCy = vld1q_f32(_pCy);
  const float32x4_t vCz = vld1q_f32(_pCz);
  const float32x4_t vEx = vld1q_f32(_pEx);
  const float32x4_t vEy = vld1q_f32(_pEy);
  const float32x4_t vEz = vld1q_f32(_pEz);
  const float32x4_t vZero = vdupq_n_f32(0.0f);

  uint32x4_t vMask = vandq_u32(vcgeq_f32(vEx, vZero), vcgeq_f32(vEy, vZero));
  vMask = vandq_u32(vMask, vcgeq_f32(vEz, vZero));

  for (std::uint32_t uPlane = 0u; uPlane < kFrustumPlaneCount; ++uPlane)
  {
    const float32x4_t vNx = vdupq_n_f32(_rFrustum.m_afNormalX[uPlane]);
    const float32x4_t vNy = vdupq_n_f32(_rFrustum.m_afNormalY[uPlane]);
    const float32x4_t vNz = vdupq_n_f32(_rFrustum.m_afNormalZ[uPlane]);
    const float32x4_t vD = vdupq_n_f32(_rFrustum.m_afDistance[uPlane]);

    const float32x4_t vAbsNx = vdupq_n_f32(_rFrustum.m_afAbsNormalX[uPlane]);
    const float32x4_t vAbsNy = vdupq_n_f32(_rFrustum.m_afAbsNormalY[uPlane]);
    const float32x4_t vAbsNz = vdupq_n_f32(_rFrustum.m_afAbsNormalZ[uPlane]);

    const float32x4_t vCenterDist = vaddq_f32(
        vaddq_f32(vmulq_f32(vNx, vCx), vmulq_f32(vNy, vCy)),
        vaddq_f32(vmulq_f32(vNz, vCz), vD));
    const float32x4_t vRadius = vaddq_f32(
        vaddq_f32(vmulq_f32(vAbsNx, vEx), vmulq_f32(vAbsNy, vEy)),
        vmulq_f32(vAbsNz, vEz));

    const uint32x4_t vPlanePass = vcgeq_f32(vaddq_f32(vCenterDist, vRadius), vZero);
    vMask = vandq_u32(vMask, vPlanePass);
  }

  alignas(16) std::uint32_t auLaneMask[4];
  vst1q_u32(auLaneMask, vMask);
  _pOutVisibility[0] = static_cast<std::uint8_t>(auLaneMask[0] != 0u);
  _pOutVisibility[1] = static_cast<std::uint8_t>(auLaneMask[1] != 0u);
  _pOutVisibility[2] = static_cast<std::uint8_t>(auLaneMask[2] != 0u);
  _pOutVisibility[3] = static_cast<std::uint8_t>(auLaneMask[3] != 0u);
#elif defined(ENGINE_FRUSTUM_SIMD_SSE2)
  const __m128 vCx = _mm_loadu_ps(_pCx);
  const __m128 vCy = _mm_loadu_ps(_pCy);
  const __m128 vCz = _mm_loadu_ps(_pCz);
  const __m128 vEx = _mm_loadu_ps(_pEx);
  const __m128 vEy = _mm_loadu_ps(_pEy);
  const __m128 vEz = _mm_loadu_ps(_pEz);
  const __m128 vZero = _mm_setzero_ps();

  __m128 vMask = _mm_and_ps(_mm_cmpge_ps(vEx, vZero), _mm_cmpge_ps(vEy, vZero));
  vMask = _mm_and_ps(vMask, _mm_cmpge_ps(vEz, vZero));

  for (std::uint32_t uPlane = 0u; uPlane < kFrustumPlaneCount; ++uPlane)
  {
    const __m128 vNx = _mm_set1_ps(_rFrustum.m_afNormalX[uPlane]);
    const __m128 vNy = _mm_set1_ps(_rFrustum.m_afNormalY[uPlane]);
    const __m128 vNz = _mm_set1_ps(_rFrustum.m_afNormalZ[uPlane]);
    const __m128 vD = _mm_set1_ps(_rFrustum.m_afDistance[uPlane]);

    const __m128 vAbsNx = _mm_set1_ps(_rFrustum.m_afAbsNormalX[uPlane]);
    const __m128 vAbsNy = _mm_set1_ps(_rFrustum.m_afAbsNormalY[uPlane]);
    const __m128 vAbsNz = _mm_set1_ps(_rFrustum.m_afAbsNormalZ[uPlane]);

    const __m128 vCenterDist = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(vNx, vCx), _mm_mul_ps(vNy, vCy)),
        _mm_add_ps(_mm_mul_ps(vNz, vCz), vD));
    const __m128 vRadius = _mm_add_ps(
        _mm_add_ps(_mm_mul_ps(vAbsNx, vEx), _mm_mul_ps(vAbsNy, vEy)),
        _mm_mul_ps(vAbsNz, vEz));

    const __m128 vPlanePass = _mm_cmpge_ps(_mm_add_ps(vCenterDist, vRadius), vZero);
    vMask = _mm_and_ps(vMask, vPlanePass);
  }

  const int iBitMask = _mm_movemask_ps(vMask);
  _pOutVisibility[0] = static_cast<std::uint8_t>((iBitMask >> 0) & 1);
  _pOutVisibility[1] = static_cast<std::uint8_t>((iBitMask >> 1) & 1);
  _pOutVisibility[2] = static_cast<std::uint8_t>((iBitMask >> 2) & 1);
  _pOutVisibility[3] = static_cast<std::uint8_t>((iBitMask >> 3) & 1);
#else
  for (std::uint32_t uLane = 0u; uLane < 4u; ++uLane)
  {
    _pOutVisibility[uLane] = EvaluateSingleAABB(
        _rFrustum,
        _pCx[uLane],
        _pCy[uLane],
        _pCz[uLane],
        _pEx[uLane],
        _pEy[uLane],
        _pEz[uLane]);
  }
#endif
}

void CullSoARange(const SCullFrustum& _rFrustum,
                  const SCullBoundsSoA& _rBounds,
                  std::uint8_t* _pOutVisibility,
                  std::uint32_t _uBegin,
                  std::uint32_t _uEnd) noexcept
{
  const float* pCx = _rBounds.CenterX();
  const float* pCy = _rBounds.CenterY();
  const float* pCz = _rBounds.CenterZ();
  const float* pEx = _rBounds.ExtentX();
  const float* pEy = _rBounds.ExtentY();
  const float* pEz = _rBounds.ExtentZ();

  std::uint32_t uIdx = _uBegin;
  for (; uIdx + 4u <= _uEnd; uIdx += 4u)
  {
    Evaluate4AABBs(
        _rFrustum,
        pCx + uIdx,
        pCy + uIdx,
        pCz + uIdx,
        pEx + uIdx,
        pEy + uIdx,
        pEz + uIdx,
        _pOutVisibility + uIdx);
  }

  for (; uIdx < _uEnd; ++uIdx)
  {
    _pOutVisibility[uIdx] = EvaluateSingleAABB(
        _rFrustum,
        pCx[uIdx],
        pCy[uIdx],
        pCz[uIdx],
        pEx[uIdx],
        pEy[uIdx],
        pEz[uIdx]);
  }
}

void CullAABBsRange(const SCullFrustum& _rFrustum,
                    const core::math::AABB* _pBoxes,
                    std::uint8_t* _pOutVisibility,
                    std::uint32_t _uBegin,
                    std::uint32_t _uEnd) noexcept
{
  std::uint32_t uIdx = _uBegin;
  for (; uIdx + 4u <= _uEnd; uIdx += 4u)
  {
    alignas(16) float afCx[4];
    alignas(16) float afCy[4];
    alignas(16) float afCz[4];
    alignas(16) float afEx[4];
    alignas(16) float afEy[4];
    alignas(16) float afEz[4];

    for (std::uint32_t uLane = 0u; uLane < 4u; ++uLane)
    {
      PackAABBToCenterExtents(
          _pBoxes[uIdx + uLane],
          afCx[uLane],
          afCy[uLane],
          afCz[uLane],
          afEx[uLane],
          afEy[uLane],
          afEz[uLane]);
    }

    Evaluate4AABBs(_rFrustum, afCx, afCy, afCz, afEx, afEy, afEz, _pOutVisibility + uIdx);
  }

  for (; uIdx < _uEnd; ++uIdx)
  {
    float fCx = 0.0f;
    float fCy = 0.0f;
    float fCz = 0.0f;
    float fEx = 0.0f;
    float fEy = 0.0f;
    float fEz = 0.0f;
    PackAABBToCenterExtents(_pBoxes[uIdx], fCx, fCy, fCz, fEx, fEy, fEz);
    _pOutVisibility[uIdx] = EvaluateSingleAABB(_rFrustum, fCx, fCy, fCz, fEx, fEy, fEz);
  }
}

[[nodiscard]] std::uint32_t CountVisible(const std::uint8_t* _pVisibility, std::uint32_t _uCount) noexcept
{
  std::uint32_t uVisible = 0u;
  for (std::uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    uVisible += static_cast<std::uint32_t>(_pVisibility[uIdx] != 0u);
  }
  return uVisible;
}

} // namespace

// -----------------------------------------------------------------------------
// SCullFrustum
// -----------------------------------------------------------------------------

SCullFrustum SCullFrustum::FromFrustum(const core::math::Frustum& _rFrustum) noexcept
{
  SCullFrustum oOut{};
  for (std::uint32_t uPlane = 0u; uPlane < kFrustumPlaneCount; ++uPlane)
  {
    const core::math::Plane& rPlane = _rFrustum.m_aoPlanes[uPlane];
    oOut.m_afNormalX[uPlane] = rPlane.m_v3Normal.m_fX;
    oOut.m_afNormalY[uPlane] = rPlane.m_v3Normal.m_fY;
    oOut.m_afNormalZ[uPlane] = rPlane.m_v3Normal.m_fZ;
    oOut.m_afDistance[uPlane] = rPlane.m_fDistance;
    oOut.m_afAbsNormalX[uPlane] = std::fabs(rPlane.m_v3Normal.m_fX);
    oOut.m_afAbsNormalY[uPlane] = std::fabs(rPlane.m_v3Normal.m_fY);
    oOut.m_afAbsNormalZ[uPlane] = std::fabs(rPlane.m_v3Normal.m_fZ);
  }

  // Pad lanes 6 and 7 with neutral always-pass planes (0*x + 0*y + 0*z + 1 >= 0).
  for (std::uint32_t uPad = kFrustumPlaneCount; uPad < 8u; ++uPad)
  {
    oOut.m_afNormalX[uPad] = 0.0f;
    oOut.m_afNormalY[uPad] = 0.0f;
    oOut.m_afNormalZ[uPad] = 0.0f;
    oOut.m_afDistance[uPad] = 1.0f;
    oOut.m_afAbsNormalX[uPad] = 0.0f;
    oOut.m_afAbsNormalY[uPad] = 0.0f;
    oOut.m_afAbsNormalZ[uPad] = 0.0f;
  }

  return oOut;
}

SCullFrustum SCullFrustum::FromViewProj(const core::math::Mat4& _m4ViewProj, bool _bNormalizePlanes) noexcept
{
  return FromFrustum(core::math::Frustum::FromViewProj(_m4ViewProj, _bNormalizePlanes));
}

// -----------------------------------------------------------------------------
// SCullBoundsSoA
// -----------------------------------------------------------------------------

void SCullBoundsSoA::Reserve(std::uint32_t _uCapacity)
{
  m_vctCenterX.reserve(_uCapacity);
  m_vctCenterY.reserve(_uCapacity);
  m_vctCenterZ.reserve(_uCapacity);
  m_vctExtentX.reserve(_uCapacity);
  m_vctExtentY.reserve(_uCapacity);
  m_vctExtentZ.reserve(_uCapacity);
}

void SCullBoundsSoA::Clear() noexcept
{
  m_vctCenterX.clear();
  m_vctCenterY.clear();
  m_vctCenterZ.clear();
  m_vctExtentX.clear();
  m_vctExtentY.clear();
  m_vctExtentZ.clear();
}

void SCullBoundsSoA::Resize(std::uint32_t _uCount)
{
  m_vctCenterX.resize(_uCount);
  m_vctCenterY.resize(_uCount);
  m_vctCenterZ.resize(_uCount);
  m_vctExtentX.resize(_uCount);
  m_vctExtentY.resize(_uCount);
  m_vctExtentZ.resize(_uCount);
}

void SCullBoundsSoA::Add(const core::math::AABB& _rBox)
{
  float fCx = 0.0f;
  float fCy = 0.0f;
  float fCz = 0.0f;
  float fEx = 0.0f;
  float fEy = 0.0f;
  float fEz = 0.0f;
  PackAABBToCenterExtents(_rBox, fCx, fCy, fCz, fEx, fEy, fEz);

  m_vctCenterX.push_back(fCx);
  m_vctCenterY.push_back(fCy);
  m_vctCenterZ.push_back(fCz);
  m_vctExtentX.push_back(fEx);
  m_vctExtentY.push_back(fEy);
  m_vctExtentZ.push_back(fEz);
}

void SCullBoundsSoA::AddCenterExtents(const core::math::Vec3& _v3Center, const core::math::Vec3& _v3HalfExtents)
{
  m_vctCenterX.push_back(_v3Center.m_fX);
  m_vctCenterY.push_back(_v3Center.m_fY);
  m_vctCenterZ.push_back(_v3Center.m_fZ);
  m_vctExtentX.push_back(_v3HalfExtents.m_fX);
  m_vctExtentY.push_back(_v3HalfExtents.m_fY);
  m_vctExtentZ.push_back(_v3HalfExtents.m_fZ);
}

void SCullBoundsSoA::SetFromAABBs(const core::math::AABB* _pBoxes, std::uint32_t _uCount)
{
  if (_pBoxes == nullptr || _uCount == 0u)
  {
    Clear();
    return;
  }

  Resize(_uCount);
  for (std::uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    PackAABBToCenterExtents(
        _pBoxes[uIdx],
        m_vctCenterX[uIdx],
        m_vctCenterY[uIdx],
        m_vctCenterZ[uIdx],
        m_vctExtentX[uIdx],
        m_vctExtentY[uIdx],
        m_vctExtentZ[uIdx]);
  }
}

// -----------------------------------------------------------------------------
// CFrustumCuller
// -----------------------------------------------------------------------------

void CFrustumCuller::Reserve(std::uint32_t _uMaxItems)
{
  m_vctVisibility.reserve(_uMaxItems);
  m_vctVisibleIndices.reserve(_uMaxItems);
}

SFrustumCullStats CFrustumCuller::CullSoAToBuffer(const SCullFrustum& _rFrustum,
                                                  const SCullBoundsSoA& _rBounds,
                                                  std::uint8_t* _pOutVisibility,
                                                  core::jobs::CJobSystem* _pJobSystem,
                                                  const SFrustumCullConfig& _rConfig) noexcept
{
  SFrustumCullStats oStats{};
  const std::uint32_t uCount = _rBounds.Count();
  if (uCount == 0u || _pOutVisibility == nullptr)
  {
    return oStats;
  }

  const bool bUseParallel = (_pJobSystem != nullptr) && _pJobSystem->IsInitialized() &&
                            !_pJobSystem->IsSingleThreaded() && (uCount >= _rConfig.m_uParallelThreshold);

  if (bUseParallel)
  {
    const std::uint32_t uBatchSize = AlignBatchSizeTo4(_rConfig.m_uParallelBatchSize);
    _pJobSystem->ParallelFor(
        uCount,
        uBatchSize,
        [&_rFrustum, &_rBounds, _pOutVisibility](std::uint32_t _uBegin, std::uint32_t _uEnd) {
          CullSoARange(_rFrustum, _rBounds, _pOutVisibility, _uBegin, _uEnd);
        });
  }
  else
  {
    CullSoARange(_rFrustum, _rBounds, _pOutVisibility, 0u, uCount);
  }

  oStats.m_uTotalCount = uCount;
  oStats.m_uVisibleCount = CountVisible(_pOutVisibility, uCount);
  oStats.m_uCulledCount = uCount - oStats.m_uVisibleCount;
  oStats.m_bUsedParallelFor = bUseParallel;
  return oStats;
}

SFrustumCullStats CFrustumCuller::CullAABBsToBuffer(const SCullFrustum& _rFrustum,
                                                    const core::math::AABB* _pBoxes,
                                                    std::uint32_t _uCount,
                                                    std::uint8_t* _pOutVisibility,
                                                    core::jobs::CJobSystem* _pJobSystem,
                                                    const SFrustumCullConfig& _rConfig) noexcept
{
  SFrustumCullStats oStats{};
  if (_uCount == 0u || _pBoxes == nullptr || _pOutVisibility == nullptr)
  {
    return oStats;
  }

  const bool bUseParallel = (_pJobSystem != nullptr) && _pJobSystem->IsInitialized() &&
                            !_pJobSystem->IsSingleThreaded() && (_uCount >= _rConfig.m_uParallelThreshold);

  if (bUseParallel)
  {
    const std::uint32_t uBatchSize = AlignBatchSizeTo4(_rConfig.m_uParallelBatchSize);
    _pJobSystem->ParallelFor(
        _uCount,
        uBatchSize,
        [&_rFrustum, _pBoxes, _pOutVisibility](std::uint32_t _uBegin, std::uint32_t _uEnd) {
          CullAABBsRange(_rFrustum, _pBoxes, _pOutVisibility, _uBegin, _uEnd);
        });
  }
  else
  {
    CullAABBsRange(_rFrustum, _pBoxes, _pOutVisibility, 0u, _uCount);
  }

  oStats.m_uTotalCount = _uCount;
  oStats.m_uVisibleCount = CountVisible(_pOutVisibility, _uCount);
  oStats.m_uCulledCount = _uCount - oStats.m_uVisibleCount;
  oStats.m_bUsedParallelFor = bUseParallel;
  return oStats;
}

void CFrustumCuller::FinalizeOutput(std::uint32_t _uCount, bool _bBuildVisibleIndices)
{
  m_vctVisibleIndices.clear();
  if (!_bBuildVisibleIndices || _uCount == 0u)
  {
    return;
  }

  for (std::uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    if (m_vctVisibility[uIdx] != 0u)
    {
      m_vctVisibleIndices.push_back(uIdx);
    }
  }
}

SFrustumCullStats CFrustumCuller::CullSoA(const SCullFrustum& _rFrustum,
                                          const SCullBoundsSoA& _rBounds,
                                          core::jobs::CJobSystem* _pJobSystem,
                                          bool _bBuildVisibleIndices)
{
  const std::uint32_t uCount = _rBounds.Count();
  m_vctVisibility.resize(uCount);
  m_oLastStats = CullSoAToBuffer(_rFrustum, _rBounds, m_vctVisibility.data(), _pJobSystem, m_oConfig);
  FinalizeOutput(uCount, _bBuildVisibleIndices);
  return m_oLastStats;
}

SFrustumCullStats CFrustumCuller::CullAABBs(const SCullFrustum& _rFrustum,
                                            const core::math::AABB* _pBoxes,
                                            std::uint32_t _uCount,
                                            core::jobs::CJobSystem* _pJobSystem,
                                            bool _bBuildVisibleIndices)
{
  if (_pBoxes == nullptr || _uCount == 0u)
  {
    m_vctVisibility.clear();
    m_vctVisibleIndices.clear();
    m_oLastStats = {};
    return m_oLastStats;
  }

  m_vctVisibility.resize(_uCount);
  m_oLastStats = CullAABBsToBuffer(_rFrustum, _pBoxes, _uCount, m_vctVisibility.data(), _pJobSystem, m_oConfig);
  FinalizeOutput(_uCount, _bBuildVisibleIndices);
  return m_oLastStats;
}

SFrustumCullStats CFrustumCuller::CullAABBs(const core::math::Frustum& _rFrustum,
                                            const core::math::AABB* _pBoxes,
                                            std::uint32_t _uCount,
                                            core::jobs::CJobSystem* _pJobSystem,
                                            bool _bBuildVisibleIndices)
{
  return CullAABBs(SCullFrustum::FromFrustum(_rFrustum), _pBoxes, _uCount, _pJobSystem, _bBuildVisibleIndices);
}

} // namespace render
