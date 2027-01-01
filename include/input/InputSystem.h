#pragma once

#include "input/InputTypes.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace render
{
class IRenderDevice;
} // namespace render

namespace input
{

// Descriptor for a stackable input context (Editor, Gameplay, Menu, Paused, or custom).
struct SInputContextDesc
{
  std::string m_sName;
  ContextId m_uContextId = kInvalidContextId;
  int32_t m_iPriority = 0;
  // When true, prevents any context below this one on the active stack from evaluating physical bindings.
  bool m_bBlocksLowerContexts = false;
};

// Initialization budgets for CInputSystem (preallocates internal queues for zero per-frame allocations).
struct SInputSystemConfig
{
  uint32_t m_uEventQueueCapacity = 256u;
  uint32_t m_uVirtualSampleCapacity = 64u;
  uint32_t m_uExpectedActionCount = 64u;
  uint32_t m_uExpectedContextCount = 8u;
  bool m_bRegisterDefaultActionsAndContexts = true;
};

// Platform-decoupled Action-Mapping Input System (F7-01a).
//
// Invariants & Guarantees:
// 1. Hardware Decoupling: Zero OS/windowing/UI headers. Accepts raw SInputEvent streams, optional
//    ISixDofPoseProvider plugins (OpenXR / Meta Quest / IMU), optional PollFromRenderDevice()
//    convenience polling, and per-frame virtual action injections from in-game HUD touch widgets.
// 2. Stackable Contexts & Consumption: Evaluates active contexts ordered from top-of-stack /
//    highest priority downward. Physical controls matched by a binding with m_bConsumeInput == true
//    (or blocked by m_bBlocksLowerContexts == true) are masked out for lower contexts.
// 3. Zero Stuck States: Popping/blocking an active context or calling OnFocusChanged(false)
//    immediately releases/cancels any ongoing actions in affected contexts so keys, triggers,
//    and sticks never remain latched across focus or Editor <-> Gameplay <-> Menu switches.
// 4. Zero Per-Frame Heap Allocations: Event buffer, virtual injection buffer, and active context
//    evaluation scratch storage retain pre-reserved capacity across Update() ticks.
class CInputSystem
{
public:
  CInputSystem() = default;
  ~CInputSystem() noexcept = default;

  CInputSystem(const CInputSystem&) = delete;
  CInputSystem& operator=(const CInputSystem&) = delete;

  CInputSystem(CInputSystem&&) noexcept = default;
  CInputSystem& operator=(CInputSystem&&) noexcept = default;

  [[nodiscard]] bool Initialize(const SInputSystemConfig& _roConfig = {});
  void Shutdown() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_bInitialized;
  }

  // Registers standard contexts ("Editor", "Gameplay", "Menu", "Paused") and standard actions
  // ("Move", "Look", "Fire", "Jump", "Interact", "Pause", "UiNavigate", "UiConfirm", "UiCancel",
  // "LeftHandPose", "RightHandPose") along with factory default bindings.
  void RegisterDefaultActionsAndContexts();
  void ApplyFactoryDefaultBindings();

  // Logical action registry.
  bool RegisterAction(std::string_view _svName, EActionValueType _eValueType);
  bool RegisterAction(const SActionDesc& _roDesc);
  [[nodiscard]] const SActionDesc* FindActionDesc(ActionId _uActionId) const noexcept;
  [[nodiscard]] const SActionDesc* FindActionDesc(std::string_view _svName) const noexcept;
  [[nodiscard]] const std::vector<SActionDesc>& GetRegisteredActions() const noexcept
  {
    return m_vctActionDescs;
  }

  // Input context registry and active stack management.
  bool RegisterContext(
      std::string_view _svName,
      int32_t _iPriority = 0,
      bool _bBlocksLowerContexts = false);
  bool RegisterContext(const SInputContextDesc& _roDesc);
  [[nodiscard]] const SInputContextDesc* FindContextDesc(ContextId _uContextId) const noexcept;
  [[nodiscard]] const std::vector<SInputContextDesc>& GetRegisteredContexts() const noexcept
  {
    return m_vctContextDescs;
  }

