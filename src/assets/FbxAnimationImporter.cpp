#include "assets/FbxAnimationImporter.h"

#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4100 4127 4201 4244 4267 4324 4458)
#endif
#include <ufbx.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace assets
{

namespace
{

constexpr float kMinQuatLengthSq = 1.0e-12f;

class CFbxSceneGuard
{
public:
  explicit CFbxSceneGuard(ufbx_scene* _pScene) noexcept
    : m_pScene(_pScene)
  {
  }

  ~CFbxSceneGuard() noexcept
  {
    if (m_pScene != nullptr)
    {
      ufbx_free_scene(m_pScene);
    }
  }

  CFbxSceneGuard(const CFbxSceneGuard&) = delete;
  CFbxSceneGuard& operator=(const CFbxSceneGuard&) = delete;

private:
  ufbx_scene* m_pScene = nullptr;
};

class CFbxBakedAnimGuard
{
public:
  explicit CFbxBakedAnimGuard(ufbx_baked_anim* _pBaked) noexcept
    : m_pBaked(_pBaked)
  {
  }

  ~CFbxBakedAnimGuard() noexcept
  {
    if (m_pBaked != nullptr)
    {
      ufbx_free_baked_anim(m_pBaked);
    }
  }

  CFbxBakedAnimGuard(const CFbxBakedAnimGuard&) = delete;
  CFbxBakedAnimGuard& operator=(const CFbxBakedAnimGuard&) = delete;

private:
  ufbx_baked_anim* m_pBaked = nullptr;
};

[[nodiscard]] bool IsFiniteMat4(const core::math::Mat4& _m4Src) noexcept
{
  const float* pData = _m4Src.Data();
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    if (!std::isfinite(pData[uIdx]))
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] core::math::Vec3 SafeToEngineVec3(
    const ufbx_vec3& _vSrc,
    const core::math::Vec3& _v3Fallback) noexcept
{
  const float fX = static_cast<float>(_vSrc.x);
  const float fY = static_cast<float>(_vSrc.y);
  const float fZ = static_cast<float>(_vSrc.z);
  if (!std::isfinite(fX) || !std::isfinite(fY) || !std::isfinite(fZ))
  {
    return _v3Fallback;
  }
  return core::math::Vec3(fX, fY, fZ);
}

[[nodiscard]] core::math::Quat SafeToEngineQuat(const ufbx_quat& _qSrc) noexcept
{
  const float fX = static_cast<float>(_qSrc.x);
  const float fY = static_cast<float>(_qSrc.y);
  const float fZ = static_cast<float>(_qSrc.z);
  const float fW = static_cast<float>(_qSrc.w);
  if (!std::isfinite(fX) || !std::isfinite(fY) || !std::isfinite(fZ) || !std::isfinite(fW))
  {
    return core::math::Quat::Identity();
  }

  const float fLenSq = fX * fX + fY * fY + fZ * fZ + fW * fW;
  if (!std::isfinite(fLenSq) || fLenSq <= kMinQuatLengthSq)
  {
    return core::math::Quat::Identity();
  }

  return core::math::Quat(fX, fY, fZ, fW).Normalize();
}

[[nodiscard]] core::math::Mat4 SafeToEngineMat4(const ufbx_matrix& _mSrc) noexcept
{
  const core::math::Mat4 m4Out(
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[0].x),
          static_cast<float>(_mSrc.cols[0].y),
          static_cast<float>(_mSrc.cols[0].z),
          0.0f),
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[1].x),
          static_cast<float>(_mSrc.cols[1].y),
          static_cast<float>(_mSrc.cols[1].z),
          0.0f),
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[2].x),
          static_cast<float>(_mSrc.cols[2].y),
          static_cast<float>(_mSrc.cols[2].z),
          0.0f),
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[3].x),
          static_cast<float>(_mSrc.cols[3].y),
          static_cast<float>(_mSrc.cols[3].z),
          1.0f));
  return IsFiniteMat4(m4Out) ? m4Out : core::math::Mat4::Identity();
}

