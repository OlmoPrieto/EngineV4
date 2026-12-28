#include "assets/GltfAnimationImporter.h"

#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4100 4127 4244 4267 4324 4458)
#endif
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace assets
{

namespace
{

[[nodiscard]] bool IsAccessorBoundsValid(
    const fastgltf::Asset& _rAsset,
    const fastgltf::Accessor& _rAccessor) noexcept
{
#ifdef ENGINE_FASTGLTF_LEGACY_V08
  (void)_rAsset;
  (void)_rAccessor;
  return true;
#else
  return fastgltf::validateAccessorBounds(_rAsset, _rAccessor) == fastgltf::Error::None;
#endif
}

[[nodiscard]] core::math::Mat4 ToEngineMat4(const fastgltf::math::fmat4x4& _m4Src) noexcept
{
  return core::math::Mat4(
      core::math::Vec4(_m4Src.col(0)[0], _m4Src.col(0)[1], _m4Src.col(0)[2], _m4Src.col(0)[3]),
      core::math::Vec4(_m4Src.col(1)[0], _m4Src.col(1)[1], _m4Src.col(1)[2], _m4Src.col(1)[3]),
      core::math::Vec4(_m4Src.col(2)[0], _m4Src.col(2)[1], _m4Src.col(2)[2], _m4Src.col(2)[3]),
      core::math::Vec4(_m4Src.col(3)[0], _m4Src.col(3)[1], _m4Src.col(3)[2], _m4Src.col(3)[3]));
}

[[nodiscard]] JointTransform ExtractNodeLocalTransform(const fastgltf::Node& _rNode) noexcept
{
  JointTransform oPose = JointTransform::Identity();

  if (const auto* pTrs = std::get_if<fastgltf::TRS>(&_rNode.transform))
  {
    oPose.m_v3Translation = core::math::Vec3(
        pTrs->translation[0],
        pTrs->translation[1],
        pTrs->translation[2]);
    oPose.m_qRotation = core::math::Quat(
                            pTrs->rotation[0],
                            pTrs->rotation[1],
                            pTrs->rotation[2],
                            pTrs->rotation[3])
                            .Normalize();
    oPose.m_v3Scale = core::math::Vec3(
        pTrs->scale[0],
        pTrs->scale[1],
        pTrs->scale[2]);
    return oPose;
  }

  if (const auto* pMat = std::get_if<fastgltf::math::fmat4x4>(&_rNode.transform))
  {
    const core::math::Mat4 m4Local = ToEngineMat4(*pMat);
    oPose.m_v3Translation = m4Local.Column(3u).XYZ();

    core::math::Vec3 v3C0 = m4Local.Column(0u).XYZ();
    core::math::Vec3 v3C1 = m4Local.Column(1u).XYZ();
    core::math::Vec3 v3C2 = m4Local.Column(2u).XYZ();

    float fSx = v3C0.Length();
    float fSy = v3C1.Length();
    float fSz = v3C2.Length();

    const float fDet3 = core::math::Dot(v3C0, core::math::Cross(v3C1, v3C2));
    if (fDet3 < 0.0f)
    {
      fSx = -fSx;
    }

    oPose.m_v3Scale = core::math::Vec3(fSx, fSy, fSz);

    const core::math::Vec3 v3R0 =
        (std::fabs(fSx) > core::math::kNormalizeEpsilon) ? (v3C0 / fSx) : core::math::Vec3::UnitX();
    const core::math::Vec3 v3R1 =
        (std::fabs(fSy) > core::math::kNormalizeEpsilon) ? (v3C1 / fSy) : core::math::Vec3::UnitY();
    const core::math::Vec3 v3R2 =
        (std::fabs(fSz) > core::math::kNormalizeEpsilon) ? (v3C2 / fSz) : core::math::Vec3::UnitZ();

    const core::math::Mat4 m4Rot(
        core::math::Vec4(v3R0, 0.0f),
        core::math::Vec4(v3R1, 0.0f),
        core::math::Vec4(v3R2, 0.0f),
        core::math::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
    oPose.m_qRotation = core::math::Quat::FromMat4(m4Rot).Normalize();
  }

  return oPose;
}

[[nodiscard]] EAnimationInterpolation ToEngineInterpolation(
    fastgltf::AnimationInterpolation _eInterp) noexcept
{
  switch (_eInterp)
  {
    case fastgltf::AnimationInterpolation::Step:
      return EAnimationInterpolation::Step;
    case fastgltf::AnimationInterpolation::CubicSpline:
      return EAnimationInterpolation::CubicSpline;
    case fastgltf::AnimationInterpolation::Linear:
    default:
      return EAnimationInterpolation::Linear;
  }
}

[[nodiscard]] bool ExtractSkeletalData(
    const fastgltf::Asset& _rAsset,
    SkeletalImportResult& _rOutResult)
{
  _rOutResult.Clear();

  const size_t uNodeCount = _rAsset.nodes.size();
  std::vector<int32_t> vctNodeParents(uNodeCount, kInvalidJointIndex);
  for (size_t uNodeIdx = 0u; uNodeIdx < uNodeCount; ++uNodeIdx)
  {
    for (const size_t uChildIdx : _rAsset.nodes[uNodeIdx].children)
    {
      if (uChildIdx < uNodeCount)
      {
        vctNodeParents[uChildIdx] = static_cast<int32_t>(uNodeIdx);
      }
    }
  }

  std::vector<int32_t> vctNodeToJoint(uNodeCount, kInvalidJointIndex);

  // Extract primary skin into SkeletonAsset preserving skin.joints[] ordering 1:1.
  if (!_rAsset.skins.empty())
  {
    const fastgltf::Skin& rSkin = _rAsset.skins[0];
    if (!rSkin.joints.empty())
    {
      const uint32_t uJointCount = static_cast<uint32_t>(rSkin.joints.size());
      for (uint32_t uJointIdx = 0u; uJointIdx < uJointCount; ++uJointIdx)
      {
        const size_t uNodeIdx = rSkin.joints[uJointIdx];
        if (uNodeIdx >= uNodeCount)
        {
          _rOutResult.Clear();
          return false;
        }
        vctNodeToJoint[uNodeIdx] = static_cast<int32_t>(uJointIdx);
      }

      SkeletonAsset& rSkeleton = _rOutResult.m_oSkeleton;
      rSkeleton.m_sName = std::string(rSkin.name);
      rSkeleton.Reserve(uJointCount);

      for (uint32_t uJointIdx = 0u; uJointIdx < uJointCount; ++uJointIdx)
      {
        const size_t uNodeIdx = rSkin.joints[uJointIdx];
        const fastgltf::Node& rNode = _rAsset.nodes[uNodeIdx];

        if (!rNode.name.empty())
        {
          rSkeleton.m_vctJointNames.emplace_back(rNode.name.begin(), rNode.name.end());
        }
        else
        {
          rSkeleton.m_vctJointNames.push_back("joint_" + std::to_string(uJointIdx));
        }

        // Walk ancestor chain to locate the nearest ancestor that belongs to this skin.
        int32_t iParentJoint = kInvalidJointIndex;
        int32_t iCursor = vctNodeParents[uNodeIdx];
        size_t uSteps = 0u;
        while (iCursor != kInvalidJointIndex &&
               iCursor >= 0 &&
               static_cast<size_t>(iCursor) < uNodeCount &&
               uSteps < uNodeCount)
        {
          const int32_t iCandidate = vctNodeToJoint[static_cast<size_t>(iCursor)];
          if (iCandidate != kInvalidJointIndex)
          {
            iParentJoint = iCandidate;
            break;
          }
          iCursor = vctNodeParents[static_cast<size_t>(iCursor)];
          ++uSteps;
        }

        rSkeleton.m_vctParentIndices.push_back(iParentJoint);
        rSkeleton.m_vctBindLocalPoses.push_back(ExtractNodeLocalTransform(rNode));
      }

      rSkeleton.m_vctInverseBindMatrices.assign(uJointCount, core::math::Mat4::Identity());
      if (rSkin.inverseBindMatrices.has_value())
      {
        const size_t uIbmAccIdx = *rSkin.inverseBindMatrices;
        if (uIbmAccIdx >= _rAsset.accessors.size())
        {
          _rOutResult.Clear();
          return false;
        }

        const fastgltf::Accessor& rIbmAccessor = _rAsset.accessors[uIbmAccIdx];
        if (rIbmAccessor.type != fastgltf::AccessorType::Mat4 ||
            !IsAccessorBoundsValid(_rAsset, rIbmAccessor))
        {
          _rOutResult.Clear();
          return false;
        }

        fastgltf::iterateAccessorWithIndex<fastgltf::math::fmat4x4>(
            _rAsset,
            rIbmAccessor,
            [&](const fastgltf::math::fmat4x4& _m4Ibm, size_t _uIdx)
            {
              if (_uIdx < static_cast<size_t>(uJointCount))
              {
                rSkeleton.m_vctInverseBindMatrices[_uIdx] = ToEngineMat4(_m4Ibm);
              }
            });
      }

      if (!rSkeleton.Finalize())
      {
        _rOutResult.Clear();
        return false;
      }
    }
  }

  // Extract all animation clips and merge per-node TRS channels.
  _rOutResult.m_vctClips.reserve(_rAsset.animations.size());
  for (size_t uAnimIdx = 0u; uAnimIdx < _rAsset.animations.size(); ++uAnimIdx)
  {
    const fastgltf::Animation& rGltfAnim = _rAsset.animations[uAnimIdx];
    AnimationClip oClip;
    if (!rGltfAnim.name.empty())
    {
      oClip.m_sName.assign(rGltfAnim.name.begin(), rGltfAnim.name.end());
    }
    else
    {
      oClip.m_sName = "animation_" + std::to_string(uAnimIdx);
    }

    std::unordered_map<size_t, size_t> dctNodeToChannel;
    dctNodeToChannel.reserve(rGltfAnim.channels.size());

    for (const fastgltf::AnimationChannel& rGltfChan : rGltfAnim.channels)
    {
      if (!rGltfChan.nodeIndex.has_value())
      {
        continue;
      }

      const size_t uTargetNodeIdx = *rGltfChan.nodeIndex;
      if (uTargetNodeIdx >= uNodeCount)
      {
        continue;
      }

      if (rGltfChan.path == fastgltf::AnimationPath::Weights)
      {
        continue;
      }

      if (rGltfChan.samplerIndex >= rGltfAnim.samplers.size())
      {
        continue;
      }

      const fastgltf::AnimationSampler& rSampler = rGltfAnim.samplers[rGltfChan.samplerIndex];
      if (rSampler.inputAccessor >= _rAsset.accessors.size() ||
          rSampler.outputAccessor >= _rAsset.accessors.size())
      {
        continue;
      }

      const fastgltf::Accessor& rInputAcc = _rAsset.accessors[rSampler.inputAccessor];
      const fastgltf::Accessor& rOutputAcc = _rAsset.accessors[rSampler.outputAccessor];
      if (rInputAcc.type != fastgltf::AccessorType::Scalar ||
          rInputAcc.count == 0u ||
          !IsAccessorBoundsValid(_rAsset, rInputAcc) ||
          !IsAccessorBoundsValid(_rAsset, rOutputAcc))
      {
        continue;
      }

      const EAnimationInterpolation eInterp = ToEngineInterpolation(rSampler.interpolation);
      const size_t uStride = (eInterp == EAnimationInterpolation::CubicSpline) ? 3u : 1u;
      if (rOutputAcc.count != rInputAcc.count * uStride)
      {
        continue;
      }

      auto itChan = dctNodeToChannel.find(uTargetNodeIdx);
      size_t uChanIdx = 0u;
      if (itChan == dctNodeToChannel.end())
      {
        uChanIdx = oClip.m_vctChannels.size();
        dctNodeToChannel.emplace(uTargetNodeIdx, uChanIdx);

        AnimationChannel oChannel;
        const int32_t iJointIdx = vctNodeToJoint[uTargetNodeIdx];
        oChannel.m_iJointIndex = iJointIdx;
        if (iJointIdx != kInvalidJointIndex &&
            static_cast<size_t>(iJointIdx) < _rOutResult.m_oSkeleton.m_vctJointNames.size())
        {
          oChannel.m_sJointName =
              _rOutResult.m_oSkeleton.m_vctJointNames[static_cast<size_t>(iJointIdx)];
        }
        else
        {
          const fastgltf::Node& rNode = _rAsset.nodes[uTargetNodeIdx];
          if (!rNode.name.empty())
          {
            oChannel.m_sJointName.assign(rNode.name.begin(), rNode.name.end());
          }
          else
          {
            oChannel.m_sJointName = "node_" + std::to_string(uTargetNodeIdx);
          }
        }
        oClip.m_vctChannels.push_back(std::move(oChannel));
      }
      else
      {
        uChanIdx = itChan->second;
      }

      AnimationChannel& rChannel = oClip.m_vctChannels[uChanIdx];

      std::vector<float> vctTimes;
      vctTimes.reserve(rInputAcc.count);
      fastgltf::iterateAccessor<float>(
          _rAsset,
          rInputAcc,
          [&](float _fTime)
          {
            vctTimes.push_back(_fTime);
          });

      if (rGltfChan.path == fastgltf::AnimationPath::Translation ||
          rGltfChan.path == fastgltf::AnimationPath::Scale)
      {
        if (rOutputAcc.type != fastgltf::AccessorType::Vec3)
        {
          continue;
        }

        VectorTrack& rTrack = (rGltfChan.path == fastgltf::AnimationPath::Translation)
                                  ? rChannel.m_oTranslation
                                  : rChannel.m_oScale;
        rTrack.m_eInterpolation = eInterp;
        rTrack.m_vctTimes = std::move(vctTimes);
        rTrack.m_vctValues.clear();
        rTrack.m_vctValues.reserve(rOutputAcc.count);
        fastgltf::iterateAccessor<fastgltf::math::fvec3>(
            _rAsset,
            rOutputAcc,
            [&](const fastgltf::math::fvec3& _v3Val)
            {
              rTrack.m_vctValues.emplace_back(_v3Val[0], _v3Val[1], _v3Val[2]);
            });
      }
      else if (rGltfChan.path == fastgltf::AnimationPath::Rotation)
      {
        if (rOutputAcc.type != fastgltf::AccessorType::Vec4)
        {
          continue;
        }

        QuatTrack& rTrack = rChannel.m_oRotation;
        rTrack.m_eInterpolation = eInterp;
        rTrack.m_vctTimes = std::move(vctTimes);
        rTrack.m_vctValues.clear();
        rTrack.m_vctValues.reserve(rOutputAcc.count);
        const bool bNormalizeEach = (eInterp != EAnimationInterpolation::CubicSpline);
        fastgltf::iterateAccessor<fastgltf::math::fvec4>(
            _rAsset,
            rOutputAcc,
            [&](const fastgltf::math::fvec4& _v4Val)
            {
              core::math::Quat qVal(_v4Val[0], _v4Val[1], _v4Val[2], _v4Val[3]);
              if (bNormalizeEach)
              {
                qVal = qVal.Normalize();
              }
              rTrack.m_vctValues.push_back(qVal);
            });
      }
    }

    oClip.m_vctChannels.erase(
        std::remove_if(
            oClip.m_vctChannels.begin(),
            oClip.m_vctChannels.end(),
            [](const AnimationChannel& _rChannel)
            {
              return !_rChannel.HasAnyTrack();
            }),
        oClip.m_vctChannels.end());

    oClip.RecalculateDuration();
    if (!oClip.IsEmpty() && oClip.IsValid())
    {
      _rOutResult.m_vctClips.push_back(std::move(oClip));
    }
  }

  return _rOutResult.HasSkeleton() || _rOutResult.HasClips();
}

} // namespace

bool CGltfAnimationImporter::ImportFile(
    std::string_view _sFilePath,
    SkeletalImportResult& _rOutResult)
{
  _rOutResult.Clear();

  if (_sFilePath.empty())
  {
    return false;
  }

  const std::filesystem::path oFilePath(_sFilePath);
  auto oDataResult = fastgltf::GltfDataBuffer::FromPath(oFilePath);
  if (oDataResult.error() != fastgltf::Error::None)
  {
    return false;
  }

  fastgltf::Parser oParser;
  constexpr fastgltf::Options eOptions =
      fastgltf::Options::LoadExternalBuffers | fastgltf::Options::DecomposeNodeMatrices;
  auto oAssetResult = oParser.loadGltf(oDataResult.get(), oFilePath.parent_path(), eOptions);
  if (oAssetResult.error() != fastgltf::Error::None)
  {
    return false;
  }

  return ExtractSkeletalData(oAssetResult.get(), _rOutResult);
}

bool CGltfAnimationImporter::ImportFromMemory(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    SkeletalImportResult& _rOutResult)
{
  _rOutResult.Clear();

  if (_pData == nullptr || _uSizeBytes == 0u)
  {
    return false;
  }

  auto oDataResult = fastgltf::GltfDataBuffer::FromBytes(
      reinterpret_cast<const std::byte*>(_pData),
      _uSizeBytes);
  if (oDataResult.error() != fastgltf::Error::None)
  {
    return false;
  }

  fastgltf::Parser oParser;
  constexpr fastgltf::Options eOptions = fastgltf::Options::DecomposeNodeMatrices;
  auto oAssetResult = oParser.loadGltf(oDataResult.get(), std::filesystem::path{}, eOptions);
  if (oAssetResult.error() != fastgltf::Error::None)
  {
    return false;
  }

  return ExtractSkeletalData(oAssetResult.get(), _rOutResult);
}

} // namespace assets
