#include "psy/PsyRenderTypes.h"

#include "core/math/MathCommon.h"
#include "psy/ChannelStore.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace psy
{

namespace
{

[[nodiscard]] inline bool IsFiniteFloat(float _fVal) noexcept
{
  return std::isfinite(_fVal);
}

[[nodiscard]] inline float SanitizeNonNegative(float _fVal, float _fFallback = 0.0f) noexcept
{
  return (std::isfinite(_fVal) && (_fVal >= 0.0f)) ? _fVal : _fFallback;
}

[[nodiscard]] inline bool IsSpriteRenderModule(const SPsyModuleDesc& _roMod) noexcept
{
  return (_roMod.m_eStage == EPsyModuleStage::Render) &&
         ((_roMod.m_sType == "Sprite") || (_roMod.m_sType == "RenderSprite"));
}

[[nodiscard]] const SPsyModuleParam* FindModuleParam(
    const SPsyModuleDesc& _roMod,
    std::string_view _svName) noexcept
{
  for (const SPsyModuleParam& roParam : _roMod.m_vctParams)
  {
    if (roParam.m_sName == _svName)
    {
      return &roParam;
    }
  }
  return nullptr;
}

[[nodiscard]] EPsyBlendMode ParseBlendModeParam(const SPsyModuleParam& _roParam) noexcept
{
  if (_roParam.m_bIsString)
  {
    const std::string_view sv = _roParam.m_sStringValue;
    if ((sv == "Opaque") || (sv == "opaque"))
    {
      return EPsyBlendMode::Opaque;
    }
    if ((sv == "AlphaTest") || (sv == "alphaTest") || (sv == "Cutout") || (sv == "Mask"))
    {
      return EPsyBlendMode::AlphaTest;
    }
    if ((sv == "AlphaBlend") || (sv == "alphaBlend") || (sv == "Alpha") || (sv == "Blend"))
    {
      return EPsyBlendMode::AlphaBlend;
    }
    if ((sv == "Additive") || (sv == "additive") || (sv == "Add"))
    {
      return EPsyBlendMode::Additive;
    }
    if ((sv == "PremultipliedAlpha") || (sv == "premultipliedAlpha") || (sv == "Premultiplied"))
    {
      return EPsyBlendMode::PremultipliedAlpha;
    }
    return EPsyBlendMode::AlphaBlend;
  }

  const uint32_t uMode = static_cast<uint32_t>(SanitizeNonNegative(_roParam.m_v4Value.m_fX, 2.0f));
  if (uMode <= static_cast<uint32_t>(EPsyBlendMode::PremultipliedAlpha))
  {
    return static_cast<EPsyBlendMode>(uMode);
  }
  return EPsyBlendMode::AlphaBlend;
}

[[nodiscard]] SPsySpriteRenderModuleDesc CompileSpriteRenderModuleDesc(
    const SPsyModuleDesc& _roMod) noexcept
{
  SPsySpriteRenderModuleDesc oDesc{};

  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "blendMode"))
  {
    oDesc.m_eBlendMode = ParseBlendModeParam(*p);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "colorTint"))
  {
    oDesc.m_v4ColorTint = p->m_v4Value;
  }
  else if (const SPsyModuleParam* pCol = FindModuleParam(_roMod, "color"))
  {
    oDesc.m_v4ColorTint = pCol->m_v4Value;
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "uvRect"))
  {
    oDesc.m_v4UvRect = p->m_v4Value;
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sizeScale"))
  {
    if (p->m_uComponentCount == 1u)
    {
      const float fS = SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f);
      oDesc.m_v2SizeScale = core::math::Vec2(fS, fS);
    }
    else
    {
      oDesc.m_v2SizeScale = core::math::Vec2(
          SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f),
          SanitizeNonNegative(p->m_v4Value.m_fY, 1.0f));
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "softFadeDistance"))
  {
    oDesc.m_fSoftFadeDistance = SanitizeNonNegative(p->m_v4Value.m_fX, 0.0f);
  }
  else if (const SPsyModuleParam* pSf = FindModuleParam(_roMod, "softFade"))
  {
    oDesc.m_fSoftFadeDistance = SanitizeNonNegative(pSf->m_v4Value.m_fX, 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "alphaCutoff"))
  {
    oDesc.m_fAlphaCutoff =
        IsFiniteFloat(p->m_v4Value.m_fX) ? std::clamp(p->m_v4Value.m_fX, 0.0f, 1.0f) : 0.5f;
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "doubleSided"))
  {
    oDesc.m_bDoubleSided = (p->m_v4Value.m_fX != 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "softParticles"))
  {
    oDesc.m_bEnableSoftParticles = (p->m_v4Value.m_fX != 0.0f);
  }
  else if (const SPsyModuleParam* pEsp = FindModuleParam(_roMod, "enableSoftParticles"))
  {
    oDesc.m_bEnableSoftParticles = (pEsp->m_v4Value.m_fX != 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "srgbTexture"))
  {
    oDesc.m_bSrgbTexture = (p->m_v4Value.m_fX != 0.0f);
  }
  else if (const SPsyModuleParam* pSrgb = FindModuleParam(_roMod, "srgb"))
  {
    oDesc.m_bSrgbTexture = (pSrgb->m_v4Value.m_fX != 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "texturePath"))
  {
    if (p->m_bIsString)
    {
      oDesc.SetTexturePath(p->m_sStringValue);
    }
  }
  else if (const SPsyModuleParam* pTex = FindModuleParam(_roMod, "texture"))
  {
    if (pTex->m_bIsString)
    {
      oDesc.SetTexturePath(pTex->m_sStringValue);
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "textureBindlessIndex"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX) && (p->m_v4Value.m_fX >= 0.0f))
    {
      oDesc.m_uTextureBindlessIndex = static_cast<uint32_t>(p->m_v4Value.m_fX);
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "indexCountPerSprite"))
  {
    const uint32_t uCount = static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fX, 6.0f));
    oDesc.m_uIndexCountPerSprite = std::clamp(uCount, 3u, kPsyMaxCutoutIndexCount);
  }

  return oDesc;
}

} // namespace