  bool PushContext(ContextId _uContextId) noexcept;
  bool PushContext(std::string_view _svContextName) noexcept;
  bool PopContext(ContextId _uContextId) noexcept;
  bool PopContext(std::string_view _svContextName) noexcept;
  ContextId PopTopContext() noexcept;
  void ClearContextStack() noexcept;

  [[nodiscard]] bool IsContextActive(ContextId _uContextId) const noexcept;
  [[nodiscard]] ContextId GetTopContext() const noexcept;
  [[nodiscard]] const std::vector<ContextId>& GetActiveContextStack() const noexcept
  {
    return m_vctActiveContextStack;
  }

  // Action binding configuration & hot-rebinding (F7-01a / F7-01b).
  bool AddBinding(ContextId _uContextId, const SActionBinding& _roBinding);
  bool ReplaceActionBindings(
      ContextId _uContextId,
      ActionId _uActionId,
      const SActionBinding* _pBindings,
      uint32_t _uBindingCount);
  void ClearActionBindings(ContextId _uContextId, ActionId _uActionId) noexcept;
  void ClearContextBindings(ContextId _uContextId) noexcept;
  void ClearAllBindings() noexcept;
  [[nodiscard]] const std::vector<SActionBinding>* GetContextBindings(ContextId _uContextId) const noexcept;

  // Snapshots current bindings as the factory baseline used by ApplyFactoryDefaultBindings().
  void CaptureCurrentBindingsAsFactoryDefault();

  // Extensible 6DoF pose providers (OpenXR / Meta Quest / mobile sensors).
  bool RegisterPoseProvider(ISixDofPoseProvider* _pProvider);
  bool UnregisterPoseProvider(ISixDofPoseProvider* _pProvider) noexcept;
  void ClearPoseProviders() noexcept;

  // Raw event injection (used by window backends, native mobile/console bridges, and headless tests).
  void PushEvent(const SInputEvent& _roEvent) noexcept;
  void PushEvents(const SInputEvent* _pEvents, uint32_t _uCount) noexcept;

  // Optional bridge polling basic desktop/mobile state from render::IRenderDevice.
  // When _bAllowMouse / _bAllowKeyboard is false, new presses and cursor moves are suppressed
  // while release edges are still forwarded so physical states never get stuck.
  void PollFromRenderDevice(
      const render::IRenderDevice& _roDevice,
      bool _bAllowMouse = true,
      bool _bAllowKeyboard = true) noexcept;

  // Per-frame virtual action injection (F7-04b HUD virtual joysticks & touch buttons -> F7-01a).
  // Samples are valid ONLY for the upcoming Update() tick and auto-expire unless re-injected next frame.
  void InjectVirtualDigital(
      ActionId _uActionId,
      bool _bDown,
      ContextId _uTargetContextId = kInvalidContextId) noexcept;
  void InjectVirtualAxis1D(
      ActionId _uActionId,
      float _fValue,
      ContextId _uTargetContextId = kInvalidContextId) noexcept;
  void InjectVirtualAxis2D(
      ActionId _uActionId,
      const core::math::Vec2& _rv2Value,
      ContextId _uTargetContextId = kInvalidContextId) noexcept;
  void InjectVirtualPose6DoF(
      ActionId _uActionId,
      const SInputPose6DoF& _roPose,
      ContextId _uTargetContextId = kInvalidContextId) noexcept;

  // Focus & state reset handling: guarantees zero stuck keys/buttons/actions on focus loss.
  void OnFocusChanged(bool _bHasFocus) noexcept;
  void ResetAllPhysicalStates() noexcept;

  // Evaluates all queued raw events, 6DoF providers, virtual action injections, and stacked contexts.
  void Update(float _fDeltaSeconds) noexcept;

  // O(1) logical action queries.
  [[nodiscard]] const SActionState& GetActionState(ActionId _uActionId) const noexcept;
  [[nodiscard]] const SActionState& GetActionState(std::string_view _svActionName) const noexcept
  {
    return GetActionState(HashActionName(_svActionName));
  }

