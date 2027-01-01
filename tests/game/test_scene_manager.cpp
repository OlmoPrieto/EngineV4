#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialLoader.h"
#include "audio/AudioEcsSystem.h"
#include "audio/MiniaudioBackend.h"
#include "core/jobs/JobSystem.h"
#include "core/math/Vec3.h"
#include "ecs/CommandBuffer.h"
#include "ecs/Registry.h"
#include "game/GameManifest.h"
#include "game/GameStateMachine.h"
#include "game/SceneManager.h"
#include "physics/PhysicsWorld.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemComponent.h"
#include "scene/AudioComponents.h"
#include "scene/RigidBody.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"
#include "scene/Transform.h"
#include "ui/UiLayout.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{

[[nodiscard]] psy::CParticleSystemAsset MakeTestPsyAsset()
{
  psy::CParticleSystemAsset oAsset{};
  oAsset.SetName("SceneManagerTestVfx");
  psy::SParticleSetAssetDesc oSet{};
  oSet.m_sName = "Sparks";
  oSet.m_uMaxParticles = 32u;
  (void)oAsset.AddSet(std::move(oSet));
  return oAsset;
}

class CMockBinarySceneHook final : public game::ISceneBinaryLoaderHook
{
public:
  void RegisterCookedScene(std::string _sCookedVirtualPath, uint32_t _uEntityCount)
  {
    m_dctCookedScenes[std::move(_sCookedVirtualPath)] = _uEntityCount;
  }

  [[nodiscard]] bool CanLoadCookedScene(
      std::string_view _svCookedVirtualPath,
      const assets::CAssetManager* _pAssetManager) const noexcept override
  {
    (void)_pAssetManager;
    return m_dctCookedScenes.find(std::string(_svCookedVirtualPath)) != m_dctCookedScenes.end();
  }

  [[nodiscard]] bool DeserializeCookedScene(
      std::string_view _svCookedVirtualPath,
      ecs::CRegistry& _rRegistry,
      assets::CAssetManager* _pAssetManager,
      scene::SSceneDeserializeResult* _pOutResult,
      std::string* _pOutError) const override
  {
    (void)_pAssetManager;
    const auto itFound = m_dctCookedScenes.find(std::string(_svCookedVirtualPath));
    if (itFound == m_dctCookedScenes.end())
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Mock cooked scene not found.";
      }
      return false;
    }

    if (m_bForceFail)
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Forced mock cooked scene failure.";
      }
      return false;
    }

    ++m_uDeserializeCallCount;
    m_sLastCookedPath = std::string(_svCookedVirtualPath);

    _rRegistry.Clear();
    if (_pOutResult != nullptr)
    {
      _pOutResult->Reset();
      _pOutResult->m_sSceneName = m_sLastCookedPath;
      _pOutResult->m_uSchemaVersion = scene::kSceneSchemaVersion;
      _pOutResult->m_uEntityCount = itFound->second;
    }

    for (uint32_t uIdx = 0u; uIdx < itFound->second; ++uIdx)
    {
      const ecs::Entity hEntity = _rRegistry.CreateEntity();
      scene::Transform& rTransform = _rRegistry.Emplace<scene::Transform>(hEntity);
      scene::CTransformHierarchy::SetLocalPosition(
          rTransform,
          core::math::Vec3(static_cast<float>(uIdx), 0.0f, 0.0f));
      if (_pOutResult != nullptr)
      {
        _pOutResult->m_vctCreatedEntities.push_back(hEntity);
      }
    }
    return true;
  }

  std::unordered_map<std::string, uint32_t> m_dctCookedScenes{};
  mutable uint32_t m_uDeserializeCallCount = 0u;
  mutable std::string m_sLastCookedPath{};
  bool m_bForceFail = false;
};

struct SScopedTempDir
{
  std::filesystem::path m_oRoot{};

  explicit SScopedTempDir(std::string_view _svName)
  {
    std::error_code oEc{};
    m_oRoot = std::filesystem::temp_directory_path(oEc) / _svName;
    std::filesystem::remove_all(m_oRoot, oEc);
    std::filesystem::create_directories(m_oRoot / "scenes", oEc);
    std::filesystem::create_directories(m_oRoot / "materials", oEc);
  }

  ~SScopedTempDir() noexcept
  {
    std::error_code oEc{};
    std::filesystem::remove_all(m_oRoot, oEc);
  }
};

