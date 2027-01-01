#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "audio/AudioEcsSystem.h"
#include "audio/AudioTypes.h"
#include "audio/IAudioBackend.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/CommandBuffer.h"
#include "ecs/ComponentReflection.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/PieSession.h"
#include "input/InputSystem.h"
#include "physics/PhysicsWorld.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemComponent.h"
#include "psy/PsyLoader.h"
#include "scene/AudioComponents.h"
#include "scene/Light.h"
#include "scene/MeshRenderer.h"
#include "scene/ParticleEmitter.h"
#include "scene/PrefabAsset.h"
#include "scene/RigidBody.h"
#include "scene/SceneComponents.h"
#include "scene/SkinnedMeshRenderer.h"
#include "scene/Transform.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace
{

struct SCustomLinkComponent
{
  ecs::Entity m_hLinkedSibling = ecs::Entity::Invalid();
  uint32_t m_uTagValue = 0u;
};

static_assert(std::is_trivially_copyable_v<SCustomLinkComponent>);
static_assert(std::is_standard_layout_v<SCustomLinkComponent>);

[[nodiscard]] bool NearlyEqualVec3(
    const core::math::Vec3& _rv3A,
    const core::math::Vec3& _rv3B,
    float _fEps = 1.0e-3f) noexcept
{
  return std::fabs(_rv3A.m_fX - _rv3B.m_fX) <= _fEps &&
         std::fabs(_rv3A.m_fY - _rv3B.m_fY) <= _fEps &&
         std::fabs(_rv3A.m_fZ - _rv3B.m_fZ) <= _fEps;
}

[[nodiscard]] psy::CParticleSystemAsset MakeMinimalPsyAsset()
{
  psy::CParticleSystemAsset oAsset{};
  oAsset.SetName("PieTestVfx");
  psy::SParticleSetAssetDesc oSet{};
  oSet.m_sName = "Sparks";
  oSet.m_uMaxParticles = 32u;
  (void)oAsset.AddSet(std::move(oSet));
  return oAsset;
}

class CMockPieGameHook final : public editor::IPieGameHook
{
public:
  bool OnPieStart(const editor::SPieGameContext& _roContext, std::string* _pOutError) override
  {
    (void)_pOutError;
    ++m_uStartCount;
    m_iLastViewportWidth = _roContext.m_iViewportWidth;
    m_iLastViewportHeight = _roContext.m_iViewportHeight;
    return !m_bFailStart;
  }

  void OnPieFixedUpdate(const editor::SPieGameContext& _roContext, float _fFixedDeltaSeconds) override
  {
    (void)_roContext;
    ++m_uFixedUpdateCount;
    m_fAccumulatedFixed += _fFixedDeltaSeconds;
  }

  void OnPieUpdate(const editor::SPieGameContext& _roContext, float _fDeltaSeconds) override
  {
    (void)_roContext;
    ++m_uUpdateCount;
    m_fAccumulatedUpdate += _fDeltaSeconds;
  }

  void OnPieRenderUI(const editor::SPieGameContext& _roContext) override
  {
    (void)_roContext;
    ++m_uRenderUiCount;
  }

  void OnPiePauseChanged(const editor::SPieGameContext& _roContext, bool _bPaused) noexcept override
  {
    (void)_roContext;
    ++m_uPauseChangeCount;
    m_bLastPausedState = _bPaused;
  }

  void OnPieStop(const editor::SPieGameContext& _roContext) noexcept override
  {
    (void)_roContext;
    ++m_uStopCount;
  }

  uint32_t m_uStartCount = 0u;
  uint32_t m_uFixedUpdateCount = 0u;
  uint32_t m_uUpdateCount = 0u;
  uint32_t m_uRenderUiCount = 0u;
  uint32_t m_uPauseChangeCount = 0u;
  uint32_t m_uStopCount = 0u;
  float m_fAccumulatedFixed = 0.0f;
  float m_fAccumulatedUpdate = 0.0f;
  int32_t m_iLastViewportWidth = 0;
  int32_t m_iLastViewportHeight = 0;
  bool m_bLastPausedState = false;
  bool m_bFailStart = false;
};

[[nodiscard]] scene::CPrefabAsset BuildHierarchicalTestPrefab(
    ecs::CRegistry& _rSourceRegistry,
    physics::CPhysicsWorld& _rPhysicsWorld)
{
  scene::RegisterSceneComponents(_rSourceRegistry);
  editor::RegisterEditorComponents(_rSourceRegistry);
  psy::RegisterPsyComponents(_rSourceRegistry);
  _rSourceRegistry.RegisterComponent<SCustomLinkComponent>(
      "SCustomLinkComponent",
      {
          ECS_FIELD(SCustomLinkComponent, m_hLinkedSibling, ecs::EFieldType::Entity),
          ECS_FIELD(SCustomLinkComponent, m_uTagValue, ecs::EFieldType::UInt32)
      });

  // Root entity: Transform + MeshRenderer + Light
  const ecs::Entity hRoot = editor::CreateSceneEntity(_rSourceRegistry, "TurretRoot");
  scene::CTransformHierarchy::SetLocalTRS(
      _rSourceRegistry,
      hRoot,
      core::math::Vec3(1.0f, 2.0f, 3.0f),
      core::math::Quat::Identity(),
      core::math::Vec3(1.0f, 1.0f, 1.0f));

  scene::MeshRenderer oMr{};
  oMr.m_uLayerMask = 0x0Fu;
  oMr.m_bVisible = true;
  oMr.m_bCastShadows = true;
  oMr.m_bReceiveShadows = false;
  _rSourceRegistry.Emplace<scene::MeshRenderer>(hRoot, oMr);

  scene::Light oLight = scene::Light::MakePoint(core::math::Vec3(1.0f, 0.5f, 0.25f), 8.5f, 14.0f, true);
  _rSourceRegistry.Emplace<scene::Light>(hRoot, oLight);

  // Child 1: Transform + RigidBody + SkinnedMeshRenderer
  const ecs::Entity hChildBody = editor::CreateSceneEntity(_rSourceRegistry, "TurretBarrel", hRoot);
  scene::CTransformHierarchy::SetLocalPosition(
      _rSourceRegistry, hChildBody, core::math::Vec3(0.0f, 1.5f, -2.0f));

  physics::SPhysicsBodyDesc oBodyDesc{};
  oBodyDesc.m_eType = physics::EBodyType::Dynamic;
  oBodyDesc.m_oShape = physics::SBodyShape::MakeBox(core::math::Vec3(0.5f, 0.5f, 1.0f));
  oBodyDesc.m_fMass = 4.0f;
  oBodyDesc.m_oMaterial = physics::SPhysicsMaterial(0.6f, 0.2f, 0.02f, 0.04f);
  oBodyDesc.m_hEntity = hChildBody;
  const scene::PhysicsBodyHandle hBody = _rPhysicsWorld.CreateBody(oBodyDesc);
  REQUIRE(hBody.IsValid());

  scene::RigidBody oRb{};
  oRb.m_hBody = hBody;
  oRb.m_bSyncToTransform = true;
  oRb.m_bSyncFromTransform = false;
  _rSourceRegistry.Emplace<scene::RigidBody>(hChildBody, oRb);

  scene::SkinnedMeshRenderer oSmr{};
  oSmr.m_fPlaybackSpeed = 1.25f;
  oSmr.m_uJointCount = 16u;
  oSmr.m_bLoop = true;
  _rSourceRegistry.Emplace<scene::SkinnedMeshRenderer>(hChildBody, oSmr);

  // Child 2 (Grandchild): Transform + PSY ParticleSystem + AudioSource + AudioListener
  const ecs::Entity hGrandChildVfx = editor::CreateSceneEntity(_rSourceRegistry, "MuzzleVfx", hChildBody);
  scene::CTransformHierarchy::SetLocalPosition(
      _rSourceRegistry, hGrandChildVfx, core::math::Vec3(0.0f, 0.25f, -1.0f));

  psy::ParticleSystemComponent oPsy{};
  oPsy.m_fTimeScale = 1.5f;
  oPsy.m_uSeed = 424242ull;
  oPsy.m_bUseCustomSeed = true;
  oPsy.m_bPlayOnAwake = true;
  const psy::ParamId uIntensityId = psy::HashParamName("Intensity");
  REQUIRE(oPsy.m_oBlackboardOverrides.SetFloat(uIntensityId, 3.75f));
  _rSourceRegistry.Emplace<psy::ParticleSystemComponent>(hGrandChildVfx, oPsy);

  scene::AudioSource oAudio{};
  oAudio.m_fVolume = 0.75f;
  oAudio.m_fPitch = 1.1f;
  oAudio.m_fMinDistance = 2.0f;
  oAudio.m_fMaxDistance = 40.0f;
  oAudio.m_bLooping = true;
  oAudio.m_bSpatialized = true;
  oAudio.m_bPlayOnAwake = true;
  oAudio.m_uBus = static_cast<uint8_t>(audio::EAudioBus::SFX);
  oAudio.m_uAttenuationModel = static_cast<uint8_t>(audio::EAudioAttenuationModel::LinearClamped);
  oAudio.m_bEnableHrtf = true;
  _rSourceRegistry.Emplace<scene::AudioSource>(hGrandChildVfx, oAudio);

  scene::AudioListener oListener{};
  oListener.m_fMasterVolume = 0.9f;
  oListener.m_bActive = false;
  _rSourceRegistry.Emplace<scene::AudioListener>(hGrandChildVfx, oListener);

  // Custom reflected component referencing intra-prefab entity
  SCustomLinkComponent oLink{};
  oLink.m_hLinkedSibling = hGrandChildVfx;
  oLink.m_uTagValue = 777u;
  _rSourceRegistry.Emplace<SCustomLinkComponent>(hRoot, oLink);

  scene::CTransformHierarchy oHierarchy;
  oHierarchy.UpdateWorldTransforms(_rSourceRegistry);

  scene::CPrefabAsset oPrefab{};
  scene::SPrefabCaptureOptions oCaptureOpts{};
  oCaptureOpts.m_pPhysicsWorld = &_rPhysicsWorld;
  oCaptureOpts.m_sPrefabName = "TurretPrefab";
  oCaptureOpts.m_bResetRootPositionToOrigin = true;

  std::string sError;
  const bool bCaptured = scene::CPrefabAsset::CaptureFromEntityHierarchy(
      _rSourceRegistry, hRoot, oPrefab, oCaptureOpts, &sError);
  INFO("Capture error: " << sError);
  REQUIRE(bCaptured);
  REQUIRE(oPrefab.NodeCount() == 3u);

  return oPrefab;
}

} // namespace

