#include "TemplateGameApp.h"

#include "assets/AssetManager.h"
#include "assets/AssetTypes.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialLoader.h"
#include "audio/AudioEcsSystem.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "ecs/Registry.h"
#include "input/InputSystem.h"
#include "input/InputTypes.h"
#include "scene/PrefabAsset.h"
#include "scene/Transform.h"
#include "ui/UiLayout.h"
#include "ui/UiNavigation.h"

#include <cmath>

namespace template_game
{

CTemplateGameApp::CTemplateGameApp() noexcept
    : m_oMenuState(this)
    , m_oGameplayState(this)
    , m_oPausedState(this)
{
}

void CTemplateGameApp::EnsureAssetLoadersRegistered(const game::SGameRuntimeContext& _roCtx)
{
  if (_roCtx.m_pAssetManager == nullptr)
  {
    return;
  }

  assets::CAssetManager& rAssets = *_roCtx.m_pAssetManager;
  if (!rAssets.HasLoaderForExtension(assets::kExtMat))
  {
    (void)rAssets.RegisterLoader<assets::MaterialAsset>(
        assets::kExtMat,
        std::make_unique<assets::CMaterialLoader>());
  }

  if (!rAssets.HasLoaderForExtension(scene::kPrefabFileExtension))
  {
    (void)rAssets.RegisterLoader<scene::CPrefabAsset>(
        scene::kPrefabFileExtension,
        std::make_unique<scene::CPrefabLoader>());
  }

  if (!rAssets.HasLoaderForExtension(assets::kExtWav))
  {
    (void)audio::CAudioClipLoader::RegisterDefaultExtensions(rAssets);
  }
}

void CTemplateGameApp::PreloadCoreAssets(const game::SGameRuntimeContext& _roCtx)
{
  if (_roCtx.m_pAssetManager == nullptr)
  {
    return;
  }

  assets::CAssetManager& rAssets = *_roCtx.m_pAssetManager;
  m_hEngineBaseMaterial = rAssets.Load<assets::MaterialAsset>(kEngineBaseMaterialPath);
  m_hPlayerPrefab = rAssets.Load<scene::CPrefabAsset>(kPlayerPrefabPath);
  m_hUiConfirmClip = rAssets.Load<audio::AudioClipAsset>(kUiConfirmClipPath);
  m_hPortalWarpClip = rAssets.Load<audio::AudioClipAsset>(kPortalWarpClipPath);
}

void CTemplateGameApp::PlayOneShotClip(
    const game::SGameRuntimeContext& _roCtx,
    scene::AudioClipHandle _hClip,
    audio::EAudioBus _eBus) noexcept
{
  if (_roCtx.m_pAudioBackend == nullptr || !_roCtx.m_pAudioBackend->IsInitialized())
  {
    return;
  }

  audio::AudioSourceHandle& rSlot =
      (_eBus == audio::EAudioBus::UI) ? m_hLastUiVoice : m_hLastSfxVoice;

  if (rSlot.IsValid() && _roCtx.m_pAudioBackend->IsSourceValid(rSlot))
  {
    (void)_roCtx.m_pAudioBackend->Stop(rSlot);
    (void)_roCtx.m_pAudioBackend->DestroySource(rSlot);
    rSlot = audio::AudioSourceHandle::Invalid();
  }

  audio::AudioSourceDesc oDesc{};
  oDesc.m_hClip = _hClip;
  oDesc.m_fVolume = 0.85f;
  oDesc.m_fPitch = 1.0f;
  oDesc.m_bLooping = false;
  oDesc.m_bSpatialized = false;
  oDesc.m_eBus = _eBus;
  oDesc.m_bLevelScoped = (_eBus != audio::EAudioBus::UI);

  rSlot = _roCtx.m_pAudioBackend->CreateSource(oDesc);
  if (rSlot.IsValid())
  {
    if (_roCtx.m_pAudioBackend->Play(rSlot))
    {
      ++m_uAudioTriggerCount;
    }
  }
}

void CTemplateGameApp::ReleaseTransientAudioSources(const game::SGameRuntimeContext& _roCtx) noexcept
{
  if (_roCtx.m_pAudioBackend == nullptr)
  {
    m_hLastUiVoice = audio::AudioSourceHandle::Invalid();
    m_hLastSfxVoice = audio::AudioSourceHandle::Invalid();
    return;
  }

  if (m_hLastUiVoice.IsValid() && _roCtx.m_pAudioBackend->IsSourceValid(m_hLastUiVoice))
  {
    (void)_roCtx.m_pAudioBackend->Stop(m_hLastUiVoice);
    (void)_roCtx.m_pAudioBackend->DestroySource(m_hLastUiVoice);
  }
  m_hLastUiVoice = audio::AudioSourceHandle::Invalid();

  if (m_hLastSfxVoice.IsValid() && _roCtx.m_pAudioBackend->IsSourceValid(m_hLastSfxVoice))
  {
    (void)_roCtx.m_pAudioBackend->Stop(m_hLastSfxVoice);
    (void)_roCtx.m_pAudioBackend->DestroySource(m_hLastSfxVoice);
  }
  m_hLastSfxVoice = audio::AudioSourceHandle::Invalid();
}

bool CTemplateGameApp::SpawnPlayerPrefab(const game::SGameRuntimeContext& _roCtx)
{
  if (_roCtx.m_pRegistry == nullptr || _roCtx.m_pAssetManager == nullptr)
  {
    return false;
  }

  if (!m_hPlayerPrefab.IsValid())
  {
    m_hPlayerPrefab = _roCtx.m_pAssetManager->Load<scene::CPrefabAsset>(kPlayerPrefabPath);
  }

  const scene::CPrefabAsset* pPrefab = _roCtx.m_pAssetManager->Get(m_hPlayerPrefab);
  if (pPrefab == nullptr)
  {
    return false;
  }

  scene::SPrefabSpawnDesc oSpawnDesc{};
  oSpawnDesc.m_bOverrideRootPosition = true;
  oSpawnDesc.m_v3RootPosition = core::math::Vec3(0.0f, 1.0f, 0.0f);
  oSpawnDesc.m_bUpdateWorldTransforms = true;

  scene::SPrefabSpawnResult oSpawnResult{};
  m_hPlayerEntity = pPrefab->SpawnImmediate(
      *_roCtx.m_pRegistry,
      oSpawnDesc,
      _roCtx.m_pAssetManager,
      _roCtx.m_pPhysicsWorld,
      &oSpawnResult);

  if (!m_hPlayerEntity.IsValid())
  {
    return false;
  }

  ++m_uPrefabSpawnCount;
  if (_roCtx.m_pPersistentStore != nullptr)
  {
    _roCtx.m_pPersistentStore->SetInt64("prefabs_spawned", static_cast<int64_t>(m_uPrefabSpawnCount));
  }
  return true;
}

void CTemplateGameApp::ExecuteWarpToArena(const game::SGameRuntimeContext& _roCtx)
{
  m_bPendingWarpToArena = false;
  if (m_sCurrentSceneId == kArenaSceneId)
  {
    return;
  }

  PlayOneShotClip(_roCtx, m_hPortalWarpClip, audio::EAudioBus::SFX);

  if (_roCtx.m_pSceneManager != nullptr)
  {
    std::string sError;
    if (_roCtx.m_pSceneManager->LoadSceneImmediate(_roCtx, kArenaSceneId, &sError))
    {
      m_sCurrentSceneId.assign(kArenaSceneId.begin(), kArenaSceneId.end());
      m_hPlayerEntity = ecs::Entity::Invalid();
      (void)SpawnPlayerPrefab(_roCtx);

      if (_roCtx.m_pPersistentStore != nullptr)
      {
        const int64_t iWarps = _roCtx.m_pPersistentStore->GetInt64("warp_events", 0) + 1;
        _roCtx.m_pPersistentStore->SetInt64("warp_events", iWarps);
        _roCtx.m_pPersistentStore->SetString("active_scene", m_sCurrentSceneId);
      }
    }
  }
}

bool CTemplateGameApp::OnInit(
    const game::SGameRuntimeContext& _roCtx,
    std::string* _pOutError)
{
  (void)_pOutError;

  m_hPlayerEntity = ecs::Entity::Invalid();
  m_sCurrentSceneId = (_roCtx.m_pManifest != nullptr && !_roCtx.m_pManifest->m_sBootSceneId.empty())
      ? _roCtx.m_pManifest->m_sBootSceneId
      : std::string(kBootSceneId);
  m_uPrefabSpawnCount = 0u;
  m_uAudioTriggerCount = 0u;
  m_uHudRenderCount = 0u;
  m_bPendingWarpToArena = false;
  m_bQuitRequested = false;

  EnsureAssetLoadersRegistered(_roCtx);
  PreloadCoreAssets(_roCtx);

  if (_roCtx.m_pPersistentStore != nullptr)
  {
    _roCtx.m_pPersistentStore->SetString("active_scene", m_sCurrentSceneId);
    _roCtx.m_pPersistentStore->SetInt64("prefabs_spawned", 0);
    _roCtx.m_pPersistentStore->SetInt64("action_triggers", 0);
    _roCtx.m_pPersistentStore->SetInt64("warp_events", 0);
  }

  if (_roCtx.m_pStateMachine != nullptr)
  {
    (void)_roCtx.m_pStateMachine->RegisterState(&m_oMenuState);
    (void)_roCtx.m_pStateMachine->RegisterState(&m_oGameplayState);
    (void)_roCtx.m_pStateMachine->RegisterState(&m_oPausedState);
    _roCtx.m_pStateMachine->RequestTransition(game::EGameStateId::Menu);
  }

  return true;
}

void CTemplateGameApp::OnFixedUpdate(
    const game::SGameRuntimeContext& _roCtx,
    float _fFixedDeltaSeconds)
{
  (void)_roCtx;
  (void)_fFixedDeltaSeconds;
}

void CTemplateGameApp::OnUpdate(
    const game::SGameRuntimeContext& _roCtx,
    float _fDeltaSeconds)
{
  m_fLastDeltaSeconds = (_fDeltaSeconds > 0.0f) ? _fDeltaSeconds : (1.0f / 60.0f);

  if (_roCtx.m_pAudioEcsSystem != nullptr &&
      _roCtx.m_pAudioEcsSystem->IsInitialized() &&
      _roCtx.m_pRegistry != nullptr)
  {
    (void)_roCtx.m_pAudioEcsSystem->Tick(*_roCtx.m_pRegistry, m_fLastDeltaSeconds);
  }
}

void CTemplateGameApp::OnRenderUI(const game::SGameRuntimeContext& _roCtx)
{
  if (_roCtx.m_pUiLayout == nullptr)
  {
    return;
  }

  ui::CUiLayoutContext& rLayout = *_roCtx.m_pUiLayout;
  ui::CUiNavigator* pNav = _roCtx.m_pUiNavigator;

  if (pNav != nullptr && _roCtx.m_pInputSystem != nullptr)
  {
    pNav->UpdateNavigation(rLayout, *_roCtx.m_pInputSystem, m_fLastDeltaSeconds);
  }

  const float fViewportW = (_roCtx.m_uViewportWidth > 0u)
      ? static_cast<float>(_roCtx.m_uViewportWidth)
      : 1280.0f;
  const float fViewportH = (_roCtx.m_uViewportHeight > 0u)
      ? static_cast<float>(_roCtx.m_uViewportHeight)
      : 720.0f;

  rLayout.BeginFrame(
      fViewportW,
      fViewportH,
      ui::SUiSafeAreaConfig::FromRenderInsets(_roCtx.m_oSafeAreaInsets));

  if (rLayout.BeginScreenCanvas(ui::kScreenSpaceCanvasId))
  {
    const game::EGameStateId eActiveState = (_roCtx.m_pStateMachine != nullptr)
        ? _roCtx.m_pStateMachine->GetActiveStateId()
        : game::EGameStateId::Menu;

    if (eActiveState == game::EGameStateId::Menu)
    {
      ui::SUiContainerDesc oMenuBox{};
      oMenuBox.m_eAxis = ui::EUiContainerAxis::Vertical;
      oMenuBox.m_eAnchor = ui::EUiAnchor::Center;
      oMenuBox.m_v2Size = core::math::Vec2(360.0f, 220.0f);
      oMenuBox.m_bDrawBackground = true;

      if (rLayout.BeginContainer(oMenuBox))
      {
        const ui::SUiRect oTitleRect = rLayout.AllocateSlot(core::math::Vec2(336.0f, 44.0f));
        (void)rLayout.DrawTextUtf8(oTitleRect, "ENGINEV4 TEMPLATE GAME", ui::SUiTextStyle{}, _roCtx.m_pAssetManager);

        const ui::SUiRect oPlayRect = rLayout.AllocateSlot(core::math::Vec2(336.0f, 48.0f));
        bool bPlayPressed = false;
        if (pNav != nullptr)
        {
          bPlayPressed = pNav->Button(
              rLayout,
              kWidgetPlayButton,
              oPlayRect,
              "PLAY",
              ui::SUiWidgetVisualTheme{},
              true,
              _roCtx.m_pAssetManager);
        }
        else
        {
          rLayout.DrawPanel(oPlayRect, ui::SUiPanelStyle{});
        }

        const ui::SUiRect oQuitRect = rLayout.AllocateSlot(core::math::Vec2(336.0f, 48.0f));
        bool bQuitPressed = false;
        if (pNav != nullptr)
        {
          bQuitPressed = pNav->Button(
              rLayout,
              kWidgetQuitButton,
              oQuitRect,
              "QUIT",
              ui::SUiWidgetVisualTheme{},
              true,
              _roCtx.m_pAssetManager);
        }
        else
        {
          rLayout.DrawPanel(oQuitRect, ui::SUiPanelStyle{});
        }

        rLayout.EndContainer();

        if (bPlayPressed && _roCtx.m_pStateMachine != nullptr)
        {
          PlayOneShotClip(_roCtx, m_hUiConfirmClip, audio::EAudioBus::UI);
          _roCtx.m_pStateMachine->RequestTransition(game::EGameStateId::Gameplay);
        }
        else if (bQuitPressed)
        {
          m_bQuitRequested = true;
        }
      }
    }
    else
    {
      // Gameplay HUD panel (top-left, Safe Area aware).
      ui::SUiContainerDesc oHudBox{};
      oHudBox.m_eAxis = ui::EUiContainerAxis::Vertical;
      oHudBox.m_eAnchor = ui::EUiAnchor::TopLeft;
      oHudBox.m_v2Size = core::math::Vec2(300.0f, 92.0f);
      oHudBox.m_v2Offset = core::math::Vec2(16.0f, 16.0f);
      oHudBox.m_bDrawBackground = true;

      if (rLayout.BeginContainer(oHudBox))
      {
        const ui::SUiRect oSceneRect = rLayout.AllocateSlot(core::math::Vec2(276.0f, 28.0f));
        (void)rLayout.DrawTextUtf8(oSceneRect, m_sCurrentSceneId, ui::SUiTextStyle{}, _roCtx.m_pAssetManager);

        const ui::SUiRect oHintRect = rLayout.AllocateSlot(core::math::Vec2(276.0f, 28.0f));
        (void)rLayout.DrawTextUtf8(oHintRect, "WASD Move | E Warp", ui::SUiTextStyle{}, _roCtx.m_pAssetManager);
        rLayout.EndContainer();
      }

      if (eActiveState == game::EGameStateId::Paused)
      {
        ui::SUiContainerDesc oPauseBox{};
        oPauseBox.m_eAxis = ui::EUiContainerAxis::Vertical;
        oPauseBox.m_eAnchor = ui::EUiAnchor::Center;
        oPauseBox.m_v2Size = core::math::Vec2(300.0f, 140.0f);
        oPauseBox.m_bDrawBackground = true;

        if (rLayout.BeginContainer(oPauseBox))
        {
          const ui::SUiRect oPausedTitle = rLayout.AllocateSlot(core::math::Vec2(276.0f, 40.0f));
          (void)rLayout.DrawTextUtf8(oPausedTitle, "PAUSED", ui::SUiTextStyle{}, _roCtx.m_pAssetManager);

          const ui::SUiRect oResumeRect = rLayout.AllocateSlot(core::math::Vec2(276.0f, 48.0f));
          bool bResumePressed = false;
          if (pNav != nullptr)
          {
            bResumePressed = pNav->Button(
                rLayout,
                kWidgetResumeButton,
                oResumeRect,
                "RESUME",
                ui::SUiWidgetVisualTheme{},
                true,
                _roCtx.m_pAssetManager);
          }
          rLayout.EndContainer();

          if (bResumePressed && _roCtx.m_pStateMachine != nullptr)
          {
            _roCtx.m_pStateMachine->PopOverlayState();
          }
        }
      }
    }

    rLayout.EndCanvas();
  }

  rLayout.EndFrame();
  ++m_uHudRenderCount;
}

void CTemplateGameApp::OnSuspend(const game::SGameRuntimeContext& _roCtx) noexcept
{
  (void)_roCtx;
}

void CTemplateGameApp::OnResume(const game::SGameRuntimeContext& _roCtx) noexcept
{
  (void)_roCtx;
}

void CTemplateGameApp::OnFocusChanged(const game::SGameRuntimeContext& _roCtx, bool _bHasFocus) noexcept
{
  (void)_roCtx;
  (void)_bHasFocus;
}

void CTemplateGameApp::OnSurfaceLost(const game::SGameRuntimeContext& _roCtx) noexcept
{
  (void)_roCtx;
}

void CTemplateGameApp::OnSurfaceRecreated(
    const game::SGameRuntimeContext& _roCtx,
    uint32_t _uNewWidth,
    uint32_t _uNewHeight) noexcept
{
  (void)_roCtx;
  (void)_uNewWidth;
  (void)_uNewHeight;
}

void CTemplateGameApp::OnShutdown(const game::SGameRuntimeContext& _roCtx) noexcept
{
  ReleaseTransientAudioSources(_roCtx);
  m_hPlayerEntity = ecs::Entity::Invalid();
}

void CTemplateGameApp::TriggerWarpToArena() noexcept
{
  m_bPendingWarpToArena = true;
}

// ============================================================================
// States
// ============================================================================

void CTemplateGameApp::CMenuState::OnEnter(
    const game::SGameRuntimeContext& _roCtx,
    game::EGameStateId _ePreviousState)
{
  (void)_ePreviousState;
  if (_roCtx.m_pUiNavigator != nullptr)
  {
    _roCtx.m_pUiNavigator->SetFocusedWidget(kWidgetPlayButton);
  }
}

void CTemplateGameApp::CMenuState::OnExit(
    const game::SGameRuntimeContext& _roCtx,
    game::EGameStateId _eNextState) noexcept
{
  (void)_roCtx;
  (void)_eNextState;
}

void CTemplateGameApp::CMenuState::OnUpdate(
    const game::SGameRuntimeContext& _roCtx,
    float _fDeltaSeconds)
{
  (void)_fDeltaSeconds;
  if (m_pOwner == nullptr || _roCtx.m_pInputSystem == nullptr || _roCtx.m_pStateMachine == nullptr)
  {
    return;
  }

  if (_roCtx.m_pInputSystem->WasActionPressed(input::kActionUiConfirm))
  {
    m_pOwner->PlayOneShotClip(_roCtx, m_pOwner->m_hUiConfirmClip, audio::EAudioBus::UI);
    _roCtx.m_pStateMachine->RequestTransition(game::EGameStateId::Gameplay);
  }
}

void CTemplateGameApp::CGameplayState::OnEnter(
    const game::SGameRuntimeContext& _roCtx,
    game::EGameStateId _ePreviousState)
{
  (void)_ePreviousState;
  if (m_pOwner == nullptr)
  {
    return;
  }

  if (!m_pOwner->m_hPlayerEntity.IsValid() ||
      (_roCtx.m_pRegistry != nullptr && !_roCtx.m_pRegistry->IsAlive(m_pOwner->m_hPlayerEntity)))
  {
    (void)m_pOwner->SpawnPlayerPrefab(_roCtx);
  }
}

void CTemplateGameApp::CGameplayState::OnExit(
    const game::SGameRuntimeContext& _roCtx,
    game::EGameStateId _eNextState) noexcept
{
  (void)_roCtx;
  (void)_eNextState;
}

void CTemplateGameApp::CGameplayState::OnFixedUpdate(
    const game::SGameRuntimeContext& _roCtx,
    float _fFixedDeltaSeconds)
{
  if (m_pOwner == nullptr)
  {
    return;
  }

  if (_roCtx.m_pInputSystem != nullptr && _roCtx.m_pRegistry != nullptr &&
      m_pOwner->m_hPlayerEntity.IsValid() && _roCtx.m_pRegistry->IsAlive(m_pOwner->m_hPlayerEntity))
  {
    const core::math::Vec2 v2Move = _roCtx.m_pInputSystem->GetActionAxis2D(input::kActionMove);
    if (std::fabs(v2Move.m_fX) > 1.0e-4f || std::fabs(v2Move.m_fY) > 1.0e-4f)
    {
      const core::math::Vec3 v3Delta(
          v2Move.m_fX * m_pOwner->m_fMoveSpeed * _fFixedDeltaSeconds,
          0.0f,
          -v2Move.m_fY * m_pOwner->m_fMoveSpeed * _fFixedDeltaSeconds);
      (void)scene::CTransformHierarchy::TranslateLocal(*_roCtx.m_pRegistry, m_pOwner->m_hPlayerEntity, v3Delta);
      m_pOwner->m_oTransformHierarchy.UpdateWorldTransforms(*_roCtx.m_pRegistry);
    }

    const scene::Transform* pTr = _roCtx.m_pRegistry->TryGet<scene::Transform>(m_pOwner->m_hPlayerEntity);
    if (pTr != nullptr && pTr->m_v3LocalPosition.m_fX >= m_pOwner->m_fPortalTriggerX &&
        m_pOwner->m_sCurrentSceneId == kBootSceneId)
    {
      m_pOwner->m_bPendingWarpToArena = true;
    }
  }
}

void CTemplateGameApp::CGameplayState::OnUpdate(
    const game::SGameRuntimeContext& _roCtx,
    float _fDeltaSeconds)
{
  (void)_fDeltaSeconds;
  if (m_pOwner == nullptr)
  {
    return;
  }

  if (_roCtx.m_pInputSystem != nullptr)
  {
    if (_roCtx.m_pInputSystem->WasActionPressed(input::kActionPause) &&
        _roCtx.m_pStateMachine != nullptr)
    {
      _roCtx.m_pStateMachine->PushOverlayState(game::EGameStateId::Paused);
      return;
    }

    if (_roCtx.m_pInputSystem->WasActionPressed(input::kActionFire) ||
        _roCtx.m_pInputSystem->WasActionPressed(input::kActionJump))
    {
      m_pOwner->PlayOneShotClip(_roCtx, m_pOwner->m_hUiConfirmClip, audio::EAudioBus::SFX);
      if (_roCtx.m_pPersistentStore != nullptr)
      {
        const int64_t iTriggers = _roCtx.m_pPersistentStore->GetInt64("action_triggers", 0) + 1;
        _roCtx.m_pPersistentStore->SetInt64("action_triggers", iTriggers);
      }
    }

    if (_roCtx.m_pInputSystem->WasActionPressed(input::kActionInteract))
    {
      m_pOwner->m_bPendingWarpToArena = true;
    }
  }

  if (m_pOwner->m_bPendingWarpToArena)
  {
    m_pOwner->ExecuteWarpToArena(_roCtx);
  }
}

void CTemplateGameApp::CPausedState::OnEnter(
    const game::SGameRuntimeContext& _roCtx,
    game::EGameStateId _ePreviousState)
{
  (void)_ePreviousState;
  if (_roCtx.m_pUiNavigator != nullptr)
  {
    _roCtx.m_pUiNavigator->SetFocusedWidget(kWidgetResumeButton);
  }
}

void CTemplateGameApp::CPausedState::OnExit(
    const game::SGameRuntimeContext& _roCtx,
    game::EGameStateId _eNextState) noexcept
{
  (void)_roCtx;
  (void)_eNextState;
}

void CTemplateGameApp::CPausedState::OnUpdate(
    const game::SGameRuntimeContext& _roCtx,
    float _fDeltaSeconds)
{
  (void)_fDeltaSeconds;
  if (_roCtx.m_pInputSystem == nullptr || _roCtx.m_pStateMachine == nullptr)
  {
    return;
  }

  if (_roCtx.m_pInputSystem->WasActionPressed(input::kActionUiCancel) ||
      _roCtx.m_pInputSystem->WasActionPressed(input::kActionPause))
  {
    _roCtx.m_pStateMachine->PopOverlayState();
  }
}

std::unique_ptr<game::IGameApp> CreateTemplateGameApp()
{
  return std::make_unique<CTemplateGameApp>();
}

} // namespace template_game