void WriteSceneFileWithEntities(
    const std::filesystem::path& _roFilePath,
    std::string_view _svSceneName,
    uint32_t _uEntityCount)
{
  ecs::CRegistry oBuildRegistry{};
  scene::RegisterSceneComponents(oBuildRegistry);

  for (uint32_t uIdx = 0u; uIdx < _uEntityCount; ++uIdx)
  {
    const ecs::Entity hEntity = oBuildRegistry.CreateEntity();
    scene::Transform& rTransform = oBuildRegistry.Emplace<scene::Transform>(hEntity);
    scene::CTransformHierarchy::SetLocalPosition(
        rTransform,
        core::math::Vec3(static_cast<float>(uIdx) * 2.0f, 1.0f, -static_cast<float>(uIdx)));

    if (uIdx == 0u)
    {
      scene::AudioListener& rListener = oBuildRegistry.Emplace<scene::AudioListener>(hEntity);
      rListener.m_bActive = true;
    }
    else
    {
      scene::AudioSource& rSource = oBuildRegistry.Emplace<scene::AudioSource>(hEntity);
      rSource.m_bLooping = true;
      rSource.m_bPlayOnAwake = false;
      rSource.m_bPersistentAcrossScenes = false;
    }
  }

  scene::SSceneSerializeOptions oSerializeOpts{};
  oSerializeOpts.m_sSceneName = _svSceneName;
  oSerializeOpts.m_bPrettyPrint = false;

  std::string sError{};
  const bool bSaved = scene::CSceneSerializer::SaveToFile(
      _roFilePath.string(),
      oBuildRegistry,
      oSerializeOpts,
      &sError);
  REQUIRE(bSaved);
}

void WriteMaterialFile(const std::filesystem::path& _roFilePath, std::string_view _svName)
{
  assets::MaterialAsset oMat{};
  oMat.m_sName = std::string(_svName);
  oMat.m_fMetallicFactor = 0.25f;
  oMat.m_fRoughnessFactor = 0.65f;

  std::string sError{};
  const bool bSaved = assets::CMaterialLoader::SaveToFile(_roFilePath.string(), oMat, &sError);
  REQUIRE(bSaved);
}

} // namespace

TEST_CASE("F7_05b MakeCookedSceneVirtualPath handles all extension cases", "[F7_05b][scene_manager]")
{
  CHECK(game::CSceneManager::MakeCookedSceneVirtualPath("") == "");
  CHECK(game::CSceneManager::MakeCookedSceneVirtualPath("scenes/boot.scene") == "scenes/boot.sceneb");
  CHECK(game::CSceneManager::MakeCookedSceneVirtualPath("scenes/BOOT.SCENE") == "scenes/BOOT.sceneb");
  CHECK(game::CSceneManager::MakeCookedSceneVirtualPath("scenes/boot.sceneb") == "scenes/boot.sceneb");
  CHECK(game::CSceneManager::MakeCookedSceneVirtualPath("scenes/level_01") == "scenes/level_01.sceneb");
  CHECK(game::CSceneManager::MakeCookedSceneVirtualPath("pack.v1/arena") == "pack.v1/arena.sceneb");
  CHECK(game::CSceneManager::MakeCookedSceneVirtualPath("scenes/level.json") == "scenes/level.sceneb");
}

