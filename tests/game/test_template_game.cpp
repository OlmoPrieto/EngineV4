#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TemplateGameApp.h"
#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialLoader.h"
#include "audio/AudioEcsSystem.h"
#include "audio/MiniaudioBackend.h"
#include "ecs/CommandBuffer.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/PieSession.h"
#include "game/GameManifest.h"
#include "game/GameStateMachine.h"
#include "game/IGameApp.h"
#include "input/InputSystem.h"
#include "input/UserSettingsStorage.h"
#include "physics/PhysicsWorld.h"
#include "psy/ParticleSystemComponent.h"
#include "scene/PrefabAsset.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"
#include "scene/Transform.h"
#include "ui/UiLayout.h"
#include "ui/UiNavigation.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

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

void WriteTextFile(const std::filesystem::path& _roPath, std::string_view _svText)
{
  std::error_code oEc;
  std::filesystem::create_directories(_roPath.parent_path(), oEc);
  std::ofstream oFile(_roPath, std::ios::binary | std::ios::trunc);
  REQUIRE(oFile.is_open());
  oFile.write(_svText.data(), static_cast<std::streamsize>(_svText.size()));
  REQUIRE(oFile.good());
}

[[nodiscard]] std::filesystem::path GetTemplateGameRootDir()
{
#ifdef TEMPLATE_GAME_ROOT_DIR
  return std::filesystem::path(TEMPLATE_GAME_ROOT_DIR);
#else
  return std::filesystem::current_path() / "games" / "template_game";
#endif
}

} // namespace

TEST_CASE("F7_05c CAssetManager multi-root search resolution and priority", "[F7_05c][assets][multiroot]")
{
  CScopedTempDir oTempDir("enginev4_f7_05c_multiroot");
  const std::filesystem::path oEngineRoot = oTempDir.Path() / "engine_assets";
  const std::filesystem::path oGameRoot = oTempDir.Path() / "game_assets";

  const std::string_view svEngineMat = R"({"schemaVersion":1,"name":"EngineShared","albedoFactor":[1,1,1,1]})";
  const std::string_view svGameOverrideMat = R"({"schemaVersion":1,"name":"GameOverride","albedoFactor":[0.2,0.8,1,1]})";
  const std::string_view svGameOnlyMat = R"({"schemaVersion":1,"name":"GameExclusive","albedoFactor":[1,0.5,0,1]})";

  WriteTextFile(oEngineRoot / "materials" / "shared.mat", svEngineMat);
  WriteTextFile(oEngineRoot / "materials" / "engine_only.mat", svEngineMat);
  WriteTextFile(oGameRoot / "materials" / "shared.mat", svGameOverrideMat);
  WriteTextFile(oGameRoot / "materials" / "game_only.mat", svGameOnlyMat);

  assets::CAssetManager oAssets;
  REQUIRE(oAssets.RegisterLoader<assets::MaterialAsset>(
      assets::kExtMat,
      std::make_unique<assets::CMaterialLoader>()));

  oAssets.SetAssetRoot(oEngineRoot.string());
  oAssets.AddSearchRoot(oEngineRoot.string(), false);
  oAssets.AddSearchRoot(oGameRoot.string(), true); // high priority: overrides engine root
  REQUIRE(oAssets.GetSearchRootCount() == 2u);

  // Deduplication check: re-adding engine root at low priority does not duplicate.
  oAssets.AddSearchRoot(oEngineRoot.string(), false);
  REQUIRE(oAssets.GetSearchRootCount() == 2u);

  // High-priority game root overrides shared.mat.
  const std::string sResolvedShared = oAssets.ResolvePath("materials/shared.mat");
  CHECK(sResolvedShared.find("game_assets") != std::string::npos);

  // Engine-only asset falls back to engine root.
  const std::string sResolvedEngineOnly = oAssets.ResolvePath("materials/engine_only.mat");
  CHECK(sResolvedEngineOnly.find("engine_assets") != std::string::npos);

  // Game-only asset resolves from game root.
  const std::string sResolvedGameOnly = oAssets.ResolvePath("materials/game_only.mat");
  CHECK(sResolvedGameOnly.find("game_assets") != std::string::npos);

  // Load via CAssetManager and verify actual payloads from both roots.
  const scene::MaterialHandle hShared = oAssets.Load<assets::MaterialAsset>("materials/shared.mat");
  const scene::MaterialHandle hEngineOnly = oAssets.Load<assets::MaterialAsset>("materials/engine_only.mat");
  const scene::MaterialHandle hGameOnly = oAssets.Load<assets::MaterialAsset>("materials/game_only.mat");
  REQUIRE(hShared.IsValid());
  REQUIRE(hEngineOnly.IsValid());
  REQUIRE(hGameOnly.IsValid());

  const assets::MaterialAsset* pShared = oAssets.Get(hShared);
  const assets::MaterialAsset* pEngineOnly = oAssets.Get(hEngineOnly);
  const assets::MaterialAsset* pGameOnly = oAssets.Get(hGameOnly);
  REQUIRE(pShared != nullptr);
  REQUIRE(pEngineOnly != nullptr);
  REQUIRE(pGameOnly != nullptr);
  CHECK(pShared->m_sName == "GameOverride");
  CHECK(pEngineOnly->m_sName == "EngineShared");
  CHECK(pGameOnly->m_sName == "GameExclusive");

  // Move semantics preserve search roots.
  assets::CAssetManager oMovedAssets(std::move(oAssets));
  CHECK(oMovedAssets.GetSearchRootCount() == 2u);
  CHECK(oAssets.GetSearchRootCount() == 0u);

  // Remove high-priority game root -> shared.mat now resolves to engine root.
  REQUIRE(oMovedAssets.RemoveSearchRoot(oGameRoot.string()));
  CHECK(oMovedAssets.GetSearchRootCount() == 1u);
  CHECK(oMovedAssets.ResolvePath("materials/shared.mat").find("engine_assets") != std::string::npos);

  oMovedAssets.ClearSearchRoots();
  CHECK(oMovedAssets.GetSearchRootCount() == 0u);
  CHECK(oMovedAssets.ResolvePath("materials/shared.mat").find("engine_assets") != std::string::npos);
}

