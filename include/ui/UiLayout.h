#pragma once

#include "ui/UiFontAsset.h"
#include "ui/UiTypes.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ui
{

inline constexpr uint32_t kMaxUiContainerDepth = 16u;
inline constexpr uint32_t kMaxUiClipStackDepth = 16u;

// Visual styling for simple rounded-rect panels, buttons, and progress bars.
struct SUiPanelStyle
{
  render::Color m_oFillColor{32, 38, 48, 230};
  render::Color m_oBorderColor{120, 138, 168, 255};
  float m_fCornerRadiusPx = 6.0f;
  float m_fBorderWidthPx = 1.5f;
};

// Visual styling for SDF / MSDF text runs.
struct SUiTextStyle
{
  scene::UiFontHandle m_hFont = scene::UiFontHandle::Invalid();
  const CUiFontAsset* m_pDirectFont = nullptr;
  render::Color m_oColor{245, 247, 250, 255};
  render::Color m_oOutlineColor{0, 0, 0, 200};
  float m_fFontSizePx = 24.0f;
  float m_fLetterSpacingPx = 0.0f;
  float m_fOutlineWidthPx = 0.0f;
  EUiTextAlign m_eAlign = EUiTextAlign::Left;
  EUiTextVerticalAlign m_eVerticalAlign = EUiTextVerticalAlign::Middle;
};

// Parameters for minimalist horizontal/vertical linear stack containers (no Flexbox/CSS).
struct SUiContainerDesc
{
  EUiContainerAxis m_eAxis = EUiContainerAxis::Vertical;
  EUiAnchor m_eAnchor = EUiAnchor::Center;
  core::math::Vec2 m_v2Size = core::math::Vec2(320.0f, 240.0f);
  core::math::Vec2 m_v2Offset = core::math::Vec2::Zero();
  SUiMargins m_oMargins{};
  SUiMargins m_oPadding = SUiMargins::Uniform(12.0f);
  float m_fItemSpacingPx = 8.0f;
  bool m_bDrawBackground = false;
  SUiPanelStyle m_oBackgroundStyle{};
};

// Interactive widget kind recorded during layout so CUiNavigator (F7-04b) can drive focus,
// hover, directional navigation, raycast picking, and touch interaction cleanly.
enum class EUiWidgetKind : uint8_t
{
  Button = 0u,
  Toggle,
  Slider,
  VirtualJoystick,
  VirtualButton,
  CustomFocusable
};

// Flat metadata record emitted per interactive widget during a frame (zero heap allocations).
struct SUiInteractiveWidgetRecord
{
  UiWidgetId m_uWidgetId = kInvalidUiWidgetId;
  UiCanvasId m_uCanvasId = kScreenSpaceCanvasId;
  SUiRect m_oCanvasRect{};
  EUiWidgetKind m_eKind = EUiWidgetKind::Button;
  bool m_bEnabled = true;
  bool m_bFocusable = true;
  UiWidgetId m_uExplicitNavUp = kInvalidUiWidgetId;
  UiWidgetId m_uExplicitNavDown = kInvalidUiWidgetId;
  UiWidgetId m_uExplicitNavLeft = kInvalidUiWidgetId;
  UiWidgetId m_uExplicitNavRight = kInvalidUiWidgetId;
};

// Contiguous slice of SGpuUiQuad primitives belonging to one Screen-Space or 3D World-Space canvas.
struct SUiCanvasDrawSlice
{
  UiCanvasId m_uCanvasId = kScreenSpaceCanvasId;
  EUiProjectionMode m_eProjectionMode = EUiProjectionMode::ScreenSpace2D;
  float m_fVirtualWidth = 1280.0f;
  float m_fVirtualHeight = 720.0f;
  float m_fSdfPixelRange = 4.0f;
  SUiWorldCanvasDesc m_oWorldDesc{};
  uint32_t m_uFirstQuad = 0u;
  uint32_t m_uQuadCount = 0u;
};

// Pure deterministic anchor + margin rect solver (exposed for headless layout tests).
[[nodiscard]] SUiRect ResolveAnchoredRect(
    const SUiRect& _roParentRect,
    EUiAnchor _eAnchor,
    const core::math::Vec2& _rv2DesiredSize,
    const core::math::Vec2& _rv2Offset = core::math::Vec2::Zero(),
    const SUiMargins& _roMargins = {}) noexcept;

// Computes the Safe Area inner rectangle after applying hardware notch/home-indicator insets
// and console TV overscan ratios.
[[nodiscard]] SUiRect ComputeSafeAreaRect(
    float _fViewportWidth,
    float _fViewportHeight,
    const SUiSafeAreaConfig& _roSafeArea) noexcept;

// Minimalist DOD In-Game UI Layout & Quad Batch Builder (F7-04a).
//
// Invariants:
// - Zero ImGui Dependency: Survives shipping builds (F8-03b) where Dear ImGui is compiled out.
// - Zero Per-Frame Heap Allocations: Pre-reserves flat SGpuUiQuad, SUiCanvasDrawSlice, and
//   SUiInteractiveWidgetRecord vectors; container and scissor stacks are fixed-size inline arrays.
// - Multi-Target Ready: First-class Safe Area insets (iOS/Android/Consoles) and both 2D Screen-Space
//   and 3D World-Space canvases (Meta Quest / XR / diegetic surfaces).
class CUiLayoutContext
{
public:
  static constexpr uint32_t kDefaultReservedQuads = 4096u;
  static constexpr uint32_t kDefaultReservedWidgets = 128u;
  static constexpr uint32_t kDefaultReservedCanvases = 8u;

  CUiLayoutContext() = default;
  ~CUiLayoutContext() noexcept = default;

  CUiLayoutContext(const CUiLayoutContext&) = delete;
  CUiLayoutContext& operator=(const CUiLayoutContext&) = delete;

  CUiLayoutContext(CUiLayoutContext&&) noexcept = default;
  CUiLayoutContext& operator=(CUiLayoutContext&&) noexcept = default;

  void Reserve(
      uint32_t _uMaxQuads = kDefaultReservedQuads,
      uint32_t _uMaxWidgets = kDefaultReservedWidgets,
      uint32_t _uMaxCanvases = kDefaultReservedCanvases);

  void SetDefaultFont(const CUiFontAsset* _pDefaultFont) noexcept
  {
    m_pDefaultFont = _pDefaultFont;
  }

  [[nodiscard]] const CUiFontAsset* GetDefaultFont() const noexcept
  {
    return m_pDefaultFont;
  }

  // Resets per-frame quad/widget lists while keeping reserved memory and opens the default Screen-Space canvas.
  void BeginFrame(
      float _fViewportWidth,
      float _fViewportHeight,
      const SUiSafeAreaConfig& _roSafeArea = {},
      float _fUiScale = 1.0f) noexcept;

  void EndFrame() noexcept;

  // Canvas scoping: switch between Screen-Space HUD and 3D World-Space surfaces.
  bool BeginScreenCanvas(
      UiCanvasId _uCanvasId = kScreenSpaceCanvasId,
      float _fVirtualWidth = 0.0f,
      float _fVirtualHeight = 0.0f) noexcept;

  bool BeginWorldCanvas(
      UiCanvasId _uCanvasId,
      const SUiWorldCanvasDesc& _roWorldDesc) noexcept;

  void EndCanvas() noexcept;

  [[nodiscard]] UiCanvasId GetActiveCanvasId() const noexcept
  {
    return m_uActiveCanvasId;
  }

  [[nodiscard]] const SUiRect& GetViewportRect() const noexcept
  {
    return m_oViewportRect;
  }

  [[nodiscard]] const SUiRect& GetSafeAreaRect() const noexcept
  {
    return m_oSafeAreaRect;
  }

  [[nodiscard]] const SUiRect& GetCurrentParentRect() const noexcept;

  // Fixed-depth linear container stack (Horizontal / Vertical).
  bool BeginContainer(const SUiContainerDesc& _roDesc) noexcept;
  [[nodiscard]] SUiRect AllocateSlot(
      const core::math::Vec2& _rv2ItemSize,
      const SUiMargins& _roItemMargins = {}) noexcept;
  [[nodiscard]] SUiRect PlaceAnchored(
      EUiAnchor _eAnchor,
      const core::math::Vec2& _rv2Size,
      const core::math::Vec2& _rv2Offset = core::math::Vec2::Zero(),
      const SUiMargins& _roMargins = {}) const noexcept;
  void EndContainer() noexcept;

  // Fixed-depth scissor clip stack.
  bool PushClipRect(const SUiRect& _roClipRect, bool _bIntersectCurrent = true) noexcept;
  void PopClipRect() noexcept;
  [[nodiscard]] const SUiRect& GetCurrentClipRect() const noexcept;

  // Primitive & SDF/MSDF glyph quad emission.
  void DrawPanel(const SUiRect& _roRect, const SUiPanelStyle& _roStyle) noexcept;

  void DrawImage(
      const SUiRect& _roRect,
      uint32_t _uTextureBindlessIndex,
      render::Color _oTint = render::Color{255, 255, 255, 255},
      const core::math::Vec4& _rv4UvRect = core::math::Vec4(0.0f, 0.0f, 1.0f, 1.0f),
      float _fCornerRadiusPx = 0.0f) noexcept;

  void DrawProgressBar(
      const SUiRect& _roRect,
      float _fNormalizedFill01,
      const SUiPanelStyle& _roTrackStyle,
      render::Color _oFillColor) noexcept;

  uint32_t DrawTextUtf8(
      const SUiRect& _roBounds,
      std::string_view _svUtf8Text,
      const SUiTextStyle& _roStyle,
      const assets::CAssetManager* _pAssetManager = nullptr) noexcept;

  // Registers an interactive widget bounding box for multi-modal navigation & hit-testing (F7-04b).
  void RegisterInteractiveWidget(const SUiInteractiveWidgetRecord& _roWidget) noexcept;

  // Read-only accessors consumed by CUiRenderPass (F7-04a) and CUiNavigator (F7-04b).
  [[nodiscard]] const std::vector<SGpuUiQuad>& GetQuads() const noexcept
  {
    return m_vctQuads;
  }

  [[nodiscard]] const std::vector<SUiCanvasDrawSlice>& GetCanvasSlices() const noexcept
  {
    return m_vctCanvasSlices;
  }

  [[nodiscard]] const std::vector<SUiInteractiveWidgetRecord>& GetInteractiveWidgets() const noexcept
  {
    return m_vctWidgets;
  }

  [[nodiscard]] const SUiCanvasDrawSlice* FindCanvasSlice(UiCanvasId _uCanvasId) const noexcept;

private:
  struct SContainerFrame
  {
    SUiRect m_oOuterRect{};
    SUiRect m_oContentRect{};
    EUiContainerAxis m_eAxis = EUiContainerAxis::Vertical;
    float m_fCursorOffset = 0.0f;
    float m_fItemSpacingPx = 0.0f;
  };

  void EmitQuad(const SGpuUiQuad& _roQuad) noexcept;

  const CUiFontAsset* m_pDefaultFont = nullptr;
  SUiRect m_oViewportRect{};
  SUiRect m_oSafeAreaRect{};
  SUiSafeAreaConfig m_oSafeAreaConfig{};
  float m_fUiScale = 1.0f;

  UiCanvasId m_uActiveCanvasId = kScreenSpaceCanvasId;
  uint32_t m_uActiveCanvasSliceIndex = 0u;
  bool m_bCanvasOpen = false;

  std::array<SContainerFrame, kMaxUiContainerDepth> m_aoContainerStack{};
  uint32_t m_uContainerDepth = 0u;

  std::array<SUiRect, kMaxUiClipStackDepth> m_aoClipStack{};
  uint32_t m_uClipDepth = 0u;

  std::vector<SGpuUiQuad> m_vctQuads{};
  std::vector<SUiCanvasDrawSlice> m_vctCanvasSlices{};
  std::vector<SUiInteractiveWidgetRecord> m_vctWidgets{};
};

} // namespace ui
