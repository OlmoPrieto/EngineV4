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

[[nodiscard]] inline bool IsMeshRenderModule(const SPsyModuleDesc& _roMod) noexcept
{
  return (_roMod.m_eStage == EPsyModuleStage::Render) &&
         ((_roMod.m_sType == "Mesh") || (_roMod.m_sType == "RenderMesh"));
}

[[nodiscard]] inline bool IsRibbonRenderModule(const SPsyModuleDesc& _roMod) noexcept
{
  return (_roMod.m_eStage == EPsyModuleStage::Render) &&
         ((_roMod.m_sType == "Ribbon") || (_roMod.m_sType == "RenderRibbon"));
}

[[nodiscard]] inline bool IsAnyKnownRenderModule(const SPsyModuleDesc& _roMod) noexcept
{
  return IsSpriteRenderModule(_roMod) || IsMeshRenderModule(_roMod) || IsRibbonRenderModule(_roMod);
}

[[nodiscard]] constexpr size_t AlignPayloadSize16Local(size_t _uBytes) noexcept
{
  return ((_uBytes + sizeof(SPsyPayloadBlock16) - 1u) / sizeof(SPsyPayloadBlock16)) *
         sizeof(SPsyPayloadBlock16);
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

[[nodiscard]] EPsySortMode ParseSortModeParam(const SPsyModuleParam& _roParam) noexcept
{
  if (_roParam.m_bIsString)
  {
    const std::string_view sv = _roParam.m_sStringValue;
    if ((sv == "Auto") || (sv == "auto"))
    {
      return EPsySortMode::Auto;
    }
    if ((sv == "None") || (sv == "none") || (sv == "Off") || (sv == "Disabled"))
    {
      return EPsySortMode::None;
    }
    if ((sv == "BackToFront") || (sv == "backToFront") || (sv == "Distance") || (sv == "Always"))
    {
      return EPsySortMode::BackToFront;
    }
    return EPsySortMode::Auto;
  }

  const uint32_t uMode = static_cast<uint32_t>(SanitizeNonNegative(_roParam.m_v4Value.m_fX, 0.0f));
  if (uMode <= static_cast<uint32_t>(EPsySortMode::BackToFront))
  {
    return static_cast<EPsySortMode>(uMode);
  }
  return EPsySortMode::Auto;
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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortMode"))
  {
    oDesc.m_eSortMode = ParseSortModeParam(*p);
  }
  else if (const SPsyModuleParam* pSort = FindModuleParam(_roMod, "sortParticles"))
  {
    oDesc.m_eSortMode = (pSort->m_v4Value.m_fX != 0.0f) ? EPsySortMode::BackToFront : EPsySortMode::None;
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortPriority"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_iSortPriority = static_cast<int32_t>(std::lround(p->m_v4Value.m_fX));
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortBias"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_fSortBias = p->m_v4Value.m_fX;
    }
  }

  if (_roMod.m_bHasCutoutConfig)
  {
    oDesc.m_oCutout = _roMod.m_oCutout;
    if (oDesc.m_oCutout.IsCustom())
    {
      oDesc.m_uIndexCountPerSprite = oDesc.m_oCutout.GetIndexCount();
    }
  }

  return oDesc;
}

[[nodiscard]] SPsyMeshRenderModuleDesc CompileMeshRenderModuleDesc(
    const SPsyModuleDesc& _roMod) noexcept
{
  SPsyMeshRenderModuleDesc oDesc{};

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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "scaleMultiplier"))
  {
    if (p->m_uComponentCount == 1u)
    {
      const float fS = SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f);
      oDesc.m_v3ScaleMultiplier = core::math::Vec3(fS, fS, fS);
    }
    else
    {
      oDesc.m_v3ScaleMultiplier = core::math::Vec3(
          SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f),
          SanitizeNonNegative(p->m_v4Value.m_fY, 1.0f),
          (p->m_uComponentCount >= 3u) ? SanitizeNonNegative(p->m_v4Value.m_fZ, 1.0f) : 1.0f);
    }
  }
  else if (const SPsyModuleParam* pScale = FindModuleParam(_roMod, "sizeScale"))
  {
    if (pScale->m_uComponentCount == 1u)
    {
      const float fS = SanitizeNonNegative(pScale->m_v4Value.m_fX, 1.0f);
      oDesc.m_v3ScaleMultiplier = core::math::Vec3(fS, fS, fS);
    }
    else
    {
      oDesc.m_v3ScaleMultiplier = core::math::Vec3(
          SanitizeNonNegative(pScale->m_v4Value.m_fX, 1.0f),
          SanitizeNonNegative(pScale->m_v4Value.m_fY, 1.0f),
          (pScale->m_uComponentCount >= 3u) ? SanitizeNonNegative(pScale->m_v4Value.m_fZ, 1.0f) : 1.0f);
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "meshPath"))
  {
    if (p->m_bIsString)
    {
      oDesc.SetMeshPath(p->m_sStringValue);
    }
  }
  else if (const SPsyModuleParam* pMesh = FindModuleParam(_roMod, "mesh"))
  {
    if (pMesh->m_bIsString)
    {
      oDesc.SetMeshPath(pMesh->m_sStringValue);
    }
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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "submeshIndex"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX) && (p->m_v4Value.m_fX >= 0.0f))
    {
      oDesc.m_uSubmeshIndex = static_cast<uint32_t>(p->m_v4Value.m_fX);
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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "metallic"))
  {
    oDesc.m_fMetallic =
        IsFiniteFloat(p->m_v4Value.m_fX) ? std::clamp(p->m_v4Value.m_fX, 0.0f, 1.0f) : 0.0f;
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "roughness"))
  {
    oDesc.m_fRoughness =
        IsFiniteFloat(p->m_v4Value.m_fX) ? std::clamp(p->m_v4Value.m_fX, 0.04f, 1.0f) : 0.5f;
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "lightingWrap"))
  {
    oDesc.m_fLightingWrap =
        IsFiniteFloat(p->m_v4Value.m_fX) ? std::clamp(p->m_v4Value.m_fX, 0.0f, 1.0f) : kPsyDefaultLightingWrap;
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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "lit"))
  {
    oDesc.m_bLit = (p->m_v4Value.m_fX != 0.0f);
  }
  else if (const SPsyModuleParam* pLit = FindModuleParam(_roMod, "enableLighting"))
  {
    oDesc.m_bLit = (pLit->m_v4Value.m_fX != 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "orientToVelocity"))
  {
    oDesc.m_bOrientToVelocity = (p->m_v4Value.m_fX != 0.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortMode"))
  {
    oDesc.m_eSortMode = ParseSortModeParam(*p);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortPriority"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_iSortPriority = static_cast<int32_t>(std::lround(p->m_v4Value.m_fX));
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortBias"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_fSortBias = p->m_v4Value.m_fX;
    }
  }

  return oDesc;
}

[[nodiscard]] SPsyRibbonRenderModuleDesc CompileRibbonRenderModuleDesc(
    const SPsyModuleDesc& _roMod) noexcept
{
  SPsyRibbonRenderModuleDesc oDesc{};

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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "widthScale"))
  {
    oDesc.m_fWidthScale = SanitizeNonNegative(p->m_v4Value.m_fX, 1.0f);
  }
  else if (const SPsyModuleParam* pW = FindModuleParam(_roMod, "width"))
  {
    oDesc.m_fWidthScale = SanitizeNonNegative(pW->m_v4Value.m_fX, 1.0f);
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "minWidth"))
  {
    oDesc.m_fMinWidth = SanitizeNonNegative(p->m_v4Value.m_fX, 0.0f);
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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "uvScale"))
  {
    if (p->m_uComponentCount == 1u)
    {
      oDesc.m_fUvScaleU = IsFiniteFloat(p->m_v4Value.m_fX) ? p->m_v4Value.m_fX : 1.0f;
    }
    else
    {
      oDesc.m_fUvScaleU = IsFiniteFloat(p->m_v4Value.m_fX) ? p->m_v4Value.m_fX : 1.0f;
      oDesc.m_fUvScaleV = IsFiniteFloat(p->m_v4Value.m_fY) ? p->m_v4Value.m_fY : 1.0f;
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "uvOffset"))
  {
    if (p->m_uComponentCount == 1u)
    {
      oDesc.m_fUvOffsetU = IsFiniteFloat(p->m_v4Value.m_fX) ? p->m_v4Value.m_fX : 0.0f;
    }
    else
    {
      oDesc.m_fUvOffsetU = IsFiniteFloat(p->m_v4Value.m_fX) ? p->m_v4Value.m_fX : 0.0f;
      oDesc.m_fUvOffsetV = IsFiniteFloat(p->m_v4Value.m_fY) ? p->m_v4Value.m_fY : 0.0f;
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "tileUvByDistance"))
  {
    oDesc.m_bTileUvByDistance = (p->m_v4Value.m_fX != 0.0f);
  }
  else if (const SPsyModuleParam* pTile = FindModuleParam(_roMod, "uvTiling"))
  {
    oDesc.m_bTileUvByDistance = (pTile->m_v4Value.m_fX != 0.0f);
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
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortPriority"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_iSortPriority = static_cast<int32_t>(std::lround(p->m_v4Value.m_fX));
    }
  }
  if (const SPsyModuleParam* p = FindModuleParam(_roMod, "sortBias"))
  {
    if (IsFiniteFloat(p->m_v4Value.m_fX))
    {
      oDesc.m_fSortBias = p->m_v4Value.m_fX;
    }
  }

  return oDesc;
}

