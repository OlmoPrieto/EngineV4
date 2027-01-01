#include "assets/codecs/SceneMaterialPsyCodecs.h"

#include "assets/AnimationClip.h"
#include "assets/MeshAsset.h"
#include "assets/SkeletonAsset.h"
#include "audio/AudioTypes.h"
#include "psy/PsyEmitter.h"
#include "psy/PsyExpression.h"
#include "psy/PsySubEmitter.h"
#include "scene/SceneComponents.h"

#if defined(ENGINE_HAS_VFS_IMPL)
#include "vfs/VirtualFileSystem.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>
#include <unordered_map>
#include <utility>

namespace assets
{

namespace
{

// Upper bounds guarding against corrupt binary payloads triggering OOM.
constexpr uint32_t kMaxBinaryChannels = psy::kMaxChannelIds;
constexpr uint32_t kMaxBinaryLuts = 1024u;
constexpr uint32_t kMaxBinaryExpressions = 1024u;
constexpr uint32_t kMaxBinaryModulesPerSet = 512u;
constexpr uint32_t kMaxBinaryParamsPerModule = 128u;
constexpr uint32_t kMaxBinaryEventHandlersPerSet = 128u;
constexpr uint32_t kMaxBinaryNodes = 100000u;
constexpr uint32_t kMaxBinaryCustomComponentsPerNode = 64u;
constexpr uint32_t kMaxBinaryCustomComponentBytes = 1024u * 1024u;
constexpr uint32_t kMaxBinaryEntityRemapsPerComponent = 1024u;
constexpr uint32_t kMaxBinaryConvexHullVertices = 4096u;
constexpr uint32_t kMaxBinaryExpressionBytecodeBytes = 64u * 1024u;

void SetError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_svMessage.begin(), _svMessage.end());
  }
}

[[nodiscard]] bool IsFiniteFloat(float _fValue) noexcept
{
  return std::isfinite(_fValue);
}

[[nodiscard]] bool IsFiniteVec2(const core::math::Vec2& _rv2Value) noexcept
{
  return std::isfinite(_rv2Value.m_fX) && std::isfinite(_rv2Value.m_fY);
}

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _rv3Value) noexcept
{
  return std::isfinite(_rv3Value.m_fX) &&
         std::isfinite(_rv3Value.m_fY) &&
         std::isfinite(_rv3Value.m_fZ);
}

[[nodiscard]] bool IsFiniteVec4(const core::math::Vec4& _rv4Value) noexcept
{
  return std::isfinite(_rv4Value.m_fX) &&
         std::isfinite(_rv4Value.m_fY) &&
         std::isfinite(_rv4Value.m_fZ) &&
         std::isfinite(_rv4Value.m_fW);
}

[[nodiscard]] bool IsFiniteQuat(const core::math::Quat& _rqValue) noexcept
{
  return std::isfinite(_rqValue.m_fX) &&
         std::isfinite(_rqValue.m_fY) &&
         std::isfinite(_rqValue.m_fZ) &&
         std::isfinite(_rqValue.m_fW);
}

// Standard-layout mirrors of psy::CCurveLut and psy::CColorGradientLut for
// deterministic, zero-padding-leak reconstruction without altering PsyLut.h.
struct alignas(64) SCurveLutRawLayout
{
  float m_afSamples[psy::kPsyLutMaxSampleCount]{};
  uint32_t m_uSampleCount = psy::kPsyLutDefaultSampleCount;
};

static_assert(sizeof(SCurveLutRawLayout) == sizeof(psy::CCurveLut),
              "SCurveLutRawLayout must match psy::CCurveLut size.");
static_assert(alignof(SCurveLutRawLayout) == alignof(psy::CCurveLut),
              "SCurveLutRawLayout must match psy::CCurveLut alignment.");

struct alignas(64) SColorGradientLutRawLayout
{
  core::math::Vec4 m_av4Samples[psy::kPsyLutMaxSampleCount]{};
  uint32_t m_uSampleCount = psy::kPsyLutDefaultSampleCount;
};

static_assert(sizeof(SColorGradientLutRawLayout) == sizeof(psy::CColorGradientLut),
              "SColorGradientLutRawLayout must match psy::CColorGradientLut size.");
static_assert(alignof(SColorGradientLutRawLayout) == alignof(psy::CColorGradientLut),
              "SColorGradientLutRawLayout must match psy::CColorGradientLut alignment.");

template <typename TAsset, typename TCodec>
[[nodiscard]] bool DecodeWithRegistryOrFallback(
    const CAssetCodecRegistry* _pRegistry,
    const CAlignedByteBuffer& _roBuffer,
    BinaryAssetTypeId _uExpectedBinaryTypeId,
    TAsset& _rOutAsset,
    std::string* _pOutError)
{
  const CAssetCodecRegistry& roRegistry =
      (_pRegistry != nullptr) ? *_pRegistry : CAssetCodecRegistry::GetGlobal();

  if (roRegistry.FindCodec(_uExpectedBinaryTypeId, EPlatformTag::Generic) != nullptr)
  {
    return roRegistry.Decode<TAsset>(
        _roBuffer,
        _uExpectedBinaryTypeId,
        _rOutAsset,
        EPlatformTag::Generic,
        true,
        true,
        nullptr,
        nullptr,
        _pOutError);
  }

  TCodec oFallbackCodec{};
  CBinaryReader oReader(_roBuffer);
  AssetBinaryHeader oHeader{};
  if (!oReader.OpenContainer(oHeader, true, true))
  {
    SetError(_pOutError, BinaryErrorToString(oReader.GetError()));
    return false;
  }

  const SBinaryCodecDesc& roDesc = oFallbackCodec.GetCodecDesc();
  if (oHeader.m_uAssetTypeId != roDesc.m_uBinaryTypeId)
  {
    SetError(_pOutError, BinaryErrorToString(EBinaryError::AssetTypeMismatch));
    return false;
  }
  if (oHeader.m_uSchemaVersion < roDesc.m_uMinSchemaVersion ||
      oHeader.m_uSchemaVersion > roDesc.m_uCurrentSchemaVersion)
  {
    SetError(_pOutError, BinaryErrorToString(EBinaryError::UnsupportedSchemaVersion));
    return false;
  }
  if (!IsPlatformTagCompatible(oHeader.m_ePlatformTag, EPlatformTag::Generic))
  {
    SetError(_pOutError, BinaryErrorToString(EBinaryError::PlatformMismatch));
    return false;
  }

  return oFallbackCodec.DecodePayload(oReader, oHeader, _rOutAsset, _pOutError);
}

// ============================================================================
// Shared SPrefabNode Binary Serialization Helpers (.prefabb and .sceneb)
// ============================================================================

[[nodiscard]] bool WriteBlackboard(
    CBinaryWriter& _rWriter,
    const psy::CVfxBlackboard& _roBlackboard)
{
  const uint32_t uCount = _roBlackboard.Size();
  if (!_rWriter.WriteU32(uCount))
  {
    return false;
  }
  const psy::SBlackboardEntry* pEntries = _roBlackboard.Entries();
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const psy::SBlackboardEntry& roEntry = pEntries[uIdx];
    if (!_rWriter.WriteU32(roEntry.m_uId) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(roEntry.m_eType)) ||
        !_rWriter.WriteU32(roEntry.m_auBits[0u]) ||
        !_rWriter.WriteU32(roEntry.m_auBits[1u]) ||
        !_rWriter.WriteU32(roEntry.m_auBits[2u]) ||
        !_rWriter.WriteU32(roEntry.m_auBits[3u]))
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool ReadBlackboard(
    CBinaryReader& _rReader,
    psy::CVfxBlackboard& _rOutBlackboard)
{
  _rOutBlackboard.Clear();
  uint32_t uCount = 0u;
  if (!_rReader.ReadU32(uCount) || uCount > psy::kMaxBlackboardEntries)
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    uint32_t uId = psy::kInvalidParamId;
    uint8_t uType = 0u;
    uint32_t auBits[4]{};
    if (!_rReader.ReadU32(uId) ||
        !_rReader.ReadU8(uType) ||
        !_rReader.ReadU32(auBits[0u]) ||
        !_rReader.ReadU32(auBits[1u]) ||
        !_rReader.ReadU32(auBits[2u]) ||
        !_rReader.ReadU32(auBits[3u]))
    {
      return false;
    }

    if (uType > static_cast<uint8_t>(psy::EBlackboardValueType::UInt32))
    {
      return false;
    }

    auto fFromBits = [](uint32_t _uBits) noexcept -> float
    {
      float fVal = 0.0f;
      std::memcpy(&fVal, &_uBits, sizeof(float));
      return fVal;
    };

    const auto eType = static_cast<psy::EBlackboardValueType>(uType);
    bool bSetOk = false;
    switch (eType)
    {
      case psy::EBlackboardValueType::Float:
        bSetOk = _rOutBlackboard.SetFloat(uId, fFromBits(auBits[0u]));
        break;
      case psy::EBlackboardValueType::Vec2:
        bSetOk = _rOutBlackboard.SetVec2(
            uId,
            core::math::Vec2(fFromBits(auBits[0u]), fFromBits(auBits[1u])));
        break;
      case psy::EBlackboardValueType::Vec3:
        bSetOk = _rOutBlackboard.SetVec3(
            uId,
            core::math::Vec3(fFromBits(auBits[0u]), fFromBits(auBits[1u]), fFromBits(auBits[2u])));
        break;
      case psy::EBlackboardValueType::Vec4:
        bSetOk = _rOutBlackboard.SetVec4(
            uId,
            core::math::Vec4(
                fFromBits(auBits[0u]),
                fFromBits(auBits[1u]),
                fFromBits(auBits[2u]),
                fFromBits(auBits[3u])));
        break;
      case psy::EBlackboardValueType::UInt32:
        bSetOk = _rOutBlackboard.SetUInt(uId, auBits[0u]);
        break;
      default:
        return false;
    }
    if (!bSetOk)
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] bool WritePrefabNode(
    CBinaryWriter& _rWriter,
    const scene::SPrefabNode& _roNode)
{
  size_t uNameLen = 0u;
  while (uNameLen < scene::kMaxPrefabNodeNameLength && _roNode.m_acName[uNameLen] != '\0')
  {
    ++uNameLen;
  }

  if (!_rWriter.WriteString(std::string_view(_roNode.m_acName, uNameLen)) ||
      !_rWriter.WriteI32(_roNode.m_iParentNodeIndex) ||
      !_rWriter.WriteU32(_roNode.m_uComponentMask) ||
      !_rWriter.WriteVec3(_roNode.m_v3LocalPosition) ||
      !_rWriter.WriteQuat(_roNode.m_qLocalRotation) ||
      !_rWriter.WriteVec3(_roNode.m_v3LocalScale))
  {
    return false;
  }

  const bool bHasMesh = _roNode.HasComponent(scene::EPrefabComponentMask::MeshRenderer);
  const bool bHasSkinned = _roNode.HasComponent(scene::EPrefabComponentMask::SkinnedMeshRenderer);

  if (bHasMesh)
  {
    const scene::MeshRenderer& roMr = _roNode.m_oMeshRenderer;
    if (!_rWriter.WriteU32(roMr.m_uLayerMask) ||
        !_rWriter.WriteBool(roMr.m_bVisible) ||
        !_rWriter.WriteBool(roMr.m_bCastShadows) ||
        !_rWriter.WriteBool(roMr.m_bReceiveShadows))
    {
      return false;
    }
  }

  if (bHasMesh || bHasSkinned)
  {
    if (!_rWriter.WriteString(_roNode.m_sMeshPath) ||
        !_rWriter.WriteU64(_roNode.m_uMeshAssetId) ||
        !_rWriter.WriteString(_roNode.m_sMaterialPath) ||
        !_rWriter.WriteU64(_roNode.m_uMaterialAssetId))
    {
      return false;
    }
  }

  if (bHasSkinned)
  {
    const scene::SkinnedMeshRenderer& roSmr = _roNode.m_oSkinnedMeshRenderer;
    if (!_rWriter.WriteF32(roSmr.m_fPlaybackTime) ||
        !_rWriter.WriteF32(roSmr.m_fPlaybackSpeed) ||
        !_rWriter.WriteU32(roSmr.m_uLayerMask) ||
        !_rWriter.WriteU32(roSmr.m_uJointCount) ||
        !_rWriter.WriteBool(roSmr.m_bPlaying) ||
        !_rWriter.WriteBool(roSmr.m_bLoop) ||
        !_rWriter.WriteBool(roSmr.m_bVisible) ||
        !_rWriter.WriteBool(roSmr.m_bCastShadows) ||
        !_rWriter.WriteBool(roSmr.m_bReceiveShadows) ||
        !_rWriter.WriteString(_roNode.m_sSkeletonPath) ||
        !_rWriter.WriteU64(_roNode.m_uSkeletonAssetId) ||
        !_rWriter.WriteString(_roNode.m_sAnimationClipPath) ||
        !_rWriter.WriteU64(_roNode.m_uAnimationClipAssetId))
    {
      return false;
    }
  }

  if (_roNode.HasComponent(scene::EPrefabComponentMask::Light))
  {
    const scene::Light& roLight = _roNode.m_oLight;
    if (!_rWriter.WriteVec3(roLight.m_v3Color) ||
        !_rWriter.WriteF32(roLight.m_fIntensity) ||
        !_rWriter.WriteF32(roLight.m_fRange) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(roLight.m_eType)) ||
        !_rWriter.WriteBool(roLight.m_bEnabled) ||
        !_rWriter.WriteBool(roLight.m_bCastShadows))
    {
      return false;
    }
  }

  if (_roNode.HasComponent(scene::EPrefabComponentMask::RigidBody))
  {
    const scene::RigidBody& roRb = _roNode.m_oRigidBody;
    const physics::SPhysicsBodyDesc& roDesc = _roNode.m_oPhysicsBodyDesc;
    if (!_rWriter.WriteBool(roRb.m_bSyncToTransform) ||
        !_rWriter.WriteBool(roRb.m_bSyncFromTransform) ||
        !_rWriter.WriteBool(roRb.m_bInterpolate) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(roDesc.m_eType)) ||
        !_rWriter.WriteVec3(roDesc.m_v3Position) ||
        !_rWriter.WriteQuat(roDesc.m_qRotation) ||
        !_rWriter.WriteVec3(roDesc.m_v3LinearVelocity) ||
        !_rWriter.WriteVec3(roDesc.m_v3AngularVelocity) ||
        !_rWriter.WriteVec3(roDesc.m_oShape.m_v3LocalOffset) ||
        !_rWriter.WriteF32(roDesc.m_oShape.m_fRadius) ||
        !_rWriter.WriteVec3(roDesc.m_oShape.m_v3HalfExtents) ||
        !_rWriter.WriteU16(roDesc.m_oShape.m_uConvexHullIndex) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(roDesc.m_oShape.m_eType)) ||
        !_rWriter.WriteF32(roDesc.m_oMaterial.m_fFriction) ||
        !_rWriter.WriteF32(roDesc.m_oMaterial.m_fRestitution) ||
        !_rWriter.WriteF32(roDesc.m_oMaterial.m_fLinearDamping) ||
        !_rWriter.WriteF32(roDesc.m_oMaterial.m_fAngularDamping) ||
        !_rWriter.WriteU32(roDesc.m_oFilter.m_uCategoryBits) ||
        !_rWriter.WriteU32(roDesc.m_oFilter.m_uMaskBits) ||
        !_rWriter.WriteF32(roDesc.m_fMass) ||
        !_rWriter.WriteF32(roDesc.m_fGravityScale) ||
        !_rWriter.WriteU32(roDesc.m_uFlags))
    {
      return false;
    }

    const uint32_t uHullVertCount = static_cast<uint32_t>(_roNode.m_vctConvexHullVertices.size());
    if (!_rWriter.WriteU32(uHullVertCount))
    {
      return false;
    }
    for (uint32_t uIdx = 0u; uIdx < uHullVertCount; ++uIdx)
    {
      if (!_rWriter.WriteVec3(_roNode.m_vctConvexHullVertices[uIdx]))
      {
        return false;
      }
    }
  }

  const bool bHasEmitter = _roNode.HasComponent(scene::EPrefabComponentMask::ParticleEmitter);
  const bool bHasPsy = _roNode.HasComponent(scene::EPrefabComponentMask::PsyParticleSystem);

  if (bHasEmitter)
  {
    const scene::ParticleEmitter& roPe = _roNode.m_oParticleEmitter;
    if (!_rWriter.WriteU64(roPe.m_uPsyAssetId) ||
        !_rWriter.WriteF32(roPe.m_fEmissionRateScale) ||
        !_rWriter.WriteBool(roPe.m_bPlaying) ||
        !_rWriter.WriteBool(roPe.m_bLooping))
    {
      return false;
    }
  }

  if (bHasPsy)
  {
    const psy::ParticleSystemComponent& roPsy = _roNode.m_oPsyComponent;
    if (!_rWriter.WriteU64(roPsy.m_uSeed) ||
        !_rWriter.WriteF32(roPsy.m_fTimeScale) ||
        !_rWriter.WriteBool(roPsy.m_bUseCustomSeed) ||
        !_rWriter.WriteBool(roPsy.m_bPlayOnAwake) ||
        !_rWriter.WriteBool(roPsy.m_bAutoDestroy) ||
        !_rWriter.WriteBool(roPsy.m_bDebugDrawBounds) ||
        !_rWriter.WriteBool(roPsy.m_bDebugDrawEmitters) ||
        !WriteBlackboard(_rWriter, roPsy.m_oBlackboardOverrides))
    {
      return false;
    }
  }

  if (bHasEmitter || bHasPsy)
  {
    if (!_rWriter.WriteString(_roNode.m_sPsyPath) ||
        !_rWriter.WriteU64(_roNode.m_uPsyAssetId))
    {
      return false;
    }
  }

  if (_roNode.HasComponent(scene::EPrefabComponentMask::AudioSource))
  {
    const scene::AudioSource& roAs = _roNode.m_oAudioSource;
    if (!_rWriter.WriteU64(roAs.m_uClipAssetId) ||
        !_rWriter.WriteF32(roAs.m_fVolume) ||
        !_rWriter.WriteF32(roAs.m_fPitch) ||
        !_rWriter.WriteF32(roAs.m_fMinDistance) ||
        !_rWriter.WriteF32(roAs.m_fMaxDistance) ||
        !_rWriter.WriteBool(roAs.m_bLooping) ||
        !_rWriter.WriteBool(roAs.m_bSpatialized) ||
        !_rWriter.WriteBool(roAs.m_bPlayOnAwake) ||
        !_rWriter.WriteU8(roAs.m_uBus) ||
        !_rWriter.WriteU8(roAs.m_uAttenuationModel) ||
        !_rWriter.WriteBool(roAs.m_bStreaming) ||
        !_rWriter.WriteBool(roAs.m_bPersistentAcrossScenes) ||
        !_rWriter.WriteBool(roAs.m_bEnableHrtf) ||
        !_rWriter.WriteString(_roNode.m_sAudioClipPath))
    {
      return false;
    }
  }

  if (_roNode.HasComponent(scene::EPrefabComponentMask::AudioListener))
  {
    const scene::AudioListener& roAl = _roNode.m_oAudioListener;
    if (!_rWriter.WriteF32(roAl.m_fMasterVolume) ||
        !_rWriter.WriteBool(roAl.m_bActive))
    {
      return false;
    }
  }

  const uint32_t uCustomCount = static_cast<uint32_t>(_roNode.m_vctCustomComponents.size());
  if (!_rWriter.WriteU32(uCustomCount))
  {
    return false;
  }

  for (const scene::SPrefabCustomComponentBlob& roBlob : _roNode.m_vctCustomComponents)
  {
    const uint32_t uByteCount = static_cast<uint32_t>(roBlob.m_vctRawBytes.size());
    const uint32_t uRemapCount = static_cast<uint32_t>(roBlob.m_vctEntityRemaps.size());
    if (!_rWriter.WriteString(roBlob.m_sComponentName) ||
        !_rWriter.WriteU32(uByteCount))
    {
      return false;
    }
    if (uByteCount > 0u && !_rWriter.WriteBytes(roBlob.m_vctRawBytes.data(), uByteCount))
    {
      return false;
    }
    if (!_rWriter.WriteU32(uRemapCount))
    {
      return false;
    }
    for (const scene::SPrefabEntityFieldRemap& roRemap : roBlob.m_vctEntityRemaps)
    {
      if (!_rWriter.WriteU32(roRemap.m_uByteOffset) ||
          !_rWriter.WriteI32(roRemap.m_iTargetNodeIndex))
      {
        return false;
      }
    }
  }

  return true;
}

