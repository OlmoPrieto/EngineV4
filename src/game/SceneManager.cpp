#include "game/SceneManager.h"

#include "assets/AssetManager.h"
#include "assets/AssetTypes.h"
#include "assets/MaterialAsset.h"
#include "assets/MeshAsset.h"
#include "assets/TextureAsset.h"
#include "audio/AudioEcsSystem.h"
#include "audio/AudioTypes.h"
#include "audio/IAudioBackend.h"
#include "ecs/CommandBuffer.h"
#include "physics/PhysicsWorld.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemComponent.h"
#include "scene/PrefabAsset.h"
#include "scene/Transform.h"
#include "ui/UiFontAsset.h"
#include "ui/UiLayout.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>

namespace game
{

namespace
{

constexpr std::string_view kCookedSceneExtension = ".sceneb";

[[nodiscard]] bool EndsWithCaseInsensitive(
    std::string_view _svText,
    std::string_view _svSuffix) noexcept
{
  if (_svText.size() < _svSuffix.size())
  {
    return false;
  }

  const size_t uOffset = _svText.size() - _svSuffix.size();
  for (size_t uIndex = 0u; uIndex < _svSuffix.size(); ++uIndex)
  {
    const unsigned char cA = static_cast<unsigned char>(_svText[uOffset + uIndex]);
    const unsigned char cB = static_cast<unsigned char>(_svSuffix[uIndex]);
    if (std::tolower(cA) != std::tolower(cB))
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] const SGameSceneCatalogEntry* FindCatalogScene(
    const SGameManifest* _pManifest,
    std::string_view _svSceneIdOrVirtualPath) noexcept
{
  if ((_pManifest == nullptr) || _svSceneIdOrVirtualPath.empty())
  {
    return nullptr;
  }

  const uint64_t uQueryHash = HashSceneId(_svSceneIdOrVirtualPath);
  for (const SGameSceneCatalogEntry& rEntry : _pManifest->m_vctScenes)
  {
    if (rEntry.m_sSceneId == _svSceneIdOrVirtualPath)
    {
      return &rEntry;
    }
    if ((rEntry.m_uSceneIdHash != 0ull) &&
        (rEntry.m_uSceneIdHash == uQueryHash) &&
        rEntry.m_sSceneId.empty())
    {
      return &rEntry;
    }
  }

  for (const SGameSceneCatalogEntry& rEntry : _pManifest->m_vctScenes)
  {
    if (rEntry.m_sVirtualPath == _svSceneIdOrVirtualPath)
    {
      return &rEntry;
    }
  }

  return nullptr;
}

[[nodiscard]] bool DispatchTypedPreloadAsync(
    assets::CAssetManager& _rAssetManager,
    std::string_view _svVirtualPath,
    assets::AssetID& _ruOutAssetId)
{
  _ruOutAssetId = assets::kInvalidAssetID;
  if (_svVirtualPath.empty())
  {
    return false;
  }

  const std::string sExt = assets::ExtractAssetExtension(_svVirtualPath);
  if (sExt.empty())
  {
    return false;
  }

  const assets::AssetTypeId uTypeId = _rAssetManager.GetLoaderAssetType(sExt);
  if (uTypeId == assets::kInvalidAssetTypeId)
  {
    return false;
  }

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  bool bDispatched = false;

  if (uTypeId == assets::AssetType<assets::MeshAsset>::Id())
  {
    const auto hHandle = _rAssetManager.LoadAsync<assets::MeshAsset>(_svVirtualPath, &eStatus);
    bDispatched = hHandle.IsValid() && (eStatus == assets::EAssetLoadStatus::Success);
  }
  else if (uTypeId == assets::AssetType<assets::MaterialAsset>::Id())
  {
    const auto hHandle = _rAssetManager.LoadAsync<assets::MaterialAsset>(_svVirtualPath, &eStatus);
    bDispatched = hHandle.IsValid() && (eStatus == assets::EAssetLoadStatus::Success);
  }
  else if (uTypeId == assets::AssetType<assets::TextureAsset>::Id())
  {
    const auto hHandle = _rAssetManager.LoadAsync<assets::TextureAsset>(_svVirtualPath, &eStatus);
    bDispatched = hHandle.IsValid() && (eStatus == assets::EAssetLoadStatus::Success);
  }
  else if (uTypeId == assets::AssetType<psy::CParticleSystemAsset>::Id())
  {
    const auto hHandle = _rAssetManager.LoadAsync<psy::CParticleSystemAsset>(_svVirtualPath, &eStatus);
    bDispatched = hHandle.IsValid() && (eStatus == assets::EAssetLoadStatus::Success);
  }
  else if (uTypeId == assets::AssetType<scene::CPrefabAsset>::Id())
  {
    const auto hHandle = _rAssetManager.LoadAsync<scene::CPrefabAsset>(_svVirtualPath, &eStatus);
    bDispatched = hHandle.IsValid() && (eStatus == assets::EAssetLoadStatus::Success);
  }
  else if (uTypeId == assets::AssetType<ui::CUiFontAsset>::Id())
  {
    const auto hHandle = _rAssetManager.LoadAsync<ui::CUiFontAsset>(_svVirtualPath, &eStatus);
    bDispatched = hHandle.IsValid() && (eStatus == assets::EAssetLoadStatus::Success);
  }
  else if (uTypeId == assets::AssetType<audio::AudioClipAsset>::Id())
  {
    const auto hHandle = _rAssetManager.LoadAsync<audio::AudioClipAsset>(_svVirtualPath, &eStatus);
    bDispatched = hHandle.IsValid() && (eStatus == assets::EAssetLoadStatus::Success);
  }

  if (bDispatched)
  {
    _ruOutAssetId = assets::HashAssetPath(_svVirtualPath);
  }
  return bDispatched;
}

} // namespace

std::string CSceneManager::MakeCookedSceneVirtualPath(std::string_view _svSceneVirtualPath)
{
  if (_svSceneVirtualPath.empty())
  {
    return {};
  }

  if (EndsWithCaseInsensitive(_svSceneVirtualPath, kCookedSceneExtension))
  {
    return std::string(_svSceneVirtualPath);
  }

  if (EndsWithCaseInsensitive(_svSceneVirtualPath, scene::kSceneFileExtension))
  {
    std::string sCooked(_svSceneVirtualPath.substr(
        0u,
        _svSceneVirtualPath.size() - scene::kSceneFileExtension.size()));
    sCooked.append(kCookedSceneExtension);
    return sCooked;
  }

  const size_t uLastSlash = _svSceneVirtualPath.find_last_of("/\\");
  const size_t uLastDot = _svSceneVirtualPath.find_last_of('.');
  if ((uLastDot != std::string_view::npos) &&
      ((uLastSlash == std::string_view::npos) || (uLastDot > uLastSlash)))
  {
    std::string sCooked(_svSceneVirtualPath.substr(0u, uLastDot));
    sCooked.append(kCookedSceneExtension);
    return sCooked;
  }

  std::string sCooked(_svSceneVirtualPath);
  sCooked.append(kCookedSceneExtension);
  return sCooked;
}

void CSceneManager::UnloadActiveScene(const SGameRuntimeContext& _roCtx) noexcept
{
  // Strict dependency teardown order:
  // 1. Level-scoped audio voices (ECS-tracked + direct backend level sources).
  uint32_t uStoppedVoices = 0u;
  if (_roCtx.m_pAudioEcsSystem != nullptr)
  {
    if (_roCtx.m_pRegistry != nullptr)
    {
      uStoppedVoices += _roCtx.m_pAudioEcsSystem->StopAllLevelVoices(*_roCtx.m_pRegistry, false);
    }
    else
    {
      uStoppedVoices += _roCtx.m_pAudioEcsSystem->ReleaseAllTrackedVoices();
    }
  }
  if (_roCtx.m_pAudioBackend != nullptr)
  {
    uStoppedVoices += _roCtx.m_pAudioBackend->StopLevelSources(true);
  }
  m_oStats.m_uLastStoppedLevelVoices = uStoppedVoices;

  // 2. Active PSY particle runtime instances.
  uint32_t uReleasedParticles = 0u;
  if (_roCtx.m_pPsyEcsSystem != nullptr)
  {
    psy::CParticleSystemPool& rPool = _roCtx.m_pPsyEcsSystem->GetPool();
    uReleasedParticles = rPool.ActiveCount();
    rPool.ClearActive();
  }
  m_oStats.m_uLastReleasedParticleInstances = uReleasedParticles;

  // 3. Physics rigid bodies & broadphase proxies.
  uint32_t uClearedBodies = 0u;
  if (_roCtx.m_pPhysicsWorld != nullptr)
  {
    uClearedBodies = _roCtx.m_pPhysicsWorld->GetBodyCount();
    _roCtx.m_pPhysicsWorld->Clear();
  }
  m_oStats.m_uLastClearedPhysicsBodies = uClearedBodies;

  // 4. Deferred ECS command buffer & entity registry.
  if (_roCtx.m_pMainCommandBuffer != nullptr)
  {
    _roCtx.m_pMainCommandBuffer->Clear();
  }

  uint32_t uUnloadedEntities = 0u;
  if (_roCtx.m_pRegistry != nullptr)
  {
    uUnloadedEntities = _roCtx.m_pRegistry->AliveCount();
    _roCtx.m_pRegistry->Clear();
  }
  m_oStats.m_uLastUnloadedEntities = uUnloadedEntities;

  m_sActiveSceneId.clear();
  m_sActiveSceneVirtualPath.clear();
}

bool CSceneManager::LoadSceneImmediate(
    const SGameRuntimeContext& _roCtx,
    std::string_view _svSceneIdOrVirtualPath,
    std::string* _pOutError)
{
  m_sPendingTarget.clear();
  m_sPendingResolvedId.clear();
  m_sPendingVirtualPath.clear();
  m_vctPendingPreloadPaths.clear();
  m_vctPendingPreloadIds.clear();
  m_sLastError.clear();

  std::string sResolvedId{};
  std::string sVirtualPath{};
  std::vector<std::string> vctPreloadAssets{};
  if (!ResolveSceneTarget(_svSceneIdOrVirtualPath, sResolvedId, sVirtualPath, vctPreloadAssets))
  {
    m_ePhase = ESceneLoadPhase::Failed;
    m_fProgress01 = 0.0f;
    m_sLastError = "CSceneManager::LoadSceneImmediate: Invalid or empty scene target.";
    if (_pOutError != nullptr)
    {
      *_pOutError = m_sLastError;
    }
    return false;
  }

  m_ePhase = ESceneLoadPhase::UnloadingPrevious;
  m_fProgress01 = 0.0f;
  UnloadActiveScene(_roCtx);

  m_ePhase = ESceneLoadPhase::DeserializingScene;
  m_fProgress01 = 0.5f;

  std::string sError{};
  if (!ExecuteSceneDeserialize(_roCtx, sResolvedId, sVirtualPath, &sError))
  {
    m_ePhase = ESceneLoadPhase::Failed;
    m_fProgress01 = 0.0f;
    m_sLastError = sError;
    if (_pOutError != nullptr)
    {
      *_pOutError = sError;
    }
    return false;
  }

  m_ePhase = ESceneLoadPhase::FinalizingSubsystems;
  m_fProgress01 = 1.0f;
  m_ePhase = ESceneLoadPhase::Idle;
  return true;
}

bool CSceneManager::RequestSceneTransitionAsync(
    std::string_view _svSceneIdOrVirtualPath,
    EGameStateId _ePostLoadGameState)
{
  m_sLastError.clear();

  std::string sResolvedId{};
  std::string sVirtualPath{};
  std::vector<std::string> vctPreloadAssets{};
  if (!ResolveSceneTarget(_svSceneIdOrVirtualPath, sResolvedId, sVirtualPath, vctPreloadAssets))
  {
    m_ePhase = ESceneLoadPhase::Failed;
    m_fProgress01 = 0.0f;
    m_sLastError = "CSceneManager::RequestSceneTransitionAsync: Invalid or empty scene target.";
    return false;
  }

  m_sPendingTarget = std::string(_svSceneIdOrVirtualPath);
  m_sPendingResolvedId = std::move(sResolvedId);
  m_sPendingVirtualPath = std::move(sVirtualPath);
  m_vctPendingPreloadPaths = std::move(vctPreloadAssets);
  m_vctPendingPreloadIds.clear();
  m_ePostLoadState = _ePostLoadGameState;
  m_ePhase = ESceneLoadPhase::UnloadingPrevious;
  m_fProgress01 = 0.0f;
  return true;
}

bool CSceneManager::UpdateAsyncTransition(
    const SGameRuntimeContext& _roCtx,
    float _fDeltaSeconds)
{
  (void)_fDeltaSeconds;

  if (!IsTransitionInProgress())
  {
    return false;
  }

  switch (m_ePhase)
  {
    case ESceneLoadPhase::UnloadingPrevious:
    {
#if !defined(ENGINE_SCENEMANAGER_NO_STATEMACHINE_IMPL)
      if (_roCtx.m_pStateMachine != nullptr)
      {
        _roCtx.m_pStateMachine->RequestTransition(EGameStateId::Loading);
      }
#endif

      UnloadActiveScene(_roCtx);

      m_vctPendingPreloadIds.clear();
      if ((_roCtx.m_pAssetManager != nullptr) && !m_vctPendingPreloadPaths.empty())
      {
        m_vctPendingPreloadIds.reserve(m_vctPendingPreloadPaths.size());
        for (const std::string& rPreloadPath : m_vctPendingPreloadPaths)
        {
          assets::AssetID uAssetId = assets::kInvalidAssetID;
          if (DispatchTypedPreloadAsync(*_roCtx.m_pAssetManager, rPreloadPath, uAssetId) &&
              (uAssetId != assets::kInvalidAssetID))
          {
            m_vctPendingPreloadIds.push_back(uAssetId);
          }
        }
      }

      if ((_roCtx.m_pAssetManager != nullptr) && !m_vctPendingPreloadIds.empty())
      {
        m_ePhase = ESceneLoadPhase::PreloadingAssetsAsync;
        m_fProgress01 = 0.10f;
      }
      else
      {
        m_ePhase = ESceneLoadPhase::DeserializingScene;
        m_fProgress01 = 0.50f;
      }
      return true;
    }

    case ESceneLoadPhase::PreloadingAssetsAsync:
    {
      if (_roCtx.m_pAssetManager == nullptr)
      {
        m_ePhase = ESceneLoadPhase::DeserializingScene;
        m_fProgress01 = 0.75f;
        return true;
      }

      const uint32_t uUploadBudget =
          (m_oConfig.m_uMaxGpuUploadsPerFrame > 0u) ? m_oConfig.m_uMaxGpuUploadsPerFrame : 1u;
      (void)_roCtx.m_pAssetManager->FlushPendingUploads(uUploadBudget);

      uint32_t uLoadedCount = 0u;
      for (const assets::AssetID uAssetId : m_vctPendingPreloadIds)
      {
        if (_roCtx.m_pAssetManager->IsLoaded(uAssetId))
        {
          ++uLoadedCount;
        }
      }

      const uint32_t uTotalCount = static_cast<uint32_t>(m_vctPendingPreloadIds.size());
      const float fPreloadRatio =
          (uTotalCount > 0u)
              ? (static_cast<float>(uLoadedCount) / static_cast<float>(uTotalCount))
              : 1.0f;
      m_fProgress01 = std::clamp(0.10f + (0.60f * fPreloadRatio), 0.10f, 0.70f);

      const bool bAllLoaded = (uLoadedCount == uTotalCount);
      const bool bQueueDrained = (_roCtx.m_pAssetManager->PendingAsyncCount() == 0u);
      if (bAllLoaded || bQueueDrained)
      {
        m_ePhase = ESceneLoadPhase::DeserializingScene;
        m_fProgress01 = 0.75f;
      }
      return true;
    }

    case ESceneLoadPhase::DeserializingScene:
    {
      std::string sError{};
      if (!ExecuteSceneDeserialize(_roCtx, m_sPendingResolvedId, m_sPendingVirtualPath, &sError))
      {
        m_ePhase = ESceneLoadPhase::Failed;
        m_fProgress01 = 0.0f;
        m_sLastError = sError;
        m_vctPendingPreloadPaths.clear();
        m_vctPendingPreloadIds.clear();
        return false;
      }

      m_ePhase = ESceneLoadPhase::FinalizingSubsystems;
      m_fProgress01 = 0.90f;
      return true;
    }

    case ESceneLoadPhase::FinalizingSubsystems:
    {
      if ((_roCtx.m_pAssetManager != nullptr) &&
          (_roCtx.m_pAssetManager->PendingUploadCount() > 0u))
      {
        const uint32_t uUploadBudget =
            (m_oConfig.m_uMaxGpuUploadsPerFrame > 0u) ? m_oConfig.m_uMaxGpuUploadsPerFrame : 8u;
        (void)_roCtx.m_pAssetManager->FlushPendingUploads(uUploadBudget);
      }

      m_sPendingTarget.clear();
      m_sPendingResolvedId.clear();
      m_sPendingVirtualPath.clear();
      m_vctPendingPreloadPaths.clear();
      m_vctPendingPreloadIds.clear();

      m_fProgress01 = 1.0f;
      m_ePhase = ESceneLoadPhase::Idle;

#if !defined(ENGINE_SCENEMANAGER_NO_STATEMACHINE_IMPL)
      if ((_roCtx.m_pStateMachine != nullptr) && (m_ePostLoadState != EGameStateId::None))
      {
        _roCtx.m_pStateMachine->RequestTransition(m_ePostLoadState);
      }
#endif
      return true;
    }

    case ESceneLoadPhase::Idle:
    case ESceneLoadPhase::Failed:
    default:
      return false;
  }
}

void CSceneManager::RenderLoadingScreenUI(const SGameRuntimeContext& _roCtx) const noexcept
{
  if (!m_oConfig.m_bRenderDefaultLoadingScreen ||
      !IsTransitionInProgress() ||
      (_roCtx.m_pUiLayout == nullptr))
  {
    return;
  }

  ui::CUiLayoutContext& rUi = *_roCtx.m_pUiLayout;

  // Full-screen dim backdrop.
  ui::SUiPanelStyle oBackdropStyle{};
  oBackdropStyle.m_oFillColor = render::Color{10, 12, 18, 225};
  oBackdropStyle.m_oBorderColor = render::Color{0, 0, 0, 0};
  oBackdropStyle.m_fCornerRadiusPx = 0.0f;
  oBackdropStyle.m_fBorderWidthPx = 0.0f;
  rUi.DrawPanel(rUi.GetViewportRect(), oBackdropStyle);

  // Centered loading card with title + progress bar.
  ui::SUiContainerDesc oCardDesc{};
  oCardDesc.m_eAxis = ui::EUiContainerAxis::Vertical;
  oCardDesc.m_eAnchor = ui::EUiAnchor::Center;
  oCardDesc.m_v2Size = core::math::Vec2(420.0f, 124.0f);
  oCardDesc.m_oPadding = ui::SUiMargins::Uniform(20.0f);
  oCardDesc.m_fItemSpacingPx = 14.0f;
  oCardDesc.m_bDrawBackground = true;
  oCardDesc.m_oBackgroundStyle.m_oFillColor = render::Color{22, 27, 38, 245};
  oCardDesc.m_oBackgroundStyle.m_oBorderColor = render::Color{96, 118, 156, 255};
  oCardDesc.m_oBackgroundStyle.m_fCornerRadiusPx = 8.0f;
  oCardDesc.m_oBackgroundStyle.m_fBorderWidthPx = 1.5f;

  if (!rUi.BeginContainer(oCardDesc))
  {
    return;
  }

  const ui::SUiRect oTitleRect = rUi.AllocateSlot(core::math::Vec2(380.0f, 32.0f));
  ui::SUiTextStyle oTitleStyle{};
  oTitleStyle.m_oColor = render::Color{240, 244, 250, 255};
  oTitleStyle.m_fFontSizePx = 22.0f;
  oTitleStyle.m_eAlign = ui::EUiTextAlign::Center;
  oTitleStyle.m_eVerticalAlign = ui::EUiTextVerticalAlign::Middle;

  const std::string_view svLabel =
      !m_sPendingResolvedId.empty() ? std::string_view(m_sPendingResolvedId) : std::string_view("Loading...");
  (void)rUi.DrawTextUtf8(oTitleRect, svLabel, oTitleStyle, _roCtx.m_pAssetManager);

  const ui::SUiRect oBarRect = rUi.AllocateSlot(core::math::Vec2(380.0f, 22.0f));
  ui::SUiPanelStyle oTrackStyle{};
  oTrackStyle.m_oFillColor = render::Color{38, 46, 62, 255};
  oTrackStyle.m_oBorderColor = render::Color{110, 130, 165, 255};
  oTrackStyle.m_fCornerRadiusPx = 4.0f;
  oTrackStyle.m_fBorderWidthPx = 1.0f;

  const float fClampedProgress = std::clamp(m_fProgress01, 0.0f, 1.0f);
  rUi.DrawProgressBar(oBarRect, fClampedProgress, oTrackStyle, render::Color{76, 175, 255, 255});

  rUi.EndContainer();
}

bool CSceneManager::ResolveSceneTarget(
    std::string_view _svSceneIdOrVirtualPath,
    std::string& _rsOutSceneId,
    std::string& _rsOutVirtualPath,
    std::vector<std::string>& _rvctOutPreloadAssets) const
{
  _rsOutSceneId.clear();
  _rsOutVirtualPath.clear();
  _rvctOutPreloadAssets.clear();

  if (_svSceneIdOrVirtualPath.empty())
  {
    return false;
  }

  const SGameSceneCatalogEntry* pEntry = FindCatalogScene(m_pManifest, _svSceneIdOrVirtualPath);
  if (pEntry != nullptr)
  {
    if (pEntry->m_sVirtualPath.empty())
    {
      return false;
    }
    _rsOutSceneId = !pEntry->m_sSceneId.empty()
                        ? pEntry->m_sSceneId
                        : std::string(_svSceneIdOrVirtualPath);
    _rsOutVirtualPath = pEntry->m_sVirtualPath;
    _rvctOutPreloadAssets = pEntry->m_vctPreloadAssets;
    return true;
  }

  _rsOutSceneId = std::string(_svSceneIdOrVirtualPath);
  _rsOutVirtualPath = std::string(_svSceneIdOrVirtualPath);
  return true;
}

bool CSceneManager::ExecuteSceneDeserialize(
    const SGameRuntimeContext& _roCtx,
    std::string_view _svSceneId,
    std::string_view _svVirtualPath,
    std::string* _pOutError)
{
  if (_roCtx.m_pRegistry == nullptr)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "CSceneManager::ExecuteSceneDeserialize: CRegistry is null.";
    }
    return false;
  }

