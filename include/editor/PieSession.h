#pragma once

#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/ViewportPicking.h"
#include "render/Types.h"

#include <cstdint>
#include <string>
#include <string_view>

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

namespace input
{
class CInputSystem;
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

namespace editor
{

// Play-In-Editor session state (F7-03b).
enum class EPieState : uint8_t
{
  Stopped = 0u,
  Playing = 1u,
  Paused = 2u
};

// Non-owning subsystem references wired into CPieSession.
struct SPieSubsystemBindings
{
  assets::CAssetManager* m_pAssetManager = nullptr;
  physics::CPhysicsWorld* m_pPhysicsWorld = nullptr;
  input::CInputSystem* m_pInputSystem = nullptr;
  audio::IAudioBackend* m_pAudioBackend = nullptr;
  audio::CAudioEcsSystem* m_pAudioEcsSystem = nullptr;
  psy::CParticleSystemEcsSystem* m_pPsyEcsSystem = nullptr;
  ui::CUiLayoutContext* m_pUiLayout = nullptr;
  ui::CUiNavigator* m_pUiNavigator = nullptr;
  core::jobs::CJobSystem* m_pJobSystem = nullptr;
};

// Per-frame viewport & subsystem context forwarded to IPieGameHook (F7-03b <-> F7-05a bridge).
struct SPieGameContext
{
  ecs::CRegistry* m_pRegistry = nullptr;
  SPieSubsystemBindings m_oSubsystems{};
  int32_t m_iViewportWidth = 1280;
  int32_t m_iViewportHeight = 720;
  render::SafeAreaInsets m_oSafeAreaInsets{};
};

// Decoupled game-session hook allowing F7-05a (CGameAppHost / IGameApp) to execute real gameplay
// and render in-game HUD UI inside the editor viewport during Play-In-Editor without circular dependencies.
class IPieGameHook
{
public:
  virtual ~IPieGameHook() noexcept = default;

  [[nodiscard]] virtual bool OnPieStart(
      const SPieGameContext& _roContext,
      std::string* _pOutError = nullptr) = 0;

  virtual void OnPieFixedUpdate(const SPieGameContext& _roContext, float _fFixedDeltaSeconds) = 0;
  virtual void OnPieUpdate(const SPieGameContext& _roContext, float _fDeltaSeconds) = 0;
  virtual void OnPieRenderUI(const SPieGameContext& _roContext) = 0;

  virtual void OnPiePauseChanged(const SPieGameContext& _roContext, bool _bPaused) noexcept
  {
    (void)_roContext;
    (void)_bPaused;
  }

  virtual void OnPieStop(const SPieGameContext& _roContext) noexcept = 0;
};

// Configuration for Play-In-Editor simulation timing.
struct SPieSessionConfig
{
  float m_fFixedTimestepSeconds = 1.0f / 60.0f;
  float m_fMaxFrameDeltaSeconds = 0.1f;
  uint32_t m_uMaxFixedSubSteps = 4u;
};

// Play-In-Editor (PIE) Session Controller & Prefab Viewport Drop Utility (F7-03b).
//
// Invariants:
// - Lossless Edit -> Play -> Mutate -> Stop Round-Trip: Captures an in-memory snapshot of ecs::CRegistry
//   (via CSceneSerializer + prefab/custom component preservation) on StartPlay(), and restores exact
//   entity count, names, transforms, and components on StopPlay().
// - Deterministic Subsystem Hygiene on StopPlay():
//   1. Invokes IPieGameHook::OnPieStop().
//   2. Stops and releases all simulation audio voices (CAudioEcsSystem::StopAllLevelVoices + StopLevelSources).
//   3. Clears runtime particle simulation instances (CParticleSystemEcsSystem) and physics bodies (CPhysicsWorld).
//   4. Restores CInputSystem context stack from Gameplay/Menu back to Editor with ResetAllPhysicalStates().
class CPieSession
{
public:
  CPieSession() = default;
  ~CPieSession() noexcept = default;

  CPieSession(const CPieSession&) = delete;
  CPieSession& operator=(const CPieSession&) = delete;

  CPieSession(CPieSession&&) noexcept = default;
  CPieSession& operator=(CPieSession&&) noexcept = default;

