#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "input/InputSystem.h"
#include "ui/UiFontAsset.h"
#include "ui/UiLayout.h"
#include "ui/UiNavigation.h"

namespace
{

constexpr float kDt = 1.0f / 60.0f;

input::CInputSystem CreateInitializedInput(input::ContextId _uInitialContext = input::kContextMenu)
{
  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());
  if (_uInitialContext != input::kInvalidContextId)
  {
    REQUIRE(oInput.PushContext(_uInitialContext));
  }
  return oInput;
}

void BuildThreeButtonColumn(
    ui::CUiLayoutContext& _rLayout,
    ui::CUiNavigator& _rNav,
    ui::UiWidgetId _uId0,
    ui::UiWidgetId _uId1,
    ui::UiWidgetId _uId2,
    bool _bMiddleEnabled = true,
    bool* _pbActivated0 = nullptr,
    bool* _pbActivated1 = nullptr,
    bool* _pbActivated2 = nullptr)
{
  _rLayout.BeginFrame(1280.0f, 720.0f);
  const bool bA0 = _rNav.Button(_rLayout, _uId0, ui::SUiRect{100.0f, 100.0f, 220.0f, 48.0f}, "Play", {}, true);
  const bool bA1 = _rNav.Button(_rLayout, _uId1, ui::SUiRect{100.0f, 170.0f, 220.0f, 48.0f}, "Options", {}, _bMiddleEnabled);
  const bool bA2 = _rNav.Button(_rLayout, _uId2, ui::SUiRect{100.0f, 240.0f, 220.0f, 48.0f}, "Quit", {}, true);
  _rLayout.EndFrame();

  if (_pbActivated0 != nullptr)
  {
    *_pbActivated0 = bA0;
  }
  if (_pbActivated1 != nullptr)
  {
    *_pbActivated1 = bA1;
  }
  if (_pbActivated2 != nullptr)
  {
    *_pbActivated2 = bA2;
  }
}

} // namespace

TEST_CASE("F7_04b: Mouse hover, click activation, cancel outside, Z-order and disabled widget", "[ui][F7_04b]")
{
  input::CInputSystem oInput = CreateInitializedInput(input::kContextMenu);
  ui::CUiLayoutContext oLayout;
  ui::CUiNavigator oNav;

  const ui::UiWidgetId uPlay = ui::HashUiWidgetId("btn_play");
  const ui::UiWidgetId uOptions = ui::HashUiWidgetId("btn_options");
  const ui::UiWidgetId uQuit = ui::HashUiWidgetId("btn_quit");

  // Frame 0: populate widget rects.
  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, false);

  // Move mouse over Play button.
  oInput.PushEvent(input::SInputEvent::MakeMouseMove(150.0f, 120.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  CHECK(oNav.GetHoveredWidget() == uPlay);
  CHECK(oNav.GetActivePressedWidget() == ui::kInvalidUiWidgetId);

  const ui::SUiWidgetInteraction oHoverInter = oNav.QueryInteraction(uPlay);
  CHECK(oHoverInter.m_bHovered);
  CHECK_FALSE(oHoverInter.m_bHeld);
  CHECK_FALSE(oHoverInter.m_bActivated);
  CHECK(oHoverInter.m_fPointerNormalizedX == Catch::Approx(50.0f / 220.0f).margin(1e-4f));
  CHECK(oHoverInter.m_fPointerNormalizedY == Catch::Approx(20.0f / 48.0f).margin(1e-4f));

  // Press left mouse button on Play -> held & focused, not yet activated.
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, true, 150.0f, 120.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  CHECK(oNav.GetActivePressedWidget() == uPlay);
  CHECK(oNav.GetFocusedWidget() == uPlay);

  bool bPlayClicked = false;
  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, false, &bPlayClicked);
  CHECK_FALSE(bPlayClicked);

  // Release left mouse button over Play -> activates!
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, false, 155.0f, 122.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, false, &bPlayClicked);
  CHECK(bPlayClicked);
  CHECK(oNav.GetActivePressedWidget() == ui::kInvalidUiWidgetId);

  // Press on Quit, drag outside, release -> must NOT activate.
  oInput.PushEvent(input::SInputEvent::MakeMouseMove(150.0f, 260.0f));
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, true, 150.0f, 260.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetActivePressedWidget() == uQuit);

  oInput.PushEvent(input::SInputEvent::MakeMouseMove(900.0f, 600.0f));
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, false, 900.0f, 600.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  bool bQuitClicked = false;
  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, false, nullptr, nullptr, &bQuitClicked);
  CHECK_FALSE(bQuitClicked);

  // Disabled middle button must not hover or activate.
  oInput.PushEvent(input::SInputEvent::MakeMouseMove(150.0f, 190.0f));
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, true, 150.0f, 190.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetHoveredWidget() == ui::kInvalidUiWidgetId);

  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, false, 150.0f, 190.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  bool bOptionsClicked = false;
  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, false, nullptr, &bOptionsClicked);
  CHECK_FALSE(bOptionsClicked);
}

