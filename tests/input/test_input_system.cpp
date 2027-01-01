#include "input/InputSystem.h"
#include "input/UserSettingsStorage.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <string>
#include <system_error>

using Catch::Approx;

namespace
{

class CMockSixDofPoseProvider final : public input::ISixDofPoseProvider
{
public:
  [[nodiscard]] std::string_view GetProviderName() const noexcept override
  {
    return "MockOpenXrProvider";
  }

  [[nodiscard]] uint32_t PollPoses(
      input::SInputPose6DoF* _pOutPoses,
      uint32_t _uMaxPoses) noexcept override
  {
    if (_pOutPoses == nullptr || _uMaxPoses == 0u || !m_bEmitPoses)
    {
      return 0u;
    }

    uint32_t uWritten = 0u;
    if (uWritten < _uMaxPoses)
    {
      _pOutPoses[uWritten++] = m_oLeftHand;
    }
    if (uWritten < _uMaxPoses)
    {
      _pOutPoses[uWritten++] = m_oRightHand;
    }
    return uWritten;
  }

  void OnFocusLost() noexcept override
  {
    ++m_uFocusLostCalls;
  }

  input::SInputPose6DoF m_oLeftHand{};
  input::SInputPose6DoF m_oRightHand{};
  bool m_bEmitPoses = true;
  uint32_t m_uFocusLostCalls = 0u;
};

class CMockPlatformPathProvider final : public input::IPlatformUserPathProvider
{
public:
  explicit CMockPlatformPathProvider(
      input::EUserStoragePlatform _ePlatform,
      std::string _sBaseDir)
      : m_ePlatform(_ePlatform), m_sBaseDir(std::move(_sBaseDir))
  {
  }

  [[nodiscard]] input::EUserStoragePlatform GetPlatform() const noexcept override
  {
    return m_ePlatform;
  }

  [[nodiscard]] std::string ResolveWritableUserDirectory(std::string_view _svAppId) const override
  {
    return (std::filesystem::path(m_sBaseDir) / std::string(_svAppId)).string();
  }

private:
  input::EUserStoragePlatform m_ePlatform;
  std::string m_sBaseDir;
};

std::filesystem::path MakeTempTestDir(std::string_view _svSuffix)
{
  std::error_code oEc;
  const std::filesystem::path oBase = std::filesystem::temp_directory_path(oEc);
  const std::filesystem::path oDir = oBase / ("enginev4_f7_01_" + std::string(_svSuffix));
  std::filesystem::remove_all(oDir, oEc);
  std::filesystem::create_directories(oDir, oEc);
  return oDir;
}

} // namespace

TEST_CASE("F7-01a Axis processors handle radial/axial deadzones, inversion, and sensitivity", "[F7-01][input]")
{
  input::SAxisProcessorDesc oRadial{};
  oRadial.m_fDeadzoneMin = 0.2f;
  oRadial.m_fDeadzoneMax = 0.9f;
  oRadial.m_fSensitivityX = 2.0f;
  oRadial.m_fSensitivityY = 1.5f;
  oRadial.m_eDeadzoneMode = input::EDeadzoneMode::RadialScaled;
  oRadial.m_bInvertX = false;
  oRadial.m_bInvertY = true;

  // Inside radial deadzone -> zero.
  const core::math::Vec2 v2Inside = input::ApplyAxisProcessor2D(core::math::Vec2(0.1f, 0.1f), oRadial);
  CHECK(v2Inside.m_fX == Approx(0.0f));
  CHECK(v2Inside.m_fY == Approx(0.0f));

  // Halfway between 0.2 and 0.9 -> normalized magnitude 0.5, scaled by sensitivity & Y inverted.
  const core::math::Vec2 v2MidY = input::ApplyAxisProcessor2D(core::math::Vec2(0.0f, 0.55f), oRadial);
  CHECK(v2MidY.m_fX == Approx(0.0f));
  CHECK(v2MidY.m_fY == Approx(-0.75f).margin(1e-4f));

  // Axial deadzone processes each axis independently.
  input::SAxisProcessorDesc oAxial = oRadial;
  oAxial.m_eDeadzoneMode = input::EDeadzoneMode::AxialScaled;
  oAxial.m_bInvertY = false;
  oAxial.m_fSensitivityX = 1.0f;
  oAxial.m_fSensitivityY = 1.0f;
  const core::math::Vec2 v2Axial = input::ApplyAxisProcessor2D(core::math::Vec2(0.55f, 0.1f), oAxial);
  CHECK(v2Axial.m_fX == Approx(0.5f).margin(1e-4f));
  CHECK(v2Axial.m_fY == Approx(0.0f));

  // Unbounded mouse delta (deadzoneMin=0, deadzoneMax=1) preserves raw pixel deltas without clamping.
  input::SAxisProcessorDesc oMouse{};
  oMouse.m_fDeadzoneMin = 0.0f;
  oMouse.m_fDeadzoneMax = 1.0f;
  oMouse.m_fSensitivityX = 0.5f;
  oMouse.m_fSensitivityY = 0.25f;
  oMouse.m_bInvertY = true;
  const core::math::Vec2 v2Mouse = input::ApplyAxisProcessor2D(core::math::Vec2(12.0f, -8.0f), oMouse);
  CHECK(v2Mouse.m_fX == Approx(6.0f));
  CHECK(v2Mouse.m_fY == Approx(2.0f));

  // 1D processor with inversion.
  input::SAxisProcessorDesc o1D{};
  o1D.m_fDeadzoneMin = 0.1f;
  o1D.m_fDeadzoneMax = 0.9f;
  o1D.m_fSensitivityX = 2.0f;
  o1D.m_bInvertX = true;
  CHECK(input::ApplyAxisProcessor1D(0.05f, o1D) == Approx(0.0f));
  CHECK(input::ApplyAxisProcessor1D(0.5f, o1D) == Approx(-1.0f).margin(1e-4f));
}