[[nodiscard]] bool ReadPrefabNode(
    CBinaryReader& _rReader,
    scene::SPrefabNode& _rOutNode)
{
  _rOutNode = scene::SPrefabNode{};

  std::string sName{};
  if (!_rReader.ReadString(sName, scene::kMaxPrefabNodeNameLength) ||
      !_rReader.ReadI32(_rOutNode.m_iParentNodeIndex) ||
      !_rReader.ReadU32(_rOutNode.m_uComponentMask) ||
      !_rReader.ReadVec3(_rOutNode.m_v3LocalPosition) ||
      !_rReader.ReadQuat(_rOutNode.m_qLocalRotation) ||
      !_rReader.ReadVec3(_rOutNode.m_v3LocalScale))
  {
    return false;
  }

  if (!IsFiniteVec3(_rOutNode.m_v3LocalPosition) ||
      !IsFiniteQuat(_rOutNode.m_qLocalRotation) ||
      !IsFiniteVec3(_rOutNode.m_v3LocalScale))
  {
    return false;
  }

  std::memset(_rOutNode.m_acName, 0, sizeof(_rOutNode.m_acName));
  if (!sName.empty())
  {
    const size_t uCopyLen = std::min(sName.size(), static_cast<size_t>(scene::kMaxPrefabNodeNameLength - 1u));
    std::memcpy(_rOutNode.m_acName, sName.data(), uCopyLen);
    _rOutNode.m_acName[uCopyLen] = '\0';
  }

  const bool bHasMesh = _rOutNode.HasComponent(scene::EPrefabComponentMask::MeshRenderer);
  const bool bHasSkinned = _rOutNode.HasComponent(scene::EPrefabComponentMask::SkinnedMeshRenderer);

  if (bHasMesh)
  {
    scene::MeshRenderer& rMr = _rOutNode.m_oMeshRenderer;
    if (!_rReader.ReadU32(rMr.m_uLayerMask) ||
        !_rReader.ReadBool(rMr.m_bVisible) ||
        !_rReader.ReadBool(rMr.m_bCastShadows) ||
        !_rReader.ReadBool(rMr.m_bReceiveShadows))
    {
      return false;
    }
  }

  if (bHasMesh || bHasSkinned)
  {
    if (!_rReader.ReadString(_rOutNode.m_sMeshPath) ||
        !_rReader.ReadU64(_rOutNode.m_uMeshAssetId) ||
        !_rReader.ReadString(_rOutNode.m_sMaterialPath) ||
        !_rReader.ReadU64(_rOutNode.m_uMaterialAssetId))
    {
      return false;
    }
  }

  if (bHasSkinned)
  {
    scene::SkinnedMeshRenderer& rSmr = _rOutNode.m_oSkinnedMeshRenderer;
    if (!_rReader.ReadF32(rSmr.m_fPlaybackTime) ||
        !_rReader.ReadF32(rSmr.m_fPlaybackSpeed) ||
        !_rReader.ReadU32(rSmr.m_uLayerMask) ||
        !_rReader.ReadU32(rSmr.m_uJointCount) ||
        !_rReader.ReadBool(rSmr.m_bPlaying) ||
        !_rReader.ReadBool(rSmr.m_bLoop) ||
        !_rReader.ReadBool(rSmr.m_bVisible) ||
        !_rReader.ReadBool(rSmr.m_bCastShadows) ||
        !_rReader.ReadBool(rSmr.m_bReceiveShadows) ||
        !_rReader.ReadString(_rOutNode.m_sSkeletonPath) ||
        !_rReader.ReadU64(_rOutNode.m_uSkeletonAssetId) ||
        !_rReader.ReadString(_rOutNode.m_sAnimationClipPath) ||
        !_rReader.ReadU64(_rOutNode.m_uAnimationClipAssetId))
    {
      return false;
    }
  }

  if (_rOutNode.HasComponent(scene::EPrefabComponentMask::Light))
  {
    scene::Light& rLight = _rOutNode.m_oLight;
    uint8_t uLightType = 0u;
    if (!_rReader.ReadVec3(rLight.m_v3Color) ||
        !_rReader.ReadF32(rLight.m_fIntensity) ||
        !_rReader.ReadF32(rLight.m_fRange) ||
        !_rReader.ReadU8(uLightType) ||
        !_rReader.ReadBool(rLight.m_bEnabled) ||
        !_rReader.ReadBool(rLight.m_bCastShadows))
    {
      return false;
    }
    if (uLightType > static_cast<uint8_t>(scene::ELightType::Point))
    {
      return false;
    }
    rLight.m_eType = static_cast<scene::ELightType>(uLightType);
  }

  if (_rOutNode.HasComponent(scene::EPrefabComponentMask::RigidBody))
  {
    scene::RigidBody& rRb = _rOutNode.m_oRigidBody;
    physics::SPhysicsBodyDesc& rDesc = _rOutNode.m_oPhysicsBodyDesc;
    uint8_t uBodyType = 0u;
    uint8_t uShapeType = 0u;
    if (!_rReader.ReadBool(rRb.m_bSyncToTransform) ||
        !_rReader.ReadBool(rRb.m_bSyncFromTransform) ||
        !_rReader.ReadBool(rRb.m_bInterpolate) ||
        !_rReader.ReadU8(uBodyType) ||
        !_rReader.ReadVec3(rDesc.m_v3Position) ||
        !_rReader.ReadQuat(rDesc.m_qRotation) ||
        !_rReader.ReadVec3(rDesc.m_v3LinearVelocity) ||
        !_rReader.ReadVec3(rDesc.m_v3AngularVelocity) ||
        !_rReader.ReadVec3(rDesc.m_oShape.m_v3LocalOffset) ||
        !_rReader.ReadF32(rDesc.m_oShape.m_fRadius) ||
        !_rReader.ReadVec3(rDesc.m_oShape.m_v3HalfExtents) ||
        !_rReader.ReadU16(rDesc.m_oShape.m_uConvexHullIndex) ||
        !_rReader.ReadU8(uShapeType) ||
        !_rReader.ReadF32(rDesc.m_oMaterial.m_fFriction) ||
        !_rReader.ReadF32(rDesc.m_oMaterial.m_fRestitution) ||
        !_rReader.ReadF32(rDesc.m_oMaterial.m_fLinearDamping) ||
        !_rReader.ReadF32(rDesc.m_oMaterial.m_fAngularDamping) ||
        !_rReader.ReadU32(rDesc.m_oFilter.m_uCategoryBits) ||
        !_rReader.ReadU32(rDesc.m_oFilter.m_uMaskBits) ||
        !_rReader.ReadF32(rDesc.m_fMass) ||
        !_rReader.ReadF32(rDesc.m_fGravityScale) ||
        !_rReader.ReadU32(rDesc.m_uFlags))
    {
      return false;
    }

    if (uBodyType > static_cast<uint8_t>(physics::EBodyType::Dynamic) ||
        uShapeType > static_cast<uint8_t>(physics::EBodyShapeType::ConvexHull))
    {
      return false;
    }
    rDesc.m_eType = static_cast<physics::EBodyType>(uBodyType);
    rDesc.m_oShape.m_eType = static_cast<physics::EBodyShapeType>(uShapeType);

    uint32_t uHullVertCount = 0u;
    if (!_rReader.ReadU32(uHullVertCount) || uHullVertCount > kMaxBinaryConvexHullVertices)
    {
      return false;
    }
    _rOutNode.m_vctConvexHullVertices.resize(uHullVertCount);
    for (uint32_t uIdx = 0u; uIdx < uHullVertCount; ++uIdx)
    {
      if (!_rReader.ReadVec3(_rOutNode.m_vctConvexHullVertices[uIdx]))
      {
        return false;
      }
    }
  }

  const bool bHasEmitter = _rOutNode.HasComponent(scene::EPrefabComponentMask::ParticleEmitter);
  const bool bHasPsy = _rOutNode.HasComponent(scene::EPrefabComponentMask::PsyParticleSystem);

  if (bHasEmitter)
  {
    scene::ParticleEmitter& rPe = _rOutNode.m_oParticleEmitter;
    if (!_rReader.ReadU64(rPe.m_uPsyAssetId) ||
        !_rReader.ReadF32(rPe.m_fEmissionRateScale) ||
        !_rReader.ReadBool(rPe.m_bPlaying) ||
        !_rReader.ReadBool(rPe.m_bLooping))
    {
      return false;
    }
  }

  if (bHasPsy)
  {
    psy::ParticleSystemComponent& rPsy = _rOutNode.m_oPsyComponent;
    if (!_rReader.ReadU64(rPsy.m_uSeed) ||
        !_rReader.ReadF32(rPsy.m_fTimeScale) ||
        !_rReader.ReadBool(rPsy.m_bUseCustomSeed) ||
        !_rReader.ReadBool(rPsy.m_bPlayOnAwake) ||
        !_rReader.ReadBool(rPsy.m_bAutoDestroy) ||
        !_rReader.ReadBool(rPsy.m_bDebugDrawBounds) ||
        !_rReader.ReadBool(rPsy.m_bDebugDrawEmitters) ||
        !ReadBlackboard(_rReader, rPsy.m_oBlackboardOverrides))
    {
      return false;
    }
  }

  if (bHasEmitter || bHasPsy)
  {
    if (!_rReader.ReadString(_rOutNode.m_sPsyPath) ||
        !_rReader.ReadU64(_rOutNode.m_uPsyAssetId))
    {
      return false;
    }
  }

  if (_rOutNode.HasComponent(scene::EPrefabComponentMask::AudioSource))
  {
    scene::AudioSource& rAs = _rOutNode.m_oAudioSource;
    if (!_rReader.ReadU64(rAs.m_uClipAssetId) ||
        !_rReader.ReadF32(rAs.m_fVolume) ||
        !_rReader.ReadF32(rAs.m_fPitch) ||
        !_rReader.ReadF32(rAs.m_fMinDistance) ||
        !_rReader.ReadF32(rAs.m_fMaxDistance) ||
        !_rReader.ReadBool(rAs.m_bLooping) ||
        !_rReader.ReadBool(rAs.m_bSpatialized) ||
        !_rReader.ReadBool(rAs.m_bPlayOnAwake) ||
        !_rReader.ReadU8(rAs.m_uBus) ||
        !_rReader.ReadU8(rAs.m_uAttenuationModel) ||
        !_rReader.ReadBool(rAs.m_bStreaming) ||
        !_rReader.ReadBool(rAs.m_bPersistentAcrossScenes) ||
        !_rReader.ReadBool(rAs.m_bEnableHrtf) ||
        !_rReader.ReadString(_rOutNode.m_sAudioClipPath))
    {
      return false;
    }
  }

  if (_rOutNode.HasComponent(scene::EPrefabComponentMask::AudioListener))
  {
    scene::AudioListener& rAl = _rOutNode.m_oAudioListener;
    if (!_rReader.ReadF32(rAl.m_fMasterVolume) ||
        !_rReader.ReadBool(rAl.m_bActive))
    {
      return false;
    }
  }

  uint32_t uCustomCount = 0u;
  if (!_rReader.ReadU32(uCustomCount) || uCustomCount > kMaxBinaryCustomComponentsPerNode)
  {
    return false;
  }

  _rOutNode.m_vctCustomComponents.reserve(uCustomCount);
  for (uint32_t uIdx = 0u; uIdx < uCustomCount; ++uIdx)
  {
    scene::SPrefabCustomComponentBlob oBlob{};
    uint32_t uByteCount = 0u;
    if (!_rReader.ReadString(oBlob.m_sComponentName) ||
        !_rReader.ReadU32(uByteCount) ||
        uByteCount > kMaxBinaryCustomComponentBytes)
    {
      return false;
    }
    if (uByteCount > 0u)
    {
      oBlob.m_vctRawBytes.resize(uByteCount);
      if (!_rReader.ReadBytes(oBlob.m_vctRawBytes.data(), uByteCount))
      {
        return false;
      }
    }

    uint32_t uRemapCount = 0u;
    if (!_rReader.ReadU32(uRemapCount) || uRemapCount > kMaxBinaryEntityRemapsPerComponent)
    {
      return false;
    }
    oBlob.m_vctEntityRemaps.resize(uRemapCount);
    for (uint32_t uRemapIdx = 0u; uRemapIdx < uRemapCount; ++uRemapIdx)
    {
      if (!_rReader.ReadU32(oBlob.m_vctEntityRemaps[uRemapIdx].m_uByteOffset) ||
          !_rReader.ReadI32(oBlob.m_vctEntityRemaps[uRemapIdx].m_iTargetNodeIndex))
      {
        return false;
      }
    }

    _rOutNode.m_vctCustomComponents.push_back(std::move(oBlob));
  }

  return true;
}