TEST_CASE("F7_04b: Keyboard and Gamepad focus navigation, repeat, confirm, cancel and explicit overrides", "[ui][F7_04b]")
{
  input::CInputSystem oInput = CreateInitializedInput(input::kContextMenu);
  ui::CUiLayoutContext oLayout;
  ui::CUiNavigator oNav;

  const ui::UiWidgetId uPlay = ui::HashUiWidgetId("menu_play");
  const ui::UiWidgetId uOptions = ui::HashUiWidgetId("menu_options");
  const ui::UiWidgetId uQuit = ui::HashUiWidgetId("menu_quit");

  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, true);

  // First Down key acquires focus on first focusable widget (Play).
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Down, true));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetFocusedWidget() == uPlay);

  // Release Down, press Down again -> moves to Options.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Down, false));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Down, true));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetFocusedWidget() == uOptions);

  // Hold Down past initial repeat delay -> auto-repeats to Quit.
  oInput.Update(0.35f);
  oNav.UpdateNavigation(oLayout, oInput, 0.35f);
  CHECK(oNav.GetFocusedWidget() == uQuit);

  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Down, false));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  // Press Enter (UiConfirm) -> activates Quit.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, true));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  bool bQuitActivated = false;
  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, true, nullptr, nullptr, &bQuitActivated);
  CHECK(bQuitActivated);

  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, false));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  // Press Escape (UiCancel) -> WasCancelTriggered().
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Escape, true));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.WasCancelTriggered());

  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Escape, false));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK_FALSE(oNav.WasCancelTriggered());

  // Gamepad stick Up (+Y) moves focus from Quit -> Options, and South button confirms.
  oInput.PushEvent(input::SInputEvent::MakeGamepadConnection(0u, true));
  oInput.PushEvent(input::SInputEvent::MakeGamepadAxis(0u, input::EGamepadAxis::LeftY, 1.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetFocusedWidget() == uOptions);

  oInput.PushEvent(input::SInputEvent::MakeGamepadAxis(0u, input::EGamepadAxis::LeftY, 0.0f));
  oInput.PushEvent(input::SInputEvent::MakeGamepadButton(0u, input::EGamepadButton::South, true));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  bool bOptionsActivated = false;
  BuildThreeButtonColumn(oLayout, oNav, uPlay, uOptions, uQuit, true, nullptr, &bOptionsActivated);
  CHECK(bOptionsActivated);

  // Explicit neighbor override: wrap Quit -> Play on Down.
  oLayout.BeginFrame(1280.0f, 720.0f);
  ui::SUiInteractiveWidgetRecord oRecPlay{};
  oRecPlay.m_uWidgetId = uPlay;
  oRecPlay.m_oCanvasRect = ui::SUiRect{100.0f, 100.0f, 200.0f, 40.0f};
  ui::SUiInteractiveWidgetRecord oRecQuit{};
  oRecQuit.m_uWidgetId = uQuit;
  oRecQuit.m_oCanvasRect = ui::SUiRect{100.0f, 300.0f, 200.0f, 40.0f};
  oRecQuit.m_uExplicitNavDown = uPlay;
  oLayout.RegisterInteractiveWidget(oRecPlay);
  oLayout.RegisterInteractiveWidget(oRecQuit);
  oLayout.EndFrame();

  oNav.SetFocusedWidget(uQuit);
  oInput.PushEvent(input::SInputEvent::MakeGamepadButton(0u, input::EGamepadButton::South, false));
  oInput.PushEvent(input::SInputEvent::MakeGamepadButton(0u, input::EGamepadButton::DPadDown, true));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetFocusedWidget() == uPlay);
}

