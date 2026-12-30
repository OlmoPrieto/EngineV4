#include "psy/PsyLut.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace psy
{

namespace
{

[[nodiscard]] bool IsValidSampleCount(uint32_t _uSampleCount) noexcept
{
  return (_uSampleCount >= kPsyLutMinSampleCount) && (_uSampleCount <= kPsyLutMaxSampleCount);
}

[[nodiscard]] bool IsValidUnitTime(float _fTime) noexcept
{
  return std::isfinite(_fTime) && (_fTime >= 0.0f) && (_fTime <= 1.0f);
}

[[nodiscard]] bool IsValidLinearHdrColor(const core::math::Vec4& _rv4Color) noexcept
{
  return std::isfinite(_rv4Color.m_fX) && (_rv4Color.m_fX >= 0.0f) &&
         std::isfinite(_rv4Color.m_fY) && (_rv4Color.m_fY >= 0.0f) &&
         std::isfinite(_rv4Color.m_fZ) && (_rv4Color.m_fZ >= 0.0f) &&
         std::isfinite(_rv4Color.m_fW) && (_rv4Color.m_fW >= 0.0f) && (_rv4Color.m_fW <= 1.0f);
}

[[nodiscard]] float ApplyInterpolationWeight(float _fAlpha, ECurveInterpolation _eMode) noexcept
{
  if (_eMode == ECurveInterpolation::Step)
  {
    return 0.0f;
  }

  float fClamped = 0.0f;
  if (_fAlpha > 0.0f)
  {
    fClamped = (_fAlpha < 1.0f) ? _fAlpha : 1.0f;
  }

  if (_eMode == ECurveInterpolation::SmoothStep)
  {
    return fClamped * fClamped * (3.0f - 2.0f * fClamped);
  }

  return fClamped;
}

} // namespace

bool CCurveLut::Bake(
    const SCurveKeyframe* _poKeyframes,
    uint32_t _uKeyframeCount,
    uint32_t _uSampleCount) noexcept
{
  if ((_poKeyframes == nullptr) || (_uKeyframeCount == 0u) || !IsValidSampleCount(_uSampleCount))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < _uKeyframeCount; ++uIdx)
  {
    const SCurveKeyframe& roKey = _poKeyframes[uIdx];
    if (!IsValidUnitTime(roKey.m_fTime) || !std::isfinite(roKey.m_fValue))
    {
      return false;
    }
  }

  std::vector<SCurveKeyframe> vctSorted(_poKeyframes, _poKeyframes + _uKeyframeCount);
  std::stable_sort(
      vctSorted.begin(),
      vctSorted.end(),
      [](const SCurveKeyframe& _roA, const SCurveKeyframe& _roB) noexcept
      {
        return _roA.m_fTime < _roB.m_fTime;
      });

  float afBaked[kPsyLutMaxSampleCount]{};
  const float fInvMaxIndex = 1.0f / static_cast<float>(_uSampleCount - 1u);

  for (uint32_t uSample = 0u; uSample < _uSampleCount; ++uSample)
  {
    const float fT = static_cast<float>(uSample) * fInvMaxIndex;

    if (fT <= vctSorted.front().m_fTime)
    {
      afBaked[uSample] = vctSorted.front().m_fValue;
      continue;
    }

    if (fT >= vctSorted.back().m_fTime)
    {
      afBaked[uSample] = vctSorted.back().m_fValue;
      continue;
    }

    uint32_t uSeg = 0u;
    while ((uSeg + 1u < _uKeyframeCount) && (vctSorted[uSeg + 1u].m_fTime <= fT))
    {
      ++uSeg;
    }

    const SCurveKeyframe& roK0 = vctSorted[uSeg];
    const SCurveKeyframe& roK1 = vctSorted[uSeg + 1u];
    const float fSpan = roK1.m_fTime - roK0.m_fTime;

    if (!(fSpan > 0.0f))
    {
      afBaked[uSample] = roK0.m_fValue;
      continue;
    }

    const float fAlpha = (fT - roK0.m_fTime) / fSpan;
    const float fWeight = ApplyInterpolationWeight(fAlpha, roK0.m_eInterpolation);
    afBaked[uSample] = roK0.m_fValue + (roK1.m_fValue - roK0.m_fValue) * fWeight;
  }

  for (uint32_t uIdx = 0u; uIdx < kPsyLutMaxSampleCount; ++uIdx)
  {
    m_afSamples[uIdx] = afBaked[uIdx];
  }
  m_uSampleCount = _uSampleCount;
  return true;
}

bool CCurveLut::BakeConstant(float _fValue, uint32_t _uSampleCount) noexcept
{
  if (!std::isfinite(_fValue) || !IsValidSampleCount(_uSampleCount))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < _uSampleCount; ++uIdx)
  {
    m_afSamples[uIdx] = _fValue;
  }
  for (uint32_t uIdx = _uSampleCount; uIdx < kPsyLutMaxSampleCount; ++uIdx)
  {
    m_afSamples[uIdx] = 0.0f;
  }
  m_uSampleCount = _uSampleCount;
  return true;
}