TEST_CASE("F7_05b Transparent .sceneb binary loader hook and JSON fallback", "[F7_05b][scene_manager]")
{
  SScopedTempDir oTempDir("enginev4_f7_05b_binary_hook");
  WriteSceneFileWithEntities(oTempDir.m_oRoot / "scenes" / "arena.scene", "arena_json", 2u);

  ecs::CRegistry oRegistry{};
  scene::RegisterSceneComponents(oRegistry);

  assets::CAssetManager oAssets{};
  oAssets.SetAssetRoot(oTempDir.m_oRoot.string());

  game::SGameManifest oManifest{};
  game::SGameSceneCatalogEntry oEntry{};
  oEntry.m_sSceneId = "arena";
  oEntry.m_uSceneIdHash = game::HashSceneId("arena");
  oEntry.m_sVirtualPath = "scenes/arena.scene";
  oManifest.m_vctScenes.push_back(oEntry);

  CMockBinarySceneHook oHook{};
  oHook.RegisterCookedScene("scenes/arena.sceneb", 5u);

  game::CSceneManager oSceneManager{};
  oSceneManager.BindManifest(&oManifest);
  oSceneManager.SetBinaryLoaderHook(&oHook);

  game::SGameRuntimeContext oCtx{};
  oCtx.m_pManifest = &oManifest;
  oCtx.m_pRegistry = &oRegistry;
  oCtx.m_pAssetManager = &oAssets;

  // Prefer cooked .sceneb by default -> resolves "arena" -> "scenes/arena.sceneb" (5 entities).
  std::string sError{};
  REQUIRE(oSceneManager.LoadSceneImmediate(oCtx, "arena", &sError));
  CHECK(oHook.m_uDeserializeCallCount == 1u);
  CHECK(oHook.m_sLastCookedPath == "scenes/arena.sceneb");
  CHECK(oRegistry.AliveCount() == 5u);
  CHECK(oSceneManager.GetActiveSceneId() == "arena");
  CHECK(oSceneManager.GetActiveSceneVirtualPath() == "scenes/arena.scene");

  // Disable cooked preference -> transparently falls back to JSON .scene (2 entities).
  game::SSceneManagerConfig oConfig = oSceneManager.GetConfig();
  oConfig.m_bPreferCookedBinaryScenes = false;
  oSceneManager.SetConfig(oConfig);

  REQUIRE(oSceneManager.LoadSceneImmediate(oCtx, "arena", &sError));
  CHECK(oHook.m_uDeserializeCallCount == 1u);
  CHECK(oRegistry.AliveCount() == 2u);

  // Explicit .sceneb without hook fails cleanly.
  oSceneManager.SetBinaryLoaderHook(nullptr);
  CHECK_FALSE(oSceneManager.LoadSceneImmediate(oCtx, "scenes/arena.sceneb", &sError));
  CHECK(oSceneManager.GetLoadPhase() == game::ESceneLoadPhase::Failed);
  CHECK_FALSE(sError.empty());
}