TEST_CASE("F7_05c template_game standalone boot, HUD, input/audio, prefab and scene transition", "[F7_05c][game][template]")
{
  const std::filesystem::path oProjectRoot = GetTemplateGameRootDir();
  REQUIRE(std::filesystem::exists(oProjectRoot / "game.json"));

  CScopedTempDir oUserSettingsDir("enginev4_f7_05c_user");

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  ecs::CCommandBuffer oCommandBuffer;
  assets::CAssetManager oAssetManager;
  physics::CPhysicsWorld oPhysicsWorld;

  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());

  input::CUserSettingsStorage oUserSettings;
  audio::CMiniaudioBackend oAudioBackend;
  audio::SMiniaudioBackendConfig oAudioCfg{};
  oAudioCfg.m_bUseNullDevice = true;
  oAudioCfg.m_pAssetManager = &oAssetManager;
  REQUIRE(oAudioBackend.Initialize(oAudioCfg));

  audio::CAudioEcsSystem oAudioEcs;
  REQUIRE(oAudioEcs.Initialize(&oAudioBackend, &oAssetManager));

  ui::CUiLayoutContext oUiLayout;
  ui::CUiNavigator oUiNavigator;

  auto pApp = template_game::CreateTemplateGameApp();
  auto* pTemplateApp = static_cast<template_game::CTemplateGameApp*>(pApp.get());

  game::CGameAppHost oHost;
  oHost.SetGameApp(std::move(pApp));

  game::SGameAppHostConfig oHostCfg{};
  oHostCfg.m_sManifestPath = "game.json";
  oHostCfg.m_sProjectRootDirectory = oProjectRoot.string();
  oHostCfg.m_sUserSettingsOverrideDirectory = oUserSettingsDir.Path().string();
  oHostCfg.m_bAutoLoadBootScene = true;
  oHostCfg.m_bAutoSaveUserSettingsOnSuspendAndShutdown = false;

  game::SGameRuntimeContext oServices{};
  oServices.m_pRegistry = &oRegistry;
  oServices.m_pMainCommandBuffer = &oCommandBuffer;
  oServices.m_pAssetManager = &oAssetManager;
  oServices.m_pPhysicsWorld = &oPhysicsWorld;
  oServices.m_pInputSystem = &oInput;
  oServices.m_pUserSettings = &oUserSettings;
  oServices.m_pAudioBackend = &oAudioBackend;
  oServices.m_pAudioEcsSystem = &oAudioEcs;
  oServices.m_pUiLayout = &oUiLayout;
  oServices.m_pUiNavigator = &oUiNavigator;

  std::string sError;
  REQUIRE(oHost.InitializeStandalone(oHostCfg, oServices, &sError));
  REQUIRE(oHost.IsInitialized());

  // Multi-root mounted from game.json (game_assets + ../../assets).
  CHECK(oAssetManager.GetSearchRootCount() == 2u);
  CHECK(pTemplateApp->HasEngineBaseMaterialLoaded());
  CHECK(pTemplateApp->GetCurrentSceneId() == template_game::kBootSceneId);
  CHECK(oRegistry.AliveCount() == 4u); // 4 entities in boot_scene.scene
  CHECK(oHost.GetStateMachine().GetActiveStateId() == game::EGameStateId::Menu);

  // Tick 1 frame in Menu -> HUD renders menu widgets.
  constexpr float kDt = 1.0f / 60.0f;
  oHost.TickStandaloneFrame(kDt);
  CHECK(pTemplateApp->GetHudRenderCount() == 1u);
  CHECK_FALSE(oUiLayout.GetQuads().empty());
  CHECK(oUiLayout.GetInteractiveWidgets().size() >= 2u);

  // Confirm menu (Enter) -> plays UI audio, transitions to Gameplay, spawns player_drone.prefab.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, true));
  oHost.TickStandaloneFrame(kDt);
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, false));
  oHost.TickStandaloneFrame(kDt);

  REQUIRE(oHost.GetStateMachine().GetActiveStateId() == game::EGameStateId::Gameplay);
  CHECK(pTemplateApp->GetAudioTriggerCount() >= 1u);
  CHECK(pTemplateApp->GetPrefabSpawnCount() == 1u);
  REQUIRE(pTemplateApp->GetPlayerEntity().IsValid());
  REQUIRE(oRegistry.IsAlive(pTemplateApp->GetPlayerEntity()));
  CHECK(oRegistry.AliveCount() == 6u); // 4 boot_scene + 2 player_drone.prefab nodes

  // Input response: Move right (D) + Jump (Space) -> moves drone and fires SFX.
  const uint32_t uAudioBeforeAction = pTemplateApp->GetAudioTriggerCount();
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::D, true));
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, true));
  oHost.TickStandaloneFrame(kDt);
  oHost.TickStandaloneFrame(kDt);
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::D, false));
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Space, false));
  oHost.TickStandaloneFrame(kDt);

  const scene::Transform* pDroneTr = oRegistry.TryGet<scene::Transform>(pTemplateApp->GetPlayerEntity());
  REQUIRE(pDroneTr != nullptr);
  CHECK(pDroneTr->m_v3LocalPosition.m_fX > 0.1f);
  CHECK(pTemplateApp->GetAudioTriggerCount() > uAudioBeforeAction);
  CHECK(oHost.GetStateMachine().GetPersistentStore().GetInt64("action_triggers") == 1);

  // Gameplay event: Interact (E) -> warps to arena_scene with clean scene switch + persistent store preserved.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::E, true));
  oHost.TickStandaloneFrame(kDt);
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::E, false));
  oHost.TickStandaloneFrame(kDt);

  CHECK(pTemplateApp->GetCurrentSceneId() == template_game::kArenaSceneId);
  CHECK(oHost.GetSceneManager().GetActiveSceneId() == template_game::kArenaSceneId);
  CHECK(oHost.GetSceneManager().GetStats().m_uCompletedTransitions == 1u);
  CHECK(pTemplateApp->GetPrefabSpawnCount() == 2u);
  REQUIRE(pTemplateApp->GetPlayerEntity().IsValid());
  REQUIRE(oRegistry.IsAlive(pTemplateApp->GetPlayerEntity()));
  CHECK(oRegistry.AliveCount() == 6u); // 4 arena_scene + 2 respawned player_drone.prefab nodes
  CHECK(oHost.GetStateMachine().GetPersistentStore().GetInt64("action_triggers") == 1);
  CHECK(oHost.GetStateMachine().GetPersistentStore().GetInt64("warp_events") == 1);

  oHost.ShutdownStandalone();
  CHECK_FALSE(oHost.IsInitialized());
  oAudioEcs.Shutdown();
  oAudioBackend.Shutdown();
}

