#pragma once

#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

namespace input
{

// 64-bit deterministic FNV-1a hashes for zero-allocation action and context lookups.
using ActionId = uint64_t;
using ContextId = uint64_t;

inline constexpr ActionId kInvalidActionId = 0ull;
inline constexpr ContextId kInvalidContextId = 0ull;

inline constexpr uint32_t kMaxGamepads = 4u;
inline constexpr uint32_t kMaxTouchPoints = 10u;
inline constexpr uint32_t kMaxCompositeKeys = 4u;

// Compile-time / runtime deterministic 64-bit FNV-1a hash (ASCII case-sensitive).
// Remaps 0 to 1 so non-empty strings never collide with kInvalidActionId / kInvalidContextId.
[[nodiscard]] constexpr uint64_t HashInputIdentifier(std::string_view _svName) noexcept
{
  if (_svName.empty())
  {
    return 0ull;
  }

  uint64_t uHash = 0xcbf29ce484222325ull;
  for (char cCh : _svName)
  {
    uHash ^= static_cast<uint64_t>(static_cast<unsigned char>(cCh));
    uHash *= 0x100000001b3ull;
  }
  return (uHash == 0ull) ? 1ull : uHash;
}

[[nodiscard]] constexpr ActionId HashActionName(std::string_view _svActionName) noexcept
{
  return HashInputIdentifier(_svActionName);
}

[[nodiscard]] constexpr ContextId HashContextName(std::string_view _svContextName) noexcept
{
  return HashInputIdentifier(_svContextName);
}

// Canonical engine input context identifiers (F7-01a, F7-03b, F7-04b, F7-05a).
inline constexpr std::string_view kContextNameEditor = "Editor";
inline constexpr std::string_view kContextNameGameplay = "Gameplay";
inline constexpr std::string_view kContextNameMenu = "Menu";
inline constexpr std::string_view kContextNamePaused = "Paused";

inline constexpr ContextId kContextEditor = HashContextName(kContextNameEditor);
inline constexpr ContextId kContextGameplay = HashContextName(kContextNameGameplay);
inline constexpr ContextId kContextMenu = HashContextName(kContextNameMenu);
inline constexpr ContextId kContextPaused = HashContextName(kContextNamePaused);

// Canonical logical gameplay & UI navigation actions.
inline constexpr std::string_view kActionNameMove = "Move";
inline constexpr std::string_view kActionNameLook = "Look";
inline constexpr std::string_view kActionNameFire = "Fire";
inline constexpr std::string_view kActionNameJump = "Jump";
inline constexpr std::string_view kActionNameInteract = "Interact";
inline constexpr std::string_view kActionNamePause = "Pause";
inline constexpr std::string_view kActionNameUiNavigate = "UiNavigate";
inline constexpr std::string_view kActionNameUiConfirm = "UiConfirm";
inline constexpr std::string_view kActionNameUiCancel = "UiCancel";
inline constexpr std::string_view kActionNameLeftHandPose = "LeftHandPose";
inline constexpr std::string_view kActionNameRightHandPose = "RightHandPose";

inline constexpr ActionId kActionMove = HashActionName(kActionNameMove);
inline constexpr ActionId kActionLook = HashActionName(kActionNameLook);
inline constexpr ActionId kActionFire = HashActionName(kActionNameFire);
inline constexpr ActionId kActionJump = HashActionName(kActionNameJump);
inline constexpr ActionId kActionInteract = HashActionName(kActionNameInteract);
inline constexpr ActionId kActionPause = HashActionName(kActionNamePause);
inline constexpr ActionId kActionUiNavigate = HashActionName(kActionNameUiNavigate);
inline constexpr ActionId kActionUiConfirm = HashActionName(kActionNameUiConfirm);
inline constexpr ActionId kActionUiCancel = HashActionName(kActionNameUiCancel);
inline constexpr ActionId kActionLeftHandPose = HashActionName(kActionNameLeftHandPose);
inline constexpr ActionId kActionRightHandPose = HashActionName(kActionNameRightHandPose);

// Physical or virtual device family originating an event or action state.
enum class EInputDeviceType : uint8_t
{
  None = 0u,
  Keyboard,
  Mouse,
  Gamepad,
  Touch,
  XrSixDof,
  Virtual
};

// Platform-independent physical keyboard key codes.
enum class EKeyCode : uint16_t
{
  Unknown = 0u,

