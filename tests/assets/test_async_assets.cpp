#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/FbxMeshImporter.h"
#include "assets/GltfMeshImporter.h"
#include "assets/MeshAsset.h"
#include "assets/ObjMeshImporter.h"
#include "assets/TextureAsset.h"
#include "assets/TextureLoader.h"
#include "core/jobs/JobSystem.h"
#include "render/MaterialBindlessSystem.h"
#include "render/RenderDevice.h"
#include "scene/SceneHandles.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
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

template <typename T>
void AppendBytes(std::vector<uint8_t>& _rOut, const T& _rValue)
{
  const size_t uOffset = _rOut.size();
  _rOut.resize(uOffset + sizeof(T));
  std::memcpy(_rOut.data() + uOffset, &_rValue, sizeof(T));
}

template <typename T>
void AppendArrayBytes(std::vector<uint8_t>& _rOut, const std::vector<T>& _vctValues)
{
  if (_vctValues.empty())
  {
    return;
  }
  const size_t uOffset = _rOut.size();
  const size_t uBytes = _vctValues.size() * sizeof(T);
  _rOut.resize(uOffset + uBytes);
  std::memcpy(_rOut.data() + uOffset, _vctValues.data(), uBytes);
}

[[nodiscard]] std::vector<uint8_t> BuildGlbBytes(
    std::string_view _sJson,
    const std::vector<uint8_t>& _vctBin)
{
  std::vector<uint8_t> vctJsonChunk(_sJson.begin(), _sJson.end());
  while ((vctJsonChunk.size() % 4u) != 0u)
  {
    vctJsonChunk.push_back(static_cast<uint8_t>(' '));
  }

  std::vector<uint8_t> vctBinChunk = _vctBin;
  while ((vctBinChunk.size() % 4u) != 0u)
  {
    vctBinChunk.push_back(0u);
  }

  const uint32_t uMagic = 0x46546C67u; // "glTF"
  const uint32_t uVersion = 2u;
  const uint32_t uJsonChunkLength = static_cast<uint32_t>(vctJsonChunk.size());
  const uint32_t uJsonChunkType = 0x4E4F534Au; // "JSON"
  const uint32_t uBinChunkLength = static_cast<uint32_t>(vctBinChunk.size());
  const uint32_t uBinChunkType = 0x004E4942u; // "BIN\0"

  const uint32_t uTotalLength =
      12u + 8u + uJsonChunkLength + (vctBinChunk.empty() ? 0u : (8u + uBinChunkLength));

  std::vector<uint8_t> vctGlb;
  vctGlb.reserve(uTotalLength);

  AppendBytes(vctGlb, uMagic);
  AppendBytes(vctGlb, uVersion);
  AppendBytes(vctGlb, uTotalLength);

  AppendBytes(vctGlb, uJsonChunkLength);
  AppendBytes(vctGlb, uJsonChunkType);
  vctGlb.insert(vctGlb.end(), vctJsonChunk.begin(), vctJsonChunk.end());

  if (!vctBinChunk.empty())
  {
    AppendBytes(vctGlb, uBinChunkLength);
    AppendBytes(vctGlb, uBinChunkType);
    vctGlb.insert(vctGlb.end(), vctBinChunk.begin(), vctBinChunk.end());
  }

  return vctGlb;
}

[[nodiscard]] std::vector<uint8_t> BuildSolidRgbaBytes(
    uint32_t _uWidth,
    uint32_t _uHeight,
    uint8_t _uR,
    uint8_t _uG,
    uint8_t _uB,
    uint8_t _uA)
{
  std::vector<uint8_t> vctBytes(static_cast<size_t>(_uWidth) * _uHeight * 4u);
  for (size_t uIdx = 0u; uIdx < vctBytes.size(); uIdx += 4u)
  {
    vctBytes[uIdx + 0u] = _uR;
    vctBytes[uIdx + 1u] = _uG;
    vctBytes[uIdx + 2u] = _uB;
    vctBytes[uIdx + 3u] = _uA;
  }
  return vctBytes;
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
  vctOut[16] = 32u; // 32-bit BGRA
  vctOut[17] = 0x28u; // Top-left origin, 8 alpha bits

  for (size_t uPixel = 0u; uPixel < static_cast<size_t>(_uWidth) * _uHeight; ++uPixel)
  {
    const size_t uSrc = uPixel * 4u;
    const size_t uDst = 18u + uPixel * 4u;
    vctOut[uDst + 0u] = _vctRgba[uSrc + 2u];
    vctOut[uDst + 1u] = _vctRgba[uSrc + 1u];
    vctOut[uDst + 2u] = _vctRgba[uSrc + 0u];
    vctOut[uDst + 3u] = _vctRgba[uSrc + 3u];
  }
  return vctOut;
}