// Shared immutable packing state precomputed once per PackPsySpriteParticles* call (zero heap allocs).
struct SSpritePackState
{
  const uint32_t* m_puFlags = nullptr;
  const uint32_t* m_puParticleId = nullptr;
  const float* m_pfPosX = nullptr;
  const float* m_pfPosY = nullptr;
  const float* m_pfPosZ = nullptr;
  const float* m_pfVelX = nullptr;
  const float* m_pfVelY = nullptr;
  const float* m_pfVelZ = nullptr;
  const float* m_pfRoll = nullptr;
  const float* m_pfSubUvFrame = nullptr;
  const float* m_pfColorR = nullptr;
  const float* m_pfColorG = nullptr;
  const float* m_pfColorB = nullptr;
  const float* m_pfColorA = nullptr;
  const float* m_pfSizeX = nullptr;
  const float* m_pfSizeY = nullptr;

  core::math::Mat4 m_m4WorldTransform = core::math::Mat4::Identity();
  core::math::Vec4 m_v4BaseUvRect = core::math::Vec4(0.0f, 0.0f, 1.0f, 1.0f);
  core::math::Vec4 m_v4PivotAndProc = core::math::Vec4(0.0f, 0.0f, 0.5f, 1.0f);
  core::math::Vec3 m_v3ModuleAxis = core::math::Vec3::UnitY();

  uint32_t m_uRenderFlags = 0u;
  uint32_t m_uAuxData0 = 0u;
  uint32_t m_uTexIdx = render::kInvalidBindlessIndex;
  uint32_t m_uFlipCols = 1u;
  uint32_t m_uTotalFlipCells = 1u;

  float m_fSoftFadeDist = 0.0f;
  float m_fAlphaCutoff = 0.5f;
  float m_fTintR = 1.0f;
  float m_fTintG = 1.0f;
  float m_fTintB = 1.0f;
  float m_fTintA = 1.0f;
  float m_fScaleX = 1.0f;
  float m_fScaleY = 1.0f;
  float m_fVelStretch = 0.0f;
  float m_fInvFlipCols = 1.0f;
  float m_fInvFlipRows = 1.0f;
  float m_fFrameBlending = 0.0f;

  bool m_bFlipbookActive = false;
  bool m_bLocalSpace = false;
  bool m_bVelocityAligned = false;
};

[[nodiscard]] bool InitSpritePackState(
    const SPsySpriteRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    uint16_t _uCutoutIndex,
    SSpritePackState& _roState) noexcept
{
  const float fTintA =
      IsFiniteFloat(_roModuleDesc.m_v4ColorTint.m_fW)
          ? std::clamp(_roModuleDesc.m_v4ColorTint.m_fW, 0.0f, 1.0f)
          : 1.0f;
  if (fTintA <= 0.0f)
  {
    return false;
  }

  const CChannelStore& roStore = _roStorage.GetStore();
  _roState.m_puFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  _roState.m_puParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);
  _roState.m_pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  _roState.m_pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  _roState.m_pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  _roState.m_pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  _roState.m_pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  _roState.m_pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  _roState.m_pfRoll = roStore.GetFloat(EBuiltInChannel::Roll);
  _roState.m_pfSubUvFrame = roStore.GetFloat(EBuiltInChannel::SubUvFrame);
  _roState.m_pfColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  _roState.m_pfColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  _roState.m_pfColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  _roState.m_pfColorA = roStore.GetFloat(EBuiltInChannel::ColorA);
  _roState.m_pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  _roState.m_pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);

  const bool bSoftActive = _roModuleDesc.IsSoftParticlesActive();
  const bool bFlipbookActive = _roModuleDesc.IsFlipbookActive();

  _roState.m_m4WorldTransform = _rm4WorldTransform;
  _roState.m_v4BaseUvRect = _roModuleDesc.m_v4UvRect;
  _roState.m_v3ModuleAxis = SafeNormalizeVec3(_roModuleDesc.m_v3AlignmentAxis, core::math::Vec3::UnitY());
  _roState.m_v4PivotAndProc = core::math::Vec4(
      IsFiniteFloat(_roModuleDesc.m_v2Pivot.m_fX) ? _roModuleDesc.m_v2Pivot.m_fX : 0.0f,
      IsFiniteFloat(_roModuleDesc.m_v2Pivot.m_fY) ? _roModuleDesc.m_v2Pivot.m_fY : 0.0f,
      IsFiniteFloat(_roModuleDesc.m_fProceduralParam0) ? _roModuleDesc.m_fProceduralParam0 : 0.5f,
      IsFiniteFloat(_roModuleDesc.m_fProceduralParam1) ? _roModuleDesc.m_fProceduralParam1 : 1.0f);

  _roState.m_uRenderFlags = PackGpuParticleRenderFlags(
      _roModuleDesc.m_eBlendMode,
      bSoftActive,
      _roModuleDesc.m_bLit,
      bFlipbookActive,
      _roModuleDesc.m_eBillboardMode,
      _roModuleDesc.m_eProceduralShape);
  _roState.m_uAuxData0 = PackPsyAuxData0(_roModuleDesc.m_bLit, _roModuleDesc.m_fLightingWrap, _uCutoutIndex);
  _roState.m_uTexIdx =
      (_uResolvedBindlessTexIndex != render::kInvalidBindlessIndex)
          ? _uResolvedBindlessTexIndex
          : _roModuleDesc.m_uTextureBindlessIndex;

  const uint32_t uFlipCols = std::max(1u, _roModuleDesc.m_uFlipbookColumns);
  const uint32_t uFlipRows = std::max(1u, _roModuleDesc.m_uFlipbookRows);
  _roState.m_uFlipCols = uFlipCols;
  _roState.m_uTotalFlipCells = uFlipCols * uFlipRows;
  _roState.m_fInvFlipCols = 1.0f / static_cast<float>(uFlipCols);
  _roState.m_fInvFlipRows = 1.0f / static_cast<float>(uFlipRows);
  _roState.m_fFrameBlending =
      IsFiniteFloat(_roModuleDesc.m_fFrameBlending)
          ? std::clamp(_roModuleDesc.m_fFrameBlending, 0.0f, 1.0f)
          : 0.0f;

  _roState.m_fSoftFadeDist =
      bSoftActive ? SanitizeNonNegative(_roModuleDesc.m_fSoftFadeDistance, 0.0f) : 0.0f;
  _roState.m_fAlphaCutoff =
      IsFiniteFloat(_roModuleDesc.m_fAlphaCutoff)
          ? std::clamp(_roModuleDesc.m_fAlphaCutoff, 0.0f, 1.0f)
          : 0.5f;
  _roState.m_fTintR = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fX, 1.0f);
  _roState.m_fTintG = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fY, 1.0f);
  _roState.m_fTintB = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fZ, 1.0f);
  _roState.m_fTintA = fTintA;
  _roState.m_fScaleX = SanitizeNonNegative(_roModuleDesc.m_v2SizeScale.m_fX, 1.0f);
  _roState.m_fScaleY = SanitizeNonNegative(_roModuleDesc.m_v2SizeScale.m_fY, 1.0f);
  _roState.m_fVelStretch = SanitizeNonNegative(_roModuleDesc.m_fVelocityStretch, 0.0f);

  _roState.m_bFlipbookActive = bFlipbookActive;
  _roState.m_bLocalSpace = (_eEffectiveSimSpace == ESimulationSpace::Local);
  _roState.m_bVelocityAligned = (_roModuleDesc.m_eBillboardMode == EPsyBillboardMode::VelocityAligned);
  return true;
}

[[nodiscard]] inline bool IsSlotVisible(const SSpritePackState& _roState, uint32_t _uSlot) noexcept
{
  if (_roState.m_puFlags != nullptr)
  {
    const uint32_t uFlags = _roState.m_puFlags[_uSlot];
    if (((uFlags & kParticleFlagHiddenDead) != 0u) || ((uFlags & kParticleFlagVisible) == 0u))
    {
      return false;
    }
  }
  const float fRawA = (_roState.m_pfColorA != nullptr) ? _roState.m_pfColorA[_uSlot] : 1.0f;
  if (!IsFiniteFloat(fRawA) || (fRawA <= 0.0f))
  {
    return false;
  }
  return (std::clamp(fRawA * _roState.m_fTintA, 0.0f, 1.0f) > 0.0f);
}

