#include "assets/AnimationClip.h"

#include "core/math/MathCommon.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace assets
{

namespace
{

constexpr float kMinSegmentDeltaTime = 1.0e-7f;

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

[[nodiscard]] core::math::Quat SanitizeQuat(const core::math::Quat& _qValue) noexcept
{
  if (!IsFiniteQuat(_qValue))
  {
    return core::math::Quat::Identity();
  }
  return _qValue.Normalize();
}

[[nodiscard]] bool AreTimestampsValid(const std::vector<float>& _vctTimes) noexcept
{
  for (size_t uIdx = 0u; uIdx < _vctTimes.size(); ++uIdx)
  {
    const float fTime = _vctTimes[uIdx];
    if (!std::isfinite(fTime))
    {
      return false;
    }
    if (uIdx > 0u && fTime < _vctTimes[uIdx - 1u])
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] size_t FindUpperKeyframeIndex(
    const std::vector<float>& _vctTimes,
    float _fTimeSeconds) noexcept
{
  const auto itUpper = std::upper_bound(_vctTimes.begin(), _vctTimes.end(), _fTimeSeconds);
  const size_t uIdx1 = static_cast<size_t>(std::distance(_vctTimes.begin(), itUpper));
  if (uIdx1 == 0u)
  {
    return 1u;
  }
  if (uIdx1 >= _vctTimes.size())
  {
    return _vctTimes.size() - 1u;
  }
  return uIdx1;
}

} // namespace

// -----------------------------------------------------------------------------
// VectorTrack
// -----------------------------------------------------------------------------

bool VectorTrack::IsEmpty() const noexcept
{
  return m_vctTimes.empty();
}

bool VectorTrack::IsValid() const noexcept
{
  if (m_vctTimes.empty())
  {
    return m_vctValues.empty();
  }

  const size_t uStride = (m_eInterpolation == EAnimationInterpolation::CubicSpline) ? 3u : 1u;
  if (m_vctValues.size() != m_vctTimes.size() * uStride)
  {
    return false;
  }

  if (!AreTimestampsValid(m_vctTimes))
  {
    return false;
  }

  for (const core::math::Vec3& rValue : m_vctValues)
  {
    if (!IsFiniteVec3(rValue))
    {
      return false;
    }
  }

  return true;
}

uint32_t VectorTrack::KeyframeCount() const noexcept
{
  return static_cast<uint32_t>(m_vctTimes.size());
}

float VectorTrack::Duration() const noexcept
{
  if (m_vctTimes.empty())
  {
    return 0.0f;
  }
  const float fLast = m_vctTimes.back();
  return (std::isfinite(fLast) && fLast > 0.0f) ? fLast : 0.0f;
}

void VectorTrack::Clear() noexcept
{
  m_eInterpolation = EAnimationInterpolation::Linear;
  m_vctTimes.clear();
  m_vctValues.clear();
}

core::math::Vec3 VectorTrack::Sample(
    float _fTimeSeconds,
    const core::math::Vec3& _v3Default) const noexcept
{
  const size_t uCount = m_vctTimes.size();
  if (uCount == 0u || !std::isfinite(_fTimeSeconds))
  {
    return _v3Default;
  }

  const size_t uStride = (m_eInterpolation == EAnimationInterpolation::CubicSpline) ? 3u : 1u;
  const size_t uValueOffset = (m_eInterpolation == EAnimationInterpolation::CubicSpline) ? 1u : 0u;
  if (m_vctValues.size() != uCount * uStride)
  {
    return _v3Default;
  }

  if (uCount == 1u || _fTimeSeconds <= m_vctTimes.front())
  {
    const core::math::Vec3& rFirst = m_vctValues[uValueOffset];
    return IsFiniteVec3(rFirst) ? rFirst : _v3Default;
  }

  if (_fTimeSeconds >= m_vctTimes.back())
  {
    const core::math::Vec3& rLast = m_vctValues[(uCount - 1u) * uStride + uValueOffset];
    return IsFiniteVec3(rLast) ? rLast : _v3Default;
  }

  const size_t uIdx1 = FindUpperKeyframeIndex(m_vctTimes, _fTimeSeconds);
  const size_t uIdx0 = uIdx1 - 1u;

  core::math::Vec3 v3Result = _v3Default;
  switch (m_eInterpolation)
  {
    case EAnimationInterpolation::Step:
    {
      v3Result = m_vctValues[uIdx0];
      break;
    }
    case EAnimationInterpolation::Linear:
    {
      const float fT0 = m_vctTimes[uIdx0];
      const float fDt = m_vctTimes[uIdx1] - fT0;
      if (!std::isfinite(fDt) || fDt <= kMinSegmentDeltaTime)
      {
        v3Result = m_vctValues[uIdx0];
      }
      else
      {
        const float fAlpha = core::math::Clamp((_fTimeSeconds - fT0) / fDt, 0.0f, 1.0f);
        v3Result = core::math::Lerp(m_vctValues[uIdx0], m_vctValues[uIdx1], fAlpha);
      }
      break;
    }
    case EAnimationInterpolation::CubicSpline:
    {
      const float fT0 = m_vctTimes[uIdx0];
      const float fDt = m_vctTimes[uIdx1] - fT0;
      const core::math::Vec3& rV0 = m_vctValues[uIdx0 * 3u + 1u];
      if (!std::isfinite(fDt) || fDt <= kMinSegmentDeltaTime)
      {
        v3Result = rV0;
      }
      else
      {
        const core::math::Vec3& rOutTangent0 = m_vctValues[uIdx0 * 3u + 2u];
        const core::math::Vec3& rInTangent1 = m_vctValues[uIdx1 * 3u + 0u];
        const core::math::Vec3& rV1 = m_vctValues[uIdx1 * 3u + 1u];

        const float fS = core::math::Clamp((_fTimeSeconds - fT0) / fDt, 0.0f, 1.0f);
        const float fS2 = fS * fS;
        const float fS3 = fS2 * fS;

        const float fH00 = 2.0f * fS3 - 3.0f * fS2 + 1.0f;
        const float fH10 = fS3 - 2.0f * fS2 + fS;
        const float fH01 = -2.0f * fS3 + 3.0f * fS2;
        const float fH11 = fS3 - fS2;

        v3Result = rV0 * fH00 +
                   rOutTangent0 * (fDt * fH10) +
                   rV1 * fH01 +
                   rInTangent1 * (fDt * fH11);
      }
      break;
    }
  }

  return IsFiniteVec3(v3Result) ? v3Result : _v3Default;
}

// -----------------------------------------------------------------------------
// QuatTrack
// -----------------------------------------------------------------------------

bool QuatTrack::IsEmpty() const noexcept
{
  return m_vctTimes.empty();
}

bool QuatTrack::IsValid() const noexcept
{
  if (m_vctTimes.empty())
  {
    return m_vctValues.empty();
  }

  const size_t uStride = (m_eInterpolation == EAnimationInterpolation::CubicSpline) ? 3u : 1u;
  if (m_vctValues.size() != m_vctTimes.size() * uStride)
  {
    return false;
  }

  if (!AreTimestampsValid(m_vctTimes))
  {
    return false;
  }

  for (const core::math::Quat& rValue : m_vctValues)
  {
    if (!IsFiniteQuat(rValue))
    {
      return false;
    }
  }

  return true;
}

uint32_t QuatTrack::KeyframeCount() const noexcept
{
  return static_cast<uint32_t>(m_vctTimes.size());
}

float QuatTrack::Duration() const noexcept
{
  if (m_vctTimes.empty())
  {
    return 0.0f;
  }
  const float fLast = m_vctTimes.back();
  return (std::isfinite(fLast) && fLast > 0.0f) ? fLast : 0.0f;
}

void QuatTrack::Clear() noexcept
{
  m_eInterpolation = EAnimationInterpolation::Linear;
  m_vctTimes.clear();
  m_vctValues.clear();
}

core::math::Quat QuatTrack::Sample(
    float _fTimeSeconds,
    const core::math::Quat& _qDefault) const noexcept
{
  const size_t uCount = m_vctTimes.size();
  if (uCount == 0u || !std::isfinite(_fTimeSeconds))
  {
    return SanitizeQuat(_qDefault);
  }

  const size_t uStride = (m_eInterpolation == EAnimationInterpolation::CubicSpline) ? 3u : 1u;
  const size_t uValueOffset = (m_eInterpolation == EAnimationInterpolation::CubicSpline) ? 1u : 0u;
  if (m_vctValues.size() != uCount * uStride)
  {
    return SanitizeQuat(_qDefault);
  }

  if (uCount == 1u || _fTimeSeconds <= m_vctTimes.front())
  {
    const core::math::Quat& rFirst = m_vctValues[uValueOffset];
    return IsFiniteQuat(rFirst) ? rFirst.Normalize() : SanitizeQuat(_qDefault);
  }

  if (_fTimeSeconds >= m_vctTimes.back())
  {
    const core::math::Quat& rLast = m_vctValues[(uCount - 1u) * uStride + uValueOffset];
    return IsFiniteQuat(rLast) ? rLast.Normalize() : SanitizeQuat(_qDefault);
  }

  const size_t uIdx1 = FindUpperKeyframeIndex(m_vctTimes, _fTimeSeconds);
  const size_t uIdx0 = uIdx1 - 1u;

  core::math::Quat qResult = _qDefault;
  switch (m_eInterpolation)
  {
    case EAnimationInterpolation::Step:
    {
      qResult = m_vctValues[uIdx0];
      break;
    }
    case EAnimationInterpolation::Linear:
    {
      const float fT0 = m_vctTimes[uIdx0];
      const float fDt = m_vctTimes[uIdx1] - fT0;
      if (!std::isfinite(fDt) || fDt <= kMinSegmentDeltaTime)
      {
        qResult = m_vctValues[uIdx0];
      }
      else
      {
        const float fAlpha = core::math::Clamp((_fTimeSeconds - fT0) / fDt, 0.0f, 1.0f);
        qResult = core::math::Slerp(m_vctValues[uIdx0], m_vctValues[uIdx1], fAlpha);
      }
      break;
    }
    case EAnimationInterpolation::CubicSpline:
    {
      const float fT0 = m_vctTimes[uIdx0];
      const float fDt = m_vctTimes[uIdx1] - fT0;
      const core::math::Quat& rV0 = m_vctValues[uIdx0 * 3u + 1u];
      if (!std::isfinite(fDt) || fDt <= kMinSegmentDeltaTime)
      {
        qResult = rV0;
      }
      else
      {
        const core::math::Quat& rOutTangent0 = m_vctValues[uIdx0 * 3u + 2u];
        const core::math::Quat& rInTangent1 = m_vctValues[uIdx1 * 3u + 0u];
        const core::math::Quat& rV1 = m_vctValues[uIdx1 * 3u + 1u];

        const float fS = core::math::Clamp((_fTimeSeconds - fT0) / fDt, 0.0f, 1.0f);
        const float fS2 = fS * fS;
        const float fS3 = fS2 * fS;

        const float fH00 = 2.0f * fS3 - 3.0f * fS2 + 1.0f;
        const float fH10 = fS3 - 2.0f * fS2 + fS;
        const float fH01 = -2.0f * fS3 + 3.0f * fS2;
        const float fH11 = fS3 - fS2;

        qResult = rV0 * fH00 +
                  rOutTangent0 * (fDt * fH10) +
                  rV1 * fH01 +
                  rInTangent1 * (fDt * fH11);
      }
      break;
    }
  }

  return IsFiniteQuat(qResult) ? qResult.Normalize() : SanitizeQuat(_qDefault);
}

// -----------------------------------------------------------------------------
// AnimationChannel
// -----------------------------------------------------------------------------

bool AnimationChannel::HasAnyTrack() const noexcept
{
  return !m_oTranslation.IsEmpty() || !m_oRotation.IsEmpty() || !m_oScale.IsEmpty();
}

bool AnimationChannel::IsValid() const noexcept
{
  return m_oTranslation.IsValid() && m_oRotation.IsValid() && m_oScale.IsValid();
}

float AnimationChannel::ComputeMaxTime() const noexcept
{
  return core::math::Max(
      m_oTranslation.Duration(),
      core::math::Max(m_oRotation.Duration(), m_oScale.Duration()));
}

void AnimationChannel::Clear() noexcept
{
  m_iJointIndex = kInvalidJointIndex;
  m_sJointName.clear();
  m_oTranslation.Clear();
  m_oRotation.Clear();
  m_oScale.Clear();
}

// -----------------------------------------------------------------------------
// AnimationClip
// -----------------------------------------------------------------------------

bool AnimationClip::IsEmpty() const noexcept
{
  return m_vctChannels.empty();
}

bool AnimationClip::IsValid() const noexcept
{
  if (!std::isfinite(m_fDurationSeconds) || m_fDurationSeconds < 0.0f)
  {
    return false;
  }

  for (const AnimationChannel& rChannel : m_vctChannels)
  {
    if (!rChannel.IsValid())
    {
      return false;
    }
  }

  return true;
}

uint32_t AnimationClip::ChannelCount() const noexcept
{
  return static_cast<uint32_t>(m_vctChannels.size());
}

void AnimationClip::Clear() noexcept
{
  m_sName.clear();
  m_fDurationSeconds = 0.0f;
  m_vctChannels.clear();
}

void AnimationClip::RecalculateDuration() noexcept
{
  float fMaxTime = 0.0f;
  for (const AnimationChannel& rChannel : m_vctChannels)
  {
    fMaxTime = core::math::Max(fMaxTime, rChannel.ComputeMaxTime());
  }
  m_fDurationSeconds = (std::isfinite(fMaxTime) && fMaxTime > 0.0f) ? fMaxTime : 0.0f;
}

uint32_t AnimationClip::BindToSkeleton(const SkeletonAsset& _rSkeleton) noexcept
{
  uint32_t uBoundCount = 0u;
  for (AnimationChannel& rChannel : m_vctChannels)
  {
    const int32_t iIndex = _rSkeleton.FindJointIndex(rChannel.m_sJointName);
    rChannel.m_iJointIndex = iIndex;
    if (iIndex != kInvalidJointIndex)
    {
      ++uBoundCount;
    }
  }
  return uBoundCount;
}

float AnimationClip::NormalizeTime(float _fTimeSeconds, bool _bLoop) const noexcept
{
  if (!std::isfinite(_fTimeSeconds) ||
      !std::isfinite(m_fDurationSeconds) ||
      m_fDurationSeconds <= 0.0f)
  {
    return 0.0f;
  }

  if (_bLoop)
  {
    float fWrapped = std::fmod(_fTimeSeconds, m_fDurationSeconds);
    if (fWrapped < 0.0f)
    {
      fWrapped += m_fDurationSeconds;
    }
    if (fWrapped >= m_fDurationSeconds)
    {
      fWrapped = 0.0f;
    }
    return fWrapped;
  }

  return core::math::Clamp(_fTimeSeconds, 0.0f, m_fDurationSeconds);
}

void AnimationClip::SamplePose(
    const SkeletonAsset& _rSkeleton,
    float _fTimeSeconds,
    JointTransform* _pOutLocalPoses,
    uint32_t _uJointCount,
    bool _bLoop) const noexcept
{
  if (_pOutLocalPoses == nullptr || _uJointCount == 0u || _rSkeleton.IsEmpty())
  {
    return;
  }

  const uint32_t uCount = std::min(_uJointCount, _rSkeleton.JointCount());
  const bool bHasBindPoses = _rSkeleton.m_vctBindLocalPoses.size() >= static_cast<size_t>(uCount);
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    _pOutLocalPoses[uIdx] = bHasBindPoses ? _rSkeleton.m_vctBindLocalPoses[uIdx] : JointTransform::Identity();
  }

  const float fSampleTime = NormalizeTime(_fTimeSeconds, _bLoop);
  for (const AnimationChannel& rChannel : m_vctChannels)
  {
    if (rChannel.m_iJointIndex < 0 || static_cast<uint32_t>(rChannel.m_iJointIndex) >= uCount)
    {
      continue;
    }

    JointTransform& rPose = _pOutLocalPoses[static_cast<uint32_t>(rChannel.m_iJointIndex)];
    if (!rChannel.m_oTranslation.IsEmpty())
    {
      rPose.m_v3Translation = rChannel.m_oTranslation.Sample(fSampleTime, rPose.m_v3Translation);
    }
    if (!rChannel.m_oRotation.IsEmpty())
    {
      rPose.m_qRotation = rChannel.m_oRotation.Sample(fSampleTime, rPose.m_qRotation);
    }
    if (!rChannel.m_oScale.IsEmpty())
    {
      rPose.m_v3Scale = rChannel.m_oScale.Sample(fSampleTime, rPose.m_v3Scale);
    }
  }
}

void AnimationClip::SamplePose(
    const SkeletonAsset& _rSkeleton,
    float _fTimeSeconds,
    std::vector<JointTransform>& _rOutLocalPoses,
    bool _bLoop) const
{
  const uint32_t uCount = _rSkeleton.JointCount();
  _rOutLocalPoses.resize(uCount);
  SamplePose(_rSkeleton, _fTimeSeconds, _rOutLocalPoses.data(), uCount, _bLoop);
}

void AnimationClip::EvaluateModelMatrices(
    const SkeletonAsset& _rSkeleton,
    float _fTimeSeconds,
    JointTransform* _pScratchLocalPoses,
    core::math::Mat4* _pOutModelMatrices,
    uint32_t _uJointCount,
    bool _bLoop) const noexcept
{
  if (_pScratchLocalPoses == nullptr ||
      _pOutModelMatrices == nullptr ||
      _uJointCount == 0u ||
      _rSkeleton.IsEmpty())
  {
    return;
  }

  SamplePose(_rSkeleton, _fTimeSeconds, _pScratchLocalPoses, _uJointCount, _bLoop);
  _rSkeleton.ComputeModelMatrices(_pScratchLocalPoses, _pOutModelMatrices, _uJointCount);
}

void AnimationClip::EvaluateSkinningMatrices(
    const SkeletonAsset& _rSkeleton,
    float _fTimeSeconds,
    JointTransform* _pScratchLocalPoses,
    core::math::Mat4* _pOutSkinningMatrices,
    uint32_t _uJointCount,
    bool _bLoop) const noexcept
{
  if (_pScratchLocalPoses == nullptr ||
      _pOutSkinningMatrices == nullptr ||
      _uJointCount == 0u ||
      _rSkeleton.IsEmpty())
  {
    return;
  }

  SamplePose(_rSkeleton, _fTimeSeconds, _pScratchLocalPoses, _uJointCount, _bLoop);
  _rSkeleton.ComputeSkinningPalette(_pScratchLocalPoses, _pOutSkinningMatrices, _uJointCount);
}

} // namespace assets
