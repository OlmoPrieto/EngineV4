#include "input/InputSystem.h"

#include "render/RenderDevice.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace input
{

namespace
{

template <typename TEnum>
struct SEnumNameEntry
{
  TEnum m_eValue;
  std::string_view m_svName;
};

constexpr SEnumNameEntry<EKeyCode> kKeyCodeTable[] = {
    {EKeyCode::Unknown, "Unknown"},
    {EKeyCode::A, "A"},
    {EKeyCode::B, "B"},
    {EKeyCode::C, "C"},
    {EKeyCode::D, "D"},
    {EKeyCode::E, "E"},
    {EKeyCode::F, "F"},
    {EKeyCode::G, "G"},
    {EKeyCode::H, "H"},
    {EKeyCode::I, "I"},
    {EKeyCode::J, "J"},
    {EKeyCode::K, "K"},
    {EKeyCode::L, "L"},
    {EKeyCode::M, "M"},
    {EKeyCode::N, "N"},
    {EKeyCode::O, "O"},
    {EKeyCode::P, "P"},
    {EKeyCode::Q, "Q"},
    {EKeyCode::R, "R"},
    {EKeyCode::S, "S"},
    {EKeyCode::T, "T"},
    {EKeyCode::U, "U"},
    {EKeyCode::V, "V"},
    {EKeyCode::W, "W"},
    {EKeyCode::X, "X"},
    {EKeyCode::Y, "Y"},
    {EKeyCode::Z, "Z"},
    {EKeyCode::Num0, "Num0"},
    {EKeyCode::Num1, "Num1"},
    {EKeyCode::Num2, "Num2"},
    {EKeyCode::Num3, "Num3"},
    {EKeyCode::Num4, "Num4"},
    {EKeyCode::Num5, "Num5"},
    {EKeyCode::Num6, "Num6"},
    {EKeyCode::Num7, "Num7"},
    {EKeyCode::Num8, "Num8"},
    {EKeyCode::Num9, "Num9"},
    {EKeyCode::F1, "F1"},
    {EKeyCode::F2, "F2"},
    {EKeyCode::F3, "F3"},
    {EKeyCode::F4, "F4"},
    {EKeyCode::F5, "F5"},
    {EKeyCode::F6, "F6"},
    {EKeyCode::F7, "F7"},
    {EKeyCode::F8, "F8"},
    {EKeyCode::F9, "F9"},
    {EKeyCode::F10, "F10"},
    {EKeyCode::F11, "F11"},
    {EKeyCode::F12, "F12"},
    {EKeyCode::Space, "Space"},
    {EKeyCode::Enter, "Enter"},
    {EKeyCode::Escape, "Escape"},
    {EKeyCode::Tab, "Tab"},
    {EKeyCode::Backspace, "Backspace"},
    {EKeyCode::Delete, "Delete"},
    {EKeyCode::Insert, "Insert"},
    {EKeyCode::Home, "Home"},
    {EKeyCode::End, "End"},
    {EKeyCode::PageUp, "PageUp"},
    {EKeyCode::PageDown, "PageDown"},
    {EKeyCode::Left, "Left"},
    {EKeyCode::Right, "Right"},
    {EKeyCode::Up, "Up"},
    {EKeyCode::Down, "Down"},
    {EKeyCode::LeftShift, "LeftShift"},
    {EKeyCode::RightShift, "RightShift"},
    {EKeyCode::LeftCtrl, "LeftCtrl"},
    {EKeyCode::RightCtrl, "RightCtrl"},
    {EKeyCode::LeftAlt, "LeftAlt"},
    {EKeyCode::RightAlt, "RightAlt"},
    {EKeyCode::LeftSuper, "LeftSuper"},
    {EKeyCode::RightSuper, "RightSuper"},
    {EKeyCode::Grave, "Grave"},
    {EKeyCode::Minus, "Minus"},
    {EKeyCode::Equal, "Equal"},
    {EKeyCode::LeftBracket, "LeftBracket"},
    {EKeyCode::RightBracket, "RightBracket"},
    {EKeyCode::Backslash, "Backslash"},
    {EKeyCode::Semicolon, "Semicolon"},
    {EKeyCode::Apostrophe, "Apostrophe"},
    {EKeyCode::Comma, "Comma"},
    {EKeyCode::Period, "Period"},
    {EKeyCode::Slash, "Slash"},
};

constexpr SEnumNameEntry<EMouseButton> kMouseButtonTable[] = {
    {EMouseButton::Left, "Left"},
    {EMouseButton::Right, "Right"},
    {EMouseButton::Middle, "Middle"},
    {EMouseButton::Extra1, "Extra1"},
    {EMouseButton::Extra2, "Extra2"},
};

constexpr SEnumNameEntry<EGamepadButton> kGamepadButtonTable[] = {
    {EGamepadButton::South, "South"},
    {EGamepadButton::East, "East"},
    {EGamepadButton::West, "West"},
    {EGamepadButton::North, "North"},
    {EGamepadButton::LeftShoulder, "LeftShoulder"},
    {EGamepadButton::RightShoulder, "RightShoulder"},
    {EGamepadButton::LeftTriggerDigital, "LeftTriggerDigital"},
    {EGamepadButton::RightTriggerDigital, "RightTriggerDigital"},
    {EGamepadButton::BackSelect, "BackSelect"},
    {EGamepadButton::StartOptions, "StartOptions"},
    {EGamepadButton::GuideSystem, "GuideSystem"},
    {EGamepadButton::LeftStickClick, "LeftStickClick"},
    {EGamepadButton::RightStickClick, "RightStickClick"},
    {EGamepadButton::DPadUp, "DPadUp"},
    {EGamepadButton::DPadDown, "DPadDown"},
    {EGamepadButton::DPadLeft, "DPadLeft"},
    {EGamepadButton::DPadRight, "DPadRight"},
    {EGamepadButton::TouchpadClick, "TouchpadClick"},
    {EGamepadButton::XrGripClick, "XrGripClick"},
    {EGamepadButton::XrMenu, "XrMenu"},
};

constexpr SEnumNameEntry<EGamepadAxis> kGamepadAxisTable[] = {
    {EGamepadAxis::LeftX, "LeftX"},
    {EGamepadAxis::LeftY, "LeftY"},
    {EGamepadAxis::RightX, "RightX"},
    {EGamepadAxis::RightY, "RightY"},
    {EGamepadAxis::LeftTrigger, "LeftTrigger"},
    {EGamepadAxis::RightTrigger, "RightTrigger"},
};

constexpr SEnumNameEntry<EXrPoseSlot> kXrPoseSlotTable[] = {
    {EXrPoseSlot::HeadHmd, "HeadHmd"},
    {EXrPoseSlot::LeftHandAim, "LeftHandAim"},
    {EXrPoseSlot::LeftHandGrip, "LeftHandGrip"},
    {EXrPoseSlot::RightHandAim, "RightHandAim"},
    {EXrPoseSlot::RightHandGrip, "RightHandGrip"},
    {EXrPoseSlot::Tracker0, "Tracker0"},
    {EXrPoseSlot::Tracker1, "Tracker1"},
    {EXrPoseSlot::CustomSensor, "CustomSensor"},
};

constexpr SEnumNameEntry<EBindingSourceKind> kBindingSourceKindTable[] = {
    {EBindingSourceKind::None, "None"},
    {EBindingSourceKind::Key, "Key"},
    {EBindingSourceKind::KeyComposite1D, "KeyComposite1D"},
    {EBindingSourceKind::KeyComposite2D, "KeyComposite2D"},
    {EBindingSourceKind::MouseButton, "MouseButton"},
    {EBindingSourceKind::MouseDelta2D, "MouseDelta2D"},
    {EBindingSourceKind::MouseWheel1D, "MouseWheel1D"},
    {EBindingSourceKind::GamepadButton, "GamepadButton"},
    {EBindingSourceKind::GamepadAxis1D, "GamepadAxis1D"},
    {EBindingSourceKind::GamepadStick2D, "GamepadStick2D"},
    {EBindingSourceKind::TouchTap, "TouchTap"},
    {EBindingSourceKind::TouchDrag2D, "TouchDrag2D"},
    {EBindingSourceKind::XrPose6DoF, "XrPose6DoF"},
};

template <typename TEnum, size_t uN>
[[nodiscard]] std::string_view LookupEnumName(
    const SEnumNameEntry<TEnum> (&_raTable)[uN],
    TEnum _eValue,
    std::string_view _svFallback) noexcept
{
  for (size_t uIdx = 0u; uIdx < uN; ++uIdx)
  {
    if (_raTable[uIdx].m_eValue == _eValue)
    {
      return _raTable[uIdx].m_svName;
    }
  }
  return _svFallback;
}

template <typename TEnum, size_t uN>
[[nodiscard]] bool ParseEnumName(
    const SEnumNameEntry<TEnum> (&_raTable)[uN],
    std::string_view _svText,
    TEnum& _reOutValue) noexcept
{
  for (size_t uIdx = 0u; uIdx < uN; ++uIdx)
  {
    if (_raTable[uIdx].m_svName == _svText)
    {
      _reOutValue = _raTable[uIdx].m_eValue;
      return true;
    }
  }
  return false;
}

[[nodiscard]] float ApplyDeadzone1D(float _fRaw, float _fDeadzoneMin, float _fDeadzoneMax) noexcept
{
  const float fMin = std::clamp(_fDeadzoneMin, 0.0f, 0.9999f);
  const float fMax = std::clamp(_fDeadzoneMax, fMin + 1e-4f, 1.0f);
  if (fMin <= 0.0f && fMax >= 1.0f)
  {
    return _fRaw;
  }

  const float fAbs = std::fabs(_fRaw);
  if (fAbs <= fMin)
  {
    return 0.0f;
  }

  const float fSpan = fMax - fMin;
  const float fScaled = std::clamp((fAbs - fMin) / fSpan, 0.0f, 1.0f);
  return (_fRaw < 0.0f) ? -fScaled : fScaled;
}

[[nodiscard]] constexpr bool IsValidKey(EKeyCode _eKey) noexcept
{
  return _eKey != EKeyCode::Unknown &&
         static_cast<size_t>(_eKey) < static_cast<size_t>(EKeyCode::Count);
}

[[nodiscard]] constexpr bool IsValidMouseButton(EMouseButton _eButton) noexcept
{
  return static_cast<size_t>(_eButton) < static_cast<size_t>(EMouseButton::Count);
}

[[nodiscard]] constexpr bool IsValidGamepadButton(EGamepadButton _eButton) noexcept
{
  return static_cast<size_t>(_eButton) < static_cast<size_t>(EGamepadButton::Count);
}

[[nodiscard]] constexpr bool IsValidGamepadAxis(EGamepadAxis _eAxis) noexcept
{
  return static_cast<size_t>(_eAxis) < static_cast<size_t>(EGamepadAxis::Count);
}

[[nodiscard]] constexpr bool IsValidPoseSlot(EXrPoseSlot _eSlot) noexcept
{
  return static_cast<size_t>(_eSlot) < static_cast<size_t>(EXrPoseSlot::Count);
}

[[nodiscard]] constexpr uint8_t ToTriggerMask(EActionTriggerFlags _eFlag) noexcept
{
  return static_cast<uint8_t>(_eFlag);
}

[[nodiscard]] EKeyCode MapRenderKey(render::Key _eKey) noexcept
{
  switch (_eKey)
  {
    case render::Key::Escape:
      return EKeyCode::Escape;
    case render::Key::Left:
      return EKeyCode::Left;
    case render::Key::Right:
      return EKeyCode::Right;
    case render::Key::Backspace:
      return EKeyCode::Backspace;
    case render::Key::Delete:
      return EKeyCode::Delete;
    case render::Key::LeftControl:
      return EKeyCode::LeftCtrl;
    case render::Key::RightControl:
      return EKeyCode::RightCtrl;
    case render::Key::V:
      return EKeyCode::V;
    case render::Key::R:
      return EKeyCode::R;
    case render::Key::P:
      return EKeyCode::P;
    case render::Key::Count:
      break;
  }
  return EKeyCode::Unknown;
}

} // namespace

std::string_view KeyCodeToString(EKeyCode _eKey) noexcept
{
  return LookupEnumName(kKeyCodeTable, _eKey, "Unknown");
}

bool TryParseKeyCode(std::string_view _svText, EKeyCode& _reOutKey) noexcept
{
  return ParseEnumName(kKeyCodeTable, _svText, _reOutKey);
}

std::string_view MouseButtonToString(EMouseButton _eButton) noexcept
{
  return LookupEnumName(kMouseButtonTable, _eButton, "Left");
}

bool TryParseMouseButton(std::string_view _svText, EMouseButton& _reOutButton) noexcept
{
  return ParseEnumName(kMouseButtonTable, _svText, _reOutButton);
}

std::string_view GamepadButtonToString(EGamepadButton _eButton) noexcept
{
  return LookupEnumName(kGamepadButtonTable, _eButton, "South");
}

bool TryParseGamepadButton(std::string_view _svText, EGamepadButton& _reOutButton) noexcept
{
  return ParseEnumName(kGamepadButtonTable, _svText, _reOutButton);
}

std::string_view GamepadAxisToString(EGamepadAxis _eAxis) noexcept
{
  return LookupEnumName(kGamepadAxisTable, _eAxis, "LeftX");
}

bool TryParseGamepadAxis(std::string_view _svText, EGamepadAxis& _reOutAxis) noexcept
{
  return ParseEnumName(kGamepadAxisTable, _svText, _reOutAxis);
}

std::string_view XrPoseSlotToString(EXrPoseSlot _eSlot) noexcept
{
  return LookupEnumName(kXrPoseSlotTable, _eSlot, "HeadHmd");
}

bool TryParseXrPoseSlot(std::string_view _svText, EXrPoseSlot& _reOutSlot) noexcept
{
  return ParseEnumName(kXrPoseSlotTable, _svText, _reOutSlot);
}

std::string_view BindingSourceKindToString(EBindingSourceKind _eKind) noexcept
{
  return LookupEnumName(kBindingSourceKindTable, _eKind, "None");
}

bool TryParseBindingSourceKind(std::string_view _svText, EBindingSourceKind& _reOutKind) noexcept
{
  return ParseEnumName(kBindingSourceKindTable, _svText, _reOutKind);
}

float ApplyAxisProcessor1D(float _fRaw, const SAxisProcessorDesc& _roProcessor) noexcept
{
  float fValue = ApplyDeadzone1D(_fRaw, _roProcessor.m_fDeadzoneMin, _roProcessor.m_fDeadzoneMax);
  if (_roProcessor.m_bInvertX)
  {
    fValue = -fValue;
  }
  return fValue * _roProcessor.m_fSensitivityX;
}

core::math::Vec2 ApplyAxisProcessor2D(
    const core::math::Vec2& _rv2Raw,
    const SAxisProcessorDesc& _roProcessor) noexcept
{
  const float fMin = std::clamp(_roProcessor.m_fDeadzoneMin, 0.0f, 0.9999f);
  const float fMax = std::clamp(_roProcessor.m_fDeadzoneMax, fMin + 1e-4f, 1.0f);

  float fX = _rv2Raw.m_fX;
  float fY = _rv2Raw.m_fY;

  if (fMin > 0.0f || fMax < 1.0f)
  {
    if (_roProcessor.m_eDeadzoneMode == EDeadzoneMode::RadialScaled)
    {
      const float fLenSq = fX * fX + fY * fY;
      const float fLen = std::sqrt(fLenSq);
      if (fLen <= fMin || fLen <= 1e-6f)
      {
        return core::math::Vec2::Zero();
      }
      const float fSpan = fMax - fMin;
      const float fScaledLen = std::clamp((fLen - fMin) / fSpan, 0.0f, 1.0f);
      const float fScale = fScaledLen / fLen;
      fX *= fScale;
      fY *= fScale;
    }
    else
    {
      fX = ApplyDeadzone1D(fX, fMin, fMax);
      fY = ApplyDeadzone1D(fY, fMin, fMax);
    }
  }

  if (_roProcessor.m_bInvertX)
  {
    fX = -fX;
  }
  if (_roProcessor.m_bInvertY)
  {
    fY = -fY;
  }

  return core::math::Vec2(fX * _roProcessor.m_fSensitivityX, fY * _roProcessor.m_fSensitivityY);
}

bool CInputSystem::Initialize(const SInputSystemConfig& _roConfig)
{
  Shutdown();

  m_oConfig = _roConfig;

  m_vctEventQueue.reserve(m_oConfig.m_uEventQueueCapacity);
  m_vctVirtualSamples.reserve(m_oConfig.m_uVirtualSampleCapacity);
  m_vctActionDescs.reserve(m_oConfig.m_uExpectedActionCount);
  m_vctActionStates.reserve(m_oConfig.m_uExpectedActionCount);
  m_vctPrevActionStates.reserve(m_oConfig.m_uExpectedActionCount);
  m_dctActionIndex.reserve(m_oConfig.m_uExpectedActionCount);

  m_vctContextDescs.reserve(m_oConfig.m_uExpectedContextCount);
  m_vctContexts.reserve(m_oConfig.m_uExpectedContextCount);
  m_dctContextIndex.reserve(m_oConfig.m_uExpectedContextCount);
  m_vctActiveContextStack.reserve(m_oConfig.m_uExpectedContextCount);
  m_vctSortedActiveContextsScratch.reserve(m_oConfig.m_uExpectedContextCount);
  m_vctTypedCodepoints.reserve(32u);

  m_bHasFocus = true;
  m_bFocusLostPendingCancel = false;
  m_bInitialized = true;

  if (m_oConfig.m_bRegisterDefaultActionsAndContexts)
  {
    RegisterDefaultActionsAndContexts();
  }

  return true;
}

void CInputSystem::Shutdown() noexcept
{
  m_vctActionDescs.clear();
  m_dctActionIndex.clear();
  m_vctActionStates.clear();
  m_vctPrevActionStates.clear();

  m_vctContextDescs.clear();
  m_vctContexts.clear();
  m_dctContextIndex.clear();
  m_dctFactoryBindings.clear();
  m_vctActiveContextStack.clear();
  m_vctSortedActiveContextsScratch.clear();

  m_vctEventQueue.clear();
  m_vctVirtualSamples.clear();
  m_vctPoseProviders.clear();
  m_vctTypedCodepoints.clear();

  ResetAllPhysicalStates();
  m_aoGamepads = {};
  m_bHasMousePosition = false;
  m_v2MousePosition = core::math::Vec2::Zero();
  m_eLastActiveDevice = EInputDeviceType::None;
  m_bHasFocus = true;
  m_bFocusLostPendingCancel = false;
  m_bInitialized = false;
}

void CInputSystem::RegisterDefaultActionsAndContexts()
{
  (void)RegisterContext(kContextNameEditor, 100, false);
  (void)RegisterContext(kContextNameGameplay, 0, false);
  (void)RegisterContext(kContextNameMenu, 200, true);
  (void)RegisterContext(kContextNamePaused, 300, true);

  (void)RegisterAction(kActionNameMove, EActionValueType::Axis2D);
  (void)RegisterAction(kActionNameLook, EActionValueType::Axis2D);
  (void)RegisterAction(kActionNameFire, EActionValueType::Digital);
  (void)RegisterAction(kActionNameJump, EActionValueType::Digital);
  (void)RegisterAction(kActionNameInteract, EActionValueType::Digital);
  (void)RegisterAction(kActionNamePause, EActionValueType::Digital);
  (void)RegisterAction(kActionNameUiNavigate, EActionValueType::Axis2D);
  (void)RegisterAction(kActionNameUiConfirm, EActionValueType::Digital);
  (void)RegisterAction(kActionNameUiCancel, EActionValueType::Digital);
  (void)RegisterAction(kActionNameLeftHandPose, EActionValueType::Pose6DoF);
  (void)RegisterAction(kActionNameRightHandPose, EActionValueType::Pose6DoF);

  ClearAllBindings();

  // Gameplay factory defaults.
  (void)AddBinding(
      kContextGameplay,
      SActionBinding::MakeKeyComposite2D(kActionMove, EKeyCode::W, EKeyCode::S, EKeyCode::A, EKeyCode::D));
  (void)AddBinding(
      kContextGameplay,
      SActionBinding::MakeKeyComposite2D(kActionMove, EKeyCode::Up, EKeyCode::Down, EKeyCode::Left, EKeyCode::Right));
  (void)AddBinding(
      kContextGameplay,
      SActionBinding::MakeGamepadStick2D(kActionMove, EGamepadAxis::LeftX, EGamepadAxis::LeftY, 0.15f, 0xFFu));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeMouseDelta2D(kActionLook, 1.0f, 1.0f, false));
  (void)AddBinding(
      kContextGameplay,
      SActionBinding::MakeGamepadStick2D(kActionLook, EGamepadAxis::RightX, EGamepadAxis::RightY, 0.15f, 0xFFu));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeMouseButton(kActionFire, EMouseButton::Left));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeGamepadButton(kActionFire, EGamepadButton::RightTriggerDigital));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeKey(kActionJump, EKeyCode::Space));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeGamepadButton(kActionJump, EGamepadButton::South));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeKey(kActionInteract, EKeyCode::E));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeGamepadButton(kActionInteract, EGamepadButton::West));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeKey(kActionPause, EKeyCode::Escape));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeGamepadButton(kActionPause, EGamepadButton::StartOptions));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeXrPose6DoF(kActionLeftHandPose, EXrPoseSlot::LeftHandAim));
  (void)AddBinding(kContextGameplay, SActionBinding::MakeXrPose6DoF(kActionRightHandPose, EXrPoseSlot::RightHandAim));

  // Menu factory defaults.
  (void)AddBinding(
      kContextMenu,
      SActionBinding::MakeKeyComposite2D(kActionUiNavigate, EKeyCode::Up, EKeyCode::Down, EKeyCode::Left, EKeyCode::Right));
  (void)AddBinding(
      kContextMenu,
      SActionBinding::MakeKeyComposite2D(kActionUiNavigate, EKeyCode::W, EKeyCode::S, EKeyCode::A, EKeyCode::D));
  (void)AddBinding(
      kContextMenu,
      SActionBinding::MakeGamepadStick2D(kActionUiNavigate, EGamepadAxis::LeftX, EGamepadAxis::LeftY, 0.25f, 0xFFu));
  (void)AddBinding(kContextMenu, SActionBinding::MakeKey(kActionUiConfirm, EKeyCode::Enter));
  (void)AddBinding(kContextMenu, SActionBinding::MakeKey(kActionUiConfirm, EKeyCode::Space));
  (void)AddBinding(kContextMenu, SActionBinding::MakeGamepadButton(kActionUiConfirm, EGamepadButton::South));
  (void)AddBinding(kContextMenu, SActionBinding::MakeKey(kActionUiCancel, EKeyCode::Escape));
  (void)AddBinding(kContextMenu, SActionBinding::MakeGamepadButton(kActionUiCancel, EGamepadButton::East));

  // Paused factory defaults.
  (void)AddBinding(kContextPaused, SActionBinding::MakeKey(kActionPause, EKeyCode::Escape));
  (void)AddBinding(kContextPaused, SActionBinding::MakeGamepadButton(kActionPause, EGamepadButton::StartOptions));
  (void)AddBinding(
      kContextPaused,
      SActionBinding::MakeKeyComposite2D(kActionUiNavigate, EKeyCode::Up, EKeyCode::Down, EKeyCode::Left, EKeyCode::Right));
  (void)AddBinding(
      kContextPaused,
      SActionBinding::MakeGamepadStick2D(kActionUiNavigate, EGamepadAxis::LeftX, EGamepadAxis::LeftY, 0.25f, 0xFFu));
  (void)AddBinding(kContextPaused, SActionBinding::MakeKey(kActionUiConfirm, EKeyCode::Enter));
  (void)AddBinding(kContextPaused, SActionBinding::MakeGamepadButton(kActionUiConfirm, EGamepadButton::South));
  (void)AddBinding(kContextPaused, SActionBinding::MakeKey(kActionUiCancel, EKeyCode::Escape));
  (void)AddBinding(kContextPaused, SActionBinding::MakeGamepadButton(kActionUiCancel, EGamepadButton::East));

  // Editor factory defaults.
  (void)AddBinding(
      kContextEditor,
      SActionBinding::MakeKeyComposite2D(kActionMove, EKeyCode::W, EKeyCode::S, EKeyCode::A, EKeyCode::D));
  (void)AddBinding(kContextEditor, SActionBinding::MakeMouseDelta2D(kActionLook, 1.0f, 1.0f, false));

  CaptureCurrentBindingsAsFactoryDefault();
}