[[nodiscard]] inline core::math::Vec3 ReadSlotWorldPosition(
    const SSpritePackState& _roState,
    uint32_t _uSlot) noexcept
{
  core::math::Vec3 v3Pos(
      (_roState.m_pfPosX != nullptr && IsFiniteFloat(_roState.m_pfPosX[_uSlot])) ? _roState.m_pfPosX[_uSlot] : 0.0f,
      (_roState.m_pfPosY != nullptr && IsFiniteFloat(_roState.m_pfPosY[_uSlot])) ? _roState.m_pfPosY[_uSlot] : 0.0f,
      (_roState.m_pfPosZ != nullptr && IsFiniteFloat(_roState.m_pfPosZ[_uSlot])) ? _roState.m_pfPosZ[_uSlot] : 0.0f);
  if (_roState.m_bLocalSpace)
  {
    v3Pos = _roState.m_m4WorldTransform.TransformPoint(v3Pos);
  }
  return v3Pos;
}

inline void PackSingleSpriteSlot(
    const SSpritePackState& _roState,
    uint32_t _uSlot,
    SGpuParticleRenderData& _roOut) noexcept
{
  const float fRawA = (_roState.m_pfColorA != nullptr) ? _roState.m_pfColorA[_uSlot] : 1.0f;
  const float fFinalA = std::clamp(fRawA * _roState.m_fTintA, 0.0f, 1.0f);
  const float fFinalR =
      SanitizeNonNegative(((_roState.m_pfColorR != nullptr) ? _roState.m_pfColorR[_uSlot] : 1.0f) * _roState.m_fTintR, 0.0f);
  const float fFinalG =
      SanitizeNonNegative(((_roState.m_pfColorG != nullptr) ? _roState.m_pfColorG[_uSlot] : 1.0f) * _roState.m_fTintG, 0.0f);
  const float fFinalB =
      SanitizeNonNegative(((_roState.m_pfColorB != nullptr) ? _roState.m_pfColorB[_uSlot] : 1.0f) * _roState.m_fTintB, 0.0f);

  const core::math::Vec3 v3Pos = ReadSlotWorldPosition(_roState, _uSlot);

  core::math::Vec3 v3AxisOrVel = _roState.m_v3ModuleAxis;
  float fExtraVelLength = 0.0f;
  if (_roState.m_bVelocityAligned)
  {
    core::math::Vec3 v3Vel(
        (_roState.m_pfVelX != nullptr && IsFiniteFloat(_roState.m_pfVelX[_uSlot])) ? _roState.m_pfVelX[_uSlot] : 0.0f,
        (_roState.m_pfVelY != nullptr && IsFiniteFloat(_roState.m_pfVelY[_uSlot])) ? _roState.m_pfVelY[_uSlot] : 0.0f,
        (_roState.m_pfVelZ != nullptr && IsFiniteFloat(_roState.m_pfVelZ[_uSlot])) ? _roState.m_pfVelZ[_uSlot] : 0.0f);
    if (_roState.m_bLocalSpace)
    {
      v3Vel = _roState.m_m4WorldTransform.TransformDirection(v3Vel);
    }
    v3AxisOrVel = v3Vel;
    if (_roState.m_fVelStretch > 0.0f)
    {
      const float fSpeedSq = v3Vel.LengthSquared();
      if (fSpeedSq > 1e-10f)
      {
        fExtraVelLength = std::sqrt(fSpeedSq) * _roState.m_fVelStretch;
      }
    }
  }

  const float fRoll =
      ((_roState.m_pfRoll != nullptr) && IsFiniteFloat(_roState.m_pfRoll[_uSlot])) ? _roState.m_pfRoll[_uSlot] : 0.0f;

  const float fRawSizeX = (_roState.m_pfSizeX != nullptr) ? _roState.m_pfSizeX[_uSlot] : 1.0f;
  const float fRawSizeY =
      (_roState.m_pfSizeY != nullptr)
          ? _roState.m_pfSizeY[_uSlot]
          : ((_roState.m_pfSizeX != nullptr) ? _roState.m_pfSizeX[_uSlot] : 1.0f);
  const float fFinalSizeX = SanitizeNonNegative(fRawSizeX * _roState.m_fScaleX, 0.0f);
  const float fFinalSizeY = SanitizeNonNegative((fRawSizeY * _roState.m_fScaleY) + fExtraVelLength, 0.0f);

  core::math::Vec4 v4Uv0 = _roState.m_v4BaseUvRect;
  core::math::Vec4 v4Uv1 = _roState.m_v4BaseUvRect;
  float fBlendWeight = 0.0f;
  if (_roState.m_bFlipbookActive)
  {
    const float fRawFrame =
        ((_roState.m_pfSubUvFrame != nullptr) &&
         IsFiniteFloat(_roState.m_pfSubUvFrame[_uSlot]) &&
         (_roState.m_pfSubUvFrame[_uSlot] >= 0.0f))
            ? _roState.m_pfSubUvFrame[_uSlot]
            : 0.0f;
    const float fFloorFrame = std::floor(fRawFrame);
    const uint32_t uFrame0 = static_cast<uint32_t>(fFloorFrame) % _roState.m_uTotalFlipCells;
    const uint32_t uFrame1 = (uFrame0 + 1u) % _roState.m_uTotalFlipCells;

    const uint32_t uCol0 = uFrame0 % _roState.m_uFlipCols;
    const uint32_t uRow0 = uFrame0 / _roState.m_uFlipCols;
    const uint32_t uCol1 = uFrame1 % _roState.m_uFlipCols;
    const uint32_t uRow1 = uFrame1 / _roState.m_uFlipCols;

    const float fCellScaleU = _roState.m_fInvFlipCols * _roState.m_v4BaseUvRect.m_fZ;
    const float fCellScaleV = _roState.m_fInvFlipRows * _roState.m_v4BaseUvRect.m_fW;

    v4Uv0 = core::math::Vec4(
        _roState.m_v4BaseUvRect.m_fX + (static_cast<float>(uCol0) * fCellScaleU),
        _roState.m_v4BaseUvRect.m_fY + (static_cast<float>(uRow0) * fCellScaleV),
        fCellScaleU,
        fCellScaleV);
    v4Uv1 = core::math::Vec4(
        _roState.m_v4BaseUvRect.m_fX + (static_cast<float>(uCol1) * fCellScaleU),
        _roState.m_v4BaseUvRect.m_fY + (static_cast<float>(uRow1) * fCellScaleV),
        fCellScaleU,
        fCellScaleV);

    const float fFrac = std::clamp(fRawFrame - fFloorFrame, 0.0f, 1.0f);
    fBlendWeight = std::clamp(fFrac * _roState.m_fFrameBlending, 0.0f, 1.0f);
  }

  _roOut.m_v4PositionAndRoll = core::math::Vec4(v3Pos.m_fX, v3Pos.m_fY, v3Pos.m_fZ, fRoll);
  _roOut.m_v4Color = core::math::Vec4(fFinalR, fFinalG, fFinalB, fFinalA);
  _roOut.m_v4SizeAndFade = core::math::Vec4(fFinalSizeX, fFinalSizeY, _roState.m_fSoftFadeDist, _roState.m_fAlphaCutoff);
  _roOut.m_v4UvRect = v4Uv0;
  _roOut.m_uTextureIndex = _roState.m_uTexIdx;
  _roOut.m_uRenderFlags = _roState.m_uRenderFlags;
  _roOut.m_uAuxData0 = _roState.m_uAuxData0;
  _roOut.m_uParticleId = (_roState.m_puParticleId != nullptr) ? _roState.m_puParticleId[_uSlot] : 0u;
  _roOut.m_v4AxisAndBlend = core::math::Vec4(
      v3AxisOrVel.m_fX,
      v3AxisOrVel.m_fY,
      v3AxisOrVel.m_fZ,
      fBlendWeight);
  _roOut.m_v4UvRectNext = v4Uv1;
  _roOut.m_v4PivotAndProcParams = _roState.m_v4PivotAndProc;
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
    uint32_t _uMaxOutParticles,
    uint16_t _uCutoutIndex) noexcept
{
  if ((_pOutBuffer == nullptr) || (_uMaxOutParticles == 0u) || _roActiveSpans.IsEmpty())
  {
    return 0u;
  }

  SSpritePackState oState{};
  if (!InitSpritePackState(
          _roModuleDesc,
          _roStorage,
          _eEffectiveSimSpace,
          _rm4WorldTransform,
          _uResolvedBindlessTexIndex,
          _uCutoutIndex,
          oState))
  {
    return 0u;
  }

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
      if (!IsSlotVisible(oState, uSlot))
      {
        continue;
      }
      PackSingleSpriteSlot(oState, uSlot, _pOutBuffer[uWritten++]);
    }
  }

  return uWritten;
}