[[nodiscard]] JointTransform ExtractNodeLocalTransform(const ufbx_node& _rNode) noexcept
{
  JointTransform oPose = JointTransform::Identity();
  oPose.m_v3Translation = SafeToEngineVec3(_rNode.local_transform.translation, core::math::Vec3::Zero());
  oPose.m_qRotation = SafeToEngineQuat(_rNode.local_transform.rotation);
  oPose.m_v3Scale = SafeToEngineVec3(_rNode.local_transform.scale, core::math::Vec3::One());
  return oPose;
}

[[nodiscard]] std::string MakeNodeName(
    const ufbx_node& _rNode,
    const char* _pFallbackPrefix,
    size_t _uFallbackIndex)
{
  if (_rNode.name.data != nullptr && _rNode.name.length > 0u)
  {
    return std::string(_rNode.name.data, _rNode.name.length);
  }
  return std::string(_pFallbackPrefix) + std::to_string(_uFallbackIndex);
}

[[nodiscard]] int32_t FindNearestJointAncestor(
    const ufbx_node* _pNode,
    const std::vector<int32_t>& _vctNodeToJoint,
    size_t _uMaxSteps) noexcept
{
  if (_pNode == nullptr)
  {
    return kInvalidJointIndex;
  }

  const ufbx_node* pCursor = _pNode->parent;
  size_t uSteps = 0u;
  while (pCursor != nullptr && uSteps < _uMaxSteps)
  {
    if (pCursor->typed_id < _vctNodeToJoint.size())
    {
      const int32_t iCandidate = _vctNodeToJoint[pCursor->typed_id];
      if (iCandidate != kInvalidJointIndex)
      {
        return iCandidate;
      }
    }
    pCursor = pCursor->parent;
    ++uSteps;
  }

  return kInvalidJointIndex;
}

void ExtractBakedVec3Track(
    const ufbx_baked_vec3_list& _rKeys,
    const core::math::Vec3& _v3Fallback,
    VectorTrack& _rOutTrack)
{
  _rOutTrack.Clear();
  if (_rKeys.count == 0u || _rKeys.data == nullptr)
  {
    return;
  }

  _rOutTrack.m_eInterpolation = EAnimationInterpolation::Linear;
  _rOutTrack.m_vctTimes.reserve(_rKeys.count);
  _rOutTrack.m_vctValues.reserve(_rKeys.count);

  for (size_t uKeyIdx = 0u; uKeyIdx < _rKeys.count; ++uKeyIdx)
  {
    const ufbx_baked_vec3& rKey = _rKeys.data[uKeyIdx];
    float fTime = static_cast<float>(rKey.time);
    if (!std::isfinite(fTime))
    {
      continue;
    }
    if (fTime < 0.0f)
    {
      fTime = 0.0f;
    }
    if (!_rOutTrack.m_vctTimes.empty() && fTime < _rOutTrack.m_vctTimes.back())
    {
      fTime = _rOutTrack.m_vctTimes.back();
    }

    _rOutTrack.m_vctTimes.push_back(fTime);
    _rOutTrack.m_vctValues.push_back(SafeToEngineVec3(rKey.value, _v3Fallback));
  }
}

void ExtractBakedQuatTrack(
    const ufbx_baked_quat_list& _rKeys,
    QuatTrack& _rOutTrack)
{
  _rOutTrack.Clear();
  if (_rKeys.count == 0u || _rKeys.data == nullptr)
  {
    return;
  }

  _rOutTrack.m_eInterpolation = EAnimationInterpolation::Linear;
  _rOutTrack.m_vctTimes.reserve(_rKeys.count);
  _rOutTrack.m_vctValues.reserve(_rKeys.count);

  for (size_t uKeyIdx = 0u; uKeyIdx < _rKeys.count; ++uKeyIdx)
  {
    const ufbx_baked_quat& rKey = _rKeys.data[uKeyIdx];
    float fTime = static_cast<float>(rKey.time);
    if (!std::isfinite(fTime))
    {
      continue;
    }
    if (fTime < 0.0f)
    {
      fTime = 0.0f;
    }
    if (!_rOutTrack.m_vctTimes.empty() && fTime < _rOutTrack.m_vctTimes.back())
    {
      fTime = _rOutTrack.m_vctTimes.back();
    }

    _rOutTrack.m_vctTimes.push_back(fTime);
    _rOutTrack.m_vctValues.push_back(SafeToEngineQuat(rKey.value));
  }
}

