#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialLoader.h"
#include "core/math/MathCommon.h"
#include "scene/SceneHandles.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

namespace
{

class CTempDirGuard
{
public:
  explicit CTempDirGuard(std::string_view _sFolderName)
  {
    std::error_code oEc;
    m_oDirPath = std::filesystem::temp_directory_path(oEc) / std::filesystem::path(_sFolderName);
    if (!oEc)
    {
      std::filesystem::remove_all(m_oDirPath, oEc);
      oEc.clear();
      std::filesystem::create_directories(m_oDirPath, oEc);
    }
  }

  ~CTempDirGuard() noexcept
  {
    std::error_code oEc;
    if (!m_oDirPath.empty())
    {
      std::filesystem::remove_all(m_oDirPath, oEc);
    }
  }

  CTempDirGuard(const CTempDirGuard&) = delete;
  CTempDirGuard& operator=(const CTempDirGuard&) = delete;

  [[nodiscard]] const std::filesystem::path& Path() const noexcept
  {
    return m_oDirPath;
  }

  [[nodiscard]] std::string FilePath(std::string_view _sFileName) const
  {
    return (m_oDirPath / std::filesystem::path(_sFileName)).string();
  }

private:
  std::filesystem::path m_oDirPath;
};

[[nodiscard]] bool WriteTextFile(const std::string& _sPath, std::string_view _sContent)
{
  std::error_code oEc;
  const std::filesystem::path oParent = std::filesystem::path(_sPath).parent_path();
  if (!oParent.empty())
  {
    std::filesystem::create_directories(oParent, oEc);
  }

  std::ofstream oOut(_sPath, std::ios::binary | std::ios::trunc);
  if (!oOut.is_open())
  {
    return false;
  }
  oOut.write(_sContent.data(), static_cast<std::streamsize>(_sContent.size()));
  return oOut.good();
}

[[nodiscard]] bool ApproxEqual(float _fA, float _fB, float _fEps = 1e-5f) noexcept
{
  return std::fabs(_fA - _fB) <= _fEps;
}

} // namespace

TEST_CASE("MaterialAsset handle binding and alpha mode helpers", "[assets][material]")
{
  STATIC_REQUIRE(std::is_same_v<assets::AssetHandle<assets::MaterialAsset>, scene::MaterialHandle>);
  STATIC_REQUIRE(assets::kInvalidBindlessIndex == 0xFFFFFFFFu);

  REQUIRE(std::string(assets::AlphaModeToString(assets::EMaterialAlphaMode::Opaque)) == "Opaque");
  REQUIRE(std::string(assets::AlphaModeToString(assets::EMaterialAlphaMode::Mask)) == "Mask");
  REQUIRE(std::string(assets::AlphaModeToString(assets::EMaterialAlphaMode::Blend)) == "Blend");

  assets::EMaterialAlphaMode eMode = assets::EMaterialAlphaMode::Opaque;
  REQUIRE(assets::TryParseAlphaMode("Opaque", eMode));
  REQUIRE(eMode == assets::EMaterialAlphaMode::Opaque);
  REQUIRE(assets::TryParseAlphaMode("MASK", eMode));
  REQUIRE(eMode == assets::EMaterialAlphaMode::Mask);
  REQUIRE(assets::TryParseAlphaMode("blend", eMode));
  REQUIRE(eMode == assets::EMaterialAlphaMode::Blend);

  eMode = assets::EMaterialAlphaMode::Mask;
  REQUIRE_FALSE(assets::TryParseAlphaMode("Additive", eMode));
  REQUIRE_FALSE(assets::TryParseAlphaMode("", eMode));
  REQUIRE(eMode == assets::EMaterialAlphaMode::Mask);
}