uint32_t PackPsySpriteParticlesSorted(
    const SPsySpriteRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    const core::math::Vec3& _rv3CameraPos,
    uint32_t _uResolvedBindlessTexIndex,
    SPsySortKey* _pSortScratch,
    uint32_t _uSortScratchCapacity,
    SGpuParticleRenderData* _pOutBuffer,
    uint32_t _uMaxOutParticles,
    uint16_t _uCutoutIndex) noexcept
{
  if ((_pOutBuffer == nullptr) || (_uMaxOutParticles == 0u) || _roActiveSpans.IsEmpty())
  {
    return 0u;
  }

  if ((_pSortScratch == nullptr) || (_uSortScratchCapacity == 0u))
  {
    return PackPsySpriteParticles(
        _roModuleDesc,
        _roStorage,
        _roActiveSpans,
        _eEffectiveSimSpace,
        _rm4WorldTransform,
        _uResolvedBindlessTexIndex,
        _pOutBuffer,
        _uMaxOutParticles,
        _uCutoutIndex);
  }

  SSpritePackState oState{};
  if (!InitSpritePackState(
          _roModuleDesc,
          _roStorage,
          _eEffectiveSimSpace,
          _rm4WorldTransform,
          _uResolvedBindlessTexIndex,
          _uCutoutIndex,
          oState))
  {
    return 0u;
  }

  const uint32_t uSpanLimit =
      (_roActiveSpans.m_uSpanCount <= SActiveSpans::kMaxSpans)
          ? _roActiveSpans.m_uSpanCount
          : SActiveSpans::kMaxSpans;

  // Phase 1: Build lightweight {distSq, slotIndex} sort keys without mutating ChannelStore SoA or using sqrt.
  uint32_t uKeyCount = 0u;
  for (uint32_t uSpanIdx = 0u; (uSpanIdx < uSpanLimit) && (uKeyCount < _uSortScratchCapacity); ++uSpanIdx)
  {
    const SSpanRange& roSpan = _roActiveSpans.m_aoSpans[uSpanIdx];
    for (uint32_t uLocal = 0u; (uLocal < roSpan.m_uCount) && (uKeyCount < _uSortScratchCapacity); ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      if (!IsSlotVisible(oState, uSlot))
      {
        continue;
      }
      const core::math::Vec3 v3Pos = ReadSlotWorldPosition(oState, uSlot);
      const core::math::Vec3 v3Delta = v3Pos - _rv3CameraPos;
      _pSortScratch[uKeyCount++] = SPsySortKey{v3Delta.LengthSquared(), uSlot};
    }
  }

  if (uKeyCount == 0u)
  {
    return 0u;
  }

  // Phase 2: In-place back-to-front sort (descending distSq, deterministic slotIndex tie-break, 0 heap allocs).
  std::sort(
      _pSortScratch,
      _pSortScratch + uKeyCount,
      [](const SPsySortKey& _roA, const SPsySortKey& _roB) noexcept {
        if (_roA.m_fDistSq != _roB.m_fDistSq)
        {
          return _roA.m_fDistSq > _roB.m_fDistSq;
        }
        return _roA.m_uSlotIndex < _roB.m_uSlotIndex;
      });

  // Phase 3: Ordered gather from read-only SoA channels into output SSBO buffer.
  const uint32_t uWriteCount = std::min(uKeyCount, _uMaxOutParticles);
  for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
  {
    PackSingleSpriteSlot(oState, _pSortScratch[uIdx].m_uSlotIndex, _pOutBuffer[uIdx]);
  }

  return uWriteCount;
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

size_t EstimatePsyRenderModulePayloadBytes(const SPsyModuleDesc& _roMod) noexcept
{
  if (IsSpriteRenderModule(_roMod))
  {
    return AlignPayloadSize16Local(sizeof(SPsySpriteRenderModuleDesc));
  }
  if (IsMeshRenderModule(_roMod))
  {
    return AlignPayloadSize16Local(sizeof(SPsyMeshRenderModuleDesc));
  }
  if (IsRibbonRenderModule(_roMod))
  {
    return AlignPayloadSize16Local(sizeof(SPsyRibbonRenderModuleDesc));
  }
  return 0u;
}

bool BindPsyRenderModules(CParticleSystemAsset& _roAsset) noexcept
{
  const uint32_t uSetCount = _roAsset.GetSetCount();

  size_t uNeededBytes = 0u;
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }
    for (const SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      uNeededBytes += EstimatePsyRenderModulePayloadBytes(roMod);
    }
  }

  if (uNeededBytes == 0u)
  {
    return true;
  }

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

    bool bHasDeclarativeRender = false;
    for (const SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if (IsAnyKnownRenderModule(roMod))
      {
        bHasDeclarativeRender = true;
        break;
      }
    }
    if (!bHasDeclarativeRender)
    {
      continue;
    }

    pSet->m_vctRenderPackers.clear();
    for (const SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if (IsSpriteRenderModule(roMod))
      {
        const SPsySpriteRenderModuleDesc oDesc = CompileSpriteRenderModuleDesc(roMod);
        const SPsySpriteRenderModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
        if (pCompiled == nullptr)
        {
          return false;
        }
        pSet->m_vctRenderPackers.push_back(MakePsySpriteRenderBinding(pCompiled));
      }
      else if (IsMeshRenderModule(roMod))
      {
        const SPsyMeshRenderModuleDesc oDesc = CompileMeshRenderModuleDesc(roMod);
        const SPsyMeshRenderModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
        if (pCompiled == nullptr)
        {
          return false;
        }
        pSet->m_vctRenderPackers.push_back(MakePsyMeshRenderBinding(pCompiled));
      }
      else if (IsRibbonRenderModule(roMod))
      {
        const SPsyRibbonRenderModuleDesc oDesc = CompileRibbonRenderModuleDesc(roMod);
        const SPsyRibbonRenderModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
        if (pCompiled == nullptr)
        {
          return false;
        }
        pSet->m_vctRenderPackers.push_back(MakePsyRibbonRenderBinding(pCompiled));
      }
    }
  }

  return true;
}

namespace
{

struct SMeshPackState
{
  const uint32_t* m_puFlags = nullptr;
  const uint32_t* m_puParticleId = nullptr;
  const float* m_pfPosX = nullptr;
  const float* m_pfPosY = nullptr;
  const float* m_pfPosZ = nullptr;
  const float* m_pfVelX = nullptr;
  const float* m_pfVelY = nullptr;
  const float* m_pfVelZ = nullptr;
  const float* m_pfRotX = nullptr;
  const float* m_pfRotY = nullptr;
  const float* m_pfRotZ = nullptr;
  const float* m_pfRotW = nullptr;
  const float* m_pfRoll = nullptr;
  const float* m_pfSizeX = nullptr;
  const float* m_pfSizeY = nullptr;
  const float* m_pfSizeZ = nullptr;
  const float* m_pfColorR = nullptr;
  const float* m_pfColorG = nullptr;
  const float* m_pfColorB = nullptr;
  const float* m_pfColorA = nullptr;

