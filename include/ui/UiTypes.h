#pragma once

#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "render/Types.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <string_view>
#include <type_traits>

namespace ui
{

// 64-bit deterministic widget identifier (FNV-1a hash of widget path/label, zero heap allocations).
using UiWidgetId = uint64_t;
inline constexpr UiWidgetId kInvalidUiWidgetId = 0ull;

using UiCanvasId = uint32_t;
inline constexpr UiCanvasId kScreenSpaceCanvasId = 0u;

[[nodiscard]] constexpr UiWidgetId HashUiWidgetId(
    std::string_view _svLabel,
    UiWidgetId _uSeed = 0xcbf29ce484222325ull) noexcept
{
  if (_svLabel.empty())
  {
    return kInvalidUiWidgetId;
  }

  uint64_t uHash = (_uSeed == 0ull) ? 0xcbf29ce484222325ull : _uSeed;
  for (char cCh : _svLabel)
  {
    uHash ^= static_cast<uint64_t>(static_cast<unsigned char>(cCh));
    uHash *= 0x100000001b3ull;
  }
  return (uHash == 0ull) ? 1ull : uHash;
}

// Canvas projection domain (F7-04a): 2D HUD overlay or 3D World-Space diegetic / Meta Quest XR quad.
enum class EUiProjectionMode : uint8_t
{
  ScreenSpace2D = 0u,
  WorldSpace3D = 1u
};

// Minimalist anchor presets relative to parent container or Safe Area rect (no Flexbox/CSS engine).
enum class EUiAnchor : uint8_t
{
  TopLeft = 0u,
  TopCenter,
  TopRight,
  CenterLeft,
  Center,
  CenterRight,
  BottomLeft,
  BottomCenter,
  BottomRight,
  StretchTop,
  StretchBottom,
  StretchLeft,
  StretchRight,
  StretchFill
};

// Simple single-axis linear container flow direction.
enum class EUiContainerAxis : uint8_t
{
  None = 0u,
  Horizontal,
  Vertical
};

// Horizontal text alignment inside a resolved bounding rect.
enum class EUiTextAlign : uint8_t
{
  Left = 0u,
  Center,
  Right
};

// Vertical text alignment inside a resolved bounding rect.
enum class EUiTextVerticalAlign : uint8_t
{
  Top = 0u,
  Middle,
  Bottom
};

// Fragment shader evaluation mode encoded into SGpuUiQuad::m_uShaderFlags (bits 0..1).
enum class EUiQuadShaderMode : uint8_t
{
  SolidRoundedRect = 0u,
  TexturedRgba = 1u,
  SdfGlyph = 2u,
  MsdfGlyph = 3u
};

// 2D axis-aligned rectangle in virtual canvas pixels (origin at top-left: +X right, +Y down).
struct SUiRect
{
  float m_fX = 0.0f;
  float m_fY = 0.0f;
  float m_fWidth = 0.0f;
  float m_fHeight = 0.0f;

  [[nodiscard]] constexpr float MinX() const noexcept
  {
    return m_fX;
  }

  [[nodiscard]] constexpr float MinY() const noexcept
  {
    return m_fY;
  }

  [[nodiscard]] constexpr float MaxX() const noexcept
  {
    return m_fX + m_fWidth;
  }

  [[nodiscard]] constexpr float MaxY() const noexcept
  {
    return m_fY + m_fHeight;
  }

  [[nodiscard]] constexpr core::math::Vec2 Center() const noexcept
  {
    return core::math::Vec2(m_fX + m_fWidth * 0.5f, m_fY + m_fHeight * 0.5f);
  }

  [[nodiscard]] constexpr bool Contains(const core::math::Vec2& _rv2Point) const noexcept
  {
    return (_rv2Point.m_fX >= m_fX) && (_rv2Point.m_fX <= (m_fX + m_fWidth)) &&
           (_rv2Point.m_fY >= m_fY) && (_rv2Point.m_fY <= (m_fY + m_fHeight));
  }

