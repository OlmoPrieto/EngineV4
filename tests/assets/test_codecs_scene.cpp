#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AssetCodecRegistry.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "assets/MaterialAsset.h"
#include "assets/codecs/SceneMaterialPsyCodecs.h"
#include "ecs/Registry.h"
#include "game/GameStateMachine.h"
#include "game/SceneManager.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemComponent.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/PsyCutout.h"
#include "psy/PsyExpression.h"
#include "psy/PsyExpressionCompiler.h"
#include "psy/PsyLut.h"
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
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{

struct STempDirGuard
{
  std::filesystem::path m_oPath{};

  explicit STempDirGuard(const char* _szSuffix)
  {
    std::error_code oEc{};
    m_oPath = std::filesystem::temp_directory_path(oEc) / _szSuffix;
    std::filesystem::remove_all(m_oPath, oEc);
    std::filesystem::create_directories(m_oPath, oEc);
  }

  ~STempDirGuard()
  {
    std::error_code oEc{};
    std::filesystem::remove_all(m_oPath, oEc);
  }
};

bool WriteBytesToFile(const std::filesystem::path& _roPath, const std::vector<uint8_t>& _rvctBytes)
{
  std::error_code oEc{};
  std::filesystem::create_directories(_roPath.parent_path(), oEc);
  std::ofstream oFile(_roPath, std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    return false;
  }
  if (!_rvctBytes.empty())
  {
    oFile.write(
        reinterpret_cast<const char*>(_rvctBytes.data()),
        static_cast<std::streamsize>(_rvctBytes.size()));
  }
  return oFile.good();
}

} // namespace

