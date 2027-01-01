#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/CommandBuffer.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/MetricsPanel.h"
#include "editor/ParticleInspectorPanel.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemComponent.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/PsyDebugDraw.h"
#include "psy/PsyExpressionCompiler.h"
#include "psy/PsyHotReloader.h"
#include "psy/PsyLoader.h"
#include "psy/PsyRenderPass.h"
#include "render/DebugDraw.h"
#include "render/ImGuiPass.h"
#include "render/PsyParticleDemo.h"
#include "render/RenderDevice.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace
{

[[nodiscard]] std::filesystem::path GetAssetsRoot()
{
  const std::filesystem::path oThisFile(__FILE__);
  return oThisFile.parent_path().parent_path().parent_path() / "assets";
}

void VerifyAllChannelsFinite(const psy::CParticleSystemInstance& _roInstance)
{
  const uint32_t uSetCount = _roInstance.GetSetCount();
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const psy::SParticleSetRuntimeState* pSet = _roInstance.GetSetState(uSetIdx);
    REQUIRE(pSet != nullptr);

    const psy::CParticleStorage& roStorage = pSet->m_oStorage;
    const psy::CChannelStore& roStore = roStorage.GetStore();
    const psy::SActiveSpans oSpans = roStorage.GetActiveSpans();

    const psy::EBuiltInChannel aeFloatChannels[] = {
        psy::EBuiltInChannel::Age,
        psy::EBuiltInChannel::Lifetime,
        psy::EBuiltInChannel::PosX,
        psy::EBuiltInChannel::PosY,
        psy::EBuiltInChannel::PosZ,
        psy::EBuiltInChannel::VelX,
        psy::EBuiltInChannel::VelY,
        psy::EBuiltInChannel::VelZ,
        psy::EBuiltInChannel::SizeX,
        psy::EBuiltInChannel::SizeY,
        psy::EBuiltInChannel::SizeZ,
        psy::EBuiltInChannel::ColorR,
        psy::EBuiltInChannel::ColorG,
        psy::EBuiltInChannel::ColorB,
        psy::EBuiltInChannel::ColorA};

    for (psy::EBuiltInChannel eCh : aeFloatChannels)
    {
      const float* pfData = roStore.GetFloat(psy::ToChannelId(eCh));
      if (pfData == nullptr)
      {
        continue;
      }
      for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
      {
        const uint32_t uBegin = oSpans.m_aoSpans[uSpan].m_uOffset;
        const uint32_t uEnd = uBegin + oSpans.m_aoSpans[uSpan].m_uCount;
        for (uint32_t i = uBegin; i < uEnd; ++i)
        {
          REQUIRE(std::isfinite(pfData[i]));
        }
      }
    }

    const core::math::AABB& roBounds = pSet->m_oWorldBounds;
    REQUIRE(std::isfinite(roBounds.m_v3Min.m_fX));
    REQUIRE(std::isfinite(roBounds.m_v3Min.m_fY));
    REQUIRE(std::isfinite(roBounds.m_v3Min.m_fZ));
    REQUIRE(std::isfinite(roBounds.m_v3Max.m_fX));
    REQUIRE(std::isfinite(roBounds.m_v3Max.m_fY));
    REQUIRE(std::isfinite(roBounds.m_v3Max.m_fZ));
  }
}

[[nodiscard]] bool LoadPsyFileWithExpressions(
    const std::filesystem::path& _roPath,
    psy::CParticleSystemAsset& _roOutAsset,
    psy::SPsyLoadResult& _roOutResult)
{
  psy::SPsyLoadOptions oOpts{};
  oOpts.m_oExpressionCompiler = psy::MakeExpressionCompilerHook();
  return psy::CPsyLoader::LoadFromFile(_roPath.string(), _roOutAsset, &_roOutResult, oOpts);
}

} // namespace