// =============================================================================
// F7-03a: Prefab Serialization, AssetManager Integration, 500x Stress & Deferred Spawn
// =============================================================================

TEST_CASE("F7-03a CPrefabAsset JSON round-trip and CAssetManager loading", "[scene][prefab][F7-03a]")
{
  ecs::CRegistry oSrcRegistry;
  physics::CPhysicsWorld oSrcPhysics;
  const scene::CPrefabAsset oCaptured = BuildHierarchicalTestPrefab(oSrcRegistry, oSrcPhysics);

  // Serialize to JSON and reload
  std::string sJson;
  std::string sError;
  REQUIRE(scene::CPrefabLoader::SerializeToJsonString(oCaptured, sJson, true, &sError));
  REQUIRE(!sJson.empty());

  scene::CPrefabAsset oReloaded{};
  REQUIRE(scene::CPrefabLoader::LoadFromJsonString(sJson, oReloaded, nullptr, &sError));
  REQUIRE(oReloaded.NodeCount() == 3u);
  REQUIRE(oReloaded.m_sPrefabName == "TurretPrefab");

  // Verify custom reflected component blob and intra-prefab entity remap survived round-trip
  REQUIRE(oReloaded.m_vctNodes[0u].m_vctCustomComponents.size() == 1u);
  REQUIRE(oReloaded.m_vctNodes[0u].m_vctCustomComponents[0u].m_sComponentName == "SCustomLinkComponent");
  REQUIRE(oReloaded.m_vctNodes[0u].m_vctCustomComponents[0u].m_vctEntityRemaps.size() == 1u);
  REQUIRE(oReloaded.m_vctNodes[0u].m_vctCustomComponents[0u].m_vctEntityRemaps[0u].m_iTargetNodeIndex == 2);

  // Verify PSY blackboard override survived round-trip
  float fIntensity = 0.0f;
  REQUIRE(oReloaded.m_vctNodes[2u].m_oPsyComponent.m_oBlackboardOverrides.TryGetFloat(
      psy::HashParamName("Intensity"), fIntensity));
  REQUIRE(std::fabs(fIntensity - 3.75f) < 1.0e-5f);

  // Verify file save + CAssetManager integration
  const std::filesystem::path oTempDir =
      std::filesystem::temp_directory_path() / "enginev4_f7_03_prefab_test";
  std::error_code oEc;
  std::filesystem::create_directories(oTempDir, oEc);
  const std::filesystem::path oPrefabPath = oTempDir / "turret.prefab";
  REQUIRE(scene::CPrefabLoader::SaveToFile(oPrefabPath.string(), oReloaded, true, &sError));

  assets::CAssetManager oAssetManager;
  oAssetManager.SetAssetRoot(oTempDir.string());
  REQUIRE(oAssetManager.RegisterLoader<scene::CPrefabAsset>(
      assets::kExtPrefab, std::make_unique<scene::CPrefabLoader>()));

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const scene::PrefabHandle hPrefab =
      oAssetManager.Load<scene::CPrefabAsset>("turret.prefab", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hPrefab.IsValid());

  const scene::CPrefabAsset* pLoaded = oAssetManager.Get(hPrefab);
  REQUIRE(pLoaded != nullptr);
  REQUIRE(pLoaded->NodeCount() == 3u);
  REQUIRE(pLoaded->m_vctNodes[1u].HasComponent(scene::EPrefabComponentMask::RigidBody));
  REQUIRE(pLoaded->m_vctNodes[2u].HasComponent(scene::EPrefabComponentMask::PsyParticleSystem));
  REQUIRE(pLoaded->m_vctNodes[2u].HasComponent(scene::EPrefabComponentMask::AudioSource));

  std::filesystem::remove_all(oTempDir, oEc);
}