uint32_t PackPsySpriteParticles(
    const SPsySpriteRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    SGpuParticleRenderData* _pOutBuffer,
    uint32_t _uMaxOutParticles) noexcept
{
  if ((_pOutBuffer == nullptr) || (_uMaxOutParticles == 0u) || _roActiveSpans.IsEmpty())
  {
    return 0u;
  }

  const CChannelStore& roStore = _roStorage.GetStore();

  const uint32_t* puFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t* puParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);

  const float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pfRoll = roStore.GetFloat(EBuiltInChannel::Roll);

  const float* pfColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pfColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pfColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pfColorA = roStore.GetFloat(EBuiltInChannel::ColorA);

  const float* pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  const float* pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);

  const bool bSoftActive = _roModuleDesc.IsSoftParticlesActive();
  const uint32_t uRenderFlags = PackGpuParticleRenderFlags(_roModuleDesc.m_eBlendMode, bSoftActive);
  const float fSoftFadeDist =
      bSoftActive ? SanitizeNonNegative(_roModuleDesc.m_fSoftFadeDistance, 0.0f) : 0.0f;
  const float fAlphaCutoff =
      IsFiniteFloat(_roModuleDesc.m_fAlphaCutoff)
          ? std::clamp(_roModuleDesc.m_fAlphaCutoff, 0.0f, 1.0f)
          : 0.5f;

  const float fTintR = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fX, 1.0f);
  const float fTintG = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fY, 1.0f);
  const float fTintB = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fZ, 1.0f);
  const float fTintA =
      IsFiniteFloat(_roModuleDesc.m_v4ColorTint.m_fW)
          ? std::clamp(_roModuleDesc.m_v4ColorTint.m_fW, 0.0f, 1.0f)
          : 1.0f;

  if (fTintA <= 0.0f)
  {
    return 0u;
  }

  const float fScaleX = SanitizeNonNegative(_roModuleDesc.m_v2SizeScale.m_fX, 1.0f);
  const float fScaleY = SanitizeNonNegative(_roModuleDesc.m_v2SizeScale.m_fY, 1.0f);
  const core::math::Vec4 v4UvRect = _roModuleDesc.m_v4UvRect;
  const uint32_t uTexIdx =
      (_uResolvedBindlessTexIndex != render::kInvalidBindlessIndex)
          ? _uResolvedBindlessTexIndex
          : _roModuleDesc.m_uTextureBindlessIndex;

  const bool bLocalSpace = (_eEffectiveSimSpace == ESimulationSpace::Local);

  uint32_t uWritten = 0u;
  const uint32_t uSpanLimit =
      (_roActiveSpans.m_uSpanCount <= SActiveSpans::kMaxSpans)
          ? _roActiveSpans.m_uSpanCount
          : SActiveSpans::kMaxSpans;

  for (uint32_t uSpanIdx = 0u; (uSpanIdx < uSpanLimit) && (uWritten < _uMaxOutParticles); ++uSpanIdx)
  {
    const SSpanRange& roSpan = _roActiveSpans.m_aoSpans[uSpanIdx];
    for (uint32_t uLocal = 0u; (uLocal < roSpan.m_uCount) && (uWritten < _uMaxOutParticles); ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;

      if (puFlags != nullptr)
      {
        const uint32_t uFlags = puFlags[uSlot];
        if (((uFlags & kParticleFlagHiddenDead) != 0u) || ((uFlags & kParticleFlagVisible) == 0u))
        {
          continue;
        }
      }

      const float fRawA = (pfColorA != nullptr) ? pfColorA[uSlot] : 1.0f;
      if (!IsFiniteFloat(fRawA) || (fRawA <= 0.0f))
      {
        continue;
      }

      const float fFinalA = std::clamp(fRawA * fTintA, 0.0f, 1.0f);
      if (fFinalA <= 0.0f)
      {
        continue;
      }

      const float fFinalR = SanitizeNonNegative(((pfColorR != nullptr) ? pfColorR[uSlot] : 1.0f) * fTintR, 0.0f);
      const float fFinalG = SanitizeNonNegative(((pfColorG != nullptr) ? pfColorG[uSlot] : 1.0f) * fTintG, 0.0f);
      const float fFinalB = SanitizeNonNegative(((pfColorB != nullptr) ? pfColorB[uSlot] : 1.0f) * fTintB, 0.0f);

      core::math::Vec3 v3Pos(
          (pfPosX != nullptr && IsFiniteFloat(pfPosX[uSlot])) ? pfPosX[uSlot] : 0.0f,
          (pfPosY != nullptr && IsFiniteFloat(pfPosY[uSlot])) ? pfPosY[uSlot] : 0.0f,
          (pfPosZ != nullptr && IsFiniteFloat(pfPosZ[uSlot])) ? pfPosZ[uSlot] : 0.0f);
      if (bLocalSpace)
      {
        v3Pos = _rm4WorldTransform.TransformPoint(v3Pos);
      }

      const float fRoll =
          ((pfRoll != nullptr) && IsFiniteFloat(pfRoll[uSlot])) ? pfRoll[uSlot] : 0.0f;

      const float fRawSizeX = (pfSizeX != nullptr) ? pfSizeX[uSlot] : 1.0f;
      const float fRawSizeY =
          (pfSizeY != nullptr) ? pfSizeY[uSlot] : ((pfSizeX != nullptr) ? pfSizeX[uSlot] : 1.0f);
      const float fFinalSizeX = SanitizeNonNegative(fRawSizeX * fScaleX, 0.0f);
      const float fFinalSizeY = SanitizeNonNegative(fRawSizeY * fScaleY, 0.0f);

      SGpuParticleRenderData& roOut = _pOutBuffer[uWritten++];
      roOut.m_v4PositionAndRoll = core::math::Vec4(v3Pos.m_fX, v3Pos.m_fY, v3Pos.m_fZ, fRoll);
      roOut.m_v4Color = core::math::Vec4(fFinalR, fFinalG, fFinalB, fFinalA);
      roOut.m_v4SizeAndFade = core::math::Vec4(fFinalSizeX, fFinalSizeY, fSoftFadeDist, fAlphaCutoff);
      roOut.m_v4UvRect = v4UvRect;
      roOut.m_uTextureIndex = uTexIdx;
      roOut.m_uRenderFlags = uRenderFlags;
      roOut.m_uAuxData0 = 0u;
      roOut.m_uParticleId = (puParticleId != nullptr) ? puParticleId[uSlot] : 0u;
    }
  }

  return uWritten;
}