[[nodiscard]] bool IsBuiltInSceneComponentId(
    ecs::ComponentTypeId _uTypeId,
    const char* _szName) noexcept
{
  if (_uTypeId == ecs::ComponentType<scene::Transform>::Id() ||
      _uTypeId == ecs::ComponentType<scene::MeshRenderer>::Id() ||
      _uTypeId == ecs::ComponentType<scene::SkinnedMeshRenderer>::Id() ||
      _uTypeId == ecs::ComponentType<scene::Light>::Id() ||
      _uTypeId == ecs::ComponentType<scene::RigidBody>::Id() ||
      _uTypeId == ecs::ComponentType<scene::ParticleEmitter>::Id() ||
      _uTypeId == ecs::ComponentType<psy::ParticleSystemComponent>::Id() ||
      _uTypeId == ecs::ComponentType<scene::AudioSource>::Id() ||
      _uTypeId == ecs::ComponentType<scene::AudioListener>::Id())
  {
    return true;
  }

  if (_szName != nullptr)
  {
    const std::string_view svName(_szName);
    if (svName == "SEntityName" || svName == "editor::SEntityName")
    {
      return true;
    }
  }

  return false;
}

[[nodiscard]] std::string ResolveAssetPathForCapture(
    const scene::SSceneSerializeOptions& _roOptions,
    AssetID _uAssetId,
    std::string_view _svFallbackPath = {})
{
  if (_uAssetId != kInvalidAssetID && _roOptions.m_pAssetPathOverrides != nullptr)
  {
    const auto it = _roOptions.m_pAssetPathOverrides->find(_uAssetId);
    if (it != _roOptions.m_pAssetPathOverrides->end() && !it->second.empty())
    {
      return NormalizeAssetPath(it->second);
    }
  }

  if (!_svFallbackPath.empty())
  {
    return NormalizeAssetPath(_svFallbackPath);
  }

  return {};
}

[[nodiscard]] bool ReadDiskFileAligned(
    std::string_view _svDiskPath,
    CAlignedByteBuffer& _rOutBuffer,
    size_t _uAlignment,
    std::string* _pOutError)
{
  if (_svDiskPath.empty())
  {
    SetError(_pOutError, "Binary file path is empty.");
    return false;
  }

  std::ifstream oFile(std::string(_svDiskPath), std::ios::binary | std::ios::ate);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open binary file: " + std::string(_svDiskPath));
    return false;
  }

  const std::streampos iEnd = oFile.tellg();
  if (iEnd < 0)
  {
    SetError(_pOutError, "Failed to query binary file size: " + std::string(_svDiskPath));
    return false;
  }

  const size_t uSize = static_cast<size_t>(iEnd);
  if (!_rOutBuffer.Resize(uSize, _uAlignment, false))
  {
    SetError(_pOutError, "Failed to allocate aligned buffer for binary file.");
    return false;
  }

  if (uSize == 0u)
  {
    return true;
  }

  oFile.seekg(0, std::ios::beg);
  oFile.read(reinterpret_cast<char*>(_rOutBuffer.Data()), static_cast<std::streamsize>(uSize));
  if (!oFile || static_cast<size_t>(oFile.gcount()) != uSize)
  {
    SetError(_pOutError, "Failed to read all bytes from binary file: " + std::string(_svDiskPath));
    return false;
  }

  return true;
}

} // namespace

// ============================================================================
// 1. .matb — CMaterialBinaryCodec & CMaterialBinaryLoader
// ============================================================================

CMaterialBinaryCodec::CMaterialBinaryCodec()
    : TBinaryAssetCodec<MaterialAsset>(SBinaryCodecDesc{
          kBinaryTypeMaterial,
          kInvalidAssetTypeId,
          1u,
          kMaterialBinarySchemaVersion,
          kDefaultBinaryPayloadAlignment,
          EPlatformTag::Generic,
          2u,
          0u,
          "MaterialAsset",
          std::string(kExtMatBin)})
{
}

