#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "audio/MiniaudioBackend.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/PieSession.h"
#include "game/GameManifest.h"
#include "game/GameStateMachine.h"
#include "game/IGameApp.h"
#include "input/InputSystem.h"
#include "input/UserSettingsStorage.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"
#include "scene/Transform.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace
{

class CScopedTempDir
{
public:
  explicit CScopedTempDir(std::string_view _svPrefix)
  {
    static std::atomic<uint64_t> s_uCounter{0ull};
    const auto uNow = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const uint64_t uId = ++s_uCounter;
    std::error_code oEc;
    const std::filesystem::path oBase = std::filesystem::temp_directory_path(oEc);
    m_oPath = oBase / (std::string(_svPrefix) + "_" + std::to_string(uNow) + "_" + std::to_string(uId));
    std::filesystem::create_directories(m_oPath, oEc);
  }

  ~CScopedTempDir() noexcept
  {
    std::error_code oEc;
    std::filesystem::remove_all(m_oPath, oEc);
  }

  [[nodiscard]] const std::filesystem::path& Path() const noexcept
  {
    return m_oPath;
  }

private:
  std::filesystem::path m_oPath{};
};

game::SGameManifest MakeSampleManifest()
{
  game::SGameManifest oManifest{};
  oManifest.m_uSchemaVersion = game::kGameManifestSchemaVersion;
  oManifest.m_sGameId = "f7_05a_test_game";
  oManifest.m_sGameTitle = "F7-05a Test Game";
  oManifest.m_sGameVersion = "1.2.3";
  oManifest.m_uSaveDataVersion = 4u;
  oManifest.m_sBootSceneId = "boot_scene";
  oManifest.m_sDefaultBindingsPath = "config/default_bindings.json";
  oManifest.m_sDefaultUiFontPath = "fonts/ui_default.font";
  oManifest.m_sEngineAssetsRoot = "assets";
  oManifest.m_sGameAssetsRoot = "game_assets";

  oManifest.m_oWindow.m_sTitle = "F7-05a Window";
  oManifest.m_oWindow.m_uWidth = 1920u;
  oManifest.m_oWindow.m_uHeight = 1080u;
  oManifest.m_oWindow.m_uTargetFps = 120u;
  oManifest.m_oWindow.m_fFixedTimestepSeconds = 1.0f / 60.0f;
  oManifest.m_oWindow.m_bVsync = false;
  oManifest.m_oWindow.m_bResizable = true;
  oManifest.m_oWindow.m_bFullscreen = false;
  oManifest.m_oWindow.m_sGraphicsPreset = "High";

  game::SGameSceneCatalogEntry oBoot{};
  oBoot.m_sSceneId = "boot_scene";
  oBoot.m_uSceneIdHash = game::HashSceneId(oBoot.m_sSceneId);
  oBoot.m_sVirtualPath = "scenes/boot_scene.scene";
  oBoot.m_sDisplayName = "Boot Scene";
  oBoot.m_vctPreloadAssets = {"materials/default.mat", "fonts/ui_default.font"};

  game::SGameSceneCatalogEntry oArena{};
  oArena.m_sSceneId = "level_01";
  oArena.m_uSceneIdHash = game::HashSceneId(oArena.m_sSceneId);
  oArena.m_sVirtualPath = "scenes/level_01.scene";
  oArena.m_sDisplayName = "Arena Level 01";
  oArena.m_vctPreloadAssets = {"meshes/player.glb"};

  oManifest.m_vctScenes.push_back(std::move(oBoot));
  oManifest.m_vctScenes.push_back(std::move(oArena));
  return oManifest;
}

class CRecordingState final : public game::IGameState
{
public:
  CRecordingState(game::EGameStateId _eId, std::vector<std::string>* _pLog)
      : m_eId(_eId)
      , m_pLog(_pLog)
  {
  }

  [[nodiscard]] game::EGameStateId GetStateId() const noexcept override
  {
    return m_eId;
  }

  void OnEnter(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _ePreviousState) override
  {
    (void)_roCtx;
    ++m_uEnterCount;
    m_eLastPrevious = _ePreviousState;
    if (m_pLog != nullptr)
    {
      m_pLog->push_back(std::string("Enter:") + std::string(game::GameStateIdToString(m_eId)));
    }
  }

  void OnExit(const game::SGameRuntimeContext& _roCtx, game::EGameStateId _eNextState) noexcept override
  {
    (void)_roCtx;
    ++m_uExitCount;
    m_eLastNext = _eNextState;
    if (m_pLog != nullptr)
    {
      m_pLog->push_back(std::string("Exit:") + std::string(game::GameStateIdToString(m_eId)));
    }
  }

  void OnFixedUpdate(const game::SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds) override
  {
    (void)_roCtx;
    (void)_fFixedDeltaSeconds;
    ++m_uFixedUpdateCount;
  }

  void OnUpdate(const game::SGameRuntimeContext& _roCtx, float _fDeltaSeconds) override
  {
    (void)_fDeltaSeconds;
    ++m_uUpdateCount;
    if (m_eAutoTransitionTarget != game::EGameStateId::None && _roCtx.m_pStateMachine != nullptr)
    {
      const game::EGameStateId eTarget = m_eAutoTransitionTarget;
      m_eAutoTransitionTarget = game::EGameStateId::None;
      _roCtx.m_pStateMachine->RequestTransition(eTarget);
    }
  }

  void OnRenderUI(const game::SGameRuntimeContext& _roCtx) override
  {
    (void)_roCtx;
    ++m_uRenderUiCount;
    if (m_pLog != nullptr)
    {
      m_pLog->push_back(std::string("UI:") + std::string(game::GameStateIdToString(m_eId)));
    }
  }

  game::EGameStateId m_eId = game::EGameStateId::None;
  std::vector<std::string>* m_pLog = nullptr;
  game::EGameStateId m_eLastPrevious = game::EGameStateId::None;
  game::EGameStateId m_eLastNext = game::EGameStateId::None;
  game::EGameStateId m_eAutoTransitionTarget = game::EGameStateId::None;
  uint32_t m_uEnterCount = 0u;
  uint32_t m_uExitCount = 0u;
  uint32_t m_uFixedUpdateCount = 0u;
  uint32_t m_uUpdateCount = 0u;
  uint32_t m_uRenderUiCount = 0u;
};

class CTestGameApp final : public game::IGameApp
{
public:
  CTestGameApp()
      : m_oMenuState(game::EGameStateId::Menu, &m_vctLog)
      , m_oLoadingState(game::EGameStateId::Loading, &m_vctLog)
      , m_oGameplayState(game::EGameStateId::Gameplay, &m_vctLog)
      , m_oPausedState(game::EGameStateId::Paused, &m_vctLog)
      , m_oGameOverState(game::EGameStateId::GameOver, &m_vctLog)
  {
  }

  [[nodiscard]] bool OnInit(
      const game::SGameRuntimeContext& _roCtx,
      std::string* _pOutError = nullptr) override
  {
    (void)_pOutError;
    ++m_uInitCount;
    m_bLastInitWasPie = _roCtx.m_bIsPieSession;
    m_uLastViewportWidth = _roCtx.m_uViewportWidth;
    m_uLastViewportHeight = _roCtx.m_uViewportHeight;

    if (_roCtx.m_pStateMachine != nullptr)
    {
      (void)_roCtx.m_pStateMachine->RegisterState(&m_oMenuState);
      (void)_roCtx.m_pStateMachine->RegisterState(&m_oLoadingState);
      (void)_roCtx.m_pStateMachine->RegisterState(&m_oGameplayState);
      (void)_roCtx.m_pStateMachine->RegisterState(&m_oPausedState);
      (void)_roCtx.m_pStateMachine->RegisterState(&m_oGameOverState);
      _roCtx.m_pStateMachine->RequestTransition(
          _roCtx.m_bIsPieSession ? game::EGameStateId::Gameplay : game::EGameStateId::Menu);
    }

    if (_roCtx.m_pPersistentStore != nullptr)
    {
      _roCtx.m_pPersistentStore->SetInt64("score", 100);
      _roCtx.m_pPersistentStore->SetString("player_name", "Hero");
    }

    return true;
  }

  void OnFixedUpdate(const game::SGameRuntimeContext& _roCtx, float _fFixedDeltaSeconds) override
  {
    ++m_uFixedUpdateCount;
    m_fAccumulatedFixedTime += _fFixedDeltaSeconds;

    if (_roCtx.m_bIsPieSession && _roCtx.m_pRegistry != nullptr && m_bSpawnPieEntityOnFixedUpdate)
    {
      m_bSpawnPieEntityOnFixedUpdate = false;
      const ecs::Entity hTemp = editor::CreateSceneEntity(*_roCtx.m_pRegistry, "PieTransientEntity");
      (void)hTemp;
    }
  }

  void OnUpdate(const game::SGameRuntimeContext& _roCtx, float _fDeltaSeconds) override
  {
    (void)_roCtx;
    ++m_uUpdateCount;
    m_fAccumulatedUpdateTime += _fDeltaSeconds;
  }

  void OnRenderUI(const game::SGameRuntimeContext& _roCtx) override
  {
    ++m_uRenderUiCount;
    m_uLastViewportWidth = _roCtx.m_uViewportWidth;
    m_uLastViewportHeight = _roCtx.m_uViewportHeight;
    m_oLastSafeArea = _roCtx.m_oSafeAreaInsets;
  }

  void OnSuspend(const game::SGameRuntimeContext& _roCtx) noexcept override
  {
    (void)_roCtx;
    ++m_uSuspendCount;
  }

  void OnResume(const game::SGameRuntimeContext& _roCtx) noexcept override
  {
    (void)_roCtx;
    ++m_uResumeCount;
  }

  void OnFocusChanged(const game::SGameRuntimeContext& _roCtx, bool _bHasFocus) noexcept override
  {
    (void)_roCtx;
    ++m_uFocusChangedCount;
    m_bLastFocus = _bHasFocus;
  }

  void OnSurfaceLost(const game::SGameRuntimeContext& _roCtx) noexcept override
  {
    (void)_roCtx;
    ++m_uSurfaceLostCount;
  }

  void OnSurfaceRecreated(
      const game::SGameRuntimeContext& _roCtx,
      uint32_t _uNewWidth,
      uint32_t _uNewHeight) noexcept override
  {
    (void)_roCtx;
    ++m_uSurfaceRecreatedCount;
    m_uLastViewportWidth = _uNewWidth;
    m_uLastViewportHeight = _uNewHeight;
  }

  void OnShutdown(const game::SGameRuntimeContext& _roCtx) noexcept override
  {
    (void)_roCtx;
    ++m_uShutdownCount;
  }

  std::vector<std::string> m_vctLog{};
  CRecordingState m_oMenuState;
  CRecordingState m_oLoadingState;
  CRecordingState m_oGameplayState;
  CRecordingState m_oPausedState;
  CRecordingState m_oGameOverState;

  uint32_t m_uInitCount = 0u;
  uint32_t m_uFixedUpdateCount = 0u;
  uint32_t m_uUpdateCount = 0u;
  uint32_t m_uRenderUiCount = 0u;
  uint32_t m_uSuspendCount = 0u;
  uint32_t m_uResumeCount = 0u;
  uint32_t m_uFocusChangedCount = 0u;
  uint32_t m_uSurfaceLostCount = 0u;
  uint32_t m_uSurfaceRecreatedCount = 0u;
  uint32_t m_uShutdownCount = 0u;

  float m_fAccumulatedFixedTime = 0.0f;
  float m_fAccumulatedUpdateTime = 0.0f;
  uint32_t m_uLastViewportWidth = 0u;
  uint32_t m_uLastViewportHeight = 0u;
  render::SafeAreaInsets m_oLastSafeArea{};
  bool m_bLastInitWasPie = false;
  bool m_bLastFocus = true;
  bool m_bSpawnPieEntityOnFixedUpdate = false;
};

} // namespace