TEST_CASE("F8_01b_Scene: MaterialAsset (.matb) round-trip, checksum guard, and loader", "[F8_01b_Scene][matb]")
{
  assets::CAssetCodecRegistry oRegistry{};
  REQUIRE(assets::RegisterSceneMaterialPsyBinaryCodecs(oRegistry));
  REQUIRE(oRegistry.RegisteredCodecCount() == 4u);

  assets::MaterialAsset oSrc{};
  oSrc.Reset();
  oSrc.m_sName = "HeroArmorPBR";
  oSrc.m_oAlbedoMap.SetPath("textures/hero_albedo.png");
  oSrc.m_oMetallicMap.SetPath("textures/hero_metallic.png");
  oSrc.m_oRoughnessMap.SetPath("textures/hero_roughness.png");
  oSrc.m_oNormalMap.SetPath("textures/hero_normal.png");
  oSrc.m_oEmissiveMap.SetPath("textures/hero_emissive.png");
  oSrc.m_v4AlbedoFactor = core::math::Vec4(0.85f, 0.75f, 0.65f, 0.9f);
  oSrc.m_fMetallicFactor = 0.8f;
  oSrc.m_fRoughnessFactor = 0.35f;
  oSrc.m_fNormalScale = 1.25f;
  oSrc.m_v3EmissiveFactor = core::math::Vec3(2.5f, 1.0f, 0.25f);
  oSrc.m_eAlphaMode = assets::EMaterialAlphaMode::Mask;
  oSrc.m_fAlphaCutoff = 0.42f;
  oSrc.m_bDoubleSided = true;
  REQUIRE(oSrc.IsValid());

  assets::CBinaryWriter oWriterA{};
  assets::CBinaryWriter oWriterB{};
  std::string sError{};
  REQUIRE(oRegistry.Encode<assets::MaterialAsset>(
      assets::kBinaryTypeMaterial,
      oSrc,
      oWriterA,
      assets::EPlatformTag::Generic,
      assets::HashAssetPath("materials/hero.mat"),
      nullptr,
      &sError));
  REQUIRE(oRegistry.Encode<assets::MaterialAsset>(
      assets::kBinaryTypeMaterial,
      oSrc,
      oWriterB,
      assets::EPlatformTag::Generic,
      assets::HashAssetPath("materials/hero.mat"),
      nullptr,
      &sError));

  // Deterministic bit-for-bit encoding.
  REQUIRE(oWriterA.Size() == oWriterB.Size());
  REQUIRE(std::memcmp(oWriterA.Data(), oWriterB.Data(), oWriterA.Size()) == 0);

  // Decode and compare.
  assets::MaterialAsset oDst{};
  assets::AssetBinaryHeader oHeader{};
  assets::EBinaryError eErr = assets::EBinaryError::None;
  REQUIRE(oRegistry.Decode<assets::MaterialAsset>(
      oWriterA.Data(),
      oWriterA.Size(),
      assets::kBinaryTypeMaterial,
      oDst,
      assets::EPlatformTag::Generic,
      true,
      false,
      &oHeader,
      &eErr,
      &sError));
  REQUIRE(eErr == assets::EBinaryError::None);
  REQUIRE(oHeader.m_uAssetTypeId == assets::kBinaryTypeMaterial);
  REQUIRE(oHeader.m_uSchemaVersion == assets::kMaterialBinarySchemaVersion);

  CHECK(oDst.m_sName == "HeroArmorPBR");
  CHECK(oDst.m_oAlbedoMap.m_sPath == "textures/hero_albedo.png");
  CHECK(oDst.m_oAlbedoMap.m_uAssetId == oSrc.m_oAlbedoMap.m_uAssetId);
  CHECK(oDst.m_oMetallicMap.m_sPath == "textures/hero_metallic.png");
  CHECK(oDst.m_oRoughnessMap.m_sPath == "textures/hero_roughness.png");
  CHECK(oDst.m_oNormalMap.m_sPath == "textures/hero_normal.png");
  CHECK(oDst.m_oEmissiveMap.m_sPath == "textures/hero_emissive.png");
  CHECK(oDst.m_oAlbedoMap.m_uBindlessIndex == assets::kInvalidBindlessIndex);
  CHECK(oDst.m_v4AlbedoFactor.m_fX == Catch::Approx(0.85f));
  CHECK(oDst.m_fMetallicFactor == Catch::Approx(0.8f));
  CHECK(oDst.m_fRoughnessFactor == Catch::Approx(0.35f));
  CHECK(oDst.m_fNormalScale == Catch::Approx(1.25f));
  CHECK(oDst.m_v3EmissiveFactor.m_fX == Catch::Approx(2.5f));
  CHECK(oDst.m_eAlphaMode == assets::EMaterialAlphaMode::Mask);
  CHECK(oDst.m_fAlphaCutoff == Catch::Approx(0.42f));
  CHECK(oDst.m_bDoubleSided == true);

  // Corrupt payload byte -> XXHash64 must reject cleanly.
  std::vector<uint8_t> vctCorrupt = oWriterA.Buffer();
  vctCorrupt[vctCorrupt.size() - 1u] ^= 0xFFu;
  assets::MaterialAsset oBad{};
  REQUIRE_FALSE(oRegistry.Decode<assets::MaterialAsset>(
      vctCorrupt.data(),
      vctCorrupt.size(),
      assets::kBinaryTypeMaterial,
      oBad,
      assets::EPlatformTag::Generic,
      true,
      false,
      nullptr,
      &eErr,
      &sError));
  CHECK(eErr == assets::EBinaryError::ChecksumMismatch);

  // CAssetManager + CMaterialBinaryLoader integration with PreferCookedAssets.
  STempDirGuard oTmp("enginev4_f8_01b_matb");
  REQUIRE(WriteBytesToFile(oTmp.m_oPath / "materials/hero.matb", oWriterA.Buffer()));

  assets::CAssetManager oMgr{};
  oMgr.SetAssetRoot(oTmp.m_oPath.string());
  oMgr.SetPreferCookedAssets(true);
  REQUIRE(assets::RegisterSceneMaterialPsyBinaryLoaders(oMgr, &oRegistry));

  const scene::MaterialHandle hMat = oMgr.Load<assets::MaterialAsset>("materials/hero.mat");
  REQUIRE(hMat.IsValid());
  const assets::MaterialAsset* pLoaded = oMgr.Get(hMat);
  REQUIRE(pLoaded != nullptr);
  CHECK(pLoaded->m_sName == "HeroArmorPBR");
  CHECK(pLoaded->m_bDoubleSided == true);
}

