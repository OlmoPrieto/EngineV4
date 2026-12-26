#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/AssetTypes.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialLoader.h"
#include "assets/MeshAsset.h"
#include "assets/ObjMeshImporter.h"
#include "core/math/Math.h"
#include "ecs/Ecs.h"
#include "editor/EditorContext.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

using core::math::kHalfPi;
using core::math::Mat4;
using core::math::Quat;
using core::math::Vec3;
using core::math::Vec4;

void RequireExactVec3(const Vec3& _v3A, const Vec3& _v3B)
{
  REQUIRE(_v3A.m_fX == _v3B.m_fX);
  REQUIRE(_v3A.m_fY == _v3B.m_fY);
  REQUIRE(_v3A.m_fZ == _v3B.m_fZ);
}

void RequireExactQuat(const Quat& _qA, const Quat& _qB)
{
  REQUIRE(_qA.m_fX == _qB.m_fX);
  REQUIRE(_qA.m_fY == _qB.m_fY);
  REQUIRE(_qA.m_fZ == _qB.m_fZ);
  REQUIRE(_qA.m_fW == _qB.m_fW);
}

void RequireExactMat4(const Mat4& _m4A, const Mat4& _m4B)
{
  for (uint32_t uCol = 0u; uCol < 4u; ++uCol)
  {
    REQUIRE(_m4A.m_av4Columns[uCol].m_fX == _m4B.m_av4Columns[uCol].m_fX);
    REQUIRE(_m4A.m_av4Columns[uCol].m_fY == _m4B.m_av4Columns[uCol].m_fY);
    REQUIRE(_m4A.m_av4Columns[uCol].m_fZ == _m4B.m_av4Columns[uCol].m_fZ);
    REQUIRE(_m4A.m_av4Columns[uCol].m_fW == _m4B.m_av4Columns[uCol].m_fW);
  }
}

struct STempDirGuard
{
  std::filesystem::path m_oPath;

  explicit STempDirGuard(const char* _szName)
  {
    m_oPath = std::filesystem::temp_directory_path() / _szName;
    std::error_code oEc;
    std::filesystem::remove_all(m_oPath, oEc);
    std::filesystem::create_directories(m_oPath, oEc);
  }

  ~STempDirGuard()
  {
    std::error_code oEc;
    std::filesystem::remove_all(m_oPath, oEc);
  }
};

void WriteTextFile(const std::filesystem::path& _oPath, std::string_view _sContent)
{
  std::error_code oEc;
  std::filesystem::create_directories(_oPath.parent_path(), oEc);
  std::ofstream oFile(_oPath, std::ios::binary | std::ios::trunc);
  REQUIRE(oFile.is_open());
  oFile.write(_sContent.data(), static_cast<std::streamsize>(_sContent.size()));
  REQUIRE(oFile.good());
}