void CInputSystem::ApplyFactoryDefaultBindings()
{
  for (SContextRuntime& oCtx : m_vctContexts)
  {
    const auto itFactory = m_dctFactoryBindings.find(oCtx.m_oDesc.m_uContextId);
    if (itFactory != m_dctFactoryBindings.end())
    {
      oCtx.m_vctBindings = itFactory->second;
    }
    else
    {
      oCtx.m_vctBindings.clear();
    }
  }
}

bool CInputSystem::RegisterAction(std::string_view _svName, EActionValueType _eValueType)
{
  SActionDesc oDesc{};
  oDesc.m_sName.assign(_svName.data(), _svName.size());
  oDesc.m_uActionId = HashActionName(_svName);
  oDesc.m_eValueType = _eValueType;
  return RegisterAction(oDesc);
}

bool CInputSystem::RegisterAction(const SActionDesc& _roDesc)
{
  SActionDesc oDesc = _roDesc;
  if (oDesc.m_uActionId == kInvalidActionId)
  {
    oDesc.m_uActionId = HashActionName(oDesc.m_sName);
  }
  if (oDesc.m_uActionId == kInvalidActionId)
  {
    return false;
  }

  const auto itFound = m_dctActionIndex.find(oDesc.m_uActionId);
  if (itFound != m_dctActionIndex.end())
  {
    const uint32_t uIdx = itFound->second;
    m_vctActionDescs[uIdx] = std::move(oDesc);
    m_vctActionStates[uIdx].m_eValueType = m_vctActionDescs[uIdx].m_eValueType;
    m_vctPrevActionStates[uIdx].m_eValueType = m_vctActionDescs[uIdx].m_eValueType;
    return true;
  }

  const uint32_t uNewIndex = static_cast<uint32_t>(m_vctActionDescs.size());
  m_dctActionIndex.emplace(oDesc.m_uActionId, uNewIndex);

  SActionState oInitState{};
  oInitState.m_eValueType = oDesc.m_eValueType;
  m_vctActionDescs.push_back(std::move(oDesc));
  m_vctActionStates.push_back(oInitState);
  m_vctPrevActionStates.push_back(oInitState);
  return true;
}