  void SetConfig(const SPieSessionConfig& _roConfig) noexcept
  {
    m_oConfig = _roConfig;
  }

  [[nodiscard]] const SPieSessionConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  void BindSubsystems(const SPieSubsystemBindings& _roBindings) noexcept
  {
    m_oSubsystems = _roBindings;
  }

  [[nodiscard]] const SPieSubsystemBindings& GetSubsystems() const noexcept
  {
    return m_oSubsystems;
  }

  void SetGameHook(IPieGameHook* _pGameHook) noexcept
  {
    m_pGameHook = _pGameHook;
  }

  [[nodiscard]] IPieGameHook* GetGameHook() const noexcept
  {
    return m_pGameHook;
  }

  void SetViewportDimensions(
      int32_t _iWidth,
      int32_t _iHeight,
      const render::SafeAreaInsets& _roSafeArea = {}) noexcept;

  // Transitions Stopped -> Playing, snapshotting _rRegistry in memory and switching Input to Gameplay.
  [[nodiscard]] bool StartPlay(
      ecs::CRegistry& _rRegistry,
      CEditorState* _pEditorState = nullptr,
      std::string* _pOutError = nullptr);

  // Toggles Playing <-> Paused.
  bool SetPaused(ecs::CRegistry& _rRegistry, bool _bPaused) noexcept;

  // Advances a single deterministic simulation frame while Paused.
  void StepSingleFrame(ecs::CRegistry& _rRegistry, float _fStepSeconds = 0.0f);

  // Drives FixedUpdate (physics + game hook), Update (gameplay + transforms + particles + audio),
  // and OnPieRenderUI (in-game HUD inside editor viewport) when in EPieState::Playing.
  void Tick(ecs::CRegistry& _rRegistry, float _fDeltaSeconds);

  // Transitions Playing/Paused -> Stopped, cleaning simulation subsystems and restoring the exact snapshot.
  [[nodiscard]] bool StopPlay(
      ecs::CRegistry& _rRegistry,
      CEditorState* _pEditorState = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] EPieState GetState() const noexcept
  {
    return m_eState;
  }

  [[nodiscard]] bool IsPlaying() const noexcept
  {
    return m_eState == EPieState::Playing;
  }

  [[nodiscard]] bool IsPaused() const noexcept
  {
    return m_eState == EPieState::Paused;
  }

  [[nodiscard]] bool IsActive() const noexcept
  {
    return m_eState != EPieState::Stopped;
  }

  [[nodiscard]] const std::string& GetSnapshotJson() const noexcept
  {
    return m_sEditorSnapshotJson;
  }

  [[nodiscard]] uint64_t GetSimulatedTickCount() const noexcept
  {
    return m_uSimulatedTicks;
  }

  // Drag-and-drop helper instantiating a .prefab asset into the editor viewport along _roViewportRay
  // (intersecting existing scene AABBs or the Y = 0 ground plane, falling back to _fFallbackDistance).
  [[nodiscard]] static ecs::Entity InstantiatePrefabFromViewportDrop(
      ecs::CRegistry& _rRegistry,
      assets::CAssetManager& _rAssetManager,
      std::string_view _svPrefabVirtualPath,
      const SRay& _roViewportRay,
      float _fFallbackDistance = 6.0f,
      physics::CPhysicsWorld* _pPhysicsWorld = nullptr,
      CEditorState* _pEditorState = nullptr,
      std::string* _pOutError = nullptr);

private:
  [[nodiscard]] SPieGameContext MakeGameContext(ecs::CRegistry& _rRegistry) const noexcept;
  void StopSimulationSubsystems(ecs::CRegistry& _rRegistry) noexcept;

  SPieSessionConfig m_oConfig{};
  SPieSubsystemBindings m_oSubsystems{};
  IPieGameHook* m_pGameHook = nullptr;
  EPieState m_eState = EPieState::Stopped;
  int32_t m_iViewportWidth = 1280;
  int32_t m_iViewportHeight = 720;
  render::SafeAreaInsets m_oSafeAreaInsets{};
  float m_fFixedAccumulatorSeconds = 0.0f;
  uint64_t m_uSimulatedTicks = 0ull;
  int32_t m_iPrePlaySelectedOrdinal = -1;
  std::string m_sEditorSnapshotJson{};
};

} // namespace editor
