#pragma once

#include "editor/PieSession.h"
#include "game/GameManifest.h"
#include "game/GameStateMachine.h"
#include "game/SceneManager.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace game
{

// Cross-platform Game Application Contract (F7-05a).
//
// Designed for clean separation between EngineV4 (`engine_core` + runtime host) and standalone
// game projects (`games/<game_name>/`) across PC, Consoles, Meta Quest (XR), Android, and iOS:
// - Fixed-step deterministic simulation (`OnFixedUpdate`) decoupled from variable-rate frame tick (`OnUpdate`).
// - ImGui-independent HUD & World-Space UI emission (`OnRenderUI` writing into ui::CUiLayoutContext).
// - Mobile / XR / Console OS lifecycle hooks:
//     * `OnSuspend` / `OnResume` (iOS/Android app backgrounding, Quest HMD doff, console home suspend).
//     * `OnFocusChanged` (window/overlay focus loss without full suspend).
//     * `OnSurfaceLost` / `OnSurfaceRecreated` (Android ANativeWindow / Quest swapchain teardown & recreate
//       without destroying ECS world or CGameStateMachine state).
class IGameApp
{
public:
  virtual ~IGameApp() noexcept = default;

  IGameApp(const IGameApp&) = delete;
  IGameApp& operator=(const IGameApp&) = delete;

  [[nodiscard]] virtual bool OnInit(
      const SGameRuntimeContext& _roCtx,
      std::string* _pOutError = nullptr) = 0;

  virtual void OnFixedUpdate(const SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds) = 0;
  virtual void OnUpdate(const SGameRuntimeContext& _roCtx, float _fDeltaSeconds) = 0;
  virtual void OnRenderUI(const SGameRuntimeContext& _roCtx) = 0;

  virtual void OnSuspend(const SGameRuntimeContext& _roCtx) noexcept
  {
    (void)_roCtx;
  }

  virtual void OnResume(const SGameRuntimeContext& _roCtx) noexcept
  {
    (void)_roCtx;
  }

  virtual void OnFocusChanged(const SGameRuntimeContext& _roCtx, bool _bHasFocus) noexcept
  {
    (void)_roCtx;
    (void)_bHasFocus;
  }

  virtual void OnSurfaceLost(const SGameRuntimeContext& _roCtx) noexcept
  {
    (void)_roCtx;
  }

  virtual void OnSurfaceRecreated(
      const SGameRuntimeContext& _roCtx,
      uint32_t _uNewWidth,
      uint32_t _uNewHeight) noexcept
  {
    (void)_roCtx;
    (void)_uNewWidth;
    (void)_uNewHeight;
  }

  virtual void OnShutdown(const SGameRuntimeContext& _roCtx) noexcept = 0;

protected:
  IGameApp() noexcept = default;
};

// Factory function signature exported by each game project (`games/template_game/`).
using CreateGameAppFn = std::unique_ptr<IGameApp> (*)();

// Startup configuration for CGameAppHost in standalone or headless test mode.
struct SGameAppHostConfig
{
  std::string m_sManifestPath = "game.json";
  std::string m_sProjectRootDirectory{};
  std::string m_sUserSettingsOverrideDirectory{};
  float m_fMaxFrameDeltaSeconds = 0.1f;
  uint32_t m_uMaxFixedSubSteps = 4u;
  bool m_bAutoLoadBootScene = true;
  bool m_bAutoSaveUserSettingsOnSuspendAndShutdown = true;
};

// Unified Application Host & PIE Bridge (`editor::IPieGameHook`, F7-05a + F7-03b).
//
// Responsibilities:
// 1. Standalone / Headless Execution:
//    - Loads `game.json` (`SGameManifest`), configures multi-root `CAssetManager` (`engineAssetsRoot` +
//      `gameAssetsRoot`), loads default bindings + `user_settings.json` (`CUserSettingsStorage`),
//      boots `boot_scene` through `CSceneManager`, and drives `IGameApp` + `CGameStateMachine` in
//      strict dependency order.
// 2. Play-In-Editor (PIE) Execution (`editor::IPieGameHook`):
//    - Connects any `IGameApp` directly to `editor::CPieSession::SetGameHook(this)` so pressing Play
//      in the editor runs the exact same gameplay loop, `CGameStateMachine`, and `OnRenderUI` HUD
//      inside the offscreen editor viewport, and cleans up deterministically on Stop.
// 3. Platform Lifecycle Orchestration:
//    - Coordinates `IAudioBackend::Suspend/Resume`, `CInputSystem::OnFocusChanged`, and
//      `CUserSettingsStorage::SaveToFile` around `IGameApp` lifecycle callbacks.
class CGameAppHost final : public editor::IPieGameHook
{
public:
  CGameAppHost() = default;
  ~CGameAppHost() noexcept override;

  CGameAppHost(const CGameAppHost&) = delete;
  CGameAppHost& operator=(const CGameAppHost&) = delete;

  void SetGameApp(std::unique_ptr<IGameApp> _pOwnedApp) noexcept;
  void SetExternalGameApp(IGameApp* _pNonOwningApp) noexcept;
  [[nodiscard]] IGameApp* GetGameApp() const noexcept
  {
    return m_pActiveApp;
  }

  void SetManifest(const SGameManifest& _roManifest);
  [[nodiscard]] const SGameManifest& GetManifest() const noexcept
  {
    return m_oManifest;
  }

  [[nodiscard]] CGameStateMachine& GetStateMachine() noexcept
  {
    return m_oStateMachine;
  }

  [[nodiscard]] const CGameStateMachine& GetStateMachine() const noexcept
  {
    return m_oStateMachine;
  }

  [[nodiscard]] CSceneManager& GetSceneManager() noexcept
  {
    return m_oSceneManager;
  }

  [[nodiscard]] const CSceneManager& GetSceneManager() const noexcept
  {
    return m_oSceneManager;
  }

  // Standalone runtime lifecycle.
  [[nodiscard]] bool InitializeStandalone(
      const SGameAppHostConfig& _roConfig,
      const SGameRuntimeContext& _roExternalServices,
      std::string* _pOutError = nullptr);

  void TickStandaloneFrame(float _fDeltaSeconds);

  void NotifySuspend() noexcept;
  void NotifyResume() noexcept;
  void NotifyFocusChanged(bool _bHasFocus) noexcept;
  void NotifySurfaceLost() noexcept;
  void NotifySurfaceRecreated(
      uint32_t _uNewWidth,
      uint32_t _uNewHeight,
      const render::SafeAreaInsets& _roSafeArea = {}) noexcept;

  void ShutdownStandalone() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_bInitialized;
  }

  [[nodiscard]] bool IsSuspended() const noexcept
  {
    return m_bSuspended;
  }

  [[nodiscard]] bool HasSurface() const noexcept
  {
    return m_bHasSurface;
  }

  // editor::IPieGameHook implementation (F7-03b <-> F7-05a).
  [[nodiscard]] bool OnPieStart(
      const editor::SPieGameContext& _roPieContext,
      std::string* _pOutError = nullptr) override;
  void OnPieFixedUpdate(const editor::SPieGameContext& _roPieContext, float _fFixedDeltaSeconds) override;
  void OnPieUpdate(const editor::SPieGameContext& _roPieContext, float _fDeltaSeconds) override;
  void OnPieRenderUI(const editor::SPieGameContext& _roPieContext) override;
  void OnPiePauseChanged(const editor::SPieGameContext& _roPieContext, bool _bPaused) noexcept override;
  void OnPieStop(const editor::SPieGameContext& _roPieContext) noexcept override;

private:
  [[nodiscard]] SGameRuntimeContext BuildPieRuntimeContext(
      const editor::SPieGameContext& _roPieContext) noexcept;

  std::unique_ptr<IGameApp> m_pOwnedApp{};
  IGameApp* m_pActiveApp = nullptr;
  SGameAppHostConfig m_oConfig{};
  SGameManifest m_oManifest{};
  SGameRuntimeContext m_oRuntimeContext{};
  CGameStateMachine m_oStateMachine{};
  CSceneManager m_oSceneManager{};
  float m_fFixedAccumulatorSeconds = 0.0f;
  bool m_bInitialized = false;
  bool m_bSuspended = false;
  bool m_bHasFocus = true;
  bool m_bHasSurface = true;
};

} // namespace game