TEST_CASE("F7_05a GameManifest JSON round-trip and validation", "[F7_05a][game][manifest]")
{
  REQUIRE(game::HashSceneId("") == 0ull);
  REQUIRE(game::HashSceneId("boot_scene") != 0ull);
  REQUIRE(game::HashSceneId("boot_scene") == game::HashSceneId("boot_scene"));
  REQUIRE(game::HashSceneId("boot_scene") != game::HashSceneId("level_01"));

  const game::SGameManifest oSource = MakeSampleManifest();
  std::string sError;
  REQUIRE(oSource.IsValid(&sError));

  CScopedTempDir oTempDir("enginev4_f7_05a_manifest");
  const std::filesystem::path oManifestPath = oTempDir.Path() / "game.json";

  REQUIRE(game::CGameManifestLoader::SaveToFile(oManifestPath.string(), oSource, true, &sError));

  game::SGameManifest oLoaded{};
  REQUIRE(game::CGameManifestLoader::LoadFromFile(oManifestPath.string(), oLoaded, &sError));
  REQUIRE(oLoaded.m_uSchemaVersion == oSource.m_uSchemaVersion);
  REQUIRE(oLoaded.m_sGameId == oSource.m_sGameId);
  REQUIRE(oLoaded.m_sGameTitle == oSource.m_sGameTitle);
  REQUIRE(oLoaded.m_sGameVersion == oSource.m_sGameVersion);
  REQUIRE(oLoaded.m_uSaveDataVersion == oSource.m_uSaveDataVersion);
  REQUIRE(oLoaded.m_sBootSceneId == oSource.m_sBootSceneId);
  REQUIRE(oLoaded.m_sDefaultBindingsPath == oSource.m_sDefaultBindingsPath);
  REQUIRE(oLoaded.m_sDefaultUiFontPath == oSource.m_sDefaultUiFontPath);
  REQUIRE(oLoaded.m_sEngineAssetsRoot == oSource.m_sEngineAssetsRoot);
  REQUIRE(oLoaded.m_sGameAssetsRoot == oSource.m_sGameAssetsRoot);

  REQUIRE(oLoaded.m_oWindow.m_sTitle == oSource.m_oWindow.m_sTitle);
  REQUIRE(oLoaded.m_oWindow.m_uWidth == 1920u);
  REQUIRE(oLoaded.m_oWindow.m_uHeight == 1080u);
  REQUIRE(oLoaded.m_oWindow.m_uTargetFps == 120u);
  REQUIRE(oLoaded.m_oWindow.m_fFixedTimestepSeconds == Catch::Approx(1.0f / 60.0f));
  REQUIRE(oLoaded.m_oWindow.m_bVsync == false);
  REQUIRE(oLoaded.m_oWindow.m_bResizable == true);
  REQUIRE(oLoaded.m_oWindow.m_bFullscreen == false);
  REQUIRE(oLoaded.m_oWindow.m_sGraphicsPreset == "High");

  REQUIRE(oLoaded.m_vctScenes.size() == 2u);
  const game::SGameSceneCatalogEntry* pBoot = oLoaded.FindScene("boot_scene");
  REQUIRE(pBoot != nullptr);
  REQUIRE(pBoot->m_sVirtualPath == "scenes/boot_scene.scene");
  REQUIRE(pBoot->m_vctPreloadAssets.size() == 2u);
  REQUIRE(oLoaded.FindSceneByHash(game::HashSceneId("level_01")) != nullptr);
  REQUIRE(oLoaded.FindScene("nonexistent") == nullptr);

  SECTION("Rejects malformed JSON and invalid manifests without corrupting output")
  {
    game::SGameManifest oPreserved = oLoaded;
    REQUIRE_FALSE(game::CGameManifestLoader::LoadFromJsonString("{bad json", oPreserved, &sError));
    REQUIRE(oPreserved.m_sGameId == oSource.m_sGameId);

    const std::string sMissingBoot = R"({
      "schemaVersion": 1,
      "gameId": "bad_game",
      "gameTitle": "Bad",
      "bootScene": "missing_boot",
      "scenes": [{"id": "level_01", "path": "scenes/level_01.scene"}]
    })";
    REQUIRE_FALSE(game::CGameManifestLoader::LoadFromJsonString(sMissingBoot, oPreserved, &sError));
    REQUIRE(oPreserved.m_sGameId == oSource.m_sGameId);

    const std::string sBadVersion = R"({
      "schemaVersion": 99,
      "gameId": "future_game",
      "gameTitle": "Future",
      "bootScene": "boot",
      "scenes": [{"id": "boot", "path": "scenes/boot.scene"}]
    })";
    REQUIRE_FALSE(game::CGameManifestLoader::LoadFromJsonString(sBadVersion, oPreserved, &sError));
  }
}