  core::math::Mat4 m_m4WorldTransform = core::math::Mat4::Identity();
  core::math::Vec3 m_v3ScaleMult = core::math::Vec3(1.0f, 1.0f, 1.0f);
  core::math::Vec4 m_v4MaterialParams = core::math::Vec4(0.0f, 0.5f, 0.0f, 0.5f);
  uint32_t m_uRenderFlags = 0u;
  uint32_t m_uAuxData0 = 0u;
  uint32_t m_uTexIdx = render::kInvalidBindlessIndex;
  float m_fTintR = 1.0f;
  float m_fTintG = 1.0f;
  float m_fTintB = 1.0f;
  float m_fTintA = 1.0f;
  bool m_bLocalSpace = false;
  bool m_bOrientToVelocity = false;
};

[[nodiscard]] bool InitMeshPackState(
    const SPsyMeshRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    SMeshPackState& _roState) noexcept
{
  const float fTintA =
      IsFiniteFloat(_roModuleDesc.m_v4ColorTint.m_fW)
          ? std::clamp(_roModuleDesc.m_v4ColorTint.m_fW, 0.0f, 1.0f)
          : 1.0f;
  if (fTintA <= 0.0f)
  {
    return false;
  }

  const CChannelStore& roStore = _roStorage.GetStore();
  _roState.m_puFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  _roState.m_puParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);
  _roState.m_pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  _roState.m_pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  _roState.m_pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  _roState.m_pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  _roState.m_pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  _roState.m_pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  _roState.m_pfRotX = roStore.GetFloat(EBuiltInChannel::RotX);
  _roState.m_pfRotY = roStore.GetFloat(EBuiltInChannel::RotY);
  _roState.m_pfRotZ = roStore.GetFloat(EBuiltInChannel::RotZ);
  _roState.m_pfRotW = roStore.GetFloat(EBuiltInChannel::RotW);
  _roState.m_pfRoll = roStore.GetFloat(EBuiltInChannel::Roll);
  _roState.m_pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  _roState.m_pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);
  _roState.m_pfSizeZ = roStore.GetFloat(EBuiltInChannel::SizeZ);
  _roState.m_pfColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  _roState.m_pfColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  _roState.m_pfColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  _roState.m_pfColorA = roStore.GetFloat(EBuiltInChannel::ColorA);

  const bool bSoftActive = _roModuleDesc.IsSoftParticlesActive();
  const float fSoftFade =
      bSoftActive ? SanitizeNonNegative(_roModuleDesc.m_fSoftFadeDistance, 0.0f) : 0.0f;
  const float fCutoff =
      IsFiniteFloat(_roModuleDesc.m_fAlphaCutoff)
          ? std::clamp(_roModuleDesc.m_fAlphaCutoff, 0.0f, 1.0f)
          : 0.5f;
  const float fMetallic =
      IsFiniteFloat(_roModuleDesc.m_fMetallic)
          ? std::clamp(_roModuleDesc.m_fMetallic, 0.0f, 1.0f)
          : 0.0f;
  const float fRoughness =
      IsFiniteFloat(_roModuleDesc.m_fRoughness)
          ? std::clamp(_roModuleDesc.m_fRoughness, 0.04f, 1.0f)
          : 0.5f;

  _roState.m_m4WorldTransform = _rm4WorldTransform;
  _roState.m_v3ScaleMult = core::math::Vec3(
      SanitizeNonNegative(_roModuleDesc.m_v3ScaleMultiplier.m_fX, 1.0f),
      SanitizeNonNegative(_roModuleDesc.m_v3ScaleMultiplier.m_fY, 1.0f),
      SanitizeNonNegative(_roModuleDesc.m_v3ScaleMultiplier.m_fZ, 1.0f));
  _roState.m_v4MaterialParams = core::math::Vec4(fSoftFade, fCutoff, fMetallic, fRoughness);
  _roState.m_uRenderFlags = PackGpuParticleRenderFlags(
      _roModuleDesc.m_eBlendMode,
      bSoftActive,
      _roModuleDesc.m_bLit,
      false,
      EPsyBillboardMode::CameraFacing,
      EPsyProceduralShape::None);
  _roState.m_uAuxData0 = PackPsyAuxData0(_roModuleDesc.m_bLit, _roModuleDesc.m_fLightingWrap, 0u);
  _roState.m_uTexIdx =
      (_uResolvedBindlessTexIndex != render::kInvalidBindlessIndex)
          ? _uResolvedBindlessTexIndex
          : _roModuleDesc.m_uTextureBindlessIndex;
  _roState.m_fTintR = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fX, 1.0f);
  _roState.m_fTintG = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fY, 1.0f);
  _roState.m_fTintB = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fZ, 1.0f);
  _roState.m_fTintA = fTintA;
  _roState.m_bLocalSpace = (_eEffectiveSimSpace == ESimulationSpace::Local);
  _roState.m_bOrientToVelocity = _roModuleDesc.m_bOrientToVelocity;
  return true;
}

[[nodiscard]] inline bool IsMeshSlotVisible(const SMeshPackState& _roState, uint32_t _uSlot) noexcept
{
  if (_roState.m_puFlags != nullptr)
  {
    const uint32_t uFlags = _roState.m_puFlags[_uSlot];
    if (((uFlags & kParticleFlagHiddenDead) != 0u) || ((uFlags & kParticleFlagVisible) == 0u))
    {
      return false;
    }
  }
  const float fRawA = (_roState.m_pfColorA != nullptr) ? _roState.m_pfColorA[_uSlot] : 1.0f;
  if (!IsFiniteFloat(fRawA) || (fRawA <= 0.0f))
  {
    return false;
  }
  return (std::clamp(fRawA * _roState.m_fTintA, 0.0f, 1.0f) > 0.0f);
}

[[nodiscard]] inline core::math::Vec3 ReadMeshSlotWorldPos(
    const SMeshPackState& _roState,
    uint32_t _uSlot) noexcept
{
  core::math::Vec3 v3Pos(
      (_roState.m_pfPosX != nullptr && IsFiniteFloat(_roState.m_pfPosX[_uSlot])) ? _roState.m_pfPosX[_uSlot] : 0.0f,
      (_roState.m_pfPosY != nullptr && IsFiniteFloat(_roState.m_pfPosY[_uSlot])) ? _roState.m_pfPosY[_uSlot] : 0.0f,
      (_roState.m_pfPosZ != nullptr && IsFiniteFloat(_roState.m_pfPosZ[_uSlot])) ? _roState.m_pfPosZ[_uSlot] : 0.0f);
  if (_roState.m_bLocalSpace)
  {
    v3Pos = _roState.m_m4WorldTransform.TransformPoint(v3Pos);
  }
  return v3Pos;
}

inline void PackSingleMeshSlot(
    const SMeshPackState& _roState,
    uint32_t _uSlot,
    SGpuParticleMeshInstanceData& _roOut) noexcept
{
  const core::math::Vec3 v3LocalPos(
      (_roState.m_pfPosX != nullptr && IsFiniteFloat(_roState.m_pfPosX[_uSlot])) ? _roState.m_pfPosX[_uSlot] : 0.0f,
      (_roState.m_pfPosY != nullptr && IsFiniteFloat(_roState.m_pfPosY[_uSlot])) ? _roState.m_pfPosY[_uSlot] : 0.0f,
      (_roState.m_pfPosZ != nullptr && IsFiniteFloat(_roState.m_pfPosZ[_uSlot])) ? _roState.m_pfPosZ[_uSlot] : 0.0f);

  const float fRawSizeX = (_roState.m_pfSizeX != nullptr) ? _roState.m_pfSizeX[_uSlot] : 1.0f;
  const float fRawSizeY =
      (_roState.m_pfSizeY != nullptr) ? _roState.m_pfSizeY[_uSlot] : fRawSizeX;
  const float fRawSizeZ =
      (_roState.m_pfSizeZ != nullptr) ? _roState.m_pfSizeZ[_uSlot] : fRawSizeX;
  const core::math::Vec3 v3Scale(
      SanitizeNonNegative(fRawSizeX * _roState.m_v3ScaleMult.m_fX, 0.0f),
      SanitizeNonNegative(fRawSizeY * _roState.m_v3ScaleMult.m_fY, 0.0f),
      SanitizeNonNegative(fRawSizeZ * _roState.m_v3ScaleMult.m_fZ, 0.0f));

  core::math::Quat qRot = core::math::Quat::Identity();
  if ((_roState.m_pfRotX != nullptr) && (_roState.m_pfRotY != nullptr) &&
      (_roState.m_pfRotZ != nullptr) && (_roState.m_pfRotW != nullptr))
  {
    const float fRx = _roState.m_pfRotX[_uSlot];
    const float fRy = _roState.m_pfRotY[_uSlot];
    const float fRz = _roState.m_pfRotZ[_uSlot];
    const float fRw = _roState.m_pfRotW[_uSlot];
    if (IsFiniteFloat(fRx) && IsFiniteFloat(fRy) && IsFiniteFloat(fRz) && IsFiniteFloat(fRw))
    {
      const float fLenSq = (fRx * fRx) + (fRy * fRy) + (fRz * fRz) + (fRw * fRw);
      if (fLenSq > 1e-10f)
      {
        const float fInvLen = 1.0f / std::sqrt(fLenSq);
        qRot = core::math::Quat(fRx * fInvLen, fRy * fInvLen, fRz * fInvLen, fRw * fInvLen);
      }
    }
  }
  else if (_roState.m_pfRoll != nullptr && IsFiniteFloat(_roState.m_pfRoll[_uSlot]))
  {
    qRot = core::math::Quat::FromAxisAngle(core::math::Vec3::UnitZ(), _roState.m_pfRoll[_uSlot]);
  }

  core::math::Mat4 m4Rot = qRot.ToMat4();
  if (_roState.m_bOrientToVelocity && (_roState.m_pfVelX != nullptr))
  {
    const core::math::Vec3 v3Vel(
        IsFiniteFloat(_roState.m_pfVelX[_uSlot]) ? _roState.m_pfVelX[_uSlot] : 0.0f,
        (_roState.m_pfVelY != nullptr && IsFiniteFloat(_roState.m_pfVelY[_uSlot])) ? _roState.m_pfVelY[_uSlot] : 0.0f,
        (_roState.m_pfVelZ != nullptr && IsFiniteFloat(_roState.m_pfVelZ[_uSlot])) ? _roState.m_pfVelZ[_uSlot] : 0.0f);
    if (v3Vel.LengthSquared() > 1e-8f)
    {
      const core::math::Vec3 v3Fwd = SafeNormalizeVec3(v3Vel, core::math::Vec3(0.0f, 0.0f, -1.0f));
      const core::math::Vec3 v3Ref =
          (std::fabs(v3Fwd.m_fY) < 0.99f) ? core::math::Vec3::UnitY() : core::math::Vec3::UnitX();
      const core::math::Vec3 v3Right = SafeNormalizeVec3(core::math::Cross(v3Fwd, v3Ref), core::math::Vec3::UnitX());
      const core::math::Vec3 v3Up = SafeNormalizeVec3(core::math::Cross(v3Right, v3Fwd), core::math::Vec3::UnitY());
      core::math::Mat4 m4Look = core::math::Mat4::Identity();
      m4Look.m_av4Columns[0] = core::math::Vec4(v3Right.m_fX, v3Right.m_fY, v3Right.m_fZ, 0.0f);
      m4Look.m_av4Columns[1] = core::math::Vec4(v3Up.m_fX, v3Up.m_fY, v3Up.m_fZ, 0.0f);
      m4Look.m_av4Columns[2] = core::math::Vec4(-v3Fwd.m_fX, -v3Fwd.m_fY, -v3Fwd.m_fZ, 0.0f);
      m4Rot = m4Look * m4Rot;
    }
  }

  core::math::Mat4 m4Local =
      core::math::Mat4::Translate(v3LocalPos) * m4Rot * core::math::Mat4::Scale(v3Scale);
  const core::math::Mat4 m4World =
      _roState.m_bLocalSpace ? (_roState.m_m4WorldTransform * m4Local) : m4Local;

  // Pack column-major Mat4 into 3 row-major float4 vectors (row0, row1, row2).
  _roOut.m_v4ModelRow0 = core::math::Vec4(
      m4World.m_av4Columns[0].m_fX,
      m4World.m_av4Columns[1].m_fX,
      m4World.m_av4Columns[2].m_fX,
      m4World.m_av4Columns[3].m_fX);
  _roOut.m_v4ModelRow1 = core::math::Vec4(
      m4World.m_av4Columns[0].m_fY,
      m4World.m_av4Columns[1].m_fY,
      m4World.m_av4Columns[2].m_fY,
      m4World.m_av4Columns[3].m_fY);
  _roOut.m_v4ModelRow2 = core::math::Vec4(
      m4World.m_av4Columns[0].m_fZ,
      m4World.m_av4Columns[1].m_fZ,
      m4World.m_av4Columns[2].m_fZ,
      m4World.m_av4Columns[3].m_fZ);

  const float fRawA = (_roState.m_pfColorA != nullptr) ? _roState.m_pfColorA[_uSlot] : 1.0f;
  const float fFinalA = std::clamp(fRawA * _roState.m_fTintA, 0.0f, 1.0f);
  const float fFinalR =
      SanitizeNonNegative(((_roState.m_pfColorR != nullptr) ? _roState.m_pfColorR[_uSlot] : 1.0f) * _roState.m_fTintR, 0.0f);
  const float fFinalG =
      SanitizeNonNegative(((_roState.m_pfColorG != nullptr) ? _roState.m_pfColorG[_uSlot] : 1.0f) * _roState.m_fTintG, 0.0f);
  const float fFinalB =
      SanitizeNonNegative(((_roState.m_pfColorB != nullptr) ? _roState.m_pfColorB[_uSlot] : 1.0f) * _roState.m_fTintB, 0.0f);

  _roOut.m_v4Color = core::math::Vec4(fFinalR, fFinalG, fFinalB, fFinalA);
  _roOut.m_v4MaterialParams = _roState.m_v4MaterialParams;
  _roOut.m_uTextureIndex = _roState.m_uTexIdx;
  _roOut.m_uRenderFlags = _roState.m_uRenderFlags;
  _roOut.m_uAuxData0 = _roState.m_uAuxData0;
  _roOut.m_uParticleId = (_roState.m_puParticleId != nullptr) ? _roState.m_puParticleId[_uSlot] : 0u;
}