TEST_CASE("ParticleSystemComponent lifecycle, Transform sync, Blackboard overrides, and autoDestroy with sub-emitters",
          "[psy][ecs][F6-04b]")
{
  constexpr const char* kLifecycleJson = R"json(
  {
    "schemaVersion": 1,
    "name": "LifecycleSubEmitterTest",
    "system": {
      "duration": 0.4,
      "loop": false,
      "simulationSpace": "World",
      "stopPolicy": "Complete",
      "baseSeed": 777,
      "deterministicSeed": true,
      "boundsMode": "Dynamic",
      "clock": {
        "timeMode": "Scaled",
        "useFixedStep": true,
        "fixedDeltaTime": 0.05,
        "maxDeltaTime": 0.1,
        "maxFixedSteps": 4
      }
    },
    "sets": [
      {
        "name": "ParentSet",
        "maxParticles": 32,
        "eventBufferCapacity": 32,
        "duration": 0.1,
        "loop": false,
        "stopPolicy": "Complete",
        "emitDeathEvents": true,
        "channels": [
          "Particle.Age",
          "Particle.Lifetime",
          "Particle.Pos",
          "Particle.Vel",
          "Particle.SizeX"
        ],
        "modules": [
          {
            "stage": "Emitter",
            "type": "Emitter",
            "params": {
              "spawnRate": 0.0,
              "burst": [0.0, 4.0, 1.0, 0.0],
              "shapeType": 0
            }
          },
          {
            "stage": "Initializer",
            "type": "InitLifetime",
            "params": { "min": 0.1, "max": 0.1 }
          },
          {
            "stage": "Updater",
            "type": "BlackboardParam",
            "targetChannel": "Particle.SizeX",
            "params": {
              "paramName": "CustomScale",
              "fallback": 0.5
            }
          }
        ]
      },
      {
        "name": "ChildSet",
        "maxParticles": 64,
        "eventBufferCapacity": 16,
        "duration": 0.4,
        "loop": false,
        "stopPolicy": "Complete",
        "channels": [
          "Particle.Age",
          "Particle.Lifetime",
          "Particle.Pos",
          "Particle.Vel",
          "Particle.SizeX"
        ],
        "eventHandlers": [
          {
            "sourceSet": "ParentSet",
            "eventType": "Death",
            "spawnCountMin": 2,
            "spawnCountMax": 2,
            "spawnProbability": 1.0,
            "inheritPosition": true
          }
        ],
        "modules": [
          {
            "stage": "Initializer",
            "type": "InitLifetime",
            "params": { "min": 0.35, "max": 0.35 }
          },
          {
            "stage": "Initializer",
            "type": "InitSize",
            "params": { "value": [0.25, 0.25, 0.25] }
          }
        ]
      }
    ]
  }
  )json";

  psy::CParticleSystemAsset oAsset{};
  psy::SPsyLoadResult oLoadRes{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(kLifecycleJson, oAsset, &oLoadRes));
  REQUIRE_FALSE(oLoadRes.HasErrors());

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  psy::CParticleSystemEcsSystem oPsySystem;
  REQUIRE(oPsySystem.Initialize(16u));

  const ecs::Entity hEntity = oRegistry.CreateEntity();
  scene::Transform& rTransform = oRegistry.Emplace<scene::Transform>(hEntity);
  scene::CTransformHierarchy::SetLocalPosition(rTransform, core::math::Vec3(5.0f, 2.0f, -3.0f));
  scene::CTransformHierarchy oTransformSystem;
  oTransformSystem.UpdateWorldTransforms(oRegistry);

  psy::ParticleSystemComponent& rComp = oRegistry.Emplace<psy::ParticleSystemComponent>(hEntity);
  rComp.m_pDirectAsset = &oAsset;
  rComp.m_bPlayOnAwake = false;
  rComp.m_bAutoDestroy = true;
  rComp.m_bUseCustomSeed = true;
  rComp.m_uSeed = 12345ULL;
  REQUIRE(rComp.m_oBlackboardOverrides.SetFloat(psy::HashParamName("CustomScale"), 2.75f));

  ecs::CCommandBuffer oCmdBuffer;
  const psy::SPsyFrameTime oStep = psy::SPsyFrameTime::Uniform(0.05f);

  // Before Play, entity must remain alive and not auto-destroy.
  oPsySystem.Tick(oRegistry, oStep, &oCmdBuffer);
  oCmdBuffer.Flush(oRegistry);
  REQUIRE(oRegistry.IsAlive(hEntity));
  REQUIRE(oPsySystem.TryGetInstance(oRegistry, hEntity) == nullptr);

  // Play and tick once -> 4 parent particles spawned at Transform position with Blackboard override.
  REQUIRE(oPsySystem.Play(oRegistry, hEntity));
  oPsySystem.Tick(oRegistry, oStep, &oCmdBuffer);
  oCmdBuffer.Flush(oRegistry);
  REQUIRE(oRegistry.IsAlive(hEntity));

  const psy::CParticleSystemInstance* pInst = oPsySystem.TryGetInstance(oRegistry, hEntity);
  REQUIRE(pInst != nullptr);
  REQUIRE(pInst->IsPlaying());
  REQUIRE(pInst->GetSetState(0u)->m_oStorage.AliveCount() == 4u);

  const float* pfPosX = pInst->GetSetState(0u)->m_oStorage.GetStore().GetFloat(
      psy::ToChannelId(psy::EBuiltInChannel::PosX));
  const float* pfSizeX = pInst->GetSetState(0u)->m_oStorage.GetStore().GetFloat(
      psy::ToChannelId(psy::EBuiltInChannel::SizeX));
  REQUIRE(pfPosX != nullptr);
  REQUIRE(pfSizeX != nullptr);
  CHECK(pfPosX[0] == Catch::Approx(5.0f).margin(1e-4f));
  CHECK(pfSizeX[0] == Catch::Approx(2.75f).margin(1e-4f));

  // Pause must freeze age and particle count.
  const float fAgeBeforePause = pInst->GetSystemAge();
  REQUIRE(oPsySystem.Pause(oRegistry, hEntity));
  oPsySystem.Tick(oRegistry, oStep, &oCmdBuffer);
  oCmdBuffer.Flush(oRegistry);
  CHECK(pInst->IsPaused());
  CHECK(pInst->GetSystemAge() == Catch::Approx(fAgeBeforePause));

  // Manual Burst while playing.
  REQUIRE(oPsySystem.Play(oRegistry, hEntity));
  REQUIRE(oPsySystem.TriggerBurst(oRegistry, hEntity, 0u, 3u));
  oPsySystem.Tick(oRegistry, oStep, &oCmdBuffer);
  oCmdBuffer.Flush(oRegistry);
  CHECK(pInst->GetSetState(0u)->m_oStorage.AliveCount() >= 3u);

  // Restart resets cleanly and resumes Playing.
  REQUIRE(oPsySystem.Restart(oRegistry, hEntity, true));
  CHECK(pInst->GetTotalOccupiedParticles() == 0u);
  CHECK(pInst->IsPlaying());

  // Advance until parent dies and child sub-emitter spawns; entity MUST stay alive while children live!
  bool bObservedChildrenAliveAfterParentDied = false;
  for (uint32_t uFrame = 0u; uFrame < 30u; ++uFrame)
  {
    oPsySystem.Tick(oRegistry, oStep, &oCmdBuffer);
    if (oRegistry.IsAlive(hEntity))
    {
      const psy::CParticleSystemInstance* pLive = oPsySystem.TryGetInstance(oRegistry, hEntity);
      if (pLive != nullptr)
      {
        const uint32_t uParentOcc = pLive->GetSetState(0u)->m_oStorage.OccupiedCount();
        const uint32_t uChildOcc = pLive->GetSetState(1u)->m_oStorage.OccupiedCount();
        if ((uParentOcc == 0u) && (uChildOcc > 0u))
        {
          bObservedChildrenAliveAfterParentDied = true;
          CHECK(oCmdBuffer.IsEmpty());
        }
      }
    }
    oCmdBuffer.Flush(oRegistry);
    if (!oRegistry.IsAlive(hEntity))
    {
      break;
    }
  }

  REQUIRE(bObservedChildrenAliveAfterParentDied);
  REQUIRE_FALSE(oRegistry.IsAlive(hEntity));
  CHECK(oPsySystem.GetPool().ActiveCount() == 0u);
}