TEST_CASE("F7_04b: Toggle and SliderFloat via Mouse drag and Keyboard/Gamepad stepping", "[ui][F7_04b]")
{
  input::CInputSystem oInput = CreateInitializedInput(input::kContextMenu);
  ui::CUiLayoutContext oLayout;
  ui::CUiNavigator oNav;

  const ui::UiWidgetId uToggle = ui::HashUiWidgetId("toggle_vsync");
  const ui::UiWidgetId uSlider = ui::HashUiWidgetId("slider_volume");
  bool bVsync = false;
  float fVolume = 0.5f;

  auto fnDrawWidgets = [&]() -> std::pair<bool, bool>
  {
    oLayout.BeginFrame(1280.0f, 720.0f);
    const bool bToggleChanged =
        oNav.Toggle(oLayout, uToggle, ui::SUiRect{100.0f, 100.0f, 240.0f, 40.0f}, "VSync", bVsync);
    const bool bSliderChanged =
        oNav.SliderFloat(oLayout, uSlider, ui::SUiRect{100.0f, 180.0f, 200.0f, 24.0f}, fVolume, 0.0f, 1.0f, 0.1f);
    oLayout.EndFrame();
    return {bToggleChanged, bSliderChanged};
  };

  // Frame 0: register widgets.
  (void)fnDrawWidgets();
  CHECK(oLayout.GetQuads().size() >= 4u);

  // Click toggle via mouse.
  oInput.PushEvent(input::SInputEvent::MakeMouseMove(140.0f, 120.0f));
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, true, 140.0f, 120.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  (void)fnDrawWidgets();
  CHECK_FALSE(bVsync);

  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, false, 140.0f, 120.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  const auto oResToggle = fnDrawWidgets();
  CHECK(oResToggle.first);
  CHECK(bVsync);

  // Drag slider via mouse to 75% (x = 100 + 150 = 250).
  oInput.PushEvent(input::SInputEvent::MakeMouseMove(250.0f, 190.0f));
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, true, 250.0f, 190.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  const auto oResDrag = fnDrawWidgets();
  CHECK(oResDrag.second);
  CHECK(fVolume == Catch::Approx(0.75f).margin(1e-3f));

  // Release mouse, keep focus on slider, step left with Keyboard Left (-0.1f).
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, false, 250.0f, 190.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  (void)fnDrawWidgets();

  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Left, true));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  const auto oResStep = fnDrawWidgets();
  CHECK(oResStep.second);
  CHECK(fVolume == Catch::Approx(0.65f).margin(1e-3f));
  CHECK(oNav.GetFocusedWidget() == uSlider);
}

