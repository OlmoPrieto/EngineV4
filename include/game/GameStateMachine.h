#pragma once

#include "game/GameManifest.h"
#include "render/Types.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace assets
{
class CAssetManager;
} // namespace assets

namespace audio
{
class IAudioBackend;
class CAudioEcsSystem;
} // namespace audio

namespace core::jobs
{
class CJobSystem;
} // namespace core::jobs

namespace ecs
{
class CCommandBuffer;
class CRegistry;
} // namespace ecs

namespace input
{
class CInputSystem;
class CUserSettingsStorage;
} // namespace input

namespace physics
{
class CPhysicsWorld;
} // namespace physics

namespace psy
{
class CParticleSystemEcsSystem;
} // namespace psy

namespace ui
{
class CUiLayoutContext;
class CUiNavigator;
} // namespace ui

namespace game
{

class CGameStateMachine;
class CSceneManager;

// Canonical high-level game flow states (F7-05a). Games may also register IDs >= CustomBase.
enum class EGameStateId : uint32_t
{
  None = 0u,
  Menu = 1u,
  Loading = 2u,
  Gameplay = 3u,
  Paused = 4u,
  GameOver = 5u,
  CustomBase = 100u
};

[[nodiscard]] std::string_view GameStateIdToString(EGameStateId _eStateId) noexcept;

// Persistent cross-scene key-value blackboard surviving level CRegistry wipes (F7-05a).
// Stores session progression (score, lives, selected level, flags, save slot) completely independent
// of ecs::CRegistry so CSceneManager transitions never destroy persistent player state.
class CPersistentGameStore
{
public:
  CPersistentGameStore() = default;
  ~CPersistentGameStore() noexcept = default;

  [[nodiscard]] static constexpr uint64_t HashKey(std::string_view _svKey) noexcept
  {
    return HashSceneId(_svKey);
  }

  void Clear() noexcept;

  void SetBool(std::string_view _svKey, bool _bValue);
  void SetInt64(std::string_view _svKey, int64_t _iValue);
  void SetFloat(std::string_view _svKey, float _fValue);
  void SetString(std::string_view _svKey, std::string_view _svValue);

  [[nodiscard]] bool GetBool(std::string_view _svKey, bool _bDefault = false) const noexcept;
  [[nodiscard]] int64_t GetInt64(std::string_view _svKey, int64_t _iDefault = 0) const noexcept;
  [[nodiscard]] float GetFloat(std::string_view _svKey, float _fDefault = 0.0f) const noexcept;
  [[nodiscard]] std::string_view GetString(std::string_view _svKey, std::string_view _svDefault = {}) const noexcept;

  [[nodiscard]] bool HasKey(std::string_view _svKey) const noexcept;
  bool RemoveKey(std::string_view _svKey) noexcept;
  [[nodiscard]] uint32_t EntryCount() const noexcept
  {
    return static_cast<uint32_t>(m_dctEntries.size());
  }

private:
  enum class EValueKind : uint8_t
  {
    Bool = 0u,
    Int64,
    Float,
    String
  };

  struct SEntry
  {
    std::string m_sKeyName{};
    EValueKind m_eKind = EValueKind::Int64;
    bool m_bBoolValue = false;
    int64_t m_iIntValue = 0;
    float m_fFloatValue = 0.0f;
    std::string m_sStringValue{};
  };

  std::unordered_map<uint64_t, SEntry> m_dctEntries{};
};

// Non-owning bundle of engine & runtime services passed to IGameApp and IGameState callbacks.
struct SGameRuntimeContext
{
  const SGameManifest* m_pManifest = nullptr;
  ecs::CRegistry* m_pRegistry = nullptr;
  ecs::CCommandBuffer* m_pMainCommandBuffer = nullptr;
  assets::CAssetManager* m_pAssetManager = nullptr;
  physics::CPhysicsWorld* m_pPhysicsWorld = nullptr;
  input::CInputSystem* m_pInputSystem = nullptr;
  input::CUserSettingsStorage* m_pUserSettings = nullptr;
  audio::IAudioBackend* m_pAudioBackend = nullptr;
  audio::CAudioEcsSystem* m_pAudioEcsSystem = nullptr;
  psy::CParticleSystemEcsSystem* m_pPsyEcsSystem = nullptr;
  ui::CUiLayoutContext* m_pUiLayout = nullptr;
  ui::CUiNavigator* m_pUiNavigator = nullptr;
  core::jobs::CJobSystem* m_pJobSystem = nullptr;
  CSceneManager* m_pSceneManager = nullptr;
  CGameStateMachine* m_pStateMachine = nullptr;
  CPersistentGameStore* m_pPersistentStore = nullptr;
  uint32_t m_uViewportWidth = 1280u;
  uint32_t m_uViewportHeight = 720u;
  render::SafeAreaInsets m_oSafeAreaInsets{};
  bool m_bIsPieSession = false;
};

// Non-RTTI contract for modular game flow states registered inside CGameStateMachine.
class IGameState
{
public:
  virtual ~IGameState() noexcept = default;