void FinalizeRibbonRun(
    SGpuParticleRibbonNodeData* _pNodes,
    uint32_t _uRunStart,
    uint32_t _uRunEnd,
    float _fUvScaleU,
    float _fUvOffsetU,
    bool _bTileUvByDistance,
    uint32_t& _ruOutConnectedSegments) noexcept
{
  const uint32_t uRunLen = _uRunEnd - _uRunStart;
  if (uRunLen == 0u)
  {
    return;
  }

  if (uRunLen < 2u)
  {
    _pNodes[_uRunStart].m_v4TangentAndU = core::math::Vec4(0.0f, 1.0f, 0.0f, _fUvOffsetU);
    _pNodes[_uRunStart].m_uSegmentFlags = 0u;
    return;
  }

  // Pass 1: Compute total arc length for normalized [0, 1] UVs (or world-distance tiling).
  float fTotalArcLen = 0.0f;
  for (uint32_t uIdx = _uRunStart; (uIdx + 1u) < _uRunEnd; ++uIdx)
  {
    const core::math::Vec4& rv4A = _pNodes[uIdx].m_v4PositionAndWidth;
    const core::math::Vec4& rv4B = _pNodes[uIdx + 1u].m_v4PositionAndWidth;
    const core::math::Vec3 v3Diff(rv4B.m_fX - rv4A.m_fX, rv4B.m_fY - rv4A.m_fY, rv4B.m_fZ - rv4A.m_fZ);
    const float fLenSq = v3Diff.LengthSquared();
    if (fLenSq > 1e-12f)
    {
      fTotalArcLen += std::sqrt(fLenSq);
    }
  }

  // Pass 2: Compute smoothed tangents, UVs, and strict kGpuRibbonFlagConnectNext connectivity.
  const float fInvSteps = 1.0f / static_cast<float>(uRunLen - 1u);
  const float fInvTotalArc = (fTotalArcLen > 1e-6f) ? (1.0f / fTotalArcLen) : 0.0f;
  float fAccumArc = 0.0f;
  core::math::Vec3 v3LastValidTangent = core::math::Vec3::UnitY();

  for (uint32_t uIdx = _uRunStart; uIdx < _uRunEnd; ++uIdx)
  {
    const core::math::Vec4& rv4Curr = _pNodes[uIdx].m_v4PositionAndWidth;
    const core::math::Vec3 v3Curr(rv4Curr.m_fX, rv4Curr.m_fY, rv4Curr.m_fZ);

    if (uIdx > _uRunStart)
    {
      const core::math::Vec4& rv4Prev = _pNodes[uIdx - 1u].m_v4PositionAndWidth;
      const core::math::Vec3 v3Step(
          v3Curr.m_fX - rv4Prev.m_fX,
          v3Curr.m_fY - rv4Prev.m_fY,
          v3Curr.m_fZ - rv4Prev.m_fZ);
      const float fStepSq = v3Step.LengthSquared();
      if (fStepSq > 1e-12f)
      {
        fAccumArc += std::sqrt(fStepSq);
      }
    }

    core::math::Vec3 v3Tangent = v3LastValidTangent;
    if (uIdx == _uRunStart)
    {
      // Forward tangent at ribbon start, scanning ahead if leading points coincide.
      for (uint32_t uNext = uIdx + 1u; uNext < _uRunEnd; ++uNext)
      {
        const core::math::Vec4& rv4Next = _pNodes[uNext].m_v4PositionAndWidth;
        const core::math::Vec3 v3Diff(
            rv4Next.m_fX - v3Curr.m_fX,
            rv4Next.m_fY - v3Curr.m_fY,
            rv4Next.m_fZ - v3Curr.m_fZ);
        if (v3Diff.LengthSquared() > 1e-10f)
        {
          v3Tangent = SafeNormalizeVec3(v3Diff, v3LastValidTangent);
          break;
        }
      }
    }
    else if ((uIdx + 1u) == _uRunEnd)
    {
      // Backward tangent at ribbon end, scanning back if trailing points coincide.
      for (uint32_t uPrev = uIdx; uPrev > _uRunStart; --uPrev)
      {
        const core::math::Vec4& rv4Prev = _pNodes[uPrev - 1u].m_v4PositionAndWidth;
        const core::math::Vec3 v3Diff(
            v3Curr.m_fX - rv4Prev.m_fX,
            v3Curr.m_fY - rv4Prev.m_fY,
            v3Curr.m_fZ - rv4Prev.m_fZ);
        if (v3Diff.LengthSquared() > 1e-10f)
        {
          v3Tangent = SafeNormalizeVec3(v3Diff, v3LastValidTangent);
          break;
        }
      }
    }
    else
    {
      // Interior smoothed tangent: P[i + 1] - P[i - 1], with forward/backward fallbacks on coincident points.
      const core::math::Vec4& rv4Prev = _pNodes[uIdx - 1u].m_v4PositionAndWidth;
      const core::math::Vec4& rv4Next = _pNodes[uIdx + 1u].m_v4PositionAndWidth;
      const core::math::Vec3 v3Span(
          rv4Next.m_fX - rv4Prev.m_fX,
          rv4Next.m_fY - rv4Prev.m_fY,
          rv4Next.m_fZ - rv4Prev.m_fZ);
      if (v3Span.LengthSquared() > 1e-10f)
      {
        v3Tangent = SafeNormalizeVec3(v3Span, v3LastValidTangent);
      }
      else
      {
        const core::math::Vec3 v3Fwd(
            rv4Next.m_fX - v3Curr.m_fX,
            rv4Next.m_fY - v3Curr.m_fY,
            rv4Next.m_fZ - v3Curr.m_fZ);
        if (v3Fwd.LengthSquared() > 1e-10f)
        {
          v3Tangent = SafeNormalizeVec3(v3Fwd, v3LastValidTangent);
        }
        else
        {
          const core::math::Vec3 v3Back(
              v3Curr.m_fX - rv4Prev.m_fX,
              v3Curr.m_fY - rv4Prev.m_fY,
              v3Curr.m_fZ - rv4Prev.m_fZ);
          if (v3Back.LengthSquared() > 1e-10f)
          {
            v3Tangent = SafeNormalizeVec3(v3Back, v3LastValidTangent);
          }
        }
      }
    }

    v3LastValidTangent = v3Tangent;

    float fU = 0.0f;
    if (_bTileUvByDistance)
    {
      fU = (fAccumArc * _fUvScaleU) + _fUvOffsetU;
    }
    else if (fInvTotalArc > 0.0f)
    {
      fU = ((fAccumArc * fInvTotalArc) * _fUvScaleU) + _fUvOffsetU;
    }
    else
    {
      fU = ((static_cast<float>(uIdx - _uRunStart) * fInvSteps) * _fUvScaleU) + _fUvOffsetU;
    }

    _pNodes[uIdx].m_v4TangentAndU = core::math::Vec4(v3Tangent.m_fX, v3Tangent.m_fY, v3Tangent.m_fZ, fU);
    if ((uIdx + 1u) < _uRunEnd)
    {
      _pNodes[uIdx].m_uSegmentFlags = kGpuRibbonFlagConnectNext;
      ++_ruOutConnectedSegments;
    }
    else
    {
      _pNodes[uIdx].m_uSegmentFlags = 0u;
    }
  }
}

} // namespace