TEST_CASE("CMaterialLoader parses full .mat schema with all PBR fields and textures", "[assets][material]")
{
  constexpr std::string_view kFullMaterialJson = R"json(
  {
    "version": 1,
    "name": "BrushedSteel",
    "textures": {
      "albedo": "./Textures\\Steel_Albedo.PNG",
      "metallic": "textures/steel_metallic.png",
      "roughness": "textures//steel_roughness.png",
      "normal": "/textures/steel_normal.png",
      "emissive": "Textures/Steel_Emissive.png"
    },
    "albedoFactor": [0.85, 0.9, 0.95, 0.75],
    "metallicFactor": 0.92,
    "roughnessFactor": 0.28,
    "normalScale": 1.35,
    "emissiveFactor": [0.2, 0.4, 2.5],
    "alphaMode": "Mask",
    "alphaCutoff": 0.35,
    "doubleSided": true
  }
  )json";

  assets::MaterialAsset oMat;
  std::string sError;
  REQUIRE(assets::CMaterialLoader::LoadFromJsonString(kFullMaterialJson, oMat, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oMat.IsValid());

  REQUIRE(oMat.m_uSchemaVersion == assets::kMaterialSchemaVersion);
  REQUIRE(oMat.m_sName == "BrushedSteel");

  // Normalized paths, deterministic AssetIDs, and invalid bindless indices ready for F1-05b.
  REQUIRE(oMat.m_oAlbedoMap.HasTexturePath());
  REQUIRE(oMat.m_oAlbedoMap.m_sPath == "textures/steel_albedo.png");
  REQUIRE(oMat.m_oAlbedoMap.m_uAssetId == assets::HashAssetPath("textures/steel_albedo.png"));
  REQUIRE_FALSE(oMat.m_oAlbedoMap.HasBindlessIndex());
  REQUIRE(oMat.m_oAlbedoMap.m_uBindlessIndex == assets::kInvalidBindlessIndex);

  REQUIRE(oMat.m_oMetallicMap.m_sPath == "textures/steel_metallic.png");
  REQUIRE(oMat.m_oMetallicMap.m_uAssetId == assets::HashAssetPath("textures/steel_metallic.png"));
  REQUIRE(oMat.m_oMetallicMap.m_uBindlessIndex == assets::kInvalidBindlessIndex);

  REQUIRE(oMat.m_oRoughnessMap.m_sPath == "textures/steel_roughness.png");
  REQUIRE(oMat.m_oRoughnessMap.m_uAssetId == assets::HashAssetPath("textures/steel_roughness.png"));
  REQUIRE(oMat.m_oRoughnessMap.m_uBindlessIndex == assets::kInvalidBindlessIndex);

  REQUIRE(oMat.m_oNormalMap.m_sPath == "textures/steel_normal.png");
  REQUIRE(oMat.m_oNormalMap.m_uAssetId == assets::HashAssetPath("textures/steel_normal.png"));
  REQUIRE(oMat.m_oNormalMap.m_uBindlessIndex == assets::kInvalidBindlessIndex);

  REQUIRE(oMat.m_oEmissiveMap.m_sPath == "textures/steel_emissive.png");
  REQUIRE(oMat.m_oEmissiveMap.m_uAssetId == assets::HashAssetPath("textures/steel_emissive.png"));
  REQUIRE(oMat.m_oEmissiveMap.m_uBindlessIndex == assets::kInvalidBindlessIndex);

  REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fX, 0.85f));
  REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fY, 0.90f));
  REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fZ, 0.95f));
  REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fW, 0.75f));

  REQUIRE(ApproxEqual(oMat.m_fMetallicFactor, 0.92f));
  REQUIRE(ApproxEqual(oMat.m_fRoughnessFactor, 0.28f));
  REQUIRE(ApproxEqual(oMat.m_fNormalScale, 1.35f));

  REQUIRE(ApproxEqual(oMat.m_v3EmissiveFactor.m_fX, 0.2f));
  REQUIRE(ApproxEqual(oMat.m_v3EmissiveFactor.m_fY, 0.4f));
  REQUIRE(ApproxEqual(oMat.m_v3EmissiveFactor.m_fZ, 2.5f));

  REQUIRE(oMat.m_eAlphaMode == assets::EMaterialAlphaMode::Mask);
  REQUIRE(ApproxEqual(oMat.m_fAlphaCutoff, 0.35f));
  REQUIRE(oMat.m_bDoubleSided);
}