TEST_CASE("F7-01a Keyboard, mouse, gamepad, and multi-touch synthetic events evaluate actions", "[F7-01][input]")
{
  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());
  REQUIRE(oInput.PushContext(input::kContextGameplay));

  // Register custom 1D wheel and touch actions to verify all binding source kinds.
  const input::ActionId uActionZoom = input::HashActionName("Zoom");
  const input::ActionId uActionTouchDrag = input::HashActionName("TouchPan");
  const input::ActionId uActionTrigger = input::HashActionName("Throttle");
  REQUIRE(oInput.RegisterAction("Zoom", input::EActionValueType::Axis1D));
  REQUIRE(oInput.RegisterAction("TouchPan", input::EActionValueType::Axis2D));
  REQUIRE(oInput.RegisterAction("Throttle", input::EActionValueType::Axis1D));

  input::SActionBinding oWheelBind{};
  oWheelBind.m_uActionId = uActionZoom;
  oWheelBind.m_eSourceKind = input::EBindingSourceKind::MouseWheel1D;
  oWheelBind.m_eMouseAxis = input::EMouseAxis::WheelY;
  oWheelBind.m_oProcessor.m_fDeadzoneMin = 0.0f;
  oWheelBind.m_oProcessor.m_fDeadzoneMax = 1.0f;
  REQUIRE(oInput.AddBinding(input::kContextGameplay, oWheelBind));

  input::SActionBinding oTouchDragBind{};
  oTouchDragBind.m_uActionId = uActionTouchDrag;
  oTouchDragBind.m_eSourceKind = input::EBindingSourceKind::TouchDrag2D;
  oTouchDragBind.m_oProcessor.m_fDeadzoneMin = 0.0f;
  oTouchDragBind.m_oProcessor.m_fDeadzoneMax = 1.0f;
  REQUIRE(oInput.AddBinding(input::kContextGameplay, oTouchDragBind));

  input::SActionBinding oTriggerBind{};
  oTriggerBind.m_uActionId = uActionTrigger;
  oTriggerBind.m_eSourceKind = input::EBindingSourceKind::GamepadAxis1D;
  oTriggerBind.m_eAxisX = input::EGamepadAxis::RightTrigger;
  oTriggerBind.m_uGamepadIndex = 0u;
  oTriggerBind.m_oProcessor.m_fDeadzoneMin = 0.1f;
  oTriggerBind.m_oProcessor.m_fDeadzoneMax = 0.9f;
  REQUIRE(oInput.AddBinding(input::kContextGameplay, oTriggerBind));

  // Frame 1: Keyboard WASD diagonal + Space jump + Mouse move seed.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::W, true));
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::D, true));
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, true));
  oInput.PushEvent(input::SInputEvent::MakeMouseMove(100.0f, 200.0f));
  oInput.Update(0.016f);

  const core::math::Vec2 v2Move = oInput.GetActionAxis2D(input::kActionMove);
  const float fDiag = 1.0f / std::sqrt(2.0f);
  CHECK(v2Move.m_fX == Approx(fDiag).margin(1e-3f));
  CHECK(v2Move.m_fY == Approx(fDiag).margin(1e-3f));
  CHECK(oInput.IsActionDown(input::kActionJump));
  CHECK(oInput.WasActionPressed(input::kActionJump));
  CHECK_FALSE(oInput.WasActionReleased(input::kActionJump));
  CHECK(oInput.GetActionState(input::kActionJump).m_eSourceDevice == input::EInputDeviceType::Keyboard);

  // Frame 2: Release Space, move mouse, scroll wheel, click left mouse button.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, false));
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::W, false));
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::D, false));
  oInput.PushEvent(input::SInputEvent::MakeMouseMove(115.0f, 195.0f));
  oInput.PushEvent(input::SInputEvent::MakeMouseWheel(0.0f, 3.0f));
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, true, 115.0f, 195.0f));
  oInput.Update(0.016f);

  CHECK_FALSE(oInput.IsActionDown(input::kActionJump));
  CHECK(oInput.WasActionReleased(input::kActionJump));
  CHECK_FALSE(oInput.WasActionCanceled(input::kActionJump));
  CHECK(oInput.GetActionAxis2D(input::kActionLook).m_fX == Approx(15.0f));
  CHECK(oInput.GetActionAxis2D(input::kActionLook).m_fY == Approx(-5.0f));
  CHECK(oInput.GetActionAxis1D(uActionZoom) == Approx(3.0f));
  CHECK(oInput.IsActionDown(input::kActionFire));
  CHECK(oInput.WasActionPressed(input::kActionFire));

  // Frame 3: Gamepad connection, stick movement, button, trigger.
  oInput.PushEvent(input::SInputEvent::MakeMouseButton(input::EMouseButton::Left, false));
  oInput.PushEvent(input::SInputEvent::MakeGamepadConnection(0u, true));
  oInput.PushEvent(input::SInputEvent::MakeGamepadAxis(0u, input::EGamepadAxis::LeftX, 0.55f));
  oInput.PushEvent(input::SInputEvent::MakeGamepadAxis(0u, input::EGamepadAxis::LeftY, 0.0f));
  oInput.PushEvent(input::SInputEvent::MakeGamepadAxis(0u, input::EGamepadAxis::RightTrigger, 0.5f));
  oInput.PushEvent(input::SInputEvent::MakeGamepadButton(0u, input::EGamepadButton::South, true));
  oInput.Update(0.016f);

  CHECK(oInput.IsGamepadConnected(0u));
  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fX == Approx(0.5f).margin(1e-3f));
  CHECK(oInput.GetActionAxis1D(uActionTrigger) == Approx(0.5f).margin(1e-3f));
  CHECK(oInput.IsActionDown(input::kActionJump));
  CHECK(oInput.GetActionState(input::kActionJump).m_eSourceDevice == input::EInputDeviceType::Gamepad);

  // Frame 4: Multi-touch contacts and touch drag delta.
  oInput.PushEvent(input::SInputEvent::MakeTouch(10, input::ETouchPhase::Began, 50.0f, 60.0f));
  oInput.PushEvent(input::SInputEvent::MakeTouch(20, input::ETouchPhase::Began, 300.0f, 400.0f));
  oInput.Update(0.016f);
  CHECK(oInput.GetActiveTouchCount() == 2u);
  REQUIRE(oInput.FindTouchById(10) != nullptr);
  CHECK(oInput.FindTouchById(10)->m_bPressedThisFrame);

  oInput.PushEvent(input::SInputEvent::MakeTouch(10, input::ETouchPhase::Moved, 62.0f, 65.0f));
  oInput.PushEvent(input::SInputEvent::MakeTouch(20, input::ETouchPhase::Ended, 300.0f, 400.0f));
  oInput.Update(0.016f);
  CHECK(oInput.GetActiveTouchCount() == 1u);
  CHECK(oInput.GetActionAxis2D(uActionTouchDrag).m_fX == Approx(12.0f));
  CHECK(oInput.GetActionAxis2D(uActionTouchDrag).m_fY == Approx(5.0f));
}

