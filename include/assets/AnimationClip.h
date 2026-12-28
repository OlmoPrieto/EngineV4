#pragma once

#include "assets/AssetTypes.h"
#include "assets/SkeletonAsset.h"
#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace assets
{

// Keyframe interpolation mode matching glTF 2.0 sampler semantics (and FBX sampled/cubic curves).
enum class EAnimationInterpolation : uint8_t
{
  Step = 0u,
  Linear,
  CubicSpline
};

// Contiguous SoA animation track for 3D vector properties (translation or scale).
// Separating timestamps from values keeps keyframe binary search cache-dense (16 floats / cache line).
//
// Value layout:
// - Step / Linear: m_vctValues.size() == m_vctTimes.size() (1 value per keyframe).
// - CubicSpline  : m_vctValues.size() == m_vctTimes.size() * 3
//                  ([inTangent, value, outTangent] triplet per keyframe, glTF 2.0 Hermite convention).
struct VectorTrack
{
  EAnimationInterpolation m_eInterpolation = EAnimationInterpolation::Linear;
  std::vector<float> m_vctTimes;
  std::vector<core::math::Vec3> m_vctValues;

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] uint32_t KeyframeCount() const noexcept;
  [[nodiscard]] float Duration() const noexcept;

  void Clear() noexcept;

  // Evaluates the track at _fTimeSeconds with zero allocations and guaranteed finite output.
  // Returns _v3Default if the track is empty or invalid.
  [[nodiscard]] core::math::Vec3 Sample(
      float _fTimeSeconds,
      const core::math::Vec3& _v3Default) const noexcept;
};

// Contiguous SoA animation track for unit quaternion rotations.
//
// Value layout:
// - Step / Linear: m_vctValues.size() == m_vctTimes.size() (1 unit quaternion per keyframe).
// - CubicSpline  : m_vctValues.size() == m_vctTimes.size() * 3
//                  ([inTangent, value, outTangent] triplet per keyframe, normalized after evaluation).
struct QuatTrack
{
  EAnimationInterpolation m_eInterpolation = EAnimationInterpolation::Linear;
  std::vector<float> m_vctTimes;
  std::vector<core::math::Quat> m_vctValues;

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] uint32_t KeyframeCount() const noexcept;
  [[nodiscard]] float Duration() const noexcept;

  void Clear() noexcept;

  // Evaluates the track at _fTimeSeconds using shortest-path Slerp (Linear), Hermite + normalize
  // (CubicSpline), or constant hold (Step). Always returns a finite unit quaternion.
  // Returns _qDefault (normalized) if the track is empty or invalid.
  [[nodiscard]] core::math::Quat Sample(
      float _fTimeSeconds,
      const core::math::Quat& _qDefault) const noexcept;
};

// Per-joint TRS animation tracks targeting a single joint of a SkeletonAsset.
struct AnimationChannel
{
  int32_t m_iJointIndex = kInvalidJointIndex;
  std::string m_sJointName;
  VectorTrack m_oTranslation;
  QuatTrack m_oRotation;
  VectorTrack m_oScale;

  [[nodiscard]] bool HasAnyTrack() const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] float ComputeMaxTime() const noexcept;

  void Clear() noexcept;
};

// Normalized internal skeletal animation clip produced by importers (.gltf/.glb, .fbx)
// in Right-Handed Y-Up space (seconds / meters).
//
// All SamplePose / Evaluate* methods are const, noexcept, thread-safe, and perform zero
// heap allocations when called with caller-provided buffers (ready for CJobSystem::ParallelFor
// skinning palette evaluation in F5-02).
struct AnimationClip
{
  std::string m_sName;
  float m_fDurationSeconds = 0.0f;
  std::vector<AnimationChannel> m_vctChannels;

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] uint32_t ChannelCount() const noexcept;

  void Clear() noexcept;

  // Recomputes m_fDurationSeconds as the maximum keyframe timestamp across all channels.
  void RecalculateDuration() noexcept;

  // Binds every channel's m_iJointIndex by matching m_sJointName against _rSkeleton.
  // Returns the number of channels resolved to a valid joint index.
  uint32_t BindToSkeleton(const SkeletonAsset& _rSkeleton) noexcept;

  // Maps _fTimeSeconds into [0.0f, m_fDurationSeconds] (wrapping when _bLoop is true, clamping otherwise).
  // Non-finite inputs (NaN / Inf) safely map to 0.0f.
  [[nodiscard]] float NormalizeTime(float _fTimeSeconds, bool _bLoop = true) const noexcept;

  // Samples local joint TRS poses for _rSkeleton at _fTimeSeconds into _pOutLocalPoses.
  // Unanimated joints / tracks fall back to _rSkeleton.m_vctBindLocalPoses.
  // Zero heap allocations, thread-safe, guaranteed NaN-free for valid inputs.
  void SamplePose(
      const SkeletonAsset& _rSkeleton,
      float _fTimeSeconds,
      JointTransform* _pOutLocalPoses,
      uint32_t _uJointCount,
      bool _bLoop = true) const noexcept;

  // Convenience overload resizing _rOutLocalPoses to _rSkeleton.JointCount().
  void SamplePose(
      const SkeletonAsset& _rSkeleton,
      float _fTimeSeconds,
      std::vector<JointTransform>& _rOutLocalPoses,
      bool _bLoop = true) const;

  // Samples local poses into _pScratchLocalPoses and computes model-space joint matrices
  // into _pOutModelMatrices (zero heap allocations, thread-safe).
  void EvaluateModelMatrices(
      const SkeletonAsset& _rSkeleton,
      float _fTimeSeconds,
      JointTransform* _pScratchLocalPoses,
      core::math::Mat4* _pOutModelMatrices,
      uint32_t _uJointCount,
      bool _bLoop = true) const noexcept;

  // Samples local poses into _pScratchLocalPoses and computes GPU-ready skinning matrices
  // (modelMatrix[i] * inverseBindMatrix[i]) directly into _pOutSkinningMatrices
  // (zero heap allocations, thread-safe).
  void EvaluateSkinningMatrices(
      const SkeletonAsset& _rSkeleton,
      float _fTimeSeconds,
      JointTransform* _pScratchLocalPoses,
      core::math::Mat4* _pOutSkinningMatrices,
      uint32_t _uJointCount,
      bool _bLoop = true) const noexcept;
};

} // namespace assets

// Binds assets::AnimationClip directly to scene::AnimationClipHandle (scene::AnimationClipTag).
ASSETS_BIND_HANDLE_TAG(assets::AnimationClip, scene::AnimationClipTag)