  if (_svVirtualPath.empty())
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "CSceneManager::ExecuteSceneDeserialize: Virtual path is empty.";
    }
    return false;
  }

  scene::SSceneDeserializeResult oResult{};
  std::string sError{};
  bool bLoaded = false;

  const bool bExplicitCooked = EndsWithCaseInsensitive(_svVirtualPath, kCookedSceneExtension);

  if ((m_pBinaryHook != nullptr) && (m_oConfig.m_bPreferCookedBinaryScenes || bExplicitCooked))
  {
    const std::string sCookedPath = MakeCookedSceneVirtualPath(_svVirtualPath);
    if (m_pBinaryHook->CanLoadCookedScene(sCookedPath, _roCtx.m_pAssetManager))
    {
      if (!m_pBinaryHook->DeserializeCookedScene(
              sCookedPath,
              *_roCtx.m_pRegistry,
              _roCtx.m_pAssetManager,
              &oResult,
              &sError))
      {
        if (_pOutError != nullptr)
        {
          *_pOutError = !sError.empty()
                            ? sError
                            : "CSceneManager: ISceneBinaryLoaderHook failed to deserialize cooked scene.";
        }
        return false;
      }
      bLoaded = true;
    }
    else if (bExplicitCooked)
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "CSceneManager: Cooked scene not found by ISceneBinaryLoaderHook.";
      }
      return false;
    }
  }
  else if (bExplicitCooked)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "CSceneManager: Cannot load .sceneb without ISceneBinaryLoaderHook.";
    }
    return false;
  }

  if (!bLoaded)
  {
    const std::string sResolvedPath =
        (_roCtx.m_pAssetManager != nullptr)
            ? _roCtx.m_pAssetManager->ResolvePath(_svVirtualPath)
            : std::string(_svVirtualPath);

    scene::SSceneDeserializeOptions oOptions{};
    oOptions.m_pAssetManager = _roCtx.m_pAssetManager;
    oOptions.m_bLoadReferencedAssets = (_roCtx.m_pAssetManager != nullptr);
    oOptions.m_bFailOnMissingAssets = false;
    oOptions.m_bClearRegistryBeforeLoad = true;
    oOptions.m_bUpdateWorldTransforms = true;
    oOptions.m_bPreserveRuntimeHandles = false;

    if (!scene::CSceneSerializer::LoadFromFile(
            sResolvedPath,
            *_roCtx.m_pRegistry,
            oOptions,
            &oResult,
            &sError))
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = !sError.empty()
                          ? sError
                          : "CSceneManager: Failed to load JSON .scene file.";
      }
      return false;
    }
  }

  m_sActiveSceneId = std::string(_svSceneId);
  m_sActiveSceneVirtualPath = std::string(_svVirtualPath);
  m_oStats.m_uLastLoadedEntities = _roCtx.m_pRegistry->AliveCount();
  m_oStats.m_uCompletedTransitions += 1u;
  m_sLastError.clear();
  return true;
}

} // namespace game
