#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialLoader.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/MaterialEditorContext.h"
#include "editor/MaterialEditorPanel.h"
#include "render/CubeOrbitDemo.h"
#include "render/ImGuiPass.h"
#include "render/RenderDevice.h"
#include "scene/MeshRenderer.h"
#include "scene/SceneComponents.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <system_error>

namespace
{

class CScopedTempDir
{
public:
  explicit CScopedTempDir(const char* _szPrefix)
  {
    const auto uTick = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    std::error_code oEc;
    m_oPath = std::filesystem::temp_directory_path(oEc) /
              (std::string(_szPrefix) + "_" + std::to_string(uTick));
    std::filesystem::create_directories(m_oPath, oEc);
  }

  ~CScopedTempDir()
  {
    std::error_code oEc;
    std::filesystem::remove_all(m_oPath, oEc);
  }

  [[nodiscard]] const std::filesystem::path& Path() const noexcept
  {
    return m_oPath;
  }

  [[nodiscard]] std::string PathString() const
  {
    return m_oPath.generic_string();
  }

private:
  std::filesystem::path m_oPath;
};

void WriteTextFile(const std::filesystem::path& _oPath, const std::string& _sContent)
{
  std::error_code oEc;
  if (_oPath.has_parent_path())
  {
    std::filesystem::create_directories(_oPath.parent_path(), oEc);
  }
  std::ofstream oOut(_oPath, std::ios::binary | std::ios::trunc);
  oOut.write(_sContent.data(), static_cast<std::streamsize>(_sContent.size()));
}

void SetupAssetManagerWithMatLoader(assets::CAssetManager& _rManager, const std::string& _sRoot)
{
  _rManager.SetAssetRoot(_sRoot);
  REQUIRE(_rManager.RegisterLoader<assets::MaterialAsset>(
      assets::kExtMat, std::make_unique<assets::CMaterialLoader>()));
}

} // namespace

TEST_CASE("MaterialEditorContext discovers .mat files deterministically and supports subdirectory filtering",
          "[editor][material]")
{
  CScopedTempDir oTempDir("enginev4_mat_catalog");

  assets::MaterialAsset oMatA{};
  oMatA.m_sName = "AlphaMat";

  std::error_code oEc;
  std::filesystem::create_directories(oTempDir.Path() / "materials/nested", oEc);
  std::filesystem::create_directories(oTempDir.Path() / "other", oEc);

  REQUIRE(assets::CMaterialLoader::SaveToFile(
      (oTempDir.Path() / "materials/zeta.mat").generic_string(), oMatA));
  REQUIRE(assets::CMaterialLoader::SaveToFile(
      (oTempDir.Path() / "materials/nested/alpha.mat").generic_string(), oMatA));
  REQUIRE(assets::CMaterialLoader::SaveToFile(
      (oTempDir.Path() / "other/root_mat.mat").generic_string(), oMatA));

  // Non-.mat files must be ignored.
  WriteTextFile(oTempDir.Path() / "materials/readme.txt", "not a material");
  WriteTextFile(oTempDir.Path() / "materials/albedo.png", "fake png");

  assets::CAssetManager oAssets;
  SetupAssetManagerWithMatLoader(oAssets, oTempDir.PathString());

  editor::CMaterialEditorContext oContext(&oAssets);
  const uint32_t uCount = oContext.RefreshCatalog();
  REQUIRE(uCount == 3u);

  const auto& vctCatalog = oContext.GetCatalog();
  REQUIRE(vctCatalog.size() == 3u);
  CHECK(vctCatalog[0].m_sVirtualPath == "materials/nested/alpha.mat");
  CHECK(vctCatalog[0].m_sDisplayName == "alpha");
  CHECK(vctCatalog[1].m_sVirtualPath == "materials/zeta.mat");
  CHECK(vctCatalog[1].m_sDisplayName == "zeta");
  CHECK(vctCatalog[2].m_sVirtualPath == "other/root_mat.mat");
  CHECK(vctCatalog[2].m_sDisplayName == "root_mat");

  // Restricting search subdirectory only discovers materials under "materials".
  oContext.SetSearchSubDirectory("materials");
  CHECK(oContext.RefreshCatalog() == 2u);
  CHECK(oContext.FindEntryByPath("materials/zeta.mat") != nullptr);
  CHECK(oContext.FindEntryByPath("other/root_mat.mat") == nullptr);
}