TEST_CASE(
    "F7_05b 10 consecutive sync/async scene transitions leave zero residual entities, physics, particles, or voices",
    "[F7_05b][scene_manager][asan]")
{
  SScopedTempDir oTempDir("enginev4_f7_05b_10_transitions");

  constexpr uint32_t kTransitionCount = 10u;

  game::SGameManifest oManifest{};
  std::vector<uint32_t> vctExpectedEntityCounts{};
  vctExpectedEntityCounts.reserve(kTransitionCount);

  for (uint32_t uIdx = 0u; uIdx < kTransitionCount; ++uIdx)
  {
    const std::string sSceneId = "level_" + std::to_string(uIdx);
    const std::string sSceneRelPath = "scenes/" + sSceneId + ".scene";
    const std::string sMatRelPath = "materials/mat_" + std::to_string(uIdx) + ".mat";
    const uint32_t uEntityCount = 2u + (uIdx % 4u);
    vctExpectedEntityCounts.push_back(uEntityCount);

    WriteSceneFileWithEntities(oTempDir.m_oRoot / sSceneRelPath, sSceneId, uEntityCount);
    WriteMaterialFile(oTempDir.m_oRoot / sMatRelPath, "mat_" + std::to_string(uIdx));

    game::SGameSceneCatalogEntry oEntry{};
    oEntry.m_sSceneId = sSceneId;
    oEntry.m_uSceneIdHash = game::HashSceneId(sSceneId);
    oEntry.m_sVirtualPath = sSceneRelPath;
    oEntry.m_sDisplayName = "Level " + std::to_string(uIdx);
    oEntry.m_vctPreloadAssets.push_back(sMatRelPath);
    oManifest.m_vctScenes.push_back(std::move(oEntry));
  }

  // Initialize core runtime subsystems.
  core::jobs::CJobSystem oJobSystem{};
  REQUIRE(oJobSystem.Init(2u));

  ecs::CRegistry oRegistry{};
  scene::RegisterSceneComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  ecs::CCommandBuffer oCmdBuffer{};
  oCmdBuffer.Reserve(64u, 4096u);

  assets::CAssetManager oAssets{};
  oAssets.SetAssetRoot(oTempDir.m_oRoot.string());
  oAssets.SetJobSystem(&oJobSystem);
  REQUIRE(oAssets.RegisterLoader<assets::MaterialAsset>(
      assets::kExtMat,
      std::make_unique<assets::CMaterialLoader>()));

  physics::CPhysicsWorld oPhysicsWorld{};
  oPhysicsWorld.Reserve(128u, 16u);

  audio::CMiniaudioBackend oAudioBackend{};
  audio::SMiniaudioBackendConfig oAudioCfg{};
  oAudioCfg.m_bUseNullDevice = true;
  oAudioCfg.m_pAssetManager = &oAssets;
  REQUIRE(oAudioBackend.Initialize(oAudioCfg));

  audio::CAudioEcsSystem oAudioEcs{};
  REQUIRE(oAudioEcs.Initialize(&oAudioBackend, &oAssets));

  // Create one persistent non-level audio source (e.g. cross-scene music/UI) that MUST survive unloads.
  audio::AudioSourceDesc oPersistentDesc{};
  oPersistentDesc.m_eBus = audio::EAudioBus::Music;
  oPersistentDesc.m_bLevelScoped = false;
  oPersistentDesc.m_bLooping = true;
  const audio::AudioSourceHandle hPersistentVoice = oAudioBackend.CreateSource(oPersistentDesc);
  REQUIRE(oAudioBackend.IsSourceValid(hPersistentVoice));
  REQUIRE(oAudioBackend.Play(hPersistentVoice));

  const psy::CParticleSystemAsset oPsyAsset = MakeTestPsyAsset();
  psy::CParticleSystemEcsSystem oPsyEcs{};
  REQUIRE(oPsyEcs.Initialize(64u, &oAssets, nullptr));

  ui::CUiLayoutContext oUiLayout{};
  oUiLayout.Reserve(1024u, 32u, 4u);

  game::CSceneManager oSceneManager{};
  oSceneManager.BindManifest(&oManifest);

  game::SGameRuntimeContext oCtx{};
  oCtx.m_pManifest = &oManifest;
  oCtx.m_pRegistry = &oRegistry;
  oCtx.m_pMainCommandBuffer = &oCmdBuffer;
  oCtx.m_pAssetManager = &oAssets;
  oCtx.m_pPhysicsWorld = &oPhysicsWorld;
  oCtx.m_pAudioBackend = &oAudioBackend;
  oCtx.m_pAudioEcsSystem = &oAudioEcs;
  oCtx.m_pPsyEcsSystem = &oPsyEcs;
  oCtx.m_pUiLayout = &oUiLayout;
  oCtx.m_pJobSystem = &oJobSystem;
  oCtx.m_pSceneManager = &oSceneManager;

  uint32_t uPrevExpectedAlive = 0u;
  uint32_t uPrevExpectedBodies = 0u;
  uint32_t uPrevExpectedParticles = 0u;
  uint32_t uPrevExpectedVoices = 0u;

  for (uint32_t uStep = 0u; uStep < kTransitionCount; ++uStep)
  {
    const std::string sTargetSceneId = "level_" + std::to_string(uStep);
    const bool bUseAsync = ((uStep % 2u) == 1u);

    if (!bUseAsync)
    {
      std::string sError{};
      REQUIRE(oSceneManager.LoadSceneImmediate(oCtx, sTargetSceneId, &sError));
      CHECK_FALSE(oSceneManager.IsTransitionInProgress());
      CHECK(oSceneManager.GetLoadPhase() == game::ESceneLoadPhase::Idle);
    }
    else
    {
      REQUIRE(oSceneManager.RequestSceneTransitionAsync(sTargetSceneId, game::EGameStateId::Gameplay));
      REQUIRE(oSceneManager.IsTransitionInProgress());

      float fLastProgress = -1.0f;
      uint32_t uFrames = 0u;
      bool bRenderedLoadingQuads = false;

      while (oSceneManager.IsTransitionInProgress() && (uFrames < 512u))
      {
        oUiLayout.BeginFrame(1280.0f, 720.0f);
        oSceneManager.RenderLoadingScreenUI(oCtx);
        oUiLayout.EndFrame();

        if (oUiLayout.GetQuads().size() >= 3u)
        {
          bRenderedLoadingQuads = true;
        }

        REQUIRE(oSceneManager.UpdateAsyncTransition(oCtx, 1.0f / 60.0f));
        const float fCurProgress = oSceneManager.GetAsyncProgress01();
        CHECK(fCurProgress >= fLastProgress);
        fLastProgress = fCurProgress;
        ++uFrames;

        if (oSceneManager.GetLoadPhase() == game::ESceneLoadPhase::PreloadingAssetsAsync)
        {
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      }

      REQUIRE_FALSE(oSceneManager.IsTransitionInProgress());
      CHECK(oSceneManager.GetLoadPhase() == game::ESceneLoadPhase::Idle);
      CHECK(oSceneManager.GetAsyncProgress01() == 1.0f);
      CHECK(bRenderedLoadingQuads);

      // Verify preloaded material asset is now loaded in CAssetManager.
      const std::string sMatRelPath = "materials/mat_" + std::to_string(uStep) + ".mat";
      CHECK(oAssets.IsLoaded(assets::HashAssetPath(sMatRelPath)));
    }

    // Verify zero residue from previous scene right after transition completes.
    const game::SSceneTransitionStats& rStats = oSceneManager.GetStats();
    CHECK(rStats.m_uCompletedTransitions == (uStep + 1u));
    CHECK(rStats.m_uLastUnloadedEntities == uPrevExpectedAlive);
    CHECK(rStats.m_uLastClearedPhysicsBodies == uPrevExpectedBodies);
    CHECK(rStats.m_uLastReleasedParticleInstances == uPrevExpectedParticles);
    CHECK(rStats.m_uLastStoppedLevelVoices >= uPrevExpectedVoices);

    CHECK(oSceneManager.GetActiveSceneId() == sTargetSceneId);
    CHECK(oRegistry.AliveCount() == vctExpectedEntityCounts[uStep]);
    CHECK(oPhysicsWorld.GetBodyCount() == 0u);
    CHECK(oPsyEcs.GetPool().ActiveCount() == 0u);
    CHECK(oAudioEcs.GetTrackedVoiceCount() == 0u);
    CHECK(oCmdBuffer.IsEmpty());

    // Persistent cross-scene voice MUST remain valid and playing.
    CHECK(oAudioBackend.IsSourceValid(hPersistentVoice));

    // Now populate active runtime objects for this scene (bodies, particles, level voices, deferred cmds)
    // so the NEXT transition must tear them all down deterministically.
    uint32_t uCreatedBodies = 0u;
    uint32_t uCreatedParticles = 0u;
    uint32_t uCreatedVoices = 0u;

    std::vector<ecs::Entity> vctAlive{};
    oRegistry.GetAliveEntities(vctAlive);

    for (size_t uE = 0u; uE < vctAlive.size(); ++uE)
    {
      const ecs::Entity hEntity = vctAlive[uE];

      // Attach a rigid body to every entity in this scene.
      physics::SPhysicsBodyDesc oBodyDesc{};
      oBodyDesc.m_eType = physics::EBodyType::Dynamic;
      oBodyDesc.m_oShape = physics::SBodyShape::MakeSphere(0.5f);
      oBodyDesc.m_v3Position = core::math::Vec3(static_cast<float>(uE), 3.0f, 0.0f);
      oBodyDesc.m_hEntity = hEntity;
      const physics::PhysicsBodyHandle hBody = oPhysicsWorld.CreateBody(oBodyDesc);
      REQUIRE(hBody.IsValid());
      scene::RigidBody& rRb = oRegistry.Emplace<scene::RigidBody>(hEntity);
      rRb.m_hBody = hBody;
      ++uCreatedBodies;

      // Attach a PSY particle instance to the first two entities.
      if (uE < 2u)
      {
        psy::ParticleSystemComponent& rPsyComp =
            oRegistry.Emplace<psy::ParticleSystemComponent>(hEntity);
        rPsyComp.m_pDirectAsset = &oPsyAsset;
        rPsyComp.m_bPlayOnAwake = true;
        REQUIRE(oPsyEcs.EnsureInstance(oRegistry, hEntity) != nullptr);
        ++uCreatedParticles;
      }

      // Trigger ECS audio voice on entities carrying AudioSource.
      if (oRegistry.Has<scene::AudioSource>(hEntity))
      {
        REQUIRE(oAudioEcs.PlayEntity(oRegistry, hEntity));
        ++uCreatedVoices;
      }
    }

    // Also spawn a direct level-scoped audio source on the backend to verify StopLevelSources(true).
    audio::AudioSourceDesc oDirectLevelDesc{};
    oDirectLevelDesc.m_eBus = audio::EAudioBus::SFX;
    oDirectLevelDesc.m_bLevelScoped = true;
    const audio::AudioSourceHandle hDirectLevelVoice = oAudioBackend.CreateSource(oDirectLevelDesc);
    REQUIRE(oAudioBackend.IsSourceValid(hDirectLevelVoice));
    REQUIRE(oAudioBackend.Play(hDirectLevelVoice));
    ++uCreatedVoices;

    // Queue an un-flushed deferred command that must be cleared on unload.
    (void)oCmdBuffer.CreateEntity();
    REQUIRE_FALSE(oCmdBuffer.IsEmpty());

    // Tick audio & particles once so runtime instances are active.
    (void)oAudioEcs.Tick(oRegistry, 1.0f / 60.0f);
    const psy::SPsyFrameTime oPsyTime = psy::SPsyFrameTime::Uniform(1.0f / 60.0f);
    oPsyEcs.Tick(oRegistry, oPsyTime, nullptr, nullptr, nullptr);

    REQUIRE(oPhysicsWorld.GetBodyCount() == uCreatedBodies);
    REQUIRE(oPsyEcs.GetPool().ActiveCount() == uCreatedParticles);
    REQUIRE(oAudioEcs.GetTrackedVoiceCount() > 0u);

    uPrevExpectedAlive = oRegistry.AliveCount();
    uPrevExpectedBodies = uCreatedBodies;
    uPrevExpectedParticles = uCreatedParticles;
    uPrevExpectedVoices = uCreatedVoices;
  }

  // Final deterministic unload leaves 0 active entities, bodies, particles, and level voices.
  oSceneManager.UnloadActiveScene(oCtx);
  CHECK(oRegistry.AliveCount() == 0u);
  CHECK(oPhysicsWorld.GetBodyCount() == 0u);
  CHECK(oPsyEcs.GetPool().ActiveCount() == 0u);
  CHECK(oAudioEcs.GetTrackedVoiceCount() == 0u);
  CHECK(oCmdBuffer.IsEmpty());
  CHECK(oSceneManager.GetActiveSceneId().empty());
  CHECK(oSceneManager.GetStats().m_uCompletedTransitions == kTransitionCount);
  CHECK(oAudioBackend.IsSourceValid(hPersistentVoice));

  // Clean shutdown order.
  (void)oAudioBackend.DestroySource(hPersistentVoice);
  oPsyEcs.Shutdown();
  oAudioEcs.Shutdown();
  oAudioBackend.Shutdown();
  oAssets.UnloadAll();
  oJobSystem.Shutdown();
}

TEST_CASE("F7_05b Error handling and RenderLoadingScreenUI no-op guards", "[F7_05b][scene_manager]")
{
  ecs::CRegistry oRegistry{};
  ui::CUiLayoutContext oUiLayout{};
  oUiLayout.Reserve(128u, 16u, 2u);

  game::CSceneManager oSceneManager{};
  game::SGameRuntimeContext oCtx{};
  oCtx.m_pRegistry = &oRegistry;
  oCtx.m_pUiLayout = &oUiLayout;

  // RenderLoadingScreenUI when Idle emits 0 quads.
  oUiLayout.BeginFrame(1280.0f, 720.0f);
  oSceneManager.RenderLoadingScreenUI(oCtx);
  oUiLayout.EndFrame();
  CHECK(oUiLayout.GetQuads().empty());

  // Missing file fails cleanly in sync load.
  std::string sError{};
  CHECK_FALSE(oSceneManager.LoadSceneImmediate(oCtx, "scenes/does_not_exist.scene", &sError));
  CHECK(oSceneManager.GetLoadPhase() == game::ESceneLoadPhase::Failed);
  CHECK_FALSE(sError.empty());
  CHECK_FALSE(oSceneManager.GetLastError().empty());

  // Missing file fails cleanly in async load.
  REQUIRE(oSceneManager.RequestSceneTransitionAsync("scenes/does_not_exist.scene"));
  bool bFinishedWithError = false;
  for (uint32_t uFrame = 0u; uFrame < 16u && oSceneManager.IsTransitionInProgress(); ++uFrame)
  {
    if (!oSceneManager.UpdateAsyncTransition(oCtx, 1.0f / 60.0f))
    {
      bFinishedWithError = true;
      break;
    }
  }
  CHECK(bFinishedWithError);
  CHECK(oSceneManager.GetLoadPhase() == game::ESceneLoadPhase::Failed);
  CHECK_FALSE(oSceneManager.GetLastError().empty());
}