TEST_CASE("Deterministic Scrubbing via Reset+Warmup matches step-by-step simulation bit-for-bit",
          "[psy][scrubbing][F6-04b]")
{
  const std::filesystem::path oFirePath = GetAssetsRoot() / "vfx" / "fire_torch.psy";
  psy::CParticleSystemAsset oAsset{};
  psy::SPsyLoadResult oLoadRes{};
  REQUIRE(LoadPsyFileWithExpressions(oFirePath, oAsset, oLoadRes));
  REQUIRE_FALSE(oLoadRes.HasErrors());

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  psy::CParticleSystemEcsSystem oPsySystem;
  REQUIRE(oPsySystem.Initialize(8u));

  const ecs::Entity hStepByStep = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hStepByStep);
  auto& rCompA = oRegistry.Emplace<psy::ParticleSystemComponent>(hStepByStep);
  rCompA.m_pDirectAsset = &oAsset;
  rCompA.m_bUseCustomSeed = true;
  rCompA.m_uSeed = 99991ULL;
  rCompA.m_bPlayOnAwake = false;

  const ecs::Entity hScrubbed = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hScrubbed);
  auto& rCompB = oRegistry.Emplace<psy::ParticleSystemComponent>(hScrubbed);
  rCompB.m_pDirectAsset = &oAsset;
  rCompB.m_bUseCustomSeed = true;
  rCompB.m_uSeed = 99991ULL;
  rCompB.m_bPlayOnAwake = false;

  scene::CTransformHierarchy oTransformSystem;
  oTransformSystem.UpdateWorldTransforms(oRegistry);

  constexpr float kStepDt = 1.0f / 64.0f;
  constexpr uint32_t kSteps = 32u;
  constexpr float kTargetTime = kStepDt * static_cast<float>(kSteps);

  // Entity B: Play first, advance arbitrarily, then ScrubEntity back to kTargetTime.
  // (Entity A has m_bPlayOnAwake = false so it stays dormant during Entity B's arbitrary advance.)
  REQUIRE(oPsySystem.Play(oRegistry, hScrubbed));
  for (uint32_t i = 0u; i < 12u; ++i)
  {
    oPsySystem.Tick(oRegistry, psy::SPsyFrameTime::Uniform(kStepDt));
  }

  // Entity A: Restart(true) + 30 explicit single fixed steps from t = 0.
  REQUIRE(oPsySystem.Restart(oRegistry, hStepByStep, true));
  psy::CParticleSystemInstance* pInstA = oPsySystem.TryGetInstance(oRegistry, hStepByStep);
  REQUIRE(pInstA != nullptr);
  const psy::CNullDataProvider oNullProvider{};
  for (uint32_t i = 0u; i < kSteps; ++i)
  {
    pInstA->ExecuteSingleStep(kStepDt, oNullProvider, nullptr, nullptr, false);
  }

  editor::CParticleInspectorPanel oPanel;
  editor::SParticleInspectorConfig oPanelCfg{};
  oPanelCfg.m_fMaxScrubTimeSeconds = 5.0f;
  oPanelCfg.m_fScrubStepDeltaTime = kStepDt;
  oPanelCfg.m_uMaxScrubWarmupSteps = 256u;
  oPanel.SetConfig(oPanelCfg);

  const psy::SParticleTickStats oScrubStats =
      oPanel.ScrubEntity(oRegistry, oPsySystem, hScrubbed, kTargetTime);
  CHECK(oScrubStats.m_uWarmupStepsExecuted == kSteps);
  CHECK_FALSE(oScrubStats.m_bFixedStepsClamped);

  const psy::CParticleSystemInstance* pInstB = oPsySystem.TryGetInstance(oRegistry, hScrubbed);
  REQUIRE(pInstB != nullptr);

  // Verify bit-for-bit parity across all sets.
  REQUIRE(pInstA->GetSetCount() == pInstB->GetSetCount());
  REQUIRE(pInstA->GetTotalAliveParticles() > 0u);
  REQUIRE(pInstA->GetTotalAliveParticles() == pInstB->GetTotalAliveParticles());

  for (uint32_t uSetIdx = 0u; uSetIdx < pInstA->GetSetCount(); ++uSetIdx)
  {
    const auto& roStoreA = pInstA->GetSetState(uSetIdx)->m_oStorage;
    const auto& roStoreB = pInstB->GetSetState(uSetIdx)->m_oStorage;
    REQUIRE(roStoreA.AliveCount() == roStoreB.AliveCount());

    const uint32_t* puIdA = roStoreA.GetStore().GetUInt(psy::ToChannelId(psy::EBuiltInChannel::ParticleId));
    const uint32_t* puIdB = roStoreB.GetStore().GetUInt(psy::ToChannelId(psy::EBuiltInChannel::ParticleId));
    const float* pfPosXA = roStoreA.GetStore().GetFloat(psy::ToChannelId(psy::EBuiltInChannel::PosX));
    const float* pfPosXB = roStoreB.GetStore().GetFloat(psy::ToChannelId(psy::EBuiltInChannel::PosX));
    const float* pfPosYA = roStoreA.GetStore().GetFloat(psy::ToChannelId(psy::EBuiltInChannel::PosY));
    const float* pfPosYB = roStoreB.GetStore().GetFloat(psy::ToChannelId(psy::EBuiltInChannel::PosY));

    for (uint32_t i = 0u; i < roStoreA.AliveCount(); ++i)
    {
      CHECK(puIdA[i] == puIdB[i]);
      CHECK(pfPosXA[i] == pfPosXB[i]);
      CHECK(pfPosYA[i] == pfPosYB[i]);
    }
  }

  // Verify maxWarmupSteps cap prevents frame stall on huge scrub time.
  oPanelCfg.m_fMaxScrubTimeSeconds = 100.0f;
  oPanelCfg.m_uMaxScrubWarmupSteps = 16u;
  oPanel.SetConfig(oPanelCfg);
  const psy::SParticleTickStats oClampedStats =
      oPanel.ScrubEntity(oRegistry, oPsySystem, hScrubbed, 20.0f);
  CHECK(oClampedStats.m_uWarmupStepsExecuted == 16u);
  CHECK(oClampedStats.m_bFixedStepsClamped);
}