TEST_CASE("F7_04b: Simultaneous Multi-Touch VirtualJoystick2D, VirtualActionButton and HUD Button", "[ui][F7_04b]")
{
  input::CInputSystem oInput = CreateInitializedInput(input::kContextGameplay);
  ui::CUiLayoutContext oLayout;
  ui::CUiNavigator oNav;

  const ui::UiWidgetId uStickId = ui::HashUiWidgetId("virtual_move_stick");
  const ui::UiWidgetId uJumpBtnId = ui::HashUiWidgetId("virtual_jump_btn");
  const ui::UiWidgetId uPauseHudBtnId = ui::HashUiWidgetId("hud_pause_btn");

  ui::SUiVirtualJoystickDesc oStickDesc{};
  oStickDesc.m_oTouchZoneRect = ui::SUiRect{40.0f, 440.0f, 220.0f, 220.0f}; // center (150, 550)
  oStickDesc.m_uTargetActionId = input::kActionMove;
  oStickDesc.m_uTargetContextId = input::kContextGameplay;
  oStickDesc.m_fOuterRadiusPx = 80.0f;
  oStickDesc.m_fDeadzoneRatio = 0.1f;

  ui::SUiVirtualButtonDesc oJumpDesc{};
  oJumpDesc.m_oButtonRect = ui::SUiRect{1060.0f, 520.0f, 140.0f, 100.0f};
  oJumpDesc.m_svLabel = "JUMP";
  oJumpDesc.m_uTargetActionId = input::kActionJump;
  oJumpDesc.m_uTargetContextId = input::kContextGameplay;

  const ui::SUiRect oPauseRect{1140.0f, 20.0f, 110.0f, 44.0f};

  // Frame 0: initial layout registration.
  oLayout.BeginFrame(1280.0f, 720.0f);
  (void)oNav.VirtualJoystick2D(oLayout, uStickId, oStickDesc, oInput);
  (void)oNav.VirtualActionButton(oLayout, uJumpBtnId, oJumpDesc, oInput);
  (void)oNav.Button(oLayout, uPauseHudBtnId, oPauseRect, "Pause");
  oLayout.EndFrame();

  // Frame 1: Left thumb (touchId=10) drags stick Up-Right; Right thumb (touchId=20) presses Jump;
  // Third finger (touchId=30) begins touching Pause HUD button.
  oInput.PushEvent(input::SInputEvent::MakeTouch(10, input::ETouchPhase::Began, 150.0f, 550.0f));
  oInput.PushEvent(input::SInputEvent::MakeTouch(10, input::ETouchPhase::Moved, 230.0f, 550.0f)); // +80px right -> +1 X
  oInput.PushEvent(input::SInputEvent::MakeTouch(20, input::ETouchPhase::Began, 1100.0f, 560.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  oLayout.BeginFrame(1280.0f, 720.0f);
  const core::math::Vec2 v2StickAxis = oNav.VirtualJoystick2D(oLayout, uStickId, oStickDesc, oInput);
  const bool bJumpHeld = oNav.VirtualActionButton(oLayout, uJumpBtnId, oJumpDesc, oInput);
  (void)oNav.Button(oLayout, uPauseHudBtnId, oPauseRect, "Pause");
  oLayout.EndFrame();

  CHECK(v2StickAxis.m_fX == Catch::Approx(1.0f).margin(1e-3f));
  CHECK(v2StickAxis.m_fY == Catch::Approx(0.0f).margin(1e-3f));
  CHECK(bJumpHeld);

  // Next CInputSystem::Update evaluates injected virtual actions!
  // Also move touch 10 UP (-80px Y on screen -> +1.0 Y in CInputSystem Move), and tap touch 30 on Pause.
  oInput.PushEvent(input::SInputEvent::MakeTouch(10, input::ETouchPhase::Moved, 150.0f, 470.0f));
  oInput.PushEvent(input::SInputEvent::MakeTouch(30, input::ETouchPhase::Began, 1180.0f, 40.0f));
  oInput.Update(kDt);

  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fX == Catch::Approx(1.0f).margin(1e-3f));
  CHECK(oInput.IsActionDown(input::kActionJump));

  // UpdateNavigation picks up touchId=30 (ignoring captured 10 and 20) and presses Pause.
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetActivePressedWidget() == uPauseHudBtnId);

  oLayout.BeginFrame(1280.0f, 720.0f);
  const core::math::Vec2 v2StickUp = oNav.VirtualJoystick2D(oLayout, uStickId, oStickDesc, oInput);
  const bool bJumpStillHeld = oNav.VirtualActionButton(oLayout, uJumpBtnId, oJumpDesc, oInput);
  (void)oNav.Button(oLayout, uPauseHudBtnId, oPauseRect, "Pause");
  oLayout.EndFrame();

  CHECK(v2StickUp.m_fX == Catch::Approx(0.0f).margin(1e-3f));
  CHECK(v2StickUp.m_fY == Catch::Approx(1.0f).margin(1e-3f));
  CHECK(bJumpStillHeld);

  // Release touch 30 -> activates Pause; release touch 10 and 20 -> zero stuck virtual inputs.
  oInput.PushEvent(input::SInputEvent::MakeTouch(30, input::ETouchPhase::Ended, 1180.0f, 40.0f));
  oInput.PushEvent(input::SInputEvent::MakeTouch(10, input::ETouchPhase::Ended, 150.0f, 470.0f));
  oInput.PushEvent(input::SInputEvent::MakeTouch(20, input::ETouchPhase::Ended, 1100.0f, 560.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  oLayout.BeginFrame(1280.0f, 720.0f);
  const core::math::Vec2 v2StickReleased = oNav.VirtualJoystick2D(oLayout, uStickId, oStickDesc, oInput);
  const bool bJumpReleased = oNav.VirtualActionButton(oLayout, uJumpBtnId, oJumpDesc, oInput);
  const bool bPauseActivated = oNav.Button(oLayout, uPauseHudBtnId, oPauseRect, "Pause");
  oLayout.EndFrame();

  CHECK(v2StickReleased.m_fX == Catch::Approx(0.0f).margin(1e-5f));
  CHECK(v2StickReleased.m_fY == Catch::Approx(0.0f).margin(1e-5f));
  CHECK_FALSE(bJumpReleased);
  CHECK(bPauseActivated);

  // One more input update confirms virtual actions expired cleanly with zero stuck states.
  oInput.Update(kDt);
  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fX == Catch::Approx(0.0f).margin(1e-5f));
  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fY == Catch::Approx(0.0f).margin(1e-5f));
  CHECK_FALSE(oInput.IsActionDown(input::kActionJump));
}

