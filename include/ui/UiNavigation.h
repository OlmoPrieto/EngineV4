#pragma once

#include "input/InputSystem.h"
#include "ui/UiLayout.h"

#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace assets
{
class CAssetManager;
} // namespace assets

namespace ui
{

// 3D pointer ray descriptor for Meta Quest / XR motion controllers or 3D diegetic cursor interaction (F7-04b).
struct alignas(16) SUiRayPointerDesc
{
  core::math::Vec3 m_v3Origin = core::math::Vec3::Zero();
  float m_fMaxDistance = 25.0f;
  core::math::Vec3 m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
  bool m_bEnabled = false;
  bool m_bPrimaryDown = false;
  uint8_t m_auPad[2]{};
};

static_assert(alignof(SUiRayPointerDesc) == 16, "ui::SUiRayPointerDesc must be 16-byte aligned.");

// Styling bundle for interactive buttons, toggles, and sliders across Normal / Hovered / Focused / Pressed / Disabled states.
struct SUiWidgetVisualTheme
{
  SUiPanelStyle m_oNormal{{36, 42, 54, 230}, {110, 126, 154, 255}, 6.0f, 1.5f};
  SUiPanelStyle m_oHovered{{52, 62, 80, 240}, {165, 190, 230, 255}, 6.0f, 2.0f};
  SUiPanelStyle m_oFocused{{48, 60, 84, 240}, {245, 200, 75, 255}, 6.0f, 2.5f};
  SUiPanelStyle m_oPressed{{26, 32, 42, 245}, {255, 215, 95, 255}, 6.0f, 2.5f};
  SUiPanelStyle m_oDisabled{{28, 30, 36, 160}, {72, 76, 86, 160}, 6.0f, 1.0f};
  render::Color m_oAccentFill{78, 168, 245, 255};
  SUiTextStyle m_oText{};
};

// Configuration for an on-screen virtual touch thumbstick injecting 2D axis values into CInputSystem (F7-04b -> F7-01a).
struct SUiVirtualJoystickDesc
{
  SUiRect m_oTouchZoneRect{};
  input::ActionId m_uTargetActionId = input::kActionMove;
  input::ContextId m_uTargetContextId = input::kContextGameplay;
  float m_fOuterRadiusPx = 64.0f;
  float m_fThumbRadiusPx = 26.0f;
  float m_fDeadzoneRatio = 0.12f;
  bool m_bFloatingOriginOnTouch = false;
  render::Color m_oBaseColor{30, 36, 46, 140};
  render::Color m_oThumbColor{220, 232, 250, 210};
};

// Configuration for an on-screen virtual touch action button injecting digital presses into CInputSystem (F7-04b -> F7-01a).
struct SUiVirtualButtonDesc
{
  SUiRect m_oButtonRect{};
  std::string_view m_svLabel{};
  input::ActionId m_uTargetActionId = input::kActionJump;
  input::ContextId m_uTargetContextId = input::kContextGameplay;
  SUiWidgetVisualTheme m_oTheme{};
};

// Per-widget interaction state queried during immediate/data-driven UI construction.
struct SUiWidgetInteraction
{
  bool m_bHovered = false;
  bool m_bFocused = false;
  bool m_bHeld = false;
  bool m_bActivated = false; // Clicked / Confirmed / Tapped / XR Trigger-clicked this frame
  bool m_bValueChanged = false;
  float m_fPointerNormalizedX = 0.0f;
  float m_fPointerNormalizedY = 0.0f;
};

// Multi-Modal UI Navigation & Virtual Touch Controller (F7-04b).
//
// Supported Input Modalities:
// 1. Mouse (2D hover, click, slider drag).
// 2. Keyboard & Gamepad (connected to CInputSystem "Menu" context actions UiNavigate / UiConfirm / UiCancel
//    with 2D geometric cone/distance focus scoring + explicit neighbor overrides).
// 3. Mobile Multi-Touch (simultaneous multi-finger tracking by touchId so players can steer a virtual
//    joystick with the left thumb while pressing virtual Fire/Jump or HUD buttons with the right thumb).
// 4. 3D Raycast Pointer (Meta Quest / OpenXR hand aim pose or explicit SUiRayPointerDesc intersecting
//    World-Space 3D canvases via IntersectRayWithWorldCanvas).
class CUiNavigator
{
public:
  CUiNavigator() = default;
  ~CUiNavigator() noexcept = default;

  CUiNavigator(const CUiNavigator&) = delete;
  CUiNavigator& operator=(const CUiNavigator&) = delete;

  CUiNavigator(CUiNavigator&&) noexcept = default;
  CUiNavigator& operator=(CUiNavigator&&) noexcept = default;

  void ResetState() noexcept;

  // Configures optional 3D ray pointer (or auto-derives it from CInputSystem RightHandPose + Fire/UiConfirm).
  void SetRayPointer(const SUiRayPointerDesc& _roRayPointer) noexcept
  {
    m_oExplicitRayPointer = _roRayPointer;
    m_bHasExplicitRayPointer = true;
  }

  void ClearExplicitRayPointer() noexcept
  {
    m_bHasExplicitRayPointer = false;
    m_oExplicitRayPointer.m_bEnabled = false;
  }

  // Evaluates pointer, touch, 3D raycast, and directional focus transitions against the previous frame's
  // registered widgets in _roLayoutContext using _roInputSystem (call once per frame before emitting widgets,
  // or after layout build in headless tests).
  void UpdateNavigation(
      const CUiLayoutContext& _roLayoutContext,
      const input::CInputSystem& _roInputSystem,
      float _fDeltaSeconds) noexcept;