TEST_CASE("All 3 validation .psy effects load, simulate without NaNs, integrate DebugDraw, MetricsPanel, and ImGui Inspector",
          "[psy][assets][editor][F6-04b]")
{
  const std::filesystem::path oAssetsRoot = GetAssetsRoot();
  const std::filesystem::path oFirePath = oAssetsRoot / "vfx" / "fire_torch.psy";
  const std::filesystem::path oExplosionPath = oAssetsRoot / "vfx" / "explosion_impact.psy";
  const std::filesystem::path oSpellPath = oAssetsRoot / "vfx" / "spell_trail.psy";
  const std::filesystem::path oDemoScenePath = oAssetsRoot / "scenes" / "psy_vfx_demo.scene";

  psy::CParticleSystemAsset oFireAsset{};
  psy::CParticleSystemAsset oExplosionAsset{};
  psy::CParticleSystemAsset oSpellAsset{};
  psy::SPsyLoadResult oResFire{}, oResExplosion{}, oResSpell{};

  REQUIRE(LoadPsyFileWithExpressions(oFirePath, oFireAsset, oResFire));
  REQUIRE_FALSE(oResFire.HasErrors());
  REQUIRE(oFireAsset.GetSetCount() == 2u);
  CHECK(oFireAsset.GetConfig().m_oClockConfig.m_fWarmupTime > 0.0f);

  REQUIRE(LoadPsyFileWithExpressions(oExplosionPath, oExplosionAsset, oResExplosion));
  REQUIRE_FALSE(oResExplosion.HasErrors());
  REQUIRE(oExplosionAsset.GetSetCount() == 2u);
  REQUIRE(oExplosionAsset.GetExpressions().size() == 2u);
  CHECK(oExplosionAsset.GetExpressions()[0].m_bCompiled);
  CHECK(oExplosionAsset.GetExpressions()[1].m_bCompiled);

  REQUIRE(LoadPsyFileWithExpressions(oSpellPath, oSpellAsset, oResSpell));
  REQUIRE_FALSE(oResSpell.HasErrors());
  REQUIRE(oSpellAsset.GetSetCount() == 2u);
  CHECK(oSpellAsset.GetSet(0u)->m_eCompactionMode == psy::ECompactionMode::RingBufferFIFO);
  CHECK(oSpellAsset.GetConfig().m_eBoundsMode == psy::EBoundsMode::Fixed);

  // Verify demo scene file loads cleanly.
  {
    ecs::CRegistry oSceneReg;
    scene::RegisterSceneComponents(oSceneReg);
    editor::RegisterEditorComponents(oSceneReg);
    scene::SSceneDeserializeResult oSceneRes{};
    std::string sSceneErr;
    REQUIRE(scene::CSceneSerializer::LoadFromFile(
        oDemoScenePath.string(), oSceneReg, {}, &oSceneRes, &sSceneErr));
    CHECK(oSceneRes.m_uEntityCount == 3u);
  }

  // Simulate all 3 effects simultaneously in ECS.
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  psy::RegisterPsyComponents(oRegistry);

  psy::CParticleSystemEcsSystem oPsySystem;
  REQUIRE(oPsySystem.Initialize(16u));

  const ecs::Entity hFire = editor::CreateSceneEntity(oRegistry, "FireTorch");
  scene::CTransformHierarchy::SetLocalPosition(
      oRegistry.Get<scene::Transform>(hFire), core::math::Vec3(-3.0f, 0.0f, 0.0f));
  auto& rFireComp = oRegistry.Emplace<psy::ParticleSystemComponent>(hFire);
  rFireComp.m_pDirectAsset = &oFireAsset;
  rFireComp.m_bDebugDrawBounds = true;
  rFireComp.m_bDebugDrawEmitters = true;

  const ecs::Entity hExplosion = editor::CreateSceneEntity(oRegistry, "ExplosionImpact");
  scene::CTransformHierarchy::SetLocalPosition(
      oRegistry.Get<scene::Transform>(hExplosion), core::math::Vec3(0.0f, 0.5f, 0.0f));
  auto& rExpComp = oRegistry.Emplace<psy::ParticleSystemComponent>(hExplosion);
  rExpComp.m_pDirectAsset = &oExplosionAsset;
  rExpComp.m_bAutoDestroy = true;
  rExpComp.m_bDebugDrawBounds = true;
  rExpComp.m_bDebugDrawEmitters = true;

  const ecs::Entity hSpell = editor::CreateSceneEntity(oRegistry, "SpellTrail");
  scene::CTransformHierarchy::SetLocalPosition(
      oRegistry.Get<scene::Transform>(hSpell), core::math::Vec3(3.0f, 0.5f, 0.0f));
  auto& rSpellComp = oRegistry.Emplace<psy::ParticleSystemComponent>(hSpell);
  rSpellComp.m_pDirectAsset = &oSpellAsset;
  rSpellComp.m_bDebugDrawBounds = true;
  rSpellComp.m_bDebugDrawEmitters = true;
  REQUIRE(rSpellComp.m_oBlackboardOverrides.SetFloat(psy::HashParamName("TrailWidth"), 0.55f));
  REQUIRE(rSpellComp.m_oBlackboardOverrides.SetFloat(psy::HashParamName("ShardScale"), 0.33f));

  scene::CTransformHierarchy oTransformSystem;
  oTransformSystem.UpdateWorldTransforms(oRegistry);

  // Tick frame 0: FireTorch warmup should immediately yield live particles; Explosion burst spawns Shrapnel.
  ecs::CCommandBuffer oCmdBuffer;
  const psy::SPsyFrameTime oFrameDt = psy::SPsyFrameTime::Uniform(1.0f / 60.0f);
  oPsySystem.Tick(oRegistry, oFrameDt, &oCmdBuffer);
  oCmdBuffer.Flush(oRegistry);

  const psy::CParticleSystemInstance* pFireInst = oPsySystem.TryGetInstance(oRegistry, hFire);
  const psy::CParticleSystemInstance* pExpInst = oPsySystem.TryGetInstance(oRegistry, hExplosion);
  const psy::CParticleSystemInstance* pSpellInst = oPsySystem.TryGetInstance(oRegistry, hSpell);
  REQUIRE(pFireInst != nullptr);
  REQUIRE(pExpInst != nullptr);
  REQUIRE(pSpellInst != nullptr);
  CHECK(pFireInst->GetSetState(0u)->m_oStorage.AliveCount() > 0u);
  CHECK(pExpInst->GetSetState(0u)->m_oStorage.AliveCount() > 0u);

  // Advance 90 frames (1.5s) and verify finite channels, sub-emitter activity, and Explosion autoDestroy.
  bool bObservedFireEmbers = false;
  bool bObservedSpellRibbonAndMesh = false;
  for (uint32_t uFrame = 0u; uFrame < 90u; ++uFrame)
  {
    oPsySystem.Tick(oRegistry, oFrameDt, &oCmdBuffer);
    if (const auto* pF = oPsySystem.TryGetInstance(oRegistry, hFire))
    {
      VerifyAllChannelsFinite(*pF);
      if (pF->GetSetState(1u)->m_oStorage.AliveCount() > 0u)
      {
        bObservedFireEmbers = true;
      }
    }
    if (const auto* pE = oPsySystem.TryGetInstance(oRegistry, hExplosion))
    {
      VerifyAllChannelsFinite(*pE);
    }
    if (const auto* pS = oPsySystem.TryGetInstance(oRegistry, hSpell))
    {
      VerifyAllChannelsFinite(*pS);
      if ((pS->GetSetState(0u)->m_oStorage.AliveCount() > 0u) &&
          (pS->GetSetState(1u)->m_oStorage.AliveCount() > 0u))
      {
        bObservedSpellRibbonAndMesh = true;
        const float* pfRibbonW = pS->GetSetState(0u)->m_oStorage.GetStore().GetFloat(
            psy::ToChannelId(psy::EBuiltInChannel::SizeX));
        const float* pfShardS = pS->GetSetState(1u)->m_oStorage.GetStore().GetFloat(
            psy::ToChannelId(psy::EBuiltInChannel::SizeX));
        REQUIRE(pfRibbonW != nullptr);
        REQUIRE(pfShardS != nullptr);
        const psy::SActiveSpans oRibbonSpans = pS->GetSetState(0u)->m_oStorage.GetActiveSpans();
        CHECK(pfRibbonW[oRibbonSpans.m_aoSpans[0].m_uOffset] == Catch::Approx(0.55f).margin(1e-4f));
        CHECK(pfShardS[0] == Catch::Approx(0.33f).margin(1e-4f));
      }
    }
    oCmdBuffer.Flush(oRegistry);
  }

  CHECK(bObservedFireEmbers);
  CHECK(bObservedSpellRibbonAndMesh);
  CHECK_FALSE(oRegistry.IsAlive(hExplosion)); // One-shot explosion auto-destroyed after Shrapnel + SecondarySparks died.

  // Verify DebugDraw outputs finite line segments for bounds & emitter shapes.
  render::CDebugDraw oDebugDraw(4096u);
  psy::DrawParticleSystemsDebug(oDebugDraw, oRegistry, oPsySystem);
  REQUIRE(oDebugDraw.GetSegmentCount() > 20u);
  for (const render::SDebugLineVertex& rVtx : oDebugDraw.GetVertices())
  {
    REQUIRE(std::isfinite(rVtx.m_afPosition[0]));
    REQUIRE(std::isfinite(rVtx.m_afPosition[1]));
    REQUIRE(std::isfinite(rVtx.m_afPosition[2]));
  }

  // Verify headless PsyRenderPass + MetricsPanel + ParticleInspectorPanel ImGui Draw().
  std::unique_ptr<render::IRenderDevice> spDevice = render::CreateHeadlessDevice();
  REQUIRE(spDevice != nullptr);
  render::WindowDesc oWin{};
  oWin.width = 640;
  oWin.height = 480;
  REQUIRE(spDevice->Initialize(oWin));

  psy::CPsyRenderPass oPsyRenderPass;
  REQUIRE(oPsyRenderPass.Initialize(*spDevice, render::Backend::Headless));

  render::CImGuiPass oImGuiPass;
  REQUIRE(oImGuiPass.Initialize(*spDevice));

  REQUIRE(spDevice->BeginFrame(render::Color{0u, 0u, 0u, 255u}));

  psy::SPsyCameraViewDesc oCam{};
  oCam.m_v3CameraPos = core::math::Vec3(0.0f, 2.0f, 8.0f);
  oPsyRenderPass.BeginPass(oCam);
  (void)oPsyRenderPass.SubmitInstance(*spDevice, *pFireInst);
  (void)oPsyRenderPass.SubmitInstance(*spDevice, *pSpellInst);
  oPsyRenderPass.ExecuteOpaque(*spDevice);
  oPsyRenderPass.ExecuteTransparent(*spDevice);

  editor::CMetricsPanel oMetricsPanel;
  editor::SMetricsCollectorSources oSources{};
  oSources.m_pDevice = spDevice.get();
  oSources.m_pPsySystem = &oPsySystem;
  oSources.m_pPsyRenderPass = &oPsyRenderPass;
  oSources.m_fDeltaSeconds = 1.0f / 60.0f;
  oMetricsPanel.CollectAndRecord(oSources);

  const editor::SFrameMetrics& rMetrics = oMetricsPanel.GetLastMetrics();
  CHECK(rMetrics.m_oPsyMetrics.m_uActiveSystems >= 2u);
  CHECK(rMetrics.m_oPsyMetrics.m_uTotalAliveParticles > 0u);
  CHECK(rMetrics.m_oPsyMetrics.m_uTotalCapacity > 0u);
  CHECK(rMetrics.m_oPsyMetrics.m_vctSetMetrics.size() >= 4u);
  CHECK(rMetrics.m_oPsyMetrics.m_uDrawCalls > 0u);
  CHECK(rMetrics.m_oPsyMetrics.m_uGpuBytesUploaded > 0u);

  editor::CEditorState oEditorState;
  oEditorState.SelectEntity(hSpell);

  editor::CParticleInspectorPanel oInspector;
  oInspector.AddDemoPreset({"Fire Torch", "vfx/fire_torch.psy", {}, &oFireAsset});
  oInspector.AddDemoPreset({"Explosion", "vfx/explosion_impact.psy", {}, &oExplosionAsset});
  oInspector.AddDemoPreset({"Spell Trail", "vfx/spell_trail.psy", {}, &oSpellAsset});

  REQUIRE(oImGuiPass.BeginFrame(*spDevice, 1.0f / 60.0f));
  oInspector.Draw(oRegistry, oEditorState, oPsySystem);
  oMetricsPanel.Draw();
  oImGuiPass.EndFrameIfUnused();

  // Verify Blackboard discovery & demo preset switcher.
  CHECK(oInspector.GetBlackboardParams().size() >= 3u);
  REQUIRE(oInspector.SwitchToDemoPreset(oRegistry, oPsySystem, hSpell, 0u));
  CHECK(oInspector.GetActiveDemoPresetIndex() == 0);
  CHECK(oPsySystem.TryGetInstance(oRegistry, hSpell)->GetAsset() == &oFireAsset);

  spDevice->EndFrame();
  oImGuiPass.Shutdown(*spDevice);
  oPsyRenderPass.Shutdown(*spDevice);
  spDevice->Shutdown();
}