bool CMaterialBinaryCodec::EncodePayload(
    const MaterialAsset& _roMaterial,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (!_roMaterial.IsValid())
  {
    SetError(_pOutError, "CMaterialBinaryCodec::EncodePayload: MaterialAsset is invalid.");
    return false;
  }

  if (!_rWriter.BeginChunk(kChunkMatMeta, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  if (!_rWriter.WriteU32(_roMaterial.m_uSchemaVersion) ||
      !_rWriter.WriteString(_roMaterial.m_sName) ||
      !_rWriter.WriteVec4(_roMaterial.m_v4AlbedoFactor) ||
      !_rWriter.WriteF32(_roMaterial.m_fMetallicFactor) ||
      !_rWriter.WriteF32(_roMaterial.m_fRoughnessFactor) ||
      !_rWriter.WriteF32(_roMaterial.m_fNormalScale) ||
      !_rWriter.WriteVec3(_roMaterial.m_v3EmissiveFactor) ||
      !_rWriter.WriteU8(static_cast<uint8_t>(_roMaterial.m_eAlphaMode)) ||
      !_rWriter.WriteF32(_roMaterial.m_fAlphaCutoff) ||
      !_rWriter.WriteBool(_roMaterial.m_bDoubleSided) ||
      !_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  if (!_rWriter.BeginChunk(kChunkMatTextures, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  const MaterialTextureSlot* apSlots[5] = {
      &_roMaterial.m_oAlbedoMap,
      &_roMaterial.m_oMetallicMap,
      &_roMaterial.m_oRoughnessMap,
      &_roMaterial.m_oNormalMap,
      &_roMaterial.m_oEmissiveMap};

  for (const MaterialTextureSlot* pSlot : apSlots)
  {
    if (!_rWriter.WriteString(pSlot->m_sPath) ||
        !_rWriter.WriteU64(pSlot->m_uAssetId))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  return true;
}

bool CMaterialBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    MaterialAsset& _rOutMaterial,
    std::string* _pOutError) const
{
  (void)_roHeader;

  CBinaryReader oMetaReader{};
  if (!_rReader.OpenChunkReader(kChunkMatMeta, oMetaReader))
  {
    SetError(_pOutError, "CMaterialBinaryCodec::DecodePayload: Missing META chunk.");
    return false;
  }

  MaterialAsset oTemp{};
  oTemp.Reset();

  uint8_t uAlphaMode = 0u;
  if (!oMetaReader.ReadU32(oTemp.m_uSchemaVersion) ||
      !oMetaReader.ReadString(oTemp.m_sName) ||
      !oMetaReader.ReadVec4(oTemp.m_v4AlbedoFactor) ||
      !oMetaReader.ReadF32(oTemp.m_fMetallicFactor) ||
      !oMetaReader.ReadF32(oTemp.m_fRoughnessFactor) ||
      !oMetaReader.ReadF32(oTemp.m_fNormalScale) ||
      !oMetaReader.ReadVec3(oTemp.m_v3EmissiveFactor) ||
      !oMetaReader.ReadU8(uAlphaMode) ||
      !oMetaReader.ReadF32(oTemp.m_fAlphaCutoff) ||
      !oMetaReader.ReadBool(oTemp.m_bDoubleSided))
  {
    SetError(_pOutError, "CMaterialBinaryCodec::DecodePayload: Failed to read META chunk.");
    return false;
  }

  if (uAlphaMode > static_cast<uint8_t>(EMaterialAlphaMode::Blend))
  {
    SetError(_pOutError, "CMaterialBinaryCodec::DecodePayload: Invalid alpha mode enum.");
    return false;
  }
  oTemp.m_eAlphaMode = static_cast<EMaterialAlphaMode>(uAlphaMode);

  CBinaryReader oTexReader{};
  if (!_rReader.OpenChunkReader(kChunkMatTextures, oTexReader))
  {
    SetError(_pOutError, "CMaterialBinaryCodec::DecodePayload: Missing TEXS chunk.");
    return false;
  }

  MaterialTextureSlot* apSlots[5] = {
      &oTemp.m_oAlbedoMap,
      &oTemp.m_oMetallicMap,
      &oTemp.m_oRoughnessMap,
      &oTemp.m_oNormalMap,
      &oTemp.m_oEmissiveMap};

  for (MaterialTextureSlot* pSlot : apSlots)
  {
    std::string sPath{};
    AssetID uAssetId = kInvalidAssetID;
    if (!oTexReader.ReadString(sPath) || !oTexReader.ReadU64(uAssetId))
    {
      SetError(_pOutError, "CMaterialBinaryCodec::DecodePayload: Failed to read TEXS slot.");
      return false;
    }

    pSlot->Clear();
    if (!sPath.empty())
    {
      pSlot->SetPath(sPath);
    }
    else if (uAssetId != kInvalidAssetID)
    {
      pSlot->m_uAssetId = uAssetId;
    }
    pSlot->m_uBindlessIndex = kInvalidBindlessIndex;
  }

  if (!oTemp.IsValid())
  {
    SetError(_pOutError, "CMaterialBinaryCodec::DecodePayload: Decoded MaterialAsset failed validation.");
    return false;
  }

  _rOutMaterial = std::move(oTemp);
  return true;
}

CMaterialBinaryLoader::CMaterialBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pCodecRegistry(_pCodecRegistry)
{
}

bool CMaterialBinaryLoader::Load(
    const AssetLoadContext& _roContext,
    MaterialAsset& _rOutMaterial)
{
  CAlignedByteBuffer oBuffer{};
  std::string sError{};
  if (!ReadAssetContextAlignedBytes(
          _roContext,
          oBuffer,
          kDefaultBinaryPayloadAlignment,
          &sError))
  {
    return false;
  }

  return DecodeWithRegistryOrFallback<MaterialAsset, CMaterialBinaryCodec>(
      m_pCodecRegistry,
      oBuffer,
      kBinaryTypeMaterial,
      _rOutMaterial,
      &sError);
}

void CMaterialBinaryLoader::Unload(MaterialAsset& _rMaterial) noexcept
{
  _rMaterial.Reset();
}

// ============================================================================
// 2. .psyb — CPsyBinaryCodec & CPsyBinaryLoader
// ============================================================================

CPsyBinaryCodec::CPsyBinaryCodec()
    : TBinaryAssetCodec<psy::CParticleSystemAsset>(SBinaryCodecDesc{
          kBinaryTypePsy,
          kInvalidAssetTypeId,
          1u,
          kPsyBinarySchemaVersion,
          kSimdBinaryPayloadAlignment,
          EPlatformTag::Generic,
          6u,
          0u,
          "ParticleSystemAsset",
          std::string(kExtPsyBin)})
{
}

bool CPsyBinaryCodec::EncodePayload(
    const psy::CParticleSystemAsset& _roPsyAsset,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (!_roPsyAsset.Validate())
  {
    SetError(_pOutError, "CPsyBinaryCodec::EncodePayload: CParticleSystemAsset failed Validate().");
    return false;
  }

  // Chunk 1: META
  if (!_rWriter.BeginChunk(kChunkPsyMeta, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  const psy::SParticleSystemConfig& roCfg = _roPsyAsset.GetConfig();
  const psy::SPsyClockConfig& roClock = roCfg.m_oClockConfig;

  if (!_rWriter.WriteU32(_roPsyAsset.GetSchemaVersion()) ||
      !_rWriter.WriteU32(_roPsyAsset.GetContentVersion()) ||
      !_rWriter.WriteString(_roPsyAsset.GetName()) ||
      !_rWriter.WriteF32(roCfg.m_fDuration) ||
      !_rWriter.WriteBool(roCfg.m_bLoop) ||
      !_rWriter.WriteU8(static_cast<uint8_t>(roCfg.m_eSimulationSpace)) ||
      !_rWriter.WriteU8(static_cast<uint8_t>(roCfg.m_eStopPolicy)) ||
      !_rWriter.WriteU8(static_cast<uint8_t>(roClock.m_eTimeMode)) ||
      !_rWriter.WriteBool(roClock.m_bUseFixedStep) ||
      !_rWriter.WriteF32(roClock.m_fFixedDeltaTime) ||
      !_rWriter.WriteF32(roClock.m_fMaxDeltaTime) ||
      !_rWriter.WriteU32(roClock.m_uMaxFixedSteps) ||
      !_rWriter.WriteF32(roClock.m_fWarmupTime) ||
      !_rWriter.WriteF32(roClock.m_fWarmupStepDeltaTime) ||
      !_rWriter.WriteU32(roClock.m_uMaxWarmupSteps) ||
      !_rWriter.WriteU64(roCfg.m_uBaseSeed) ||
      !_rWriter.WriteBool(roCfg.m_bDeterministicSeed) ||
      !_rWriter.WriteU8(static_cast<uint8_t>(roCfg.m_eBoundsMode)) ||
      !_rWriter.WriteAABB(roCfg.m_oFixedLocalBounds) ||
      !_rWriter.WriteF32(roCfg.m_fDynamicBoundsPadding) ||
      !_rWriter.WriteU8(static_cast<uint8_t>(roCfg.m_eCullPolicy)) ||
      !_rWriter.WriteU32(roCfg.m_uMaxSubEmitterDepth) ||
      !_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  // Chunk 2: CHAN (custom channels beyond built-ins)
  if (!_rWriter.BeginChunk(kChunkPsyChannels, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  const psy::CChannelRegistry& roReg = _roPsyAsset.GetChannelRegistry();
  const uint32_t uBuiltInCount = static_cast<uint32_t>(psy::EBuiltInChannel::Count);
  const uint32_t uTotalChannels = roReg.GetRegisteredCount();
  const uint32_t uCustomCount = (uTotalChannels > uBuiltInCount) ? (uTotalChannels - uBuiltInCount) : 0u;

  if (!_rWriter.WriteU32(uCustomCount))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (uint32_t uChIdx = uBuiltInCount; uChIdx < uTotalChannels; ++uChIdx)
  {
    const psy::SChannelDescriptor* pDesc = roReg.GetDescriptor(static_cast<psy::ChannelId>(uChIdx));
    if (pDesc == nullptr)
    {
      SetError(_pOutError, "CPsyBinaryCodec::EncodePayload: Missing custom channel descriptor.");
      return false;
    }

    size_t uLen = 0u;
    while (uLen < psy::kMaxChannelNameCapacity && pDesc->m_acName[uLen] != '\0')
    {
      ++uLen;
    }

    if (!_rWriter.WriteString(std::string_view(pDesc->m_acName, uLen)) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pDesc->m_eScalarType)) ||
        !_rWriter.WriteU32(pDesc->m_uDefaultBits))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  // Chunk 3: CLUT (pre-baked scalar curve LUTs, 64B aligned)
  if (!_rWriter.BeginChunk(kChunkPsyCurveLuts, kSimdBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  const std::vector<psy::SNamedCurveLut>& rvctCurves = _roPsyAsset.GetCurveLuts();
  if (!_rWriter.WriteU32(static_cast<uint32_t>(rvctCurves.size())))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (const psy::SNamedCurveLut& roCurve : rvctCurves)
  {
    const uint32_t uSampleCount = roCurve.m_oLut.GetSampleCount();
    if (uSampleCount < psy::kPsyLutMinSampleCount || uSampleCount > psy::kPsyLutMaxSampleCount)
    {
      SetError(_pOutError, "CPsyBinaryCodec::EncodePayload: Invalid curve LUT sample count.");
      return false;
    }

    if (!_rWriter.WriteString(roCurve.m_sName) ||
        !_rWriter.WriteU32(uSampleCount) ||
        !_rWriter.WritePodArray(roCurve.m_oLut.GetSamples(), uSampleCount, 4u))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  // Chunk 4: GLUT (pre-baked linear HDR RGBA color gradient LUTs, 64B aligned)
  if (!_rWriter.BeginChunk(kChunkPsyGradLuts, kSimdBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  const std::vector<psy::SNamedColorGradientLut>& rvctGrads = _roPsyAsset.GetColorGradientLuts();
  if (!_rWriter.WriteU32(static_cast<uint32_t>(rvctGrads.size())))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (const psy::SNamedColorGradientLut& roGrad : rvctGrads)
  {
    const uint32_t uSampleCount = roGrad.m_oLut.GetSampleCount();
    if (uSampleCount < psy::kPsyLutMinSampleCount || uSampleCount > psy::kPsyLutMaxSampleCount)
    {
      SetError(_pOutError, "CPsyBinaryCodec::EncodePayload: Invalid gradient LUT sample count.");
      return false;
    }

    if (!_rWriter.WriteString(roGrad.m_sName) ||
        !_rWriter.WriteU32(uSampleCount))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }

    const core::math::Vec4* pSamples = roGrad.m_oLut.GetSamples();
    for (uint32_t uIdx = 0u; uIdx < uSampleCount; ++uIdx)
    {
      if (!_rWriter.WriteVec4(pSamples[uIdx]))
      {
        SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
        return false;
      }
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  // Chunk 5: EXPR (pre-compiled VM expression bytecode records)
  if (!_rWriter.BeginChunk(kChunkPsyExpressions, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  const std::vector<psy::SPsyExpressionRecord>& rvctExprs = _roPsyAsset.GetExpressions();
  if (!_rWriter.WriteU32(static_cast<uint32_t>(rvctExprs.size())))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (const psy::SPsyExpressionRecord& roExpr : rvctExprs)
  {
    const uint32_t uBytecodeSize = static_cast<uint32_t>(roExpr.m_vctBytecode.size());
    if (!_rWriter.WriteString(roExpr.m_sName) ||
        !_rWriter.WriteString(roExpr.m_sSource) ||
        !_rWriter.WriteString(roExpr.m_sTargetChannel) ||
        !_rWriter.WriteU16(roExpr.m_uSetIndex) ||
        !_rWriter.WriteU16(roExpr.m_uModuleIndex) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(roExpr.m_eStage)) ||
        !_rWriter.WriteBool(roExpr.m_bCompiled) ||
        !_rWriter.WriteU32(uBytecodeSize))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }

    if (uBytecodeSize > 0u && !_rWriter.WriteBytes(roExpr.m_vctBytecode.data(), uBytecodeSize))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  // Chunk 6: SETS (particle sets, channels, event handlers, declarative modules + cutouts)
  if (!_rWriter.BeginChunk(kChunkPsySets, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  const uint32_t uSetCount = _roPsyAsset.GetSetCount();
  if (!_rWriter.WriteU32(uSetCount))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const psy::SParticleSetAssetDesc* pSet = _roPsyAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      SetError(_pOutError, "CPsyBinaryCodec::EncodePayload: Null set descriptor.");
      return false;
    }

    if (!_rWriter.WriteString(pSet->m_sName) ||
        !_rWriter.WriteU32(pSet->m_uMaxParticles) ||
        !_rWriter.WriteU32(pSet->m_uEventBufferCapacity) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pSet->m_eCompactionMode)) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pSet->m_eOverflowPolicy)) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pSet->m_eEventOverflowPolicy)) ||
        !_rWriter.WriteF32(pSet->m_fDuration) ||
        !_rWriter.WriteF32(pSet->m_fStartDelay) ||
        !_rWriter.WriteBool(pSet->m_bLoop) ||
        !_rWriter.WriteBool(pSet->m_bOverrideSimulationSpace) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pSet->m_eSimulationSpace)) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pSet->m_eStopPolicy)) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pSet->m_eBoundsMode)) ||
        !_rWriter.WriteAABB(pSet->m_oFixedLocalBounds) ||
        !_rWriter.WriteF32(pSet->m_fBoundsPadding) ||
        !_rWriter.WriteBool(pSet->m_bEmitBirthEvents) ||
        !_rWriter.WriteBool(pSet->m_bEmitDeathEvents) ||
        !_rWriter.WriteBool(pSet->m_bEmitLocationEvents) ||
        !_rWriter.WriteF32(pSet->m_fLocationEventInterval) ||
        !_rWriter.WriteU32(pSet->m_uMaxLocationEventsPerStep) ||
        !_rWriter.WriteF32(pSet->m_fConstantSpawnRate) ||
        !_rWriter.WriteU32(pSet->m_uInitialBurstCount) ||
        !_rWriter.WriteU16(pSet->m_uEventSourceSetIndex) ||
        !_rWriter.WriteU16(pSet->m_uSpawnPerReadEvent) ||
        !_rWriter.WriteU8(static_cast<uint8_t>(pSet->m_eTriggerEventType)) ||
        !_rWriter.WriteU32(pSet->m_uSimChunkSize) ||
        !_rWriter.WriteU64(pSet->m_uStreamSalt))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }

    if (!_rWriter.WriteU32(pSet->m_uChannelCount))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
    for (uint32_t uCh = 0u; uCh < pSet->m_uChannelCount; ++uCh)
    {
      if (!_rWriter.WriteU16(pSet->m_aoChannels[uCh]))
      {
        SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
        return false;
      }
    }

    // Event handlers / sub-emitters
    const uint32_t uHandlerCount = static_cast<uint32_t>(pSet->m_vctEventHandlers.size());
    if (!_rWriter.WriteU32(uHandlerCount))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
    for (const psy::SPsyEventHandlerAuthoringDesc& roEh : pSet->m_vctEventHandlers)
    {
      if (!_rWriter.WriteString(roEh.m_sSourceSetName) ||
          !_rWriter.WriteU16(roEh.m_uSourceSetIndex) ||
          !_rWriter.WriteU8(static_cast<uint8_t>(roEh.m_eEventType)) ||
          !_rWriter.WriteU8(roEh.m_uCustomEventId) ||
          !_rWriter.WriteBool(roEh.m_bMatchAnyCustomId) ||
          !_rWriter.WriteU32(roEh.m_uSpawnCountMin) ||
          !_rWriter.WriteU32(roEh.m_uSpawnCountMax) ||
          !_rWriter.WriteF32(roEh.m_fSpawnProbability) ||
          !_rWriter.WriteBool(roEh.m_bInheritPosition) ||
          !_rWriter.WriteF32(roEh.m_fInheritVelocityFactor) ||
          !_rWriter.WriteBool(roEh.m_bInheritColor) ||
          !_rWriter.WriteBool(roEh.m_bInheritRibbonId) ||
          !_rWriter.WriteBool(roEh.m_bAlignVelocityToNormal) ||
          !_rWriter.WriteF32(roEh.m_fNormalSpeed) ||
          !_rWriter.WriteVec3(roEh.m_v3PositionOffset) ||
          !_rWriter.WriteU32(roEh.m_uMaxEventsPerStep) ||
          !_rWriter.WriteU32(roEh.m_uMaxSpawnsPerStep))
      {
        SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
        return false;
      }
    }

    // Declarative modules (with pre-computed cutout polygons)
    const uint32_t uModCount = static_cast<uint32_t>(pSet->m_vctDeclarativeModules.size());
    if (!_rWriter.WriteU32(uModCount))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
    for (const psy::SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if (!_rWriter.WriteU8(static_cast<uint8_t>(roMod.m_eStage)) ||
          !_rWriter.WriteString(roMod.m_sType) ||
          !_rWriter.WriteString(roMod.m_sTargetChannel) ||
          !_rWriter.WriteString(roMod.m_sLutName) ||
          !_rWriter.WriteString(roMod.m_sExpression))
      {
        SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
        return false;
      }

      const uint32_t uParamCount = static_cast<uint32_t>(roMod.m_vctParams.size());
      if (!_rWriter.WriteU32(uParamCount))
      {
        SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
        return false;
      }
      for (const psy::SPsyModuleParam& roParam : roMod.m_vctParams)
      {
        if (!_rWriter.WriteString(roParam.m_sName) ||
            !_rWriter.WriteVec4(roParam.m_v4Value) ||
            !_rWriter.WriteF32(roParam.m_afExtraValues[0u]) ||
            !_rWriter.WriteF32(roParam.m_afExtraValues[1u]) ||
            !_rWriter.WriteF32(roParam.m_afExtraValues[2u]) ||
            !_rWriter.WriteF32(roParam.m_afExtraValues[3u]) ||
            !_rWriter.WriteU8(roParam.m_uComponentCount) ||
            !_rWriter.WriteBool(roParam.m_bIsString) ||
            !_rWriter.WriteString(roParam.m_sStringValue))
        {
          SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
          return false;
        }
      }

      if (!_rWriter.WriteBool(roMod.m_bHasCutoutConfig))
      {
        SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
        return false;
      }
      if (roMod.m_bHasCutoutConfig)
      {
        const psy::SPsyCutoutPolygon& roCut = roMod.m_oCutout;
        if (!_rWriter.WriteU32(roCut.m_uVertexCount) ||
            !_rWriter.WriteF32(roCut.m_fArea) ||
            !_rWriter.WriteU8(roCut.m_bIsCustomCutout) ||
            !_rWriter.WriteU8(roCut.m_bAutoCutout) ||
            !_rWriter.WriteU8(roCut.m_uAlphaThreshold) ||
            !_rWriter.WriteU8(roCut.m_uMaxVertices) ||
            !_rWriter.WriteF32(roCut.m_fMinAreaSavings))
        {
          SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
          return false;
        }
        for (uint32_t uV = 0u; uV < psy::kPsyMaxCutoutVertices; ++uV)
        {
          if (!_rWriter.WriteVec2(roCut.m_av2Vertices[uV]))
          {
            SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
            return false;
          }
        }
      }
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  return true;
}

bool CPsyBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    psy::CParticleSystemAsset& _rOutPsyAsset,
    std::string* _pOutError) const
{
  (void)_roHeader;

  psy::CParticleSystemAsset oTemp{};
  oTemp.Reset();

  // Chunk 1: META
  {
    CBinaryReader oMetaReader{};
    if (!_rReader.OpenChunkReader(kChunkPsyMeta, oMetaReader))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Missing META chunk.");
      return false;
    }

    uint32_t uSchemaVersion = 0u;
    uint32_t uContentVersion = 1u;
    std::string sName{};
    psy::SParticleSystemConfig oCfg{};
    uint8_t uSimSpace = 0u;
    uint8_t uStopPolicy = 0u;
    uint8_t uTimeMode = 0u;
    uint8_t uBoundsMode = 0u;
    uint8_t uCullPolicy = 0u;

    if (!oMetaReader.ReadU32(uSchemaVersion) ||
        !oMetaReader.ReadU32(uContentVersion) ||
        !oMetaReader.ReadString(sName) ||
        !oMetaReader.ReadF32(oCfg.m_fDuration) ||
        !oMetaReader.ReadBool(oCfg.m_bLoop) ||
        !oMetaReader.ReadU8(uSimSpace) ||
        !oMetaReader.ReadU8(uStopPolicy) ||
        !oMetaReader.ReadU8(uTimeMode) ||
        !oMetaReader.ReadBool(oCfg.m_oClockConfig.m_bUseFixedStep) ||
        !oMetaReader.ReadF32(oCfg.m_oClockConfig.m_fFixedDeltaTime) ||
        !oMetaReader.ReadF32(oCfg.m_oClockConfig.m_fMaxDeltaTime) ||
        !oMetaReader.ReadU32(oCfg.m_oClockConfig.m_uMaxFixedSteps) ||
        !oMetaReader.ReadF32(oCfg.m_oClockConfig.m_fWarmupTime) ||
        !oMetaReader.ReadF32(oCfg.m_oClockConfig.m_fWarmupStepDeltaTime) ||
        !oMetaReader.ReadU32(oCfg.m_oClockConfig.m_uMaxWarmupSteps) ||
        !oMetaReader.ReadU64(oCfg.m_uBaseSeed) ||
        !oMetaReader.ReadBool(oCfg.m_bDeterministicSeed) ||
        !oMetaReader.ReadU8(uBoundsMode) ||
        !oMetaReader.ReadAABB(oCfg.m_oFixedLocalBounds) ||
        !oMetaReader.ReadF32(oCfg.m_fDynamicBoundsPadding) ||
        !oMetaReader.ReadU8(uCullPolicy) ||
        !oMetaReader.ReadU32(oCfg.m_uMaxSubEmitterDepth))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read META chunk.");
      return false;
    }

    if (uSimSpace > static_cast<uint8_t>(psy::ESimulationSpace::World) ||
        uStopPolicy > static_cast<uint8_t>(psy::EStopPolicy::Kill) ||
        uTimeMode > static_cast<uint8_t>(psy::ETimeMode::Unscaled) ||
        uBoundsMode > static_cast<uint8_t>(psy::EBoundsMode::Fixed) ||
        uCullPolicy > static_cast<uint8_t>(psy::ECullPolicy::AlwaysSimulateAndRender))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid config enum value.");
      return false;
    }

    oCfg.m_eSimulationSpace = static_cast<psy::ESimulationSpace>(uSimSpace);
    oCfg.m_eStopPolicy = static_cast<psy::EStopPolicy>(uStopPolicy);
    oCfg.m_oClockConfig.m_eTimeMode = static_cast<psy::ETimeMode>(uTimeMode);
    oCfg.m_eBoundsMode = static_cast<psy::EBoundsMode>(uBoundsMode);
    oCfg.m_eCullPolicy = static_cast<psy::ECullPolicy>(uCullPolicy);

    oTemp.SetSchemaVersion(uSchemaVersion);
    oTemp.SetContentVersion(uContentVersion);
    oTemp.SetName(sName);
    oTemp.SetConfig(oCfg);
  }

  // Chunk 2: CHAN
  {
    CBinaryReader oChanReader{};
    if (!_rReader.OpenChunkReader(kChunkPsyChannels, oChanReader))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Missing CHAN chunk.");
      return false;
    }

    uint32_t uCustomCount = 0u;
    if (!oChanReader.ReadU32(uCustomCount) || uCustomCount > kMaxBinaryChannels)
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid custom channel count.");
      return false;
    }

    psy::CChannelRegistry& rReg = oTemp.GetMutableChannelRegistry();
    rReg.ResetToBuiltIns();
    for (uint32_t uIdx = 0u; uIdx < uCustomCount; ++uIdx)
    {
      std::string sChName{};
      uint8_t uScalarType = 0u;
      uint32_t uDefaultBits = 0u;
      if (!oChanReader.ReadString(sChName, psy::kMaxChannelNameCapacity) ||
          !oChanReader.ReadU8(uScalarType) ||
          !oChanReader.ReadU32(uDefaultBits))
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read custom channel.");
        return false;
      }

      if (uScalarType > static_cast<uint8_t>(psy::EChannelScalarType::Int32))
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid channel scalar type.");
        return false;
      }

      const psy::ChannelId uChId = rReg.RegisterChannel(
          sChName,
          static_cast<psy::EChannelScalarType>(uScalarType),
          psy::SChannelDefaultValue{uDefaultBits});
      if (uChId == psy::kInvalidChannelId)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to register custom channel.");
        return false;
      }
    }
  }

  // Chunk 3: CLUT
  {
    CBinaryReader oClutReader{};
    if (!_rReader.OpenChunkReader(kChunkPsyCurveLuts, oClutReader))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Missing CLUT chunk.");
      return false;
    }

    uint32_t uCurveCount = 0u;
    if (!oClutReader.ReadU32(uCurveCount) || uCurveCount > kMaxBinaryLuts)
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid curve LUT count.");
      return false;
    }

    for (uint32_t uIdx = 0u; uIdx < uCurveCount; ++uIdx)
    {
      std::string sLutName{};
      uint32_t uSampleCount = 0u;
      if (!oClutReader.ReadString(sLutName) ||
          !oClutReader.ReadU32(uSampleCount) ||
          uSampleCount < psy::kPsyLutMinSampleCount ||
          uSampleCount > psy::kPsyLutMaxSampleCount)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid curve LUT header.");
        return false;
      }

      SCurveLutRawLayout oRaw{};
      oRaw.m_uSampleCount = uSampleCount;
      if (!oClutReader.ReadPodArray(oRaw.m_afSamples, uSampleCount, 4u))
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read curve LUT samples.");
        return false;
      }

      for (uint32_t uS = 0u; uS < uSampleCount; ++uS)
      {
        if (!IsFiniteFloat(oRaw.m_afSamples[uS]))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Non-finite curve LUT sample.");
          return false;
        }
      }

      psy::CCurveLut oLut{};
      std::memcpy(&oLut, &oRaw, sizeof(oLut));
      if (oTemp.AddCurveLut(sLutName, oLut) == psy::CParticleSystemAsset::kInvalidLutIndex)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to add curve LUT.");
        return false;
      }
    }
  }

  // Chunk 4: GLUT
  {
    CBinaryReader oGlutReader{};
    if (!_rReader.OpenChunkReader(kChunkPsyGradLuts, oGlutReader))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Missing GLUT chunk.");
      return false;
    }

    uint32_t uGradCount = 0u;
    if (!oGlutReader.ReadU32(uGradCount) || uGradCount > kMaxBinaryLuts)
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid gradient LUT count.");
      return false;
    }

    for (uint32_t uIdx = 0u; uIdx < uGradCount; ++uIdx)
    {
      std::string sLutName{};
      uint32_t uSampleCount = 0u;
      if (!oGlutReader.ReadString(sLutName) ||
          !oGlutReader.ReadU32(uSampleCount) ||
          uSampleCount < psy::kPsyLutMinSampleCount ||
          uSampleCount > psy::kPsyLutMaxSampleCount)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid gradient LUT header.");
        return false;
      }

      SColorGradientLutRawLayout oRaw{};
      oRaw.m_uSampleCount = uSampleCount;
      for (uint32_t uS = 0u; uS < uSampleCount; ++uS)
      {
        if (!oGlutReader.ReadVec4(oRaw.m_av4Samples[uS]) || !IsFiniteVec4(oRaw.m_av4Samples[uS]))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid gradient LUT sample.");
          return false;
        }
      }

      psy::CColorGradientLut oLut{};
      std::memcpy(&oLut, &oRaw, sizeof(oLut));
      if (oTemp.AddColorGradientLut(sLutName, oLut) == psy::CParticleSystemAsset::kInvalidLutIndex)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to add gradient LUT.");
        return false;
      }
    }
  }

  // Chunk 5: EXPR
  {
    CBinaryReader oExprReader{};
    if (!_rReader.OpenChunkReader(kChunkPsyExpressions, oExprReader))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Missing EXPR chunk.");
      return false;
    }

    uint32_t uExprCount = 0u;
    if (!oExprReader.ReadU32(uExprCount) || uExprCount > kMaxBinaryExpressions)
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid expression count.");
      return false;
    }

    for (uint32_t uIdx = 0u; uIdx < uExprCount; ++uIdx)
    {
      psy::SPsyExpressionRecord oRec{};
      uint8_t uStage = 0u;
      uint32_t uBytecodeSize = 0u;
      if (!oExprReader.ReadString(oRec.m_sName) ||
          !oExprReader.ReadString(oRec.m_sSource) ||
          !oExprReader.ReadString(oRec.m_sTargetChannel) ||
          !oExprReader.ReadU16(oRec.m_uSetIndex) ||
          !oExprReader.ReadU16(oRec.m_uModuleIndex) ||
          !oExprReader.ReadU8(uStage) ||
          !oExprReader.ReadBool(oRec.m_bCompiled) ||
          !oExprReader.ReadU32(uBytecodeSize) ||
          uBytecodeSize > kMaxBinaryExpressionBytecodeBytes)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read expression record.");
        return false;
      }

      if (uStage > static_cast<uint8_t>(psy::EPsyModuleStage::Render))
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid expression stage.");
        return false;
      }
      oRec.m_eStage = static_cast<psy::EPsyModuleStage>(uStage);

      if (uBytecodeSize > 0u)
      {
        oRec.m_vctBytecode.resize(uBytecodeSize);
        if (!oExprReader.ReadBytes(oRec.m_vctBytecode.data(), uBytecodeSize))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read expression bytecode.");
          return false;
        }
      }

      if (oRec.m_bCompiled)
      {
        psy::SExpressionProgram oValidatedProg{};
        if (oRec.m_vctBytecode.empty() ||
            !psy::DeserializeExpressionProgram(
                oRec.m_vctBytecode.data(),
                oRec.m_vctBytecode.size(),
                oValidatedProg))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Corrupt expression bytecode.");
          return false;
        }
      }

      oTemp.AddExpression(std::move(oRec));
    }
  }

  // Chunk 6: SETS
  {
    CBinaryReader oSetsReader{};
    if (!_rReader.OpenChunkReader(kChunkPsySets, oSetsReader))
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Missing SETS chunk.");
      return false;
    }

    uint32_t uSetCount = 0u;
    if (!oSetsReader.ReadU32(uSetCount) || uSetCount > psy::kMaxParticleSetsPerSystem)
    {
      SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid particle set count.");
      return false;
    }

    for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
    {
      psy::SParticleSetAssetDesc oSet{};
      uint8_t uCompaction = 0u;
      uint8_t uOverflow = 0u;
      uint8_t uEventOverflow = 0u;
      uint8_t uSetSimSpace = 0u;
      uint8_t uSetStopPolicy = 0u;
      uint8_t uSetBoundsMode = 0u;
      uint8_t uTriggerEvent = 0u;

      if (!oSetsReader.ReadString(oSet.m_sName) ||
          !oSetsReader.ReadU32(oSet.m_uMaxParticles) ||
          !oSetsReader.ReadU32(oSet.m_uEventBufferCapacity) ||
          !oSetsReader.ReadU8(uCompaction) ||
          !oSetsReader.ReadU8(uOverflow) ||
          !oSetsReader.ReadU8(uEventOverflow) ||
          !oSetsReader.ReadF32(oSet.m_fDuration) ||
          !oSetsReader.ReadF32(oSet.m_fStartDelay) ||
          !oSetsReader.ReadBool(oSet.m_bLoop) ||
          !oSetsReader.ReadBool(oSet.m_bOverrideSimulationSpace) ||
          !oSetsReader.ReadU8(uSetSimSpace) ||
          !oSetsReader.ReadU8(uSetStopPolicy) ||
          !oSetsReader.ReadU8(uSetBoundsMode) ||
          !oSetsReader.ReadAABB(oSet.m_oFixedLocalBounds) ||
          !oSetsReader.ReadF32(oSet.m_fBoundsPadding) ||
          !oSetsReader.ReadBool(oSet.m_bEmitBirthEvents) ||
          !oSetsReader.ReadBool(oSet.m_bEmitDeathEvents) ||
          !oSetsReader.ReadBool(oSet.m_bEmitLocationEvents) ||
          !oSetsReader.ReadF32(oSet.m_fLocationEventInterval) ||
          !oSetsReader.ReadU32(oSet.m_uMaxLocationEventsPerStep) ||
          !oSetsReader.ReadF32(oSet.m_fConstantSpawnRate) ||
          !oSetsReader.ReadU32(oSet.m_uInitialBurstCount) ||
          !oSetsReader.ReadU16(oSet.m_uEventSourceSetIndex) ||
          !oSetsReader.ReadU16(oSet.m_uSpawnPerReadEvent) ||
          !oSetsReader.ReadU8(uTriggerEvent) ||
          !oSetsReader.ReadU32(oSet.m_uSimChunkSize) ||
          !oSetsReader.ReadU64(oSet.m_uStreamSalt))
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read set header.");
        return false;
      }

      if (uCompaction > static_cast<uint8_t>(psy::ECompactionMode::RingBufferFIFO) ||
          uOverflow > static_cast<uint8_t>(psy::EOverflowPolicy::RecycleOldest) ||
          uEventOverflow > static_cast<uint8_t>(psy::EEventOverflowPolicy::OverwriteOldest) ||
          uSetSimSpace > static_cast<uint8_t>(psy::ESimulationSpace::World) ||
          uSetStopPolicy > static_cast<uint8_t>(psy::EStopPolicy::Kill) ||
          uSetBoundsMode > static_cast<uint8_t>(psy::EBoundsMode::Fixed) ||
          uTriggerEvent > static_cast<uint8_t>(psy::EParticleEventType::Custom))
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid set enum value.");
        return false;
      }

      oSet.m_eCompactionMode = static_cast<psy::ECompactionMode>(uCompaction);
      oSet.m_eOverflowPolicy = static_cast<psy::EOverflowPolicy>(uOverflow);
      oSet.m_eEventOverflowPolicy = static_cast<psy::EEventOverflowPolicy>(uEventOverflow);
      oSet.m_eSimulationSpace = static_cast<psy::ESimulationSpace>(uSetSimSpace);
      oSet.m_eStopPolicy = static_cast<psy::EStopPolicy>(uSetStopPolicy);
      oSet.m_eBoundsMode = static_cast<psy::EBoundsMode>(uSetBoundsMode);
      oSet.m_eTriggerEventType = static_cast<psy::EParticleEventType>(uTriggerEvent);

      uint32_t uChannelCount = 0u;
      if (!oSetsReader.ReadU32(uChannelCount) || uChannelCount > psy::kMaxActiveChannelsPerStore)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid set channel count.");
        return false;
      }
      for (uint32_t uCh = 0u; uCh < uChannelCount; ++uCh)
      {
        psy::ChannelId uChId = psy::kInvalidChannelId;
        if (!oSetsReader.ReadU16(uChId) || !oSet.AddChannel(uChId))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read set channel.");
          return false;
        }
      }

      uint32_t uHandlerCount = 0u;
      if (!oSetsReader.ReadU32(uHandlerCount) || uHandlerCount > kMaxBinaryEventHandlersPerSet)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid event handler count.");
        return false;
      }
      oSet.m_vctEventHandlers.reserve(uHandlerCount);
      for (uint32_t uH = 0u; uH < uHandlerCount; ++uH)
      {
        psy::SPsyEventHandlerAuthoringDesc oEh{};
        uint8_t uEvType = 0u;
        if (!oSetsReader.ReadString(oEh.m_sSourceSetName) ||
            !oSetsReader.ReadU16(oEh.m_uSourceSetIndex) ||
            !oSetsReader.ReadU8(uEvType) ||
            !oSetsReader.ReadU8(oEh.m_uCustomEventId) ||
            !oSetsReader.ReadBool(oEh.m_bMatchAnyCustomId) ||
            !oSetsReader.ReadU32(oEh.m_uSpawnCountMin) ||
            !oSetsReader.ReadU32(oEh.m_uSpawnCountMax) ||
            !oSetsReader.ReadF32(oEh.m_fSpawnProbability) ||
            !oSetsReader.ReadBool(oEh.m_bInheritPosition) ||
            !oSetsReader.ReadF32(oEh.m_fInheritVelocityFactor) ||
            !oSetsReader.ReadBool(oEh.m_bInheritColor) ||
            !oSetsReader.ReadBool(oEh.m_bInheritRibbonId) ||
            !oSetsReader.ReadBool(oEh.m_bAlignVelocityToNormal) ||
            !oSetsReader.ReadF32(oEh.m_fNormalSpeed) ||
            !oSetsReader.ReadVec3(oEh.m_v3PositionOffset) ||
            !oSetsReader.ReadU32(oEh.m_uMaxEventsPerStep) ||
            !oSetsReader.ReadU32(oEh.m_uMaxSpawnsPerStep))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read event handler.");
          return false;
        }
        if (uEvType > static_cast<uint8_t>(psy::EParticleEventType::Custom))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid event handler type.");
          return false;
        }
        oEh.m_eEventType = static_cast<psy::EParticleEventType>(uEvType);
        oSet.m_vctEventHandlers.push_back(std::move(oEh));
      }

      uint32_t uModCount = 0u;
      if (!oSetsReader.ReadU32(uModCount) || uModCount > kMaxBinaryModulesPerSet)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid module count.");
        return false;
      }
      oSet.m_vctDeclarativeModules.reserve(uModCount);
      for (uint32_t uM = 0u; uM < uModCount; ++uM)
      {
        psy::SPsyModuleDesc oMod{};
        uint8_t uModStage = 0u;
        if (!oSetsReader.ReadU8(uModStage) ||
            !oSetsReader.ReadString(oMod.m_sType) ||
            !oSetsReader.ReadString(oMod.m_sTargetChannel) ||
            !oSetsReader.ReadString(oMod.m_sLutName) ||
            !oSetsReader.ReadString(oMod.m_sExpression))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read declarative module.");
          return false;
        }
        if (uModStage > static_cast<uint8_t>(psy::EPsyModuleStage::Render))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid module stage.");
          return false;
        }
        oMod.m_eStage = static_cast<psy::EPsyModuleStage>(uModStage);

        uint32_t uParamCount = 0u;
        if (!oSetsReader.ReadU32(uParamCount) || uParamCount > kMaxBinaryParamsPerModule)
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid module param count.");
          return false;
        }
        oMod.m_vctParams.reserve(uParamCount);
        for (uint32_t uP = 0u; uP < uParamCount; ++uP)
        {
          psy::SPsyModuleParam oParam{};
          if (!oSetsReader.ReadString(oParam.m_sName) ||
              !oSetsReader.ReadVec4(oParam.m_v4Value) ||
              !oSetsReader.ReadF32(oParam.m_afExtraValues[0u]) ||
              !oSetsReader.ReadF32(oParam.m_afExtraValues[1u]) ||
              !oSetsReader.ReadF32(oParam.m_afExtraValues[2u]) ||
              !oSetsReader.ReadF32(oParam.m_afExtraValues[3u]) ||
              !oSetsReader.ReadU8(oParam.m_uComponentCount) ||
              !oSetsReader.ReadBool(oParam.m_bIsString) ||
              !oSetsReader.ReadString(oParam.m_sStringValue))
          {
            SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read module param.");
            return false;
          }
          oMod.m_vctParams.push_back(std::move(oParam));
        }

        if (!oSetsReader.ReadBool(oMod.m_bHasCutoutConfig))
        {
          SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read cutout flag.");
          return false;
        }
        if (oMod.m_bHasCutoutConfig)
        {
          psy::SPsyCutoutPolygon& rCut = oMod.m_oCutout;
          if (!oSetsReader.ReadU32(rCut.m_uVertexCount) ||
              !oSetsReader.ReadF32(rCut.m_fArea) ||
              !oSetsReader.ReadU8(rCut.m_bIsCustomCutout) ||
              !oSetsReader.ReadU8(rCut.m_bAutoCutout) ||
              !oSetsReader.ReadU8(rCut.m_uAlphaThreshold) ||
              !oSetsReader.ReadU8(rCut.m_uMaxVertices) ||
              !oSetsReader.ReadF32(rCut.m_fMinAreaSavings))
          {
            SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to read cutout polygon.");
            return false;
          }
          for (uint32_t uV = 0u; uV < psy::kPsyMaxCutoutVertices; ++uV)
          {
            if (!oSetsReader.ReadVec2(rCut.m_av2Vertices[uV]) ||
                !IsFiniteVec2(rCut.m_av2Vertices[uV]))
            {
              SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid cutout vertex.");
              return false;
            }
          }
          if (rCut.m_uVertexCount < psy::kPsyMinCutoutVertices ||
              rCut.m_uVertexCount > psy::kPsyMaxCutoutVertices)
          {
            SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Invalid cutout vertex count.");
            return false;
          }
        }

        oSet.m_vctDeclarativeModules.push_back(std::move(oMod));
      }

      if (oTemp.AddSet(std::move(oSet)) == psy::kInvalidSetIndex)
      {
        SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Failed to append particle set.");
        return false;
      }
    }
  }

  // Reconstruct compiled module payloads, VM expression bindings, and sub-emitter handlers
  // in m_vctCompiledPayloads without any JSON parser or text expression compiler.
  if (!psy::BindDeclarativeModules(oTemp))
  {
    SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: BindDeclarativeModules() failed.");
    return false;
  }

  if (!oTemp.Validate())
  {
    SetError(_pOutError, "CPsyBinaryCodec::DecodePayload: Decoded CParticleSystemAsset failed Validate().");
    return false;
  }

  _rOutPsyAsset = std::move(oTemp);
  return true;
}