  [[nodiscard]] static constexpr SUiRect Intersect(
      const SUiRect& _roA,
      const SUiRect& _roB) noexcept
  {
    const float fMinX = (_roA.MinX() > _roB.MinX()) ? _roA.MinX() : _roB.MinX();
    const float fMinY = (_roA.MinY() > _roB.MinY()) ? _roA.MinY() : _roB.MinY();
    const float fMaxX = (_roA.MaxX() < _roB.MaxX()) ? _roA.MaxX() : _roB.MaxX();
    const float fMaxY = (_roA.MaxY() < _roB.MaxY()) ? _roA.MaxY() : _roB.MaxY();
    const float fW = (fMaxX > fMinX) ? (fMaxX - fMinX) : 0.0f;
    const float fH = (fMaxY > fMinY) ? (fMaxY - fMinY) : 0.0f;
    return SUiRect{fMinX, fMinY, fW, fH};
  }
};

// 4-edge box margins / padding in virtual pixels.
struct SUiMargins
{
  float m_fLeft = 0.0f;
  float m_fTop = 0.0f;
  float m_fRight = 0.0f;
  float m_fBottom = 0.0f;

  [[nodiscard]] static constexpr SUiMargins Uniform(float _fAll) noexcept
  {
    return SUiMargins{_fAll, _fAll, _fAll, _fAll};
  }

  [[nodiscard]] static constexpr SUiMargins Symmetric(float _fHorizontal, float _fVertical) noexcept
  {
    return SUiMargins{_fHorizontal, _fVertical, _fHorizontal, _fVertical};
  }
};

// Safe Area insets combining OS hardware insets (iOS/Android notch & home bar) with optional
// console TV overscan percentage [0.0f .. 0.15f] (F7-04a).
struct SUiSafeAreaConfig
{
  float m_fInsetLeftPx = 0.0f;
  float m_fInsetTopPx = 0.0f;
  float m_fInsetRightPx = 0.0f;
  float m_fInsetBottomPx = 0.0f;
  float m_fTvOverscanRatioX = 0.0f; // e.g. 0.05f = 5% console title-safe horizontal margin
  float m_fTvOverscanRatioY = 0.0f;

  [[nodiscard]] static constexpr SUiSafeAreaConfig FromRenderInsets(
      const render::SafeAreaInsets& _roInsets,
      float _fTvOverscanRatio = 0.0f) noexcept
  {
    return SUiSafeAreaConfig{
        _roInsets.left,
        _roInsets.top,
        _roInsets.right,
        _roInsets.bottom,
        _fTvOverscanRatio,
        _fTvOverscanRatio};
  }
};

// Packed RGBA8 color utility for GPU quad payloads.
[[nodiscard]] constexpr uint32_t PackUiColorRgba8(render::Color _oColor) noexcept
{
  return static_cast<uint32_t>(_oColor.r) |
         (static_cast<uint32_t>(_oColor.g) << 8u) |
         (static_cast<uint32_t>(_oColor.b) << 16u) |
         (static_cast<uint32_t>(_oColor.a) << 24u);
}

// 3D World-Space UI Canvas surface descriptor in Right-Handed Y-Up space (F7-04a / F7-04b XR menus & diegetic HUD).
// Maps virtual canvas coordinates [0..m_fVirtualWidth] x [0..m_fVirtualHeight] onto a 3D planar quad centered at
// m_v3WorldCenter oriented by m_qWorldRotation (+X right, +Y up, +Z normal facing viewer, -Z back).
struct alignas(16) SUiWorldCanvasDesc
{
  core::math::Quat m_qWorldRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3WorldCenter = core::math::Vec3(0.0f, 1.5f, -2.0f);
  float m_fWorldWidthMeters = 1.6f;
  float m_fWorldHeightMeters = 0.9f;
  float m_fVirtualWidth = 1280.0f;
  float m_fVirtualHeight = 720.0f;
  bool m_bDepthTest = true;
  bool m_bDoubleSided = true;
  uint8_t m_auPad[2]{};