const SActionDesc* CInputSystem::FindActionDesc(ActionId _uActionId) const noexcept
{
  const auto itFound = m_dctActionIndex.find(_uActionId);
  if (itFound == m_dctActionIndex.end())
  {
    return nullptr;
  }
  return &m_vctActionDescs[itFound->second];
}

const SActionDesc* CInputSystem::FindActionDesc(std::string_view _svName) const noexcept
{
  return FindActionDesc(HashActionName(_svName));
}

bool CInputSystem::RegisterContext(
    std::string_view _svName,
    int32_t _iPriority,
    bool _bBlocksLowerContexts)
{
  SInputContextDesc oDesc{};
  oDesc.m_sName.assign(_svName.data(), _svName.size());
  oDesc.m_uContextId = HashContextName(_svName);
  oDesc.m_iPriority = _iPriority;
  oDesc.m_bBlocksLowerContexts = _bBlocksLowerContexts;
  return RegisterContext(oDesc);
}

bool CInputSystem::RegisterContext(const SInputContextDesc& _roDesc)
{
  SInputContextDesc oDesc = _roDesc;
  if (oDesc.m_uContextId == kInvalidContextId)
  {
    oDesc.m_uContextId = HashContextName(oDesc.m_sName);
  }
  if (oDesc.m_uContextId == kInvalidContextId)
  {
    return false;
  }

  const auto itFound = m_dctContextIndex.find(oDesc.m_uContextId);
  if (itFound != m_dctContextIndex.end())
  {
    const uint32_t uIdx = itFound->second;
    m_vctContextDescs[uIdx] = oDesc;
    m_vctContexts[uIdx].m_oDesc = std::move(oDesc);
    return true;
  }

  const uint32_t uNewIndex = static_cast<uint32_t>(m_vctContexts.size());
  m_dctContextIndex.emplace(oDesc.m_uContextId, uNewIndex);
  m_vctContextDescs.push_back(oDesc);

  SContextRuntime oRuntime{};
  oRuntime.m_oDesc = std::move(oDesc);
  m_vctContexts.push_back(std::move(oRuntime));
  return true;
}

const SInputContextDesc* CInputSystem::FindContextDesc(ContextId _uContextId) const noexcept
{
  const auto itFound = m_dctContextIndex.find(_uContextId);
  if (itFound == m_dctContextIndex.end())
  {
    return nullptr;
  }
  return &m_vctContextDescs[itFound->second];
}

bool CInputSystem::PushContext(ContextId _uContextId) noexcept
{
  if (m_dctContextIndex.find(_uContextId) == m_dctContextIndex.end())
  {
    return false;
  }

  const auto itExisting = std::find(
      m_vctActiveContextStack.begin(),
      m_vctActiveContextStack.end(),
      _uContextId);
  if (itExisting != m_vctActiveContextStack.end())
  {
    m_vctActiveContextStack.erase(itExisting);
  }

  m_vctActiveContextStack.push_back(_uContextId);
  return true;
}

bool CInputSystem::PushContext(std::string_view _svContextName) noexcept
{
  return PushContext(HashContextName(_svContextName));
}

bool CInputSystem::PopContext(ContextId _uContextId) noexcept
{
  const auto itExisting = std::find(
      m_vctActiveContextStack.begin(),
      m_vctActiveContextStack.end(),
      _uContextId);
  if (itExisting == m_vctActiveContextStack.end())
  {
    return false;
  }

  m_vctActiveContextStack.erase(itExisting);
  return true;
}

bool CInputSystem::PopContext(std::string_view _svContextName) noexcept
{
  return PopContext(HashContextName(_svContextName));
}

ContextId CInputSystem::PopTopContext() noexcept
{
  if (m_vctActiveContextStack.empty())
  {
    return kInvalidContextId;
  }
  const ContextId uTop = m_vctActiveContextStack.back();
  m_vctActiveContextStack.pop_back();
  return uTop;
}

void CInputSystem::ClearContextStack() noexcept
{
  m_vctActiveContextStack.clear();
}

bool CInputSystem::IsContextActive(ContextId _uContextId) const noexcept
{
  return std::find(
             m_vctActiveContextStack.begin(),
             m_vctActiveContextStack.end(),
             _uContextId) != m_vctActiveContextStack.end();
}

ContextId CInputSystem::GetTopContext() const noexcept
{
  if (m_vctActiveContextStack.empty())
  {
    return kInvalidContextId;
  }
  return m_vctActiveContextStack.back();
}

bool CInputSystem::AddBinding(ContextId _uContextId, const SActionBinding& _roBinding)
{
  if (_roBinding.m_uActionId == kInvalidActionId || _roBinding.m_eSourceKind == EBindingSourceKind::None)
  {
    return false;
  }

  const auto itCtx = m_dctContextIndex.find(_uContextId);
  if (itCtx == m_dctContextIndex.end())
  {
    return false;
  }

  m_vctContexts[itCtx->second].m_vctBindings.push_back(_roBinding);
  return true;
}