TEST_CASE("F7_05a PersistentGameStore and CGameStateMachine full state flow", "[F7_05a][game][fsm]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);

  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());

  game::CGameStateMachine oFsm;
  std::vector<std::string> vctLog;

  CRecordingState oMenu(game::EGameStateId::Menu, &vctLog);
  CRecordingState oLoading(game::EGameStateId::Loading, &vctLog);
  CRecordingState oGameplay(game::EGameStateId::Gameplay, &vctLog);
  CRecordingState oPaused(game::EGameStateId::Paused, &vctLog);
  CRecordingState oGameOver(game::EGameStateId::GameOver, &vctLog);

  REQUIRE(oFsm.RegisterState(&oMenu));
  REQUIRE(oFsm.RegisterState(&oLoading));
  REQUIRE(oFsm.RegisterState(&oGameplay));
  REQUIRE(oFsm.RegisterState(&oPaused));
  REQUIRE(oFsm.RegisterState(&oGameOver));
  REQUIRE_FALSE(oFsm.RegisterState(&oMenu));
  REQUIRE_FALSE(oFsm.RegisterState(nullptr));

  game::SGameRuntimeContext oCtx{};
  oCtx.m_pRegistry = &oRegistry;
  oCtx.m_pInputSystem = &oInput;
  oCtx.m_pStateMachine = &oFsm;
  oCtx.m_pPersistentStore = &oFsm.GetPersistentStore();

  // Populate persistent store and verify it survives complete ecs::CRegistry wipes.
  oFsm.GetPersistentStore().SetBool("tutorial_done", true);
  oFsm.GetPersistentStore().SetInt64("score", 4200);
  oFsm.GetPersistentStore().SetFloat("music_volume", 0.75f);
  oFsm.GetPersistentStore().SetString("selected_level", "level_01");
  REQUIRE(oFsm.GetPersistentStore().EntryCount() == 4u);

  (void)editor::CreateSceneEntity(oRegistry, "LevelEntity");
  oRegistry.Clear();
  REQUIRE(oRegistry.AliveCount() == 0u);
  REQUIRE(oFsm.GetPersistentStore().GetBool("tutorial_done") == true);
  REQUIRE(oFsm.GetPersistentStore().GetInt64("score") == 4200);
  REQUIRE(oFsm.GetPersistentStore().GetFloat("music_volume") == Catch::Approx(0.75f));
  REQUIRE(oFsm.GetPersistentStore().GetString("selected_level") == "level_01");
  REQUIRE(oFsm.GetPersistentStore().GetInt64("tutorial_done", -1) == -1); // type mismatch returns default

  // Menu -> Loading -> Gameplay -> Overlay Paused -> Pop Paused -> GameOver -> Menu
  oFsm.RequestTransition(game::EGameStateId::Menu);
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::None); // deferred until ApplyPendingTransitions
  REQUIRE(oFsm.ApplyPendingTransitions(oCtx));
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::Menu);
  REQUIRE(oInput.GetTopContext() == input::kContextMenu);

  // Mid-tick deferred transition from Menu -> Loading
  oMenu.m_eAutoTransitionTarget = game::EGameStateId::Loading;
  oFsm.Update(oCtx, 0.016f);
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::Menu); // did not mutate mid-tick
  REQUIRE(oFsm.ApplyPendingTransitions(oCtx));
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::Loading);
  REQUIRE(oInput.GetTopContext() == input::kInvalidContextId);

  // Loading -> Gameplay
  oFsm.RequestTransition(game::EGameStateId::Gameplay);
  oFsm.Update(oCtx, 0.016f);
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::Gameplay);
  REQUIRE(oInput.GetTopContext() == input::kContextGameplay);

  // Push Paused overlay over Gameplay
  oFsm.PushOverlayState(game::EGameStateId::Paused);
  REQUIRE(oFsm.ApplyPendingTransitions(oCtx));
  REQUIRE(oFsm.HasOverlayState());
  REQUIRE(oFsm.GetBaseStateId() == game::EGameStateId::Gameplay);
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::Paused);
  REQUIRE(oInput.GetTopContext() == input::kContextPaused);

  // FixedUpdate & Update only tick top (Paused), while RenderUI renders Gameplay then Paused.
  vctLog.clear();
  oFsm.FixedUpdate(oCtx, 1.0f / 60.0f);
  oFsm.Update(oCtx, 0.016f);
  oFsm.RenderUI(oCtx);
  REQUIRE(oGameplay.m_uFixedUpdateCount == 0u);
  REQUIRE(oPaused.m_uFixedUpdateCount == 1u);
  REQUIRE(vctLog.size() == 2u);
  REQUIRE(vctLog[0] == "UI:Gameplay");
  REQUIRE(vctLog[1] == "UI:Paused");

  // Pop Paused overlay back to Gameplay
  oFsm.PopOverlayState();
  REQUIRE(oFsm.ApplyPendingTransitions(oCtx));
  REQUIRE_FALSE(oFsm.HasOverlayState());
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::Gameplay);
  REQUIRE(oInput.GetTopContext() == input::kContextGameplay);

  // Gameplay -> GameOver -> ClearStates
  oFsm.RequestTransition(game::EGameStateId::GameOver);
  REQUIRE(oFsm.ApplyPendingTransitions(oCtx));
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::GameOver);
  REQUIRE(oInput.GetTopContext() == input::kContextMenu);
  REQUIRE(oFsm.GetTransitionCount() == 6u);

  oFsm.ClearStates(&oCtx);
  REQUIRE(oFsm.GetActiveStateId() == game::EGameStateId::None);
  REQUIRE(oGameOver.m_uExitCount == 1u);
}