TEST_CASE("CMaterialLoader applies sensible defaults for omitted and null fields", "[assets][material]")
{
  SECTION("Empty JSON object uses defaults")
  {
    assets::MaterialAsset oMat;
    oMat.m_sName = "DirtyState";
    oMat.m_fMetallicFactor = 0.7f;
    oMat.m_oAlbedoMap.SetPath("old/path.png");

    std::string sError;
    REQUIRE(assets::CMaterialLoader::LoadFromJsonString("{}", oMat, &sError));
    REQUIRE(sError.empty());
    REQUIRE(oMat.IsValid());

    REQUIRE(oMat.m_uSchemaVersion == assets::kMaterialSchemaVersion);
    REQUIRE(oMat.m_sName.empty());

    REQUIRE_FALSE(oMat.m_oAlbedoMap.HasTexturePath());
    REQUIRE(oMat.m_oAlbedoMap.m_uAssetId == assets::kInvalidAssetID);
    REQUIRE(oMat.m_oAlbedoMap.m_uBindlessIndex == assets::kInvalidBindlessIndex);
    REQUIRE_FALSE(oMat.m_oMetallicMap.HasTexturePath());
    REQUIRE_FALSE(oMat.m_oRoughnessMap.HasTexturePath());
    REQUIRE_FALSE(oMat.m_oNormalMap.HasTexturePath());
    REQUIRE_FALSE(oMat.m_oEmissiveMap.HasTexturePath());

    REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fX, 1.0f));
    REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fY, 1.0f));
    REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fZ, 1.0f));
    REQUIRE(ApproxEqual(oMat.m_v4AlbedoFactor.m_fW, 1.0f));
    REQUIRE(ApproxEqual(oMat.m_fMetallicFactor, 0.0f));
    REQUIRE(ApproxEqual(oMat.m_fRoughnessFactor, 1.0f));
    REQUIRE(ApproxEqual(oMat.m_fNormalScale, 1.0f));
    REQUIRE(ApproxEqual(oMat.m_v3EmissiveFactor.m_fX, 0.0f));
    REQUIRE(ApproxEqual(oMat.m_v3EmissiveFactor.m_fY, 0.0f));
    REQUIRE(ApproxEqual(oMat.m_v3EmissiveFactor.m_fZ, 0.0f));
    REQUIRE(oMat.m_eAlphaMode == assets::EMaterialAlphaMode::Opaque);
    REQUIRE(ApproxEqual(oMat.m_fAlphaCutoff, 0.5f));
    REQUIRE_FALSE(oMat.m_bDoubleSided);
  }

  SECTION("Null textures object and null/empty texture slots are accepted")
  {
    assets::MaterialAsset oMat;
    REQUIRE(assets::CMaterialLoader::LoadFromJsonString(R"({"textures": null, "alphaMode": "Blend"})", oMat));
    REQUIRE(oMat.m_eAlphaMode == assets::EMaterialAlphaMode::Blend);
    REQUIRE_FALSE(oMat.m_oAlbedoMap.HasTexturePath());

    REQUIRE(assets::CMaterialLoader::LoadFromJsonString(
        R"({"textures": {"albedo": null, "metallic": "", "normal": "tex/n.png"}})", oMat));
    REQUIRE_FALSE(oMat.m_oAlbedoMap.HasTexturePath());
    REQUIRE_FALSE(oMat.m_oMetallicMap.HasTexturePath());
    REQUIRE(oMat.m_oNormalMap.m_sPath == "tex/n.png");
  }
}