TEST_CASE("Material selector assigns .mat to ECS MeshRenderer and deduplicates handles",
          "[editor][material]")
{
  CScopedTempDir oTempDir("enginev4_mat_assign");

  assets::MaterialAsset oCopper{};
  oCopper.m_sName = "Copper";
  oCopper.m_v4AlbedoFactor = core::math::Vec4(0.95f, 0.58f, 0.42f, 1.0f);
  oCopper.m_fMetallicFactor = 0.9f;
  oCopper.m_fRoughnessFactor = 0.25f;

  std::error_code oEc;
  std::filesystem::create_directories(oTempDir.Path() / "materials", oEc);
  REQUIRE(assets::CMaterialLoader::SaveToFile(
      (oTempDir.Path() / "materials/copper.mat").generic_string(), oCopper));

  assets::CAssetManager oAssets;
  SetupAssetManagerWithMatLoader(oAssets, oTempDir.PathString());

  editor::CMaterialEditorContext oContext(&oAssets);
  REQUIRE(oContext.RefreshCatalog() == 1u);

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);

  const ecs::Entity hEntityA = editor::CreateSceneEntity(oRegistry, "CubeA");
  const ecs::Entity hEntityB = editor::CreateSceneEntity(oRegistry, "CubeB");
  const ecs::Entity hNoMesh = editor::CreateSceneEntity(oRegistry, "EmptyEntity");
  oRegistry.Emplace<scene::MeshRenderer>(hEntityA);
  oRegistry.Emplace<scene::MeshRenderer>(hEntityB);

  std::string sError;
  REQUIRE(oContext.AssignMaterialPathToEntity(oRegistry, hEntityA, "materials/copper.mat", &sError));
  CHECK(sError.empty());

  const scene::MaterialHandle hMatA = oRegistry.Get<scene::MeshRenderer>(hEntityA).m_hMaterial;
  REQUIRE(hMatA.IsValid());
  CHECK(oContext.GetSelectedMaterial() == hMatA);
  CHECK(oContext.FormatMaterialLabel(hMatA) == "Copper (materials/copper.mat)");

  // Assigning the same path to another entity reuses the exact same generational handle.
  REQUIRE(oContext.AssignMaterialPathToEntity(oRegistry, hEntityB, "materials/copper.mat", &sError));
  CHECK(oRegistry.Get<scene::MeshRenderer>(hEntityB).m_hMaterial == hMatA);

  // Assigning to an entity without MeshRenderer must fail gracefully.
  CHECK_FALSE(oContext.AssignMaterialPathToEntity(oRegistry, hNoMesh, "materials/copper.mat", &sError));
  CHECK_FALSE(sError.empty());
}

