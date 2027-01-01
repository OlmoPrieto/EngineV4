#pragma once

#include "audio/AudioTypes.h"
#include "audio/IAudioBackend.h"
#include "ecs/Entity.h"
#include "game/GameStateMachine.h"
#include "game/IGameApp.h"
#include "scene/SceneHandles.h"
#include "scene/Transform.h"
#include "ui/UiTypes.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace template_game
{

inline constexpr std::string_view kBootSceneId = "boot_scene";
inline constexpr std::string_view kArenaSceneId = "arena_scene";
inline constexpr std::string_view kPlayerPrefabPath = "prefabs/player_drone.prefab";
inline constexpr std::string_view kUiConfirmClipPath = "audio/ui_confirm.wav";
inline constexpr std::string_view kPortalWarpClipPath = "audio/portal_warp.wav";
inline constexpr std::string_view kEngineBaseMaterialPath = "materials/default_white.mat";

inline constexpr ui::UiWidgetId kWidgetPlayButton = ui::HashUiWidgetId("template_btn_play");
inline constexpr ui::UiWidgetId kWidgetQuitButton = ui::HashUiWidgetId("template_btn_quit");
inline constexpr ui::UiWidgetId kWidgetResumeButton = ui::HashUiWidgetId("template_btn_resume");

// Production game project template implementing game::IGameApp (F7-05c).
// Runs identically in standalone executables and inside the editor's Play-In-Editor (CPieSession).
class CTemplateGameApp final : public game::IGameApp
{
public:
  CTemplateGameApp() noexcept;
  ~CTemplateGameApp() noexcept override = default;

  [[nodiscard]] bool OnInit(
      const game::SGameRuntimeContext& _roCtx,
      std::string* _pOutError = nullptr) override;

  void OnFixedUpdate(const game::SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds) override;
  void OnUpdate(const game::SGameRuntimeContext& _roCtx, float _fDeltaSeconds) override;
  void OnRenderUI(const game::SGameRuntimeContext& _roCtx) override;

  void OnSuspend(const game::SGameRuntimeContext& _roCtx) noexcept override;
  void OnResume(const game::SGameRuntimeContext& _roCtx) noexcept override;
  void OnFocusChanged(const game::SGameRuntimeContext& _roCtx, bool _bHasFocus) noexcept override;
  void OnSurfaceLost(const game::SGameRuntimeContext& _roCtx) noexcept override;
  void OnSurfaceRecreated(
      const game::SGameRuntimeContext& _roCtx,
      uint32_t _uNewWidth,
      uint32_t _uNewHeight) noexcept override;
  void OnShutdown(const game::SGameRuntimeContext& _roCtx) noexcept override;

  // Gameplay event trigger (may also be triggered via input::kActionInteract or portal zone).
  void TriggerWarpToArena() noexcept;

  // Inspection accessors for headless integration tests and telemetry.
  [[nodiscard]] ecs::Entity GetPlayerEntity() const noexcept
  {
    return m_hPlayerEntity;
  }

  [[nodiscard]] bool IsQuitRequested() const noexcept
  {
    return m_bQuitRequested;
  }

  [[nodiscard]] bool HasEngineBaseMaterialLoaded() const noexcept
  {
    return m_hEngineBaseMaterial.IsValid();
  }

  [[nodiscard]] uint32_t GetPrefabSpawnCount() const noexcept
  {
    return m_uPrefabSpawnCount;
  }

  [[nodiscard]] uint32_t GetAudioTriggerCount() const noexcept
  {
    return m_uAudioTriggerCount;
  }

  [[nodiscard]] uint32_t GetHudRenderCount() const noexcept
  {
    return m_uHudRenderCount;
  }

  [[nodiscard]] std::string_view GetCurrentSceneId() const noexcept
  {
    return m_sCurrentSceneId;
  }

private:
  class CMenuState final : public game::IGameState
  {
  public:
    explicit CMenuState(CTemplateGameApp* _pOwner) noexcept
        : m_pOwner(_pOwner)
    {
    }

    [[nodiscard]] game::EGameStateId GetStateId() const noexcept override
    {
      return game::EGameStateId::Menu;
    }

    void OnEnter(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _ePreviousState) override;
    void OnExit(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _eNextState) noexcept override;
    void OnUpdate(const game::SGameRuntimeContext& _roCtx, float _fDeltaSeconds) override;

  private:
    CTemplateGameApp* m_pOwner = nullptr;
  };

  class CGameplayState final : public game::IGameState
  {
  public:
    explicit CGameplayState(CTemplateGameApp* _pOwner) noexcept
        : m_pOwner(_pOwner)
    {
    }

    [[nodiscard]] game::EGameStateId GetStateId() const noexcept override
    {
      return game::EGameStateId::Gameplay;
    }

    void OnEnter(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _ePreviousState) override;
    void OnExit(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _eNextState) noexcept override;
    void OnFixedUpdate(const game::SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds) override;
    void OnUpdate(const game::SGameRuntimeContext& _roCtx, float _fDeltaSeconds) override;

  private:
    CTemplateGameApp* m_pOwner = nullptr;
  };

  class CPausedState final : public game::IGameState
  {
  public:
    explicit CPausedState(CTemplateGameApp* _pOwner) noexcept
    {
      (void)_pOwner;
    }

    [[nodiscard]] game::EGameStateId GetStateId() const noexcept override
    {
      return game::EGameStateId::Paused;
    }

    void OnEnter(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _ePreviousState) override;
    void OnExit(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _eNextState) noexcept override;
    void OnUpdate(const game::SGameRuntimeContext& _roCtx, float _fDeltaSeconds) override;
  };

  void EnsureAssetLoadersRegistered(const game::SGameRuntimeContext& _roCtx);
  void PreloadCoreAssets(const game::SGameRuntimeContext& _roCtx);
  void PlayOneShotClip(
      const game::SGameRuntimeContext& _roCtx,
      scene::AudioClipHandle _hClip,
      audio::EAudioBus _eBus) noexcept;
  void ReleaseTransientAudioSources(const game::SGameRuntimeContext& _roCtx) noexcept;
  bool SpawnPlayerPrefab(const game::SGameRuntimeContext& _roCtx);
  void ExecuteWarpToArena(const game::SGameRuntimeContext& _roCtx);

  CMenuState m_oMenuState;
  CGameplayState m_oGameplayState;
  CPausedState m_oPausedState;
  scene::CTransformHierarchy m_oTransformHierarchy{};

  scene::PrefabHandle m_hPlayerPrefab = scene::PrefabHandle::Invalid();
  scene::AudioClipHandle m_hUiConfirmClip = scene::AudioClipHandle::Invalid();
  scene::AudioClipHandle m_hPortalWarpClip = scene::AudioClipHandle::Invalid();
  scene::MaterialHandle m_hEngineBaseMaterial = scene::MaterialHandle::Invalid();
  audio::AudioSourceHandle m_hLastUiVoice = audio::AudioSourceHandle::Invalid();
  audio::AudioSourceHandle m_hLastSfxVoice = audio::AudioSourceHandle::Invalid();

  ecs::Entity m_hPlayerEntity = ecs::Entity::Invalid();
  std::string m_sCurrentSceneId{kBootSceneId};
  float m_fLastDeltaSeconds = 1.0f / 60.0f;
  float m_fMoveSpeed = 6.0f;
  float m_fPortalTriggerX = 4.0f;
  uint32_t m_uPrefabSpawnCount = 0u;
  uint32_t m_uAudioTriggerCount = 0u;
  uint32_t m_uHudRenderCount = 0u;
  bool m_bPendingWarpToArena = false;
  bool m_bQuitRequested = false;
};

// Factory function matching game::CreateGameAppFn.
[[nodiscard]] std::unique_ptr<game::IGameApp> CreateTemplateGameApp();

} // namespace template_game