bool CInputSystem::ReplaceActionBindings(
    ContextId _uContextId,
    ActionId _uActionId,
    const SActionBinding* _pBindings,
    uint32_t _uBindingCount)
{
  if (_uActionId == kInvalidActionId)
  {
    return false;
  }

  const auto itCtx = m_dctContextIndex.find(_uContextId);
  if (itCtx == m_dctContextIndex.end())
  {
    return false;
  }

  ClearActionBindings(_uContextId, _uActionId);

  if (_pBindings != nullptr && _uBindingCount > 0u)
  {
    std::vector<SActionBinding>& vctBindings = m_vctContexts[itCtx->second].m_vctBindings;
    for (uint32_t uIdx = 0u; uIdx < _uBindingCount; ++uIdx)
    {
      SActionBinding oBind = _pBindings[uIdx];
      oBind.m_uActionId = _uActionId;
      if (oBind.m_eSourceKind != EBindingSourceKind::None)
      {
        vctBindings.push_back(oBind);
      }
    }
  }
  return true;
}

void CInputSystem::ClearActionBindings(ContextId _uContextId, ActionId _uActionId) noexcept
{
  const auto itCtx = m_dctContextIndex.find(_uContextId);
  if (itCtx == m_dctContextIndex.end())
  {
    return;
  }

  std::vector<SActionBinding>& vctBindings = m_vctContexts[itCtx->second].m_vctBindings;
  vctBindings.erase(
      std::remove_if(
          vctBindings.begin(),
          vctBindings.end(),
          [_uActionId](const SActionBinding& _roBind) noexcept
          {
            return _roBind.m_uActionId == _uActionId;
          }),
      vctBindings.end());
}

void CInputSystem::ClearContextBindings(ContextId _uContextId) noexcept
{
  const auto itCtx = m_dctContextIndex.find(_uContextId);
  if (itCtx == m_dctContextIndex.end())
  {
    return;
  }
  m_vctContexts[itCtx->second].m_vctBindings.clear();
}

void CInputSystem::ClearAllBindings() noexcept
{
  for (SContextRuntime& oCtx : m_vctContexts)
  {
    oCtx.m_vctBindings.clear();
  }
}

const std::vector<SActionBinding>* CInputSystem::GetContextBindings(ContextId _uContextId) const noexcept
{
  const auto itCtx = m_dctContextIndex.find(_uContextId);
  if (itCtx == m_dctContextIndex.end())
  {
    return nullptr;
  }
  return &m_vctContexts[itCtx->second].m_vctBindings;
}

void CInputSystem::CaptureCurrentBindingsAsFactoryDefault()
{
  m_dctFactoryBindings.clear();
  for (const SContextRuntime& oCtx : m_vctContexts)
  {
    m_dctFactoryBindings[oCtx.m_oDesc.m_uContextId] = oCtx.m_vctBindings;
  }
}

bool CInputSystem::RegisterPoseProvider(ISixDofPoseProvider* _pProvider)
{
  if (_pProvider == nullptr)
  {
    return false;
  }
  if (std::find(m_vctPoseProviders.begin(), m_vctPoseProviders.end(), _pProvider) != m_vctPoseProviders.end())
  {
    return false;
  }
  m_vctPoseProviders.push_back(_pProvider);
  return true;
}

bool CInputSystem::UnregisterPoseProvider(ISixDofPoseProvider* _pProvider) noexcept
{
  const auto itFound = std::find(m_vctPoseProviders.begin(), m_vctPoseProviders.end(), _pProvider);
  if (itFound == m_vctPoseProviders.end())
  {
    return false;
  }
  m_vctPoseProviders.erase(itFound);
  return true;
}

void CInputSystem::ClearPoseProviders() noexcept
{
  m_vctPoseProviders.clear();
}

void CInputSystem::PushEvent(const SInputEvent& _roEvent) noexcept
{
  if (m_vctEventQueue.size() < m_vctEventQueue.capacity())
  {
    m_vctEventQueue.push_back(_roEvent);
  }
}

void CInputSystem::PushEvents(const SInputEvent* _pEvents, uint32_t _uCount) noexcept
{
  if (_pEvents == nullptr || _uCount == 0u)
  {
    return;
  }
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    PushEvent(_pEvents[uIdx]);
  }
}

void CInputSystem::PollFromRenderDevice(
    const render::IRenderDevice& _roDevice,
    bool _bAllowMouse,
    bool _bAllowKeyboard) noexcept
{
  const render::Vec2 v2MousePos = _roDevice.GetMousePosition();
  if (_bAllowMouse &&
      (!m_bHasMousePosition || v2MousePos.x != m_v2MousePosition.m_fX || v2MousePos.y != m_v2MousePosition.m_fY))
  {
    PushEvent(SInputEvent::MakeMouseMove(v2MousePos.x, v2MousePos.y));
  }

  constexpr render::MouseButton kRenderMouseButtons[] = {
      render::MouseButton::Left,
      render::MouseButton::Right,
      render::MouseButton::Middle};
  constexpr EMouseButton kEngineMouseButtons[] = {
      EMouseButton::Left,
      EMouseButton::Right,
      EMouseButton::Middle};

  for (size_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    const bool bDown = _roDevice.IsMouseButtonDown(kRenderMouseButtons[uIdx]);
    const bool bCurrent = m_abMouseDown[static_cast<size_t>(kEngineMouseButtons[uIdx])];
    if (_bAllowMouse ? (bDown != bCurrent) : (!bDown && bCurrent))
    {
      PushEvent(SInputEvent::MakeMouseButton(kEngineMouseButtons[uIdx], bDown, v2MousePos.x, v2MousePos.y));
    }
  }

  for (uint8_t uKeyIdx = 0u; uKeyIdx < static_cast<uint8_t>(render::Key::Count); ++uKeyIdx)
  {
    const render::Key eRenderKey = static_cast<render::Key>(uKeyIdx);
    const EKeyCode eEngineKey = MapRenderKey(eRenderKey);
    if (!IsValidKey(eEngineKey))
    {
      continue;
    }
    const bool bDown = _roDevice.IsKeyDown(eRenderKey);
    const bool bCurrent = m_abKeysDown[static_cast<size_t>(eEngineKey)];
    if (_bAllowKeyboard ? (bDown != bCurrent) : (!bDown && bCurrent))
    {
      PushEvent(SInputEvent::MakeKey(eEngineKey, bDown));
    }
  }

  const size_t uTouchCount = _roDevice.GetTouchCount();
  for (size_t uIdx = 0u; uIdx < uTouchCount; ++uIdx)
  {
    const render::TouchPoint oTouch = _roDevice.GetTouch(uIdx);
    if (oTouch.id < 0)
    {
      continue;
    }
    ETouchPhase ePhase = ETouchPhase::Stationary;
    if (oTouch.released)
    {
      ePhase = ETouchPhase::Ended;
    }
    else if (!_bAllowMouse)
    {
      continue;
    }
    else if (oTouch.pressed)
    {
      ePhase = ETouchPhase::Began;
    }
    else if (oTouch.active)
    {
      ePhase = ETouchPhase::Moved;
    }
    else
    {
      continue;
    }
    PushEvent(SInputEvent::MakeTouch(oTouch.id, ePhase, oTouch.position.x, oTouch.position.y));
  }
}

void CInputSystem::InjectVirtualDigital(
    ActionId _uActionId,
    bool _bDown,
    ContextId _uTargetContextId) noexcept
{
  if (_uActionId == kInvalidActionId || m_vctVirtualSamples.size() >= m_vctVirtualSamples.capacity())
  {
    return;
  }
  SVirtualActionSample oSample{};
  oSample.m_uActionId = _uActionId;
  oSample.m_uTargetContextId = _uTargetContextId;
  oSample.m_eValueType = EActionValueType::Digital;
  oSample.m_bDigitalDown = _bDown;
  oSample.m_fValue = _bDown ? 1.0f : 0.0f;
  m_vctVirtualSamples.push_back(oSample);
}

void CInputSystem::InjectVirtualAxis1D(
    ActionId _uActionId,
    float _fValue,
    ContextId _uTargetContextId) noexcept
{
  if (_uActionId == kInvalidActionId || m_vctVirtualSamples.size() >= m_vctVirtualSamples.capacity())
  {
    return;
  }
  SVirtualActionSample oSample{};
  oSample.m_uActionId = _uActionId;
  oSample.m_uTargetContextId = _uTargetContextId;
  oSample.m_eValueType = EActionValueType::Axis1D;
  oSample.m_fValue = _fValue;
  oSample.m_bDigitalDown = std::fabs(_fValue) > 1e-5f;
  m_vctVirtualSamples.push_back(oSample);
}

void CInputSystem::InjectVirtualAxis2D(
    ActionId _uActionId,
    const core::math::Vec2& _rv2Value,
    ContextId _uTargetContextId) noexcept
{
  if (_uActionId == kInvalidActionId || m_vctVirtualSamples.size() >= m_vctVirtualSamples.capacity())
  {
    return;
  }
  SVirtualActionSample oSample{};
  oSample.m_uActionId = _uActionId;
  oSample.m_uTargetContextId = _uTargetContextId;
  oSample.m_eValueType = EActionValueType::Axis2D;
  oSample.m_v2Axis = _rv2Value;
  oSample.m_fValue = std::sqrt(_rv2Value.m_fX * _rv2Value.m_fX + _rv2Value.m_fY * _rv2Value.m_fY);
  oSample.m_bDigitalDown = oSample.m_fValue > 1e-5f;
  m_vctVirtualSamples.push_back(oSample);
}

void CInputSystem::InjectVirtualPose6DoF(
    ActionId _uActionId,
    const SInputPose6DoF& _roPose,
    ContextId _uTargetContextId) noexcept
{
  if (_uActionId == kInvalidActionId || m_vctVirtualSamples.size() >= m_vctVirtualSamples.capacity())
  {
    return;
  }
  SVirtualActionSample oSample{};
  oSample.m_uActionId = _uActionId;
  oSample.m_uTargetContextId = _uTargetContextId;
  oSample.m_eValueType = EActionValueType::Pose6DoF;
  oSample.m_oPose = _roPose;
  oSample.m_bDigitalDown = _roPose.IsOrientationValid() || _roPose.IsPositionValid();
  m_vctVirtualSamples.push_back(oSample);
}