TEST_CASE("F8_01b_Scene: PSY (.psyb) 64B SIMD round-trip with LUTs, VM bytecode, cutout, and sub-emitter", "[F8_01b_Scene][psyb]")
{
  assets::CAssetCodecRegistry oRegistry{};
  REQUIRE(assets::RegisterSceneMaterialPsyBinaryCodecs(oRegistry));

  psy::CParticleSystemAsset oSrc{};
  oSrc.Reset();
  oSrc.SetName("TorchFireVFX");

  psy::SParticleSystemConfig oCfg = oSrc.GetConfig();
  oCfg.m_fDuration = 4.0f;
  oCfg.m_bLoop = true;
  oCfg.m_uBaseSeed = 987654321ull;
  oCfg.m_bDeterministicSeed = true;
  oCfg.m_eCullPolicy = psy::ECullPolicy::PauseSimulation;
  oSrc.SetConfig(oCfg);

  // Custom channel
  const psy::ChannelId uHeatCh = oSrc.GetMutableChannelRegistry().RegisterChannel(
      "Particle.Heat",
      psy::EChannelScalarType::Float32,
      psy::SChannelDefaultValue::FromFloat(1.5f));
  REQUIRE(uHeatCh != psy::kInvalidChannelId);

  // Pre-baked Curve LUT
  psy::CCurveLut oSizeCurve{};
  const psy::SCurveKeyframe aCurveKeys[2] = {
      {0.0f, 0.25f, psy::ECurveInterpolation::Linear, {}},
      {1.0f, 2.0f, psy::ECurveInterpolation::SmoothStep, {}}};
  REQUIRE(oSizeCurve.Bake(aCurveKeys, 2u, 64u));
  REQUIRE(oSrc.AddCurveLut("SizeOverLife", oSizeCurve) != psy::CParticleSystemAsset::kInvalidLutIndex);

  // Pre-baked HDR Color Gradient LUT (RGB > 1.0 preserved)
  psy::CColorGradientLut oHdrGrad{};
  const psy::SColorGradientKeyframe aGradKeys[2] = {
      {core::math::Vec4(4.0f, 1.5f, 0.25f, 1.0f), 0.0f, psy::ECurveInterpolation::Linear, {}},
      {core::math::Vec4(0.1f, 0.05f, 0.02f, 0.0f), 1.0f, psy::ECurveInterpolation::Linear, {}}};
  REQUIRE(oHdrGrad.Bake(aGradKeys, 2u, 64u));
  REQUIRE(oSrc.AddColorGradientLut("FireHdr", oHdrGrad) != psy::CParticleSystemAsset::kInvalidLutIndex);

  // Set 0: Parent Flames with Expression VM bytecode + Cutout Render module
  psy::SParticleSetAssetDesc oParentSet{};
  oParentSet.m_sName = "Flames";
  oParentSet.m_uMaxParticles = 64u;
  oParentSet.m_uEventBufferCapacity = 32u;
  oParentSet.m_bEmitDeathEvents = true;
  oParentSet.m_uInitialBurstCount = 8u;
  oParentSet.AddChannel(psy::EBuiltInChannel::Age);
  oParentSet.AddChannel(psy::EBuiltInChannel::Lifetime);
  oParentSet.AddChannel(psy::EBuiltInChannel::PosX);
  oParentSet.AddChannel(psy::EBuiltInChannel::PosY);
  oParentSet.AddChannel(psy::EBuiltInChannel::PosZ);
  oParentSet.AddChannel(psy::EBuiltInChannel::SizeX);
  oParentSet.AddChannel(uHeatCh);

  // Declarative Expression module at set 0, module 0
  psy::SPsyModuleDesc oExprMod{};
  oExprMod.m_eStage = psy::EPsyModuleStage::Updater;
  oExprMod.m_sType = "Expression";
  oExprMod.m_sTargetChannel = "Particle.SizeX";
  oExprMod.m_sExpression = "Particle.Heat * 2.0 + 0.5";
  oParentSet.m_vctDeclarativeModules.push_back(oExprMod);

  // Declarative Sprite render module with pre-computed 5-vertex convex cutout
  psy::SPsyModuleDesc oSpriteMod{};
  oSpriteMod.m_eStage = psy::EPsyModuleStage::Render;
  oSpriteMod.m_sType = "Sprite";
  oSpriteMod.m_bHasCutoutConfig = true;
  const core::math::Vec2 aPentagon[5] = {
      core::math::Vec2(0.5f, 0.05f),
      core::math::Vec2(0.95f, 0.4f),
      core::math::Vec2(0.75f, 0.95f),
      core::math::Vec2(0.25f, 0.95f),
      core::math::Vec2(0.05f, 0.4f)};
  REQUIRE(psy::ValidateAndBuildCutoutPolygon(aPentagon, 5u, oSpriteMod.m_oCutout));
  oParentSet.m_vctDeclarativeModules.push_back(oSpriteMod);

  const uint16_t uParentIdx = oSrc.AddSet(std::move(oParentSet));
  REQUIRE(uParentIdx == 0u);

  // Compile expression bytecode once (offline cooker step)
  psy::SExprCompileOptions oCompileOpts{};
  oCompileOpts.m_pRegistry = &oSrc.GetChannelRegistry();
  oCompileOpts.m_svTargetChannel = "Particle.SizeX";
  psy::SExprCompileResult oCompileRes{};
  psy::SExpressionProgram oProg{};
  REQUIRE(psy::CompileExpression("Particle.Heat * 2.0 + 0.5", oCompileOpts, oProg, oCompileRes));

  std::vector<uint8_t> vctBytecode(psy::GetSerializedExpressionSize(oProg));
  REQUIRE(psy::SerializeExpressionProgram(oProg, vctBytecode.data(), vctBytecode.size()) == vctBytecode.size());

  psy::SPsyExpressionRecord oExprRec{};
  oExprRec.m_sName = "HeatToSize";
  oExprRec.m_sSource = "Particle.Heat * 2.0 + 0.5";
  oExprRec.m_sTargetChannel = "Particle.SizeX";
  oExprRec.m_uSetIndex = 0u;
  oExprRec.m_uModuleIndex = 0u;
  oExprRec.m_eStage = psy::EPsyModuleStage::Updater;
  oExprRec.m_bCompiled = true;
  oExprRec.m_vctBytecode = vctBytecode;
  oSrc.AddExpression(std::move(oExprRec));

  // Set 1: Child Sparks triggered by Parent Death events
  psy::SParticleSetAssetDesc oChildSet{};
  oChildSet.m_sName = "Sparks";
  oChildSet.m_uMaxParticles = 64u;
  oChildSet.AddChannel(psy::EBuiltInChannel::Age);
  oChildSet.AddChannel(psy::EBuiltInChannel::Lifetime);
  oChildSet.AddChannel(psy::EBuiltInChannel::PosX);
  oChildSet.AddChannel(psy::EBuiltInChannel::PosY);
  oChildSet.AddChannel(psy::EBuiltInChannel::PosZ);

  psy::SPsyEventHandlerAuthoringDesc oEh{};
  oEh.m_sSourceSetName = "Flames";
  oEh.m_uSourceSetIndex = 0u;
  oEh.m_eEventType = psy::EParticleEventType::Death;
  oEh.m_uSpawnCountMin = 2u;
  oEh.m_uSpawnCountMax = 2u;
  oEh.m_bInheritPosition = true;
  oChildSet.m_vctEventHandlers.push_back(oEh);

  REQUIRE(oSrc.AddSet(std::move(oChildSet)) == 1u);
  REQUIRE(oSrc.Validate());

  // Encode .psyb
  assets::CBinaryWriter oWriter{};
  std::string sError{};
  REQUIRE(oRegistry.Encode<psy::CParticleSystemAsset>(
      assets::kBinaryTypePsy,
      oSrc,
      oWriter,
      assets::EPlatformTag::Generic,
      assets::HashAssetPath("vfx/torch.psy"),
      nullptr,
      &sError));

  // Decode from 64B aligned buffer (verifies SIMD alignment contract)
  assets::CAlignedByteBuffer oAligned{};
  REQUIRE(oAligned.Resize(oWriter.Size(), assets::kSimdBinaryPayloadAlignment, false));
  std::memcpy(oAligned.Data(), oWriter.Data(), oWriter.Size());

  psy::CParticleSystemAsset oDst{};
  assets::AssetBinaryHeader oHeader{};
  REQUIRE(oRegistry.Decode<psy::CParticleSystemAsset>(
      oAligned,
      assets::kBinaryTypePsy,
      oDst,
      assets::EPlatformTag::Generic,
      true,
      true,
      &oHeader,
      nullptr,
      &sError));

  CHECK(oHeader.m_uAlignment == assets::kSimdBinaryPayloadAlignment);
  CHECK((oHeader.m_uPayloadOffset % assets::kSimdBinaryPayloadAlignment) == 0u);
  CHECK(oDst.GetName() == "TorchFireVFX");
  CHECK(oDst.GetSetCount() == 2u);
  CHECK(oDst.GetChannelRegistry().FindChannel("Particle.Heat") == uHeatCh);

  // Verify pre-baked LUTs match bit-accurately
  const psy::CCurveLut* pCurve = oDst.FindCurveLut("SizeOverLife");
  REQUIRE(pCurve != nullptr);
  CHECK(pCurve->GetSampleCount() == 64u);
  CHECK(pCurve->Evaluate(0.0f) == Catch::Approx(0.25f));
  CHECK(pCurve->Evaluate(1.0f) == Catch::Approx(2.0f));

  const psy::CColorGradientLut* pGrad = oDst.FindColorGradientLut("FireHdr");
  REQUIRE(pGrad != nullptr);
  CHECK(pGrad->Evaluate(0.0f).m_fX == Catch::Approx(4.0f));
  CHECK(pGrad->Evaluate(0.0f).m_fY == Catch::Approx(1.5f));

  // Verify cutout polygon preserved
  const psy::SParticleSetAssetDesc* pDstSet0 = oDst.GetSet(0u);
  REQUIRE(pDstSet0 != nullptr);
  REQUIRE(pDstSet0->m_vctDeclarativeModules.size() == 2u);
  CHECK(pDstSet0->m_vctDeclarativeModules[1u].m_bHasCutoutConfig == true);
  CHECK(pDstSet0->m_vctDeclarativeModules[1u].m_oCutout.m_uVertexCount == 5u);
  CHECK(pDstSet0->m_vctDeclarativeModules[1u].m_oCutout.m_bIsCustomCutout != 0u);

  // Verify compiled payloads (VM expression + sub-emitter handler) were reconstructed automatically!
  CHECK(oDst.GetCompiledPayloadBytes() > 0u);
  CHECK_FALSE(pDstSet0->m_vctUpdaters.empty());
  const psy::SParticleSetAssetDesc* pDstSet1 = oDst.GetSet(1u);
  REQUIRE(pDstSet1 != nullptr);
  CHECK_FALSE(pDstSet1->m_vctEmitters.empty());

  // Tick a live CParticleSystemInstance backed directly by the decoded .psyb asset!
  psy::CParticleSystemInstance oInstance{};
  REQUIRE(oInstance.Initialize(oDst, 12345ull));
  oInstance.Play();
  (void)oInstance.Tick(psy::SPsyFrameTime::Uniform(1.0f / 60.0f));

  const psy::SParticleSetRuntimeState* pSet0State = oInstance.GetSetState(0u);
  REQUIRE(pSet0State != nullptr);
  REQUIRE(pSet0State->m_oStorage.AliveCount() == 8u);

  // Expression "Particle.Heat * 2.0 + 0.5" with default Heat = 1.5 -> SizeX = 3.5!
  const float* pfSizeX = pSet0State->m_oStorage.GetStore().GetFloat(
      psy::EBuiltInChannel::SizeX);
  REQUIRE(pfSizeX != nullptr);
  CHECK(pfSizeX[0u] == Catch::Approx(3.5f));

  // Verify CPsyBinaryLoader + OnBeforeHotSwap
  STempDirGuard oTmp("enginev4_f8_01b_psyb");
  REQUIRE(WriteBytesToFile(oTmp.m_oPath / "vfx/torch.psyb", oWriter.Buffer()));

  assets::CAssetManager oMgr{};
  oMgr.SetAssetRoot(oTmp.m_oPath.string());
  oMgr.SetPreferCookedAssets(true);
  REQUIRE(assets::RegisterSceneMaterialPsyBinaryLoaders(oMgr, &oRegistry));

  const psy::ParticleSystemAssetHandle hPsy = oMgr.Load<psy::CParticleSystemAsset>("vfx/torch.psy");
  REQUIRE(hPsy.IsValid());
  const psy::CParticleSystemAsset* pLoadedPsy = oMgr.Get(hPsy);
  REQUIRE(pLoadedPsy != nullptr);
  CHECK(pLoadedPsy->GetName() == "TorchFireVFX");
}