CPsyBinaryLoader::CPsyBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pCodecRegistry(_pCodecRegistry)
{
}

bool CPsyBinaryLoader::Load(
    const AssetLoadContext& _roContext,
    psy::CParticleSystemAsset& _rOutPsyAsset)
{
  CAlignedByteBuffer oBuffer{};
  std::string sError{};
  if (!ReadAssetContextAlignedBytes(
          _roContext,
          oBuffer,
          kSimdBinaryPayloadAlignment,
          &sError))
  {
    return false;
  }

  return DecodeWithRegistryOrFallback<psy::CParticleSystemAsset, CPsyBinaryCodec>(
      m_pCodecRegistry,
      oBuffer,
      kBinaryTypePsy,
      _rOutPsyAsset,
      &sError);
}

void CPsyBinaryLoader::OnBeforeHotSwap(
    psy::CParticleSystemAsset& _rOldAsset,
    psy::CParticleSystemAsset& _rNewAsset) noexcept
{
  _rNewAsset.SetContentVersion(_rOldAsset.GetContentVersion());
  _rNewAsset.BumpContentVersion();
}

void CPsyBinaryLoader::Unload(psy::CParticleSystemAsset& _rPsyAsset) noexcept
{
  _rPsyAsset.Reset();
}

// ============================================================================
// 3. .prefabb — CPrefabBinaryCodec & CPrefabBinaryLoader
// ============================================================================