[[nodiscard]] ufbx_load_opts BuildDefaultLoadOpts() noexcept
{
  ufbx_load_opts oLoadOpts{};
  oLoadOpts.target_axes = ufbx_axes_right_handed_y_up;
  oLoadOpts.target_unit_meters = static_cast<ufbx_real>(1.0);
  oLoadOpts.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
  oLoadOpts.load_external_files = false;
  oLoadOpts.ignore_animation = false;
  oLoadOpts.ignore_embedded = true;
  return oLoadOpts;
}

[[nodiscard]] bool ExtractSkeletalData(
    const ufbx_scene& _rScene,
    SkeletalImportResult& _rOutResult)
{
  _rOutResult.Clear();

  const size_t uNodeCount = _rScene.nodes.count;
  std::vector<int32_t> vctNodeToJoint(uNodeCount, kInvalidJointIndex);

  // Locate primary skin deformer (first deformer with at least one cluster).
  const ufbx_skin_deformer* pPrimarySkin = nullptr;
  for (size_t uSkinIdx = 0u; uSkinIdx < _rScene.skin_deformers.count; ++uSkinIdx)
  {
    const ufbx_skin_deformer* pCandidate = _rScene.skin_deformers.data[uSkinIdx];
    if (pCandidate != nullptr && pCandidate->clusters.count > 0u)
    {
      pPrimarySkin = pCandidate;
      break;
    }
  }

  SkeletonAsset& rSkeleton = _rOutResult.m_oSkeleton;

  if (pPrimarySkin != nullptr)
  {
    // Preserve cluster ordering 1:1 for skinned mesh joint index compatibility.
    std::vector<const ufbx_node*> vctJointNodes;
    std::vector<core::math::Mat4> vctClusterIbms;
    vctJointNodes.reserve(pPrimarySkin->clusters.count);
    vctClusterIbms.reserve(pPrimarySkin->clusters.count);

    for (size_t uClusterIdx = 0u; uClusterIdx < pPrimarySkin->clusters.count; ++uClusterIdx)
    {
      const ufbx_skin_cluster* pCluster = pPrimarySkin->clusters.data[uClusterIdx];
      if (pCluster == nullptr || pCluster->bone_node == nullptr)
      {
        continue;
      }

      const ufbx_node* pBoneNode = pCluster->bone_node;
      if (pBoneNode->typed_id >= uNodeCount)
      {
        continue;
      }
      if (vctNodeToJoint[pBoneNode->typed_id] != kInvalidJointIndex)
      {
        continue;
      }

      const int32_t iJointIdx = static_cast<int32_t>(vctJointNodes.size());
      vctNodeToJoint[pBoneNode->typed_id] = iJointIdx;
      vctJointNodes.push_back(pBoneNode);
      vctClusterIbms.push_back(SafeToEngineMat4(pCluster->geometry_to_bone));
    }

    if (!vctJointNodes.empty())
    {
      const uint32_t uJointCount = static_cast<uint32_t>(vctJointNodes.size());
      if (pPrimarySkin->name.data != nullptr && pPrimarySkin->name.length > 0u)
      {
        rSkeleton.m_sName.assign(pPrimarySkin->name.data, pPrimarySkin->name.length);
      }
      rSkeleton.Reserve(uJointCount);

      for (uint32_t uJointIdx = 0u; uJointIdx < uJointCount; ++uJointIdx)
      {
        const ufbx_node* pBoneNode = vctJointNodes[uJointIdx];
        rSkeleton.m_vctJointNames.push_back(MakeNodeName(*pBoneNode, "joint_", uJointIdx));
        rSkeleton.m_vctParentIndices.push_back(
            FindNearestJointAncestor(pBoneNode, vctNodeToJoint, uNodeCount));
        rSkeleton.m_vctBindLocalPoses.push_back(ExtractNodeLocalTransform(*pBoneNode));
        rSkeleton.m_vctInverseBindMatrices.push_back(vctClusterIbms[uJointIdx]);
      }

      if (!rSkeleton.Finalize())
      {
        _rOutResult.Clear();
        return false;
      }
    }
  }
  else
  {
    // Fallback for animation-only / rig-only FBX files without a skin deformer:
    // collect all scene nodes with a bone attribute.
    std::vector<const ufbx_node*> vctBoneNodes;
    vctBoneNodes.reserve(_rScene.bones.count);

    for (size_t uNodeIdx = 0u; uNodeIdx < uNodeCount; ++uNodeIdx)
    {
      const ufbx_node* pNode = _rScene.nodes.data[uNodeIdx];
      if (pNode == nullptr || pNode == _rScene.root_node || pNode->bone == nullptr)
      {
        continue;
      }

      const int32_t iJointIdx = static_cast<int32_t>(vctBoneNodes.size());
      vctNodeToJoint[pNode->typed_id] = iJointIdx;
      vctBoneNodes.push_back(pNode);
    }

    if (!vctBoneNodes.empty())
    {
      const uint32_t uJointCount = static_cast<uint32_t>(vctBoneNodes.size());
      rSkeleton.Reserve(uJointCount);

      for (uint32_t uJointIdx = 0u; uJointIdx < uJointCount; ++uJointIdx)
      {
        const ufbx_node* pBoneNode = vctBoneNodes[uJointIdx];
        rSkeleton.m_vctJointNames.push_back(MakeNodeName(*pBoneNode, "joint_", uJointIdx));
        rSkeleton.m_vctParentIndices.push_back(
            FindNearestJointAncestor(pBoneNode, vctNodeToJoint, uNodeCount));
        rSkeleton.m_vctBindLocalPoses.push_back(ExtractNodeLocalTransform(*pBoneNode));
      }

      rSkeleton.m_vctInverseBindMatrices.assign(uJointCount, core::math::Mat4::Identity());
      if (!rSkeleton.BuildTopologicalOrder())
      {
        _rOutResult.Clear();
        return false;
      }

      std::vector<core::math::Mat4> vctBindModel(uJointCount, core::math::Mat4::Identity());
      rSkeleton.ComputeBindPoseModelMatrices(vctBindModel.data(), uJointCount);
      for (uint32_t uJointIdx = 0u; uJointIdx < uJointCount; ++uJointIdx)
      {
        core::math::Mat4 m4Inv = core::math::Mat4::Identity();
        if (vctBindModel[uJointIdx].TryInverse(m4Inv) && IsFiniteMat4(m4Inv))
        {
          rSkeleton.m_vctInverseBindMatrices[uJointIdx] = m4Inv;
        }
      }

      if (!rSkeleton.Finalize())
      {
        _rOutResult.Clear();
        return false;
      }
    }
  }

  // Extract and bake all animation stacks into normalized TRS clips starting at t = 0s.
  _rOutResult.m_vctClips.reserve(_rScene.anim_stacks.count);
  for (size_t uStackIdx = 0u; uStackIdx < _rScene.anim_stacks.count; ++uStackIdx)
  {
    const ufbx_anim_stack* pStack = _rScene.anim_stacks.data[uStackIdx];
    if (pStack == nullptr || pStack->anim == nullptr)
    {
      continue;
    }

    ufbx_bake_opts oBakeOpts{};
    oBakeOpts.trim_start_time = true;
    oBakeOpts.resample_rate = 30.0;
    oBakeOpts.skip_node_transforms = false;

    ufbx_error oBakeError{};
    ufbx_baked_anim* pBaked = ufbx_bake_anim(&_rScene, pStack->anim, &oBakeOpts, &oBakeError);
    CFbxBakedAnimGuard oBakedGuard(pBaked);
    if (pBaked == nullptr)
    {
      continue;
    }

    AnimationClip oClip;
    if (pStack->name.data != nullptr && pStack->name.length > 0u)
    {
      oClip.m_sName.assign(pStack->name.data, pStack->name.length);
    }
    else
    {
      oClip.m_sName = "animation_" + std::to_string(uStackIdx);
    }

    oClip.m_vctChannels.reserve(pBaked->nodes.count);

    for (size_t uBakedIdx = 0u; uBakedIdx < pBaked->nodes.count; ++uBakedIdx)
    {
      const ufbx_baked_node& rBakedNode = pBaked->nodes.data[uBakedIdx];
      if (rBakedNode.typed_id >= uNodeCount)
      {
        continue;
      }

      const ufbx_node* pNode = _rScene.nodes.data[rBakedNode.typed_id];
      if (pNode == nullptr || pNode == _rScene.root_node)
      {
        continue;
      }

      AnimationChannel oChannel;
      const int32_t iJointIdx = vctNodeToJoint[rBakedNode.typed_id];
      oChannel.m_iJointIndex = iJointIdx;
      if (iJointIdx != kInvalidJointIndex &&
          static_cast<size_t>(iJointIdx) < rSkeleton.m_vctJointNames.size())
      {
        oChannel.m_sJointName = rSkeleton.m_vctJointNames[static_cast<size_t>(iJointIdx)];
      }
      else
      {
        oChannel.m_sJointName = MakeNodeName(*pNode, "node_", rBakedNode.typed_id);
      }

      ExtractBakedVec3Track(
          rBakedNode.translation_keys,
          core::math::Vec3::Zero(),
          oChannel.m_oTranslation);
      ExtractBakedQuatTrack(rBakedNode.rotation_keys, oChannel.m_oRotation);
      ExtractBakedVec3Track(
          rBakedNode.scale_keys,
          core::math::Vec3::One(),
          oChannel.m_oScale);

      if (oChannel.HasAnyTrack())
      {
        oClip.m_vctChannels.push_back(std::move(oChannel));
      }
    }

    oClip.RecalculateDuration();
    if (oClip.m_fDurationSeconds <= 0.0f &&
        std::isfinite(pBaked->playback_duration) &&
        pBaked->playback_duration > 0.0)
    {
      oClip.m_fDurationSeconds = static_cast<float>(pBaked->playback_duration);
    }

    if (!oClip.IsEmpty() && oClip.IsValid())
    {
      _rOutResult.m_vctClips.push_back(std::move(oClip));
    }
  }

  return _rOutResult.HasSkeleton() || _rOutResult.HasClips();
}

} // namespace

