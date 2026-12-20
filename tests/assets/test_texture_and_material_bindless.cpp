#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/MaterialLoader.h"
#include "assets/TextureAsset.h"
#include "assets/TextureLoader.h"
#include "render/MaterialBindlessSystem.h"
#include "render/MaterialMeshDemo.h"
#include "render/RenderDevice.h"
#include "scene/SceneHandles.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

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

[[nodiscard]] bool WriteBinaryFile(const std::string& _sPath, const std::vector<uint8_t>& _vctBytes)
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
  oOut.write(reinterpret_cast<const char*>(_vctBytes.data()), static_cast<std::streamsize>(_vctBytes.size()));
  return oOut.good();
}

[[nodiscard]] bool WriteTextFile(const std::string& _sPath, std::string_view _sContent)
{
  std::vector<uint8_t> vctBytes(_sContent.begin(), _sContent.end());
  return WriteBinaryFile(_sPath, vctBytes);
}

// Generates a valid uncompressed 32-bit BGRA TGA image in memory (top-left origin).
[[nodiscard]] std::vector<uint8_t> BuildUncompressedTga(
    uint16_t _uWidth,
    uint16_t _uHeight,
    const std::vector<uint8_t>& _vctRgba)
{
  std::vector<uint8_t> vctOut(18u + static_cast<size_t>(_uWidth) * _uHeight * 4u, 0u);
  vctOut[2] = 2u; // Uncompressed true-color image
  vctOut[12] = static_cast<uint8_t>(_uWidth & 0xFFu);
  vctOut[13] = static_cast<uint8_t>((_uWidth >> 8u) & 0xFFu);
  vctOut[14] = static_cast<uint8_t>(_uHeight & 0xFFu);
  vctOut[15] = static_cast<uint8_t>((_uHeight >> 8u) & 0xFFu);
  vctOut[16] = 32u;   // 32 bits per pixel
  vctOut[17] = 0x28u; // Top-left origin + 8 alpha bits

  const size_t uPixels = static_cast<size_t>(_uWidth) * _uHeight;
  for (size_t uIdx = 0u; uIdx < uPixels; ++uIdx)
  {
    const size_t uSrc = uIdx * 4u;
    const size_t uDst = 18u + uSrc;
    vctOut[uDst + 0u] = _vctRgba[uSrc + 2u]; // B
    vctOut[uDst + 1u] = _vctRgba[uSrc + 1u]; // G
    vctOut[uDst + 2u] = _vctRgba[uSrc + 0u]; // R
    vctOut[uDst + 3u] = _vctRgba[uSrc + 3u]; // A
  }
  return vctOut;
}

[[nodiscard]] std::vector<uint8_t> BuildSolidRgbaBytes(
    uint32_t _uWidth,
    uint32_t _uHeight,
    uint8_t _uR,
    uint8_t _uG,
    uint8_t _uB,
    uint8_t _uA)
{
  std::vector<uint8_t> vctPixels(static_cast<size_t>(_uWidth) * _uHeight * 4u);
  for (size_t uIdx = 0u; uIdx < vctPixels.size(); uIdx += 4u)
  {
    vctPixels[uIdx + 0u] = _uR;
    vctPixels[uIdx + 1u] = _uG;
    vctPixels[uIdx + 2u] = _uB;
    vctPixels[uIdx + 3u] = _uA;
  }
  return vctPixels;
}

} // namespace