struct ControlledAsset
{
  std::string m_sName;
  uint32_t m_uValue = 0u;
  bool m_bUploaded = false;
  bool m_bUnloaded = false;
};

struct ControlledLoaderState
{
  std::atomic<bool> m_bReleaseGate{false};
  std::atomic<bool> m_bFailDecode{false};
  std::atomic<bool> m_bFailFinalize{false};
  std::atomic<uint32_t> m_uDecodeCalls{0u};
  std::atomic<uint32_t> m_uFinalizeCalls{0u};
  std::atomic<uint32_t> m_uUnloadCalls{0u};
  std::thread::id m_oMainThreadId{};
  std::atomic<bool> m_bAllFinalizesOnMainThread{true};
};

class CControlledLoader final : public assets::IAssetLoader<ControlledAsset>
{
public:
  explicit CControlledLoader(ControlledLoaderState* _pState) noexcept
    : m_pState(_pState)
  {
  }

  bool Load(const assets::AssetLoadContext& _rContext, ControlledAsset& _rOutAsset) override
  {
    m_pState->m_uDecodeCalls.fetch_add(1u, std::memory_order_relaxed);
    while (!m_pState->m_bReleaseGate.load(std::memory_order_acquire))
    {
      std::this_thread::yield();
    }

    if (m_pState->m_bFailDecode.load(std::memory_order_acquire))
    {
      return false;
    }

    _rOutAsset.m_sName = std::string(_rContext.m_sVirtualPath);
    _rOutAsset.m_uValue = 42u;
    _rOutAsset.m_bUploaded = false;
    _rOutAsset.m_bUnloaded = false;
    return true;
  }

  bool FinalizeUpload(const assets::AssetLoadContext& _rContext, ControlledAsset& _rAsset) override
  {
    (void)_rContext;
    m_pState->m_uFinalizeCalls.fetch_add(1u, std::memory_order_relaxed);
    if (std::this_thread::get_id() != m_pState->m_oMainThreadId)
    {
      m_pState->m_bAllFinalizesOnMainThread.store(false, std::memory_order_relaxed);
    }
    if (m_pState->m_bFailFinalize.load(std::memory_order_acquire))
    {
      return false;
    }
    _rAsset.m_bUploaded = true;
    return true;
  }

  void Unload(ControlledAsset& _rAsset) noexcept override
  {
    _rAsset.m_bUnloaded = true;
    m_pState->m_uUnloadCalls.fetch_add(1u, std::memory_order_relaxed);
  }

private:
  ControlledLoaderState* m_pState = nullptr;
};

struct TextureUploadContext
{
  render::IRenderDevice* m_pDevice = nullptr;
  render::CMaterialBindlessSystem* m_pBindless = nullptr;
  std::thread::id m_oMainThreadId{};
  std::atomic<uint32_t> m_uUploadCalls{0u};
  std::atomic<bool> m_bAllOnMainThread{true};
};

bool UploadTextureOnMainThread(
    const assets::AssetLoadContext& _rContext,
    assets::TextureAsset& _rTexture,
    void* _pUserData)
{
  auto* pCtx = static_cast<TextureUploadContext*>(_pUserData);
  if (pCtx == nullptr || pCtx->m_pDevice == nullptr || pCtx->m_pBindless == nullptr)
  {
    return false;
  }

  pCtx->m_uUploadCalls.fetch_add(1u, std::memory_order_relaxed);
  if (std::this_thread::get_id() != pCtx->m_oMainThreadId)
  {
    pCtx->m_bAllOnMainThread.store(false, std::memory_order_relaxed);
  }

  const render::Texture oGpuTex =
      pCtx->m_pBindless->UploadTexture(*pCtx->m_pDevice, _rTexture, _rContext.m_uAssetId);
  return static_cast<bool>(oGpuTex) && _rTexture.HasBindlessIndex();
}

} // namespace

