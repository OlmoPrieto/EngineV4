#include "game/IGameApp.h"

#include "assets/AssetManager.h"
#include "audio/IAudioBackend.h"
#include "input/InputSystem.h"
#include "input/UserSettingsStorage.h"
#include "scene/SceneSerializer.h"

#include <cmath>
#include <filesystem>
#include <system_error>

namespace game
{

namespace
{

void SetHostError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_svMessage.begin(), _svMessage.end());
  }
}

std::filesystem::path ResolveAgainstProjectRoot(
    std::string_view _svProjectRoot,
    std::string_view _svRelativeOrAbsolutePath)
{
  const std::filesystem::path oInputPath(_svRelativeOrAbsolutePath);
  if (_svProjectRoot.empty() || oInputPath.is_absolute())
  {
    return oInputPath;
  }

  return std::filesystem::path(_svProjectRoot) / oInputPath;
}

bool FileExistsNoThrow(const std::filesystem::path& _roPath) noexcept
{
  std::error_code oEc;
  return std::filesystem::is_regular_file(_roPath, oEc) && !oEc;
}

bool DirectoryExistsNoThrow(const std::filesystem::path& _roPath) noexcept
{
  std::error_code oEc;
  return std::filesystem::is_directory(_roPath, oEc) && !oEc;
}

} // namespace

CGameAppHost::~CGameAppHost() noexcept
{
  if (m_bInitialized)
  {
    ShutdownStandalone();
  }
}

void CGameAppHost::SetGameApp(std::unique_ptr<IGameApp> _pOwnedApp) noexcept
{
  m_pOwnedApp = std::move(_pOwnedApp);
  m_pActiveApp = m_pOwnedApp.get();
}

void CGameAppHost::SetExternalGameApp(IGameApp* _pNonOwningApp) noexcept
{
  m_pOwnedApp.reset();
  m_pActiveApp = _pNonOwningApp;
}

void CGameAppHost::SetManifest(const SGameManifest& _roManifest)
{
  m_oManifest = _roManifest;
  m_oSceneManager.BindManifest(&m_oManifest);
}