CPrefabBinaryCodec::CPrefabBinaryCodec()
    : TBinaryAssetCodec<scene::CPrefabAsset>(SBinaryCodecDesc{
          kBinaryTypePrefab,
          kInvalidAssetTypeId,
          1u,
          kPrefabBinarySchemaVersion,
          kDefaultBinaryPayloadAlignment,
          EPlatformTag::Generic,
          2u,
          0u,
          "PrefabAsset",
          std::string(kExtPrefabBin)})
{
}

bool CPrefabBinaryCodec::EncodePayload(
    const scene::CPrefabAsset& _roPrefab,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (!_roPrefab.Validate(_pOutError))
  {
    return false;
  }

  if (!_rWriter.BeginChunk(kChunkPrefabMeta, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  if (!_rWriter.WriteU32(_roPrefab.m_uSchemaVersion) ||
      !_rWriter.WriteString(_roPrefab.m_sPrefabName) ||
      !_rWriter.WriteU32(_roPrefab.NodeCount()) ||
      !_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  if (!_rWriter.BeginChunk(kChunkPrefabNodes, kDefaultBinaryPayloadAlignment, 1u))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (const scene::SPrefabNode& roNode : _roPrefab.m_vctNodes)
  {
    if (!WritePrefabNode(_rWriter, roNode))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  return true;
}

bool CPrefabBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    scene::CPrefabAsset& _rOutPrefab,
    std::string* _pOutError) const
{
  (void)_roHeader;

  CBinaryReader oMetaReader{};
  if (!_rReader.OpenChunkReader(kChunkPrefabMeta, oMetaReader))
  {
    SetError(_pOutError, "CPrefabBinaryCodec::DecodePayload: Missing META chunk.");
    return false;
  }

  scene::CPrefabAsset oTemp{};
  oTemp.Clear();

  uint32_t uNodeCount = 0u;
  if (!oMetaReader.ReadU32(oTemp.m_uSchemaVersion) ||
      !oMetaReader.ReadString(oTemp.m_sPrefabName) ||
      !oMetaReader.ReadU32(uNodeCount) ||
      uNodeCount > kMaxBinaryNodes)
  {
    SetError(_pOutError, "CPrefabBinaryCodec::DecodePayload: Invalid META chunk.");
    return false;
  }

  CBinaryReader oNodesReader{};
  if (!_rReader.OpenChunkReader(kChunkPrefabNodes, oNodesReader))
  {
    SetError(_pOutError, "CPrefabBinaryCodec::DecodePayload: Missing NODE chunk.");
    return false;
  }

  oTemp.m_vctNodes.reserve(uNodeCount);
  for (uint32_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    scene::SPrefabNode oNode{};
    if (!ReadPrefabNode(oNodesReader, oNode))
    {
      SetError(_pOutError, "CPrefabBinaryCodec::DecodePayload: Failed to read prefab node.");
      return false;
    }
    oTemp.m_vctNodes.push_back(std::move(oNode));
  }

  if (!oTemp.Validate(_pOutError))
  {
    return false;
  }

  _rOutPrefab = std::move(oTemp);
  return true;
}

CPrefabBinaryLoader::CPrefabBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pCodecRegistry(_pCodecRegistry)
{
}

bool CPrefabBinaryLoader::Load(
    const AssetLoadContext& _roContext,
    scene::CPrefabAsset& _rOutPrefab)
{
  CAlignedByteBuffer oBuffer{};
  std::string sError{};
  if (!ReadAssetContextAlignedBytes(
          _roContext,
          oBuffer,
          kDefaultBinaryPayloadAlignment,
          &sError))
  {
    return false;
  }

  return DecodeWithRegistryOrFallback<scene::CPrefabAsset, CPrefabBinaryCodec>(
      m_pCodecRegistry,
      oBuffer,
      kBinaryTypePrefab,
      _rOutPrefab,
      &sError);
}

bool CPrefabBinaryLoader::FinalizeUpload(
    const AssetLoadContext& _roContext,
    scene::CPrefabAsset& _rPrefab)
{
  if (_roContext.m_pAssetManager != nullptr)
  {
    (void)_rPrefab.ResolveAssetHandles(*_roContext.m_pAssetManager, true, false, nullptr);
  }
  return true;
}

void CPrefabBinaryLoader::Unload(scene::CPrefabAsset& _rPrefab) noexcept
{
  _rPrefab.Clear();
}

// ============================================================================
// 4. .sceneb — CSceneBinaryCodec, CSceneBinarySerializer & CSceneBinaryLoaderHook
// ============================================================================

CSceneBinaryCodec::CSceneBinaryCodec()
    : TBinaryAssetCodec<SSceneBinaryPayload>(SBinaryCodecDesc{
          kBinaryTypeScene,
          kInvalidAssetTypeId,
          1u,
          kSceneBinarySchemaVersion,
          kDefaultBinaryPayloadAlignment,
          EPlatformTag::Generic,
          3u,
          0u,
          "SceneBinaryPayload",
          std::string(kExtSceneBin)})
{
}

bool CSceneBinaryCodec::EncodePayload(
    const SSceneBinaryPayload& _roScenePayload,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  const uint32_t uNodeCount = static_cast<uint32_t>(_roScenePayload.m_vctEntityNodes.size());
  for (uint32_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const int32_t iParent = _roScenePayload.m_vctEntityNodes[uIdx].m_iParentNodeIndex;
    if (iParent != scene::kInvalidPrefabNodeIndex &&
        (iParent < 0 || static_cast<uint32_t>(iParent) >= uIdx))
    {
      SetError(_pOutError, "CSceneBinaryCodec::EncodePayload: Non-topological parent index.");
      return false;
    }
  }

  // Chunk 1: META
  if (!_rWriter.BeginChunk(kChunkSceneMeta, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(_roScenePayload.m_uSchemaVersion) ||
      !_rWriter.WriteString(_roScenePayload.m_sSceneName) ||
      !_rWriter.WriteU32(uNodeCount) ||
      !_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  // Chunk 2: ASTS (deduplicated deterministic asset reference table)
  struct SSceneAssetRef
  {
    AssetID m_uAssetId = kInvalidAssetID;
    std::string m_sPath{};
  };
  std::vector<SSceneAssetRef> vctAssetRefs{};
  std::unordered_map<AssetID, size_t> dctSeenAssets{};

  auto fnRegisterRef = [&](AssetID _uId, const std::string& _rsPath)
  {
    if (_uId == kInvalidAssetID && _rsPath.empty())
    {
      return;
    }
    const AssetID uEffectiveId = (_uId != kInvalidAssetID) ? _uId : HashAssetPath(_rsPath);
    if (uEffectiveId == kInvalidAssetID)
    {
      return;
    }
    const auto it = dctSeenAssets.find(uEffectiveId);
    if (it == dctSeenAssets.end())
    {
      dctSeenAssets.emplace(uEffectiveId, vctAssetRefs.size());
      vctAssetRefs.push_back(SSceneAssetRef{uEffectiveId, _rsPath});
    }
    else if (vctAssetRefs[it->second].m_sPath.empty() && !_rsPath.empty())
    {
      vctAssetRefs[it->second].m_sPath = _rsPath;
    }
  };

  for (const scene::SPrefabNode& roNode : _roScenePayload.m_vctEntityNodes)
  {
    fnRegisterRef(roNode.m_uMeshAssetId, roNode.m_sMeshPath);
    fnRegisterRef(roNode.m_uMaterialAssetId, roNode.m_sMaterialPath);
    fnRegisterRef(roNode.m_uSkeletonAssetId, roNode.m_sSkeletonPath);
    fnRegisterRef(roNode.m_uAnimationClipAssetId, roNode.m_sAnimationClipPath);
    fnRegisterRef(roNode.m_uPsyAssetId, roNode.m_sPsyPath);
    if (roNode.HasComponent(scene::EPrefabComponentMask::AudioSource))
    {
      fnRegisterRef(roNode.m_oAudioSource.m_uClipAssetId, roNode.m_sAudioClipPath);
    }
  }

  std::sort(
      vctAssetRefs.begin(),
      vctAssetRefs.end(),
      [](const SSceneAssetRef& _roA, const SSceneAssetRef& _roB)
      {
        if (_roA.m_uAssetId != _roB.m_uAssetId)
        {
          return _roA.m_uAssetId < _roB.m_uAssetId;
        }
        return _roA.m_sPath < _roB.m_sPath;
      });

  if (!_rWriter.BeginChunk(kChunkSceneAssets, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(static_cast<uint32_t>(vctAssetRefs.size())))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (const SSceneAssetRef& roRef : vctAssetRefs)
  {
    if (!_rWriter.WriteU64(roRef.m_uAssetId) || !_rWriter.WriteString(roRef.m_sPath))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  // Chunk 3: ENTS
  if (!_rWriter.BeginChunk(kChunkSceneEntities, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(uNodeCount))
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  for (const scene::SPrefabNode& roNode : _roScenePayload.m_vctEntityNodes)
  {
    if (!WritePrefabNode(_rWriter, roNode))
    {
      SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
      return false;
    }
  }

  if (!_rWriter.EndChunk())
  {
    SetError(_pOutError, BinaryErrorToString(_rWriter.GetError()));
    return false;
  }

  return true;
}

bool CSceneBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    SSceneBinaryPayload& _rOutScenePayload,
    std::string* _pOutError) const
{
  (void)_roHeader;

  CBinaryReader oMetaReader{};
  if (!_rReader.OpenChunkReader(kChunkSceneMeta, oMetaReader))
  {
    SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Missing META chunk.");
    return false;
  }

  SSceneBinaryPayload oTemp{};
  uint32_t uMetaNodeCount = 0u;
  if (!oMetaReader.ReadU32(oTemp.m_uSchemaVersion) ||
      !oMetaReader.ReadString(oTemp.m_sSceneName) ||
      !oMetaReader.ReadU32(uMetaNodeCount) ||
      uMetaNodeCount > kMaxBinaryNodes)
  {
    SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Invalid META chunk.");
    return false;
  }

  // Optional ASTS asset manifest table (fill missing paths on nodes if present)
  std::unordered_map<AssetID, std::string> dctAssetPaths{};
  CBinaryReader oAssetsReader{};
  if (_rReader.OpenChunkReader(kChunkSceneAssets, oAssetsReader))
  {
    uint32_t uAssetCount = 0u;
    if (!oAssetsReader.ReadU32(uAssetCount) || uAssetCount > kMaxBinaryNodes)
    {
      SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Invalid ASTS chunk.");
      return false;
    }
    dctAssetPaths.reserve(uAssetCount);
    for (uint32_t uIdx = 0u; uIdx < uAssetCount; ++uIdx)
    {
      AssetID uId = kInvalidAssetID;
      std::string sPath{};
      if (!oAssetsReader.ReadU64(uId) || !oAssetsReader.ReadString(sPath))
      {
        SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Failed to read ASTS entry.");
        return false;
      }
      if (uId != kInvalidAssetID && !sPath.empty())
      {
        dctAssetPaths[uId] = std::move(sPath);
      }
    }
  }

  CBinaryReader oEntsReader{};
  if (!_rReader.OpenChunkReader(kChunkSceneEntities, oEntsReader))
  {
    SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Missing ENTS chunk.");
    return false;
  }

  uint32_t uEntCount = 0u;
  if (!oEntsReader.ReadU32(uEntCount) || uEntCount != uMetaNodeCount)
  {
    SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Entity count mismatch.");
    return false;
  }

  oTemp.m_vctEntityNodes.reserve(uEntCount);
  for (uint32_t uIdx = 0u; uIdx < uEntCount; ++uIdx)
  {
    scene::SPrefabNode oNode{};
    if (!ReadPrefabNode(oEntsReader, oNode))
    {
      SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Failed to read scene entity node.");
      return false;
    }

    if (oNode.m_iParentNodeIndex != scene::kInvalidPrefabNodeIndex &&
        (oNode.m_iParentNodeIndex < 0 || static_cast<uint32_t>(oNode.m_iParentNodeIndex) >= uIdx))
    {
      SetError(_pOutError, "CSceneBinaryCodec::DecodePayload: Non-topological parent index.");
      return false;
    }

    auto fnBackfillPath = [&](AssetID _uId, std::string& _rsPath)
    {
      if (_rsPath.empty() && _uId != kInvalidAssetID)
      {
        const auto it = dctAssetPaths.find(_uId);
        if (it != dctAssetPaths.end())
        {
          _rsPath = it->second;
        }
      }
    };

    fnBackfillPath(oNode.m_uMeshAssetId, oNode.m_sMeshPath);
    fnBackfillPath(oNode.m_uMaterialAssetId, oNode.m_sMaterialPath);
    fnBackfillPath(oNode.m_uSkeletonAssetId, oNode.m_sSkeletonPath);
    fnBackfillPath(oNode.m_uAnimationClipAssetId, oNode.m_sAnimationClipPath);
    fnBackfillPath(oNode.m_uPsyAssetId, oNode.m_sPsyPath);
    if (oNode.HasComponent(scene::EPrefabComponentMask::AudioSource))
    {
      fnBackfillPath(oNode.m_oAudioSource.m_uClipAssetId, oNode.m_sAudioClipPath);
    }

    oTemp.m_vctEntityNodes.push_back(std::move(oNode));
  }

  _rOutScenePayload = std::move(oTemp);
  return true;
}

bool CSceneBinarySerializer::CaptureRegistryToPayload(
    const ecs::CRegistry& _roRegistry,
    SSceneBinaryPayload& _rOutPayload,
    const scene::SSceneSerializeOptions& _roOptions,
    std::string* _pOutError)
{
  (void)_pOutError;

  _rOutPayload = SSceneBinaryPayload{};
  _rOutPayload.m_uSchemaVersion = kSceneBinarySchemaVersion;
  _rOutPayload.m_sSceneName.assign(_roOptions.m_sSceneName.begin(), _roOptions.m_sSceneName.end());

  std::vector<ecs::Entity> vctAlive{};
  _roRegistry.GetAliveEntities(vctAlive);
  if (vctAlive.empty())
  {
    return true;
  }

  // Build deterministic topological order (roots first, parents before children, cycle-safe).
  std::unordered_map<uint32_t, bool> dctAliveSet{};
  dctAliveSet.reserve(vctAlive.size());
  for (ecs::Entity hEnt : vctAlive)
  {
    dctAliveSet.emplace(hEnt.Raw(), true);
  }

  std::unordered_map<uint32_t, uint8_t> dctVisitState{}; // 0 = unvisited, 1 = visiting, 2 = done
  dctVisitState.reserve(vctAlive.size());
  std::vector<ecs::Entity> vctOrdered{};
  vctOrdered.reserve(vctAlive.size());

  auto fnVisit = [&](auto&& _rfSelf, ecs::Entity _hEntity) -> void
  {
    const uint32_t uRaw = _hEntity.Raw();
    const uint8_t uState = dctVisitState[uRaw];
    if (uState != 0u)
    {
      return;
    }
    dctVisitState[uRaw] = 1u;

    if (const scene::Transform* pTr = _roRegistry.TryGet<scene::Transform>(_hEntity))
    {
      if (pTr->m_hParent.IsValid() &&
          dctAliveSet.find(pTr->m_hParent.Raw()) != dctAliveSet.end() &&
          dctVisitState[pTr->m_hParent.Raw()] == 0u)
      {
        _rfSelf(_rfSelf, pTr->m_hParent);
      }
    }

    dctVisitState[uRaw] = 2u;
    vctOrdered.push_back(_hEntity);
  };

  for (ecs::Entity hEnt : vctAlive)
  {
    fnVisit(fnVisit, hEnt);
  }

  std::unordered_map<uint32_t, int32_t> dctEntityToNode{};
  dctEntityToNode.reserve(vctOrdered.size());
  for (size_t uIdx = 0u; uIdx < vctOrdered.size(); ++uIdx)
  {
    dctEntityToNode.emplace(vctOrdered[uIdx].Raw(), static_cast<int32_t>(uIdx));
  }

  // Locate optional editor::SEntityName descriptor without including editor headers.
  const std::vector<ecs::ComponentDescriptor>& rvctDescs = _roRegistry.GetRegisteredComponents();
  const ecs::ComponentDescriptor* pEntityNameDesc = nullptr;
  for (const ecs::ComponentDescriptor& roDesc : rvctDescs)
  {
    if (roDesc.m_szName != nullptr &&
        roDesc.m_bIsTriviallyCopyable &&
        roDesc.m_uSize == scene::kMaxPrefabNodeNameLength)
    {
      const std::string_view svName(roDesc.m_szName);
      if (svName == "SEntityName" || svName == "editor::SEntityName")
      {
        pEntityNameDesc = &roDesc;
        break;
      }
    }
  }

  const CAssetManager* pAssetMgr = _roOptions.m_pAssetManager;

  _rOutPayload.m_vctEntityNodes.reserve(vctOrdered.size());
  for (size_t uIdx = 0u; uIdx < vctOrdered.size(); ++uIdx)
  {
    const ecs::Entity hEnt = vctOrdered[uIdx];
    scene::SPrefabNode oNode{};

    // Optional SEntityName via reflection
    if (pEntityNameDesc != nullptr)
    {
      if (const void* pRawName = _roRegistry.TryGetRawById(hEnt, pEntityNameDesc->m_uTypeId))
      {
        std::memcpy(oNode.m_acName, pRawName, scene::kMaxPrefabNodeNameLength);
        oNode.m_acName[scene::kMaxPrefabNodeNameLength - 1u] = '\0';
        oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::EntityName);
      }
    }

    // Transform
    if (const scene::Transform* pTr = _roRegistry.TryGet<scene::Transform>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::Transform);
      oNode.m_v3LocalPosition = pTr->m_v3LocalPosition;
      oNode.m_qLocalRotation = pTr->m_qLocalRotation;
      oNode.m_v3LocalScale = pTr->m_v3LocalScale;
      if (pTr->m_hParent.IsValid())
      {
        const auto itParent = dctEntityToNode.find(pTr->m_hParent.Raw());
        if (itParent != dctEntityToNode.end() && itParent->second < static_cast<int32_t>(uIdx))
        {
          oNode.m_iParentNodeIndex = itParent->second;
        }
      }
    }

    // MeshRenderer
    if (const scene::MeshRenderer* pMr = _roRegistry.TryGet<scene::MeshRenderer>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::MeshRenderer);
      oNode.m_oMeshRenderer = *pMr;
      oNode.m_oMeshRenderer.m_hMesh = scene::MeshHandle::Invalid();
      oNode.m_oMeshRenderer.m_hMaterial = scene::MaterialHandle::Invalid();
      if (pAssetMgr != nullptr)
      {
        if (pMr->m_hMesh.IsValid())
        {
          oNode.m_uMeshAssetId = pAssetMgr->GetAssetId(pMr->m_hMesh);
          oNode.m_sMeshPath = ResolveAssetPathForCapture(
              _roOptions,
              oNode.m_uMeshAssetId,
              pAssetMgr->GetVirtualPath(pMr->m_hMesh));
        }
        if (pMr->m_hMaterial.IsValid())
        {
          oNode.m_uMaterialAssetId = pAssetMgr->GetAssetId(pMr->m_hMaterial);
          oNode.m_sMaterialPath = ResolveAssetPathForCapture(
              _roOptions,
              oNode.m_uMaterialAssetId,
              pAssetMgr->GetVirtualPath(pMr->m_hMaterial));
        }
      }
    }

    // SkinnedMeshRenderer
    if (const scene::SkinnedMeshRenderer* pSmr = _roRegistry.TryGet<scene::SkinnedMeshRenderer>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::SkinnedMeshRenderer);
      oNode.m_oSkinnedMeshRenderer = *pSmr;
      oNode.m_oSkinnedMeshRenderer.m_hMesh = scene::MeshHandle::Invalid();
      oNode.m_oSkinnedMeshRenderer.m_hMaterial = scene::MaterialHandle::Invalid();
      oNode.m_oSkinnedMeshRenderer.m_hSkeleton = scene::SkeletonHandle::Invalid();
      oNode.m_oSkinnedMeshRenderer.m_hClip = scene::AnimationClipHandle::Invalid();
      oNode.m_oSkinnedMeshRenderer.m_uPaletteOffset = scene::kInvalidSkinningPaletteOffset;
      if (pAssetMgr != nullptr)
      {
        if (pSmr->m_hMesh.IsValid() && oNode.m_sMeshPath.empty())
        {
          oNode.m_uMeshAssetId = pAssetMgr->GetAssetId(pSmr->m_hMesh);
          oNode.m_sMeshPath = ResolveAssetPathForCapture(
              _roOptions,
              oNode.m_uMeshAssetId,
              pAssetMgr->GetVirtualPath(pSmr->m_hMesh));
        }
        if (pSmr->m_hMaterial.IsValid() && oNode.m_sMaterialPath.empty())
        {
          oNode.m_uMaterialAssetId = pAssetMgr->GetAssetId(pSmr->m_hMaterial);
          oNode.m_sMaterialPath = ResolveAssetPathForCapture(
              _roOptions,
              oNode.m_uMaterialAssetId,
              pAssetMgr->GetVirtualPath(pSmr->m_hMaterial));
        }
        if (pSmr->m_hSkeleton.IsValid())
        {
          oNode.m_uSkeletonAssetId = pAssetMgr->GetAssetId(pSmr->m_hSkeleton);
          oNode.m_sSkeletonPath = ResolveAssetPathForCapture(
              _roOptions,
              oNode.m_uSkeletonAssetId,
              pAssetMgr->GetVirtualPath(pSmr->m_hSkeleton));
        }
        if (pSmr->m_hClip.IsValid())
        {
          oNode.m_uAnimationClipAssetId = pAssetMgr->GetAssetId(pSmr->m_hClip);
          oNode.m_sAnimationClipPath = ResolveAssetPathForCapture(
              _roOptions,
              oNode.m_uAnimationClipAssetId,
              pAssetMgr->GetVirtualPath(pSmr->m_hClip));
        }
      }
    }

    // Light
    if (const scene::Light* pLight = _roRegistry.TryGet<scene::Light>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::Light);
      oNode.m_oLight = *pLight;
    }

    // RigidBody
    if (const scene::RigidBody* pRb = _roRegistry.TryGet<scene::RigidBody>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::RigidBody);
      oNode.m_oRigidBody = *pRb;
      oNode.m_oRigidBody.m_hBody = scene::PhysicsBodyHandle::Invalid();
    }

    // Legacy ParticleEmitter
    if (const scene::ParticleEmitter* pPe = _roRegistry.TryGet<scene::ParticleEmitter>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::ParticleEmitter);
      oNode.m_oParticleEmitter = *pPe;
      oNode.m_oParticleEmitter.m_hRuntimeEmitter = scene::ParticleEmitterHandle::Invalid();
      oNode.m_oParticleEmitter.m_hEffectAsset = scene::ParticleEffectHandle::Invalid();
      oNode.m_uPsyAssetId = pPe->m_uPsyAssetId;
      if (pAssetMgr != nullptr && pPe->m_hEffectAsset.IsValid())
      {
        oNode.m_uPsyAssetId = pAssetMgr->GetAssetId(pPe->m_hEffectAsset);
        oNode.m_sPsyPath = ResolveAssetPathForCapture(
            _roOptions,
            oNode.m_uPsyAssetId,
            pAssetMgr->GetVirtualPath(pPe->m_hEffectAsset));
      }
      else if (oNode.m_uPsyAssetId != kInvalidAssetID)
      {
        oNode.m_sPsyPath = ResolveAssetPathForCapture(_roOptions, oNode.m_uPsyAssetId);
      }
    }

    // PSY ParticleSystemComponent
    if (const psy::ParticleSystemComponent* pPsy = _roRegistry.TryGet<psy::ParticleSystemComponent>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::PsyParticleSystem);
      oNode.m_oPsyComponent = *pPsy;
      oNode.m_oPsyComponent.m_pDirectAsset = nullptr;
      oNode.m_oPsyComponent.m_hAsset = psy::ParticleSystemAssetHandle::Invalid();
      oNode.m_oPsyComponent.m_hInstance = psy::ParticleSystemInstanceHandle::Invalid();
      oNode.m_oPsyComponent.m_bHasStartedPlayback = false;
      oNode.m_oPsyComponent.m_bPendingPlay = false;
      if (pAssetMgr != nullptr && pPsy->m_hAsset.IsValid())
      {
        oNode.m_uPsyAssetId = pAssetMgr->GetAssetId(pPsy->m_hAsset);
        oNode.m_sPsyPath = ResolveAssetPathForCapture(
            _roOptions,
            oNode.m_uPsyAssetId,
            pAssetMgr->GetVirtualPath(pPsy->m_hAsset));
      }
    }

    // AudioSource
    if (const scene::AudioSource* pAs = _roRegistry.TryGet<scene::AudioSource>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::AudioSource);
      oNode.m_oAudioSource = *pAs;
      oNode.m_oAudioSource.m_hClip = scene::AudioClipHandle::Invalid();
      oNode.m_oAudioSource.m_hRuntimeSource = scene::AudioSourceHandle::Invalid();
      if (pAssetMgr != nullptr && pAs->m_hClip.IsValid())
      {
        oNode.m_oAudioSource.m_uClipAssetId = pAssetMgr->GetAssetId(pAs->m_hClip);
        oNode.m_sAudioClipPath = ResolveAssetPathForCapture(
            _roOptions,
            oNode.m_oAudioSource.m_uClipAssetId,
            pAssetMgr->GetVirtualPath(pAs->m_hClip));
      }
      else if (pAs->m_uClipAssetId != kInvalidAssetID)
      {
        oNode.m_sAudioClipPath = ResolveAssetPathForCapture(_roOptions, pAs->m_uClipAssetId);
      }
    }

    // AudioListener
    if (const scene::AudioListener* pAl = _roRegistry.TryGet<scene::AudioListener>(hEnt))
    {
      oNode.m_uComponentMask |= scene::ToPrefabMask(scene::EPrefabComponentMask::AudioListener);
      oNode.m_oAudioListener = *pAl;
    }

    // Custom reflected POD components
    for (const ecs::ComponentDescriptor& roDesc : rvctDescs)
    {
      if (!roDesc.m_bIsTriviallyCopyable ||
          roDesc.m_szName == nullptr ||
          roDesc.m_uSize == 0u ||
          IsBuiltInSceneComponentId(roDesc.m_uTypeId, roDesc.m_szName))
      {
        continue;
      }

      const void* pRawComp = _roRegistry.TryGetRawById(hEnt, roDesc.m_uTypeId);
      if (pRawComp == nullptr)
      {
        continue;
      }

      scene::SPrefabCustomComponentBlob oBlob{};
      oBlob.m_sComponentName = roDesc.m_szName;
      oBlob.m_vctRawBytes.resize(roDesc.m_uSize);
      std::memcpy(oBlob.m_vctRawBytes.data(), pRawComp, roDesc.m_uSize);

      for (const ecs::FieldDescriptor& roField : roDesc.m_vctFields)
      {
        if (roField.m_eType == ecs::EFieldType::Entity &&
            roField.m_uSize == sizeof(ecs::Entity) &&
            static_cast<size_t>(roField.m_uOffset) + sizeof(ecs::Entity) <= oBlob.m_vctRawBytes.size())
        {
          ecs::Entity hTarget{};
          std::memcpy(&hTarget, oBlob.m_vctRawBytes.data() + roField.m_uOffset, sizeof(ecs::Entity));
          int32_t iTargetNode = scene::kInvalidPrefabNodeIndex;
          if (hTarget.IsValid())
          {
            const auto itTarget = dctEntityToNode.find(hTarget.Raw());
            if (itTarget != dctEntityToNode.end())
            {
              iTargetNode = itTarget->second;
            }
          }
          oBlob.m_vctEntityRemaps.push_back(scene::SPrefabEntityFieldRemap{
              roField.m_uOffset,
              iTargetNode});
        }
      }

      oNode.m_vctCustomComponents.push_back(std::move(oBlob));
    }

    _rOutPayload.m_vctEntityNodes.push_back(std::move(oNode));
  }

  return true;
}