void VerifyRegistriesExactMatch(
    const ecs::CRegistry& _rExpected,
    const ecs::CRegistry& _rActual)
{
  std::vector<ecs::Entity> vctExpectedEntities;
  std::vector<ecs::Entity> vctActualEntities;
  _rExpected.GetAliveEntities(vctExpectedEntities);
  _rActual.GetAliveEntities(vctActualEntities);

  REQUIRE(vctExpectedEntities.size() == vctActualEntities.size());

  std::unordered_map<uint32_t, uint32_t> dctExpectedToIndex;
  std::unordered_map<uint32_t, uint32_t> dctActualToIndex;
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(vctExpectedEntities.size()); ++uIdx)
  {
    dctExpectedToIndex.emplace(vctExpectedEntities[uIdx].Raw(), uIdx);
    dctActualToIndex.emplace(vctActualEntities[uIdx].Raw(), uIdx);
  }

  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(vctExpectedEntities.size()); ++uIdx)
  {
    const ecs::Entity hExp = vctExpectedEntities[uIdx];
    const ecs::Entity hAct = vctActualEntities[uIdx];

    // SEntityName
    const editor::SEntityName* pExpName = _rExpected.TryGet<editor::SEntityName>(hExp);
    const editor::SEntityName* pActName = _rActual.TryGet<editor::SEntityName>(hAct);
    REQUIRE((pExpName != nullptr) == (pActName != nullptr));
    if (pExpName != nullptr)
    {
      REQUIRE(std::strcmp(pExpName->GetName(), pActName->GetName()) == 0);
    }

    // Transform
    const scene::Transform* pExpTr = _rExpected.TryGet<scene::Transform>(hExp);
    const scene::Transform* pActTr = _rActual.TryGet<scene::Transform>(hAct);
    REQUIRE((pExpTr != nullptr) == (pActTr != nullptr));
    if (pExpTr != nullptr)
    {
      RequireExactVec3(pExpTr->m_v3LocalPosition, pActTr->m_v3LocalPosition);
      RequireExactQuat(pExpTr->m_qLocalRotation, pActTr->m_qLocalRotation);
      RequireExactVec3(pExpTr->m_v3LocalScale, pActTr->m_v3LocalScale);
      REQUIRE(pExpTr->m_uDepth == pActTr->m_uDepth);
      REQUIRE(pExpTr->m_uDirtyFlags == pActTr->m_uDirtyFlags);
      REQUIRE(pExpTr->HasParent() == pActTr->HasParent());
      if (pExpTr->HasParent())
      {
        REQUIRE(dctExpectedToIndex.at(pExpTr->m_hParent.Raw()) ==
                dctActualToIndex.at(pActTr->m_hParent.Raw()));
      }
      RequireExactMat4(pExpTr->m_m4LocalMatrix, pActTr->m_m4LocalMatrix);
      RequireExactMat4(pExpTr->m_m4WorldMatrix, pActTr->m_m4WorldMatrix);
    }

    // MeshRenderer
    const scene::MeshRenderer* pExpMesh = _rExpected.TryGet<scene::MeshRenderer>(hExp);
    const scene::MeshRenderer* pActMesh = _rActual.TryGet<scene::MeshRenderer>(hAct);
    REQUIRE((pExpMesh != nullptr) == (pActMesh != nullptr));
    if (pExpMesh != nullptr)
    {
      REQUIRE(pExpMesh->m_hMesh == pActMesh->m_hMesh);
      REQUIRE(pExpMesh->m_hMaterial == pActMesh->m_hMaterial);
      REQUIRE(pExpMesh->m_uLayerMask == pActMesh->m_uLayerMask);
      REQUIRE(pExpMesh->m_bVisible == pActMesh->m_bVisible);
      REQUIRE(pExpMesh->m_bCastShadows == pActMesh->m_bCastShadows);
      REQUIRE(pExpMesh->m_bReceiveShadows == pActMesh->m_bReceiveShadows);
    }

    // ParticleEmitter
    const scene::ParticleEmitter* pExpPsy = _rExpected.TryGet<scene::ParticleEmitter>(hExp);
    const scene::ParticleEmitter* pActPsy = _rActual.TryGet<scene::ParticleEmitter>(hAct);
    REQUIRE((pExpPsy != nullptr) == (pActPsy != nullptr));
    if (pExpPsy != nullptr)
    {
      REQUIRE(pExpPsy->m_hRuntimeEmitter == pActPsy->m_hRuntimeEmitter);
      REQUIRE(pExpPsy->m_hEffectAsset == pActPsy->m_hEffectAsset);
      REQUIRE(pExpPsy->m_uPsyAssetId == pActPsy->m_uPsyAssetId);
      REQUIRE(pExpPsy->m_fEmissionRateScale == pActPsy->m_fEmissionRateScale);
      REQUIRE(pExpPsy->m_bPlaying == pActPsy->m_bPlaying);
      REQUIRE(pExpPsy->m_bLooping == pActPsy->m_bLooping);
    }

    // AudioSource
    const scene::AudioSource* pExpAudio = _rExpected.TryGet<scene::AudioSource>(hExp);
    const scene::AudioSource* pActAudio = _rActual.TryGet<scene::AudioSource>(hAct);
    REQUIRE((pExpAudio != nullptr) == (pActAudio != nullptr));
    if (pExpAudio != nullptr)
    {
      REQUIRE(pExpAudio->m_hClip == pActAudio->m_hClip);
      REQUIRE(pExpAudio->m_hRuntimeSource == pActAudio->m_hRuntimeSource);
      REQUIRE(pExpAudio->m_uClipAssetId == pActAudio->m_uClipAssetId);
      REQUIRE(pExpAudio->m_fVolume == pActAudio->m_fVolume);
      REQUIRE(pExpAudio->m_fPitch == pActAudio->m_fPitch);
      REQUIRE(pExpAudio->m_fMinDistance == pActAudio->m_fMinDistance);
      REQUIRE(pExpAudio->m_fMaxDistance == pActAudio->m_fMaxDistance);
      REQUIRE(pExpAudio->m_bLooping == pActAudio->m_bLooping);
      REQUIRE(pExpAudio->m_bSpatialized == pActAudio->m_bSpatialized);
      REQUIRE(pExpAudio->m_bPlayOnAwake == pActAudio->m_bPlayOnAwake);
    }

    // AudioListener
    const scene::AudioListener* pExpListener = _rExpected.TryGet<scene::AudioListener>(hExp);
    const scene::AudioListener* pActListener = _rActual.TryGet<scene::AudioListener>(hAct);
    REQUIRE((pExpListener != nullptr) == (pActListener != nullptr));
    if (pExpListener != nullptr)
    {
      REQUIRE(pExpListener->m_fMasterVolume == pActListener->m_fMasterVolume);
      REQUIRE(pExpListener->m_bActive == pActListener->m_bActive);
    }
  }
}

} // namespace