TEST_CASE("F7_05a CGameAppHost standalone boot from game.json and mobile/XR lifecycle", "[F7_05a][game][host]")
{
  CScopedTempDir oTempDir("enginev4_f7_05a_host");
  const std::filesystem::path oProjectRoot = oTempDir.Path();
  const std::filesystem::path oGameAssetsDir = oProjectRoot / "game_assets";
  const std::filesystem::path oScenesDir = oGameAssetsDir / "scenes";
  const std::filesystem::path oConfigDir = oProjectRoot / "config";
  const std::filesystem::path oUserSettingsDir = oProjectRoot / "user_data";

  std::error_code oEc;
  std::filesystem::create_directories(oScenesDir, oEc);
  std::filesystem::create_directories(oConfigDir, oEc);
  std::filesystem::create_directories(oUserSettingsDir, oEc);

  // Save a real boot_scene.scene file on disk.
  {
    ecs::CRegistry oAuthorRegistry;
    scene::RegisterSceneComponents(oAuthorRegistry);
    editor::RegisterEditorComponents(oAuthorRegistry);
    (void)editor::CreateSceneEntity(oAuthorRegistry, "BootCamera");
    (void)editor::CreateSceneEntity(oAuthorRegistry, "BootPlayer");

    scene::SSceneSerializeOptions oSerOpts{};
    oSerOpts.m_sSceneName = "boot_scene";
    std::string sErr;
    REQUIRE(scene::CSceneSerializer::SaveToFile(
        (oScenesDir / "boot_scene.scene").string(),
        oAuthorRegistry,
        oSerOpts,
        &sErr));
  }

  // Save game.json on disk.
  const game::SGameManifest oManifest = MakeSampleManifest();
  std::string sError;
  REQUIRE(game::CGameManifestLoader::SaveToFile(
      (oProjectRoot / "game.json").string(),
      oManifest,
      true,
      &sError));

  // Set up engine services.
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);

  assets::CAssetManager oAssetManager;
  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());

  input::CUserSettingsStorage oUserSettings;
  audio::CMiniaudioBackend oAudioBackend;
  audio::SMiniaudioBackendConfig oAudioCfg{};
  oAudioCfg.m_bUseNullDevice = true;
  REQUIRE(oAudioBackend.Initialize(oAudioCfg));

  auto pApp = std::make_unique<CTestGameApp>();
  CTestGameApp* pRawApp = pApp.get();

  game::CGameAppHost oHost;
  oHost.SetGameApp(std::move(pApp));

  game::SGameAppHostConfig oHostCfg{};
  oHostCfg.m_sManifestPath = "game.json";
  oHostCfg.m_sProjectRootDirectory = oProjectRoot.string();
  oHostCfg.m_sUserSettingsOverrideDirectory = oUserSettingsDir.string();
  oHostCfg.m_bAutoLoadBootScene = true;
  oHostCfg.m_bAutoSaveUserSettingsOnSuspendAndShutdown = true;

  game::SGameRuntimeContext oServices{};
  oServices.m_pRegistry = &oRegistry;
  oServices.m_pAssetManager = &oAssetManager;
  oServices.m_pInputSystem = &oInput;
  oServices.m_pUserSettings = &oUserSettings;
  oServices.m_pAudioBackend = &oAudioBackend;

  REQUIRE(oHost.InitializeStandalone(oHostCfg, oServices, &sError));
  REQUIRE(oHost.IsInitialized());
  REQUIRE(pRawApp->m_uInitCount == 1u);
  REQUIRE(pRawApp->m_bLastInitWasPie == false);
  REQUIRE(oHost.GetStateMachine().GetActiveStateId() == game::EGameStateId::Menu);
  REQUIRE(oRegistry.AliveCount() == 2u); // boot_scene.scene loaded automatically

  // Tick 3 frames at 1/30s (each produces 2 fixed substeps at 1/60s).
  oHost.TickStandaloneFrame(1.0f / 30.0f);
  oHost.TickStandaloneFrame(1.0f / 30.0f);
  oHost.TickStandaloneFrame(1.0f / 30.0f);
  REQUIRE(pRawApp->m_uUpdateCount == 3u);
  REQUIRE(pRawApp->m_uRenderUiCount == 3u);
  REQUIRE(pRawApp->m_uFixedUpdateCount >= 5u);

  // Suspend -> audio suspended, user_settings saved, TickStandaloneFrame ignored.
  oHost.NotifySuspend();
  REQUIRE(oHost.IsSuspended());
  REQUIRE(oAudioBackend.IsSuspended());
  REQUIRE(pRawApp->m_uSuspendCount == 1u);
  REQUIRE(std::filesystem::exists(oUserSettings.ResolveSettingsFilePath()));

  const uint32_t uUpdatesBeforeSuspendTick = pRawApp->m_uUpdateCount;
  oHost.TickStandaloneFrame(0.05f);
  REQUIRE(pRawApp->m_uUpdateCount == uUpdatesBeforeSuspendTick);

  // Resume -> audio resumed, ticking resumes cleanly.
  oHost.NotifyResume();
  REQUIRE_FALSE(oHost.IsSuspended());
  REQUIRE_FALSE(oAudioBackend.IsSuspended());
  REQUIRE(pRawApp->m_uResumeCount == 1u);

  oHost.TickStandaloneFrame(1.0f / 60.0f);
  REQUIRE(pRawApp->m_uUpdateCount == uUpdatesBeforeSuspendTick + 1u);

  // Focus lost / regained.
  oHost.NotifyFocusChanged(false);
  REQUIRE_FALSE(oInput.HasFocus());
  REQUIRE(pRawApp->m_uFocusChangedCount == 1u);
  REQUIRE(pRawApp->m_bLastFocus == false);

  oHost.NotifyFocusChanged(true);
  REQUIRE(oInput.HasFocus());
  REQUIRE(pRawApp->m_uFocusChangedCount == 2u);
  REQUIRE(pRawApp->m_bLastFocus == true);

  // Surface lost / recreated (Android ANativeWindow / Quest swapchain lifecycle).
  oHost.NotifySurfaceLost();
  REQUIRE_FALSE(oHost.HasSurface());
  REQUIRE(pRawApp->m_uSurfaceLostCount == 1u);
  const uint32_t uUiBeforeSurfaceLost = pRawApp->m_uRenderUiCount;
  oHost.TickStandaloneFrame(1.0f / 60.0f);
  REQUIRE(pRawApp->m_uRenderUiCount == uUiBeforeSurfaceLost); // UI skipped without surface

  render::SafeAreaInsets oSafeArea{};
  oSafeArea.top = 48.0f;
  oSafeArea.bottom = 34.0f;
  oHost.NotifySurfaceRecreated(2532u, 1170u, oSafeArea);
  REQUIRE(oHost.HasSurface());
  REQUIRE(pRawApp->m_uSurfaceRecreatedCount == 1u);
  oHost.TickStandaloneFrame(1.0f / 60.0f);
  REQUIRE(pRawApp->m_uRenderUiCount == uUiBeforeSurfaceLost + 1u);
  REQUIRE(pRawApp->m_uLastViewportWidth == 2532u);
  REQUIRE(pRawApp->m_uLastViewportHeight == 1170u);
  REQUIRE(pRawApp->m_oLastSafeArea.top == Catch::Approx(48.0f));

  oHost.ShutdownStandalone();
  REQUIRE_FALSE(oHost.IsInitialized());
  REQUIRE(pRawApp->m_uShutdownCount == 1u);
  oAudioBackend.Shutdown();
}