TEST_CASE("CMaterialLoader rejects malformed JSON and invalid fields without exceptions", "[assets][material]")
{
  const auto ExpectFailure = [](std::string_view _sJson)
  {
    assets::MaterialAsset oMat;
    oMat.m_sName = "ShouldBeReset";
    oMat.m_fMetallicFactor = 0.5f;

    std::string sError;
    REQUIRE_FALSE(assets::CMaterialLoader::LoadFromJsonString(_sJson, oMat, &sError));
    REQUIRE_FALSE(sError.empty());
    // Output must be cleanly reset on failure.
    REQUIRE(oMat.m_sName.empty());
    REQUIRE(ApproxEqual(oMat.m_fMetallicFactor, 0.0f));
  };

  // Syntax & root type errors.
  ExpectFailure("");
  ExpectFailure("{ invalid json");
  ExpectFailure("[]");
  ExpectFailure("42");
  ExpectFailure("\"string\"");

  // Schema version errors.
  ExpectFailure(R"({"version": 2})");
  ExpectFailure(R"({"version": 0})");
  ExpectFailure(R"({"version": "1"})");
  ExpectFailure(R"({"version": 1.5})");

  // Name & textures type errors.
  ExpectFailure(R"({"name": 123})");
  ExpectFailure(R"({"textures": []})");
  ExpectFailure(R"({"textures": {"albedo": 99}})");
  ExpectFailure(R"({"textures": {"roughness": true}})");

  // Factor type & range errors.
  ExpectFailure(R"({"albedoFactor": [1.0, 1.0, 1.0]})");
  ExpectFailure(R"({"albedoFactor": [1.0, -0.1, 1.0, 1.0]})");
  ExpectFailure(R"({"albedoFactor": [1.0, 1.0, 1.0, 1.5]})");
  ExpectFailure(R"({"albedoFactor": ["1.0", 1.0, 1.0, 1.0]})");
  ExpectFailure(R"({"metallicFactor": -0.01})");
  ExpectFailure(R"({"metallicFactor": 1.01})");
  ExpectFailure(R"({"metallicFactor": "0.5"})");
  ExpectFailure(R"({"roughnessFactor": -0.5})");
  ExpectFailure(R"({"roughnessFactor": 2.0})");
  ExpectFailure(R"({"normalScale": -1.0})");
  ExpectFailure(R"({"emissiveFactor": [1.0, 1.0]})");
  ExpectFailure(R"({"emissiveFactor": [0.0, -0.5, 0.0]})");
  ExpectFailure(R"({"alphaCutoff": -0.1})");
  ExpectFailure(R"({"alphaCutoff": 1.1})");

  // Alpha mode & doubleSided errors.
  ExpectFailure(R"({"alphaMode": "Additive"})");
  ExpectFailure(R"({"alphaMode": 1})");
  ExpectFailure(R"({"doubleSided": "true"})");

  // Missing file & empty path.
  assets::MaterialAsset oMat;
  std::string sError;
  REQUIRE_FALSE(assets::CMaterialLoader::LoadFromFile("", oMat, &sError));
  REQUIRE_FALSE(sError.empty());

  REQUIRE_FALSE(assets::CMaterialLoader::LoadFromFile("non_existent_dir_12345/missing.mat", oMat, &sError));
  REQUIRE_FALSE(sError.empty());
}