TEST_CASE("CAssetManager::LoadAsync returns Loading handle immediately without blocking main thread",
          "[assets][async][f5-00c]")
{
  core::jobs::CJobSystem oJobSystem;
  REQUIRE(oJobSystem.Init(2u));

  ControlledLoaderState oState;
  oState.m_oMainThreadId = std::this_thread::get_id();

  assets::CAssetManager oManager;
  oManager.SetJobSystem(&oJobSystem);
  REQUIRE(oManager.RegisterLoader<ControlledAsset>(".ctrl", std::make_unique<CControlledLoader>(&oState)));

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const auto hFirst = oManager.LoadAsync<ControlledAsset>("items/first.ctrl", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hFirst.IsValid());

  // Main thread must not block on the gate; handle is immediately in Loading state.
  CHECK(oManager.GetAssetState(hFirst) == assets::EAssetState::Loading);
  CHECK(oManager.IsLoading(hFirst));
  CHECK_FALSE(oManager.IsLoaded(hFirst));
  CHECK_FALSE(oManager.IsFailed(hFirst));
  CHECK(oManager.Get(hFirst) == nullptr);
  CHECK(oManager.LoadedCount<ControlledAsset>() == 0u);
  CHECK_FALSE(oManager.IsLoaded(oManager.GetAssetId(hFirst)));

  // Deduplication while Loading returns the exact same handle without dispatching a second job.
  const auto hDup = oManager.LoadAsync<ControlledAsset>("items/first.ctrl", &eStatus);
  CHECK(eStatus == assets::EAssetLoadStatus::Success);
  CHECK(hDup == hFirst);
  CHECK(oManager.FindHandle<ControlledAsset>("items/first.ctrl") == hFirst);

  const auto hSecond = oManager.LoadAsync<ControlledAsset>("items/second.ctrl", &eStatus);
  REQUIRE(hSecond.IsValid());
  CHECK(hSecond != hFirst);
  CHECK(oManager.IsLoading(hSecond));

  // Release worker gate and wait for background decodes to enqueue.
  oState.m_bReleaseGate.store(true, std::memory_order_release);
  oManager.WaitForAsyncLoads();

  CHECK(oState.m_uDecodeCalls.load(std::memory_order_relaxed) == 2u);
  CHECK(oManager.PendingUploadCount() == 2u);
  CHECK(oManager.IsLoading(hFirst));
  CHECK(oManager.IsLoading(hSecond));

  // Flush only 1 upload (frame-budgeted) on main thread.
  CHECK(oManager.FlushPendingUploads(1u) == 1u);
  CHECK(oManager.PendingUploadCount() == 1u);
  CHECK(oManager.LoadedCount<ControlledAsset>() == 1u);

  // Flush remaining upload.
  CHECK(oManager.FlushPendingUploads() == 1u);
  CHECK(oManager.PendingUploadCount() == 0u);
  CHECK(oManager.PendingAsyncCount() == 0u);
  CHECK(oState.m_bAllFinalizesOnMainThread.load(std::memory_order_relaxed));
  CHECK(oState.m_uFinalizeCalls.load(std::memory_order_relaxed) == 2u);

  REQUIRE(oManager.IsLoaded(hFirst));
  REQUIRE(oManager.IsLoaded(hSecond));
  CHECK(oManager.LoadedCount<ControlledAsset>() == 2u);

  const ControlledAsset* pFirst = oManager.Get(hFirst);
  const ControlledAsset* pSecond = oManager.Get(hSecond);
  REQUIRE(pFirst != nullptr);
  REQUIRE(pSecond != nullptr);
  CHECK(pFirst->m_bUploaded);
  CHECK(pSecond->m_bUploaded);
  CHECK(pFirst->m_uValue == 42u);

  oManager.UnloadAll();
  oJobSystem.Shutdown();
}