TEST_CASE("F8_01b_Scene: PrefabAsset (.prefabb) round-trip and SpawnImmediate", "[F8_01b_Scene][prefabb]")
{
  assets::CAssetCodecRegistry oRegistry{};
  REQUIRE(assets::RegisterSceneMaterialPsyBinaryCodecs(oRegistry));

  scene::CPrefabAsset oSrc{};
  oSrc.m_sPrefabName = "TurretPrefab";

  scene::SPrefabNode oRoot{};
  std::strncpy(oRoot.m_acName, "TurretBase", scene::kMaxPrefabNodeNameLength - 1u);
  oRoot.m_iParentNodeIndex = scene::kInvalidPrefabNodeIndex;
  oRoot.m_uComponentMask =
      scene::ToPrefabMask(scene::EPrefabComponentMask::EntityName) |
      scene::ToPrefabMask(scene::EPrefabComponentMask::Transform) |
      scene::ToPrefabMask(scene::EPrefabComponentMask::MeshRenderer) |
      scene::ToPrefabMask(scene::EPrefabComponentMask::RigidBody) |
      scene::ToPrefabMask(scene::EPrefabComponentMask::PsyParticleSystem);
  oRoot.m_v3LocalPosition = core::math::Vec3(1.0f, 2.0f, 3.0f);
  oRoot.m_v3LocalScale = core::math::Vec3(1.5f, 1.5f, 1.5f);
  oRoot.m_sMeshPath = "meshes/turret.glb";
  oRoot.m_uMeshAssetId = assets::HashAssetPath(oRoot.m_sMeshPath);
  oRoot.m_sMaterialPath = "materials/steel.mat";
  oRoot.m_uMaterialAssetId = assets::HashAssetPath(oRoot.m_sMaterialPath);
  oRoot.m_oRigidBody.m_bInterpolate = true;
  oRoot.m_oPhysicsBodyDesc.m_eType = physics::EBodyType::Kinematic;
  oRoot.m_oPhysicsBodyDesc.m_fMass = 12.5f;
  oRoot.m_vctConvexHullVertices = {
      core::math::Vec3(-1.0f, 0.0f, -1.0f),
      core::math::Vec3(1.0f, 0.0f, -1.0f),
      core::math::Vec3(0.0f, 2.0f, 1.0f)};
  oRoot.m_sPsyPath = "vfx/muzzle.psy";
  oRoot.m_uPsyAssetId = assets::HashAssetPath(oRoot.m_sPsyPath);
  oRoot.m_oPsyComponent.m_fTimeScale = 1.25f;
  oRoot.m_oPsyComponent.m_oBlackboardOverrides.SetFloat(psy::HashParamName("Heat"), 0.75f);
  oRoot.m_oPsyComponent.m_oBlackboardOverrides.SetVec3(
      psy::HashParamName("Wind"),
      core::math::Vec3(2.0f, 0.0f, -1.0f));

  scene::SPrefabNode oChild{};
  std::strncpy(oChild.m_acName, "TurretLight", scene::kMaxPrefabNodeNameLength - 1u);
  oChild.m_iParentNodeIndex = 0;
  oChild.m_uComponentMask =
      scene::ToPrefabMask(scene::EPrefabComponentMask::EntityName) |
      scene::ToPrefabMask(scene::EPrefabComponentMask::Transform) |
      scene::ToPrefabMask(scene::EPrefabComponentMask::Light) |
      scene::ToPrefabMask(scene::EPrefabComponentMask::AudioSource);
  oChild.m_v3LocalPosition = core::math::Vec3(0.0f, 1.5f, 0.0f);
  oChild.m_oLight = scene::Light::MakePoint(core::math::Vec3(1.0f, 0.2f, 0.1f), 8.0f, 12.0f, true);
  oChild.m_oAudioSource.m_fVolume = 0.65f;
  oChild.m_oAudioSource.m_bLooping = true;
  oChild.m_sAudioClipPath = "audio/hum.ogg";
  oChild.m_oAudioSource.m_uClipAssetId = assets::HashAssetPath(oChild.m_sAudioClipPath);

  oSrc.m_vctNodes.push_back(oRoot);
  oSrc.m_vctNodes.push_back(oChild);
  REQUIRE(oSrc.Validate());

  assets::CBinaryWriter oWriter{};
  std::string sError{};
  REQUIRE(oRegistry.Encode<scene::CPrefabAsset>(
      assets::kBinaryTypePrefab,
      oSrc,
      oWriter,
      assets::EPlatformTag::Generic,
      assets::HashAssetPath("prefabs/turret.prefab"),
      nullptr,
      &sError));

  scene::CPrefabAsset oDst{};
  REQUIRE(oRegistry.Decode<scene::CPrefabAsset>(
      oWriter.Data(),
      oWriter.Size(),
      assets::kBinaryTypePrefab,
      oDst,
      assets::EPlatformTag::Generic,
      true,
      false,
      nullptr,
      nullptr,
      &sError));

  REQUIRE(oDst.NodeCount() == 2u);
  CHECK(oDst.m_sPrefabName == "TurretPrefab");
  CHECK(std::string(oDst.m_vctNodes[0u].m_acName) == "TurretBase");
  CHECK(oDst.m_vctNodes[0u].m_sMeshPath == "meshes/turret.glb");
  CHECK(oDst.m_vctNodes[0u].m_vctConvexHullVertices.size() == 3u);
  CHECK(oDst.m_vctNodes[0u].m_oPsyComponent.m_oBlackboardOverrides.GetFloat(
            psy::HashParamName("Heat"), 0.0f) == Catch::Approx(0.75f));
  CHECK(oDst.m_vctNodes[1u].m_iParentNodeIndex == 0);
  CHECK(oDst.m_vctNodes[1u].m_oLight.m_fIntensity == Catch::Approx(8.0f));
  CHECK(oDst.m_vctNodes[1u].m_sAudioClipPath == "audio/hum.ogg");

  // Instantiate decoded prefab into a fresh CRegistry
  ecs::CRegistry oEcs{};
  scene::RegisterSceneComponents(oEcs);
  psy::RegisterPsyComponents(oEcs);

  scene::SPrefabSpawnResult oSpawnRes{};
  const ecs::Entity hRoot = oDst.SpawnImmediate(oEcs, {}, nullptr, nullptr, &oSpawnRes);
  REQUIRE(hRoot.IsValid());
  REQUIRE(oSpawnRes.m_vctSpawnedEntities.size() == 2u);
  const scene::Transform* pChildTr = oEcs.TryGet<scene::Transform>(oSpawnRes.m_vctSpawnedEntities[1u]);
  REQUIRE(pChildTr != nullptr);
  CHECK(pChildTr->m_hParent == hRoot);
}