  // Focus management.
  void SetFocusedWidget(UiWidgetId _uWidgetId) noexcept
  {
    m_uFocusedWidgetId = _uWidgetId;
  }

  [[nodiscard]] UiWidgetId GetFocusedWidget() const noexcept
  {
    return m_uFocusedWidgetId;
  }

  [[nodiscard]] UiWidgetId GetHoveredWidget() const noexcept
  {
    return m_uHoveredWidgetId;
  }

  [[nodiscard]] UiWidgetId GetActivePressedWidget() const noexcept
  {
    return m_uActiveWidgetId;
  }

  [[nodiscard]] bool WasCancelTriggered() const noexcept
  {
    return m_bCancelTriggeredThisFrame;
  }

  [[nodiscard]] const SUiWorldRayHit& GetLastWorldRayHit() const noexcept
  {
    return m_oLastWorldRayHit;
  }

  [[nodiscard]] UiCanvasId GetLastWorldRayHitCanvasId() const noexcept
  {
    return m_uLastRayHitCanvasId;
  }

  [[nodiscard]] SUiWidgetInteraction QueryInteraction(UiWidgetId _uWidgetId) const noexcept;

  // High-level interactive widgets emitting quads into _rLayout and evaluating interaction state.
  bool Button(
      CUiLayoutContext& _rLayout,
      UiWidgetId _uWidgetId,
      const SUiRect& _roRect,
      std::string_view _svLabel,
      const SUiWidgetVisualTheme& _roTheme = {},
      bool _bEnabled = true,
      const assets::CAssetManager* _pAssetManager = nullptr) noexcept;

  bool Toggle(
      CUiLayoutContext& _rLayout,
      UiWidgetId _uWidgetId,
      const SUiRect& _roRect,
      std::string_view _svLabel,
      bool& _rbInOutValue,
      const SUiWidgetVisualTheme& _roTheme = {},
      bool _bEnabled = true,
      const assets::CAssetManager* _pAssetManager = nullptr) noexcept;

  bool SliderFloat(
      CUiLayoutContext& _rLayout,
      UiWidgetId _uWidgetId,
      const SUiRect& _roRect,
      float& _rfInOutValue,
      float _fMinValue,
      float _fMaxValue,
      float _fKeyboardGamepadStep = 0.05f,
      const SUiWidgetVisualTheme& _roTheme = {},
      bool _bEnabled = true) noexcept;

  // On-screen touch controls injecting virtual actions directly into _rInputSystem (F7-04b -> F7-01a).
  core::math::Vec2 VirtualJoystick2D(
      CUiLayoutContext& _rLayout,
      UiWidgetId _uWidgetId,
      const SUiVirtualJoystickDesc& _roDesc,
      input::CInputSystem& _rInputSystem) noexcept;

  bool VirtualActionButton(
      CUiLayoutContext& _rLayout,
      UiWidgetId _uWidgetId,
      const SUiVirtualButtonDesc& _roDesc,
      input::CInputSystem& _rInputSystem,
      const assets::CAssetManager* _pAssetManager = nullptr) noexcept;

private:
  struct SVirtualStickTouchTracker
  {
    int64_t m_iCapturedTouchId = -1;
    core::math::Vec2 m_v2DynamicOrigin = core::math::Vec2::Zero();
    core::math::Vec2 m_v2CurrentAxis = core::math::Vec2::Zero();
    bool m_bMouseCaptured = false;
  };

  struct SVirtualButtonTouchTracker
  {
    int64_t m_iCapturedTouchId = -1;
    bool m_bMouseCaptured = false;
  };

  [[nodiscard]] UiWidgetId FindBestDirectionalNeighbor(
      const std::vector<SUiInteractiveWidgetRecord>& _rvctWidgets,
      UiWidgetId _uCurrentId,
      const core::math::Vec2& _rv2Dir) const noexcept;

  UiWidgetId m_uFocusedWidgetId = kInvalidUiWidgetId;
  UiWidgetId m_uHoveredWidgetId = kInvalidUiWidgetId;
  UiWidgetId m_uActiveWidgetId = kInvalidUiWidgetId;
  UiWidgetId m_uActivatedWidgetThisFrame = kInvalidUiWidgetId;

  core::math::Vec2 m_v2EffectivePointerCanvasPos = core::math::Vec2::Zero();
  UiCanvasId m_uPointerCanvasId = kScreenSpaceCanvasId;
  bool m_bPointerValid = false;
  bool m_bPointerDown = false;
  bool m_bPointerPressedThisFrame = false;
  bool m_bPointerReleasedThisFrame = false;
  float m_fHorizontalAdjustStepDir = 0.0f;
  float m_fNavRepeatCooldown = 0.0f;
  bool m_bNavHeldLastFrame = false;
  bool m_bCancelTriggeredThisFrame = false;

  SUiRayPointerDesc m_oExplicitRayPointer{};
  bool m_bHasExplicitRayPointer = false;
  SUiWorldRayHit m_oLastWorldRayHit{};
  UiCanvasId m_uLastRayHitCanvasId = kScreenSpaceCanvasId;

  std::vector<SUiInteractiveWidgetRecord> m_vctCachedWidgets{};
  std::unordered_map<UiWidgetId, SVirtualStickTouchTracker> m_dctVirtualSticks{};
  std::unordered_map<UiWidgetId, SVirtualButtonTouchTracker> m_dctVirtualButtons{};
};

} // namespace ui