bool CSceneBinarySerializer::ApplyPayloadToRegistry(
    const SSceneBinaryPayload& _roPayload,
    ecs::CRegistry& _rRegistry,
    const scene::SSceneDeserializeOptions& _roOptions,
    scene::SSceneDeserializeResult* _pOutResult,
    std::string* _pOutError)
{
  if (_pOutResult != nullptr)
  {
    _pOutResult->Reset();
  }

  if (_roOptions.m_bClearRegistryBeforeLoad)
  {
    _rRegistry.Clear();
  }

  scene::RegisterSceneComponents(_rRegistry);
  psy::RegisterPsyComponents(_rRegistry);

  const uint32_t uNodeCount = static_cast<uint32_t>(_roPayload.m_vctEntityNodes.size());
  std::vector<ecs::Entity> vctCreated{};
  vctCreated.reserve(uNodeCount);

  std::unordered_map<AssetID, std::string> dctResolvedPaths{};
  CAssetManager* pAssetMgr = _roOptions.m_bLoadReferencedAssets ? _roOptions.m_pAssetManager : nullptr;

  auto fnRecordPath = [&](AssetID _uId, const std::string& _rsPath)
  {
    if (!_rsPath.empty())
    {
      const AssetID uEffectiveId = (_uId != kInvalidAssetID) ? _uId : HashAssetPath(_rsPath);
      if (uEffectiveId != kInvalidAssetID)
      {
        dctResolvedPaths[uEffectiveId] = _rsPath;
      }
    }
  };

  for (uint32_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const scene::SPrefabNode& roNode = _roPayload.m_vctEntityNodes[uIdx];
    const ecs::Entity hEnt = _rRegistry.CreateEntity();
    if (!hEnt.IsValid())
    {
      SetError(_pOutError, "CSceneBinarySerializer::ApplyPayloadToRegistry: Failed to create entity.");
      return false;
    }
    vctCreated.push_back(hEnt);

    if (roNode.HasComponent(scene::EPrefabComponentMask::Transform))
    {
      scene::Transform& rTr = _rRegistry.Emplace<scene::Transform>(hEnt);
      scene::CTransformHierarchy::SetLocalTRS(
          rTr,
          roNode.m_v3LocalPosition,
          roNode.m_qLocalRotation,
          roNode.m_v3LocalScale);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::MeshRenderer))
    {
      scene::MeshRenderer oMr = roNode.m_oMeshRenderer;
      oMr.m_hMesh = scene::MeshHandle::Invalid();
      oMr.m_hMaterial = scene::MaterialHandle::Invalid();
      fnRecordPath(roNode.m_uMeshAssetId, roNode.m_sMeshPath);
      fnRecordPath(roNode.m_uMaterialAssetId, roNode.m_sMaterialPath);

      if (pAssetMgr != nullptr)
      {
        if (!roNode.m_sMeshPath.empty())
        {
          oMr.m_hMesh = pAssetMgr->Load<MeshAsset>(roNode.m_sMeshPath);
          if (_roOptions.m_bFailOnMissingAssets && !oMr.m_hMesh.IsValid())
          {
            SetError(_pOutError, "Failed to load referenced mesh: " + roNode.m_sMeshPath);
            return false;
          }
        }
        if (!roNode.m_sMaterialPath.empty())
        {
          oMr.m_hMaterial = pAssetMgr->Load<MaterialAsset>(roNode.m_sMaterialPath);
          if (_roOptions.m_bFailOnMissingAssets && !oMr.m_hMaterial.IsValid())
          {
            SetError(_pOutError, "Failed to load referenced material: " + roNode.m_sMaterialPath);
            return false;
          }
        }
      }

      _rRegistry.Emplace<scene::MeshRenderer>(hEnt, oMr);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::SkinnedMeshRenderer))
    {
      scene::SkinnedMeshRenderer oSmr = roNode.m_oSkinnedMeshRenderer;
      oSmr.m_hMesh = scene::MeshHandle::Invalid();
      oSmr.m_hMaterial = scene::MaterialHandle::Invalid();
      oSmr.m_hSkeleton = scene::SkeletonHandle::Invalid();
      oSmr.m_hClip = scene::AnimationClipHandle::Invalid();
      oSmr.m_uPaletteOffset = scene::kInvalidSkinningPaletteOffset;

      fnRecordPath(roNode.m_uMeshAssetId, roNode.m_sMeshPath);
      fnRecordPath(roNode.m_uMaterialAssetId, roNode.m_sMaterialPath);
      fnRecordPath(roNode.m_uSkeletonAssetId, roNode.m_sSkeletonPath);
      fnRecordPath(roNode.m_uAnimationClipAssetId, roNode.m_sAnimationClipPath);

      if (pAssetMgr != nullptr)
      {
        if (!roNode.m_sMeshPath.empty())
        {
          oSmr.m_hMesh = pAssetMgr->Load<MeshAsset>(roNode.m_sMeshPath);
          if (_roOptions.m_bFailOnMissingAssets && !oSmr.m_hMesh.IsValid())
          {
            SetError(_pOutError, "Failed to load referenced skinned mesh: " + roNode.m_sMeshPath);
            return false;
          }
        }
        if (!roNode.m_sMaterialPath.empty())
        {
          oSmr.m_hMaterial = pAssetMgr->Load<MaterialAsset>(roNode.m_sMaterialPath);
          if (_roOptions.m_bFailOnMissingAssets && !oSmr.m_hMaterial.IsValid())
          {
            SetError(_pOutError, "Failed to load referenced material: " + roNode.m_sMaterialPath);
            return false;
          }
        }
        if (!roNode.m_sSkeletonPath.empty())
        {
          oSmr.m_hSkeleton = pAssetMgr->Load<SkeletonAsset>(roNode.m_sSkeletonPath);
          if (_roOptions.m_bFailOnMissingAssets && !oSmr.m_hSkeleton.IsValid())
          {
            SetError(_pOutError, "Failed to load referenced skeleton: " + roNode.m_sSkeletonPath);
            return false;
          }
        }
        if (!roNode.m_sAnimationClipPath.empty())
        {
          oSmr.m_hClip = pAssetMgr->Load<AnimationClip>(roNode.m_sAnimationClipPath);
          if (_roOptions.m_bFailOnMissingAssets && !oSmr.m_hClip.IsValid())
          {
            SetError(_pOutError, "Failed to load referenced animation clip: " + roNode.m_sAnimationClipPath);
            return false;
          }
        }
      }

      _rRegistry.Emplace<scene::SkinnedMeshRenderer>(hEnt, oSmr);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::Light))
    {
      _rRegistry.Emplace<scene::Light>(hEnt, roNode.m_oLight);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::RigidBody))
    {
      scene::RigidBody oRb = roNode.m_oRigidBody;
      oRb.m_hBody = scene::PhysicsBodyHandle::Invalid();
      _rRegistry.Emplace<scene::RigidBody>(hEnt, oRb);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::ParticleEmitter))
    {
      scene::ParticleEmitter oPe = roNode.m_oParticleEmitter;
      oPe.m_hRuntimeEmitter = scene::ParticleEmitterHandle::Invalid();
      oPe.m_hEffectAsset = scene::ParticleEffectHandle::Invalid();
      fnRecordPath(roNode.m_uPsyAssetId, roNode.m_sPsyPath);
      if (pAssetMgr != nullptr && !roNode.m_sPsyPath.empty())
      {
        oPe.m_hEffectAsset = pAssetMgr->Load<psy::CParticleSystemAsset>(roNode.m_sPsyPath);
        if (_roOptions.m_bFailOnMissingAssets && !oPe.m_hEffectAsset.IsValid())
        {
          SetError(_pOutError, "Failed to load referenced .psy asset: " + roNode.m_sPsyPath);
          return false;
        }
      }
      _rRegistry.Emplace<scene::ParticleEmitter>(hEnt, oPe);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::PsyParticleSystem))
    {
      psy::ParticleSystemComponent oPsy = roNode.m_oPsyComponent;
      oPsy.m_pDirectAsset = nullptr;
      oPsy.m_hAsset = psy::ParticleSystemAssetHandle::Invalid();
      oPsy.m_hInstance = psy::ParticleSystemInstanceHandle::Invalid();
      oPsy.m_bHasStartedPlayback = false;
      oPsy.m_bPendingPlay = false;
      fnRecordPath(roNode.m_uPsyAssetId, roNode.m_sPsyPath);
      if (pAssetMgr != nullptr && !roNode.m_sPsyPath.empty())
      {
        oPsy.m_hAsset = pAssetMgr->Load<psy::CParticleSystemAsset>(roNode.m_sPsyPath);
        if (_roOptions.m_bFailOnMissingAssets && !oPsy.m_hAsset.IsValid())
        {
          SetError(_pOutError, "Failed to load referenced .psy asset: " + roNode.m_sPsyPath);
          return false;
        }
      }
      _rRegistry.Emplace<psy::ParticleSystemComponent>(hEnt, oPsy);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::AudioSource))
    {
      scene::AudioSource oAs = roNode.m_oAudioSource;
      oAs.m_hClip = scene::AudioClipHandle::Invalid();
      oAs.m_hRuntimeSource = scene::AudioSourceHandle::Invalid();
      fnRecordPath(oAs.m_uClipAssetId, roNode.m_sAudioClipPath);
      if (pAssetMgr != nullptr && !roNode.m_sAudioClipPath.empty())
      {
        oAs.m_hClip = pAssetMgr->Load<audio::AudioClipAsset>(roNode.m_sAudioClipPath);
        if (_roOptions.m_bFailOnMissingAssets && !oAs.m_hClip.IsValid())
        {
          SetError(_pOutError, "Failed to load referenced audio clip: " + roNode.m_sAudioClipPath);
          return false;
        }
      }
      _rRegistry.Emplace<scene::AudioSource>(hEnt, oAs);
    }

    if (roNode.HasComponent(scene::EPrefabComponentMask::AudioListener))
    {
      _rRegistry.Emplace<scene::AudioListener>(hEnt, roNode.m_oAudioListener);
    }
  }

  // Wire parent-child Transform hierarchy links in topological order.
  for (uint32_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const int32_t iParent = _roPayload.m_vctEntityNodes[uIdx].m_iParentNodeIndex;
    if (iParent >= 0 && static_cast<uint32_t>(iParent) < uIdx)
    {
      (void)scene::CTransformHierarchy::SetParent(
          _rRegistry,
          vctCreated[uIdx],
          vctCreated[static_cast<size_t>(iParent)],
          false);
    }
  }

  if (_roOptions.m_bUpdateWorldTransforms)
  {
    scene::CTransformHierarchy oHierarchy{};
    oHierarchy.UpdateWorldTransforms(_rRegistry);
  }

  if (_pOutResult != nullptr)
  {
    _pOutResult->m_sSceneName = _roPayload.m_sSceneName;
    _pOutResult->m_uSchemaVersion = _roPayload.m_uSchemaVersion;
    _pOutResult->m_uEntityCount = uNodeCount;
    _pOutResult->m_vctCreatedEntities = std::move(vctCreated);
    _pOutResult->m_dctResolvedAssetPaths = std::move(dctResolvedPaths);
  }

  return true;
}