TEST_CASE("CAssetManager::LoadAsync decodes .glb/.fbx/.obj meshes and stb_image textures with mipmaps in parallel and uploads Bindless on main thread",
          "[assets][async][render][bindless][f5-00c]")
{
  CTempDirGuard oTempDir("enginev4_test_async_assets_parallel");

  // 1. Write multiple .obj meshes.
  constexpr std::string_view kObjTemplate =
      "v 0 0 0\n"
      "v 1 0 0\n"
      "v 0 1 0\n"
      "vt 0 0\n"
      "vt 1 0\n"
      "vt 0 1\n"
      "f 1/1 2/2 3/3\n";
  REQUIRE(WriteTextFile(oTempDir.FilePath("meshes/tri_a.obj"), kObjTemplate));
  REQUIRE(WriteTextFile(oTempDir.FilePath("meshes/tri_b.obj"), kObjTemplate));

  // 2. Write minimal valid .glb mesh.
  std::vector<uint8_t> vctBin;
  const std::vector<float> vctPos = {
      0.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 2.0f,
      2.0f, 0.0f, 0.0f};
  AppendArrayBytes(vctBin, vctPos);
  const std::string sGlbJson =
      "{"
      "\"asset\":{\"version\":\"2.0\"},"
      "\"scene\":0,"
      "\"scenes\":[{\"nodes\":[0]}],"
      "\"nodes\":[{\"mesh\":0}],"
      "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
      "\"buffers\":[{\"byteLength\":" +
      std::to_string(vctBin.size()) +
      "}],"
      "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" +
      std::to_string(vctBin.size()) +
      "}],"
      "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[2,0,2]}]"
      "}";
  REQUIRE(WriteBinaryFile(oTempDir.FilePath("meshes/quad.glb"), BuildGlbBytes(sGlbJson, vctBin)));

  // 3. Write minimal valid ASCII .fbx mesh.
  constexpr std::string_view kFbx =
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
      "      a: 0,0,0, 3,0,0, 0,4,0\n"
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
      "}\n";
  REQUIRE(WriteTextFile(oTempDir.FilePath("meshes/tri.fbx"), kFbx));

  // 4. Write multiple textures (with mipmap-eligible dimensions: 16x16, 8x8, 4x4).
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/albedo.tga"),
      BuildUncompressedTga(16u, 16u, BuildSolidRgbaBytes(16u, 16u, 220u, 120u, 60u, 255u))));
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/normal.tga"),
      BuildUncompressedTga(8u, 8u, BuildSolidRgbaBytes(8u, 8u, 128u, 128u, 255u, 255u))));
  REQUIRE(WriteBinaryFile(
      oTempDir.FilePath("textures/roughness.tga"),
      BuildUncompressedTga(4u, 4u, BuildSolidRgbaBytes(4u, 4u, 180u, 180u, 180u, 255u))));

  // Setup headless render device & bindless system.
  auto pDevice = render::CreateHeadlessDevice();
  REQUIRE(pDevice->Initialize(render::WindowDesc{}));
  render::CMaterialBindlessSystem oBindless;
  REQUIRE(oBindless.Initialize(*pDevice));

  TextureUploadContext oUploadCtx{};
  oUploadCtx.m_pDevice = pDevice.get();
  oUploadCtx.m_pBindless = &oBindless;
  oUploadCtx.m_oMainThreadId = std::this_thread::get_id();

  core::jobs::CJobSystem oJobSystem;
  REQUIRE(oJobSystem.Init(4u));

  assets::CAssetManager oManager;
  oManager.SetAssetRoot(oTempDir.Path().string());
  oManager.SetJobSystem(&oJobSystem);

  REQUIRE(oManager.RegisterLoader<assets::MeshAsset>(
      assets::kExtObj,
      std::make_unique<assets::CObjMeshImporter>()));
  REQUIRE(oManager.RegisterLoader<assets::MeshAsset>(
      {assets::kExtGltf, assets::kExtGlb},
      std::make_unique<assets::CGltfMeshImporter>()));
  REQUIRE(oManager.RegisterLoader<assets::MeshAsset>(
      assets::kExtFbx,
      std::make_unique<assets::CFbxMeshImporter>()));
  REQUIRE(assets::CTextureLoader::RegisterDefaultExtensions(oManager, assets::ETextureColorSpace::Srgb, true));

  oManager.SetUploadCallback<assets::TextureAsset>(&UploadTextureOnMainThread, &oUploadCtx);

  // Dispatch 7 parallel async loads (4 meshes + 3 textures).
  const scene::MeshHandle hObjA = oManager.LoadAsync<assets::MeshAsset>("meshes/tri_a.obj");
  const scene::MeshHandle hObjB = oManager.LoadAsync<assets::MeshAsset>("meshes/tri_b.obj");
  const scene::MeshHandle hGlb = oManager.LoadAsync<assets::MeshAsset>("meshes/quad.glb");
  const scene::MeshHandle hFbx = oManager.LoadAsync<assets::MeshAsset>("meshes/tri.fbx");

  const scene::TextureHandle hTexAlbedo = oManager.LoadAsync<assets::TextureAsset>("textures/albedo.tga");
  const scene::TextureHandle hTexNormal = oManager.LoadAsync<assets::TextureAsset>("textures/normal.tga");
  const scene::TextureHandle hTexRough = oManager.LoadAsync<assets::TextureAsset>("textures/roughness.tga");

  REQUIRE(hObjA.IsValid());
  REQUIRE(hObjB.IsValid());
  REQUIRE(hGlb.IsValid());
  REQUIRE(hFbx.IsValid());
  REQUIRE(hTexAlbedo.IsValid());
  REQUIRE(hTexNormal.IsValid());
  REQUIRE(hTexRough.IsValid());

  oManager.WaitForAsyncLoads();
  CHECK(oManager.PendingUploadCount() == 7u);

  // Flush all pending uploads on the main thread.
  const uint32_t uFlushed = oManager.FlushPendingUploads();
  CHECK(uFlushed == 7u);
  CHECK(oManager.PendingAsyncCount() == 0u);
  CHECK(oUploadCtx.m_uUploadCalls.load(std::memory_order_relaxed) == 3u);
  CHECK(oUploadCtx.m_bAllOnMainThread.load(std::memory_order_relaxed));

  // Verify all meshes loaded cleanly.
  CHECK(oManager.LoadedCount<assets::MeshAsset>() == 4u);
  const assets::MeshAsset* pObjA = oManager.Get(hObjA);
  const assets::MeshAsset* pObjB = oManager.Get(hObjB);
  const assets::MeshAsset* pGlb = oManager.Get(hGlb);
  const assets::MeshAsset* pFbx = oManager.Get(hFbx);
  REQUIRE(pObjA != nullptr);
  REQUIRE(pObjB != nullptr);
  REQUIRE(pGlb != nullptr);
  REQUIRE(pFbx != nullptr);
  CHECK(pObjA->VertexCount() == 3u);
  CHECK(pObjB->VertexCount() == 3u);
  CHECK(pGlb->VertexCount() == 3u);
  CHECK(pFbx->VertexCount() == 3u);
  CHECK(pGlb->SubmeshCount() == 1u);
  CHECK(pFbx->SubmeshCount() == 1u);

  // Verify all textures decoded with full CPU mipmap chains and uploaded to Bindless.
  CHECK(oManager.LoadedCount<assets::TextureAsset>() == 3u);
  const assets::TextureAsset* pAlbedo = oManager.Get(hTexAlbedo);
  const assets::TextureAsset* pNormal = oManager.Get(hTexNormal);
  const assets::TextureAsset* pRough = oManager.Get(hTexRough);
  REQUIRE(pAlbedo != nullptr);
  REQUIRE(pNormal != nullptr);
  REQUIRE(pRough != nullptr);
  CHECK(pAlbedo->m_uWidth == 16u);
  CHECK(pAlbedo->MipCount() == 5u);
  CHECK(pNormal->m_uWidth == 8u);
  CHECK(pNormal->MipCount() == 4u);
  CHECK(pRough->m_uWidth == 4u);
  CHECK(pRough->MipCount() == 3u);
  CHECK(pAlbedo->HasBindlessIndex());
  CHECK(pNormal->HasBindlessIndex());
  CHECK(pRough->HasBindlessIndex());
  CHECK(pAlbedo->m_uBindlessIndex != pNormal->m_uBindlessIndex);
  CHECK(oBindless.GetUploadedTextureCount() == 3u);

  oManager.UnloadAll();
  oJobSystem.Shutdown();
  oBindless.Shutdown(*pDevice);
  pDevice->Shutdown();
}