TEST_CASE("F7-01a Extensible 6DoF XR pose provider feeds hand poses and resets on focus loss", "[F7-01][input][xr]")
{
  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());
  REQUIRE(oInput.PushContext(input::kContextGameplay));

  CMockSixDofPoseProvider oProvider;
  oProvider.m_oLeftHand.m_eSlot = input::EXrPoseSlot::LeftHandAim;
  oProvider.m_oLeftHand.m_v3Position = core::math::Vec3(-0.3f, 1.2f, -0.4f);
  oProvider.m_oLeftHand.m_uTrackingFlags = input::ToPoseTrackingMask(input::EPoseTrackingFlags::FullyTracked);
  oProvider.m_oLeftHand.m_fConfidence = 0.95f;

  oProvider.m_oRightHand.m_eSlot = input::EXrPoseSlot::RightHandAim;
  oProvider.m_oRightHand.m_v3Position = core::math::Vec3(0.35f, 1.25f, -0.45f);
  oProvider.m_oRightHand.m_uTrackingFlags = input::ToPoseTrackingMask(input::EPoseTrackingFlags::FullyTracked);
  oProvider.m_oRightHand.m_fConfidence = 1.0f;

  REQUIRE(oInput.RegisterPoseProvider(&oProvider));
  oInput.Update(0.016f);

  const input::SInputPose6DoF& oLeft = oInput.GetActionPose6DoF(input::kActionLeftHandPose);
  const input::SInputPose6DoF& oRight = oInput.GetActionPose6DoF(input::kActionRightHandPose);
  CHECK(oLeft.IsTracked());
  CHECK(oLeft.m_v3Position.m_fX == Approx(-0.3f));
  CHECK(oRight.IsTracked());
  CHECK(oRight.m_v3Position.m_fX == Approx(0.35f));

  oInput.OnFocusChanged(false);
  CHECK(oProvider.m_uFocusLostCalls == 1u);
  CHECK_FALSE(oInput.IsActionDown(input::kActionRightHandPose));
  CHECK(oInput.WasActionCanceled(input::kActionRightHandPose));

  REQUIRE(oInput.UnregisterPoseProvider(&oProvider));
}