TEST_CASE("Live .mat editing mutates MaterialAsset, clamps bounds, saves to disk, and roundtrips cleanly",
          "[editor][material][persistence]")
{
  CScopedTempDir oTempDir("enginev4_mat_roundtrip");

  assets::MaterialAsset oInitial{};
  oInitial.m_sName = "InitialMat";
  oInitial.m_v4AlbedoFactor = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
  oInitial.m_fMetallicFactor = 0.0f;
  oInitial.m_fRoughnessFactor = 1.0f;

  std::error_code oEc;
  std::filesystem::create_directories(oTempDir.Path() / "materials", oEc);
  const std::string sDiskPath = (oTempDir.Path() / "materials/live_test.mat").generic_string();
  REQUIRE(assets::CMaterialLoader::SaveToFile(sDiskPath, oInitial));

  assets::CAssetManager oAssets;
  SetupAssetManagerWithMatLoader(oAssets, oTempDir.PathString());

  editor::CMaterialEditorContext oContext(&oAssets);
  REQUIRE(oContext.RefreshCatalog() == 1u);

  const scene::MaterialHandle hMat = oContext.LoadOrSelectMaterial("materials/live_test.mat");
  REQUIRE(hMat.IsValid());
  CHECK_FALSE(oContext.IsMaterialDirty(hMat));

  const uint64_t uRev0 = oContext.GetEditRevision();

  // Live edits on every PBR parameter and texture slot.
  REQUIRE(oContext.SetMaterialName(hMat, "Edited Gold"));
  REQUIRE(oContext.SetAlbedoFactor(hMat, core::math::Vec4(1.0f, 0.78f, 0.34f, 0.85f)));
  REQUIRE(oContext.SetMetallicFactor(hMat, 0.95f));
  REQUIRE(oContext.SetRoughnessFactor(hMat, 0.22f));
  REQUIRE(oContext.SetNormalScale(hMat, 1.5f));
  REQUIRE(oContext.SetEmissiveFactor(hMat, core::math::Vec3(0.2f, 0.1f, 0.05f)));
  REQUIRE(oContext.SetAlphaMode(hMat, assets::EMaterialAlphaMode::Mask));
  REQUIRE(oContext.SetAlphaCutoff(hMat, 0.35f));
  REQUIRE(oContext.SetDoubleSided(hMat, true));
  REQUIRE(oContext.SetTextureSlotPath(hMat, editor::EMaterialTextureSlotKind::Albedo, "textures/gold_albedo.png"));
  REQUIRE(oContext.SetTextureSlotPath(hMat, editor::EMaterialTextureSlotKind::Normal, "textures/gold_normal.png"));
  REQUIRE(oContext.SetTextureSlotPath(hMat, editor::EMaterialTextureSlotKind::Roughness, "textures/gold_rough.png"));

  CHECK(oContext.IsMaterialDirty(hMat));
  CHECK(oContext.IsSelectedMaterialDirty());
  CHECK(oContext.GetEditRevision() > uRev0);

  // Verify live edits are immediately visible through CAssetManager::Get.
  const assets::MaterialAsset* pLive = oAssets.Get(hMat);
  REQUIRE(pLive != nullptr);
  CHECK(pLive->m_sName == "Edited Gold");
  CHECK(pLive->m_fMetallicFactor == Catch::Approx(0.95f));
  CHECK(pLive->m_oAlbedoMap.m_sPath == "textures/gold_albedo.png");
  CHECK_FALSE(pLive->m_oAlbedoMap.HasBindlessIndex());

  // Save to disk and verify dirty flag clears.
  std::string sError;
  REQUIRE(oContext.SaveSelectedMaterial(&sError));
  CHECK(sError.empty());
  CHECK_FALSE(oContext.IsMaterialDirty(hMat));
  CHECK_FALSE(oContext.WasLastStatusError());

  // Reload in a brand-new AssetManager from disk and verify exact roundtrip equality.
  assets::CAssetManager oFreshAssets;
  SetupAssetManagerWithMatLoader(oFreshAssets, oTempDir.PathString());
  const scene::MaterialHandle hReloaded = oFreshAssets.Load<assets::MaterialAsset>("materials/live_test.mat");
  REQUIRE(hReloaded.IsValid());

  const assets::MaterialAsset* pDisk = oFreshAssets.Get(hReloaded);
  REQUIRE(pDisk != nullptr);
  CHECK(pDisk->m_uSchemaVersion == assets::kMaterialSchemaVersion);
  CHECK(pDisk->m_sName == "Edited Gold");
  CHECK(pDisk->m_v4AlbedoFactor.m_fX == Catch::Approx(1.0f));
  CHECK(pDisk->m_v4AlbedoFactor.m_fY == Catch::Approx(0.78f));
  CHECK(pDisk->m_v4AlbedoFactor.m_fZ == Catch::Approx(0.34f));
  CHECK(pDisk->m_v4AlbedoFactor.m_fW == Catch::Approx(0.85f));
  CHECK(pDisk->m_fMetallicFactor == Catch::Approx(0.95f));
  CHECK(pDisk->m_fRoughnessFactor == Catch::Approx(0.22f));
  CHECK(pDisk->m_fNormalScale == Catch::Approx(1.5f));
  CHECK(pDisk->m_v3EmissiveFactor.m_fX == Catch::Approx(0.2f));
  CHECK(pDisk->m_v3EmissiveFactor.m_fY == Catch::Approx(0.1f));
  CHECK(pDisk->m_v3EmissiveFactor.m_fZ == Catch::Approx(0.05f));
  CHECK(pDisk->m_eAlphaMode == assets::EMaterialAlphaMode::Mask);
  CHECK(pDisk->m_fAlphaCutoff == Catch::Approx(0.35f));
  CHECK(pDisk->m_bDoubleSided == true);
  CHECK(pDisk->m_oAlbedoMap.m_sPath == "textures/gold_albedo.png");
  CHECK(pDisk->m_oNormalMap.m_sPath == "textures/gold_normal.png");
  CHECK(pDisk->m_oRoughnessMap.m_sPath == "textures/gold_rough.png");
  CHECK_FALSE(pDisk->m_oMetallicMap.HasTexturePath());
  CHECK_FALSE(pDisk->m_oEmissiveMap.HasTexturePath());

  // Make an unsaved edit with out-of-range values to test clamping + ReloadMaterial revert.
  REQUIRE(oContext.SetMetallicFactor(hMat, 5.0f));
  REQUIRE(oContext.SetRoughnessFactor(hMat, -2.0f));
  REQUIRE(oContext.SetNormalScale(hMat, std::numeric_limits<float>::quiet_NaN()));
  CHECK(oAssets.Get(hMat)->m_fMetallicFactor == Catch::Approx(1.0f));
  CHECK(oAssets.Get(hMat)->m_fRoughnessFactor == Catch::Approx(0.0f));
  CHECK(oAssets.Get(hMat)->m_fNormalScale == Catch::Approx(0.0f));
  CHECK(oContext.IsMaterialDirty(hMat));

  // Reload in-place preserves the generational handle and restores disk values.
  REQUIRE(oContext.ReloadSelectedMaterial(&sError));
  CHECK(sError.empty());
  CHECK_FALSE(oContext.IsMaterialDirty(hMat));
  CHECK(oAssets.IsLoaded(hMat));
  CHECK(oAssets.Get(hMat)->m_fMetallicFactor == Catch::Approx(0.95f));
  CHECK(oAssets.Get(hMat)->m_fRoughnessFactor == Catch::Approx(0.22f));
  CHECK(oAssets.Get(hMat)->m_fNormalScale == Catch::Approx(1.5f));
}