uint32_t PackPsySpriteRenderData(
    const void* _pRenderPayload,
    const SParticleRenderPackContext& _roCtx) noexcept
{
  if ((_pRenderPayload == nullptr) ||
      (_roCtx.m_pTargetBuffer == nullptr) ||
      (_roCtx.m_uTargetBufferBytes < sizeof(SGpuParticleRenderData)))
  {
    return 0u;
  }

  const auto& roDesc = *static_cast<const SPsySpriteRenderModuleDesc*>(_pRenderPayload);
  const uint32_t uMaxOut =
      static_cast<uint32_t>(_roCtx.m_uTargetBufferBytes / sizeof(SGpuParticleRenderData));
  return PackPsySpriteParticles(
      roDesc,
      _roCtx.m_roStorage,
      _roCtx.m_oActiveSpans,
      _roCtx.m_eEffectiveSimSpace,
      _roCtx.m_rm4WorldTransform,
      roDesc.m_uTextureBindlessIndex,
      static_cast<SGpuParticleRenderData*>(_roCtx.m_pTargetBuffer),
      uMaxOut);
}

bool BindPsyRenderModules(CParticleSystemAsset& _roAsset) noexcept
{
  const uint32_t uSetCount = _roAsset.GetSetCount();

  size_t uSpriteModuleCount = 0u;
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }
    for (const SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if (IsSpriteRenderModule(roMod))
      {
        ++uSpriteModuleCount;
      }
    }
  }

  if (uSpriteModuleCount == 0u)
  {
    return true;
  }

  constexpr size_t kSpriteBlockBytes =
      ((sizeof(SPsySpriteRenderModuleDesc) + sizeof(SPsyPayloadBlock16) - 1u) /
       sizeof(SPsyPayloadBlock16)) *
      sizeof(SPsyPayloadBlock16);
  const size_t uNeededBytes = uSpriteModuleCount * kSpriteBlockBytes;

  // Standalone invocation: reserve the payload arena if nothing has been compiled yet.
  // When invoked from BindDeclarativeModules(), capacity is already reserved for all modules.
  if (_roAsset.GetCompiledPayloadBytes() == 0u)
  {
    _roAsset.ReserveCompiledPayloadBytes(uNeededBytes);
  }

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    SParticleSetAssetDesc* pSet = _roAsset.GetMutableSet(uSetIdx);
    if ((pSet == nullptr) || pSet->m_vctDeclarativeModules.empty())
    {
      continue;
    }

    bool bHasDeclarativeSprite = false;
    for (const SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if (IsSpriteRenderModule(roMod))
      {
        bHasDeclarativeSprite = true;
        break;
      }
    }
    if (!bHasDeclarativeSprite)
    {
      continue;
    }

    pSet->m_vctRenderPackers.clear();
    for (const SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if (!IsSpriteRenderModule(roMod))
      {
        continue;
      }

      const SPsySpriteRenderModuleDesc oDesc = CompileSpriteRenderModuleDesc(roMod);
      const SPsySpriteRenderModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr)
      {
        return false;
      }
      pSet->m_vctRenderPackers.push_back(MakePsySpriteRenderBinding(pCompiled));
    }
  }

  return true;
}

} // namespace psy