TEST_CASE("F7-01a Context stack consumption, blocking contexts, and OnFocusChanged prevent stuck states", "[F7-01][input]")
{
  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());

  // Custom non-blocking overlay context above Gameplay that consumes Space but leaves W unconsumed.
  const input::ContextId uOverlayCtx = input::HashContextName("HudOverlay");
  const input::ActionId uOverlayConfirm = input::HashActionName("OverlayConfirm");
  REQUIRE(oInput.RegisterContext("HudOverlay", 50, false));
  REQUIRE(oInput.RegisterAction("OverlayConfirm", input::EActionValueType::Digital));
  REQUIRE(oInput.AddBinding(uOverlayCtx, input::SActionBinding::MakeKey(uOverlayConfirm, input::EKeyCode::Space, true)));

  REQUIRE(oInput.PushContext(input::kContextGameplay));
  REQUIRE(oInput.PushContext(uOverlayCtx));

  // Press Space and W simultaneously: Space is consumed by HudOverlay, W falls through to Gameplay.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, true));
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::W, true));
  oInput.Update(0.016f);

  CHECK(oInput.IsActionDown(uOverlayConfirm));
  CHECK_FALSE(oInput.IsActionDown(input::kActionJump));
  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fY == Approx(1.0f));

  // Push blocking Menu context (priority 200, blocksLowerContexts = true):
  // Gameplay's Move and HudOverlay's OverlayConfirm must both be cleanly canceled (no stuck state).
  REQUIRE(oInput.PushContext(input::kContextMenu));
  oInput.Update(0.016f);

  CHECK_FALSE(oInput.IsActionDown(input::kActionMove));
  CHECK(oInput.WasActionReleased(input::kActionMove));
  CHECK(oInput.WasActionCanceled(input::kActionMove));
  CHECK(oInput.IsActionDown(input::kActionUiConfirm)); // Space is bound to UiConfirm in Menu

  // Focus loss while holding Space in Menu clears all physical keys and cancels UiConfirm.
  oInput.PushEvent(input::SInputEvent::MakeFocusChanged(false));
  oInput.Update(0.016f);

  CHECK_FALSE(oInput.HasFocus());
  CHECK_FALSE(oInput.IsKeyDown(input::EKeyCode::Space));
  CHECK_FALSE(oInput.IsKeyDown(input::EKeyCode::W));
  CHECK_FALSE(oInput.IsActionDown(input::kActionUiConfirm));
  CHECK(oInput.WasActionCanceled(input::kActionUiConfirm));

  // Next frame unfocused: canceled flag clears, no phantom presses.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, true));
  oInput.Update(0.016f);
  CHECK_FALSE(oInput.IsActionDown(input::kActionUiConfirm));
  CHECK_FALSE(oInput.WasActionCanceled(input::kActionUiConfirm));

  // Regain focus: input resumes normally.
  oInput.OnFocusChanged(true);
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, true));
  oInput.Update(0.016f);
  CHECK(oInput.IsActionDown(input::kActionUiConfirm));
}