bool CGameAppHost::InitializeStandalone(
    const SGameAppHostConfig& _roConfig,
    const SGameRuntimeContext& _roExternalServices,
    std::string* _pOutError)
{
  if (m_bInitialized)
  {
    SetHostError(_pOutError, "CGameAppHost is already initialized.");
    return false;
  }

  if (m_pActiveApp == nullptr)
  {
    SetHostError(_pOutError, "CGameAppHost has no IGameApp instance bound.");
    return false;
  }

  m_oConfig = _roConfig;

  if (!m_oConfig.m_sManifestPath.empty())
  {
    const std::filesystem::path oManifestPath = ResolveAgainstProjectRoot(
        m_oConfig.m_sProjectRootDirectory,
        m_oConfig.m_sManifestPath);

    SGameManifest oLoadedManifest{};
    if (!CGameManifestLoader::LoadFromFile(oManifestPath.string(), oLoadedManifest, _pOutError))
    {
      return false;
    }

    m_oManifest = std::move(oLoadedManifest);
  }
  else
  {
    if (!m_oManifest.IsValid(_pOutError))
    {
      return false;
    }
  }

  m_oSceneManager.BindManifest(&m_oManifest);

  m_oRuntimeContext = _roExternalServices;
  m_oRuntimeContext.m_pManifest = &m_oManifest;
  m_oRuntimeContext.m_pSceneManager = &m_oSceneManager;
  m_oRuntimeContext.m_pStateMachine = &m_oStateMachine;
  m_oRuntimeContext.m_pPersistentStore = &m_oStateMachine.GetPersistentStore();
  m_oRuntimeContext.m_bIsPieSession = false;

  if (m_oRuntimeContext.m_uViewportWidth == 0u)
  {
    m_oRuntimeContext.m_uViewportWidth = m_oManifest.m_oWindow.m_uWidth;
  }
  if (m_oRuntimeContext.m_uViewportHeight == 0u)
  {
    m_oRuntimeContext.m_uViewportHeight = m_oManifest.m_oWindow.m_uHeight;
  }

  if (m_oRuntimeContext.m_pAssetManager != nullptr)
  {
    const std::filesystem::path oGameAssetsPath = ResolveAgainstProjectRoot(
        m_oConfig.m_sProjectRootDirectory,
        m_oManifest.m_sGameAssetsRoot);
    const std::filesystem::path oEngineAssetsPath = ResolveAgainstProjectRoot(
        m_oConfig.m_sProjectRootDirectory,
        m_oManifest.m_sEngineAssetsRoot);

    const bool bHasGameAssets =
        !m_oManifest.m_sGameAssetsRoot.empty() && DirectoryExistsNoThrow(oGameAssetsPath);
    const bool bHasEngineAssets =
        !m_oManifest.m_sEngineAssetsRoot.empty() && DirectoryExistsNoThrow(oEngineAssetsPath);

    if (bHasGameAssets)
    {
      m_oRuntimeContext.m_pAssetManager->SetAssetRoot(oGameAssetsPath.string());
      m_oRuntimeContext.m_pAssetManager->AddSearchRoot(oGameAssetsPath.string(), true);
    }
    if (bHasEngineAssets)
    {
      if (!bHasGameAssets)
      {
        m_oRuntimeContext.m_pAssetManager->SetAssetRoot(oEngineAssetsPath.string());
      }
      m_oRuntimeContext.m_pAssetManager->AddSearchRoot(oEngineAssetsPath.string(), false);
    }
  }

  if (m_oRuntimeContext.m_pInputSystem != nullptr)
  {
    if (!m_oRuntimeContext.m_pInputSystem->IsInitialized())
    {
      (void)m_oRuntimeContext.m_pInputSystem->Initialize();
    }

    if (!m_oManifest.m_sDefaultBindingsPath.empty())
    {
      const std::filesystem::path oBindingsPath = ResolveAgainstProjectRoot(
          m_oConfig.m_sProjectRootDirectory,
          m_oManifest.m_sDefaultBindingsPath);
      if (FileExistsNoThrow(oBindingsPath))
      {
        (void)input::CUserSettingsStorage::LoadInputBindingsFromFile(
            oBindingsPath.string(),
            *m_oRuntimeContext.m_pInputSystem,
            true,
            nullptr);
      }
    }
  }

  if (m_oRuntimeContext.m_pUserSettings != nullptr)
  {
    m_oRuntimeContext.m_pUserSettings->SetApplicationId(m_oManifest.m_sGameId);
    if (!m_oConfig.m_sUserSettingsOverrideDirectory.empty())
    {
      m_oRuntimeContext.m_pUserSettings->SetOverrideDirectory(m_oConfig.m_sUserSettingsOverrideDirectory);
    }

    if (m_oRuntimeContext.m_pUserSettings->LoadFromFile({}, false, nullptr) &&
        m_oRuntimeContext.m_pInputSystem != nullptr &&
        m_oRuntimeContext.m_pUserSettings->HasSection(input::kInputSettingsSectionName))
    {
      (void)m_oRuntimeContext.m_pUserSettings->ApplyInputBindings(
          *m_oRuntimeContext.m_pInputSystem,
          nullptr);
    }
  }

  if (m_oConfig.m_bAutoLoadBootScene && m_oRuntimeContext.m_pRegistry != nullptr)
  {
    const SGameSceneCatalogEntry* pBootEntry = m_oManifest.FindScene(m_oManifest.m_sBootSceneId);
    if (pBootEntry == nullptr)
    {
      SetHostError(_pOutError, "Boot scene '" + m_oManifest.m_sBootSceneId + "' not found in manifest.");
      return false;
    }

    std::filesystem::path oScenePath{};
    if (m_oRuntimeContext.m_pAssetManager != nullptr)
    {
      const std::string sResolved = m_oRuntimeContext.m_pAssetManager->ResolvePath(pBootEntry->m_sVirtualPath);
      if (!sResolved.empty() && FileExistsNoThrow(std::filesystem::path(sResolved)))
      {
        oScenePath = std::filesystem::path(sResolved);
      }
    }

    if (oScenePath.empty())
    {
      const std::filesystem::path oProjectRelative = ResolveAgainstProjectRoot(
          m_oConfig.m_sProjectRootDirectory,
          pBootEntry->m_sVirtualPath);
      if (FileExistsNoThrow(oProjectRelative))
      {
        oScenePath = oProjectRelative;
      }
    }

    if (!oScenePath.empty())
    {
      scene::SSceneDeserializeOptions oDeserOpts{};
      oDeserOpts.m_pAssetManager = m_oRuntimeContext.m_pAssetManager;
      oDeserOpts.m_bLoadReferencedAssets = (m_oRuntimeContext.m_pAssetManager != nullptr);
      oDeserOpts.m_bFailOnMissingAssets = false;
      oDeserOpts.m_bClearRegistryBeforeLoad = true;
      oDeserOpts.m_bUpdateWorldTransforms = true;

      scene::SSceneDeserializeResult oDeserResult{};
      if (!scene::CSceneSerializer::LoadFromFile(
              oScenePath.string(),
              *m_oRuntimeContext.m_pRegistry,
              oDeserOpts,
              &oDeserResult,
              _pOutError))
      {
        return false;
      }
    }
  }

  m_fFixedAccumulatorSeconds = 0.0f;
  m_bSuspended = false;
  m_bHasFocus = true;
  m_bHasSurface = true;

  if (!m_pActiveApp->OnInit(m_oRuntimeContext, _pOutError))
  {
    m_oStateMachine.ClearStates(&m_oRuntimeContext);
    m_bInitialized = false;
    return false;
  }

  (void)m_oStateMachine.ApplyPendingTransitions(m_oRuntimeContext);
  m_bInitialized = true;
  return true;
}