  A, B, C, D, E, F, G, H, I, J, K, L, M,
  N, O, P, Q, R, S, T, U, V, W, X, Y, Z,

  Num0, Num1, Num2, Num3, Num4, Num5, Num6, Num7, Num8, Num9,

  F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,

  Space,
  Enter,
  Escape,
  Tab,
  Backspace,
  Delete,
  Insert,
  Home,
  End,
  PageUp,
  PageDown,

  Left,
  Right,
  Up,
  Down,

  LeftShift,
  RightShift,
  LeftCtrl,
  RightCtrl,
  LeftAlt,
  RightAlt,
  LeftSuper,
  RightSuper,

  Grave,
  Minus,
  Equal,
  LeftBracket,
  RightBracket,
  Backslash,
  Semicolon,
  Apostrophe,
  Comma,
  Period,
  Slash,

  Count
};

// Platform-independent mouse buttons.
enum class EMouseButton : uint8_t
{
  Left = 0u,
  Right,
  Middle,
  Extra1,
  Extra2,
  Count
};

// Mouse 1D continuous axes.
enum class EMouseAxis : uint8_t
{
  DeltaX = 0u,
  DeltaY,
  WheelX,
  WheelY,
  Count
};

// Unified gamepad / console / XR motion-controller digital buttons.
enum class EGamepadButton : uint8_t
{
  South = 0u,           // Xbox A / DualSense Cross / Switch B / Quest A-X
  East,                 // Xbox B / DualSense Circle / Switch A / Quest B-Y
  West,                 // Xbox X / DualSense Square / Switch Y
  North,                // Xbox Y / DualSense Triangle / Switch X
  LeftShoulder,         // LB / L1
  RightShoulder,        // RB / R1
  LeftTriggerDigital,   // LT threshold / L2 click
  RightTriggerDigital,  // RT threshold / R2 click
  BackSelect,           // View / Share / Minus
  StartOptions,         // Menu / Options / Plus
  GuideSystem,          // Guide / PS / Home
  LeftStickClick,       // L3
  RightStickClick,      // R3
  DPadUp,
  DPadDown,
  DPadLeft,
  DPadRight,
  TouchpadClick,        // DualSense touchpad
  XrGripClick,          // Quest / OpenXR squeeze click
  XrMenu,               // Quest / OpenXR menu button
  Count
};

// Unified gamepad / XR controller continuous axes.
enum class EGamepadAxis : uint8_t
{
  LeftX = 0u,        // [-1, +1] (+X right)
  LeftY,             // [-1, +1] (+Y up / forward)
  RightX,            // [-1, +1] (+X right)
  RightY,            // [-1, +1] (+Y up)
  LeftTrigger,       // [ 0, +1]
  RightTrigger,      // [ 0, +1]
  Count
};

// Multi-touch contact lifecycle phase (Android, iOS, touchscreens).
enum class ETouchPhase : uint8_t
{
  Began = 0u,
  Moved,
  Stationary,
  Ended,
  Cancelled
};

// Canonical 6DoF pose slots for OpenXR / Meta Quest HMD, hand controllers, and auxiliary sensors.
enum class EXrPoseSlot : uint8_t
{
  HeadHmd = 0u,
  LeftHandAim,
  LeftHandGrip,
  RightHandAim,
  RightHandGrip,
  Tracker0,
  Tracker1,
  CustomSensor,
  Count = 8u
};

// Bitmask flags describing validity of a sampled 6DoF pose.
enum class EPoseTrackingFlags : uint32_t
{
  None = 0u,
  OrientationValid = 1u << 0u,
  PositionValid = 1u << 1u,
  LinearVelocityValid = 1u << 2u,
  AngularVelocityValid = 1u << 3u,
  FullyTracked = (1u << 0u) | (1u << 1u)
};

[[nodiscard]] constexpr uint32_t ToPoseTrackingMask(EPoseTrackingFlags _eFlags) noexcept
{
  return static_cast<uint32_t>(_eFlags);
}

// 64-byte cache-line-aligned 6DoF pose sample in engine Right-Handed Y-Up space (+X right, +Y up, -Z forward).
struct alignas(16) SInputPose6DoF
{
  core::math::Quat m_qOrientation = core::math::Quat::Identity();
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  uint32_t m_uTrackingFlags = 0u;
  core::math::Vec3 m_v3LinearVelocity = core::math::Vec3::Zero();
  float m_fConfidence = 0.0f;
  core::math::Vec3 m_v3AngularVelocity = core::math::Vec3::Zero();
  EXrPoseSlot m_eSlot = EXrPoseSlot::HeadHmd;
  uint8_t m_uDeviceIndex = 0u;
  uint8_t m_auPad[2]{};