TEST_CASE("CreateNewMaterial writes valid .mat to disk, updates catalog, and selects it",
          "[editor][material]")
{
  CScopedTempDir oTempDir("enginev4_mat_create");

  assets::CAssetManager oAssets;
  SetupAssetManagerWithMatLoader(oAssets, oTempDir.PathString());

  editor::CMaterialEditorContext oContext(&oAssets);
  CHECK(oContext.RefreshCatalog() == 0u);

  assets::MaterialAsset oNewMat{};
  oNewMat.m_sName = "Neon Cyan";
  oNewMat.m_v3EmissiveFactor = core::math::Vec3(0.0f, 1.0f, 1.0f);

  std::string sError;
  const scene::MaterialHandle hCreated =
      oContext.CreateNewMaterial("materials/neon_cyan", oNewMat, &sError);
  REQUIRE(hCreated.IsValid());
  CHECK(sError.empty());
  CHECK(oContext.GetSelectedMaterial() == hCreated);
  CHECK(oContext.GetCatalog().size() == 1u);
  CHECK(oContext.GetCatalog()[0].m_sVirtualPath == "materials/neon_cyan.mat");
  CHECK(std::filesystem::exists(oTempDir.Path() / "materials/neon_cyan.mat"));
}

TEST_CASE("CCubeOrbitDemo integrates live MaterialEditorPanel and Inspector .mat selector headless",
          "[editor][material][imgui][demo]")
{
  auto pDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(pDevice->Initialize(oWin));

  render::CCubeOrbitDemo oDemo;
  REQUIRE(oDemo.Initialize(*pDevice, render::Backend::Headless));
  CHECK(oDemo.UsesMaterialPipeline());

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oConfig{};
  oConfig.m_bEnableDocking = true;
  oConfig.m_bShowDemoWindow = false;
  oConfig.m_pIniFilename = "";
  REQUIRE(oImGuiPass.Initialize(*pDevice, oConfig));

  // If assets/materials/*.mat are present in the working directory, verify discovery & live edit.
  if (!oDemo.GetMaterialContext().GetCatalog().empty())
  {
    const scene::MaterialHandle hMat = oDemo.GetMaterialContext().GetSelectedMaterial();
    REQUIRE(hMat.IsValid());
    REQUIRE(oDemo.GetMaterialContext().SetRoughnessFactor(hMat, 0.42f));
    CHECK(oDemo.GetMaterialContext().IsMaterialDirty(hMat));
  }

  REQUIRE(pDevice->BeginFrame(render::Color{ 24, 28, 38, 255 }));
  REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f, &oImGuiPass));
  pDevice->EndFrame();
  CHECK(oDemo.GetDrawCount() == 1u);
  CHECK(oImGuiPass.GetRenderedFrameCount() == 1u);

  oImGuiPass.Shutdown(*pDevice);
  oDemo.Shutdown(*pDevice);
  pDevice->Shutdown();
}