void CCurveLut::EvaluateChunk(
    const float* _pfNormalizedT,
    float* _pfOutValues,
    uint32_t _uCount) const noexcept
{
  if ((_pfNormalizedT == nullptr) || (_pfOutValues == nullptr) || (_uCount == 0u))
  {
    return;
  }

  const uint32_t uSampleCount =
      IsValidSampleCount(m_uSampleCount) ? m_uSampleCount : kPsyLutDefaultSampleCount;
  const float fMaxIndex = static_cast<float>(uSampleCount - 1u);

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const float fT = _pfNormalizedT[uIdx];
    float fClamped = 0.0f;
    if (fT > 0.0f)
    {
      fClamped = (fT < 1.0f) ? fT : 1.0f;
    }

    const float fScaled = fClamped * fMaxIndex;
    const uint32_t uIdx0 = static_cast<uint32_t>(fScaled);
    const uint32_t uIdx1 = (uIdx0 + 1u < uSampleCount) ? (uIdx0 + 1u) : uIdx0;
    const float fFrac = fScaled - static_cast<float>(uIdx0);

    const float fV0 = m_afSamples[uIdx0];
    const float fV1 = m_afSamples[uIdx1];
    _pfOutValues[uIdx] = fV0 + (fV1 - fV0) * fFrac;
  }
}

bool CColorGradientLut::Bake(
    const SColorGradientKeyframe* _poKeyframes,
    uint32_t _uKeyframeCount,
    uint32_t _uSampleCount) noexcept
{
  if ((_poKeyframes == nullptr) || (_uKeyframeCount == 0u) || !IsValidSampleCount(_uSampleCount))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < _uKeyframeCount; ++uIdx)
  {
    const SColorGradientKeyframe& roKey = _poKeyframes[uIdx];
    if (!IsValidUnitTime(roKey.m_fTime) || !IsValidLinearHdrColor(roKey.m_v4LinearColor))
    {
      return false;
    }
  }

  std::vector<SColorGradientKeyframe> vctSorted(_poKeyframes, _poKeyframes + _uKeyframeCount);
  std::stable_sort(
      vctSorted.begin(),
      vctSorted.end(),
      [](const SColorGradientKeyframe& _roA, const SColorGradientKeyframe& _roB) noexcept
      {
        return _roA.m_fTime < _roB.m_fTime;
      });

  core::math::Vec4 av4Baked[kPsyLutMaxSampleCount]{};
  const float fInvMaxIndex = 1.0f / static_cast<float>(_uSampleCount - 1u);

  for (uint32_t uSample = 0u; uSample < _uSampleCount; ++uSample)
  {
    const float fT = static_cast<float>(uSample) * fInvMaxIndex;

    if (fT <= vctSorted.front().m_fTime)
    {
      av4Baked[uSample] = vctSorted.front().m_v4LinearColor;
      continue;
    }

    if (fT >= vctSorted.back().m_fTime)
    {
      av4Baked[uSample] = vctSorted.back().m_v4LinearColor;
      continue;
    }

    uint32_t uSeg = 0u;
    while ((uSeg + 1u < _uKeyframeCount) && (vctSorted[uSeg + 1u].m_fTime <= fT))
    {
      ++uSeg;
    }

    const SColorGradientKeyframe& roK0 = vctSorted[uSeg];
    const SColorGradientKeyframe& roK1 = vctSorted[uSeg + 1u];
    const float fSpan = roK1.m_fTime - roK0.m_fTime;

    if (!(fSpan > 0.0f))
    {
      av4Baked[uSample] = roK0.m_v4LinearColor;
      continue;
    }

    const float fAlpha = (fT - roK0.m_fTime) / fSpan;
    const float fWeight = ApplyInterpolationWeight(fAlpha, roK0.m_eInterpolation);

    const core::math::Vec4& rv4C0 = roK0.m_v4LinearColor;
    const core::math::Vec4& rv4C1 = roK1.m_v4LinearColor;
    av4Baked[uSample] = core::math::Vec4(
        rv4C0.m_fX + (rv4C1.m_fX - rv4C0.m_fX) * fWeight,
        rv4C0.m_fY + (rv4C1.m_fY - rv4C0.m_fY) * fWeight,
        rv4C0.m_fZ + (rv4C1.m_fZ - rv4C0.m_fZ) * fWeight,
        rv4C0.m_fW + (rv4C1.m_fW - rv4C0.m_fW) * fWeight);
  }

  for (uint32_t uIdx = 0u; uIdx < kPsyLutMaxSampleCount; ++uIdx)
  {
    m_av4Samples[uIdx] = av4Baked[uIdx];
  }
  m_uSampleCount = _uSampleCount;
  return true;
}