  // Builds the 4x4 column-major transform mapping virtual canvas pixels (x, y, 0, 1) -> World Space.
  [[nodiscard]] core::math::Mat4 BuildCanvasToWorldMatrix() const noexcept;
};

static_assert(alignof(SUiWorldCanvasDesc) == 16, "ui::SUiWorldCanvasDesc must be 16-byte aligned.");

// Result of intersecting a 3D ray (e.g. Meta Quest hand aim ray) against an SUiWorldCanvasDesc quad.
struct SUiWorldRayHit
{
  core::math::Vec3 m_v3WorldHitPoint = core::math::Vec3::Zero();
  core::math::Vec2 m_v2CanvasPosition = core::math::Vec2::Zero();
  float m_fRayDistance = 0.0f;
  bool m_bHit = false;
};

[[nodiscard]] SUiWorldRayHit IntersectRayWithWorldCanvas(
    const core::math::Vec3& _rv3RayOrigin,
    const core::math::Vec3& _rv3RayDirNormalized,
    const SUiWorldCanvasDesc& _roCanvas,
    float _fMaxDistance = 100.0f) noexcept;

// 64-byte (exact 1 cache line) Vertex-Pulled GPU UI Quad instance uploaded into ring SSBO (slot 0).
// Matches std430 (GLSL) and Metal constant/device struct layout bit-for-bit with zero implicit padding.
struct alignas(16) SGpuUiQuad
{
  float m_afRect[4]{0.0f, 0.0f, 0.0f, 0.0f};     // x, y, width, height in canvas virtual pixels
  float m_afUvRect[4]{0.0f, 0.0f, 1.0f, 1.0f};   // u0, v0, u1, v1 in Bindless texture atlas
  float m_afClipRect[4]{0.0f, 0.0f, 1e6f, 1e6f}; // minX, minY, maxX, maxY scissor rect in canvas pixels
  uint32_t m_uColorRgba8 = 0xFFFFFFFFu;
  uint32_t m_uBorderColorRgba8 = 0x00000000u;
  uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  uint16_t m_uCornerRadiusFixed4 = 0u;  // Corner radius * 16.0f
  uint8_t m_uBorderWidthFixed2 = 0u;    // Border / SDF outline width * 4.0f
  uint8_t m_uShaderFlags = 0u;          // bits 0..1: EUiQuadShaderMode, bit 2: SDF outline enabled
};

static_assert(sizeof(SGpuUiQuad) == 64, "ui::SGpuUiQuad must occupy 64 bytes (1 cache line).");
static_assert(alignof(SGpuUiQuad) == 16, "ui::SGpuUiQuad must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGpuUiQuad>, "ui::SGpuUiQuad must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGpuUiQuad>, "ui::SGpuUiQuad must have standard layout.");

// 80-byte Push Constants / Uniform block per UI canvas draw call (well under Vulkan's 128B minimum limit).
struct alignas(16) SGpuUiPushConstants
{
  float m_afCanvasToClip[16]{}; // Orthographic 2D projection OR (ViewProj * CanvasToWorld) for 3D World-Space
  float m_fSdfPixelRange = 4.0f;
  uint32_t m_uQuadBaseOffset = 0u;
  uint32_t m_uFallbackWhiteBindlessIndex = render::kInvalidBindlessIndex;
  uint32_t m_uCanvasFlags = 0u;
};

static_assert(sizeof(SGpuUiPushConstants) == 80, "ui::SGpuUiPushConstants must occupy 80 bytes.");
static_assert(alignof(SGpuUiPushConstants) == 16, "ui::SGpuUiPushConstants must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGpuUiPushConstants>,
              "ui::SGpuUiPushConstants must be trivially copyable.");

} // namespace ui