TEST_CASE("TextureAsset mipmap chain generation handles POT, NPOT, Linear, and sRGB", "[assets][texture][mipmaps]")
{
  STATIC_REQUIRE(std::is_same_v<assets::AssetHandle<assets::TextureAsset>, scene::TextureHandle>);

  REQUIRE(assets::TextureAsset::CalculateMipCount(0u, 8u) == 0u);
  REQUIRE(assets::TextureAsset::CalculateMipCount(1u, 1u) == 1u);
  REQUIRE(assets::TextureAsset::CalculateMipCount(8u, 4u) == 4u); // 8x4 -> 4x2 -> 2x1 -> 1x1
  REQUIRE(assets::TextureAsset::CalculateMipCount(5u, 3u) == 3u); // 5x3 -> 2x1 -> 1x1

  SECTION("POT 4x2 Linear box filter")
  {
    assets::TextureAsset oTex;
    oTex.m_uWidth = 4u;
    oTex.m_uHeight = 2u;
    oTex.m_eColorSpace = assets::ETextureColorSpace::Linear;

    assets::TextureMipLevel oMip0;
    oMip0.m_uWidth = 4u;
    oMip0.m_uHeight = 2u;
    oMip0.m_vctRgba = {
        // Row 0: (0,0,0,255), (200,0,0,255), (100,200,0,255), (100,200,0,255)
        0,   0, 0, 255,  200, 0, 0, 255,  100, 200, 0, 255,  100, 200, 0, 255,
        // Row 1: (0,0,0,255), (200,0,0,255), (100,200,0,255), (100,200,0,255)
        0,   0, 0, 255,  200, 0, 0, 255,  100, 200, 0, 255,  100, 200, 0, 255,
    };
    oTex.m_vctMipLevels.push_back(std::move(oMip0));

    REQUIRE(oTex.GenerateMipmaps());
    REQUIRE(oTex.IsValid());
    REQUIRE(oTex.MipCount() == 3u);

    // Mip 1: 2x1 -> pixel 0 = avg(0,200,0,200)=100; pixel 1 = (100,200,0,255)
    REQUIRE(oTex.m_vctMipLevels[1].m_uWidth == 2u);
    REQUIRE(oTex.m_vctMipLevels[1].m_uHeight == 1u);
    REQUIRE(oTex.m_vctMipLevels[1].m_vctRgba[0] == 100u);
    REQUIRE(oTex.m_vctMipLevels[1].m_vctRgba[1] == 0u);
    REQUIRE(oTex.m_vctMipLevels[1].m_vctRgba[4] == 100u);
    REQUIRE(oTex.m_vctMipLevels[1].m_vctRgba[5] == 200u);

    // Mip 2: 1x1 -> avg of (100,0,0,255) and (100,200,0,255) = (100,100,0,255)
    REQUIRE(oTex.m_vctMipLevels[2].m_uWidth == 1u);
    REQUIRE(oTex.m_vctMipLevels[2].m_uHeight == 1u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba[0] == 100u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba[1] == 100u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba[2] == 0u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba[3] == 255u);
  }

  SECTION("sRGB 2x2 checkerboard downsamples in linear light")
  {
    assets::TextureAsset oTex;
    oTex.m_uWidth = 2u;
    oTex.m_uHeight = 2u;
    oTex.m_eColorSpace = assets::ETextureColorSpace::Srgb;

    assets::TextureMipLevel oMip0;
    oMip0.m_uWidth = 2u;
    oMip0.m_uHeight = 2u;
    // Two black pixels, two white pixels -> linear average is 0.5 -> sRGB ~ 188 (not 128).
    oMip0.m_vctRgba = {
        0,   0,   0,   255,  255, 255, 255, 128,
        255, 255, 255, 128,  0,   0,   0,   255,
    };
    oTex.m_vctMipLevels.push_back(std::move(oMip0));

    REQUIRE(oTex.GenerateMipmaps());
    REQUIRE(oTex.MipCount() == 2u);
    const auto& rMip1 = oTex.m_vctMipLevels[1];
    REQUIRE(rMip1.m_uWidth == 1u);
    REQUIRE(rMip1.m_uHeight == 1u);
    REQUIRE(rMip1.m_vctRgba[0] >= 186u);
    REQUIRE(rMip1.m_vctRgba[0] <= 189u);
    // Alpha stays linear: avg(255, 128, 128, 255) = 191.5 -> 192
    REQUIRE(rMip1.m_vctRgba[3] == 192u);
  }

  SECTION("NPOT 5x3 generates valid chain to 1x1")
  {
    assets::TextureAsset oTex;
    oTex.m_uWidth = 5u;
    oTex.m_uHeight = 3u;
    oTex.m_eColorSpace = assets::ETextureColorSpace::Linear;

    assets::TextureMipLevel oMip0;
    oMip0.m_uWidth = 5u;
    oMip0.m_uHeight = 3u;
    oMip0.m_vctRgba = BuildSolidRgbaBytes(5u, 3u, 64u, 128u, 192u, 255u);
    oTex.m_vctMipLevels.push_back(std::move(oMip0));

    REQUIRE(oTex.GenerateMipmaps());
    REQUIRE(oTex.IsValid());
    REQUIRE(oTex.MipCount() == 3u);
    REQUIRE(oTex.m_vctMipLevels[1].m_uWidth == 2u);
    REQUIRE(oTex.m_vctMipLevels[1].m_uHeight == 1u);
    REQUIRE(oTex.m_vctMipLevels[2].m_uWidth == 1u);
    REQUIRE(oTex.m_vctMipLevels[2].m_uHeight == 1u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba[0] == 64u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba[1] == 128u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba[2] == 192u);
  }
}