bool CColorGradientLut::BakeConstant(
    const core::math::Vec4& _rv4LinearColor,
    uint32_t _uSampleCount) noexcept
{
  if (!IsValidLinearHdrColor(_rv4LinearColor) || !IsValidSampleCount(_uSampleCount))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < _uSampleCount; ++uIdx)
  {
    m_av4Samples[uIdx] = _rv4LinearColor;
  }
  for (uint32_t uIdx = _uSampleCount; uIdx < kPsyLutMaxSampleCount; ++uIdx)
  {
    m_av4Samples[uIdx] = core::math::Vec4::Zero();
  }
  m_uSampleCount = _uSampleCount;
  return true;
}

void CColorGradientLut::EvaluateChunk(
    const float* _pfNormalizedT,
    core::math::Vec4* _pv4OutColors,
    uint32_t _uCount) const noexcept
{
  if ((_pfNormalizedT == nullptr) || (_pv4OutColors == nullptr) || (_uCount == 0u))
  {
    return;
  }

  const uint32_t uSampleCount =
      IsValidSampleCount(m_uSampleCount) ? m_uSampleCount : kPsyLutDefaultSampleCount;
  const float fMaxIndex = static_cast<float>(uSampleCount - 1u);

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const float fT = _pfNormalizedT[uIdx];
    float fClamped = 0.0f;
    if (fT > 0.0f)
    {
      fClamped = (fT < 1.0f) ? fT : 1.0f;
    }

    const float fScaled = fClamped * fMaxIndex;
    const uint32_t uIdx0 = static_cast<uint32_t>(fScaled);
    const uint32_t uIdx1 = (uIdx0 + 1u < uSampleCount) ? (uIdx0 + 1u) : uIdx0;
    const float fFrac = fScaled - static_cast<float>(uIdx0);

    const core::math::Vec4& rv4C0 = m_av4Samples[uIdx0];
    const core::math::Vec4& rv4C1 = m_av4Samples[uIdx1];
    _pv4OutColors[uIdx] = core::math::Vec4(
        rv4C0.m_fX + (rv4C1.m_fX - rv4C0.m_fX) * fFrac,
        rv4C0.m_fY + (rv4C1.m_fY - rv4C0.m_fY) * fFrac,
        rv4C0.m_fZ + (rv4C1.m_fZ - rv4C0.m_fZ) * fFrac,
        rv4C0.m_fW + (rv4C1.m_fW - rv4C0.m_fW) * fFrac);
  }
}

void CColorGradientLut::EvaluateChunkSoA(
    const float* _pfNormalizedT,
    float* _pfOutR,
    float* _pfOutG,
    float* _pfOutB,
    float* _pfOutA,
    uint32_t _uCount) const noexcept
{
  if ((_pfNormalizedT == nullptr) || (_uCount == 0u))
  {
    return;
  }

  if ((_pfOutR == nullptr) && (_pfOutG == nullptr) && (_pfOutB == nullptr) && (_pfOutA == nullptr))
  {
    return;
  }

  const uint32_t uSampleCount =
      IsValidSampleCount(m_uSampleCount) ? m_uSampleCount : kPsyLutDefaultSampleCount;
  const float fMaxIndex = static_cast<float>(uSampleCount - 1u);

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const float fT = _pfNormalizedT[uIdx];
    float fClamped = 0.0f;
    if (fT > 0.0f)
    {
      fClamped = (fT < 1.0f) ? fT : 1.0f;
    }

    const float fScaled = fClamped * fMaxIndex;
    const uint32_t uIdx0 = static_cast<uint32_t>(fScaled);
    const uint32_t uIdx1 = (uIdx0 + 1u < uSampleCount) ? (uIdx0 + 1u) : uIdx0;
    const float fFrac = fScaled - static_cast<float>(uIdx0);

    const core::math::Vec4& rv4C0 = m_av4Samples[uIdx0];
    const core::math::Vec4& rv4C1 = m_av4Samples[uIdx1];

    if (_pfOutR != nullptr)
    {
      _pfOutR[uIdx] = rv4C0.m_fX + (rv4C1.m_fX - rv4C0.m_fX) * fFrac;
    }
    if (_pfOutG != nullptr)
    {
      _pfOutG[uIdx] = rv4C0.m_fY + (rv4C1.m_fY - rv4C0.m_fY) * fFrac;
    }
    if (_pfOutB != nullptr)
    {
      _pfOutB[uIdx] = rv4C0.m_fZ + (rv4C1.m_fZ - rv4C0.m_fZ) * fFrac;
    }
    if (_pfOutA != nullptr)
    {
      _pfOutA[uIdx] = rv4C0.m_fW + (rv4C1.m_fW - rv4C0.m_fW) * fFrac;
    }
  }
}

} // namespace psy