TEST_CASE("F7-01a Per-frame virtual action injection works and auto-expires next frame", "[F7-01][input][virtual]")
{
  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());
  REQUIRE(oInput.PushContext(input::kContextGameplay));

  // Frame 1: Virtual joystick injects Move + virtual button injects Fire.
  oInput.InjectVirtualAxis2D(input::kActionMove, core::math::Vec2(0.75f, -0.5f), input::kContextGameplay);
  oInput.InjectVirtualDigital(input::kActionFire, true, input::kContextGameplay);
  oInput.Update(0.016f);

  CHECK(oInput.IsActionDown(input::kActionMove));
  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fX == Approx(0.75f));
  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fY == Approx(-0.5f));
  CHECK(oInput.GetActionState(input::kActionMove).m_eSourceDevice == input::EInputDeviceType::Virtual);
  CHECK(oInput.IsActionDown(input::kActionFire));
  CHECK(oInput.WasActionPressed(input::kActionFire));

  // Frame 2: No re-injection -> both virtual actions auto-expire cleanly.
  oInput.Update(0.016f);
  CHECK_FALSE(oInput.IsActionDown(input::kActionMove));
  CHECK(oInput.GetActionAxis2D(input::kActionMove).m_fX == Approx(0.0f));
  CHECK_FALSE(oInput.IsActionDown(input::kActionFire));
  CHECK(oInput.WasActionReleased(input::kActionFire));

  // Frame 3: When Paused blocks Gameplay, virtual samples targeting Gameplay are ignored.
  REQUIRE(oInput.PushContext(input::kContextPaused));
  oInput.InjectVirtualDigital(input::kActionFire, true, input::kContextGameplay);
  oInput.Update(0.016f);
  CHECK_FALSE(oInput.IsActionDown(input::kActionFire));
}