void CGameAppHost::TickStandaloneFrame(float _fDeltaSeconds)
{
  if (!m_bInitialized || m_pActiveApp == nullptr || m_bSuspended)
  {
    return;
  }

  float fClampedDt = _fDeltaSeconds;
  if (!std::isfinite(fClampedDt) || fClampedDt < 0.0f)
  {
    fClampedDt = 0.0f;
  }
  if (m_oConfig.m_fMaxFrameDeltaSeconds > 0.0f && fClampedDt > m_oConfig.m_fMaxFrameDeltaSeconds)
  {
    fClampedDt = m_oConfig.m_fMaxFrameDeltaSeconds;
  }

  if (m_oRuntimeContext.m_pInputSystem != nullptr && m_oRuntimeContext.m_pInputSystem->IsInitialized())
  {
    m_oRuntimeContext.m_pInputSystem->Update(fClampedDt);
  }

  const float fFixedDt = (std::isfinite(m_oManifest.m_oWindow.m_fFixedTimestepSeconds) &&
                          m_oManifest.m_oWindow.m_fFixedTimestepSeconds > 0.0f)
      ? m_oManifest.m_oWindow.m_fFixedTimestepSeconds
      : (1.0f / 60.0f);
  const uint32_t uMaxSteps = (m_oConfig.m_uMaxFixedSubSteps > 0u) ? m_oConfig.m_uMaxFixedSubSteps : 1u;

  m_fFixedAccumulatorSeconds += fClampedDt;
  uint32_t uSteps = 0u;
  while (m_fFixedAccumulatorSeconds >= fFixedDt && uSteps < uMaxSteps)
  {
    (void)m_oStateMachine.ApplyPendingTransitions(m_oRuntimeContext);
    m_pActiveApp->OnFixedUpdate(m_oRuntimeContext, fFixedDt);
    m_oStateMachine.FixedUpdate(m_oRuntimeContext, fFixedDt);
    m_fFixedAccumulatorSeconds -= fFixedDt;
    ++uSteps;
  }

  const float fMaxAccum = fFixedDt * static_cast<float>(uMaxSteps);
  if (m_fFixedAccumulatorSeconds > fMaxAccum)
  {
    m_fFixedAccumulatorSeconds = fMaxAccum;
  }

  (void)m_oStateMachine.ApplyPendingTransitions(m_oRuntimeContext);
  m_pActiveApp->OnUpdate(m_oRuntimeContext, fClampedDt);
  m_oStateMachine.Update(m_oRuntimeContext, fClampedDt);

  if (m_bHasSurface)
  {
    m_pActiveApp->OnRenderUI(m_oRuntimeContext);
    m_oStateMachine.RenderUI(m_oRuntimeContext);
  }
}