bool CSceneBinarySerializer::SaveToBuffer(
    const ecs::CRegistry& _roRegistry,
    CBinaryWriter& _rWriter,
    const scene::SSceneSerializeOptions& _roOptions,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  SSceneBinaryPayload oPayload{};
  if (!CaptureRegistryToPayload(_roRegistry, oPayload, _roOptions, _pOutError))
  {
    return false;
  }

  const CAssetCodecRegistry& roRegistry =
      (_pCodecRegistry != nullptr) ? *_pCodecRegistry : CAssetCodecRegistry::GetGlobal();

  if (roRegistry.FindCodec(kBinaryTypeScene, EPlatformTag::Generic) != nullptr)
  {
    return roRegistry.Encode<SSceneBinaryPayload>(
        kBinaryTypeScene,
        oPayload,
        _rWriter,
        EPlatformTag::Generic,
        kInvalidAssetID,
        nullptr,
        _pOutError);
  }

  CSceneBinaryCodec oFallbackCodec{};
  return oFallbackCodec.EncodeContainer(
      oPayload,
      _rWriter,
      EPlatformTag::Generic,
      kInvalidAssetID,
      _pOutError);
}

bool CSceneBinarySerializer::SaveToFile(
    std::string_view _svFilePath,
    const ecs::CRegistry& _roRegistry,
    const scene::SSceneSerializeOptions& _roOptions,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "CSceneBinarySerializer::SaveToFile: Empty file path.");
    return false;
  }

  CBinaryWriter oWriter{};
  if (!SaveToBuffer(_roRegistry, oWriter, _roOptions, _pCodecRegistry, _pOutError))
  {
    return false;
  }

  std::ofstream oFile(std::string(_svFilePath), std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "CSceneBinarySerializer::SaveToFile: Failed to open output file.");
    return false;
  }

  if (oWriter.Size() > 0u)
  {
    oFile.write(
        reinterpret_cast<const char*>(oWriter.Data()),
        static_cast<std::streamsize>(oWriter.Size()));
  }

  if (!oFile.good())
  {
    SetError(_pOutError, "CSceneBinarySerializer::SaveToFile: Failed to write binary scene.");
    return false;
  }

  return true;
}

bool CSceneBinarySerializer::LoadFromBuffer(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    ecs::CRegistry& _rRegistry,
    const scene::SSceneDeserializeOptions& _roOptions,
    scene::SSceneDeserializeResult* _pOutResult,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  if (_pData == nullptr || _uSizeBytes == 0u)
  {
    SetError(_pOutError, "CSceneBinarySerializer::LoadFromBuffer: Null or empty buffer.");
    return false;
  }

  SSceneBinaryPayload oPayload{};
  const CAssetCodecRegistry& roRegistry =
      (_pCodecRegistry != nullptr) ? *_pCodecRegistry : CAssetCodecRegistry::GetGlobal();

  bool bDecoded = false;
  if (roRegistry.FindCodec(kBinaryTypeScene, EPlatformTag::Generic) != nullptr)
  {
    bDecoded = roRegistry.Decode<SSceneBinaryPayload>(
        _pData,
        _uSizeBytes,
        kBinaryTypeScene,
        oPayload,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        nullptr,
        _pOutError);
  }
  else
  {
    CSceneBinaryCodec oFallbackCodec{};
    CBinaryReader oReader(_pData, _uSizeBytes);
    AssetBinaryHeader oHeader{};
    if (!oReader.OpenContainer(oHeader, true, false))
    {
      SetError(_pOutError, BinaryErrorToString(oReader.GetError()));
      return false;
    }
    if (oHeader.m_uAssetTypeId != kBinaryTypeScene)
    {
      SetError(_pOutError, BinaryErrorToString(EBinaryError::AssetTypeMismatch));
      return false;
    }
    bDecoded = oFallbackCodec.DecodePayload(oReader, oHeader, oPayload, _pOutError);
  }

  if (!bDecoded)
  {
    return false;
  }

  return ApplyPayloadToRegistry(oPayload, _rRegistry, _roOptions, _pOutResult, _pOutError);
}

bool CSceneBinarySerializer::LoadFromVfsOrFile(
    std::string_view _svVirtualOrDiskPath,
    const vfs::CVirtualFileSystem* _pVfs,
    ecs::CRegistry& _rRegistry,
    const scene::SSceneDeserializeOptions& _roOptions,
    scene::SSceneDeserializeResult* _pOutResult,
    const CAssetCodecRegistry* _pCodecRegistry,
    std::string* _pOutError)
{
  CAlignedByteBuffer oAlignedBuffer{};
  bool bReadOk = false;

#if defined(ENGINE_HAS_VFS_IMPL)
  if (_pVfs != nullptr && !_svVirtualOrDiskPath.empty())
  {
    bReadOk = _pVfs->ReadAlignedBytes(
        _svVirtualOrDiskPath,
        oAlignedBuffer,
        kDefaultBinaryPayloadAlignment,
        _pOutError);
  }
#else
  (void)_pVfs;
#endif

  if (!bReadOk)
  {
    if (!ReadDiskFileAligned(
            _svVirtualOrDiskPath,
            oAlignedBuffer,
            kDefaultBinaryPayloadAlignment,
            _pOutError))
    {
      return false;
    }
  }

  return LoadFromBuffer(
      oAlignedBuffer.Data(),
      oAlignedBuffer.Size(),
      _rRegistry,
      _roOptions,
      _pOutResult,
      _pCodecRegistry,
      _pOutError);
}

// ============================================================================
// CSceneBinaryLoaderHook (game::CSceneManager bridge)
// ============================================================================

CSceneBinaryLoaderHook::CSceneBinaryLoaderHook(
    const vfs::CVirtualFileSystem* _pVfs,
    const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pVfs(_pVfs)
    , m_pCodecRegistry(_pCodecRegistry)
{
}

bool CSceneBinaryLoaderHook::CanLoadCookedScene(
    std::string_view _svCookedVirtualPath,
    const CAssetManager* _pAssetManager) const noexcept
{
  if (_svCookedVirtualPath.empty())
  {
    return false;
  }

  const vfs::CVirtualFileSystem* pVfs =
      (m_pVfs != nullptr)
          ? m_pVfs
          : ((_pAssetManager != nullptr) ? _pAssetManager->GetVirtualFileSystem() : nullptr);

#if defined(ENGINE_HAS_VFS_IMPL)
  if (pVfs != nullptr && pVfs->Exists(_svCookedVirtualPath))
  {
    return true;
  }
#else
  (void)pVfs;
#endif

  const std::string sDiskPath =
      (_pAssetManager != nullptr)
          ? _pAssetManager->ResolvePath(_svCookedVirtualPath)
          : std::string(_svCookedVirtualPath);

  if (sDiskPath.empty())
  {
    return false;
  }

  std::ifstream oProbe(sDiskPath, std::ios::binary);
  return oProbe.is_open();
}

bool CSceneBinaryLoaderHook::DeserializeCookedScene(
    std::string_view _svCookedVirtualPath,
    ecs::CRegistry& _rRegistry,
    CAssetManager* _pAssetManager,
    scene::SSceneDeserializeResult* _pOutResult,
    std::string* _pOutError) const
{
  if (_svCookedVirtualPath.empty())
  {
    SetError(_pOutError, "CSceneBinaryLoaderHook::DeserializeCookedScene: Empty path.");
    return false;
  }

  const vfs::CVirtualFileSystem* pVfs =
      (m_pVfs != nullptr)
          ? m_pVfs
          : ((_pAssetManager != nullptr) ? _pAssetManager->GetVirtualFileSystem() : nullptr);

  scene::SSceneDeserializeOptions oOptions{};
  oOptions.m_pAssetManager = _pAssetManager;
  oOptions.m_bLoadReferencedAssets = (_pAssetManager != nullptr);
  oOptions.m_bFailOnMissingAssets = false;
  oOptions.m_bClearRegistryBeforeLoad = true;
  oOptions.m_bUpdateWorldTransforms = true;
  oOptions.m_bPreserveRuntimeHandles = false;

#if defined(ENGINE_HAS_VFS_IMPL)
  if (pVfs != nullptr && pVfs->Exists(_svCookedVirtualPath))
  {
    return CSceneBinarySerializer::LoadFromVfsOrFile(
        _svCookedVirtualPath,
        pVfs,
        _rRegistry,
        oOptions,
        _pOutResult,
        m_pCodecRegistry,
        _pOutError);
  }
#else
  (void)pVfs;
#endif

  const std::string sResolvedDiskPath =
      (_pAssetManager != nullptr)
          ? _pAssetManager->ResolvePath(_svCookedVirtualPath)
          : std::string(_svCookedVirtualPath);

  return CSceneBinarySerializer::LoadFromVfsOrFile(
      sResolvedDiskPath,
      nullptr,
      _rRegistry,
      oOptions,
      _pOutResult,
      m_pCodecRegistry,
      _pOutError);
}

// ============================================================================
// Registration Helpers
// ============================================================================

bool RegisterSceneMaterialPsyBinaryCodecs(CAssetCodecRegistry& _rCodecRegistry)
{
  bool bOk = true;
  bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CMaterialBinaryCodec>()) && bOk;
  bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CPsyBinaryCodec>()) && bOk;
  bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CPrefabBinaryCodec>()) && bOk;
  bOk = _rCodecRegistry.RegisterCodec(std::make_unique<CSceneBinaryCodec>()) && bOk;
  return bOk;
}

bool RegisterSceneMaterialPsyBinaryLoaders(
    CAssetManager& _rAssetManager,
    const CAssetCodecRegistry* _pCodecRegistry)
{
  bool bOk = true;
  bOk = _rAssetManager.RegisterLoader<MaterialAsset>(
            kExtMatBin,
            std::make_unique<CMaterialBinaryLoader>(_pCodecRegistry)) &&
        bOk;
  bOk = _rAssetManager.RegisterLoader<psy::CParticleSystemAsset>(
            kExtPsyBin,
            std::make_unique<CPsyBinaryLoader>(_pCodecRegistry)) &&
        bOk;
  bOk = _rAssetManager.RegisterLoader<scene::CPrefabAsset>(
            kExtPrefabBin,
            std::make_unique<CPrefabBinaryLoader>(_pCodecRegistry)) &&
        bOk;
  return bOk;
}

} // namespace assets