TEST_CASE("F7-01b CUserSettingsStorage round-trips custom bindings, preserves foreign sections, and restores factory defaults", "[F7-01][input][settings]")
{
  const std::filesystem::path oTempDir = MakeTempTestDir("settings_roundtrip");

  // Platform path provider resolution check.
  CMockPlatformPathProvider oQuestProvider(input::EUserStoragePlatform::MetaQuest, oTempDir.string());
  input::CUserSettingsStorage oStorage;
  oStorage.SetApplicationId("template_game");
  oStorage.SetPathProvider(&oQuestProvider);
  const std::string sResolved = oStorage.ResolveSettingsFilePath();
  CHECK(sResolved.find("template_game") != std::string::npos);
  CHECK(sResolved.find("user_settings.json") != std::string::npos);

  // Seed unrelated sections ("graphics", "audio") before saving input bindings.
  std::string sError;
  REQUIRE(oStorage.SetSectionRawJson("graphics", 2u, R"({"vsync":true,"msaa":4,"preset":"High"})", &sError));
  REQUIRE(oStorage.SetSectionRawJson("audio", 1u, R"({"master":0.85,"music":0.6})", &sError));

  // Customize input bindings (rebind Jump to F, invert Look Y, adjust sensitivity & deadzone).
  input::CInputSystem oInputA;
  REQUIRE(oInputA.Initialize());
  REQUIRE(oInputA.PushContext(input::kContextGameplay));

  const input::SActionBinding oCustomJump = input::SActionBinding::MakeKey(input::kActionJump, input::EKeyCode::F);
  REQUIRE(oInputA.ReplaceActionBindings(input::kContextGameplay, input::kActionJump, &oCustomJump, 1u));

  input::SActionBinding oCustomLook = input::SActionBinding::MakeMouseDelta2D(input::kActionLook, 2.5f, 1.25f, true);
  REQUIRE(oInputA.ReplaceActionBindings(input::kContextGameplay, input::kActionLook, &oCustomLook, 1u));

  REQUIRE(oStorage.CaptureInputBindings(oInputA, &sError));
  REQUIRE(oStorage.SaveToFile({}, true, &sError));

  // Load into a fresh CUserSettingsStorage + fresh CInputSystem.
  input::CUserSettingsStorage oLoadedStorage;
  oLoadedStorage.SetApplicationId("template_game");
  oLoadedStorage.SetPathProvider(&oQuestProvider);
  REQUIRE(oLoadedStorage.LoadFromFile({}, false, &sError));

  // Foreign sections must remain intact.
  REQUIRE(oLoadedStorage.HasSection("graphics"));
  REQUIRE(oLoadedStorage.HasSection("audio"));
  REQUIRE(oLoadedStorage.HasSection("input"));
  CHECK(oLoadedStorage.FindSection("graphics")->m_uVersion == 2u);
  CHECK(oLoadedStorage.FindSection("graphics")->m_sRawJsonObject.find("\"msaa\":4") != std::string::npos);
  CHECK(oLoadedStorage.FindSection("audio")->m_sRawJsonObject.find("\"master\":0.85") != std::string::npos);

  input::CInputSystem oInputB;
  REQUIRE(oInputB.Initialize());
  REQUIRE(oInputB.PushContext(input::kContextGameplay));
  REQUIRE(oLoadedStorage.ApplyInputBindings(oInputB, &sError));

  // Verify rebound Jump (F works, Space no longer jumps) and custom Look processor (sensitivity + invertY).
  oInputB.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, true));
  oInputB.Update(0.016f);
  CHECK_FALSE(oInputB.IsActionDown(input::kActionJump));

  oInputB.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, false));
  oInputB.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::F, true));
  oInputB.PushEvent(input::SInputEvent::MakeMouseMove(10.0f, 10.0f));
  oInputB.Update(0.016f);
  CHECK(oInputB.IsActionDown(input::kActionJump));

  oInputB.PushEvent(input::SInputEvent::MakeMouseMove(14.0f, 18.0f));
  oInputB.Update(0.016f);
  CHECK(oInputB.GetActionAxis2D(input::kActionLook).m_fX == Approx(10.0f));  // 4 * 2.5
  CHECK(oInputB.GetActionAxis2D(input::kActionLook).m_fY == Approx(-10.0f)); // -(8 * 1.25)

  // Restore factory defaults: Space jumps again, "input" section removed, "graphics" & "audio" preserved!
  oLoadedStorage.RestoreFactoryInputBindings(oInputB, true);
  CHECK_FALSE(oLoadedStorage.HasSection("input"));
  CHECK(oLoadedStorage.HasSection("graphics"));
  CHECK(oLoadedStorage.HasSection("audio"));
  REQUIRE(oLoadedStorage.SaveToFile({}, true, &sError));

  oInputB.ResetAllPhysicalStates();
  oInputB.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, true));
  oInputB.Update(0.016f);
  CHECK(oInputB.IsActionDown(input::kActionJump));

  // Standalone default_bindings.json save/load + malformed JSON rejection.
  const std::string sDefaultBindingsFile = (oTempDir / "default_bindings.json").string();
  REQUIRE(input::CUserSettingsStorage::SaveInputBindingsToFile(sDefaultBindingsFile, oInputA, true, &sError));

  input::CInputSystem oInputC;
  REQUIRE(oInputC.Initialize());
  REQUIRE(input::CUserSettingsStorage::LoadInputBindingsFromFile(sDefaultBindingsFile, oInputC, true, &sError));
  REQUIRE(oInputC.PushContext(input::kContextGameplay));
  oInputC.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::F, true));
  oInputC.Update(0.016f);
  CHECK(oInputC.IsActionDown(input::kActionJump));

  // Malformed JSON must fail gracefully without exceptions or clobbering sections.
  CHECK_FALSE(oLoadedStorage.LoadFromJsonString("{bad json", false, &sError));
  CHECK(oLoadedStorage.HasSection("graphics"));
  CHECK(oLoadedStorage.HasSection("audio"));

  std::error_code oEc;
  std::filesystem::remove_all(oTempDir, oEc);
}