TEST_CASE("F7_05c template_game Play-In-Editor (CPieSession) round-trip", "[F7_05c][game][pie]")
{
  const std::filesystem::path oProjectRoot = GetTemplateGameRootDir();
  const std::filesystem::path oManifestPath = oProjectRoot / "game.json";
  REQUIRE(std::filesystem::exists(oManifestPath));

  game::SGameManifest oManifest{};
  std::string sError;
  REQUIRE(game::CGameManifestLoader::LoadFromFile(oManifestPath.string(), oManifest, &sError));

  // Configure multi-root AssetManager matching game.json.
  assets::CAssetManager oAssetManager;
  const std::filesystem::path oGameAssets = oProjectRoot / oManifest.m_sGameAssetsRoot;
  const std::filesystem::path oEngineAssets = oProjectRoot / oManifest.m_sEngineAssetsRoot;
  oAssetManager.SetAssetRoot(oGameAssets.string());
  oAssetManager.AddSearchRoot(oGameAssets.string(), true);
  oAssetManager.AddSearchRoot(oEngineAssets.string(), false);
  REQUIRE(oAssetManager.RegisterLoader<assets::MaterialAsset>(
      assets::kExtMat,
      std::make_unique<assets::CMaterialLoader>()));

  // Load boot_scene into editor registry before pressing Play.
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  scene::SSceneDeserializeOptions oDeserOpts{};
  oDeserOpts.m_pAssetManager = &oAssetManager;
  oDeserOpts.m_bLoadReferencedAssets = true;
  oDeserOpts.m_bFailOnMissingAssets = false;
  oDeserOpts.m_bClearRegistryBeforeLoad = true;
  oDeserOpts.m_bUpdateWorldTransforms = true;
  REQUIRE(scene::CSceneSerializer::LoadFromFile(
      oAssetManager.ResolvePath("scenes/boot_scene.scene"),
      oRegistry,
      oDeserOpts,
      nullptr,
      &sError));
  REQUIRE(oRegistry.AliveCount() == 4u);

  input::CInputSystem oInput;
  REQUIRE(oInput.Initialize());
  REQUIRE(input::CUserSettingsStorage::LoadInputBindingsFromFile(
      (oProjectRoot / oManifest.m_sDefaultBindingsPath).string(),
      oInput,
      true,
      &sError));
  REQUIRE(oInput.PushContext(input::kContextEditor));

  physics::CPhysicsWorld oPhysicsWorld;
  audio::CMiniaudioBackend oAudioBackend;
  audio::SMiniaudioBackendConfig oAudioCfg{};
  oAudioCfg.m_bUseNullDevice = true;
  oAudioCfg.m_pAssetManager = &oAssetManager;
  REQUIRE(oAudioBackend.Initialize(oAudioCfg));

  audio::CAudioEcsSystem oAudioEcs;
  REQUIRE(oAudioEcs.Initialize(&oAudioBackend, &oAssetManager));

  ui::CUiLayoutContext oUiLayout;
  ui::CUiNavigator oUiNavigator;

  editor::CEditorState oEditorState;
  editor::CPieSession oPieSession;

  editor::SPieSubsystemBindings oBindings{};
  oBindings.m_pAssetManager = &oAssetManager;
  oBindings.m_pPhysicsWorld = &oPhysicsWorld;
  oBindings.m_pInputSystem = &oInput;
  oBindings.m_pAudioBackend = &oAudioBackend;
  oBindings.m_pAudioEcsSystem = &oAudioEcs;
  oBindings.m_pUiLayout = &oUiLayout;
  oBindings.m_pUiNavigator = &oUiNavigator;
  oPieSession.BindSubsystems(oBindings);
  oPieSession.SetViewportDimensions(1280, 720);

  auto pApp = template_game::CreateTemplateGameApp();
  auto* pTemplateApp = static_cast<template_game::CTemplateGameApp*>(pApp.get());

  game::CGameAppHost oHost;
  oHost.SetGameApp(std::move(pApp));
  oHost.SetManifest(oManifest);
  oPieSession.SetGameHook(&oHost);

  REQUIRE(oPieSession.StartPlay(oRegistry, &oEditorState, &sError));
  REQUIRE(oPieSession.IsPlaying());
  REQUIRE(oHost.IsInitialized());
  CHECK(oHost.GetStateMachine().GetActiveStateId() == game::EGameStateId::Menu);

  constexpr float kDt = 1.0f / 60.0f;
  // Menu HUD renders inside PIE viewport.
  oPieSession.Tick(oRegistry, kDt);
  CHECK(pTemplateApp->GetHudRenderCount() == 1u);
  CHECK_FALSE(oUiLayout.GetQuads().empty());

  // Confirm Menu -> Gameplay + spawn player_drone.prefab.
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, true));
  oPieSession.Tick(oRegistry, kDt);
  oInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::Enter, false));
  oPieSession.Tick(oRegistry, kDt);

  REQUIRE(oHost.GetStateMachine().GetActiveStateId() == game::EGameStateId::Gameplay);
  CHECK(pTemplateApp->GetPrefabSpawnCount() == 1u);
  CHECK(oRegistry.AliveCount() == 6u);

  // Trigger gameplay warp event to arena_scene inside PIE.
  pTemplateApp->TriggerWarpToArena();
  oPieSession.Tick(oRegistry, kDt);
  CHECK(pTemplateApp->GetCurrentSceneId() == template_game::kArenaSceneId);
  CHECK(pTemplateApp->GetPrefabSpawnCount() == 2u);

  // Stop PIE -> restores exact pre-PIE boot_scene snapshot (4 entities) and Editor input context.
  REQUIRE(oPieSession.StopPlay(oRegistry, &oEditorState, &sError));
  CHECK_FALSE(oPieSession.IsActive());
  CHECK_FALSE(oHost.IsInitialized());
  CHECK(oRegistry.AliveCount() == 4u);
  CHECK(oInput.GetTopContext() == input::kContextEditor);

  oAudioEcs.Shutdown();
  oAudioBackend.Shutdown();
}