TEST_CASE("CMaterialLoader serializes and round-trips MaterialAsset cleanly", "[assets][material]")
{
  assets::MaterialAsset oOriginal;
  oOriginal.m_sName = "NeonGlass";
  oOriginal.m_oAlbedoMap.SetPath("textures/glass_albedo.png");
  oOriginal.m_oRoughnessMap.SetPath("textures/glass_roughness.png");
  oOriginal.m_oEmissiveMap.SetPath("textures/glass_emissive.png");
  oOriginal.m_v4AlbedoFactor = core::math::Vec4(0.2f, 0.8f, 1.0f, 0.45f);
  oOriginal.m_fMetallicFactor = 0.1f;
  oOriginal.m_fRoughnessFactor = 0.15f;
  oOriginal.m_fNormalScale = 0.8f;
  oOriginal.m_v3EmissiveFactor = core::math::Vec3(0.0f, 1.5f, 3.0f);
  oOriginal.m_eAlphaMode = assets::EMaterialAlphaMode::Blend;
  oOriginal.m_fAlphaCutoff = 0.25f;
  oOriginal.m_bDoubleSided = true;

  std::string sJson;
  std::string sError;
  REQUIRE(assets::CMaterialLoader::SerializeToJsonString(oOriginal, sJson, &sError));
  REQUIRE(sError.empty());
  REQUIRE_FALSE(sJson.empty());

  assets::MaterialAsset oRoundTrip;
  REQUIRE(assets::CMaterialLoader::LoadFromJsonString(sJson, oRoundTrip, &sError));
  REQUIRE(sError.empty());

  REQUIRE(oRoundTrip.m_uSchemaVersion == oOriginal.m_uSchemaVersion);
  REQUIRE(oRoundTrip.m_sName == oOriginal.m_sName);
  REQUIRE(oRoundTrip.m_oAlbedoMap.m_sPath == oOriginal.m_oAlbedoMap.m_sPath);
  REQUIRE(oRoundTrip.m_oAlbedoMap.m_uAssetId == oOriginal.m_oAlbedoMap.m_uAssetId);
  REQUIRE_FALSE(oRoundTrip.m_oMetallicMap.HasTexturePath());
  REQUIRE(oRoundTrip.m_oRoughnessMap.m_sPath == oOriginal.m_oRoughnessMap.m_sPath);
  REQUIRE_FALSE(oRoundTrip.m_oNormalMap.HasTexturePath());
  REQUIRE(oRoundTrip.m_oEmissiveMap.m_sPath == oOriginal.m_oEmissiveMap.m_sPath);
  REQUIRE(ApproxEqual(oRoundTrip.m_v4AlbedoFactor.m_fX, oOriginal.m_v4AlbedoFactor.m_fX));
  REQUIRE(ApproxEqual(oRoundTrip.m_v4AlbedoFactor.m_fY, oOriginal.m_v4AlbedoFactor.m_fY));
  REQUIRE(ApproxEqual(oRoundTrip.m_v4AlbedoFactor.m_fZ, oOriginal.m_v4AlbedoFactor.m_fZ));
  REQUIRE(ApproxEqual(oRoundTrip.m_v4AlbedoFactor.m_fW, oOriginal.m_v4AlbedoFactor.m_fW));
  REQUIRE(ApproxEqual(oRoundTrip.m_fMetallicFactor, oOriginal.m_fMetallicFactor));
  REQUIRE(ApproxEqual(oRoundTrip.m_fRoughnessFactor, oOriginal.m_fRoughnessFactor));
  REQUIRE(ApproxEqual(oRoundTrip.m_fNormalScale, oOriginal.m_fNormalScale));
  REQUIRE(ApproxEqual(oRoundTrip.m_v3EmissiveFactor.m_fX, oOriginal.m_v3EmissiveFactor.m_fX));
  REQUIRE(ApproxEqual(oRoundTrip.m_v3EmissiveFactor.m_fY, oOriginal.m_v3EmissiveFactor.m_fY));
  REQUIRE(ApproxEqual(oRoundTrip.m_v3EmissiveFactor.m_fZ, oOriginal.m_v3EmissiveFactor.m_fZ));
  REQUIRE(oRoundTrip.m_eAlphaMode == oOriginal.m_eAlphaMode);
  REQUIRE(ApproxEqual(oRoundTrip.m_fAlphaCutoff, oOriginal.m_fAlphaCutoff));
  REQUIRE(oRoundTrip.m_bDoubleSided == oOriginal.m_bDoubleSided);

  // Disk save + load round-trip.
  CTempDirGuard oTempDir("enginev4_test_material_roundtrip");
  const std::string sFilePath = oTempDir.FilePath("neon_glass.mat");
  REQUIRE(assets::CMaterialLoader::SaveToFile(sFilePath, oOriginal, &sError));

  assets::MaterialAsset oFromDisk;
  REQUIRE(assets::CMaterialLoader::LoadFromFile(sFilePath, oFromDisk, &sError));
  REQUIRE(oFromDisk.m_sName == "NeonGlass");
  REQUIRE(oFromDisk.m_eAlphaMode == assets::EMaterialAlphaMode::Blend);

  // Serialization rejects invalid MaterialAsset (NaN / out-of-range).
  assets::MaterialAsset oInvalid;
  oInvalid.m_fRoughnessFactor = std::numeric_limits<float>::quiet_NaN();
  REQUIRE_FALSE(oInvalid.IsValid());
  REQUIRE_FALSE(assets::CMaterialLoader::SerializeToJsonString(oInvalid, sJson, &sError));
  REQUIRE_FALSE(sError.empty());
}