void CGameAppHost::NotifySuspend() noexcept
{
  if (!m_bInitialized || m_bSuspended)
  {
    return;
  }

  m_bSuspended = true;

  if (m_oRuntimeContext.m_pInputSystem != nullptr && m_oRuntimeContext.m_pInputSystem->IsInitialized())
  {
    m_oRuntimeContext.m_pInputSystem->OnFocusChanged(false);
  }

  if (m_oRuntimeContext.m_pAudioBackend != nullptr && m_oRuntimeContext.m_pAudioBackend->IsInitialized())
  {
    (void)m_oRuntimeContext.m_pAudioBackend->Suspend();
  }

  if (m_oConfig.m_bAutoSaveUserSettingsOnSuspendAndShutdown &&
      m_oRuntimeContext.m_pUserSettings != nullptr)
  {
    if (m_oRuntimeContext.m_pInputSystem != nullptr && m_oRuntimeContext.m_pInputSystem->IsInitialized())
    {
      (void)m_oRuntimeContext.m_pUserSettings->CaptureInputBindings(
          *m_oRuntimeContext.m_pInputSystem,
          nullptr);
    }
    (void)m_oRuntimeContext.m_pUserSettings->SaveToFile({}, true, nullptr);
  }

  if (m_pActiveApp != nullptr)
  {
    m_pActiveApp->OnSuspend(m_oRuntimeContext);
  }
}

void CGameAppHost::NotifyResume() noexcept
{
  if (!m_bInitialized || !m_bSuspended)
  {
    return;
  }

  m_bSuspended = false;
  m_fFixedAccumulatorSeconds = 0.0f;

  if (m_oRuntimeContext.m_pAudioBackend != nullptr && m_oRuntimeContext.m_pAudioBackend->IsInitialized())
  {
    (void)m_oRuntimeContext.m_pAudioBackend->Resume();
  }

  if (m_oRuntimeContext.m_pInputSystem != nullptr &&
      m_oRuntimeContext.m_pInputSystem->IsInitialized() &&
      m_bHasFocus)
  {
    m_oRuntimeContext.m_pInputSystem->OnFocusChanged(true);
  }

  if (m_pActiveApp != nullptr)
  {
    m_pActiveApp->OnResume(m_oRuntimeContext);
  }
}

void CGameAppHost::NotifyFocusChanged(bool _bHasFocus) noexcept
{
  if (!m_bInitialized || m_bHasFocus == _bHasFocus)
  {
    return;
  }

  m_bHasFocus = _bHasFocus;

  if (m_oRuntimeContext.m_pInputSystem != nullptr && m_oRuntimeContext.m_pInputSystem->IsInitialized())
  {
    m_oRuntimeContext.m_pInputSystem->OnFocusChanged(_bHasFocus);
  }

  if (m_pActiveApp != nullptr)
  {
    m_pActiveApp->OnFocusChanged(m_oRuntimeContext, _bHasFocus);
  }
}

void CGameAppHost::NotifySurfaceLost() noexcept
{
  if (!m_bInitialized || !m_bHasSurface)
  {
    return;
  }

  m_bHasSurface = false;
  if (m_pActiveApp != nullptr)
  {
    m_pActiveApp->OnSurfaceLost(m_oRuntimeContext);
  }
}