TEST_CASE("F7_04b: 3D World-Space Canvas Raycast Pointer (explicit SUiRayPointerDesc and XR RightHandPose)", "[ui][F7_04b]")
{
  input::CInputSystem oInput = CreateInitializedInput(input::kContextMenu);
  ui::CUiLayoutContext oLayout;
  ui::CUiNavigator oNav;

  constexpr ui::UiCanvasId kWorldCanvasId = 42u;
  ui::SUiWorldCanvasDesc oWorldDesc{};
  oWorldDesc.m_v3WorldCenter = core::math::Vec3(0.0f, 1.5f, -2.0f);
  oWorldDesc.m_qWorldRotation = core::math::Quat::Identity();
  oWorldDesc.m_fWorldWidthMeters = 1.6f;
  oWorldDesc.m_fWorldHeightMeters = 0.9f;
  oWorldDesc.m_fVirtualWidth = 1280.0f;
  oWorldDesc.m_fVirtualHeight = 720.0f;

  const ui::UiWidgetId uXrBtn = ui::HashUiWidgetId("xr_center_btn");
  const ui::SUiRect oCenterRect{540.0f, 310.0f, 200.0f, 100.0f}; // covers center (640, 360)

  auto fnBuildWorldUi = [&]() -> bool
  {
    oLayout.BeginFrame(1280.0f, 720.0f);
    REQUIRE(oLayout.BeginWorldCanvas(kWorldCanvasId, oWorldDesc));
    const bool bActivated = oNav.Button(oLayout, uXrBtn, oCenterRect, "XR Start");
    oLayout.EndCanvas();
    oLayout.EndFrame();
    return bActivated;
  };

  // Frame 0: build world canvas.
  (void)fnBuildWorldUi();

  // Aim explicit 3D ray straight at the center of the world canvas.
  ui::SUiRayPointerDesc oRay{};
  oRay.m_v3Origin = core::math::Vec3(0.0f, 1.5f, 0.0f);
  oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
  oRay.m_fMaxDistance = 10.0f;
  oRay.m_bEnabled = true;
  oRay.m_bPrimaryDown = false;
  oNav.SetRayPointer(oRay);

  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);

  CHECK(oNav.GetLastWorldRayHit().m_bHit);
  CHECK(oNav.GetLastWorldRayHitCanvasId() == kWorldCanvasId);
  CHECK(oNav.GetLastWorldRayHit().m_v2CanvasPosition.m_fX == Catch::Approx(640.0f).margin(1e-2f));
  CHECK(oNav.GetLastWorldRayHit().m_v2CanvasPosition.m_fY == Catch::Approx(360.0f).margin(1e-2f));
  CHECK(oNav.GetHoveredWidget() == uXrBtn);

  // Pull primary trigger -> press.
  oRay.m_bPrimaryDown = true;
  oNav.SetRayPointer(oRay);
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetActivePressedWidget() == uXrBtn);
  CHECK_FALSE(fnBuildWorldUi());

  // Release primary trigger -> activates XR button!
  oRay.m_bPrimaryDown = false;
  oNav.SetRayPointer(oRay);
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(fnBuildWorldUi());

  // Now clear explicit ray and verify auto-derivation from CInputSystem RightHandAim 6DoF pose + UiConfirm.
  oNav.ClearExplicitRayPointer();
  input::SInputPose6DoF oHandPose{};
  oHandPose.m_eSlot = input::EXrPoseSlot::RightHandAim;
  oHandPose.m_v3Position = core::math::Vec3(0.0f, 1.5f, 0.0f);
  oHandPose.m_qOrientation = core::math::Quat::Identity(); // forward is -Z
  oHandPose.m_uTrackingFlags = input::ToPoseTrackingMask(input::EPoseTrackingFlags::FullyTracked);

  oInput.PushEvent(input::SInputEvent::MakePose6DoF(oHandPose));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetLastWorldRayHit().m_bHit);
  CHECK(oNav.GetHoveredWidget() == uXrBtn);

  // ResetState clears all navigation state cleanly.
  oNav.ResetState();
  CHECK(oNav.GetFocusedWidget() == ui::kInvalidUiWidgetId);
  CHECK(oNav.GetHoveredWidget() == ui::kInvalidUiWidgetId);
  CHECK(oNav.GetActivePressedWidget() == ui::kInvalidUiWidgetId);
  CHECK_FALSE(oNav.GetLastWorldRayHit().m_bHit);
}