TEST_CASE("F8_01b_Scene: Scene (.sceneb) round-trip and CSceneManager CSceneBinaryLoaderHook", "[F8_01b_Scene][sceneb]")
{
  assets::CAssetCodecRegistry oRegistry{};
  REQUIRE(assets::RegisterSceneMaterialPsyBinaryCodecs(oRegistry));

  // Build source scene in ECS
  ecs::CRegistry oSrcEcs{};
  scene::RegisterSceneComponents(oSrcEcs);
  psy::RegisterPsyComponents(oSrcEcs);

  const ecs::Entity hRoot = oSrcEcs.CreateEntity();
  scene::Transform& rRootTr = oSrcEcs.Emplace<scene::Transform>(hRoot);
  scene::CTransformHierarchy::SetLocalPosition(rRootTr, core::math::Vec3(10.0f, 0.0f, -5.0f));
  oSrcEcs.Emplace<scene::Light>(
      hRoot,
      scene::Light::MakeDirectional(core::math::Vec3(1.0f, 0.95f, 0.9f), 3.5f, true));
  oSrcEcs.Emplace<scene::AudioListener>(hRoot, scene::AudioListener{0.85f, true});

  const ecs::Entity hChild = oSrcEcs.CreateEntity();
  scene::Transform& rChildTr = oSrcEcs.Emplace<scene::Transform>(hChild);
  scene::CTransformHierarchy::SetLocalPosition(rChildTr, core::math::Vec3(0.0f, 4.0f, 0.0f));
  REQUIRE(scene::CTransformHierarchy::SetParent(oSrcEcs, hChild, hRoot, false));

  psy::ParticleSystemComponent oPsyComp{};
  oPsyComp.m_fTimeScale = 0.75f;
  oPsyComp.m_bAutoDestroy = true;
  oPsyComp.m_oBlackboardOverrides.SetFloat(psy::HashParamName("Intensity"), 2.25f);
  oSrcEcs.Emplace<psy::ParticleSystemComponent>(hChild, oPsyComp);

  scene::AudioSource oAudioSrc{};
  oAudioSrc.m_fVolume = 0.5f;
  oAudioSrc.m_bLooping = true;
  oAudioSrc.m_uClipAssetId = assets::HashAssetPath("audio/wind.ogg");
  oSrcEcs.Emplace<scene::AudioSource>(hChild, oAudioSrc);

  scene::CTransformHierarchy oHierarchy{};
  oHierarchy.UpdateWorldTransforms(oSrcEcs);

  // Save .sceneb to disk inside a temp asset root (NO .scene JSON file exists!)
  STempDirGuard oTmp("enginev4_f8_01b_sceneb");
  const std::filesystem::path oCookedPath = oTmp.m_oPath / "levels/demo.sceneb";
  std::error_code oEc{};
  std::filesystem::create_directories(oCookedPath.parent_path(), oEc);

  std::unordered_map<scene::AssetId, std::string> dctOverrides{};
  dctOverrides[oAudioSrc.m_uClipAssetId] = "audio/wind.ogg";

  scene::SSceneSerializeOptions oSerOpts{};
  oSerOpts.m_sSceneName = "DemoBinaryLevel";
  oSerOpts.m_pAssetPathOverrides = &dctOverrides;

  std::string sError{};
  REQUIRE(assets::CSceneBinarySerializer::SaveToFile(
      oCookedPath.string(),
      oSrcEcs,
      oSerOpts,
      &oRegistry,
      &sError));

  // Plug CSceneBinaryLoaderHook into game::CSceneManager and load via logical ".scene" path!
  assets::CAssetManager oAssetMgr{};
  oAssetMgr.SetAssetRoot(oTmp.m_oPath.string());

  assets::CSceneBinaryLoaderHook oBinaryHook(nullptr, &oRegistry);
  game::CSceneManager oSceneMgr{};
  oSceneMgr.SetBinaryLoaderHook(&oBinaryHook);

  ecs::CRegistry oDstEcs{};
  game::SGameRuntimeContext oRuntimeCtx{};
  oRuntimeCtx.m_pRegistry = &oDstEcs;
  oRuntimeCtx.m_pAssetManager = &oAssetMgr;

  REQUIRE(oSceneMgr.LoadSceneImmediate(oRuntimeCtx, "levels/demo.scene", &sError));
  REQUIRE(oDstEcs.AliveCount() == 2u);
  CHECK(oSceneMgr.GetStats().m_uCompletedTransitions == 1u);
  CHECK(oSceneMgr.GetStats().m_uLastLoadedEntities == 2u);

  // Verify hierarchy & world transforms reconstructed identically
  std::vector<ecs::Entity> vctAlive{};
  oDstEcs.GetAliveEntities(vctAlive);
  REQUIRE(vctAlive.size() == 2u);

  const scene::Transform* pLoadedChildTr = nullptr;
  const psy::ParticleSystemComponent* pLoadedPsy = nullptr;
  for (ecs::Entity hEnt : vctAlive)
  {
    if (const psy::ParticleSystemComponent* pPsy = oDstEcs.TryGet<psy::ParticleSystemComponent>(hEnt))
    {
      pLoadedPsy = pPsy;
      pLoadedChildTr = oDstEcs.TryGet<scene::Transform>(hEnt);
    }
  }

  REQUIRE(pLoadedChildTr != nullptr);
  REQUIRE(pLoadedPsy != nullptr);
  CHECK(pLoadedChildTr->HasParent());
  CHECK(pLoadedChildTr->WorldPosition().m_fX == Catch::Approx(10.0f));
  CHECK(pLoadedChildTr->WorldPosition().m_fY == Catch::Approx(4.0f));
  CHECK(pLoadedChildTr->WorldPosition().m_fZ == Catch::Approx(-5.0f));
  CHECK(pLoadedPsy->m_fTimeScale == Catch::Approx(0.75f));
  CHECK(pLoadedPsy->m_bAutoDestroy == true);
  CHECK(pLoadedPsy->m_oBlackboardOverrides.GetFloat(psy::HashParamName("Intensity"), 0.0f) ==
        Catch::Approx(2.25f));

  // Second consecutive transition verifies clean zero-residue teardown under ASan.
  REQUIRE(oSceneMgr.LoadSceneImmediate(oRuntimeCtx, "levels/demo.sceneb", &sError));
  CHECK(oDstEcs.AliveCount() == 2u);
  CHECK(oSceneMgr.GetStats().m_uCompletedTransitions == 2u);
}