TEST_CASE("CAssetManager::LoadAsync handles cancellation while Loading, failures, retries, and null JobSystem fallback",
          "[assets][async][f5-00c]")
{
  core::jobs::CJobSystem oJobSystem;
  REQUIRE(oJobSystem.Init(2u));

  ControlledLoaderState oState;
  oState.m_oMainThreadId = std::this_thread::get_id();

  assets::CAssetManager oManager;
  oManager.SetJobSystem(&oJobSystem);
  REQUIRE(oManager.RegisterLoader<ControlledAsset>(".ctrl", std::make_unique<CControlledLoader>(&oState)));

  // 1. Unload while Loading: must safely discard decoded result on FlushPendingUploads.
  const auto hCancelled = oManager.LoadAsync<ControlledAsset>("items/cancel.ctrl");
  REQUIRE(hCancelled.IsValid());
  REQUIRE(oManager.IsLoading(hCancelled));
  REQUIRE(oManager.Unload(hCancelled));
  CHECK(oManager.GetAssetState(hCancelled) == assets::EAssetState::Unloaded);

  oState.m_bReleaseGate.store(true, std::memory_order_release);
  oManager.WaitForAsyncLoads();
  CHECK(oManager.FlushPendingUploads() == 1u);
  CHECK(oManager.GetAssetState(hCancelled) == assets::EAssetState::Unloaded);
  CHECK(oManager.LoadedCount<ControlledAsset>() == 0u);

  // 2. Decode failure transitions to Failed, and retrying succeeds.
  oState.m_bFailDecode.store(true, std::memory_order_release);
  const auto hFailed = oManager.LoadAsync<ControlledAsset>("items/retry.ctrl");
  REQUIRE(hFailed.IsValid());
  oManager.WaitForAsyncLoads();
  REQUIRE(oManager.FlushPendingUploads() == 1u);
  CHECK(oManager.IsFailed(hFailed));
  CHECK_FALSE(oManager.IsLoaded(hFailed));
  CHECK(oManager.Get(hFailed) == nullptr);
  CHECK(oManager.FindHandle<ControlledAsset>("items/retry.ctrl") == decltype(hFailed)::Invalid());

  oState.m_bFailDecode.store(false, std::memory_order_release);
  const auto hRetried = oManager.LoadAsync<ControlledAsset>("items/retry.ctrl");
  REQUIRE(hRetried.IsValid());
  CHECK(hRetried != hFailed);
  oManager.WaitForAsyncLoads();
  REQUIRE(oManager.FlushPendingUploads() == 1u);
  CHECK(oManager.IsLoaded(hRetried));
  CHECK(oManager.GetAssetState(hFailed) == assets::EAssetState::Unloaded);

  // 3. FinalizeUpload failure transitions to Failed and invokes Unload().
  oState.m_bFailFinalize.store(true, std::memory_order_release);
  const auto hFailUpload = oManager.LoadAsync<ControlledAsset>("items/upload_fail.ctrl");
  REQUIRE(hFailUpload.IsValid());
  oManager.WaitForAsyncLoads();
  REQUIRE(oManager.FlushPendingUploads() == 1u);
  CHECK(oManager.IsFailed(hFailUpload));
  CHECK(oManager.Get(hFailUpload) == nullptr);

  oState.m_bFailFinalize.store(false, std::memory_order_release);

  // 4. Safe fallback when CJobSystem is nullptr.
  oManager.SetJobSystem(nullptr);
  const auto hFallback = oManager.LoadAsync<ControlledAsset>("items/fallback.ctrl");
  REQUIRE(hFallback.IsValid());
  CHECK(oManager.IsLoading(hFallback));
  CHECK(oManager.PendingUploadCount() == 1u);
  REQUIRE(oManager.FlushPendingUploads() == 1u);
  CHECK(oManager.IsLoaded(hFallback));
  REQUIRE(oManager.Get(hFallback) != nullptr);
  CHECK(oManager.Get(hFallback)->m_bUploaded);

  oManager.UnloadAll();
  oJobSystem.Shutdown();
}