TEST_CASE("F7_04b: Edge cases - Z-order overlap, TouchCancelled, floating joystick deadzone, nearest 3D canvas", "[ui][F7_04b]")
{
  input::CInputSystem oInput = CreateInitializedInput(input::kContextMenu);
  ui::CUiLayoutContext oLayout;
  ui::CUiNavigator oNav;

  // 1. Z-order: top-most overlapping widget wins hover and click.
  const ui::UiWidgetId uBack = ui::HashUiWidgetId("overlap_back");
  const ui::UiWidgetId uFront = ui::HashUiWidgetId("overlap_front");
  oLayout.BeginFrame(1280.0f, 720.0f);
  (void)oNav.Button(oLayout, uBack, ui::SUiRect{100.0f, 100.0f, 200.0f, 80.0f}, "Back");
  (void)oNav.Button(oLayout, uFront, ui::SUiRect{150.0f, 120.0f, 200.0f, 80.0f}, "Front");
  oLayout.EndFrame();

  oInput.PushEvent(input::SInputEvent::MakeMouseMove(180.0f, 140.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetHoveredWidget() == uFront);

  // 2. TouchCancelled releases active widget without activating it.
  oInput.PushEvent(input::SInputEvent::MakeTouch(7, input::ETouchPhase::Began, 180.0f, 140.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetActivePressedWidget() == uFront);

  oInput.PushEvent(input::SInputEvent::MakeTouch(7, input::ETouchPhase::Cancelled, 180.0f, 140.0f));
  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetActivePressedWidget() == ui::kInvalidUiWidgetId);
  CHECK_FALSE(oNav.QueryInteraction(uFront).m_bActivated);

  // 3. Floating virtual joystick origin & deadzone clamping.
  oNav.ResetState();
  ui::SUiVirtualJoystickDesc oFloatStick{};
  oFloatStick.m_oTouchZoneRect = ui::SUiRect{0.0f, 300.0f, 400.0f, 400.0f};
  oFloatStick.m_fOuterRadiusPx = 100.0f;
  oFloatStick.m_fDeadzoneRatio = 0.2f;
  oFloatStick.m_bFloatingOriginOnTouch = true;
  oFloatStick.m_uTargetActionId = input::kActionMove;
  oFloatStick.m_uTargetContextId = input::kContextGameplay;

  const ui::UiWidgetId uFloatId = ui::HashUiWidgetId("floating_stick");
  oInput.PushEvent(input::SInputEvent::MakeTouch(55, input::ETouchPhase::Began, 120.0f, 500.0f));
  oInput.Update(kDt);
  oLayout.BeginFrame(1280.0f, 720.0f);
  const core::math::Vec2 v2AtOrigin = oNav.VirtualJoystick2D(oLayout, uFloatId, oFloatStick, oInput);
  oLayout.EndFrame();
  CHECK(v2AtOrigin.m_fX == Catch::Approx(0.0f).margin(1e-5f));
  CHECK(v2AtOrigin.m_fY == Catch::Approx(0.0f).margin(1e-5f));

  // Move 15px (<= 20px deadzone) -> still zero.
  oInput.PushEvent(input::SInputEvent::MakeTouch(55, input::ETouchPhase::Moved, 135.0f, 500.0f));
  oInput.Update(kDt);
  oLayout.BeginFrame(1280.0f, 720.0f);
  const core::math::Vec2 v2InDeadzone = oNav.VirtualJoystick2D(oLayout, uFloatId, oFloatStick, oInput);
  oLayout.EndFrame();
  CHECK(v2InDeadzone.m_fX == Catch::Approx(0.0f).margin(1e-5f));

  // Move 60px right -> (0.6 - 0.2) / (1.0 - 0.2) = 0.5.
  oInput.PushEvent(input::SInputEvent::MakeTouch(55, input::ETouchPhase::Moved, 180.0f, 500.0f));
  oInput.Update(kDt);
  oLayout.BeginFrame(1280.0f, 720.0f);
  const core::math::Vec2 v2Scaled = oNav.VirtualJoystick2D(oLayout, uFloatId, oFloatStick, oInput);
  oLayout.EndFrame();
  CHECK(v2Scaled.m_fX == Catch::Approx(0.5f).margin(1e-3f));
  CHECK(v2Scaled.m_fY == Catch::Approx(0.0f).margin(1e-3f));

  // 4. Nearest 3D World-Space canvas wins when two canvases overlap along the ray.
  oNav.ResetState();
  ui::SUiWorldCanvasDesc oFarCanvas{};
  oFarCanvas.m_v3WorldCenter = core::math::Vec3(0.0f, 1.5f, -4.0f);
  ui::SUiWorldCanvasDesc oNearCanvas{};
  oNearCanvas.m_v3WorldCenter = core::math::Vec3(0.0f, 1.5f, -1.5f);

  oLayout.BeginFrame(1280.0f, 720.0f);
  REQUIRE(oLayout.BeginWorldCanvas(100u, oFarCanvas));
  (void)oNav.Button(oLayout, ui::HashUiWidgetId("far_btn"), ui::SUiRect{540.0f, 310.0f, 200.0f, 100.0f}, "Far");
  oLayout.EndCanvas();
  REQUIRE(oLayout.BeginWorldCanvas(200u, oNearCanvas));
  (void)oNav.Button(oLayout, ui::HashUiWidgetId("near_btn"), ui::SUiRect{540.0f, 310.0f, 200.0f, 100.0f}, "Near");
  oLayout.EndCanvas();
  oLayout.EndFrame();

  ui::SUiRayPointerDesc oRay{};
  oRay.m_v3Origin = core::math::Vec3(0.0f, 1.5f, 0.0f);
  oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
  oRay.m_bEnabled = true;
  oNav.SetRayPointer(oRay);

  oInput.Update(kDt);
  oNav.UpdateNavigation(oLayout, oInput, kDt);
  CHECK(oNav.GetLastWorldRayHit().m_bHit);
  CHECK(oNav.GetLastWorldRayHitCanvasId() == 200u);
  CHECK(oNav.GetHoveredWidget() == ui::HashUiWidgetId("near_btn"));
}