void CInputSystem::OnFocusChanged(bool _bHasFocus) noexcept
{
  if (m_bHasFocus == _bHasFocus)
  {
    return;
  }

  m_bHasFocus = _bHasFocus;
  if (!m_bHasFocus)
  {
    ResetAllPhysicalStates();
    m_vctVirtualSamples.clear();
    m_bFocusLostPendingCancel = true;

    for (ISixDofPoseProvider* pProvider : m_vctPoseProviders)
    {
      if (pProvider != nullptr)
      {
        pProvider->OnFocusLost();
      }
    }

    for (size_t uIdx = 0u; uIdx < m_vctActionStates.size(); ++uIdx)
    {
      SActionState& oState = m_vctActionStates[uIdx];
      if (oState.m_bActive)
      {
        oState.m_bActive = false;
        oState.m_bPressedThisFrame = false;
        oState.m_bReleasedThisFrame = true;
        oState.m_bCanceledThisFrame = true;
        oState.m_uTriggerFlags = ToTriggerMask(EActionTriggerFlags::Canceled);
        oState.m_fValue = 0.0f;
        oState.m_v2Axis = core::math::Vec2::Zero();
        oState.m_oPose = {};
      }
    }
  }
}

void CInputSystem::ResetAllPhysicalStates() noexcept
{
  m_abKeysDown.fill(false);
  m_abKeysPrev.fill(false);
  m_abMouseDown.fill(false);
  m_abMousePrev.fill(false);
  m_v2MouseDelta = core::math::Vec2::Zero();
  m_v2MouseWheelDelta = core::math::Vec2::Zero();

  for (SGamepadState& oPad : m_aoGamepads)
  {
    oPad.m_abButtonsDown.fill(false);
    oPad.m_abButtonsPrev.fill(false);
    oPad.m_afAxes.fill(0.0f);
  }

  for (STouchContactState& oTouch : m_aoTouches)
  {
    oTouch = {};
  }

  for (SInputPose6DoF& oPose : m_aoPoses)
  {
    oPose = {};
  }

  m_vctTypedCodepoints.clear();
}

void CInputSystem::Update(float /*_fDeltaSeconds*/) noexcept
{
  if (!m_bInitialized)
  {
    return;
  }

  // Snapshot previous frame physical & logical states.
  m_abKeysPrev = m_abKeysDown;
  m_abMousePrev = m_abMouseDown;
  for (SGamepadState& oPad : m_aoGamepads)
  {
    oPad.m_abButtonsPrev = oPad.m_abButtonsDown;
  }

  // If OnFocusChanged(false) already canceled active states directly before Update(),
  // keep those Canceled/Released flags visible for this frame without double-canceling.
  const bool bPreCanceledBeforeUpdate = m_bFocusLostPendingCancel;
  if (!bPreCanceledBeforeUpdate)
  {
    m_vctPrevActionStates = m_vctActionStates;
  }

  // Clear per-frame transient physical deltas.
  m_v2MouseDelta = core::math::Vec2::Zero();
  m_v2MouseWheelDelta = core::math::Vec2::Zero();
  m_vctTypedCodepoints.clear();

  for (STouchContactState& oTouch : m_aoTouches)
  {
    oTouch.m_v2Delta = core::math::Vec2::Zero();
    oTouch.m_bPressedThisFrame = false;
    oTouch.m_bReleasedThisFrame = false;
    if (oTouch.m_ePhase == ETouchPhase::Ended || oTouch.m_ePhase == ETouchPhase::Cancelled)
    {
      oTouch.m_bActive = false;
      oTouch.m_iTouchId = -1;
    }
    else if (oTouch.m_bActive)
    {
      oTouch.m_ePhase = ETouchPhase::Stationary;
    }
  }

  ProcessQueuedEvents();

  if (m_bHasFocus)
  {
    PollPoseProviders();
  }

  if (bPreCanceledBeforeUpdate && !m_bHasFocus)
  {
    // States were already canceled by direct OnFocusChanged(false) before this Update().
    // Keep them canceled for this tick and clear the pending flag for subsequent ticks.
    m_vctPrevActionStates = m_vctActionStates;
    m_bFocusLostPendingCancel = false;
    m_vctVirtualSamples.clear();
    return;
  }

  EvaluateContexts();

  m_bFocusLostPendingCancel = false;
  m_vctVirtualSamples.clear();
}

void CInputSystem::ProcessQueuedEvents() noexcept
{
  for (const SInputEvent& oEvent : m_vctEventQueue)
  {
    if (oEvent.m_eKind == EInputEventKind::FocusChanged)
    {
      OnFocusChanged(oEvent.m_bPressed);
      continue;
    }

    if (!m_bHasFocus && oEvent.m_eKind != EInputEventKind::GamepadConnection)
    {
      continue;
    }

    switch (oEvent.m_eKind)
    {
      case EInputEventKind::None:
      case EInputEventKind::FocusChanged:
        break;

      case EInputEventKind::Key:
        if (IsValidKey(oEvent.m_eKey))
        {
          m_abKeysDown[static_cast<size_t>(oEvent.m_eKey)] = oEvent.m_bPressed;
          if (oEvent.m_bPressed)
          {
            m_eLastActiveDevice = EInputDeviceType::Keyboard;
          }
        }
        break;

      case EInputEventKind::MouseButton:
      {
        const EMouseButton eBtn = static_cast<EMouseButton>(oEvent.m_uSubCode);
        if (IsValidMouseButton(eBtn))
        {
          m_abMouseDown[static_cast<size_t>(eBtn)] = oEvent.m_bPressed;
          if (oEvent.m_bPressed)
          {
            m_eLastActiveDevice = EInputDeviceType::Mouse;
          }
        }
        break;
      }

      case EInputEventKind::MouseMove:
      {
        const core::math::Vec2 v2NewPos(oEvent.m_fX, oEvent.m_fY);
        if (m_bHasMousePosition)
        {
          m_v2MouseDelta.m_fX += v2NewPos.m_fX - m_v2MousePosition.m_fX;
          m_v2MouseDelta.m_fY += v2NewPos.m_fY - m_v2MousePosition.m_fY;
        }
        m_v2MousePosition = v2NewPos;
        m_bHasMousePosition = true;
        m_eLastActiveDevice = EInputDeviceType::Mouse;
        break;
      }

      case EInputEventKind::MouseWheel:
        m_v2MouseWheelDelta.m_fX += oEvent.m_fX;
        m_v2MouseWheelDelta.m_fY += oEvent.m_fY;
        m_eLastActiveDevice = EInputDeviceType::Mouse;
        break;

      case EInputEventKind::GamepadConnection:
        if (oEvent.m_uDeviceIndex < kMaxGamepads)
        {
          SGamepadState& oPad = m_aoGamepads[oEvent.m_uDeviceIndex];
          oPad.m_bConnected = oEvent.m_bPressed;
          if (!oPad.m_bConnected)
          {
            oPad.m_abButtonsDown.fill(false);
            oPad.m_afAxes.fill(0.0f);
          }
        }
        break;

      case EInputEventKind::GamepadButton:
        if (oEvent.m_uDeviceIndex < kMaxGamepads)
        {
          const EGamepadButton eBtn = static_cast<EGamepadButton>(oEvent.m_uSubCode);
          if (IsValidGamepadButton(eBtn))
          {
            SGamepadState& oPad = m_aoGamepads[oEvent.m_uDeviceIndex];
            oPad.m_bConnected = true;
            oPad.m_abButtonsDown[static_cast<size_t>(eBtn)] = oEvent.m_bPressed;
            if (oEvent.m_bPressed)
            {
              m_eLastActiveDevice = EInputDeviceType::Gamepad;
            }
          }
        }
        break;

      case EInputEventKind::GamepadAxis:
        if (oEvent.m_uDeviceIndex < kMaxGamepads)
        {
          const EGamepadAxis eAxis = static_cast<EGamepadAxis>(oEvent.m_uSubCode);
          if (IsValidGamepadAxis(eAxis))
          {
            SGamepadState& oPad = m_aoGamepads[oEvent.m_uDeviceIndex];
            oPad.m_bConnected = true;
            oPad.m_afAxes[static_cast<size_t>(eAxis)] = oEvent.m_fX;
            if (std::fabs(oEvent.m_fX) > 0.1f)
            {
              m_eLastActiveDevice = EInputDeviceType::Gamepad;
            }
          }
        }
        break;

      case EInputEventKind::Touch:
      {
        const ETouchPhase ePhase = static_cast<ETouchPhase>(oEvent.m_uSubCode);
        const core::math::Vec2 v2Pos(oEvent.m_fX, oEvent.m_fY);

        STouchContactState* pSlot = nullptr;
        STouchContactState* pFreeSlot = nullptr;
        for (STouchContactState& oTouch : m_aoTouches)
        {
          if (oTouch.m_iTouchId == oEvent.m_iTouchId && oTouch.m_bActive)
          {
            pSlot = &oTouch;
            break;
          }
          if (!oTouch.m_bActive && pFreeSlot == nullptr)
          {
            pFreeSlot = &oTouch;
          }
        }

        if (ePhase == ETouchPhase::Began)
        {
          STouchContactState* pTarget = (pSlot != nullptr) ? pSlot : pFreeSlot;
          if (pTarget != nullptr)
          {
            pTarget->m_iTouchId = oEvent.m_iTouchId;
            pTarget->m_v2Position = v2Pos;
            pTarget->m_v2StartPosition = v2Pos;
            pTarget->m_v2Delta = core::math::Vec2::Zero();
            pTarget->m_ePhase = ETouchPhase::Began;
            pTarget->m_bActive = true;
            pTarget->m_bPressedThisFrame = true;
            pTarget->m_bReleasedThisFrame = false;
            m_eLastActiveDevice = EInputDeviceType::Touch;
          }
        }
        else if (pSlot != nullptr)
        {
          pSlot->m_v2Delta.m_fX += v2Pos.m_fX - pSlot->m_v2Position.m_fX;
          pSlot->m_v2Delta.m_fY += v2Pos.m_fY - pSlot->m_v2Position.m_fY;
          pSlot->m_v2Position = v2Pos;
          pSlot->m_ePhase = ePhase;
          if (ePhase == ETouchPhase::Ended || ePhase == ETouchPhase::Cancelled)
          {
            pSlot->m_bActive = false;
            pSlot->m_bReleasedThisFrame = true;
          }
          m_eLastActiveDevice = EInputDeviceType::Touch;
        }
        break;
      }

      case EInputEventKind::Pose6DoF:
        if (IsValidPoseSlot(oEvent.m_oPose.m_eSlot))
        {
          m_aoPoses[static_cast<size_t>(oEvent.m_oPose.m_eSlot)] = oEvent.m_oPose;
          if (oEvent.m_oPose.IsOrientationValid() || oEvent.m_oPose.IsPositionValid())
          {
            m_eLastActiveDevice = EInputDeviceType::XrSixDof;
          }
        }
        break;

      case EInputEventKind::TextChar:
        if (oEvent.m_uCodepoint != 0u && m_vctTypedCodepoints.size() < m_vctTypedCodepoints.capacity())
        {
          m_vctTypedCodepoints.push_back(oEvent.m_uCodepoint);
        }
        break;
    }
  }

  m_vctEventQueue.clear();
}