TEST_CASE("CMaterialLoader integrates with CAssetManager caching and generational handles", "[assets][material]")
{
  CTempDirGuard oTempDir("enginev4_test_material_manager");
  const std::string sValidMatPath = oTempDir.FilePath("materials/gold.mat");
  const std::string sBrokenMatPath = oTempDir.FilePath("materials/broken.mat");

  REQUIRE(WriteTextFile(sValidMatPath, R"json(
  {
    "version": 1,
    "name": "Gold",
    "textures": {
      "albedo": "textures/gold_albedo.png",
      "metallic": "textures/gold_metallic.png",
      "roughness": "textures/gold_roughness.png"
    },
    "albedoFactor": [1.0, 0.84, 0.0, 1.0],
    "metallicFactor": 1.0,
    "roughnessFactor": 0.2,
    "alphaMode": "Opaque"
  }
  )json"));

  REQUIRE(WriteTextFile(sBrokenMatPath, R"json({ "alphaMode": "InvalidMode" })json"));

  assets::CAssetManager oManager;
  oManager.SetAssetRoot(oTempDir.Path().string());
  REQUIRE(oManager.RegisterLoader<assets::MaterialAsset>(
      assets::kExtMat,
      std::make_unique<assets::CMaterialLoader>()));

  // Load valid .mat via CAssetManager -> returns scene::MaterialHandle.
  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const scene::MaterialHandle hGold = oManager.Load<assets::MaterialAsset>("materials/gold.mat", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hGold.IsValid());
  REQUIRE(oManager.IsLoaded(hGold));
  REQUIRE(oManager.LoadedCount<assets::MaterialAsset>() == 1u);

  const assets::MaterialAsset* pGold = oManager.Get(hGold);
  REQUIRE(pGold != nullptr);
  REQUIRE(pGold->m_sName == "Gold");
  REQUIRE(ApproxEqual(pGold->m_fMetallicFactor, 1.0f));
  REQUIRE(ApproxEqual(pGold->m_fRoughnessFactor, 0.2f));
  REQUIRE(pGold->m_oAlbedoMap.m_sPath == "textures/gold_albedo.png");

  // Cache hit with non-normalized virtual path returns exact same handle.
  const scene::MaterialHandle hGoldCached = oManager.Load<assets::MaterialAsset>("./Materials\\Gold.MAT", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hGoldCached == hGold);
  REQUIRE(oManager.LoadedCount<assets::MaterialAsset>() == 1u);
  REQUIRE(oManager.GetAssetId(hGold) == assets::HashAssetPath("materials/gold.mat"));
  REQUIRE(std::string(oManager.GetVirtualPath(hGold)) == "materials/gold.mat");

  // Broken or missing .mat fails cleanly without polluting cache.
  const scene::MaterialHandle hBroken = oManager.Load<assets::MaterialAsset>("materials/broken.mat", &eStatus);
  REQUIRE_FALSE(hBroken.IsValid());
  REQUIRE(eStatus == assets::EAssetLoadStatus::LoadFailed);

  const scene::MaterialHandle hMissing = oManager.Load<assets::MaterialAsset>("materials/missing.mat", &eStatus);
  REQUIRE_FALSE(hMissing.IsValid());
  REQUIRE(eStatus == assets::EAssetLoadStatus::LoadFailed);
  REQUIRE(oManager.LoadedCount<assets::MaterialAsset>() == 1u);

  // Unload invalidates stale handle; reload advances generation.
  REQUIRE(oManager.Unload(hGold));
  REQUIRE_FALSE(oManager.IsLoaded(hGold));
  REQUIRE(oManager.Get(hGold) == nullptr);
  REQUIRE(oManager.LoadedCount<assets::MaterialAsset>() == 0u);

  const scene::MaterialHandle hGoldReloaded = oManager.Load<assets::MaterialAsset>("materials/gold.mat", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hGoldReloaded.IsValid());
  REQUIRE(hGoldReloaded != hGold);
  REQUIRE(hGoldReloaded.Index() == hGold.Index());
  REQUIRE(hGoldReloaded.Generation() != hGold.Generation());
  REQUIRE(oManager.Get(hGold) == nullptr);
  REQUIRE(oManager.Get(hGoldReloaded) != nullptr);
}