void CGameAppHost::NotifySurfaceRecreated(
    uint32_t _uNewWidth,
    uint32_t _uNewHeight,
    const render::SafeAreaInsets& _roSafeArea) noexcept
{
  if (!m_bInitialized)
  {
    return;
  }

  m_bHasSurface = true;
  if (_uNewWidth > 0u)
  {
    m_oRuntimeContext.m_uViewportWidth = _uNewWidth;
  }
  if (_uNewHeight > 0u)
  {
    m_oRuntimeContext.m_uViewportHeight = _uNewHeight;
  }
  m_oRuntimeContext.m_oSafeAreaInsets = _roSafeArea;

  if (m_pActiveApp != nullptr)
  {
    m_pActiveApp->OnSurfaceRecreated(
        m_oRuntimeContext,
        m_oRuntimeContext.m_uViewportWidth,
        m_oRuntimeContext.m_uViewportHeight);
  }
}

void CGameAppHost::ShutdownStandalone() noexcept
{
  if (!m_bInitialized)
  {
    return;
  }

  if (m_oConfig.m_bAutoSaveUserSettingsOnSuspendAndShutdown &&
      m_oRuntimeContext.m_pUserSettings != nullptr)
  {
    if (m_oRuntimeContext.m_pInputSystem != nullptr && m_oRuntimeContext.m_pInputSystem->IsInitialized())
    {
      (void)m_oRuntimeContext.m_pUserSettings->CaptureInputBindings(
          *m_oRuntimeContext.m_pInputSystem,
          nullptr);
    }
    (void)m_oRuntimeContext.m_pUserSettings->SaveToFile({}, true, nullptr);
  }

  m_oStateMachine.ClearStates(&m_oRuntimeContext);

  if (m_pActiveApp != nullptr)
  {
    m_pActiveApp->OnShutdown(m_oRuntimeContext);
  }

  m_fFixedAccumulatorSeconds = 0.0f;
  m_bInitialized = false;
  m_bSuspended = false;
  m_bHasFocus = true;
  m_bHasSurface = true;
}

bool CGameAppHost::OnPieStart(
    const editor::SPieGameContext& _roPieContext,
    std::string* _pOutError)
{
  if (m_pActiveApp == nullptr)
  {
    SetHostError(_pOutError, "CGameAppHost has no IGameApp instance bound for PIE.");
    return false;
  }

  if (m_bInitialized)
  {
    OnPieStop(_roPieContext);
  }

  m_oSceneManager.BindManifest(&m_oManifest);
  m_oRuntimeContext = BuildPieRuntimeContext(_roPieContext);
  m_fFixedAccumulatorSeconds = 0.0f;
  m_bSuspended = false;
  m_bHasFocus = true;
  m_bHasSurface = true;

  if (!m_pActiveApp->OnInit(m_oRuntimeContext, _pOutError))
  {
    m_oStateMachine.ClearStates(&m_oRuntimeContext);
    m_bInitialized = false;
    return false;
  }

  (void)m_oStateMachine.ApplyPendingTransitions(m_oRuntimeContext);
  m_bInitialized = true;
  return true;
}

void CGameAppHost::OnPieFixedUpdate(
    const editor::SPieGameContext& _roPieContext,
    float _fFixedDeltaSeconds)
{
  if (!m_bInitialized || m_pActiveApp == nullptr)
  {
    return;
  }

  m_oRuntimeContext = BuildPieRuntimeContext(_roPieContext);
  (void)m_oStateMachine.ApplyPendingTransitions(m_oRuntimeContext);
  m_pActiveApp->OnFixedUpdate(m_oRuntimeContext, _fFixedDeltaSeconds);
  m_oStateMachine.FixedUpdate(m_oRuntimeContext, _fFixedDeltaSeconds);
}

void CGameAppHost::OnPieUpdate(
    const editor::SPieGameContext& _roPieContext,
    float _fDeltaSeconds)
{
  if (!m_bInitialized || m_pActiveApp == nullptr)
  {
    return;
  }

  m_oRuntimeContext = BuildPieRuntimeContext(_roPieContext);
  (void)m_oStateMachine.ApplyPendingTransitions(m_oRuntimeContext);
  m_pActiveApp->OnUpdate(m_oRuntimeContext, _fDeltaSeconds);
  m_oStateMachine.Update(m_oRuntimeContext, _fDeltaSeconds);
}