TEST_CASE("F7_05a CGameAppHost integrated with CPieSession (IPieGameHook)", "[F7_05a][game][pie]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  (void)editor::CreateSceneEntity(oRegistry, "EditorHero");
  REQUIRE(oRegistry.AliveCount() == 1u);

  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());
  REQUIRE(oInput.PushContext(input::kContextEditor));

  editor::CEditorState oEditorState;
  editor::CPieSession oPieSession;

  editor::SPieSubsystemBindings oBindings{};
  oBindings.m_pInputSystem = &oInput;
  oPieSession.BindSubsystems(oBindings);
  oPieSession.SetViewportDimensions(1600, 900);

  CTestGameApp oApp;
  oApp.m_bSpawnPieEntityOnFixedUpdate = true;

  game::CGameAppHost oHost;
  oHost.SetExternalGameApp(&oApp);
  oHost.SetManifest(MakeSampleManifest());
  oPieSession.SetGameHook(&oHost);

  std::string sError;
  REQUIRE(oPieSession.StartPlay(oRegistry, &oEditorState, &sError));
  REQUIRE(oPieSession.IsPlaying());
  REQUIRE(oHost.IsInitialized());
  REQUIRE(oApp.m_uInitCount == 1u);
  REQUIRE(oApp.m_bLastInitWasPie == true);
  REQUIRE(oHost.GetStateMachine().GetActiveStateId() == game::EGameStateId::Gameplay);
  REQUIRE(oHost.GetStateMachine().GetPersistentStore().GetInt64("score") == 100);

  // Tick PIE: runs OnPieFixedUpdate, OnPieUpdate, OnPieRenderUI and mutates ECS registry.
  oPieSession.Tick(oRegistry, 1.0f / 60.0f);
  REQUIRE(oApp.m_uFixedUpdateCount >= 1u);
  REQUIRE(oApp.m_uUpdateCount == 1u);
  REQUIRE(oApp.m_uRenderUiCount == 1u);
  REQUIRE(oApp.m_uLastViewportWidth == 1600u);
  REQUIRE(oApp.m_uLastViewportHeight == 900u);
  REQUIRE(oRegistry.AliveCount() == 2u); // PieTransientEntity spawned during PIE

  // Pause & resume inside PIE.
  REQUIRE(oPieSession.SetPaused(oRegistry, true));
  REQUIRE(oApp.m_uSuspendCount == 1u);
  REQUIRE(oPieSession.SetPaused(oRegistry, false));
  REQUIRE(oApp.m_uResumeCount == 1u);

  // Stop PIE: shuts down IGameApp cleanly and restores exact pre-PIE ECS state.
  REQUIRE(oPieSession.StopPlay(oRegistry, &oEditorState, &sError));
  REQUIRE_FALSE(oPieSession.IsActive());
  REQUIRE_FALSE(oHost.IsInitialized());
  REQUIRE(oApp.m_uShutdownCount == 1u);
  REQUIRE(oRegistry.AliveCount() == 1u); // PieTransientEntity rolled back by PIE snapshot
  REQUIRE(oInput.GetTopContext() == input::kContextEditor);
}