TEST_CASE("CTextureLoader decodes images via stb_image and integrates with CAssetManager", "[assets][texture]")
{
  CTempDirGuard oTempDir("enginev4_test_texture_loader");
  const std::string sTgaPath = oTempDir.FilePath("textures/albedo_4x4.tga");
  const std::vector<uint8_t> vctRgba = BuildSolidRgbaBytes(4u, 4u, 220u, 110u, 55u, 255u);
  const std::vector<uint8_t> vctTga = BuildUncompressedTga(4u, 4u, vctRgba);
  REQUIRE(WriteBinaryFile(sTgaPath, vctTga));

  // Direct load from memory & disk with mipmaps.
  assets::TextureAsset oTex;
  std::string sError;
  REQUIRE(assets::CTextureLoader::LoadFromMemory(
      vctTga.data(), vctTga.size(), oTex, assets::ETextureColorSpace::Srgb, true, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oTex.IsValid());
  REQUIRE(oTex.m_uWidth == 4u);
  REQUIRE(oTex.m_uHeight == 4u);
  REQUIRE(oTex.MipCount() == 3u); // 4x4, 2x2, 1x1
  REQUIRE(oTex.m_vctMipLevels[0].m_vctRgba[0] == 220u);
  REQUIRE(oTex.m_vctMipLevels[0].m_vctRgba[1] == 110u);
  REQUIRE(oTex.m_vctMipLevels[0].m_vctRgba[2] == 55u);
  REQUIRE(oTex.m_vctMipLevels[0].m_vctRgba[3] == 255u);

  // Invalid buffer / missing file fail cleanly without exceptions.
  const uint8_t auGarbage[8] = {1, 2, 3, 4, 5, 6, 7, 8};
  REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(
      auGarbage, sizeof(auGarbage), oTex, assets::ETextureColorSpace::Srgb, true, &sError));
  REQUIRE_FALSE(sError.empty());
  REQUIRE(oTex.IsEmpty());

  REQUIRE_FALSE(assets::CTextureLoader::LoadFromFile(
      oTempDir.FilePath("textures/missing.png"), oTex, assets::ETextureColorSpace::Srgb, true, &sError));
  REQUIRE_FALSE(sError.empty());

  // Integration with CAssetManager.
  assets::CAssetManager oManager;
  oManager.SetAssetRoot(oTempDir.Path().string());
  REQUIRE(assets::CTextureLoader::RegisterDefaultExtensions(oManager));

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const scene::TextureHandle hTex = oManager.Load<assets::TextureAsset>("textures/albedo_4x4.tga", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hTex.IsValid());

  const assets::TextureAsset* pLoaded = oManager.Get(hTex);
  REQUIRE(pLoaded != nullptr);
  REQUIRE(pLoaded->m_uWidth == 4u);
  REQUIRE(pLoaded->MipCount() == 3u);

  // Cache hit returns identical handle.
  const scene::TextureHandle hCached = oManager.Load<assets::TextureAsset>("./Textures\\Albedo_4x4.TGA", &eStatus);
  REQUIRE(hCached == hTex);
  REQUIRE(oManager.LoadedCount<assets::TextureAsset>() == 1u);

  REQUIRE(oManager.Unload(hTex));
  REQUIRE(oManager.Get(hTex) == nullptr);
}