void CGameAppHost::OnPieRenderUI(const editor::SPieGameContext& _roPieContext)
{
  if (!m_bInitialized || m_pActiveApp == nullptr)
  {
    return;
  }

  m_oRuntimeContext = BuildPieRuntimeContext(_roPieContext);
  m_pActiveApp->OnRenderUI(m_oRuntimeContext);
  m_oStateMachine.RenderUI(m_oRuntimeContext);
}

void CGameAppHost::OnPiePauseChanged(
    const editor::SPieGameContext& _roPieContext,
    bool _bPaused) noexcept
{
  if (!m_bInitialized || m_pActiveApp == nullptr)
  {
    return;
  }

  m_oRuntimeContext = BuildPieRuntimeContext(_roPieContext);
  m_bSuspended = _bPaused;
  if (_bPaused)
  {
    m_pActiveApp->OnSuspend(m_oRuntimeContext);
  }
  else
  {
    m_pActiveApp->OnResume(m_oRuntimeContext);
  }
}

void CGameAppHost::OnPieStop(const editor::SPieGameContext& _roPieContext) noexcept
{
  if (!m_bInitialized)
  {
    return;
  }

  m_oRuntimeContext = BuildPieRuntimeContext(_roPieContext);
  m_oStateMachine.ClearStates(&m_oRuntimeContext);

  if (m_pActiveApp != nullptr)
  {
    m_pActiveApp->OnShutdown(m_oRuntimeContext);
  }

  m_fFixedAccumulatorSeconds = 0.0f;
  m_bInitialized = false;
  m_bSuspended = false;
  m_bHasFocus = true;
  m_bHasSurface = true;
}

SGameRuntimeContext CGameAppHost::BuildPieRuntimeContext(
    const editor::SPieGameContext& _roPieContext) noexcept
{
  SGameRuntimeContext oCtx{};
  oCtx.m_pManifest = &m_oManifest;
  oCtx.m_pRegistry = _roPieContext.m_pRegistry;
  oCtx.m_pAssetManager = _roPieContext.m_oSubsystems.m_pAssetManager;
  oCtx.m_pPhysicsWorld = _roPieContext.m_oSubsystems.m_pPhysicsWorld;
  oCtx.m_pInputSystem = _roPieContext.m_oSubsystems.m_pInputSystem;
  oCtx.m_pAudioBackend = _roPieContext.m_oSubsystems.m_pAudioBackend;
  oCtx.m_pAudioEcsSystem = _roPieContext.m_oSubsystems.m_pAudioEcsSystem;
  oCtx.m_pPsyEcsSystem = _roPieContext.m_oSubsystems.m_pPsyEcsSystem;
  oCtx.m_pUiLayout = _roPieContext.m_oSubsystems.m_pUiLayout;
  oCtx.m_pUiNavigator = _roPieContext.m_oSubsystems.m_pUiNavigator;
  oCtx.m_pJobSystem = _roPieContext.m_oSubsystems.m_pJobSystem;
  oCtx.m_pSceneManager = &m_oSceneManager;
  oCtx.m_pStateMachine = &m_oStateMachine;
  oCtx.m_pPersistentStore = &m_oStateMachine.GetPersistentStore();
  oCtx.m_uViewportWidth = (_roPieContext.m_iViewportWidth > 0)
      ? static_cast<uint32_t>(_roPieContext.m_iViewportWidth)
      : 1280u;
  oCtx.m_uViewportHeight = (_roPieContext.m_iViewportHeight > 0)
      ? static_cast<uint32_t>(_roPieContext.m_iViewportHeight)
      : 720u;
  oCtx.m_oSafeAreaInsets = _roPieContext.m_oSafeAreaInsets;
  oCtx.m_bIsPieSession = true;
  return oCtx;
}

} // namespace game