uint32_t PackPsyMeshParticles(
    const SPsyMeshRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    SGpuParticleMeshInstanceData* _pOutBuffer,
    uint32_t _uMaxOutInstances) noexcept
{
  if ((_pOutBuffer == nullptr) || (_uMaxOutInstances == 0u) || _roActiveSpans.IsEmpty())
  {
    return 0u;
  }

  SMeshPackState oState{};
  if (!InitMeshPackState(
          _roModuleDesc,
          _roStorage,
          _eEffectiveSimSpace,
          _rm4WorldTransform,
          _uResolvedBindlessTexIndex,
          oState))
  {
    return 0u;
  }

  uint32_t uWritten = 0u;
  const uint32_t uSpanLimit =
      (_roActiveSpans.m_uSpanCount <= SActiveSpans::kMaxSpans)
          ? _roActiveSpans.m_uSpanCount
          : SActiveSpans::kMaxSpans;

  for (uint32_t uSpanIdx = 0u; (uSpanIdx < uSpanLimit) && (uWritten < _uMaxOutInstances); ++uSpanIdx)
  {
    const SSpanRange& roSpan = _roActiveSpans.m_aoSpans[uSpanIdx];
    for (uint32_t uLocal = 0u; (uLocal < roSpan.m_uCount) && (uWritten < _uMaxOutInstances); ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      if (!IsMeshSlotVisible(oState, uSlot))
      {
        continue;
      }
      PackSingleMeshSlot(oState, uSlot, _pOutBuffer[uWritten++]);
    }
  }

  return uWritten;
}

uint32_t PackPsyMeshParticlesSorted(
    const SPsyMeshRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    const core::math::Vec3& _rv3CameraPos,
    uint32_t _uResolvedBindlessTexIndex,
    SPsySortKey* _pSortScratch,
    uint32_t _uSortScratchCapacity,
    SGpuParticleMeshInstanceData* _pOutBuffer,
    uint32_t _uMaxOutInstances) noexcept
{
  if ((_pOutBuffer == nullptr) || (_uMaxOutInstances == 0u) || _roActiveSpans.IsEmpty())
  {
    return 0u;
  }

  if ((_pSortScratch == nullptr) || (_uSortScratchCapacity == 0u))
  {
    return PackPsyMeshParticles(
        _roModuleDesc,
        _roStorage,
        _roActiveSpans,
        _eEffectiveSimSpace,
        _rm4WorldTransform,
        _uResolvedBindlessTexIndex,
        _pOutBuffer,
        _uMaxOutInstances);
  }

  SMeshPackState oState{};
  if (!InitMeshPackState(
          _roModuleDesc,
          _roStorage,
          _eEffectiveSimSpace,
          _rm4WorldTransform,
          _uResolvedBindlessTexIndex,
          oState))
  {
    return 0u;
  }

  const uint32_t uSpanLimit =
      (_roActiveSpans.m_uSpanCount <= SActiveSpans::kMaxSpans)
          ? _roActiveSpans.m_uSpanCount
          : SActiveSpans::kMaxSpans;

  uint32_t uKeyCount = 0u;
  for (uint32_t uSpanIdx = 0u; (uSpanIdx < uSpanLimit) && (uKeyCount < _uSortScratchCapacity); ++uSpanIdx)
  {
    const SSpanRange& roSpan = _roActiveSpans.m_aoSpans[uSpanIdx];
    for (uint32_t uLocal = 0u; (uLocal < roSpan.m_uCount) && (uKeyCount < _uSortScratchCapacity); ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      if (!IsMeshSlotVisible(oState, uSlot))
      {
        continue;
      }
      const core::math::Vec3 v3Pos = ReadMeshSlotWorldPos(oState, uSlot);
      _pSortScratch[uKeyCount++] = SPsySortKey{(v3Pos - _rv3CameraPos).LengthSquared(), uSlot};
    }
  }

  if (uKeyCount == 0u)
  {
    return 0u;
  }

  std::sort(
      _pSortScratch,
      _pSortScratch + uKeyCount,
      [](const SPsySortKey& _roA, const SPsySortKey& _roB) noexcept {
        if (_roA.m_fDistSq != _roB.m_fDistSq)
        {
          return _roA.m_fDistSq > _roB.m_fDistSq;
        }
        return _roA.m_uSlotIndex < _roB.m_uSlotIndex;
      });

  const uint32_t uWriteCount = std::min(uKeyCount, _uMaxOutInstances);
  for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
  {
    PackSingleMeshSlot(oState, _pSortScratch[uIdx].m_uSlotIndex, _pOutBuffer[uIdx]);
  }
  return uWriteCount;
}

