#include "ui/UiLayout.h"

#include "assets/AssetManager.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ui
{

namespace
{

inline constexpr uint8_t kUiShaderFlagSdfOutline = 1u << 2u;

[[nodiscard]] uint16_t EncodeCornerRadiusFixed4(float _fRadiusPx) noexcept
{
  const float fClamped = std::clamp(_fRadiusPx, 0.0f, 4095.9375f);
  return static_cast<uint16_t>(std::lround(fClamped * 16.0f));
}

[[nodiscard]] uint8_t EncodeBorderWidthFixed2(float _fWidthPx) noexcept
{
  const float fClamped = std::clamp(_fWidthPx, 0.0f, 63.75f);
  return static_cast<uint8_t>(std::lround(fClamped * 4.0f));
}

[[nodiscard]] uint32_t DecodeNextUtf8Codepoint(std::string_view _svText, size_t& _ruCursor) noexcept
{
  if (_ruCursor >= _svText.size())
  {
    return 0u;
  }

  const uint8_t uByte0 = static_cast<uint8_t>(_svText[_ruCursor]);
  if ((uByte0 & 0x80u) == 0u)
  {
    ++_ruCursor;
    return static_cast<uint32_t>(uByte0);
  }

  if (((uByte0 & 0xE0u) == 0xC0u) && (_ruCursor + 1u < _svText.size()))
  {
    const uint8_t uByte1 = static_cast<uint8_t>(_svText[_ruCursor + 1u]);
    if ((uByte1 & 0xC0u) == 0x80u)
    {
      _ruCursor += 2u;
      return (static_cast<uint32_t>(uByte0 & 0x1Fu) << 6u) |
             static_cast<uint32_t>(uByte1 & 0x3Fu);
    }
  }
  else if (((uByte0 & 0xF0u) == 0xE0u) && (_ruCursor + 2u < _svText.size()))
  {
    const uint8_t uByte1 = static_cast<uint8_t>(_svText[_ruCursor + 1u]);
    const uint8_t uByte2 = static_cast<uint8_t>(_svText[_ruCursor + 2u]);
    if (((uByte1 & 0xC0u) == 0x80u) && ((uByte2 & 0xC0u) == 0x80u))
    {
      _ruCursor += 3u;
      return (static_cast<uint32_t>(uByte0 & 0x0Fu) << 12u) |
             (static_cast<uint32_t>(uByte1 & 0x3Fu) << 6u) |
             static_cast<uint32_t>(uByte2 & 0x3Fu);
    }
  }
  else if (((uByte0 & 0xF8u) == 0xF0u) && (_ruCursor + 3u < _svText.size()))
  {
    const uint8_t uByte1 = static_cast<uint8_t>(_svText[_ruCursor + 1u]);
    const uint8_t uByte2 = static_cast<uint8_t>(_svText[_ruCursor + 2u]);
    const uint8_t uByte3 = static_cast<uint8_t>(_svText[_ruCursor + 3u]);
    if (((uByte1 & 0xC0u) == 0x80u) && ((uByte2 & 0xC0u) == 0x80u) && ((uByte3 & 0xC0u) == 0x80u))
    {
      _ruCursor += 4u;
      return (static_cast<uint32_t>(uByte0 & 0x07u) << 18u) |
             (static_cast<uint32_t>(uByte1 & 0x3Fu) << 12u) |
             (static_cast<uint32_t>(uByte2 & 0x3Fu) << 6u) |
             static_cast<uint32_t>(uByte3 & 0x3Fu);
    }
  }

  ++_ruCursor;
  return static_cast<uint32_t>('?');
}

[[nodiscard]] float MeasureSingleLineWidth(
    const CUiFontAsset& _roFont,
    std::string_view _svLine,
    float _fFontSizePx,
    float _fLetterSpacingPx) noexcept
{
  float fWidth = 0.0f;
  uint32_t uPrevCodepoint = 0u;
  bool bHasPrev = false;

  size_t uCursor = 0u;
  while (uCursor < _svLine.size())
  {
    const uint32_t uCp = DecodeNextUtf8Codepoint(_svLine, uCursor);
    if (uCp == static_cast<uint32_t>('\r'))
    {
      continue;
    }
    const SUiGlyphMetrics* pGlyph = _roFont.FindGlyph(uCp);
    if (pGlyph == nullptr)
    {
      continue;
    }
    if (bHasPrev)
    {
      fWidth += _roFont.GetKerningEm(uPrevCodepoint, uCp) * _fFontSizePx + _fLetterSpacingPx;
    }
    fWidth += pGlyph->m_fAdvanceEm * _fFontSizePx;
    uPrevCodepoint = uCp;
    bHasPrev = true;
  }

  return fWidth;
}

} // namespace

core::math::Mat4 SUiWorldCanvasDesc::BuildCanvasToWorldMatrix() const noexcept
{
  const float fVirtualW = (m_fVirtualWidth > 0.0f) ? m_fVirtualWidth : 1.0f;
  const float fVirtualH = (m_fVirtualHeight > 0.0f) ? m_fVirtualHeight : 1.0f;
  const float fWorldW = (m_fWorldWidthMeters > 0.0f) ? m_fWorldWidthMeters : 1.0f;
  const float fWorldH = (m_fWorldHeightMeters > 0.0f) ? m_fWorldHeightMeters : 1.0f;

  // Map virtual canvas pixels [0..W] x [0..H] (top-left origin, +X right, +Y down)
  // onto local 3D plane [-W_m/2..+W_m/2] x [+H_m/2..-H_m/2] at Z = 0.
  const float fScaleX = fWorldW / fVirtualW;
  const float fScaleY = -fWorldH / fVirtualH;
  const core::math::Vec3 v3LocalOrigin(-0.5f * fWorldW, 0.5f * fWorldH, 0.0f);

  const core::math::Mat4 m4CanvasToLocal =
      core::math::Mat4::Translate(v3LocalOrigin) *
      core::math::Mat4::Scale(core::math::Vec3(fScaleX, fScaleY, 1.0f));
  const core::math::Mat4 m4LocalToWorld =
      core::math::Mat4::Translate(m_v3WorldCenter) *
      core::math::Mat4::FromQuat(core::math::Normalize(m_qWorldRotation));

  return m4LocalToWorld * m4CanvasToLocal;
}

SUiWorldRayHit IntersectRayWithWorldCanvas(
    const core::math::Vec3& _rv3RayOrigin,
    const core::math::Vec3& _rv3RayDirNormalized,
    const SUiWorldCanvasDesc& _roCanvas,
    float _fMaxDistance) noexcept
{
  SUiWorldRayHit oHit{};
  if ((_roCanvas.m_fWorldWidthMeters <= 0.0f) ||
      (_roCanvas.m_fWorldHeightMeters <= 0.0f) ||
      (_roCanvas.m_fVirtualWidth <= 0.0f) ||
      (_roCanvas.m_fVirtualHeight <= 0.0f) ||
      (_fMaxDistance <= 0.0f))
  {
    return oHit;
  }

  const core::math::Mat4 m4Rot =
      core::math::Mat4::FromQuat(core::math::Normalize(_roCanvas.m_qWorldRotation));
  const core::math::Vec3 v3Right(m4Rot[0].m_fX, m4Rot[0].m_fY, m4Rot[0].m_fZ);
  const core::math::Vec3 v3Up(m4Rot[1].m_fX, m4Rot[1].m_fY, m4Rot[1].m_fZ);
  const core::math::Vec3 v3Normal(m4Rot[2].m_fX, m4Rot[2].m_fY, m4Rot[2].m_fZ);

  const float fDenom = core::math::Dot(_rv3RayDirNormalized, v3Normal);
  if (std::abs(fDenom) < 1e-6f)
  {
    return oHit;
  }

  // Front face normal points along +Z toward viewer; a front-facing ray has Dot(dir, normal) < 0.
  if (!_roCanvas.m_bDoubleSided && (fDenom >= 0.0f))
  {
    return oHit;
  }

  const core::math::Vec3 v3ToCenter = _roCanvas.m_v3WorldCenter - _rv3RayOrigin;
  const float fT = core::math::Dot(v3ToCenter, v3Normal) / fDenom;
  if ((fT < 0.0f) || (fT > _fMaxDistance))
  {
    return oHit;
  }

  const core::math::Vec3 v3WorldHit = _rv3RayOrigin + (_rv3RayDirNormalized * fT);
  const core::math::Vec3 v3LocalDelta = v3WorldHit - _roCanvas.m_v3WorldCenter;
  const float fLocalX = core::math::Dot(v3LocalDelta, v3Right);
  const float fLocalY = core::math::Dot(v3LocalDelta, v3Up);

  const float fHalfW = 0.5f * _roCanvas.m_fWorldWidthMeters;
  const float fHalfH = 0.5f * _roCanvas.m_fWorldHeightMeters;
  if ((std::abs(fLocalX) > fHalfW) || (std::abs(fLocalY) > fHalfH))
  {
    return oHit;
  }

  const float fNormU = (fLocalX + fHalfW) / _roCanvas.m_fWorldWidthMeters;
  const float fNormV = (fHalfH - fLocalY) / _roCanvas.m_fWorldHeightMeters;

  oHit.m_v3WorldHitPoint = v3WorldHit;
  oHit.m_v2CanvasPosition = core::math::Vec2(
      fNormU * _roCanvas.m_fVirtualWidth,
      fNormV * _roCanvas.m_fVirtualHeight);
  oHit.m_fRayDistance = fT;
  oHit.m_bHit = true;
  return oHit;
}

SUiRect ComputeSafeAreaRect(
    float _fViewportWidth,
    float _fViewportHeight,
    const SUiSafeAreaConfig& _roSafeArea) noexcept
{
  const float fViewportW = std::max(0.0f, _fViewportWidth);
  const float fViewportH = std::max(0.0f, _fViewportHeight);

  const float fOverscanX = std::clamp(_roSafeArea.m_fTvOverscanRatioX, 0.0f, 0.45f);
  const float fOverscanY = std::clamp(_roSafeArea.m_fTvOverscanRatioY, 0.0f, 0.45f);

  const float fLeft = std::max(std::max(0.0f, _roSafeArea.m_fInsetLeftPx), fViewportW * fOverscanX);
  const float fRight = std::max(std::max(0.0f, _roSafeArea.m_fInsetRightPx), fViewportW * fOverscanX);
  const float fTop = std::max(std::max(0.0f, _roSafeArea.m_fInsetTopPx), fViewportH * fOverscanY);
  const float fBottom = std::max(std::max(0.0f, _roSafeArea.m_fInsetBottomPx), fViewportH * fOverscanY);

  const float fSafeW = std::max(0.0f, fViewportW - fLeft - fRight);
  const float fSafeH = std::max(0.0f, fViewportH - fTop - fBottom);
  return SUiRect{fLeft, fTop, fSafeW, fSafeH};
}

SUiRect ResolveAnchoredRect(
    const SUiRect& _roParentRect,
    EUiAnchor _eAnchor,
    const core::math::Vec2& _rv2DesiredSize,
    const core::math::Vec2& _rv2Offset,
    const SUiMargins& _roMargins) noexcept
{
  const float fInnerX = _roParentRect.m_fX + _roMargins.m_fLeft;
  const float fInnerY = _roParentRect.m_fY + _roMargins.m_fTop;
  const float fInnerW = std::max(0.0f, _roParentRect.m_fWidth - _roMargins.m_fLeft - _roMargins.m_fRight);
  const float fInnerH = std::max(0.0f, _roParentRect.m_fHeight - _roMargins.m_fTop - _roMargins.m_fBottom);

  const float fW = std::max(0.0f, _rv2DesiredSize.m_fX);
  const float fH = std::max(0.0f, _rv2DesiredSize.m_fY);

  SUiRect oResult{fInnerX, fInnerY, fW, fH};

  switch (_eAnchor)
  {
    case EUiAnchor::TopLeft:
      break;
    case EUiAnchor::TopCenter:
      oResult.m_fX = fInnerX + (fInnerW - fW) * 0.5f;
      break;
    case EUiAnchor::TopRight:
      oResult.m_fX = fInnerX + (fInnerW - fW);
      break;
    case EUiAnchor::CenterLeft:
      oResult.m_fY = fInnerY + (fInnerH - fH) * 0.5f;
      break;
    case EUiAnchor::Center:
      oResult.m_fX = fInnerX + (fInnerW - fW) * 0.5f;
      oResult.m_fY = fInnerY + (fInnerH - fH) * 0.5f;
      break;
    case EUiAnchor::CenterRight:
      oResult.m_fX = fInnerX + (fInnerW - fW);
      oResult.m_fY = fInnerY + (fInnerH - fH) * 0.5f;
      break;
    case EUiAnchor::BottomLeft:
      oResult.m_fY = fInnerY + (fInnerH - fH);
      break;
    case EUiAnchor::BottomCenter:
      oResult.m_fX = fInnerX + (fInnerW - fW) * 0.5f;
      oResult.m_fY = fInnerY + (fInnerH - fH);
      break;
    case EUiAnchor::BottomRight:
      oResult.m_fX = fInnerX + (fInnerW - fW);
      oResult.m_fY = fInnerY + (fInnerH - fH);
      break;
    case EUiAnchor::StretchTop:
      oResult.m_fWidth = fInnerW;
      break;
    case EUiAnchor::StretchBottom:
      oResult.m_fY = fInnerY + (fInnerH - fH);
      oResult.m_fWidth = fInnerW;
      break;
    case EUiAnchor::StretchLeft:
      oResult.m_fHeight = fInnerH;
      break;
    case EUiAnchor::StretchRight:
      oResult.m_fX = fInnerX + (fInnerW - fW);
      oResult.m_fHeight = fInnerH;
      break;
    case EUiAnchor::StretchFill:
      oResult.m_fWidth = fInnerW;
      oResult.m_fHeight = fInnerH;
      break;
  }

  oResult.m_fX += _rv2Offset.m_fX;
  oResult.m_fY += _rv2Offset.m_fY;
  return oResult;
}

void CUiLayoutContext::Reserve(uint32_t _uMaxQuads, uint32_t _uMaxWidgets, uint32_t _uMaxCanvases)
{
  m_vctQuads.reserve(_uMaxQuads);
  m_vctWidgets.reserve(_uMaxWidgets);
  m_vctCanvasSlices.reserve(_uMaxCanvases);
}

void CUiLayoutContext::BeginFrame(
    float _fViewportWidth,
    float _fViewportHeight,
    const SUiSafeAreaConfig& _roSafeArea,
    float _fUiScale) noexcept
{
  m_vctQuads.clear();
  m_vctCanvasSlices.clear();
  m_vctWidgets.clear();

  m_fUiScale = (_fUiScale > 0.0f) ? _fUiScale : 1.0f;
  m_oSafeAreaConfig = _roSafeArea;

  const float fInvScale = 1.0f / m_fUiScale;
  const float fVirtualW = std::max(0.0f, _fViewportWidth) * fInvScale;
  const float fVirtualH = std::max(0.0f, _fViewportHeight) * fInvScale;

  m_oViewportRect = SUiRect{0.0f, 0.0f, fVirtualW, fVirtualH};

  SUiSafeAreaConfig oScaledSafeArea = _roSafeArea;
  oScaledSafeArea.m_fInsetLeftPx *= fInvScale;
  oScaledSafeArea.m_fInsetTopPx *= fInvScale;
  oScaledSafeArea.m_fInsetRightPx *= fInvScale;
  oScaledSafeArea.m_fInsetBottomPx *= fInvScale;
  m_oSafeAreaRect = ComputeSafeAreaRect(fVirtualW, fVirtualH, oScaledSafeArea);

  m_uContainerDepth = 0u;
  m_uClipDepth = 0u;
  m_bCanvasOpen = false;
  m_uActiveCanvasId = kScreenSpaceCanvasId;
  m_uActiveCanvasSliceIndex = 0u;

  (void)BeginScreenCanvas(kScreenSpaceCanvasId, fVirtualW, fVirtualH);
}

void CUiLayoutContext::EndFrame() noexcept
{
  EndCanvas();
}

bool CUiLayoutContext::BeginScreenCanvas(
    UiCanvasId _uCanvasId,
    float _fVirtualWidth,
    float _fVirtualHeight) noexcept
{
  if (m_bCanvasOpen)
  {
    EndCanvas();
  }

  const float fW = (_fVirtualWidth > 0.0f) ? _fVirtualWidth : m_oViewportRect.m_fWidth;
  const float fH = (_fVirtualHeight > 0.0f) ? _fVirtualHeight : m_oViewportRect.m_fHeight;

  SUiCanvasDrawSlice oSlice{};
  oSlice.m_uCanvasId = _uCanvasId;
  oSlice.m_eProjectionMode = EUiProjectionMode::ScreenSpace2D;
  oSlice.m_fVirtualWidth = fW;
  oSlice.m_fVirtualHeight = fH;
  oSlice.m_fSdfPixelRange = (m_pDefaultFont != nullptr) ? m_pDefaultFont->m_fDistanceRangePx : 4.0f;
  oSlice.m_uFirstQuad = static_cast<uint32_t>(m_vctQuads.size());
  oSlice.m_uQuadCount = 0u;

  m_uActiveCanvasSliceIndex = static_cast<uint32_t>(m_vctCanvasSlices.size());
  m_vctCanvasSlices.push_back(oSlice);
  m_uActiveCanvasId = _uCanvasId;
  m_bCanvasOpen = true;

  m_uContainerDepth = 0u;
  m_uClipDepth = 1u;
  m_aoClipStack[0] = SUiRect{0.0f, 0.0f, fW, fH};
  return true;
}

bool CUiLayoutContext::BeginWorldCanvas(
    UiCanvasId _uCanvasId,
    const SUiWorldCanvasDesc& _roWorldDesc) noexcept
{
  if ((_roWorldDesc.m_fVirtualWidth <= 0.0f) ||
      (_roWorldDesc.m_fVirtualHeight <= 0.0f) ||
      (_roWorldDesc.m_fWorldWidthMeters <= 0.0f) ||
      (_roWorldDesc.m_fWorldHeightMeters <= 0.0f))
  {
    return false;
  }

  if (m_bCanvasOpen)
  {
    EndCanvas();
  }

  SUiCanvasDrawSlice oSlice{};
  oSlice.m_uCanvasId = _uCanvasId;
  oSlice.m_eProjectionMode = EUiProjectionMode::WorldSpace3D;
  oSlice.m_fVirtualWidth = _roWorldDesc.m_fVirtualWidth;
  oSlice.m_fVirtualHeight = _roWorldDesc.m_fVirtualHeight;
  oSlice.m_fSdfPixelRange = (m_pDefaultFont != nullptr) ? m_pDefaultFont->m_fDistanceRangePx : 4.0f;
  oSlice.m_oWorldDesc = _roWorldDesc;
  oSlice.m_uFirstQuad = static_cast<uint32_t>(m_vctQuads.size());
  oSlice.m_uQuadCount = 0u;

  m_uActiveCanvasSliceIndex = static_cast<uint32_t>(m_vctCanvasSlices.size());
  m_vctCanvasSlices.push_back(oSlice);
  m_uActiveCanvasId = _uCanvasId;
  m_bCanvasOpen = true;

  m_uContainerDepth = 0u;
  m_uClipDepth = 1u;
  m_aoClipStack[0] = SUiRect{0.0f, 0.0f, _roWorldDesc.m_fVirtualWidth, _roWorldDesc.m_fVirtualHeight};
  return true;
}

void CUiLayoutContext::EndCanvas() noexcept
{
  if (!m_bCanvasOpen)
  {
    return;
  }

  if (m_uActiveCanvasSliceIndex < m_vctCanvasSlices.size())
  {
    SUiCanvasDrawSlice& roSlice = m_vctCanvasSlices[m_uActiveCanvasSliceIndex];
    const uint32_t uTotalQuads = static_cast<uint32_t>(m_vctQuads.size());
    roSlice.m_uQuadCount = (uTotalQuads >= roSlice.m_uFirstQuad) ? (uTotalQuads - roSlice.m_uFirstQuad) : 0u;
  }

  m_uContainerDepth = 0u;
  m_uClipDepth = 0u;
  m_bCanvasOpen = false;
}

const SUiRect& CUiLayoutContext::GetCurrentParentRect() const noexcept
{
  if (m_uContainerDepth > 0u)
  {
    return m_aoContainerStack[m_uContainerDepth - 1u].m_oContentRect;
  }

  if (m_bCanvasOpen &&
      (m_uActiveCanvasSliceIndex < m_vctCanvasSlices.size()) &&
      (m_vctCanvasSlices[m_uActiveCanvasSliceIndex].m_eProjectionMode == EUiProjectionMode::WorldSpace3D))
  {
    return m_aoClipStack[0];
  }

  return m_oSafeAreaRect;
}

bool CUiLayoutContext::BeginContainer(const SUiContainerDesc& _roDesc) noexcept
{
  if (!m_bCanvasOpen || (m_uContainerDepth >= kMaxUiContainerDepth))
  {
    return false;
  }

  const SUiRect& roParent = GetCurrentParentRect();
  const SUiRect oOuterRect = ResolveAnchoredRect(
      roParent,
      _roDesc.m_eAnchor,
      _roDesc.m_v2Size,
      _roDesc.m_v2Offset,
      _roDesc.m_oMargins);

  if (_roDesc.m_bDrawBackground)
  {
    DrawPanel(oOuterRect, _roDesc.m_oBackgroundStyle);
  }

  const float fContentX = oOuterRect.m_fX + _roDesc.m_oPadding.m_fLeft;
  const float fContentY = oOuterRect.m_fY + _roDesc.m_oPadding.m_fTop;
  const float fContentW =
      std::max(0.0f, oOuterRect.m_fWidth - _roDesc.m_oPadding.m_fLeft - _roDesc.m_oPadding.m_fRight);
  const float fContentH =
      std::max(0.0f, oOuterRect.m_fHeight - _roDesc.m_oPadding.m_fTop - _roDesc.m_oPadding.m_fBottom);

  SContainerFrame& roFrame = m_aoContainerStack[m_uContainerDepth];
  roFrame.m_oOuterRect = oOuterRect;
  roFrame.m_oContentRect = SUiRect{fContentX, fContentY, fContentW, fContentH};
  roFrame.m_eAxis = _roDesc.m_eAxis;
  roFrame.m_fCursorOffset = 0.0f;
  roFrame.m_fItemSpacingPx = std::max(0.0f, _roDesc.m_fItemSpacingPx);

  ++m_uContainerDepth;
  return true;
}

SUiRect CUiLayoutContext::AllocateSlot(
    const core::math::Vec2& _rv2ItemSize,
    const SUiMargins& _roItemMargins) noexcept
{
  if (m_uContainerDepth == 0u)
  {
    return ResolveAnchoredRect(
        GetCurrentParentRect(),
        EUiAnchor::TopLeft,
        _rv2ItemSize,
        core::math::Vec2::Zero(),
        _roItemMargins);
  }

  SContainerFrame& roFrame = m_aoContainerStack[m_uContainerDepth - 1u];
  const SUiRect& roContent = roFrame.m_oContentRect;

  if (roFrame.m_eAxis == EUiContainerAxis::Vertical)
  {
    const float fAvailW = std::max(0.0f, roContent.m_fWidth - _roItemMargins.m_fLeft - _roItemMargins.m_fRight);
    const float fItemW = (_rv2ItemSize.m_fX > 0.0f) ? _rv2ItemSize.m_fX : fAvailW;
    const float fItemH = std::max(0.0f, _rv2ItemSize.m_fY);

    const SUiRect oSlot{
        roContent.m_fX + _roItemMargins.m_fLeft,
        roContent.m_fY + roFrame.m_fCursorOffset + _roItemMargins.m_fTop,
        fItemW,
        fItemH};

    roFrame.m_fCursorOffset += _roItemMargins.m_fTop + fItemH + _roItemMargins.m_fBottom + roFrame.m_fItemSpacingPx;
    return oSlot;
  }

  if (roFrame.m_eAxis == EUiContainerAxis::Horizontal)
  {
    const float fAvailH = std::max(0.0f, roContent.m_fHeight - _roItemMargins.m_fTop - _roItemMargins.m_fBottom);
    const float fItemW = std::max(0.0f, _rv2ItemSize.m_fX);
    const float fItemH = (_rv2ItemSize.m_fY > 0.0f) ? _rv2ItemSize.m_fY : fAvailH;

    const SUiRect oSlot{
        roContent.m_fX + roFrame.m_fCursorOffset + _roItemMargins.m_fLeft,
        roContent.m_fY + _roItemMargins.m_fTop,
        fItemW,
        fItemH};

    roFrame.m_fCursorOffset += _roItemMargins.m_fLeft + fItemW + _roItemMargins.m_fRight + roFrame.m_fItemSpacingPx;
    return oSlot;
  }

  return SUiRect{
      roContent.m_fX + _roItemMargins.m_fLeft,
      roContent.m_fY + _roItemMargins.m_fTop,
      std::max(0.0f, _rv2ItemSize.m_fX),
      std::max(0.0f, _rv2ItemSize.m_fY)};
}

SUiRect CUiLayoutContext::PlaceAnchored(
    EUiAnchor _eAnchor,
    const core::math::Vec2& _rv2Size,
    const core::math::Vec2& _rv2Offset,
    const SUiMargins& _roMargins) const noexcept
{
  return ResolveAnchoredRect(GetCurrentParentRect(), _eAnchor, _rv2Size, _rv2Offset, _roMargins);
}

void CUiLayoutContext::EndContainer() noexcept
{
  if (m_uContainerDepth > 0u)
  {
    --m_uContainerDepth;
  }
}

bool CUiLayoutContext::PushClipRect(const SUiRect& _roClipRect, bool _bIntersectCurrent) noexcept
{
  if (m_uClipDepth >= kMaxUiClipStackDepth)
  {
    return false;
  }

  SUiRect oEffective = _roClipRect;
  if (_bIntersectCurrent && (m_uClipDepth > 0u))
  {
    oEffective = SUiRect::Intersect(m_aoClipStack[m_uClipDepth - 1u], _roClipRect);
  }

  m_aoClipStack[m_uClipDepth] = oEffective;
  ++m_uClipDepth;
  return true;
}

void CUiLayoutContext::PopClipRect() noexcept
{
  if (m_uClipDepth > 1u)
  {
    --m_uClipDepth;
  }
}

const SUiRect& CUiLayoutContext::GetCurrentClipRect() const noexcept
{
  if (m_uClipDepth > 0u)
  {
    return m_aoClipStack[m_uClipDepth - 1u];
  }
  return m_oViewportRect;
}

void CUiLayoutContext::DrawPanel(const SUiRect& _roRect, const SUiPanelStyle& _roStyle) noexcept
{
  if (!m_bCanvasOpen || (_roRect.m_fWidth <= 0.0f) || (_roRect.m_fHeight <= 0.0f))
  {
    return;
  }

  SGpuUiQuad oQuad{};
  oQuad.m_afRect[0] = _roRect.m_fX;
  oQuad.m_afRect[1] = _roRect.m_fY;
  oQuad.m_afRect[2] = _roRect.m_fWidth;
  oQuad.m_afRect[3] = _roRect.m_fHeight;
  oQuad.m_afUvRect[0] = 0.0f;
  oQuad.m_afUvRect[1] = 0.0f;
  oQuad.m_afUvRect[2] = 1.0f;
  oQuad.m_afUvRect[3] = 1.0f;
  oQuad.m_uColorRgba8 = PackUiColorRgba8(_roStyle.m_oFillColor);
  oQuad.m_uBorderColorRgba8 = PackUiColorRgba8(_roStyle.m_oBorderColor);
  oQuad.m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  oQuad.m_uCornerRadiusFixed4 = EncodeCornerRadiusFixed4(_roStyle.m_fCornerRadiusPx);
  oQuad.m_uBorderWidthFixed2 = EncodeBorderWidthFixed2(_roStyle.m_fBorderWidthPx);
  oQuad.m_uShaderFlags = static_cast<uint8_t>(EUiQuadShaderMode::SolidRoundedRect);

  EmitQuad(oQuad);
}

void CUiLayoutContext::DrawImage(
    const SUiRect& _roRect,
    uint32_t _uTextureBindlessIndex,
    render::Color _oTint,
    const core::math::Vec4& _rv4UvRect,
    float _fCornerRadiusPx) noexcept
{
  if (!m_bCanvasOpen || (_roRect.m_fWidth <= 0.0f) || (_roRect.m_fHeight <= 0.0f))
  {
    return;
  }

  SGpuUiQuad oQuad{};
  oQuad.m_afRect[0] = _roRect.m_fX;
  oQuad.m_afRect[1] = _roRect.m_fY;
  oQuad.m_afRect[2] = _roRect.m_fWidth;
  oQuad.m_afRect[3] = _roRect.m_fHeight;
  oQuad.m_afUvRect[0] = _rv4UvRect.m_fX;
  oQuad.m_afUvRect[1] = _rv4UvRect.m_fY;
  oQuad.m_afUvRect[2] = _rv4UvRect.m_fZ;
  oQuad.m_afUvRect[3] = _rv4UvRect.m_fW;
  oQuad.m_uColorRgba8 = PackUiColorRgba8(_oTint);
  oQuad.m_uBorderColorRgba8 = 0u;
  oQuad.m_uTextureBindlessIndex = _uTextureBindlessIndex;
  oQuad.m_uCornerRadiusFixed4 = EncodeCornerRadiusFixed4(_fCornerRadiusPx);
  oQuad.m_uBorderWidthFixed2 = 0u;
  oQuad.m_uShaderFlags = static_cast<uint8_t>(EUiQuadShaderMode::TexturedRgba);

  EmitQuad(oQuad);
}

void CUiLayoutContext::DrawProgressBar(
    const SUiRect& _roRect,
    float _fNormalizedFill01,
    const SUiPanelStyle& _roTrackStyle,
    render::Color _oFillColor) noexcept
{
  if (!m_bCanvasOpen || (_roRect.m_fWidth <= 0.0f) || (_roRect.m_fHeight <= 0.0f))
  {
    return;
  }

  DrawPanel(_roRect, _roTrackStyle);

  const float fClampedFill = std::clamp(_fNormalizedFill01, 0.0f, 1.0f);
  if (fClampedFill <= 0.0f)
  {
    return;
  }

  const float fInset = std::max(0.0f, _roTrackStyle.m_fBorderWidthPx);
  const float fInnerW = std::max(0.0f, _roRect.m_fWidth - 2.0f * fInset);
  const float fInnerH = std::max(0.0f, _roRect.m_fHeight - 2.0f * fInset);
  const float fFillW = fInnerW * fClampedFill;
  if ((fFillW <= 0.0f) || (fInnerH <= 0.0f))
  {
    return;
  }

  SUiPanelStyle oFillStyle{};
  oFillStyle.m_oFillColor = _oFillColor;
  oFillStyle.m_oBorderColor = render::Color{0, 0, 0, 0};
  oFillStyle.m_fCornerRadiusPx = std::max(0.0f, _roTrackStyle.m_fCornerRadiusPx - fInset);
  oFillStyle.m_fBorderWidthPx = 0.0f;

  DrawPanel(SUiRect{_roRect.m_fX + fInset, _roRect.m_fY + fInset, fFillW, fInnerH}, oFillStyle);
}

uint32_t CUiLayoutContext::DrawTextUtf8(
    const SUiRect& _roBounds,
    std::string_view _svUtf8Text,
    const SUiTextStyle& _roStyle,
    const assets::CAssetManager* _pAssetManager) noexcept
{
  if (!m_bCanvasOpen || _svUtf8Text.empty() || (_roStyle.m_fFontSizePx <= 0.0f))
  {
    return 0u;
  }

  const CUiFontAsset* pFont = _roStyle.m_pDirectFont;
  if ((pFont == nullptr) && (_pAssetManager != nullptr) && _roStyle.m_hFont.IsValid())
  {
    pFont = _pAssetManager->Get(_roStyle.m_hFont);
  }
  if (pFont == nullptr)
  {
    pFont = m_pDefaultFont;
  }
  if ((pFont == nullptr) || !pFont->IsValid())
  {
    return 0u;
  }

  if ((m_uActiveCanvasSliceIndex < m_vctCanvasSlices.size()) && (pFont->m_fDistanceRangePx > 0.0f))
  {
    m_vctCanvasSlices[m_uActiveCanvasSliceIndex].m_fSdfPixelRange = pFont->m_fDistanceRangePx;
  }

  // Count lines without heap allocation.
  uint32_t uLineCount = 1u;
  for (char cCh : _svUtf8Text)
  {
    if (cCh == '\n')
    {
      ++uLineCount;
    }
  }

  const float fFontSize = _roStyle.m_fFontSizePx;
  const float fLineHeightPx = pFont->m_fLineHeightEm * fFontSize;
  const float fTotalHeight = static_cast<float>(uLineCount) * fLineHeightPx;

  float fStartY = _roBounds.m_fY;
  switch (_roStyle.m_eVerticalAlign)
  {
    case EUiTextVerticalAlign::Top:
      fStartY = _roBounds.m_fY;
      break;
    case EUiTextVerticalAlign::Middle:
      fStartY = _roBounds.m_fY + (_roBounds.m_fHeight - fTotalHeight) * 0.5f;
      break;
    case EUiTextVerticalAlign::Bottom:
      fStartY = _roBounds.m_fY + (_roBounds.m_fHeight - fTotalHeight);
      break;
  }

  const uint8_t uBaseMode = static_cast<uint8_t>(
      (pFont->m_eAtlasKind == EUiFontAtlasKind::Msdf)
          ? EUiQuadShaderMode::MsdfGlyph
          : EUiQuadShaderMode::SdfGlyph);
  const bool bUseOutline = (_roStyle.m_fOutlineWidthPx > 0.0f) && (_roStyle.m_oOutlineColor.a > 0u);
  const uint8_t uShaderFlags = bUseOutline ? static_cast<uint8_t>(uBaseMode | kUiShaderFlagSdfOutline) : uBaseMode;
  const uint32_t uPackedColor = PackUiColorRgba8(_roStyle.m_oColor);
  const uint32_t uPackedOutline = PackUiColorRgba8(_roStyle.m_oOutlineColor);
  const uint8_t uOutlineFixed2 = bUseOutline ? EncodeBorderWidthFixed2(_roStyle.m_fOutlineWidthPx) : 0u;

  uint32_t uEmittedQuads = 0u;
  uint32_t uLineIndex = 0u;
  size_t uLineStart = 0u;

  while (uLineStart <= _svUtf8Text.size())
  {
    const size_t uNewlinePos = _svUtf8Text.find('\n', uLineStart);
    const size_t uLineEnd = (uNewlinePos == std::string_view::npos) ? _svUtf8Text.size() : uNewlinePos;
    const std::string_view svLine = _svUtf8Text.substr(uLineStart, uLineEnd - uLineStart);

    const float fLineWidth =
        MeasureSingleLineWidth(*pFont, svLine, fFontSize, _roStyle.m_fLetterSpacingPx);

    float fCursorX = _roBounds.m_fX;
    switch (_roStyle.m_eAlign)
    {
      case EUiTextAlign::Left:
        fCursorX = _roBounds.m_fX;
        break;
      case EUiTextAlign::Center:
        fCursorX = _roBounds.m_fX + (_roBounds.m_fWidth - fLineWidth) * 0.5f;
        break;
      case EUiTextAlign::Right:
        fCursorX = _roBounds.m_fX + (_roBounds.m_fWidth - fLineWidth);
        break;
    }

    const float fBaselineY =
        fStartY + static_cast<float>(uLineIndex) * fLineHeightPx + pFont->m_fAscenderEm * fFontSize;

    uint32_t uPrevCodepoint = 0u;
    bool bHasPrev = false;
    size_t uCursor = 0u;
    while (uCursor < svLine.size())
    {
      const uint32_t uCp = DecodeNextUtf8Codepoint(svLine, uCursor);
      if (uCp == static_cast<uint32_t>('\r'))
      {
        continue;
      }

      const SUiGlyphMetrics* pGlyph = pFont->FindGlyph(uCp);
      if (pGlyph == nullptr)
      {
        continue;
      }

      if (bHasPrev)
      {
        fCursorX += pFont->GetKerningEm(uPrevCodepoint, uCp) * fFontSize + _roStyle.m_fLetterSpacingPx;
      }

      if (pGlyph->m_bHasQuad)
      {
        const float fQuadX = fCursorX + pGlyph->m_fPlaneLeftEm * fFontSize;
        const float fQuadY = fBaselineY - pGlyph->m_fPlaneTopEm * fFontSize;
        const float fQuadW = (pGlyph->m_fPlaneRightEm - pGlyph->m_fPlaneLeftEm) * fFontSize;
        const float fQuadH = (pGlyph->m_fPlaneTopEm - pGlyph->m_fPlaneBottomEm) * fFontSize;

        if ((fQuadW > 0.0f) && (fQuadH > 0.0f))
        {
          SGpuUiQuad oQuad{};
          oQuad.m_afRect[0] = fQuadX;
          oQuad.m_afRect[1] = fQuadY;
          oQuad.m_afRect[2] = fQuadW;
          oQuad.m_afRect[3] = fQuadH;
          oQuad.m_afUvRect[0] = pGlyph->m_fAtlasU0;
          oQuad.m_afUvRect[1] = pGlyph->m_fAtlasV0;
          oQuad.m_afUvRect[2] = pGlyph->m_fAtlasU1;
          oQuad.m_afUvRect[3] = pGlyph->m_fAtlasV1;
          oQuad.m_uColorRgba8 = uPackedColor;
          oQuad.m_uBorderColorRgba8 = uPackedOutline;
          oQuad.m_uTextureBindlessIndex = pFont->m_uAtlasBindlessIndex;
          oQuad.m_uCornerRadiusFixed4 = 0u;
          oQuad.m_uBorderWidthFixed2 = uOutlineFixed2;
          oQuad.m_uShaderFlags = uShaderFlags;

          EmitQuad(oQuad);
          ++uEmittedQuads;
        }
      }

      fCursorX += pGlyph->m_fAdvanceEm * fFontSize;
      uPrevCodepoint = uCp;
      bHasPrev = true;
    }

    if (uNewlinePos == std::string_view::npos)
    {
      break;
    }
    uLineStart = uNewlinePos + 1u;
    ++uLineIndex;
  }

  return uEmittedQuads;
}

void CUiLayoutContext::RegisterInteractiveWidget(const SUiInteractiveWidgetRecord& _roWidget) noexcept
{
  SUiInteractiveWidgetRecord oRecord = _roWidget;
  if (m_bCanvasOpen && (oRecord.m_uCanvasId == kScreenSpaceCanvasId) && (m_uActiveCanvasId != kScreenSpaceCanvasId))
  {
    oRecord.m_uCanvasId = m_uActiveCanvasId;
  }
  m_vctWidgets.push_back(oRecord);
}

const SUiCanvasDrawSlice* CUiLayoutContext::FindCanvasSlice(UiCanvasId _uCanvasId) const noexcept
{
  for (const SUiCanvasDrawSlice& roSlice : m_vctCanvasSlices)
  {
    if (roSlice.m_uCanvasId == _uCanvasId)
    {
      return &roSlice;
    }
  }
  return nullptr;
}

void CUiLayoutContext::EmitQuad(const SGpuUiQuad& _roQuad) noexcept
{
  SGpuUiQuad oQuad = _roQuad;
  const SUiRect& roClip = GetCurrentClipRect();
  oQuad.m_afClipRect[0] = roClip.MinX();
  oQuad.m_afClipRect[1] = roClip.MinY();
  oQuad.m_afClipRect[2] = roClip.MaxX();
  oQuad.m_afClipRect[3] = roClip.MaxY();
  m_vctQuads.push_back(oQuad);
}

} // namespace ui