  [[nodiscard]] bool IsActionDown(ActionId _uActionId) const noexcept;
  [[nodiscard]] bool IsActionDown(std::string_view _svActionName) const noexcept
  {
    return IsActionDown(HashActionName(_svActionName));
  }

  [[nodiscard]] bool WasActionPressed(ActionId _uActionId) const noexcept;
  [[nodiscard]] bool WasActionPressed(std::string_view _svActionName) const noexcept
  {
    return WasActionPressed(HashActionName(_svActionName));
  }

  [[nodiscard]] bool WasActionReleased(ActionId _uActionId) const noexcept;
  [[nodiscard]] bool WasActionReleased(std::string_view _svActionName) const noexcept
  {
    return WasActionReleased(HashActionName(_svActionName));
  }

  [[nodiscard]] bool WasActionCanceled(ActionId _uActionId) const noexcept;

  [[nodiscard]] float GetActionAxis1D(ActionId _uActionId) const noexcept;
  [[nodiscard]] float GetActionAxis1D(std::string_view _svActionName) const noexcept
  {
    return GetActionAxis1D(HashActionName(_svActionName));
  }

  [[nodiscard]] core::math::Vec2 GetActionAxis2D(ActionId _uActionId) const noexcept;
  [[nodiscard]] core::math::Vec2 GetActionAxis2D(std::string_view _svActionName) const noexcept
  {
    return GetActionAxis2D(HashActionName(_svActionName));
  }

  [[nodiscard]] const SInputPose6DoF& GetActionPose6DoF(ActionId _uActionId) const noexcept;
  [[nodiscard]] const SInputPose6DoF& GetActionPose6DoF(std::string_view _svActionName) const noexcept
  {
    return GetActionPose6DoF(HashActionName(_svActionName));
  }

  // Raw physical device state inspection (used by UI navigation, keybind capture UI, and diagnostics).
  [[nodiscard]] bool HasFocus() const noexcept
  {
    return m_bHasFocus;
  }

  [[nodiscard]] EInputDeviceType GetLastActiveDeviceType() const noexcept
  {
    return m_eLastActiveDevice;
  }

  [[nodiscard]] bool IsKeyDown(EKeyCode _eKey) const noexcept;
  [[nodiscard]] bool WasKeyPressed(EKeyCode _eKey) const noexcept;
  [[nodiscard]] bool WasKeyReleased(EKeyCode _eKey) const noexcept;

  [[nodiscard]] bool IsMouseButtonDown(EMouseButton _eButton) const noexcept;
  [[nodiscard]] bool WasMouseButtonPressed(EMouseButton _eButton) const noexcept;
  [[nodiscard]] bool WasMouseButtonReleased(EMouseButton _eButton) const noexcept;
  [[nodiscard]] core::math::Vec2 GetMousePosition() const noexcept
  {
    return m_v2MousePosition;
  }
  [[nodiscard]] core::math::Vec2 GetMouseDelta() const noexcept
  {
    return m_v2MouseDelta;
  }
  [[nodiscard]] core::math::Vec2 GetMouseWheelDelta() const noexcept
  {
    return m_v2MouseWheelDelta;
  }

  [[nodiscard]] bool IsGamepadConnected(uint8_t _uGamepadIndex = 0u) const noexcept;
  [[nodiscard]] bool IsGamepadButtonDown(EGamepadButton _eButton, uint8_t _uGamepadIndex = 0u) const noexcept;
  [[nodiscard]] float GetGamepadAxis(EGamepadAxis _eAxis, uint8_t _uGamepadIndex = 0u) const noexcept;

  [[nodiscard]] uint32_t GetActiveTouchCount() const noexcept;
  [[nodiscard]] const std::array<STouchContactState, kMaxTouchPoints>& GetTouchContacts() const noexcept
  {
    return m_aoTouches;
  }
  [[nodiscard]] const STouchContactState* FindTouchById(int64_t _iTouchId) const noexcept;

