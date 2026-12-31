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

[[nodiscard]] EPsyBillboardMode ParseBillboardModeParam(const SPsyModuleParam& _roParam) noexcept
{
  if (_roParam.m_bIsString)
  {
    const std::string_view sv = _roParam.m_sStringValue;
    if ((sv == "CameraFacing") || (sv == "cameraFacing") || (sv == "Camera") || (sv == "ScreenAligned"))
    {
      return EPsyBillboardMode::CameraFacing;
    }
    if ((sv == "VelocityAligned") || (sv == "velocityAligned") || (sv == "Stretched") ||
        (sv == "stretched") || (sv == "VelocityStretched") || (sv == "Velocity"))
    {
      return EPsyBillboardMode::VelocityAligned;
    }
    if ((sv == "WorldAligned") || (sv == "worldAligned") || (sv == "World") || (sv == "Horizontal") || (sv == "XZ"))
    {
      return EPsyBillboardMode::WorldAligned;
    }
    if ((sv == "Axial") || (sv == "axial") || (sv == "AxisAligned") || (sv == "YAxis"))
    {
      return EPsyBillboardMode::Axial;
    }
    return EPsyBillboardMode::CameraFacing;
  }

  const uint32_t uMode = static_cast<uint32_t>(SanitizeNonNegative(_roParam.m_v4Value.m_fX, 0.0f));
  if (uMode <= static_cast<uint32_t>(EPsyBillboardMode::Axial))
  {
    return static_cast<EPsyBillboardMode>(uMode);
  }
  return EPsyBillboardMode::CameraFacing;
}

[[nodiscard]] EPsyProceduralShape ParseProceduralShapeParam(const SPsyModuleParam& _roParam) noexcept
{
  if (_roParam.m_bIsString)
  {
    const std::string_view sv = _roParam.m_sStringValue;
    if ((sv == "None") || (sv == "none") || sv.empty())
    {
      return EPsyProceduralShape::None;
    }
    if ((sv == "SoftCircle") || (sv == "softCircle") || (sv == "Circle") || (sv == "Disc") || (sv == "SoftDisc"))
    {
      return EPsyProceduralShape::SoftCircle;
    }
    if ((sv == "Ring") || (sv == "ring") || (sv == "Halo"))
    {
      return EPsyProceduralShape::Ring;
    }
    if ((sv == "Spark4Point") || (sv == "spark4Point") || (sv == "Spark") || (sv == "Flare") || (sv == "Star4"))
    {
      return EPsyProceduralShape::Spark4Point;
    }
    if ((sv == "NoiseDissolve") || (sv == "noiseDissolve") || (sv == "Dissolve") || (sv == "Noise"))
    {
      return EPsyProceduralShape::NoiseDissolve;
    }
    return EPsyProceduralShape::None;
  }

  const uint32_t uShape = static_cast<uint32_t>(SanitizeNonNegative(_roParam.m_v4Value.m_fX, 0.0f));
  if (uShape <= static_cast<uint32_t>(EPsyProceduralShape::NoiseDissolve))
  {
    return static_cast<EPsyProceduralShape>(uShape);
  }
  return EPsyProceduralShape::None;
}

void ApplyDefaultProceduralParams(SPsySpriteRenderModuleDesc& _roDesc) noexcept
{
  switch (_roDesc.m_eProceduralShape)
  {
    case EPsyProceduralShape::None:
      _roDesc.m_fProceduralParam0 = 0.5f;
      _roDesc.m_fProceduralParam1 = 1.0f;
      break;
    case EPsyProceduralShape::SoftCircle:
      _roDesc.m_fProceduralParam0 = 0.5f;  // softness
      _roDesc.m_fProceduralParam1 = 1.0f;  // outerRadius
      break;
    case EPsyProceduralShape::Ring:
      _roDesc.m_fProceduralParam0 = 0.55f; // innerRadius
      _roDesc.m_fProceduralParam1 = 0.08f; // edgeSoftness
      break;
    case EPsyProceduralShape::Spark4Point:
      _roDesc.m_fProceduralParam0 = 6.0f;  // sharpness
      _roDesc.m_fProceduralParam1 = 0.25f; // coreRadius
      break;
    case EPsyProceduralShape::NoiseDissolve:
      _roDesc.m_fProceduralParam0 = 0.35f; // dissolveThreshold
      _roDesc.m_fProceduralParam1 = 4.0f;  // noiseScale
      break;
  }
}