TEST_CASE("F2-04b Full ECS scene JSON round-trip preserves exact equality", "[scene][serializer]")
{
  ecs::CRegistry oSourceRegistry;
  scene::RegisterSceneComponents(oSourceRegistry);
  editor::RegisterEditorComponents(oSourceRegistry);

  // Build a multi-level hierarchy covering every scene component type.
  const ecs::Entity hWorldRoot = editor::CreateSceneEntity(oSourceRegistry, "WorldRoot");
  const ecs::Entity hCamera = editor::CreateSceneEntity(oSourceRegistry, "MainCamera", hWorldRoot);
  const ecs::Entity hTorch = editor::CreateSceneEntity(oSourceRegistry, "DungeonTorch", hWorldRoot);
  const ecs::Entity hFlameTip = editor::CreateSceneEntity(oSourceRegistry, "FlameTip", hTorch);
  const ecs::Entity hMetadataOnly = oSourceRegistry.CreateEntity();
  editor::RenameEntity(oSourceRegistry, hMetadataOnly, "GlobalAudioState");

  scene::CTransformHierarchy::SetLocalTRS(
      oSourceRegistry,
      hWorldRoot,
      Vec3(12.5f, -3.25f, 7.75f),
      Quat::FromAxisAngle(Vec3::Up(), kHalfPi),
      Vec3(1.0f, 1.0f, 1.0f));
  scene::CTransformHierarchy::SetLocalTRS(
      oSourceRegistry,
      hCamera,
      Vec3(0.0f, 1.8f, 6.5f),
      Quat::FromAxisAngle(Vec3::Right(), -0.25f),
      Vec3(1.0f, 1.0f, 1.0f));
  scene::CTransformHierarchy::SetLocalTRS(
      oSourceRegistry,
      hTorch,
      Vec3(-2.5f, 1.25f, -4.0f),
      Quat::FromAxisAngle(Vec3::Forward(), 0.375f),
      Vec3(1.5f, 2.0f, 1.5f));
  scene::CTransformHierarchy::SetLocalTRS(
      oSourceRegistry,
      hFlameTip,
      Vec3(0.0f, 0.75f, 0.0f),
      Quat::Identity(),
      Vec3(0.5f, 0.5f, 0.5f));

  oSourceRegistry.Emplace<scene::AudioListener>(
      hCamera,
      scene::AudioListener{0.875f, true});

  oSourceRegistry.Emplace<scene::MeshRenderer>(
      hTorch,
      scene::MeshRenderer{
          scene::MeshHandle::FromParts(4u, 2u),
          scene::MaterialHandle::FromParts(9u, 3u),
          0x00FF00F1u,
          true,
          true,
          false});

  const scene::AssetId uPsyId = assets::HashAssetPath("particles/torch_fire.psy");
  const scene::AssetId uClipId = assets::HashAssetPath("audio/torch_crackle.wav");

  oSourceRegistry.Emplace<scene::ParticleEmitter>(
      hFlameTip,
      scene::ParticleEmitter{
          scene::ParticleEmitterHandle::Invalid(),
          scene::ParticleEffectHandle::FromParts(2u, 1u),
          uPsyId,
          2.25f,
          true,
          true});

  oSourceRegistry.Emplace<scene::AudioSource>(
      hFlameTip,
      scene::AudioSource{
          scene::AudioClipHandle::FromParts(5u, 1u),
          scene::AudioSourceHandle::Invalid(),
          uClipId,
          0.625f,
          1.125f,
          1.5f,
          42.5f,
          true,
          true,
          true});

  oSourceRegistry.Emplace<scene::AudioListener>(
      hMetadataOnly,
      scene::AudioListener{0.5f, false});

  scene::CTransformHierarchy oHierarchy;
  oHierarchy.UpdateWorldTransforms(oSourceRegistry);

  std::unordered_map<scene::AssetId, std::string> dctAssetPaths;
  dctAssetPaths.emplace(uPsyId, "particles/torch_fire.psy");
  dctAssetPaths.emplace(uClipId, "audio/torch_crackle.wav");

  scene::SSceneSerializeOptions oSerOptions{};
  oSerOptions.m_pAssetPathOverrides = &dctAssetPaths;
  oSerOptions.m_sSceneName = "DungeonHall";
  oSerOptions.m_bPrettyPrint = true;

  std::string sJsonText;
  std::string sError;
  REQUIRE(scene::CSceneSerializer::SerializeToJsonString(
      oSourceRegistry, sJsonText, oSerOptions, &sError));
  REQUIRE(sError.empty());
  REQUIRE(sJsonText.find("\"DungeonHall\"") != std::string::npos);
  REQUIRE(sJsonText.find("particles/torch_fire.psy") != std::string::npos);
  REQUIRE(sJsonText.find("audio/torch_crackle.wav") != std::string::npos);

  // Deserialize from in-memory JSON into a clean CRegistry.
  ecs::CRegistry oLoadedRegistry;
  scene::SSceneDeserializeResult oResult;
  REQUIRE(scene::CSceneSerializer::DeserializeFromJsonString(
      sJsonText, oLoadedRegistry, {}, &oResult, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oResult.m_uSchemaVersion == scene::kSceneSchemaVersion);
  REQUIRE(oResult.m_sSceneName == "DungeonHall");
  REQUIRE(oResult.m_uEntityCount == 5u);
  REQUIRE(oResult.m_vctCreatedEntities.size() == 5u);
  REQUIRE(oResult.m_dctResolvedAssetPaths.at(uPsyId) == "particles/torch_fire.psy");
  REQUIRE(oResult.m_dctResolvedAssetPaths.at(uClipId) == "audio/torch_crackle.wav");

  VerifyRegistriesExactMatch(oSourceRegistry, oLoadedRegistry);

  // Re-serializing the loaded scene must produce an identical JSON document.
  std::string sJsonSecondPass;
  REQUIRE(scene::CSceneSerializer::SerializeToJsonString(
      oLoadedRegistry, sJsonSecondPass, oSerOptions, &sError));
  REQUIRE(sJsonSecondPass == sJsonText);

  // Disk file round-trip (.scene).
  STempDirGuard oTempDir("enginev4_test_scene_serializer_roundtrip");
  const std::filesystem::path oScenePath = oTempDir.m_oPath / "dungeon_hall.scene";
  REQUIRE(scene::CSceneSerializer::SaveToFile(
      oScenePath.string(), oSourceRegistry, oSerOptions, &sError));
  REQUIRE(sError.empty());

  ecs::CRegistry oFileLoadedRegistry;
  scene::SSceneDeserializeResult oFileResult;
  REQUIRE(scene::CSceneSerializer::LoadFromFile(
      oScenePath.string(), oFileLoadedRegistry, {}, &oFileResult, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oFileResult.m_uEntityCount == 5u);

  VerifyRegistriesExactMatch(oSourceRegistry, oFileLoadedRegistry);
}

TEST_CASE("F2-04b AssetManager round-trip resolves .obj meshes and .mat materials", "[scene][serializer][assets]")
{
  STempDirGuard oTempDir("enginev4_test_scene_serializer_assets");

  const std::filesystem::path oMeshFile = oTempDir.m_oPath / "meshes/tri.obj";
  WriteTextFile(
      oMeshFile,
      "v 0.0 0.0 0.0\n"
      "v 1.0 0.0 0.0\n"
      "v 0.0 1.0 0.0\n"
      "f 1 2 3\n");

  assets::MaterialAsset oSourceMat{};
  oSourceMat.m_sName = "PolishedGold";
  oSourceMat.m_v4AlbedoFactor = Vec4(1.0f, 0.85f, 0.35f, 1.0f);
  oSourceMat.m_fMetallicFactor = 0.95f;
  oSourceMat.m_fRoughnessFactor = 0.2f;
  oSourceMat.m_bDoubleSided = true;
  oSourceMat.m_oAlbedoMap.SetPath("textures/gold_albedo.png");

  const std::filesystem::path oMatFile = oTempDir.m_oPath / "materials/gold.mat";
  std::error_code oEc;
  std::filesystem::create_directories(oMatFile.parent_path(), oEc);
  std::string sMatError;
  REQUIRE(assets::CMaterialLoader::SaveToFile(oMatFile.string(), oSourceMat, &sMatError));

  // Populate source AssetManager and source scene.
  assets::CAssetManager oSourceAssets;
  oSourceAssets.SetAssetRoot(oTempDir.m_oPath.string());
  REQUIRE(oSourceAssets.RegisterLoader<assets::MeshAsset>(
      assets::kExtObj, std::make_unique<assets::CObjMeshImporter>()));
  REQUIRE(oSourceAssets.RegisterLoader<assets::MaterialAsset>(
      assets::kExtMat, std::make_unique<assets::CMaterialLoader>()));

  const scene::MeshHandle hMesh = oSourceAssets.Load<assets::MeshAsset>("meshes/tri.obj");
  const scene::MaterialHandle hMat = oSourceAssets.Load<assets::MaterialAsset>("materials/gold.mat");
  REQUIRE(hMesh.IsValid());
  REQUIRE(hMat.IsValid());

  ecs::CRegistry oSourceRegistry;
  scene::RegisterSceneComponents(oSourceRegistry);
  editor::RegisterEditorComponents(oSourceRegistry);

  const ecs::Entity hProp = editor::CreateSceneEntity(oSourceRegistry, "GoldTriangle");
  scene::CTransformHierarchy::SetLocalPosition(oSourceRegistry, hProp, Vec3(3.0f, 4.0f, -5.0f));
  oSourceRegistry.Emplace<scene::MeshRenderer>(
      hProp,
      scene::MeshRenderer{hMesh, hMat, 0x7u, true, true, true});

  scene::CTransformHierarchy oHierarchy;
  oHierarchy.UpdateWorldTransforms(oSourceRegistry);

  scene::SSceneSerializeOptions oSerOptions{};
  oSerOptions.m_pAssetManager = &oSourceAssets;
  oSerOptions.m_sSceneName = "AssetScene";

  const std::filesystem::path oSceneFile = oTempDir.m_oPath / "asset_scene.scene";
  std::string sError;
  REQUIRE(scene::CSceneSerializer::SaveToFile(
      oSceneFile.string(), oSourceRegistry, oSerOptions, &sError));
  REQUIRE(sError.empty());

  // Load into a completely fresh AssetManager + fresh CRegistry.
  assets::CAssetManager oLoadedAssets;
  oLoadedAssets.SetAssetRoot(oTempDir.m_oPath.string());
  REQUIRE(oLoadedAssets.RegisterLoader<assets::MeshAsset>(
      assets::kExtObj, std::make_unique<assets::CObjMeshImporter>()));
  REQUIRE(oLoadedAssets.RegisterLoader<assets::MaterialAsset>(
      assets::kExtMat, std::make_unique<assets::CMaterialLoader>()));

  scene::SSceneDeserializeOptions oDeserOptions{};
  oDeserOptions.m_pAssetManager = &oLoadedAssets;
  oDeserOptions.m_bLoadReferencedAssets = true;
  oDeserOptions.m_bFailOnMissingAssets = true;

  ecs::CRegistry oLoadedRegistry;
  scene::SSceneDeserializeResult oResult;
  REQUIRE(scene::CSceneSerializer::LoadFromFile(
      oSceneFile.string(), oLoadedRegistry, oDeserOptions, &oResult, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oResult.m_uEntityCount == 1u);

  const ecs::Entity hLoadedProp = oResult.m_vctCreatedEntities[0u];
  const scene::MeshRenderer* pLoadedMr = oLoadedRegistry.TryGet<scene::MeshRenderer>(hLoadedProp);
  REQUIRE(pLoadedMr != nullptr);
  REQUIRE(pLoadedMr->m_hMesh.IsValid());
  REQUIRE(pLoadedMr->m_hMaterial.IsValid());
  REQUIRE(oLoadedAssets.GetVirtualPath(pLoadedMr->m_hMesh) == "meshes/tri.obj");
  REQUIRE(oLoadedAssets.GetVirtualPath(pLoadedMr->m_hMaterial) == "materials/gold.mat");

  const assets::MeshAsset* pLoadedMesh = oLoadedAssets.Get(pLoadedMr->m_hMesh);
  const assets::MaterialAsset* pLoadedMat = oLoadedAssets.Get(pLoadedMr->m_hMaterial);
  REQUIRE(pLoadedMesh != nullptr);
  REQUIRE(pLoadedMesh->VertexCount() == 3u);
  REQUIRE(pLoadedMesh->TriangleCount() == 1u);

  REQUIRE(pLoadedMat != nullptr);
  REQUIRE(pLoadedMat->m_sName == "PolishedGold");
  REQUIRE(pLoadedMat->m_fMetallicFactor == 0.95f);
  REQUIRE(pLoadedMat->m_fRoughnessFactor == 0.2f);
  REQUIRE(pLoadedMat->m_bDoubleSided);
  REQUIRE(pLoadedMat->m_oAlbedoMap.m_sPath == "textures/gold_albedo.png");

  // Missing asset with m_bFailOnMissingAssets = true must fail atomically without clearing registry.
  assets::CAssetManager oEmptyAssets;
  oEmptyAssets.SetAssetRoot(oTempDir.m_oPath.string());
  oDeserOptions.m_pAssetManager = &oEmptyAssets;
  REQUIRE_FALSE(scene::CSceneSerializer::LoadFromFile(
      oSceneFile.string(), oLoadedRegistry, oDeserOptions, nullptr, &sError));
  REQUIRE_FALSE(sError.empty());
  REQUIRE(oLoadedRegistry.AliveCount() == 1u);
}

TEST_CASE("F2-04b Hand-authored JSON path hashing and runtime handle policy", "[scene][serializer]")
{
  const char* szJson = R"json(
  {
    "version": 1,
    "name": "StubOnlyScene",
    "entities": [
      {
        "id": 10,
        "name": "EmitterAndSound",
        "components": {
          "Transform": {
            "position": [1.0, 2.0, 3.0]
          },
          "ParticleEmitter": {
            "psyPath": "Particles\\Sparks.PSY",
            "runtimeEmitterHandleRaw": 4100,
            "emissionRateScale": 3.5,
            "playing": false,
            "looping": true
          },
          "AudioSource": {
            "clipPath": "./Audio/Sparks.OGG",
            "runtimeSourceHandleRaw": 4101,
            "volume": 0.4,
            "pitch": 0.9,
            "minDistance": 2.0,
            "maxDistance": 25.0,
            "looping": false,
            "spatialized": true,
            "playOnAwake": false
          }
        }
      }
    ]
  }
  )json";

  ecs::CRegistry oRegistry;
  scene::SSceneDeserializeResult oResult;
  std::string sError;
  REQUIRE(scene::CSceneSerializer::DeserializeFromJsonString(
      szJson, oRegistry, {}, &oResult, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oResult.m_vctCreatedEntities.size() == 1u);

  const ecs::Entity hEnt = oResult.m_vctCreatedEntities[0u];
  const scene::ParticleEmitter& rPsy = oRegistry.Get<scene::ParticleEmitter>(hEnt);
  const scene::AudioSource& rAudio = oRegistry.Get<scene::AudioSource>(hEnt);

  REQUIRE(rPsy.m_uPsyAssetId == assets::HashAssetPath("particles/sparks.psy"));
  REQUIRE(oResult.m_dctResolvedAssetPaths.at(rPsy.m_uPsyAssetId) == "particles/sparks.psy");
  REQUIRE_FALSE(rPsy.m_hRuntimeEmitter.IsValid());

  REQUIRE(rAudio.m_uClipAssetId == assets::HashAssetPath("audio/sparks.ogg"));
  REQUIRE(oResult.m_dctResolvedAssetPaths.at(rAudio.m_uClipAssetId) == "audio/sparks.ogg");
  REQUIRE_FALSE(rAudio.m_hRuntimeSource.IsValid());

  // With m_bPreserveRuntimeHandles = true, raw runtime handles are preserved.
  scene::SSceneDeserializeOptions oPreserveOptions{};
  oPreserveOptions.m_bPreserveRuntimeHandles = true;
  REQUIRE(scene::CSceneSerializer::DeserializeFromJsonString(
      szJson, oRegistry, oPreserveOptions, &oResult, &sError));
  const ecs::Entity hEnt2 = oResult.m_vctCreatedEntities[0u];
  REQUIRE(oRegistry.Get<scene::ParticleEmitter>(hEnt2).m_hRuntimeEmitter.Raw() == 4100u);
  REQUIRE(oRegistry.Get<scene::AudioSource>(hEnt2).m_hRuntimeSource.Raw() == 4101u);
}

TEST_CASE("F2-04b Validation rejects malformed scenes atomically without mutating registry", "[scene][serializer]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  const ecs::Entity hExisting = editor::CreateSceneEntity(oRegistry, "Sentinel");
  REQUIRE(oRegistry.AliveCount() == 1u);

  std::string sError;

  // Empty & malformed JSON.
  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString("", oRegistry, {}, nullptr, &sError));
  REQUIRE_FALSE(sError.empty());
  REQUIRE(oRegistry.AliveCount() == 1u);
  REQUIRE(oRegistry.IsAlive(hExisting));

  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString("{bad json", oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // Unsupported version.
  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString(
      R"({"version": 99, "entities": []})", oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // Duplicate entity ID.
  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString(
      R"({"version": 1, "entities": [{"id": 1}, {"id": 1}]})", oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // Self-parenting.
  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString(
      R"({"version": 1, "entities": [{"id": 0, "components": {"Transform": {"parent": 0}}}]})",
      oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // 2-node parent cycle.
  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString(
      R"({"version": 1, "entities": [
        {"id": 0, "components": {"Transform": {"parent": 1}}},
        {"id": 1, "components": {"Transform": {"parent": 0}}}
      ]})",
      oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // Dangling parent reference.
  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString(
      R"({"version": 1, "entities": [
        {"id": 0, "components": {"Transform": {"parent": 42}}}
      ]})",
      oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // Parent without Transform.
  REQUIRE_FALSE(scene::CSceneSerializer::DeserializeFromJsonString(
      R"({"version": 1, "entities": [
        {"id": 0, "components": {}},
        {"id": 1, "components": {"Transform": {"parent": 0}}}
      ]})",
      oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // File I/O errors.
  REQUIRE_FALSE(scene::CSceneSerializer::SaveToFile("", oRegistry, {}, &sError));
  REQUIRE_FALSE(scene::CSceneSerializer::LoadFromFile("", oRegistry, {}, nullptr, &sError));
  REQUIRE_FALSE(scene::CSceneSerializer::LoadFromFile(
      "/nonexistent/path/that/does/not/exist.scene", oRegistry, {}, nullptr, &sError));
  REQUIRE(oRegistry.IsAlive(hExisting));

  // Non-finite float rejected on serialization.
  scene::Transform& rTr = oRegistry.Get<scene::Transform>(hExisting);
  rTr.m_v3LocalPosition.m_fX = std::numeric_limits<float>::quiet_NaN();
  std::string sOutJson;
  REQUIRE_FALSE(scene::CSceneSerializer::SerializeToJsonString(oRegistry, sOutJson, {}, &sError));
  REQUIRE_FALSE(sError.empty());
  REQUIRE(sOutJson.empty());
}