  [[nodiscard]] virtual EGameStateId GetStateId() const noexcept = 0;

  virtual void OnEnter(const SGameRuntimeContext& _roCtx, EGameStateId _ePreviousState) = 0;
  virtual void OnExit(const SGameRuntimeContext& _roCtx, EGameStateId _eNextState) noexcept = 0;
  virtual void OnFixedUpdate(const SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds)
  {
    (void)_roCtx;
    (void)_fFixedDeltaSeconds;
  }
  virtual void OnUpdate(const SGameRuntimeContext& _roCtx, float _fDeltaSeconds) = 0;
  virtual void OnRenderUI(const SGameRuntimeContext& _roCtx)
  {
    (void)_roCtx;
  }
};

// Deterministic Game Flow State Machine (Menu, Loading, Gameplay, Paused, GameOver, F7-05a).
//
// Invariants:
// - Safe Deferred Transitions: RequestTransition(), PushOverlayState() (e.g. Gameplay -> Paused),
//   and PopOverlayState() queue transitions and apply them atomically at ApplyPendingTransitions(),
//   preventing re-entrant state mutation mid-tick.
// - Automatic Input Context Sync: Optionally synchronizes Menu / Gameplay / Paused transitions
//   onto input::CInputSystem's context stack so UI navigation and gameplay controls never collide.
class CGameStateMachine
{
public:
  CGameStateMachine() = default;
  ~CGameStateMachine() noexcept = default;

  CGameStateMachine(const CGameStateMachine&) = delete;
  CGameStateMachine& operator=(const CGameStateMachine&) = delete;

  CGameStateMachine(CGameStateMachine&&) noexcept = default;
  CGameStateMachine& operator=(CGameStateMachine&&) noexcept = default;

  void SetAutoSyncInputContexts(bool _bEnable) noexcept
  {
    m_bAutoSyncInputContexts = _bEnable;
  }

  [[nodiscard]] bool IsAutoSyncInputContextsEnabled() const noexcept
  {
    return m_bAutoSyncInputContexts;
  }

  // Registers a non-owning state handler (owned by the concrete IGameApp).
  bool RegisterState(IGameState* _pState);
  bool UnregisterState(EGameStateId _eStateId) noexcept;
  void ClearStates(const SGameRuntimeContext* _pCtx = nullptr) noexcept;

  // Enqueues deterministic transitions applied on the next ApplyPendingTransitions() / Update().
  void RequestTransition(EGameStateId _eTargetState) noexcept;
  void PushOverlayState(EGameStateId _eOverlayState) noexcept;
  void PopOverlayState() noexcept;

  // Applies any pending transition immediately at a safe phase boundary.
  bool ApplyPendingTransitions(const SGameRuntimeContext& _roCtx);

  void FixedUpdate(const SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds);
  void Update(const SGameRuntimeContext& _roCtx, float _fDeltaSeconds);
  void RenderUI(const SGameRuntimeContext& _roCtx);

  [[nodiscard]] EGameStateId GetActiveStateId() const noexcept;
  [[nodiscard]] EGameStateId GetBaseStateId() const noexcept;
  [[nodiscard]] bool HasOverlayState() const noexcept
  {
    return m_vctStateStack.size() > 1u;
  }

  [[nodiscard]] uint32_t GetTransitionCount() const noexcept
  {
    return m_uTransitionCount;
  }

  [[nodiscard]] CPersistentGameStore& GetPersistentStore() noexcept
  {
    return m_oPersistentStore;
  }

  [[nodiscard]] const CPersistentGameStore& GetPersistentStore() const noexcept
  {
    return m_oPersistentStore;
  }

private:
  enum class EPendingOp : uint8_t
  {
    None = 0u,
    ReplaceAll,
    PushOverlay,
    PopOverlay
  };

  void SyncInputContextForState(const SGameRuntimeContext& _roCtx, EGameStateId _eStateId) noexcept;
  [[nodiscard]] IGameState* FindState(EGameStateId _eStateId) const noexcept;

  std::vector<IGameState*> m_vctRegisteredStates{};
  std::vector<EGameStateId> m_vctStateStack{};
  CPersistentGameStore m_oPersistentStore{};
  EPendingOp m_ePendingOp = EPendingOp::None;
  EGameStateId m_ePendingTarget = EGameStateId::None;
  uint32_t m_uTransitionCount = 0u;
  bool m_bAutoSyncInputContexts = true;
};

} // namespace game