[[nodiscard]] SPsySpriteRenderModuleDesc CompileSpriteRenderModuleDesc(
    const SPsyModuleDesc& _roMod) noexcept
{
  SPsySpriteRenderModuleDesc oDesc{};

  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "blendMode"))
  {
    oDesc.m_eBlendMode = ParseBlendModeParam(*p);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "billboardMode"))
  {
    oDesc.m_eBillboardMode = ParseBillboardModeParam(*p);
  }
  else if (const SPsyModuleParam* pAlign = FindModuleParam(_roMod, "alignment"))
  {
    oDesc.m_eBillboardMode = ParseBillboardModeParam(*pAlign);
  }
  else if (const SPsyModuleParam* pBb = FindModuleParam(_roMod, "billboard"))
  {
    oDesc.m_eBillboardMode = ParseBillboardModeParam(*pBb);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "pivot"))
  {
    if (p->m_uComponentCount == 1u)
    {
      const float fP = IsFiniteFloat(p->m_v4Value.m_fX) ? p->m_v4Value.m_fX : 0.0f;
      oDesc.m_v2Pivot = core::math::Vec2(fP, fP);
    }
    else
    {
      oDesc.m_v2Pivot = core::math::Vec2(
          IsFiniteFloat(p->m_v4Value.m_fX) ? p->m_v4Value.m_fX : 0.0f,
          IsFiniteFloat(p->m_v4Value.m_fY) ? p->m_v4Value.m_fY : 0.0f);
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "alignmentAxis"))
  {
    oDesc.m_v3AlignmentAxis = SafeNormalizeVec3(
        core::math::Vec3(p->m_v4Value.m_fX, p->m_v4Value.m_fY, p->m_v4Value.m_fZ),
        core::math::Vec3::UnitY());
  }
  else if (const SPsyModuleParam* pAxis = FindModuleParam(_roMod, "axis"))
  {
    oDesc.m_v3AlignmentAxis = SafeNormalizeVec3(
        core::math::Vec3(pAxis->m_v4Value.m_fX, pAxis->m_v4Value.m_fY, pAxis->m_v4Value.m_fZ),
        core::math::Vec3::UnitY());
  }
  else if (const SPsyModuleParam* pNorm = FindModuleParam(_roMod, "planeNormal"))
  {
    oDesc.m_v3AlignmentAxis = SafeNormalizeVec3(
        core::math::Vec3(pNorm->m_v4Value.m_fX, pNorm->m_v4Value.m_fY, pNorm->m_v4Value.m_fZ),
        core::math::Vec3::UnitY());
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "velocityStretch"))
  {
    oDesc.m_fVelocityStretch = SanitizeNonNegative(p->m_v4Value.m_fX, 0.0f);
  }
  else if (const SPsyModuleParam* pStretch = FindModuleParam(_roMod, "stretchScale"))
  {
    oDesc.m_fVelocityStretch = SanitizeNonNegative(pStretch->m_v4Value.m_fX, 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "lit"))
  {
    oDesc.m_bLit = (p->m_v4Value.m_fX != 0.0f);
  }
  else if (const SPsyModuleParam* pLit = FindModuleParam(_roMod, "enableLighting"))
  {
    oDesc.m_bLit = (pLit->m_v4Value.m_fX != 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "lightingWrap"))
  {
    oDesc.m_fLightingWrap =
        IsFiniteFloat(p->m_v4Value.m_fX) ? std::clamp(p->m_v4Value.m_fX, 0.0f, 1.0f) : kPsyDefaultLightingWrap;
  }
  else if (const SPsyModuleParam* pWrap = FindModuleParam(_roMod, "wrapDiffuse"))
  {
    oDesc.m_fLightingWrap =
        IsFiniteFloat(pWrap->m_v4Value.m_fX) ? std::clamp(pWrap->m_v4Value.m_fX, 0.0f, 1.0f) : kPsyDefaultLightingWrap;
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "proceduralShape"))
  {
    oDesc.m_eProceduralShape = ParseProceduralShapeParam(*p);
  }
  else if (const SPsyModuleParam* pShape = FindModuleParam(_roMod, "shape"))
  {
    oDesc.m_eProceduralShape = ParseProceduralShapeParam(*pShape);
  }
  else if (const SPsyModuleParam* pProc = FindModuleParam(_roMod, "procedural"))
  {
    oDesc.m_eProceduralShape = ParseProceduralShapeParam(*pProc);
  }
  ApplyDefaultProceduralParams(oDesc);

  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "proceduralParam0"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam0 = p->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pSoft = FindModuleParam(_roMod, "softness"))
  {
    if (IsFiniteFloat(pSoft->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam0 = pSoft->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pInner = FindModuleParam(_roMod, "innerRadius"))
  {
    if (IsFiniteFloat(pInner->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam0 = pInner->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pSharp = FindModuleParam(_roMod, "sharpness"))
  {
    if (IsFiniteFloat(pSharp->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam0 = pSharp->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pDissolve = FindModuleParam(_roMod, "dissolveThreshold"))
  {
    if (IsFiniteFloat(pDissolve->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam0 = pDissolve->m_v4Value.m_fX;
    }
  }

  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "proceduralParam1"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam1 = p->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pOuter = FindModuleParam(_roMod, "outerRadius"))
  {
    if (IsFiniteFloat(pOuter->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam1 = pOuter->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pEdge = FindModuleParam(_roMod, "edgeSoftness"))
  {
    if (IsFiniteFloat(pEdge->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam1 = pEdge->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pCore = FindModuleParam(_roMod, "coreRadius"))
  {
    if (IsFiniteFloat(pCore->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam1 = pCore->m_v4Value.m_fX;
    }
  }
  else if (const SPsyModuleParam* pNoise = FindModuleParam(_roMod, "noiseScale"))
  {
    if (IsFiniteFloat(pNoise->m_v4Value.m_fX))
    {
      oDesc.m_fProceduralParam1 = pNoise->m_v4Value.m_fX;
    }
  }

  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "flipbookGrid"))
  {
    if (p->m_uComponentCount >= 2u)
    {
      oDesc.m_uFlipbookColumns = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f)));
      oDesc.m_uFlipbookRows = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fY, 1.0f)));
    }
  }
  else if (const SPsyModuleParam* pSubGrid = FindModuleParam(_roMod, "subUvGrid"))
  {
    if (pSubGrid->m_uComponentCount >= 2u)
    {
      oDesc.m_uFlipbookColumns = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(pSubGrid->m_v4Value.m_fX, 1.0f)));
      oDesc.m_uFlipbookRows = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(pSubGrid->m_v4Value.m_fY, 1.0f)));
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "flipbookColumns"))
  {
    oDesc.m_uFlipbookColumns = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f)));
  }
  else if (const SPsyModuleParam* pCols = FindModuleParam(_roMod, "columns"))
  {
    oDesc.m_uFlipbookColumns = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(pCols->m_v4Value.m_fX, 1.0f)));
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "flipbookRows"))
  {
    oDesc.m_uFlipbookRows = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f)));
  }
  else if (const SPsyModuleParam* pRows = FindModuleParam(_roMod, "rows"))
  {
    oDesc.m_uFlipbookRows = std::max(1u, static_cast<uint32_t>(SanitizeNonNegative(pRows->m_v4Value.m_fX, 1.0f)));
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "frameBlending"))
  {
    oDesc.m_fFrameBlending =
        IsFiniteFloat(p->m_v4Value.m_fX) ? std::clamp(p->m_v4Value.m_fX, 0.0f, 1.0f) : 0.0f;
  }
  else if (const SPsyModuleParam* pFb = FindModuleParam(_roMod, "flipbookBlending"))
  {
    oDesc.m_fFrameBlending =
        IsFiniteFloat(pFb->m_v4Value.m_fX) ? std::clamp(pFb->m_v4Value.m_fX, 0.0f, 1.0f) : 0.0f;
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
  const float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  const float* pfRoll = roStore.GetFloat(EBuiltInChannel::Roll);
  const float* pfSubUvFrame = roStore.GetFloat(EBuiltInChannel::SubUvFrame);

  const float* pfColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pfColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pfColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pfColorA = roStore.GetFloat(EBuiltInChannel::ColorA);

  const float* pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  const float* pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);

  const bool bSoftActive = _roModuleDesc.IsSoftParticlesActive();
  const bool bFlipbookActive = _roModuleDesc.IsFlipbookActive();
  const uint32_t uRenderFlags = PackGpuParticleRenderFlags(
      _roModuleDesc.m_eBlendMode,
      bSoftActive,
      _roModuleDesc.m_bLit,
      bFlipbookActive,
      _roModuleDesc.m_eBillboardMode,
      _roModuleDesc.m_eProceduralShape);
  const uint32_t uAuxData0 =
      _roModuleDesc.m_bLit ? PackPsyLightingWrapAux(_roModuleDesc.m_fLightingWrap) : 0u;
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
  const float fVelStretch = SanitizeNonNegative(_roModuleDesc.m_fVelocityStretch, 0.0f);
  const core::math::Vec4 v4BaseUvRect = _roModuleDesc.m_v4UvRect;
  const uint32_t uTexIdx =
      (_uResolvedBindlessTexIndex != render::kInvalidBindlessIndex)
          ? _uResolvedBindlessTexIndex
          : _roModuleDesc.m_uTextureBindlessIndex;

  const uint32_t uFlipCols = std::max(1u, _roModuleDesc.m_uFlipbookColumns);
  const uint32_t uFlipRows = std::max(1u, _roModuleDesc.m_uFlipbookRows);
  const uint32_t uTotalFlipCells = uFlipCols * uFlipRows;
  const float fInvFlipCols = 1.0f / static_cast<float>(uFlipCols);
  const float fInvFlipRows = 1.0f / static_cast<float>(uFlipRows);
  const float fFrameBlending =
      IsFiniteFloat(_roModuleDesc.m_fFrameBlending)
          ? std::clamp(_roModuleDesc.m_fFrameBlending, 0.0f, 1.0f)
          : 0.0f;

  const core::math::Vec3 v3ModuleAxis =
      SafeNormalizeVec3(_roModuleDesc.m_v3AlignmentAxis, core::math::Vec3::UnitY());
  const core::math::Vec4 v4PivotAndProc(
      IsFiniteFloat(_roModuleDesc.m_v2Pivot.m_fX) ? _roModuleDesc.m_v2Pivot.m_fX : 0.0f,
      IsFiniteFloat(_roModuleDesc.m_v2Pivot.m_fY) ? _roModuleDesc.m_v2Pivot.m_fY : 0.0f,
      IsFiniteFloat(_roModuleDesc.m_fProceduralParam0) ? _roModuleDesc.m_fProceduralParam0 : 0.5f,
      IsFiniteFloat(_roModuleDesc.m_fProceduralParam1) ? _roModuleDesc.m_fProceduralParam1 : 1.0f);

  const bool bLocalSpace = (_eEffectiveSimSpace == ESimulationSpace::Local);
  const bool bVelocityAligned = (_roModuleDesc.m_eBillboardMode == EPsyBillboardMode::VelocityAligned);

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

      core::math::Vec3 v3AxisOrVel = v3ModuleAxis;
      float fExtraVelLength = 0.0f;
      if (bVelocityAligned)
      {
        core::math::Vec3 v3Vel(
            (pfVelX != nullptr && IsFiniteFloat(pfVelX[uSlot])) ? pfVelX[uSlot] : 0.0f,
            (pfVelY != nullptr && IsFiniteFloat(pfVelY[uSlot])) ? pfVelY[uSlot] : 0.0f,
            (pfVelZ != nullptr && IsFiniteFloat(pfVelZ[uSlot])) ? pfVelZ[uSlot] : 0.0f);
        if (bLocalSpace)
        {
          v3Vel = _rm4WorldTransform.TransformDirection(v3Vel);
        }
        v3AxisOrVel = v3Vel;
        if (fVelStretch > 0.0f)
        {
          const float fSpeedSq = v3Vel.LengthSquared();
          if (fSpeedSq > 1e-10f)
          {
            fExtraVelLength = std::sqrt(fSpeedSq) * fVelStretch;
          }
        }
      }

      const float fRoll =
          ((pfRoll != nullptr) && IsFiniteFloat(pfRoll[uSlot])) ? pfRoll[uSlot] : 0.0f;

      const float fRawSizeX = (pfSizeX != nullptr) ? pfSizeX[uSlot] : 1.0f;
      const float fRawSizeY =
          (pfSizeY != nullptr) ? pfSizeY[uSlot] : ((pfSizeX != nullptr) ? pfSizeX[uSlot] : 1.0f);
      const float fFinalSizeX = SanitizeNonNegative(fRawSizeX * fScaleX, 0.0f);
      const float fFinalSizeY = SanitizeNonNegative((fRawSizeY * fScaleY) + fExtraVelLength, 0.0f);

      core::math::Vec4 v4Uv0 = v4BaseUvRect;
      core::math::Vec4 v4Uv1 = v4BaseUvRect;
      float fBlendWeight = 0.0f;
      if (bFlipbookActive)
      {
        const float fRawFrame =
            ((pfSubUvFrame != nullptr) && IsFiniteFloat(pfSubUvFrame[uSlot]) && (pfSubUvFrame[uSlot] >= 0.0f))
                ? pfSubUvFrame[uSlot]
                : 0.0f;
        const float fFloorFrame = std::floor(fRawFrame);
        const uint32_t uFrame0 = static_cast<uint32_t>(fFloorFrame) % uTotalFlipCells;
        const uint32_t uFrame1 = (uFrame0 + 1u) % uTotalFlipCells;

        const uint32_t uCol0 = uFrame0 % uFlipCols;
        const uint32_t uRow0 = uFrame0 / uFlipCols;
        const uint32_t uCol1 = uFrame1 % uFlipCols;
        const uint32_t uRow1 = uFrame1 / uFlipCols;

        const float fCellScaleU = fInvFlipCols * v4BaseUvRect.m_fZ;
        const float fCellScaleV = fInvFlipRows * v4BaseUvRect.m_fW;

        v4Uv0 = core::math::Vec4(
            v4BaseUvRect.m_fX + (static_cast<float>(uCol0) * fCellScaleU),
            v4BaseUvRect.m_fY + (static_cast<float>(uRow0) * fCellScaleV),
            fCellScaleU,
            fCellScaleV);
        v4Uv1 = core::math::Vec4(
            v4BaseUvRect.m_fX + (static_cast<float>(uCol1) * fCellScaleU),
            v4BaseUvRect.m_fY + (static_cast<float>(uRow1) * fCellScaleV),
            fCellScaleU,
            fCellScaleV);

        const float fFrac = std::clamp(fRawFrame - fFloorFrame, 0.0f, 1.0f);
        fBlendWeight = std::clamp(fFrac * fFrameBlending, 0.0f, 1.0f);
      }

      SGpuParticleRenderData& roOut = _pOutBuffer[uWritten++];
      roOut.m_v4PositionAndRoll = core::math::Vec4(v3Pos.m_fX, v3Pos.m_fY, v3Pos.m_fZ, fRoll);
      roOut.m_v4Color = core::math::Vec4(fFinalR, fFinalG, fFinalB, fFinalA);
      roOut.m_v4SizeAndFade = core::math::Vec4(fFinalSizeX, fFinalSizeY, fSoftFadeDist, fAlphaCutoff);
      roOut.m_v4UvRect = v4Uv0;
      roOut.m_uTextureIndex = uTexIdx;
      roOut.m_uRenderFlags = uRenderFlags;
      roOut.m_uAuxData0 = uAuxData0;
      roOut.m_uParticleId = (puParticleId != nullptr) ? puParticleId[uSlot] : 0u;
      roOut.m_v4AxisAndBlend = core::math::Vec4(
          v3AxisOrVel.m_fX,
          v3AxisOrVel.m_fY,
          v3AxisOrVel.m_fZ,
          fBlendWeight);
      roOut.m_v4UvRectNext = v4Uv1;
      roOut.m_v4PivotAndProcParams = v4PivotAndProc;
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