TEST_CASE("F7-03a Stress instantiate and destroy 500 hierarchical prefabs without leaks", "[scene][prefab][F7-03a]")
{
  ecs::CRegistry oSrcRegistry;
  physics::CPhysicsWorld oSrcPhysics;
  const scene::CPrefabAsset oPrefab = BuildHierarchicalTestPrefab(oSrcRegistry, oSrcPhysics);

  ecs::CRegistry oRuntimeRegistry;
  scene::RegisterSceneComponents(oRuntimeRegistry);
  editor::RegisterEditorComponents(oRuntimeRegistry);
  psy::RegisterPsyComponents(oRuntimeRegistry);

  physics::CPhysicsWorld oRuntimePhysics;
  oRuntimePhysics.Reserve(600u);

  constexpr uint32_t kPrefabCount = 500u;
  std::vector<ecs::Entity> vctRoots;
  vctRoots.reserve(kPrefabCount);

  for (uint32_t uIdx = 0u; uIdx < kPrefabCount; ++uIdx)
  {
    scene::SPrefabSpawnDesc oDesc{};
    oDesc.m_v3RootPosition = core::math::Vec3(static_cast<float>(uIdx) * 2.0f, 0.0f, 0.0f);
    oDesc.m_bOverrideRootPosition = true;
    oDesc.m_bUpdateWorldTransforms = true;

    scene::SPrefabSpawnResult oResult{};
    const ecs::Entity hRoot = oPrefab.SpawnImmediate(
        oRuntimeRegistry, oDesc, nullptr, &oRuntimePhysics, &oResult);

    REQUIRE(hRoot.IsValid());
    REQUIRE(oResult.m_vctSpawnedEntities.size() == 3u);
    REQUIRE(oResult.m_vctCreatedPhysicsBodies.size() == 1u);

    // Verify internal parent/child remapping belongs strictly to this instance
    const ecs::Entity hChild = oResult.m_vctSpawnedEntities[1u];
    const ecs::Entity hGrandChild = oResult.m_vctSpawnedEntities[2u];

    const auto* pChildTr = oRuntimeRegistry.TryGet<scene::Transform>(hChild);
    const auto* pGrandTr = oRuntimeRegistry.TryGet<scene::Transform>(hGrandChild);
    REQUIRE(pChildTr != nullptr);
    REQUIRE(pGrandTr != nullptr);
    REQUIRE(pChildTr->m_hParent == hRoot);
    REQUIRE(pGrandTr->m_hParent == hChild);

    // Verify world transform propagation on grandchild:
    // Root(2*i, 0, 0) + Child(0, 1.5, -2) + GrandChild(0, 0.25, -1) = (2*i, 1.75, -3)
    const core::math::Vec3 v3ExpectedGrandPos(static_cast<float>(uIdx) * 2.0f, 1.75f, -3.0f);
    REQUIRE(NearlyEqualVec3(pGrandTr->WorldPosition(), v3ExpectedGrandPos));

    // Verify RigidBody handle is valid and points back to hChild
    const auto* pRb = oRuntimeRegistry.TryGet<scene::RigidBody>(hChild);
    REQUIRE(pRb != nullptr);
    REQUIRE(oRuntimePhysics.IsValidBody(pRb->m_hBody));
    REQUIRE(oRuntimePhysics.GetUserEntity(pRb->m_hBody) == hChild);

    vctRoots.push_back(hRoot);
  }

  REQUIRE(oRuntimeRegistry.AliveCount() == kPrefabCount * 3u);
  REQUIRE(oRuntimePhysics.GetBodyCount() == kPrefabCount);

  // Destroy all 500 spawned prefab hierarchies and confirm zero entity or physics leaks
  uint32_t uTotalDestroyed = 0u;
  for (const ecs::Entity hRoot : vctRoots)
  {
    uTotalDestroyed += scene::CPrefabAsset::DestroySpawnedHierarchy(
        oRuntimeRegistry, hRoot, &oRuntimePhysics);
  }

  REQUIRE(uTotalDestroyed == kPrefabCount * 3u);
  REQUIRE(oRuntimeRegistry.AliveCount() == 0u);
  REQUIRE(oRuntimePhysics.GetBodyCount() == 0u);
}