TEST_CASE("CMaterialBindlessSystem uploads mipmapped textures and resolves MaterialAsset slots with fallbacks",
          "[render][bindless][material]")
{
  CTempDirGuard oTempDir("enginev4_test_material_bindless");
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/albedo.tga"),
      BuildUncompressedTga(8u, 8u, BuildSolidRgbaBytes(8u, 8u, 200u, 80u, 40u, 255u))));
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/normal.tga"),
      BuildUncompressedTga(4u, 4u, BuildSolidRgbaBytes(4u, 4u, 128u, 128u, 255u, 255u))));

  auto pDevice = render::CreateHeadlessDevice();
  REQUIRE(pDevice->Initialize(render::WindowDesc{}));

  render::CMaterialBindlessSystem oSystem;
  REQUIRE(oSystem.Initialize(*pDevice));
  REQUIRE(oSystem.GetDefaultWhiteTexture());
  REQUIRE(oSystem.GetDefaultNormalTexture());
  REQUIRE(oSystem.GetDefaultWhiteTexture().bindlessIndex != render::kInvalidBindlessIndex);
  REQUIRE(oSystem.GetDefaultNormalTexture().bindlessIndex != render::kInvalidBindlessIndex);
  REQUIRE(oSystem.GetDefaultWhiteTexture().bindlessIndex != oSystem.GetDefaultNormalTexture().bindlessIndex);

  assets::CAssetManager oManager;
  oManager.SetAssetRoot(oTempDir.Path().string());

  assets::MaterialAsset oMat;
  REQUIRE(assets::CMaterialLoader::LoadFromJsonString(R"json(
  {
    "version": 1,
    "name": "CopperPanel",
    "textures": {
      "albedo": "textures/albedo.tga",
      "normal": "textures/normal.tga"
    },
    "albedoFactor": [1.0, 0.75, 0.5, 1.0],
    "metallicFactor": 0.85,
    "roughnessFactor": 0.35,
    "normalScale": 1.2,
    "emissiveFactor": [0.1, 0.2, 0.3],
    "alphaMode": "Mask",
    "alphaCutoff": 0.4,
    "doubleSided": true
  }
  )json",
                                                      oMat));

  render::SGpuMaterialData oGpuData{};
  std::string sError;
  REQUIRE(oSystem.ResolveMaterial(*pDevice, oManager, oMat, oGpuData, &sError));
  REQUIRE(sError.empty());

  const uint32_t uWhiteIdx = oSystem.GetDefaultWhiteTexture().bindlessIndex;
  const uint32_t uNormalIdx = oSystem.GetDefaultNormalTexture().bindlessIndex;

  // Populated slots got distinct uploaded Bindless indices (not fallbacks).
  REQUIRE(oMat.m_oAlbedoMap.HasBindlessIndex());
  REQUIRE(oMat.m_oNormalMap.HasBindlessIndex());
  REQUIRE(oMat.m_oAlbedoMap.m_uBindlessIndex != uWhiteIdx);
  REQUIRE(oMat.m_oNormalMap.m_uBindlessIndex != uNormalIdx);
  REQUIRE(oMat.m_oAlbedoMap.m_uBindlessIndex != oMat.m_oNormalMap.m_uBindlessIndex);

  // Omitted slots received 1x1 white fallback.
  REQUIRE(oMat.m_oMetallicMap.m_uBindlessIndex == uWhiteIdx);
  REQUIRE(oMat.m_oRoughnessMap.m_uBindlessIndex == uWhiteIdx);
  REQUIRE(oMat.m_oEmissiveMap.m_uBindlessIndex == uWhiteIdx);

  // GPU payload matches resolved material.
  REQUIRE(oGpuData.m_uAlbedoTexIndex == oMat.m_oAlbedoMap.m_uBindlessIndex);
  REQUIRE(oGpuData.m_uNormalTexIndex == oMat.m_oNormalMap.m_uBindlessIndex);
  REQUIRE(oGpuData.m_uMetallicTexIndex == uWhiteIdx);
  REQUIRE(oGpuData.m_uRoughnessTexIndex == uWhiteIdx);
  REQUIRE(oGpuData.m_uEmissiveTexIndex == uWhiteIdx);
  REQUIRE(oGpuData.m_fMetallicFactor == Catch::Approx(0.85f));
  REQUIRE(oGpuData.m_fRoughnessFactor == Catch::Approx(0.35f));
  REQUIRE(oGpuData.m_fNormalScale == Catch::Approx(1.2f));
  REQUIRE(oGpuData.m_fAlphaCutoff == Catch::Approx(0.4f));
  REQUIRE((oGpuData.m_uFlags & render::kGpuMaterialAlphaModeMask) == 1u);
  REQUIRE((oGpuData.m_uFlags & render::kGpuMaterialDoubleSidedBit) != 0u);
  REQUIRE(oSystem.GetUploadedTextureCount() == 2u);

  // Resolving a second material referencing the same albedo texture reuses the cached GPU upload.
  assets::MaterialAsset oMat2;
  oMat2.m_oAlbedoMap.SetPath("textures/albedo.tga");
  render::SGpuMaterialData oGpuData2{};
  REQUIRE(oSystem.ResolveMaterial(*pDevice, oManager, oMat2, oGpuData2, &sError));
  REQUIRE(oMat2.m_oAlbedoMap.m_uBindlessIndex == oMat.m_oAlbedoMap.m_uBindlessIndex);
  REQUIRE(oMat2.m_oNormalMap.m_uBindlessIndex == uNormalIdx);
  REQUIRE(oSystem.GetUploadedTextureCount() == 2u);

  oSystem.Shutdown(*pDevice);
  pDevice->Shutdown();
}