uint32_t PackPsyRibbonNodes(
    const SPsyRibbonRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    SGpuParticleRibbonNodeData* _pOutBuffer,
    uint32_t _uMaxOutNodes,
    uint32_t* _pOutConnectedSegmentCount) noexcept
{
  if (_pOutConnectedSegmentCount != nullptr)
  {
    *_pOutConnectedSegmentCount = 0u;
  }
  if ((_pOutBuffer == nullptr) || (_uMaxOutNodes == 0u) || _roActiveSpans.IsEmpty())
  {
    return 0u;
  }

  const float fTintA =
      IsFiniteFloat(_roModuleDesc.m_v4ColorTint.m_fW)
          ? std::clamp(_roModuleDesc.m_v4ColorTint.m_fW, 0.0f, 1.0f)
          : 1.0f;
  if (fTintA <= 0.0f)
  {
    return 0u;
  }

  const CChannelStore& roStore = _roStorage.GetStore();
  const uint32_t* puFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t* puParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t* puRibbonId = roStore.GetUInt(EBuiltInChannel::RibbonId);
  const float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  const float* pfColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pfColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pfColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pfColorA = roStore.GetFloat(EBuiltInChannel::ColorA);

  const bool bLocalSpace = (_eEffectiveSimSpace == ESimulationSpace::Local);
  const bool bSoftActive = _roModuleDesc.IsSoftParticlesActive();
  const float fSoftFade =
      bSoftActive ? SanitizeNonNegative(_roModuleDesc.m_fSoftFadeDistance, 0.0f) : 0.0f;
  const float fCutoff =
      IsFiniteFloat(_roModuleDesc.m_fAlphaCutoff)
          ? std::clamp(_roModuleDesc.m_fAlphaCutoff, 0.0f, 1.0f)
          : 0.5f;
  const float fWidthScale = SanitizeNonNegative(_roModuleDesc.m_fWidthScale, 1.0f);
  const float fMinWidth = SanitizeNonNegative(_roModuleDesc.m_fMinWidth, 0.0f);
  const float fUvScaleU = IsFiniteFloat(_roModuleDesc.m_fUvScaleU) ? _roModuleDesc.m_fUvScaleU : 1.0f;
  const float fUvOffsetU = IsFiniteFloat(_roModuleDesc.m_fUvOffsetU) ? _roModuleDesc.m_fUvOffsetU : 0.0f;
  const float fUvScaleV = IsFiniteFloat(_roModuleDesc.m_fUvScaleV) ? _roModuleDesc.m_fUvScaleV : 1.0f;
  const float fUvOffsetV = IsFiniteFloat(_roModuleDesc.m_fUvOffsetV) ? _roModuleDesc.m_fUvOffsetV : 0.0f;
  const float fTintR = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fX, 1.0f);
  const float fTintG = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fY, 1.0f);
  const float fTintB = SanitizeNonNegative(_roModuleDesc.m_v4ColorTint.m_fZ, 1.0f);

  const uint32_t uRenderFlags = PackGpuParticleRenderFlags(
      _roModuleDesc.m_eBlendMode,
      bSoftActive,
      _roModuleDesc.m_bLit,
      false,
      EPsyBillboardMode::CameraFacing,
      EPsyProceduralShape::None);
  const uint32_t uAuxData0 = PackPsyAuxData0(_roModuleDesc.m_bLit, _roModuleDesc.m_fLightingWrap, 0u);
  const uint32_t uTexIdx =
      (_uResolvedBindlessTexIndex != render::kInvalidBindlessIndex)
          ? _uResolvedBindlessTexIndex
          : _roModuleDesc.m_uTextureBindlessIndex;

  const uint32_t uSpanLimit =
      (_roActiveSpans.m_uSpanCount <= SActiveSpans::kMaxSpans)
          ? _roActiveSpans.m_uSpanCount
          : SActiveSpans::kMaxSpans;

  uint32_t uWritten = 0u;
  uint32_t uRunStart = 0u;
  uint32_t uCurrentRibbonId = kDefaultRibbonId;
  bool bHasOpenRun = false;
  uint32_t uConnectedSegments = 0u;

  for (uint32_t uSpanIdx = 0u; (uSpanIdx < uSpanLimit) && (uWritten < _uMaxOutNodes); ++uSpanIdx)
  {
    const SSpanRange& roSpan = _roActiveSpans.m_aoSpans[uSpanIdx];
    for (uint32_t uLocal = 0u; (uLocal < roSpan.m_uCount) && (uWritten < _uMaxOutNodes); ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;

      bool bVisible = true;
      if (puFlags != nullptr)
      {
        const uint32_t uFlags = puFlags[uSlot];
        if (((uFlags & kParticleFlagHiddenDead) != 0u) || ((uFlags & kParticleFlagVisible) == 0u))
        {
          bVisible = false;
        }
      }
      const float fRawA = (pfColorA != nullptr) ? pfColorA[uSlot] : 1.0f;
      if (!IsFiniteFloat(fRawA) || (fRawA <= 0.0f))
      {
        bVisible = false;
      }

      if (!bVisible)
      {
        // Dead/hidden interior node breaks the current ribbon run cleanly so no spurious segment
        // ever bridges across a dead gap.
        if (bHasOpenRun)
        {
          FinalizeRibbonRun(
              _pOutBuffer,
              uRunStart,
              uWritten,
              fUvScaleU,
              fUvOffsetU,
              _roModuleDesc.m_bTileUvByDistance,
              uConnectedSegments);
          bHasOpenRun = false;
        }
        continue;
      }

      const uint32_t uRibbonId = (puRibbonId != nullptr) ? puRibbonId[uSlot] : kDefaultRibbonId;
      if (bHasOpenRun && (uRibbonId != uCurrentRibbonId))
      {
        FinalizeRibbonRun(
            _pOutBuffer,
            uRunStart,
            uWritten,
            fUvScaleU,
            fUvOffsetU,
            _roModuleDesc.m_bTileUvByDistance,
            uConnectedSegments);
        bHasOpenRun = false;
      }

      if (!bHasOpenRun)
      {
        uRunStart = uWritten;
        uCurrentRibbonId = uRibbonId;
        bHasOpenRun = true;
      }

      core::math::Vec3 v3Pos(
          (pfPosX != nullptr && IsFiniteFloat(pfPosX[uSlot])) ? pfPosX[uSlot] : 0.0f,
          (pfPosY != nullptr && IsFiniteFloat(pfPosY[uSlot])) ? pfPosY[uSlot] : 0.0f,
          (pfPosZ != nullptr && IsFiniteFloat(pfPosZ[uSlot])) ? pfPosZ[uSlot] : 0.0f);
      if (bLocalSpace)
      {
        v3Pos = _rm4WorldTransform.TransformPoint(v3Pos);
      }

      const float fRawW = (pfSizeX != nullptr) ? pfSizeX[uSlot] : 1.0f;
      const float fWidth = std::max(fMinWidth, SanitizeNonNegative(fRawW * fWidthScale, 0.0f));

      const float fFinalA = std::clamp(fRawA * fTintA, 0.0f, 1.0f);
      const float fFinalR = SanitizeNonNegative(((pfColorR != nullptr) ? pfColorR[uSlot] : 1.0f) * fTintR, 0.0f);
      const float fFinalG = SanitizeNonNegative(((pfColorG != nullptr) ? pfColorG[uSlot] : 1.0f) * fTintG, 0.0f);
      const float fFinalB = SanitizeNonNegative(((pfColorB != nullptr) ? pfColorB[uSlot] : 1.0f) * fTintB, 0.0f);

      SGpuParticleRibbonNodeData& roNode = _pOutBuffer[uWritten++];
      roNode.m_v4PositionAndWidth = core::math::Vec4(v3Pos.m_fX, v3Pos.m_fY, v3Pos.m_fZ, fWidth);
      roNode.m_v4TangentAndU = core::math::Vec4(0.0f, 1.0f, 0.0f, fUvOffsetU);
      roNode.m_v4Color = core::math::Vec4(fFinalR, fFinalG, fFinalB, fFinalA);
      roNode.m_v4FadeAndUvV = core::math::Vec4(fSoftFade, fCutoff, fUvOffsetV, fUvScaleV);
      roNode.m_uRibbonId = uRibbonId;
      roNode.m_uSegmentFlags = 0u;
      roNode.m_uTextureIndex = uTexIdx;
      roNode.m_uRenderFlags = uRenderFlags;
      roNode.m_uAuxData0 = uAuxData0;
      roNode.m_uParticleId = (puParticleId != nullptr) ? puParticleId[uSlot] : 0u;
      roNode.m_uReserved0 = 0u;
      roNode.m_uReserved1 = 0u;
    }
  }

  if (bHasOpenRun)
  {
    FinalizeRibbonRun(
        _pOutBuffer,
        uRunStart,
        uWritten,
        fUvScaleU,
        fUvOffsetU,
        _roModuleDesc.m_bTileUvByDistance,
        uConnectedSegments);
  }

  if (_pOutConnectedSegmentCount != nullptr)
  {
    *_pOutConnectedSegmentCount = uConnectedSegments;
  }
  return uWritten;
}

uint32_t PackPsyMeshRenderData(
    const void* _pRenderPayload,
    const SParticleRenderPackContext& _roCtx) noexcept
{
  if ((_pRenderPayload == nullptr) ||
      (_roCtx.m_pTargetBuffer == nullptr) ||
      (_roCtx.m_uTargetBufferBytes < sizeof(SGpuParticleMeshInstanceData)))
  {
    return 0u;
  }

  const auto& roDesc = *static_cast<const SPsyMeshRenderModuleDesc*>(_pRenderPayload);
  const uint32_t uMaxOut =
      static_cast<uint32_t>(_roCtx.m_uTargetBufferBytes / sizeof(SGpuParticleMeshInstanceData));
  return PackPsyMeshParticles(
      roDesc,
      _roCtx.m_roStorage,
      _roCtx.m_oActiveSpans,
      _roCtx.m_eEffectiveSimSpace,
      _roCtx.m_rm4WorldTransform,
      roDesc.m_uTextureBindlessIndex,
      static_cast<SGpuParticleMeshInstanceData*>(_roCtx.m_pTargetBuffer),
      uMaxOut);
}

uint32_t PackPsyRibbonRenderData(
    const void* _pRenderPayload,
    const SParticleRenderPackContext& _roCtx) noexcept
{
  if ((_pRenderPayload == nullptr) ||
      (_roCtx.m_pTargetBuffer == nullptr) ||
      (_roCtx.m_uTargetBufferBytes < sizeof(SGpuParticleRibbonNodeData)))
  {
    return 0u;
  }

  const auto& roDesc = *static_cast<const SPsyRibbonRenderModuleDesc*>(_pRenderPayload);
  const uint32_t uMaxOut =
      static_cast<uint32_t>(_roCtx.m_uTargetBufferBytes / sizeof(SGpuParticleRibbonNodeData));
  return PackPsyRibbonNodes(
      roDesc,
      _roCtx.m_roStorage,
      _roCtx.m_oActiveSpans,
      _roCtx.m_eEffectiveSimSpace,
      _roCtx.m_rm4WorldTransform,
      roDesc.m_uTextureBindlessIndex,
      static_cast<SGpuParticleRibbonNodeData*>(_roCtx.m_pTargetBuffer),
      uMaxOut);
}

} // namespace psy