TEST_CASE("F7-03a Deferred prefab spawn via ecs::CCommandBuffer", "[scene][prefab][F7-03a]")
{
  ecs::CRegistry oSrcRegistry;
  physics::CPhysicsWorld oSrcPhysics;
  const scene::CPrefabAsset oPrefab = BuildHierarchicalTestPrefab(oSrcRegistry, oSrcPhysics);

  ecs::CRegistry oRuntimeRegistry;
  scene::RegisterSceneComponents(oRuntimeRegistry);
  editor::RegisterEditorComponents(oRuntimeRegistry);
  psy::RegisterPsyComponents(oRuntimeRegistry);

  physics::CPhysicsWorld oRuntimePhysics;

  // Create an external parent entity in the live scene
  const ecs::Entity hExternalParent = editor::CreateSceneEntity(oRuntimeRegistry, "ExternalMount");
  scene::CTransformHierarchy::SetLocalPosition(
      oRuntimeRegistry, hExternalParent, core::math::Vec3(10.0f, 5.0f, 0.0f));

  ecs::CCommandBuffer oCmdBuffer;
  oCmdBuffer.Reserve(64u, 8192u);

  scene::SPrefabSpawnDesc oSpawnDesc{};
  oSpawnDesc.m_hParent = hExternalParent;
  oSpawnDesc.m_v3RootPosition = core::math::Vec3(1.0f, 0.0f, 0.0f);
  oSpawnDesc.m_bOverrideRootPosition = true;
  oSpawnDesc.m_bUpdateWorldTransforms = true;

  scene::SPrefabDeferredSpawnTicket oTicket{};
  REQUIRE(oPrefab.SpawnDeferred(oCmdBuffer, oTicket, oSpawnDesc));

  // Registry must remain untouched until Flush()
  REQUIRE(oRuntimeRegistry.AliveCount() == 1u);
  REQUIRE(oRuntimePhysics.GetBodyCount() == 0u);

  oCmdBuffer.Flush(oRuntimeRegistry);
  REQUIRE(oRuntimeRegistry.AliveCount() == 4u);

  scene::SPrefabSpawnResult oResult{};
  REQUIRE(scene::CPrefabAsset::FinalizeDeferredSpawn(
      oRuntimeRegistry, oCmdBuffer, oTicket, &oRuntimePhysics, &oResult));

  REQUIRE(oResult.m_hRootEntity.IsValid());
  REQUIRE(oResult.m_vctSpawnedEntities.size() == 3u);
  REQUIRE(oResult.m_vctCreatedPhysicsBodies.size() == 1u);
  REQUIRE(oRuntimePhysics.GetBodyCount() == 1u);

  const auto* pRootTr = oRuntimeRegistry.TryGet<scene::Transform>(oResult.m_hRootEntity);
  REQUIRE(pRootTr != nullptr);
  REQUIRE(pRootTr->m_hParent == hExternalParent);
  REQUIRE(NearlyEqualVec3(pRootTr->WorldPosition(), core::math::Vec3(11.0f, 5.0f, 0.0f)));

  // Destroy deferred spawned hierarchy without harming external parent
  const uint32_t uDestroyed = scene::CPrefabAsset::DestroySpawnedHierarchy(
      oRuntimeRegistry, oResult.m_hRootEntity, &oRuntimePhysics);
  REQUIRE(uDestroyed == 3u);
  REQUIRE(oRuntimeRegistry.AliveCount() == 1u);
  REQUIRE(oRuntimeRegistry.IsAlive(hExternalParent));
  REQUIRE(oRuntimePhysics.GetBodyCount() == 0u);
}