  [[nodiscard]] constexpr bool IsOrientationValid() const noexcept
  {
    return (m_uTrackingFlags & ToPoseTrackingMask(EPoseTrackingFlags::OrientationValid)) != 0u;
  }

  [[nodiscard]] constexpr bool IsPositionValid() const noexcept
  {
    return (m_uTrackingFlags & ToPoseTrackingMask(EPoseTrackingFlags::PositionValid)) != 0u;
  }

  [[nodiscard]] constexpr bool IsTracked() const noexcept
  {
    return IsOrientationValid() && IsPositionValid();
  }
};

static_assert(sizeof(SInputPose6DoF) == 64, "input::SInputPose6DoF must occupy 64 bytes (1 cache line).");
static_assert(alignof(SInputPose6DoF) == 16, "input::SInputPose6DoF must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SInputPose6DoF>, "input::SInputPose6DoF must be trivially copyable.");
static_assert(std::is_standard_layout_v<SInputPose6DoF>, "input::SInputPose6DoF must have standard layout.");

// Extensible hardware/runtime 6DoF pose provider contract (OpenXR, Meta Quest, mobile IMU/ARCore/ARKit).
// Non-RTTI, exception-free interface polled once per CInputSystem::Update().
class ISixDofPoseProvider
{
public:
  virtual ~ISixDofPoseProvider() noexcept = default;

  ISixDofPoseProvider(const ISixDofPoseProvider&) = delete;
  ISixDofPoseProvider& operator=(const ISixDofPoseProvider&) = delete;

  [[nodiscard]] virtual std::string_view GetProviderName() const noexcept = 0;

  // Writes up to _uMaxPoses active 6DoF poses into _pOutPoses and returns the number of poses written.
  [[nodiscard]] virtual uint32_t PollPoses(
      SInputPose6DoF* _pOutPoses,
      uint32_t _uMaxPoses) noexcept = 0;

  // Invoked when the application loses focus or enters XR session standby so tracking state resets cleanly.
  virtual void OnFocusLost() noexcept {}

protected:
  ISixDofPoseProvider() noexcept = default;
};

// Active multi-touch contact snapshot tracked by CInputSystem.
struct STouchContactState
{
  int64_t m_iTouchId = -1;
  core::math::Vec2 m_v2Position = core::math::Vec2::Zero();
  core::math::Vec2 m_v2StartPosition = core::math::Vec2::Zero();
  core::math::Vec2 m_v2Delta = core::math::Vec2::Zero();
  ETouchPhase m_ePhase = ETouchPhase::Ended;
  bool m_bActive = false;
  bool m_bPressedThisFrame = false;
  bool m_bReleasedThisFrame = false;
};

// Raw synthetic or platform input event discriminant.
enum class EInputEventKind : uint8_t
{
  None = 0u,
  Key,
  MouseButton,
  MouseMove,
  MouseWheel,
  GamepadConnection,
  GamepadButton,
  GamepadAxis,
  Touch,
  Pose6DoF,
  FocusChanged,
  TextChar
};

// Flat 80-byte aligned raw input event consumed by CInputSystem::PushEvent() (zero heap allocations).
struct alignas(16) SInputEvent
{
  SInputPose6DoF m_oPose{};
  float m_fX = 0.0f;
  float m_fY = 0.0f;
  int64_t m_iTouchId = -1;
  uint32_t m_uCodepoint = 0u;
  EKeyCode m_eKey = EKeyCode::Unknown;
  EInputEventKind m_eKind = EInputEventKind::None;
  uint8_t m_uSubCode = 0u;     // EMouseButton / EGamepadButton / EGamepadAxis / ETouchPhase
  uint8_t m_uDeviceIndex = 0u; // Gamepad index [0..kMaxGamepads-1]
  bool m_bPressed = false;     // Key/button down, gamepad connected, or window focused
  bool m_bIsRepeat = false;
  uint8_t m_uPad = 0u;

  [[nodiscard]] static constexpr SInputEvent MakeKey(
      EKeyCode _eKey,
      bool _bDown,
      bool _bRepeat = false) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::Key;
    oEv.m_eKey = _eKey;
    oEv.m_bPressed = _bDown;
    oEv.m_bIsRepeat = _bRepeat;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeMouseButton(
      EMouseButton _eButton,
      bool _bDown,
      float _fPosX = 0.0f,
      float _fPosY = 0.0f) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::MouseButton;
    oEv.m_uSubCode = static_cast<uint8_t>(_eButton);
    oEv.m_bPressed = _bDown;
    oEv.m_fX = _fPosX;
    oEv.m_fY = _fPosY;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeMouseMove(
      float _fPosX,
      float _fPosY) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::MouseMove;
    oEv.m_fX = _fPosX;
    oEv.m_fY = _fPosY;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeMouseWheel(
      float _fWheelX,
      float _fWheelY) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::MouseWheel;
    oEv.m_fX = _fWheelX;
    oEv.m_fY = _fWheelY;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeGamepadConnection(
      uint8_t _uGamepadIndex,
      bool _bConnected) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::GamepadConnection;
    oEv.m_uDeviceIndex = _uGamepadIndex;
    oEv.m_bPressed = _bConnected;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeGamepadButton(
      uint8_t _uGamepadIndex,
      EGamepadButton _eButton,
      bool _bDown) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::GamepadButton;
    oEv.m_uDeviceIndex = _uGamepadIndex;
    oEv.m_uSubCode = static_cast<uint8_t>(_eButton);
    oEv.m_bPressed = _bDown;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeGamepadAxis(
      uint8_t _uGamepadIndex,
      EGamepadAxis _eAxis,
      float _fValue) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::GamepadAxis;
    oEv.m_uDeviceIndex = _uGamepadIndex;
    oEv.m_uSubCode = static_cast<uint8_t>(_eAxis);
    oEv.m_fX = _fValue;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeTouch(
      int64_t _iTouchId,
      ETouchPhase _ePhase,
      float _fPosX,
      float _fPosY) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::Touch;
    oEv.m_iTouchId = _iTouchId;
    oEv.m_uSubCode = static_cast<uint8_t>(_ePhase);
    oEv.m_fX = _fPosX;
    oEv.m_fY = _fPosY;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakePose6DoF(
      const SInputPose6DoF& _roPose) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::Pose6DoF;
    oEv.m_oPose = _roPose;
    return oEv;
  }

  [[nodiscard]] static constexpr SInputEvent MakeFocusChanged(bool _bHasFocus) noexcept
  {
    SInputEvent oEv{};
    oEv.m_eKind = EInputEventKind::FocusChanged;
    oEv.m_bPressed = _bHasFocus;
    return oEv;
  }
};

static_assert(sizeof(SInputEvent) == 96, "input::SInputEvent size must be 96 bytes.");
static_assert(alignof(SInputEvent) == 16, "input::SInputEvent must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SInputEvent>, "input::SInputEvent must be trivially copyable.");

// Logical value domain of a registered action.
enum class EActionValueType : uint8_t
{
  Digital = 0u,
  Axis1D,
  Axis2D,
  Pose6DoF
};

// Frame transition bitmask of an evaluated logical action.
enum class EActionTriggerFlags : uint8_t
{
  None = 0u,
  Started = 1u << 0u,   // Digital/analog became active this frame
  Ongoing = 1u << 1u,   // Currently active / held
  Triggered = 1u << 2u, // Fired this frame
  Completed = 1u << 3u, // Cleanly released this frame
  Canceled = 1u << 4u   // Aborted due to focus loss or blocking context switch
};

// Deadzone remapping curve for analog sticks and triggers.
enum class EDeadzoneMode : uint8_t
{
  RadialScaled = 0u, // Circular 2D deadzone with smooth [deadzoneMin..deadzoneMax] -> [0..1] rescale
  AxialScaled        // Per-axis independent deadzone rescale
};

// Analog stick / mouse / touch axis conditioning parameters (serializable in user_settings.json).
struct SAxisProcessorDesc
{
  float m_fDeadzoneMin = 0.15f;
  float m_fDeadzoneMax = 0.95f;
  float m_fSensitivityX = 1.0f;
  float m_fSensitivityY = 1.0f;
  EDeadzoneMode m_eDeadzoneMode = EDeadzoneMode::RadialScaled;
  bool m_bInvertX = false;
  bool m_bInvertY = false;
};

// Physical control source bound to a logical action inside an input context.
enum class EBindingSourceKind : uint8_t
{
  None = 0u,
  Key,              // Digital or 1D (+1 when held)
  KeyComposite1D,   // Negative key (m_aeKeys[0]) / Positive key (m_aeKeys[1]) -> [-1, +1]
  KeyComposite2D,   // Up [0], Down [1], Left [2], Right [3] (e.g. WASD / Arrows) -> normalized Vec2
  MouseButton,      // Digital
  MouseDelta2D,     // Relative mouse motion Vec2(dx, dy)
  MouseWheel1D,     // Vertical/horizontal wheel delta
  GamepadButton,    // Digital
  GamepadAxis1D,    // Single trigger or stick axis
  GamepadStick2D,   // Dual-axis stick (m_eAxisX, m_eAxisY)
  TouchTap,         // Primary or any touch tap
  TouchDrag2D,      // Touch drag delta Vec2
  XrPose6DoF        // Bound EXrPoseSlot
};

// Concrete physical-to-logical binding entry within a named InputContext.
struct SActionBinding
{
  ActionId m_uActionId = kInvalidActionId;
  EBindingSourceKind m_eSourceKind = EBindingSourceKind::None;
  uint8_t m_uGamepadIndex = 0u; // 0xFFu = any connected gamepad
  EMouseButton m_eMouseButton = EMouseButton::Left;
  EMouseAxis m_eMouseAxis = EMouseAxis::WheelY;
  EGamepadButton m_eGamepadButton = EGamepadButton::South;
  EGamepadAxis m_eAxisX = EGamepadAxis::LeftX;
  EGamepadAxis m_eAxisY = EGamepadAxis::LeftY;
  EXrPoseSlot m_ePoseSlot = EXrPoseSlot::RightHandAim;
  EKeyCode m_aeKeys[kMaxCompositeKeys]{
      EKeyCode::Unknown,
      EKeyCode::Unknown,
      EKeyCode::Unknown,
      EKeyCode::Unknown};
  SAxisProcessorDesc m_oProcessor{};
  float m_fDigitalPressThreshold = 0.5f;
  bool m_bConsumeInput = true;

  [[nodiscard]] static constexpr SActionBinding MakeKey(
      ActionId _uActionId,
      EKeyCode _eKey,
      bool _bConsume = true) noexcept
  {
    SActionBinding oBind{};
    oBind.m_uActionId = _uActionId;
    oBind.m_eSourceKind = EBindingSourceKind::Key;
    oBind.m_aeKeys[0] = _eKey;
    oBind.m_bConsumeInput = _bConsume;
    return oBind;
  }

  [[nodiscard]] static constexpr SActionBinding MakeKeyComposite2D(
      ActionId _uActionId,
      EKeyCode _eUp,
      EKeyCode _eDown,
      EKeyCode _eLeft,
      EKeyCode _eRight,
      bool _bConsume = true) noexcept
  {
    SActionBinding oBind{};
    oBind.m_uActionId = _uActionId;
    oBind.m_eSourceKind = EBindingSourceKind::KeyComposite2D;
    oBind.m_aeKeys[0] = _eUp;
    oBind.m_aeKeys[1] = _eDown;
    oBind.m_aeKeys[2] = _eLeft;
    oBind.m_aeKeys[3] = _eRight;
    oBind.m_bConsumeInput = _bConsume;
    return oBind;
  }

  [[nodiscard]] static constexpr SActionBinding MakeMouseButton(
      ActionId _uActionId,
      EMouseButton _eButton,
      bool _bConsume = true) noexcept
  {
    SActionBinding oBind{};
    oBind.m_uActionId = _uActionId;
    oBind.m_eSourceKind = EBindingSourceKind::MouseButton;
    oBind.m_eMouseButton = _eButton;
    oBind.m_bConsumeInput = _bConsume;
    return oBind;
  }

  [[nodiscard]] static constexpr SActionBinding MakeMouseDelta2D(
      ActionId _uActionId,
      float _fSensitivityX = 1.0f,
      float _fSensitivityY = 1.0f,
      bool _bInvertY = false,
      bool _bConsume = true) noexcept
  {
    SActionBinding oBind{};
    oBind.m_uActionId = _uActionId;
    oBind.m_eSourceKind = EBindingSourceKind::MouseDelta2D;
    oBind.m_oProcessor.m_fDeadzoneMin = 0.0f;
    oBind.m_oProcessor.m_fDeadzoneMax = 1.0f;
    oBind.m_oProcessor.m_fSensitivityX = _fSensitivityX;
    oBind.m_oProcessor.m_fSensitivityY = _fSensitivityY;
    oBind.m_oProcessor.m_bInvertY = _bInvertY;
    oBind.m_bConsumeInput = _bConsume;
    return oBind;
  }

  [[nodiscard]] static constexpr SActionBinding MakeGamepadButton(
      ActionId _uActionId,
      EGamepadButton _eButton,
      uint8_t _uGamepadIndex = 0xFFu,
      bool _bConsume = true) noexcept
  {
    SActionBinding oBind{};
    oBind.m_uActionId = _uActionId;
    oBind.m_eSourceKind = EBindingSourceKind::GamepadButton;
    oBind.m_eGamepadButton = _eButton;
    oBind.m_uGamepadIndex = _uGamepadIndex;
    oBind.m_bConsumeInput = _bConsume;
    return oBind;
  }

  [[nodiscard]] static constexpr SActionBinding MakeGamepadStick2D(
      ActionId _uActionId,
      EGamepadAxis _eAxisX = EGamepadAxis::LeftX,
      EGamepadAxis _eAxisY = EGamepadAxis::LeftY,
      float _fDeadzoneMin = 0.15f,
      uint8_t _uGamepadIndex = 0xFFu,
      bool _bConsume = true) noexcept
  {
    SActionBinding oBind{};
    oBind.m_uActionId = _uActionId;
    oBind.m_eSourceKind = EBindingSourceKind::GamepadStick2D;
    oBind.m_eAxisX = _eAxisX;
    oBind.m_eAxisY = _eAxisY;
    oBind.m_uGamepadIndex = _uGamepadIndex;
    oBind.m_oProcessor.m_fDeadzoneMin = _fDeadzoneMin;
    oBind.m_bConsumeInput = _bConsume;
    return oBind;
  }

  [[nodiscard]] static constexpr SActionBinding MakeXrPose6DoF(
      ActionId _uActionId,
      EXrPoseSlot _eSlot,
      bool _bConsume = true) noexcept
  {
    SActionBinding oBind{};
    oBind.m_uActionId = _uActionId;
    oBind.m_eSourceKind = EBindingSourceKind::XrPose6DoF;
    oBind.m_ePoseSlot = _eSlot;
    oBind.m_bConsumeInput = _bConsume;
    return oBind;
  }
};

// Logical action registration descriptor.
struct SActionDesc
{
  std::string m_sName;
  ActionId m_uActionId = kInvalidActionId;
  EActionValueType m_eValueType = EActionValueType::Digital;
};

// Per-frame evaluated snapshot of a logical action.
struct alignas(16) SActionState
{
  SInputPose6DoF m_oPose{};
  core::math::Vec2 m_v2Axis = core::math::Vec2::Zero();
  float m_fValue = 0.0f;
  ContextId m_uEvaluatedContextId = kInvalidContextId;
  EActionValueType m_eValueType = EActionValueType::Digital;
  uint8_t m_uTriggerFlags = 0u;
  EInputDeviceType m_eSourceDevice = EInputDeviceType::None;
  bool m_bActive = false;
  bool m_bPressedThisFrame = false;
  bool m_bReleasedThisFrame = false;
  bool m_bCanceledThisFrame = false;
  uint8_t m_uPad = 0u;
};

static_assert(alignof(SActionState) == 16, "input::SActionState must be 16-byte aligned.");

// Per-frame virtual action sample injected by in-game HUD touch widgets (F7-04b -> F7-01a)
// without coupling CInputSystem to UI headers.
struct alignas(16) SVirtualActionSample
{
  SInputPose6DoF m_oPose{};
  ActionId m_uActionId = kInvalidActionId;
  ContextId m_uTargetContextId = kInvalidContextId; // kInvalidContextId = active top matching context
  core::math::Vec2 m_v2Axis = core::math::Vec2::Zero();
  float m_fValue = 0.0f;
  EActionValueType m_eValueType = EActionValueType::Digital;
  bool m_bDigitalDown = false;
  uint8_t m_auPad[6]{};
};

static_assert(alignof(SVirtualActionSample) == 16, "input::SVirtualActionSample must be 16-byte aligned.");

// String conversion utilities for JSON binding serialization (F7-01b).
[[nodiscard]] std::string_view KeyCodeToString(EKeyCode _eKey) noexcept;
[[nodiscard]] bool TryParseKeyCode(std::string_view _svText, EKeyCode& _reOutKey) noexcept;

[[nodiscard]] std::string_view MouseButtonToString(EMouseButton _eButton) noexcept;
[[nodiscard]] bool TryParseMouseButton(std::string_view _svText, EMouseButton& _reOutButton) noexcept;

[[nodiscard]] std::string_view GamepadButtonToString(EGamepadButton _eButton) noexcept;
[[nodiscard]] bool TryParseGamepadButton(std::string_view _svText, EGamepadButton& _reOutButton) noexcept;

[[nodiscard]] std::string_view GamepadAxisToString(EGamepadAxis _eAxis) noexcept;
[[nodiscard]] bool TryParseGamepadAxis(std::string_view _svText, EGamepadAxis& _reOutAxis) noexcept;

[[nodiscard]] std::string_view XrPoseSlotToString(EXrPoseSlot _eSlot) noexcept;
[[nodiscard]] bool TryParseXrPoseSlot(std::string_view _svText, EXrPoseSlot& _reOutSlot) noexcept;

[[nodiscard]] std::string_view BindingSourceKindToString(EBindingSourceKind _eKind) noexcept;
[[nodiscard]] bool TryParseBindingSourceKind(std::string_view _svText, EBindingSourceKind& _reOutKind) noexcept;

// Pure math conditioning helper applying deadzone, axis inversion, and sensitivity.
[[nodiscard]] core::math::Vec2 ApplyAxisProcessor2D(
    const core::math::Vec2& _rv2Raw,
    const SAxisProcessorDesc& _roProcessor) noexcept;

[[nodiscard]] float ApplyAxisProcessor1D(
    float _fRaw,
    const SAxisProcessorDesc& _roProcessor) noexcept;

} // namespace input