TEST_CASE("CPsyParticleDemo initializes 3 validation .psy effects and executes RenderGraph headlessly",
          "[psy][demo][F6-04b]")
{
  std::unique_ptr<render::IRenderDevice> spDevice = render::CreateHeadlessDevice();
  REQUIRE(spDevice != nullptr);
  render::WindowDesc oWin{};
  oWin.width = 640;
  oWin.height = 480;
  REQUIRE(spDevice->Initialize(oWin));

  render::CImGuiPass oImGuiPass;
  REQUIRE(oImGuiPass.Initialize(*spDevice));

  render::CPsyParticleDemo oDemo;
  std::string sError;
  const std::string sAssetsRoot = GetAssetsRoot().string();
  REQUIRE(oDemo.Initialize(*spDevice, render::Backend::Headless, sAssetsRoot.c_str(), &sError));
  REQUIRE(oDemo.IsInitialized());
  REQUIRE(oDemo.GetEffects().size() == 3u);
  REQUIRE(oDemo.GetParticleInspector().GetDemoPresets().size() == 3u);

  oDemo.SetDebugDrawEnabled(true);
  oDemo.SelectEffect(1u, true);
  CHECK(oDemo.GetSelectedEffectIndex() == 1u);

  for (int iFrame = 0; iFrame < 3; ++iFrame)
  {
    REQUIRE(spDevice->BeginFrame(render::Color{14u, 17u, 24u, 255u}));
    REQUIRE(oDemo.RenderFrame(*spDevice, 1.0f / 60.0f, &oImGuiPass));
    spDevice->EndFrame();
  }

  const editor::SFrameMetrics& rMetrics = oDemo.GetMetricsPanel().GetLastMetrics();
  CHECK(rMetrics.m_oPsyMetrics.m_uActiveSystems == 3u);
  CHECK(rMetrics.m_oPsyMetrics.m_uTotalAliveParticles > 0u);
  CHECK(rMetrics.m_oPsyMetrics.m_uDrawCalls > 0u);

  oDemo.Shutdown(*spDevice);
  CHECK_FALSE(oDemo.IsInitialized());
  oImGuiPass.Shutdown(*spDevice);
  spDevice->Shutdown();
}