// =============================================================================
// F7-03b: Play-In-Editor (CPieSession) Round-Trip & Viewport Prefab Drop
// =============================================================================

TEST_CASE("F7-03b CPieSession Edit -> Play -> Mutate -> Stop restores exact state", "[editor][pie][F7-03b]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  // Build an edit-time scene with hierarchy, light, audio source, and PSY particles
  const ecs::Entity hHero = editor::CreateSceneEntity(oRegistry, "Hero");
  scene::CTransformHierarchy::SetLocalTRS(
      oRegistry,
      hHero,
      core::math::Vec3(3.0f, 1.0f, -4.0f),
      core::math::Quat::Identity(),
      core::math::Vec3(1.0f, 2.0f, 1.0f));
  oRegistry.Emplace<scene::Light>(
      hHero, scene::Light::MakePoint(core::math::Vec3(0.2f, 0.8f, 1.0f), 6.0f, 12.0f, false));

  const ecs::Entity hWeapon = editor::CreateSceneEntity(oRegistry, "HeroWeapon", hHero);
  scene::CTransformHierarchy::SetLocalPosition(
      oRegistry, hWeapon, core::math::Vec3(0.5f, 0.25f, -0.75f));

  scene::AudioSource oAudioComp{};
  oAudioComp.m_fVolume = 0.8f;
  oAudioComp.m_bLooping = true;
  oAudioComp.m_bPlayOnAwake = true;
  oRegistry.Emplace<scene::AudioSource>(hWeapon, oAudioComp);

  scene::AudioListener oListenerComp{};
  oListenerComp.m_fMasterVolume = 1.0f;
  oListenerComp.m_bActive = true;
  oRegistry.Emplace<scene::AudioListener>(hHero, oListenerComp);

  scene::CTransformHierarchy oHierarchy;
  oHierarchy.UpdateWorldTransforms(oRegistry);

  editor::CEditorState oEditorState;
  oEditorState.SelectEntity(hWeapon);

  // Wire subsystems: InputSystem, NullAudioBackend + AudioEcsSystem, PhysicsWorld, PsySystem
  input::CInputSystem oInputSystem;
  REQUIRE(oInputSystem.Initialize());
  REQUIRE(oInputSystem.PushContext("Editor"));
  REQUIRE(oInputSystem.IsContextActive(input::HashContextName("Editor")));

  audio::CNullAudioBackend oAudioBackend;
  REQUIRE(oAudioBackend.Initialize());
  audio::CAudioEcsSystem oAudioEcs;
  REQUIRE(oAudioEcs.Initialize(&oAudioBackend));

  physics::CPhysicsWorld oPhysicsWorld;
  psy::CParticleSystemEcsSystem oPsySystem;
  REQUIRE(oPsySystem.Initialize(16u));

  const psy::CParticleSystemAsset oVfxAsset = MakeMinimalPsyAsset();

  CMockPieGameHook oGameHook;

  editor::CPieSession oPie;
  editor::SPieSubsystemBindings oBindings{};
  oBindings.m_pPhysicsWorld = &oPhysicsWorld;
  oBindings.m_pInputSystem = &oInputSystem;
  oBindings.m_pAudioBackend = &oAudioBackend;
  oBindings.m_pAudioEcsSystem = &oAudioEcs;
  oBindings.m_pPsyEcsSystem = &oPsySystem;
  oPie.BindSubsystems(oBindings);
  oPie.SetGameHook(&oGameHook);
  oPie.SetViewportDimensions(1600, 900);

  // --- StartPlay: Edit -> Play ---
  std::string sError;
  REQUIRE(oPie.StartPlay(oRegistry, &oEditorState, &sError));
  REQUIRE(oPie.IsPlaying());
  REQUIRE(oPie.IsActive());
  REQUIRE(!oPie.GetSnapshotJson().empty());
  REQUIRE(oGameHook.m_uStartCount == 1u);
  REQUIRE(oGameHook.m_iLastViewportWidth == 1600);
  REQUIRE(oGameHook.m_iLastViewportHeight == 900);

  // Verify input context switched Editor -> Gameplay
  REQUIRE(oInputSystem.IsContextActive(input::HashContextName("Gameplay")));
  REQUIRE(!oInputSystem.IsContextActive(input::HashContextName("Editor")));

  // --- Mutate entities aggressively during Play ---
  scene::CTransformHierarchy::SetLocalPosition(
      oRegistry, hHero, core::math::Vec3(99.0f, -50.0f, 123.0f));
  REQUIRE(editor::RenameEntity(oRegistry, hHero, "MutatedHero"));
  oRegistry.Get<scene::Light>(hHero).m_fIntensity = 999.0f;

  // Spawn temporary gameplay entity with physics body and PSY particle system
  const ecs::Entity hProjectile = editor::CreateSceneEntity(oRegistry, "TempProjectile");
  physics::SPhysicsBodyDesc oProjBody{};
  oProjBody.m_eType = physics::EBodyType::Dynamic;
  oProjBody.m_oShape = physics::SBodyShape::MakeSphere(0.25f);
  oProjBody.m_hEntity = hProjectile;
  const scene::PhysicsBodyHandle hBody = oPhysicsWorld.CreateBody(oProjBody);
  REQUIRE(hBody.IsValid());
  scene::RigidBody oProjRb{};
  oProjRb.m_hBody = hBody;
  oRegistry.Emplace<scene::RigidBody>(hProjectile, oProjRb);

  psy::ParticleSystemComponent oProjPsy{};
  oProjPsy.m_pDirectAsset = &oVfxAsset;
  oProjPsy.m_bPlayOnAwake = true;
  oRegistry.Emplace<psy::ParticleSystemComponent>(hProjectile, oProjPsy);

  // Tick simulation (runs fixed update, update, particles, audio, RenderUI)
  oPie.Tick(oRegistry, 1.0f / 60.0f);
  oPie.Tick(oRegistry, 1.0f / 60.0f);

  REQUIRE(oPie.GetSimulatedTickCount() == 2ull);
  REQUIRE(oGameHook.m_uFixedUpdateCount >= 2u);
  REQUIRE(oGameHook.m_uUpdateCount == 2u);
  REQUIRE(oGameHook.m_uRenderUiCount == 2u);
  REQUIRE(oAudioEcs.GetTrackedVoiceCount() >= 1u);
  REQUIRE(oPsySystem.GetPool().ActiveCount() == 1u);
  REQUIRE(oPhysicsWorld.GetBodyCount() == 1u);

  // Test Pause + StepSingleFrame
  REQUIRE(oPie.SetPaused(oRegistry, true));
  REQUIRE(oPie.IsPaused());
  REQUIRE(oGameHook.m_bLastPausedState);
  oPie.Tick(oRegistry, 1.0f / 60.0f);
  REQUIRE(oPie.GetSimulatedTickCount() == 2ull); // Must not advance while paused
  oPie.StepSingleFrame(oRegistry, 1.0f / 60.0f);
  REQUIRE(oPie.GetSimulatedTickCount() == 3ull);
  REQUIRE(oPie.IsPaused());

  // Destroy an original entity during Play
  REQUIRE(oRegistry.DestroyEntity(hWeapon));
  REQUIRE(oRegistry.AliveCount() == 2u);

  // --- StopPlay: Play -> Edit (exact restoration & subsystem hygiene) ---
  REQUIRE(oPie.StopPlay(oRegistry, &oEditorState, &sError));
  REQUIRE(oPie.GetState() == editor::EPieState::Stopped);
  REQUIRE(!oPie.IsActive());
  REQUIRE(oGameHook.m_uStopCount == 1u);

  // Verify input context restored Gameplay -> Editor
  REQUIRE(oInputSystem.IsContextActive(input::HashContextName("Editor")));
  REQUIRE(!oInputSystem.IsContextActive(input::HashContextName("Gameplay")));
  REQUIRE(!oInputSystem.IsContextActive(input::HashContextName("Paused")));

  // Verify all simulation audio voices, PSY instances, and physics bodies were cleaned up
  REQUIRE(oAudioEcs.GetTrackedVoiceCount() == 0u);
  REQUIRE(oAudioBackend.ActiveSourceCount() == 0u);
  REQUIRE(oPsySystem.GetPool().ActiveCount() == 0u);
  REQUIRE(oPhysicsWorld.GetBodyCount() == 0u);

  // Verify exact restored ECS state
  REQUIRE(oRegistry.AliveCount() == 2u);
  std::vector<ecs::Entity> vctRestored;
  oRegistry.GetAliveEntities(vctRestored);
  REQUIRE(vctRestored.size() == 2u);

  const ecs::Entity hRestoredHero = vctRestored[0u];
  const ecs::Entity hRestoredWeapon = vctRestored[1u];

  REQUIRE(std::string(oRegistry.Get<editor::SEntityName>(hRestoredHero).GetName()) == "Hero");
  REQUIRE(std::string(oRegistry.Get<editor::SEntityName>(hRestoredWeapon).GetName()) == "HeroWeapon");

  const auto& roHeroTr = oRegistry.Get<scene::Transform>(hRestoredHero);
  const auto& roWeaponTr = oRegistry.Get<scene::Transform>(hRestoredWeapon);
  REQUIRE(NearlyEqualVec3(roHeroTr.m_v3LocalPosition, core::math::Vec3(3.0f, 1.0f, -4.0f)));
  REQUIRE(NearlyEqualVec3(roHeroTr.m_v3LocalScale, core::math::Vec3(1.0f, 2.0f, 1.0f)));
  REQUIRE(roWeaponTr.m_hParent == hRestoredHero);
  REQUIRE(NearlyEqualVec3(roWeaponTr.m_v3LocalPosition, core::math::Vec3(0.5f, 0.25f, -0.75f)));
  REQUIRE(std::fabs(oRegistry.Get<scene::Light>(hRestoredHero).m_fIntensity - 6.0f) < 1.0e-5f);
  REQUIRE(std::fabs(oRegistry.Get<scene::AudioSource>(hRestoredWeapon).m_fVolume - 0.8f) < 1.0e-5f);
  REQUIRE(!oRegistry.Get<scene::AudioSource>(hRestoredWeapon).m_hRuntimeSource.IsValid());

  // Verify editor selection was restored to HeroWeapon
  REQUIRE(oEditorState.GetSelectedEntity() == hRestoredWeapon);

  oPsySystem.Shutdown();
  oAudioEcs.Shutdown();
  oAudioBackend.Shutdown();
  oInputSystem.Shutdown();
}