  [[nodiscard]] const SInputPose6DoF& GetRawPose6DoF(EXrPoseSlot _eSlot) const noexcept;
  [[nodiscard]] const std::vector<uint32_t>& GetTypedCodepointsThisFrame() const noexcept
  {
    return m_vctTypedCodepoints;
  }

private:
  struct SGamepadState
  {
    std::array<bool, static_cast<size_t>(EGamepadButton::Count)> m_abButtonsDown{};
    std::array<bool, static_cast<size_t>(EGamepadButton::Count)> m_abButtonsPrev{};
    std::array<float, static_cast<size_t>(EGamepadAxis::Count)> m_afAxes{};
    bool m_bConnected = false;
  };

  struct SContextRuntime
  {
    SInputContextDesc m_oDesc{};
    std::vector<SActionBinding> m_vctBindings{};
  };

  struct SConsumedPhysicalMask
  {
    std::array<bool, static_cast<size_t>(EKeyCode::Count)> m_abKeys{};
    std::array<bool, static_cast<size_t>(EMouseButton::Count)> m_abMouseButtons{};
    std::array<std::array<bool, static_cast<size_t>(EGamepadButton::Count)>, kMaxGamepads> m_aabGamepadButtons{};
    std::array<std::array<bool, static_cast<size_t>(EGamepadAxis::Count)>, kMaxGamepads> m_aabGamepadAxes{};
    std::array<bool, static_cast<size_t>(EXrPoseSlot::Count)> m_abPoses{};
    bool m_bMouseDelta = false;
    bool m_bMouseWheel = false;
    bool m_bTouch = false;
  };

  void ProcessQueuedEvents() noexcept;
  void PollPoseProviders() noexcept;
  void EvaluateContexts() noexcept;

  SInputSystemConfig m_oConfig{};
  std::vector<SActionDesc> m_vctActionDescs{};
  std::unordered_map<ActionId, uint32_t> m_dctActionIndex{};
  std::vector<SActionState> m_vctActionStates{};
  std::vector<SActionState> m_vctPrevActionStates{};

  std::vector<SInputContextDesc> m_vctContextDescs{};
  std::vector<SContextRuntime> m_vctContexts{};
  std::unordered_map<ContextId, uint32_t> m_dctContextIndex{};
  std::unordered_map<ContextId, std::vector<SActionBinding>> m_dctFactoryBindings{};
  std::vector<ContextId> m_vctActiveContextStack{};
  std::vector<uint32_t> m_vctSortedActiveContextsScratch{};

  std::vector<SInputEvent> m_vctEventQueue{};
  std::vector<SVirtualActionSample> m_vctVirtualSamples{};
  std::vector<ISixDofPoseProvider*> m_vctPoseProviders{};
  std::vector<uint32_t> m_vctTypedCodepoints{};

  std::array<bool, static_cast<size_t>(EKeyCode::Count)> m_abKeysDown{};
  std::array<bool, static_cast<size_t>(EKeyCode::Count)> m_abKeysPrev{};
  std::array<bool, static_cast<size_t>(EMouseButton::Count)> m_abMouseDown{};
  std::array<bool, static_cast<size_t>(EMouseButton::Count)> m_abMousePrev{};
  core::math::Vec2 m_v2MousePosition = core::math::Vec2::Zero();
  core::math::Vec2 m_v2MouseDelta = core::math::Vec2::Zero();
  core::math::Vec2 m_v2MouseWheelDelta = core::math::Vec2::Zero();
  bool m_bHasMousePosition = false;

  std::array<SGamepadState, kMaxGamepads> m_aoGamepads{};
  std::array<STouchContactState, kMaxTouchPoints> m_aoTouches{};
  std::array<SInputPose6DoF, static_cast<size_t>(EXrPoseSlot::Count)> m_aoPoses{};

  SConsumedPhysicalMask m_oConsumedMask{};
  SActionState m_oInvalidActionState{};
  SInputPose6DoF m_oInvalidPose{};
  EInputDeviceType m_eLastActiveDevice = EInputDeviceType::None;
  bool m_bHasFocus = true;
  bool m_bFocusLostPendingCancel = false;
  bool m_bInitialized = false;
};

} // namespace input