bool CFbxAnimationImporter::ImportFile(
    std::string_view _sFilePath,
    SkeletalImportResult& _rOutResult)
{
  _rOutResult.Clear();

  if (_sFilePath.empty())
  {
    return false;
  }

  const ufbx_load_opts oLoadOpts = BuildDefaultLoadOpts();
  ufbx_error oError{};
  ufbx_scene* pScene = ufbx_load_file_len(
      _sFilePath.data(),
      _sFilePath.size(),
      &oLoadOpts,
      &oError);
  CFbxSceneGuard oSceneGuard(pScene);

  if (pScene == nullptr)
  {
    return false;
  }

  return ExtractSkeletalData(*pScene, _rOutResult);
}

bool CFbxAnimationImporter::ImportFromMemory(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    SkeletalImportResult& _rOutResult)
{
  _rOutResult.Clear();

  if (_pData == nullptr || _uSizeBytes == 0u)
  {
    return false;
  }

  const ufbx_load_opts oLoadOpts = BuildDefaultLoadOpts();
  ufbx_error oError{};
  ufbx_scene* pScene = ufbx_load_memory(
      _pData,
      _uSizeBytes,
      &oLoadOpts,
      &oError);
  CFbxSceneGuard oSceneGuard(pScene);

  if (pScene == nullptr)
  {
    return false;
  }

  return ExtractSkeletalData(*pScene, _rOutResult);
}

} // namespace assets