void CInputSystem::PollPoseProviders() noexcept
{
  if (m_vctPoseProviders.empty())
  {
    return;
  }

  std::array<SInputPose6DoF, static_cast<size_t>(EXrPoseSlot::Count)> aoPolledPoses{};
  for (ISixDofPoseProvider* pProvider : m_vctPoseProviders)
  {
    if (pProvider == nullptr)
    {
      continue;
    }
    const uint32_t uCount = pProvider->PollPoses(
        aoPolledPoses.data(),
        static_cast<uint32_t>(aoPolledPoses.size()));
    const uint32_t uClamped = std::min(uCount, static_cast<uint32_t>(aoPolledPoses.size()));
    for (uint32_t uIdx = 0u; uIdx < uClamped; ++uIdx)
    {
      const SInputPose6DoF& oPose = aoPolledPoses[uIdx];
      if (IsValidPoseSlot(oPose.m_eSlot))
      {
        m_aoPoses[static_cast<size_t>(oPose.m_eSlot)] = oPose;
        if (oPose.IsOrientationValid() || oPose.IsPositionValid())
        {
          m_eLastActiveDevice = EInputDeviceType::XrSixDof;
        }
      }
    }
  }
}

void CInputSystem::EvaluateContexts() noexcept
{
  // Reset current action states to inactive while preserving registered value type.
  for (size_t uIdx = 0u; uIdx < m_vctActionStates.size(); ++uIdx)
  {
    SActionState oReset{};
    oReset.m_eValueType = m_vctActionDescs[uIdx].m_eValueType;
    m_vctActionStates[uIdx] = oReset;
  }

  m_oConsumedMask = {};
  m_vctSortedActiveContextsScratch.clear();

  // Build ordered list of active context indices (highest priority first, then top-of-stack first).
  for (size_t uStackPos = 0u; uStackPos < m_vctActiveContextStack.size(); ++uStackPos)
  {
    const auto itCtx = m_dctContextIndex.find(m_vctActiveContextStack[uStackPos]);
    if (itCtx != m_dctContextIndex.end())
    {
      m_vctSortedActiveContextsScratch.push_back(static_cast<uint32_t>(uStackPos));
    }
  }

  std::sort(
      m_vctSortedActiveContextsScratch.begin(),
      m_vctSortedActiveContextsScratch.end(),
      [this](uint32_t _uStackA, uint32_t _uStackB) noexcept
      {
        const auto itA = m_dctContextIndex.find(m_vctActiveContextStack[_uStackA]);
        const auto itB = m_dctContextIndex.find(m_vctActiveContextStack[_uStackB]);
        const int32_t iPrioA = (itA != m_dctContextIndex.end())
                                   ? m_vctContexts[itA->second].m_oDesc.m_iPriority
                                   : 0;
        const int32_t iPrioB = (itB != m_dctContextIndex.end())
                                   ? m_vctContexts[itB->second].m_oDesc.m_iPriority
                                   : 0;
        if (iPrioA != iPrioB)
        {
          return iPrioA > iPrioB;
        }
        return _uStackA > _uStackB;
      });

  // Track which active contexts actually executed (not blocked by a higher blocking context).
  uint32_t uExecutedContextCount = 0u;

  if (m_bHasFocus)
  {
    for (uint32_t uSortedIdx = 0u; uSortedIdx < m_vctSortedActiveContextsScratch.size(); ++uSortedIdx)
    {
      const uint32_t uStackPos = m_vctSortedActiveContextsScratch[uSortedIdx];
      const ContextId uCtxId = m_vctActiveContextStack[uStackPos];
      const auto itCtxRuntime = m_dctContextIndex.find(uCtxId);
      if (itCtxRuntime == m_dctContextIndex.end())
      {
        continue;
      }
      const SContextRuntime& oCtx = m_vctContexts[itCtxRuntime->second];
      ++uExecutedContextCount;

      SConsumedPhysicalMask oCtxConsumed{};

      for (const SActionBinding& oBind : oCtx.m_vctBindings)
      {
        const auto itAction = m_dctActionIndex.find(oBind.m_uActionId);
        if (itAction == m_dctActionIndex.end())
        {
          continue;
        }
        const uint32_t uActionIdx = itAction->second;
        SActionState& oState = m_vctActionStates[uActionIdx];

        // If a higher-priority context already produced an active state for this action, do not overwrite.
        if (oState.m_bActive && oState.m_uEvaluatedContextId != kInvalidContextId &&
            oState.m_uEvaluatedContextId != uCtxId)
        {
          continue;
        }

        bool bBindingActive = false;
        float fBindingValue = 0.0f;
        core::math::Vec2 v2BindingAxis = core::math::Vec2::Zero();
        SInputPose6DoF oBindingPose{};
        EInputDeviceType eBindingDevice = EInputDeviceType::None;

        switch (oBind.m_eSourceKind)
        {
          case EBindingSourceKind::None:
            break;

          case EBindingSourceKind::Key:
          {
            const EKeyCode eKey = oBind.m_aeKeys[0];
            if (IsValidKey(eKey) && !m_oConsumedMask.m_abKeys[static_cast<size_t>(eKey)])
            {
              if (m_abKeysDown[static_cast<size_t>(eKey)])
              {
                bBindingActive = true;
                fBindingValue = (oState.m_eValueType == EActionValueType::Axis1D)
                                    ? ApplyAxisProcessor1D(1.0f, oBind.m_oProcessor)
                                    : 1.0f;
                eBindingDevice = EInputDeviceType::Keyboard;
                if (oBind.m_bConsumeInput)
                {
                  oCtxConsumed.m_abKeys[static_cast<size_t>(eKey)] = true;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::KeyComposite1D:
          {
            const EKeyCode eNeg = oBind.m_aeKeys[0];
            const EKeyCode ePos = oBind.m_aeKeys[1];
            const bool bNegDown = IsValidKey(eNeg) &&
                                  !m_oConsumedMask.m_abKeys[static_cast<size_t>(eNeg)] &&
                                  m_abKeysDown[static_cast<size_t>(eNeg)];
            const bool bPosDown = IsValidKey(ePos) &&
                                  !m_oConsumedMask.m_abKeys[static_cast<size_t>(ePos)] &&
                                  m_abKeysDown[static_cast<size_t>(ePos)];
            const float fRaw = (bPosDown ? 1.0f : 0.0f) - (bNegDown ? 1.0f : 0.0f);
            if (std::fabs(fRaw) > 1e-5f)
            {
              fBindingValue = ApplyAxisProcessor1D(fRaw, oBind.m_oProcessor);
              bBindingActive = std::fabs(fBindingValue) > 1e-5f;
              eBindingDevice = EInputDeviceType::Keyboard;
              if (oBind.m_bConsumeInput)
              {
                if (bNegDown)
                {
                  oCtxConsumed.m_abKeys[static_cast<size_t>(eNeg)] = true;
                }
                if (bPosDown)
                {
                  oCtxConsumed.m_abKeys[static_cast<size_t>(ePos)] = true;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::KeyComposite2D:
          {
            const EKeyCode eUp = oBind.m_aeKeys[0];
            const EKeyCode eDown = oBind.m_aeKeys[1];
            const EKeyCode eLeft = oBind.m_aeKeys[2];
            const EKeyCode eRight = oBind.m_aeKeys[3];

            const bool bUp = IsValidKey(eUp) && !m_oConsumedMask.m_abKeys[static_cast<size_t>(eUp)] &&
                             m_abKeysDown[static_cast<size_t>(eUp)];
            const bool bDown = IsValidKey(eDown) && !m_oConsumedMask.m_abKeys[static_cast<size_t>(eDown)] &&
                               m_abKeysDown[static_cast<size_t>(eDown)];
            const bool bLeft = IsValidKey(eLeft) && !m_oConsumedMask.m_abKeys[static_cast<size_t>(eLeft)] &&
                               m_abKeysDown[static_cast<size_t>(eLeft)];
            const bool bRight = IsValidKey(eRight) && !m_oConsumedMask.m_abKeys[static_cast<size_t>(eRight)] &&
                                m_abKeysDown[static_cast<size_t>(eRight)];

            core::math::Vec2 v2Raw(
                (bRight ? 1.0f : 0.0f) - (bLeft ? 1.0f : 0.0f),
                (bUp ? 1.0f : 0.0f) - (bDown ? 1.0f : 0.0f));
            const float fLenSq = v2Raw.m_fX * v2Raw.m_fX + v2Raw.m_fY * v2Raw.m_fY;
            if (fLenSq > 1.0f)
            {
              const float fInvLen = 1.0f / std::sqrt(fLenSq);
              v2Raw.m_fX *= fInvLen;
              v2Raw.m_fY *= fInvLen;
            }
            if (fLenSq > 1e-6f)
            {
              v2BindingAxis = ApplyAxisProcessor2D(v2Raw, oBind.m_oProcessor);
              fBindingValue = std::sqrt(v2BindingAxis.m_fX * v2BindingAxis.m_fX + v2BindingAxis.m_fY * v2BindingAxis.m_fY);
              bBindingActive = fBindingValue > 1e-5f;
              eBindingDevice = EInputDeviceType::Keyboard;
              if (oBind.m_bConsumeInput)
              {
                if (bUp)
                {
                  oCtxConsumed.m_abKeys[static_cast<size_t>(eUp)] = true;
                }
                if (bDown)
                {
                  oCtxConsumed.m_abKeys[static_cast<size_t>(eDown)] = true;
                }
                if (bLeft)
                {
                  oCtxConsumed.m_abKeys[static_cast<size_t>(eLeft)] = true;
                }
                if (bRight)
                {
                  oCtxConsumed.m_abKeys[static_cast<size_t>(eRight)] = true;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::MouseButton:
          {
            const EMouseButton eBtn = oBind.m_eMouseButton;
            if (IsValidMouseButton(eBtn) && !m_oConsumedMask.m_abMouseButtons[static_cast<size_t>(eBtn)])
            {
              if (m_abMouseDown[static_cast<size_t>(eBtn)])
              {
                bBindingActive = true;
                fBindingValue = 1.0f;
                eBindingDevice = EInputDeviceType::Mouse;
                if (oBind.m_bConsumeInput)
                {
                  oCtxConsumed.m_abMouseButtons[static_cast<size_t>(eBtn)] = true;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::MouseDelta2D:
          {
            if (!m_oConsumedMask.m_bMouseDelta)
            {
              const float fRawLenSq = m_v2MouseDelta.m_fX * m_v2MouseDelta.m_fX + m_v2MouseDelta.m_fY * m_v2MouseDelta.m_fY;
              if (fRawLenSq > 1e-6f)
              {
                v2BindingAxis = ApplyAxisProcessor2D(m_v2MouseDelta, oBind.m_oProcessor);
                fBindingValue = std::sqrt(v2BindingAxis.m_fX * v2BindingAxis.m_fX + v2BindingAxis.m_fY * v2BindingAxis.m_fY);
                bBindingActive = fBindingValue > 1e-5f;
                eBindingDevice = EInputDeviceType::Mouse;
                if (oBind.m_bConsumeInput)
                {
                  oCtxConsumed.m_bMouseDelta = true;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::MouseWheel1D:
          {
            if (!m_oConsumedMask.m_bMouseWheel)
            {
              const float fRaw = (oBind.m_eMouseAxis == EMouseAxis::WheelX)
                                     ? m_v2MouseWheelDelta.m_fX
                                     : m_v2MouseWheelDelta.m_fY;
              if (std::fabs(fRaw) > 1e-5f)
              {
                fBindingValue = ApplyAxisProcessor1D(fRaw, oBind.m_oProcessor);
                bBindingActive = std::fabs(fBindingValue) > 1e-5f;
                eBindingDevice = EInputDeviceType::Mouse;
                if (oBind.m_bConsumeInput)
                {
                  oCtxConsumed.m_bMouseWheel = true;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::GamepadButton:
          {
            const EGamepadButton eBtn = oBind.m_eGamepadButton;
            if (IsValidGamepadButton(eBtn))
            {
              const uint32_t uFirstPad = (oBind.m_uGamepadIndex == 0xFFu) ? 0u : oBind.m_uGamepadIndex;
              const uint32_t uEndPad = (oBind.m_uGamepadIndex == 0xFFu)
                                           ? kMaxGamepads
                                           : std::min<uint32_t>(uFirstPad + 1u, kMaxGamepads);
              for (uint32_t uPad = uFirstPad; uPad < uEndPad; ++uPad)
              {
                if (!m_aoGamepads[uPad].m_bConnected)
                {
                  continue;
                }
                if (m_oConsumedMask.m_aabGamepadButtons[uPad][static_cast<size_t>(eBtn)])
                {
                  continue;
                }
                if (m_aoGamepads[uPad].m_abButtonsDown[static_cast<size_t>(eBtn)])
                {
                  bBindingActive = true;
                  fBindingValue = 1.0f;
                  eBindingDevice = EInputDeviceType::Gamepad;
                  if (oBind.m_bConsumeInput)
                  {
                    oCtxConsumed.m_aabGamepadButtons[uPad][static_cast<size_t>(eBtn)] = true;
                  }
                  break;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::GamepadAxis1D:
          {
            const EGamepadAxis eAxis = oBind.m_eAxisX;
            if (IsValidGamepadAxis(eAxis))
            {
              const uint32_t uFirstPad = (oBind.m_uGamepadIndex == 0xFFu) ? 0u : oBind.m_uGamepadIndex;
              const uint32_t uEndPad = (oBind.m_uGamepadIndex == 0xFFu)
                                           ? kMaxGamepads
                                           : std::min<uint32_t>(uFirstPad + 1u, kMaxGamepads);
              for (uint32_t uPad = uFirstPad; uPad < uEndPad; ++uPad)
              {
                if (!m_aoGamepads[uPad].m_bConnected)
                {
                  continue;
                }
                if (m_oConsumedMask.m_aabGamepadAxes[uPad][static_cast<size_t>(eAxis)])
                {
                  continue;
                }
                const float fProcessed = ApplyAxisProcessor1D(
                    m_aoGamepads[uPad].m_afAxes[static_cast<size_t>(eAxis)],
                    oBind.m_oProcessor);
                const float fThreshold = (oState.m_eValueType == EActionValueType::Digital)
                                             ? oBind.m_fDigitalPressThreshold
                                             : 1e-5f;
                if (std::fabs(fProcessed) >= fThreshold)
                {
                  bBindingActive = true;
                  fBindingValue = fProcessed;
                  eBindingDevice = EInputDeviceType::Gamepad;
                  if (oBind.m_bConsumeInput)
                  {
                    oCtxConsumed.m_aabGamepadAxes[uPad][static_cast<size_t>(eAxis)] = true;
                  }
                  break;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::GamepadStick2D:
          {
            const EGamepadAxis eAxisX = oBind.m_eAxisX;
            const EGamepadAxis eAxisY = oBind.m_eAxisY;
            if (IsValidGamepadAxis(eAxisX) && IsValidGamepadAxis(eAxisY))
            {
              const uint32_t uFirstPad = (oBind.m_uGamepadIndex == 0xFFu) ? 0u : oBind.m_uGamepadIndex;
              const uint32_t uEndPad = (oBind.m_uGamepadIndex == 0xFFu)
                                           ? kMaxGamepads
                                           : std::min<uint32_t>(uFirstPad + 1u, kMaxGamepads);
              for (uint32_t uPad = uFirstPad; uPad < uEndPad; ++uPad)
              {
                if (!m_aoGamepads[uPad].m_bConnected)
                {
                  continue;
                }
                if (m_oConsumedMask.m_aabGamepadAxes[uPad][static_cast<size_t>(eAxisX)] ||
                    m_oConsumedMask.m_aabGamepadAxes[uPad][static_cast<size_t>(eAxisY)])
                {
                  continue;
                }
                const core::math::Vec2 v2Raw(
                    m_aoGamepads[uPad].m_afAxes[static_cast<size_t>(eAxisX)],
                    m_aoGamepads[uPad].m_afAxes[static_cast<size_t>(eAxisY)]);
                const core::math::Vec2 v2Processed = ApplyAxisProcessor2D(v2Raw, oBind.m_oProcessor);
                const float fMag = std::sqrt(v2Processed.m_fX * v2Processed.m_fX + v2Processed.m_fY * v2Processed.m_fY);
                if (fMag > 1e-5f)
                {
                  bBindingActive = true;
                  v2BindingAxis = v2Processed;
                  fBindingValue = fMag;
                  eBindingDevice = EInputDeviceType::Gamepad;
                  if (oBind.m_bConsumeInput)
                  {
                    oCtxConsumed.m_aabGamepadAxes[uPad][static_cast<size_t>(eAxisX)] = true;
                    oCtxConsumed.m_aabGamepadAxes[uPad][static_cast<size_t>(eAxisY)] = true;
                  }
                  break;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::TouchTap:
          {
            if (!m_oConsumedMask.m_bTouch)
            {
              for (const STouchContactState& oTouch : m_aoTouches)
              {
                if (oTouch.m_bActive)
                {
                  bBindingActive = true;
                  fBindingValue = 1.0f;
                  eBindingDevice = EInputDeviceType::Touch;
                  if (oBind.m_bConsumeInput)
                  {
                    oCtxConsumed.m_bTouch = true;
                  }
                  break;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::TouchDrag2D:
          {
            if (!m_oConsumedMask.m_bTouch)
            {
              for (const STouchContactState& oTouch : m_aoTouches)
              {
                if (!oTouch.m_bActive)
                {
                  continue;
                }
                const float fLenSq =
                    oTouch.m_v2Delta.m_fX * oTouch.m_v2Delta.m_fX + oTouch.m_v2Delta.m_fY * oTouch.m_v2Delta.m_fY;
                if (fLenSq > 1e-6f)
                {
                  v2BindingAxis = ApplyAxisProcessor2D(oTouch.m_v2Delta, oBind.m_oProcessor);
                  fBindingValue = std::sqrt(v2BindingAxis.m_fX * v2BindingAxis.m_fX + v2BindingAxis.m_fY * v2BindingAxis.m_fY);
                  bBindingActive = fBindingValue > 1e-5f;
                  eBindingDevice = EInputDeviceType::Touch;
                  if (oBind.m_bConsumeInput)
                  {
                    oCtxConsumed.m_bTouch = true;
                  }
                  break;
                }
              }
            }
            break;
          }

          case EBindingSourceKind::XrPose6DoF:
          {
            const EXrPoseSlot eSlot = oBind.m_ePoseSlot;
            if (IsValidPoseSlot(eSlot) && !m_oConsumedMask.m_abPoses[static_cast<size_t>(eSlot)])
            {
              const SInputPose6DoF& oPose = m_aoPoses[static_cast<size_t>(eSlot)];
              if (oPose.IsOrientationValid() || oPose.IsPositionValid())
              {
                bBindingActive = true;
                oBindingPose = oPose;
                fBindingValue = oPose.m_fConfidence;
                eBindingDevice = EInputDeviceType::XrSixDof;
                if (oBind.m_bConsumeInput)
                {
                  oCtxConsumed.m_abPoses[static_cast<size_t>(eSlot)] = true;
                }
              }
            }
            break;
          }
        }

        if (bBindingActive)
        {
          const bool bPreferNew = !oState.m_bActive ||
                                  (std::fabs(fBindingValue) > std::fabs(oState.m_fValue));
          if (bPreferNew)
          {
            oState.m_bActive = true;
            oState.m_uEvaluatedContextId = uCtxId;
            oState.m_eSourceDevice = eBindingDevice;
            oState.m_fValue = fBindingValue;
            oState.m_v2Axis = v2BindingAxis;
            oState.m_oPose = oBindingPose;
          }
        }
      }

      // Commit physical inputs consumed by this context so lower contexts cannot read them.
      for (size_t uK = 0u; uK < m_oConsumedMask.m_abKeys.size(); ++uK)
      {
        m_oConsumedMask.m_abKeys[uK] = m_oConsumedMask.m_abKeys[uK] || oCtxConsumed.m_abKeys[uK];
      }
      for (size_t uM = 0u; uM < m_oConsumedMask.m_abMouseButtons.size(); ++uM)
      {
        m_oConsumedMask.m_abMouseButtons[uM] =
            m_oConsumedMask.m_abMouseButtons[uM] || oCtxConsumed.m_abMouseButtons[uM];
      }
      for (size_t uP = 0u; uP < kMaxGamepads; ++uP)
      {
        for (size_t uB = 0u; uB < m_oConsumedMask.m_aabGamepadButtons[uP].size(); ++uB)
        {
          m_oConsumedMask.m_aabGamepadButtons[uP][uB] =
              m_oConsumedMask.m_aabGamepadButtons[uP][uB] || oCtxConsumed.m_aabGamepadButtons[uP][uB];
        }
        for (size_t uA = 0u; uA < m_oConsumedMask.m_aabGamepadAxes[uP].size(); ++uA)
        {
          m_oConsumedMask.m_aabGamepadAxes[uP][uA] =
              m_oConsumedMask.m_aabGamepadAxes[uP][uA] || oCtxConsumed.m_aabGamepadAxes[uP][uA];
        }
      }
      for (size_t uS = 0u; uS < m_oConsumedMask.m_abPoses.size(); ++uS)
      {
        m_oConsumedMask.m_abPoses[uS] = m_oConsumedMask.m_abPoses[uS] || oCtxConsumed.m_abPoses[uS];
      }
      m_oConsumedMask.m_bMouseDelta = m_oConsumedMask.m_bMouseDelta || oCtxConsumed.m_bMouseDelta;
      m_oConsumedMask.m_bMouseWheel = m_oConsumedMask.m_bMouseWheel || oCtxConsumed.m_bMouseWheel;
      m_oConsumedMask.m_bTouch = m_oConsumedMask.m_bTouch || oCtxConsumed.m_bTouch;

      if (oCtx.m_oDesc.m_bBlocksLowerContexts)
      {
        break;
      }
    }

    // Apply per-frame virtual action samples (HUD virtual joysticks / buttons).
    auto fnIsContextExecuted = [this, uExecutedContextCount](ContextId _uCtxId) noexcept -> bool
    {
      for (uint32_t uIdx = 0u; uIdx < uExecutedContextCount; ++uIdx)
      {
        if (m_vctActiveContextStack[m_vctSortedActiveContextsScratch[uIdx]] == _uCtxId)
        {
          return true;
        }
      }
      return false;
    };

    for (const SVirtualActionSample& oSample : m_vctVirtualSamples)
    {
      const auto itAction = m_dctActionIndex.find(oSample.m_uActionId);
      if (itAction == m_dctActionIndex.end())
      {
        continue;
      }

      ContextId uResolvedCtx = oSample.m_uTargetContextId;
      if (uResolvedCtx != kInvalidContextId)
      {
        if (!fnIsContextExecuted(uResolvedCtx))
        {
          continue;
        }
      }
      else
      {
        uResolvedCtx = GetTopContext();
      }

      SActionState& oState = m_vctActionStates[itAction->second];
      const bool bSampleActive = oSample.m_bDigitalDown;
      if (bSampleActive && (!oState.m_bActive || std::fabs(oSample.m_fValue) >= std::fabs(oState.m_fValue)))
      {
        oState.m_bActive = true;
        oState.m_uEvaluatedContextId = uResolvedCtx;
        oState.m_eSourceDevice = EInputDeviceType::Virtual;
        oState.m_fValue = oSample.m_fValue;
        oState.m_v2Axis = oSample.m_v2Axis;
        oState.m_oPose = oSample.m_oPose;
        m_eLastActiveDevice = EInputDeviceType::Virtual;
      }
    }
  }

  // Compute frame edge transitions (Started, Ongoing, Triggered, Completed, Canceled).
  auto fnWasContextExecuted = [this, uExecutedContextCount](ContextId _uCtxId) noexcept -> bool
  {
    if (_uCtxId == kInvalidContextId)
    {
      return true;
    }
    for (uint32_t uIdx = 0u; uIdx < uExecutedContextCount; ++uIdx)
    {
      if (m_vctActiveContextStack[m_vctSortedActiveContextsScratch[uIdx]] == _uCtxId)
      {
        return true;
      }
    }
    return false;
  };

  for (size_t uIdx = 0u; uIdx < m_vctActionStates.size(); ++uIdx)
  {
    const SActionState& oPrev = m_vctPrevActionStates[uIdx];
    SActionState& oCur = m_vctActionStates[uIdx];

    if (!oPrev.m_bActive && oCur.m_bActive)
    {
      oCur.m_bPressedThisFrame = true;
      oCur.m_bReleasedThisFrame = false;
      oCur.m_bCanceledThisFrame = false;
      oCur.m_uTriggerFlags = ToTriggerMask(EActionTriggerFlags::Started) |
                             ToTriggerMask(EActionTriggerFlags::Ongoing) |
                             ToTriggerMask(EActionTriggerFlags::Triggered);
    }
    else if (oPrev.m_bActive && oCur.m_bActive)
    {
      oCur.m_bPressedThisFrame = false;
      oCur.m_bReleasedThisFrame = false;
      oCur.m_bCanceledThisFrame = false;
      oCur.m_uTriggerFlags = ToTriggerMask(EActionTriggerFlags::Ongoing) |
                             ToTriggerMask(EActionTriggerFlags::Triggered);
    }
    else if (oPrev.m_bActive && !oCur.m_bActive)
    {
      oCur.m_bPressedThisFrame = false;
      oCur.m_bReleasedThisFrame = true;
      const bool bCanceled = m_bFocusLostPendingCancel || !m_bHasFocus ||
                             !fnWasContextExecuted(oPrev.m_uEvaluatedContextId);
      oCur.m_bCanceledThisFrame = bCanceled;
      oCur.m_uTriggerFlags = bCanceled ? ToTriggerMask(EActionTriggerFlags::Canceled)
                                       : ToTriggerMask(EActionTriggerFlags::Completed);
    }
    else
    {
      oCur.m_bPressedThisFrame = false;
      oCur.m_bReleasedThisFrame = false;
      oCur.m_bCanceledThisFrame = false;
      oCur.m_uTriggerFlags = ToTriggerMask(EActionTriggerFlags::None);
    }
  }
}

const SActionState& CInputSystem::GetActionState(ActionId _uActionId) const noexcept
{
  const auto itFound = m_dctActionIndex.find(_uActionId);
  if (itFound == m_dctActionIndex.end())
  {
    return m_oInvalidActionState;
  }
  return m_vctActionStates[itFound->second];
}

bool CInputSystem::IsActionDown(ActionId _uActionId) const noexcept
{
  return GetActionState(_uActionId).m_bActive;
}

bool CInputSystem::WasActionPressed(ActionId _uActionId) const noexcept
{
  return GetActionState(_uActionId).m_bPressedThisFrame;
}

bool CInputSystem::WasActionReleased(ActionId _uActionId) const noexcept
{
  return GetActionState(_uActionId).m_bReleasedThisFrame;
}

bool CInputSystem::WasActionCanceled(ActionId _uActionId) const noexcept
{
  return GetActionState(_uActionId).m_bCanceledThisFrame;
}

float CInputSystem::GetActionAxis1D(ActionId _uActionId) const noexcept
{
  return GetActionState(_uActionId).m_fValue;
}

core::math::Vec2 CInputSystem::GetActionAxis2D(ActionId _uActionId) const noexcept
{
  return GetActionState(_uActionId).m_v2Axis;
}

const SInputPose6DoF& CInputSystem::GetActionPose6DoF(ActionId _uActionId) const noexcept
{
  return GetActionState(_uActionId).m_oPose;
}

bool CInputSystem::IsKeyDown(EKeyCode _eKey) const noexcept
{
  return IsValidKey(_eKey) && m_abKeysDown[static_cast<size_t>(_eKey)];
}

bool CInputSystem::WasKeyPressed(EKeyCode _eKey) const noexcept
{
  return IsValidKey(_eKey) &&
         m_abKeysDown[static_cast<size_t>(_eKey)] &&
         !m_abKeysPrev[static_cast<size_t>(_eKey)];
}

bool CInputSystem::WasKeyReleased(EKeyCode _eKey) const noexcept
{
  return IsValidKey(_eKey) &&
         !m_abKeysDown[static_cast<size_t>(_eKey)] &&
         m_abKeysPrev[static_cast<size_t>(_eKey)];
}

bool CInputSystem::IsMouseButtonDown(EMouseButton _eButton) const noexcept
{
  return IsValidMouseButton(_eButton) && m_abMouseDown[static_cast<size_t>(_eButton)];
}

bool CInputSystem::WasMouseButtonPressed(EMouseButton _eButton) const noexcept
{
  return IsValidMouseButton(_eButton) &&
         m_abMouseDown[static_cast<size_t>(_eButton)] &&
         !m_abMousePrev[static_cast<size_t>(_eButton)];
}

bool CInputSystem::WasMouseButtonReleased(EMouseButton _eButton) const noexcept
{
  return IsValidMouseButton(_eButton) &&
         !m_abMouseDown[static_cast<size_t>(_eButton)] &&
         m_abMousePrev[static_cast<size_t>(_eButton)];
}

bool CInputSystem::IsGamepadConnected(uint8_t _uGamepadIndex) const noexcept
{
  return _uGamepadIndex < kMaxGamepads && m_aoGamepads[_uGamepadIndex].m_bConnected;
}

bool CInputSystem::IsGamepadButtonDown(EGamepadButton _eButton, uint8_t _uGamepadIndex) const noexcept
{
  if (_uGamepadIndex >= kMaxGamepads || !IsValidGamepadButton(_eButton))
  {
    return false;
  }
  return m_aoGamepads[_uGamepadIndex].m_bConnected &&
         m_aoGamepads[_uGamepadIndex].m_abButtonsDown[static_cast<size_t>(_eButton)];
}

float CInputSystem::GetGamepadAxis(EGamepadAxis _eAxis, uint8_t _uGamepadIndex) const noexcept
{
  if (_uGamepadIndex >= kMaxGamepads || !IsValidGamepadAxis(_eAxis))
  {
    return 0.0f;
  }
  if (!m_aoGamepads[_uGamepadIndex].m_bConnected)
  {
    return 0.0f;
  }
  return m_aoGamepads[_uGamepadIndex].m_afAxes[static_cast<size_t>(_eAxis)];
}

uint32_t CInputSystem::GetActiveTouchCount() const noexcept
{
  uint32_t uCount = 0u;
  for (const STouchContactState& oTouch : m_aoTouches)
  {
    if (oTouch.m_bActive)
    {
      ++uCount;
    }
  }
  return uCount;
}

const STouchContactState* CInputSystem::FindTouchById(int64_t _iTouchId) const noexcept
{
  for (const STouchContactState& oTouch : m_aoTouches)
  {
    if (oTouch.m_bActive && oTouch.m_iTouchId == _iTouchId)
    {
      return &oTouch;
    }
  }
  return nullptr;
}

const SInputPose6DoF& CInputSystem::GetRawPose6DoF(EXrPoseSlot _eSlot) const noexcept
{
  if (!IsValidPoseSlot(_eSlot))
  {
    return m_oInvalidPose;
  }
  return m_aoPoses[static_cast<size_t>(_eSlot)];
}

} // namespace input