TEST_CASE("CMaterialMeshDemo renders .obj and .fbx meshes with custom .mat through RenderGraph",
          "[render][bindless][material][mesh][f1-05]")
{
  CTempDirGuard oTempDir("enginev4_test_material_mesh_demo");

  // Write textures (albedo, roughness, normal).
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/brick_albedo.tga"),
      BuildUncompressedTga(8u, 8u, BuildSolidRgbaBytes(8u, 8u, 180u, 70u, 50u, 255u))));
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/brick_roughness.tga"),
      BuildUncompressedTga(4u, 4u, BuildSolidRgbaBytes(4u, 4u, 200u, 200u, 200u, 255u))));
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/brick_normal.tga"),
      BuildUncompressedTga(4u, 4u, BuildSolidRgbaBytes(4u, 4u, 128u, 128u, 255u, 255u))));

  // Write custom .mat file.
  REQUIRE(WriteTextFile(oTempDir.FilePath("materials/brick.mat"), R"json(
  {
    "version": 1,
    "name": "BrickWall",
    "textures": {
      "albedo": "textures/brick_albedo.tga",
      "roughness": "textures/brick_roughness.tga",
      "normal": "textures/brick_normal.tga"
    },
    "albedoFactor": [1.0, 0.95, 0.9, 1.0],
    "metallicFactor": 0.05,
    "roughnessFactor": 0.8,
    "normalScale": 1.0,
    "emissiveFactor": [0.0, 0.0, 0.0],
    "alphaMode": "Opaque",
    "doubleSided": false
  }
  )json"));

  // Write .obj quad mesh (2 triangles, 6 indices).
  REQUIRE(WriteTextFile(oTempDir.FilePath("meshes/panel.obj"),
                        "v -1.0 -1.0 0.0\n"
                        "v  1.0 -1.0 0.0\n"
                        "v  1.0  1.0 0.0\n"
                        "v -1.0  1.0 0.0\n"
                        "vt 0.0 0.0\n"
                        "vt 1.0 0.0\n"
                        "vt 1.0 1.0\n"
                        "vt 0.0 1.0\n"
                        "vn 0.0 0.0 1.0\n"
                        "f 1/1/1 2/2/1 3/3/1\n"
                        "f 1/1/1 3/3/1 4/4/1\n"));

  // Write ASCII .fbx triangle mesh (1 triangle, 3 indices).
  REQUIRE(WriteTextFile(
      oTempDir.FilePath("meshes/tri.fbx"),
      "; FBX 7.4.0 project file\n"
      "FBXHeaderExtension:  {\n"
      "  FBXHeaderVersion: 1003\n"
      "  FBXVersion: 7400\n"
      "}\n"
      "GlobalSettings:  {\n"
      "  Version: 1000\n"
      "  Properties70:  {\n"
      "    P: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"FrontAxis\", \"int\", \"Integer\", \"\",2\n"
      "    P: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
      "    P: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UnitScaleFactor\", \"double\", \"Number\", \"\",100.0\n"
      "  }\n"
      "}\n"
      "Objects:  {\n"
      "  Geometry: 1000, \"Geometry::Tri\", \"Mesh\" {\n"
      "    Vertices: *9 {\n"
      "      a: -1,0,0, 1,0,0, 0,2,0\n"
      "    }\n"
      "    PolygonVertexIndex: *3 {\n"
      "      a: 0,1,-3\n"
      "    }\n"
      "    GeometryVersion: 124\n"
      "  }\n"
      "  Model: 2000, \"Model::TriNode\", \"Mesh\" {\n"
      "    Version: 232\n"
      "  }\n"
      "}\n"
      "Connections:  {\n"
      "  C: \"OO\",1000,2000\n"
      "  C: \"OO\",2000,0\n"
      "}\n"));

  auto pDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(pDevice->Initialize(oWin));

  SECTION("OBJ mesh rendered with custom .mat")
  {
    render::CMaterialMeshDemo oDemo;
    std::string sError;
    REQUIRE(oDemo.Initialize(*pDevice, render::Backend::Headless, oTempDir.Path().string(), "meshes/panel.obj",
                             "materials/brick.mat", &sError));
    REQUIRE(sError.empty());
    REQUIRE(oDemo.IsInitialized());
    REQUIRE(oDemo.GetMeshVertexCount() >= 4u);
    REQUIRE(oDemo.GetMeshIndexCount() == 6u);
    REQUIRE(oDemo.GetResolvedMaterial().m_sName == "BrickWall");
    REQUIRE(oDemo.GetMaterialSystem().GetUploadedTextureCount() == 3u);
    REQUIRE(oDemo.GetGpuMaterialData().m_uAlbedoTexIndex != render::kInvalidBindlessIndex);
    REQUIRE(oDemo.GetGpuMaterialData().m_uRoughnessTexIndex != render::kInvalidBindlessIndex);
    REQUIRE(oDemo.GetGpuMaterialData().m_uNormalTexIndex != render::kInvalidBindlessIndex);

    for (int iFrame = 0; iFrame < 3; ++iFrame)
    {
      REQUIRE(pDevice->BeginFrame(render::Color{20, 24, 32, 255}));
      REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f));
      pDevice->EndFrame();
    }

    REQUIRE(oDemo.GetDrawCount() == 3u);
    REQUIRE(oDemo.GetRenderGraph().IsCompiled());
    REQUIRE(std::string(oDemo.GetRenderGraph().GetPassName(0)) == "MaterialMeshPass");
    oDemo.Shutdown(*pDevice);
  }

  SECTION("FBX mesh rendered with custom .mat")
  {
    render::CMaterialMeshDemo oDemo;
    std::string sError;
    REQUIRE(oDemo.Initialize(*pDevice, render::Backend::Headless, oTempDir.Path().string(), "meshes/tri.fbx",
                             "materials/brick.mat", &sError));
    REQUIRE(sError.empty());
    REQUIRE(oDemo.IsInitialized());
    REQUIRE(oDemo.GetMeshVertexCount() == 3u);
    REQUIRE(oDemo.GetMeshIndexCount() == 3u);
    REQUIRE(oDemo.GetMaterialSystem().GetUploadedTextureCount() == 3u);

    REQUIRE(pDevice->BeginFrame(render::Color{20, 24, 32, 255}));
    REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f));
    pDevice->EndFrame();

    REQUIRE(oDemo.GetDrawCount() == 1u);
    oDemo.Shutdown(*pDevice);
  }

  pDevice->Shutdown();
}