TEST_CASE("F7-03b CPieSession InstantiatePrefabFromViewportDrop", "[editor][pie][prefab][F7-03b]")
{
  // Prepare a .prefab file on disk and register CPrefabLoader in CAssetManager
  ecs::CRegistry oSrcRegistry;
  physics::CPhysicsWorld oSrcPhysics;
  const scene::CPrefabAsset oPrefab = BuildHierarchicalTestPrefab(oSrcRegistry, oSrcPhysics);

  const std::filesystem::path oTempDir =
      std::filesystem::temp_directory_path() / "enginev4_f7_03_pie_drop_test";
  std::error_code oEc;
  std::filesystem::create_directories(oTempDir, oEc);
  const std::filesystem::path oPrefabFile = oTempDir / "crate.prefab";
  std::string sError;
  REQUIRE(scene::CPrefabLoader::SaveToFile(oPrefabFile.string(), oPrefab, true, &sError));

  assets::CAssetManager oAssetManager;
  oAssetManager.SetAssetRoot(oTempDir.string());
  REQUIRE(oAssetManager.RegisterLoader<scene::CPrefabAsset>(
      assets::kExtPrefab, std::make_unique<scene::CPrefabLoader>()));

  ecs::CRegistry oEditorRegistry;
  scene::RegisterSceneComponents(oEditorRegistry);
  editor::RegisterEditorComponents(oEditorRegistry);
  psy::RegisterPsyComponents(oEditorRegistry);

  physics::CPhysicsWorld oPhysicsWorld;
  editor::CEditorState oEditorState;

  // 1) Ray pointing downward at 45 degrees from (0, 5, 0) -> intersects Y = 0 plane at (0, 0, -5)
  editor::SRay oGroundRay{};
  oGroundRay.m_v3Origin = core::math::Vec3(0.0f, 5.0f, 0.0f);
  oGroundRay.m_v3Direction = core::math::Normalize(core::math::Vec3(0.0f, -1.0f, -1.0f));

  const ecs::Entity hDroppedGround = editor::CPieSession::InstantiatePrefabFromViewportDrop(
      oEditorRegistry,
      oAssetManager,
      "crate.prefab",
      oGroundRay,
      8.0f,
      &oPhysicsWorld,
      &oEditorState,
      &sError);

  INFO("Drop error: " << sError);
  REQUIRE(hDroppedGround.IsValid());
  REQUIRE(oEditorState.GetSelectedEntity() == hDroppedGround);
  REQUIRE(oEditorRegistry.AliveCount() == 3u);
  REQUIRE(oPhysicsWorld.GetBodyCount() == 1u);

  const auto* pGroundTr = oEditorRegistry.TryGet<scene::Transform>(hDroppedGround);
  REQUIRE(pGroundTr != nullptr);
  REQUIRE(NearlyEqualVec3(pGroundTr->m_v3LocalPosition, core::math::Vec3(0.0f, 0.0f, -5.0f)));

  // 2) Ray pointing upward (misses geometry and Y = 0 plane) -> falls back to _fFallbackDistance = 7.0
  editor::SRay oSkyRay{};
  oSkyRay.m_v3Origin = core::math::Vec3(1.0f, 2.0f, 3.0f);
  oSkyRay.m_v3Direction = core::math::Vec3(0.0f, 1.0f, 0.0f);

  const ecs::Entity hDroppedSky = editor::CPieSession::InstantiatePrefabFromViewportDrop(
      oEditorRegistry,
      oAssetManager,
      "crate.prefab",
      oSkyRay,
      7.0f,
      &oPhysicsWorld,
      &oEditorState,
      &sError);

  REQUIRE(hDroppedSky.IsValid());
  REQUIRE(oEditorState.GetSelectedEntity() == hDroppedSky);
  const auto* pSkyTr = oEditorRegistry.TryGet<scene::Transform>(hDroppedSky);
  REQUIRE(pSkyTr != nullptr);
  REQUIRE(NearlyEqualVec3(pSkyTr->m_v3LocalPosition, core::math::Vec3(1.0f, 9.0f, 3.0f)));

  std::filesystem::remove_all(oTempDir, oEc);
}
