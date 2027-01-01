#include <catch2/catch_test_macros.hpp>

#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "cooker/CookCacheManifest.h"
#include "cooker/CookerPipeline.h"
#include "cooker/CookerTypes.h"
#include "cooker/IAssetCooker.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{

// Scoped temporary directory for isolated headless cooker tests (cleaned up on destruction).
struct STempTestDir
{
  std::filesystem::path m_oRoot;

  explicit STempTestDir(std::string_view _svPrefix)
  {
    const auto uNow = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    m_oRoot = std::filesystem::temp_directory_path() /
        (std::string(_svPrefix) + "_" + std::to_string(uNow));
    std::error_code oEc;
    std::filesystem::remove_all(m_oRoot, oEc);
    std::filesystem::create_directories(m_oRoot, oEc);
  }

  ~STempTestDir()
  {
    std::error_code oEc;
    std::filesystem::remove_all(m_oRoot, oEc);
  }

  [[nodiscard]] std::filesystem::path WriteTextFile(
      std::string_view _svRelativePath,
      std::string_view _svContent) const
  {
    const std::filesystem::path oFull = m_oRoot / _svRelativePath;
    std::error_code oEc;
    if (oFull.has_parent_path())
    {
      std::filesystem::create_directories(oFull.parent_path(), oEc);
    }
    std::FILE* pFile = std::fopen(oFull.string().c_str(), "wb");
    if (pFile != nullptr)
    {
      if (!_svContent.empty())
      {
        std::fwrite(_svContent.data(), 1u, _svContent.size(), pFile);
      }
      std::fclose(pFile);
    }
    return oFull;
  }
};

constexpr assets::BinaryAssetTypeId kTestTypeDoc = assets::MakeFourCC('T', 'D', 'O', 'C');
constexpr assets::BinaryAssetTypeId kTestTypeCfg = assets::MakeFourCC('T', 'C', 'F', 'G');
constexpr assets::BinaryAssetTypeId kTestTypePlat = assets::MakeFourCC('T', 'P', 'L', 'T');

[[nodiscard]] bool ReadFileBytes(const std::filesystem::path& _roPath, std::vector<uint8_t>& _rvctOut)
{
  _rvctOut.clear();
  std::FILE* pFile = std::fopen(_roPath.string().c_str(), "rb");
  if (pFile == nullptr)
  {
    return false;
  }
  std::fseek(pFile, 0, SEEK_END);
  const long lSize = std::ftell(pFile);
  std::fseek(pFile, 0, SEEK_SET);
  if (lSize < 0)
  {
    std::fclose(pFile);
    return false;
  }
  _rvctOut.resize(static_cast<size_t>(lSize));
  if (lSize > 0)
  {
    const size_t uRead = std::fread(_rvctOut.data(), 1u, static_cast<size_t>(lSize), pFile);
    if (uRead != static_cast<size_t>(lSize))
    {
      std::fclose(pFile);
      return false;
    }
  }
  std::fclose(pFile);
  return true;
}

// Generic test cooker over F8-01a containers with configurable schema version and optional dependency tracking.
class CMockGenericCooker final : public cooker::IGenericAssetCooker
{
public:
  CMockGenericCooker(
      std::string _sName,
      std::string _sSourceExt,
      std::string _sOutputExt,
      assets::BinaryAssetTypeId _uTypeId,
      uint32_t _uSchemaVersion,
      std::atomic<uint32_t>* _pCookCounter,
      std::string _sOptionalDepVirtualPath = {})
      : m_sName(std::move(_sName))
      , m_sSourceExt(std::move(_sSourceExt))
      , m_sOutputExt(std::move(_sOutputExt))
      , m_uTypeId(_uTypeId)
      , m_uSchemaVersion(_uSchemaVersion)
      , m_pCookCounter(_pCookCounter)
      , m_sOptionalDepVirtualPath(std::move(_sOptionalDepVirtualPath))
  {
  }

  [[nodiscard]] std::string_view GetCookerName() const noexcept override
  {
    return m_sName;
  }

  [[nodiscard]] bool SupportsSourceAsset(
      std::string_view /*_svNormalizedVirtualPath*/,
      std::string_view _svNormalizedExtension) const noexcept override
  {
    return _svNormalizedExtension == m_sSourceExt;
  }

  void PlanOutputs(
      std::string_view _svNormalizedSourceVirtualPath,
      std::string_view /*_svNormalizedExtension*/,
      std::vector<SPlannedGenericOutput>& _rvctOutPlanned) const override
  {
    SPlannedGenericOutput oPlan{};
    oPlan.m_sOutputVirtualPath =
        assets::ReplaceNormalizedAssetExtension(_svNormalizedSourceVirtualPath, m_sOutputExt);
    oPlan.m_uBinaryTypeId = m_uTypeId;
    oPlan.m_uSchemaVersion = m_uSchemaVersion;
    _rvctOutPlanned.push_back(std::move(oPlan));
  }

  [[nodiscard]] bool CookGenericAsset(
      const cooker::SCookJobContext& _roCtx,
      std::vector<cooker::SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const override
  {
    if (m_pCookCounter != nullptr)
    {
      m_pCookCounter->fetch_add(1u, std::memory_order_relaxed);
    }

    std::vector<uint8_t> vctSrcBytes;
    if (!ReadFileBytes(_roCtx.m_svSourcePhysicalPath, vctSrcBytes))
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Failed to read source file.";
      }
      return false;
    }

    std::vector<uint8_t> vctDepBytes;
    if (!m_sOptionalDepVirtualPath.empty())
    {
      std::string sDepPhys;
      if (_roCtx.ResolveAndTrackDependency(m_sOptionalDepVirtualPath, sDepPhys))
      {
        (void)ReadFileBytes(sDepPhys, vctDepBytes);
      }
    }

    assets::CBinaryWriter oWriter;
    if (!oWriter.BeginContainer(
            m_uTypeId,
            m_uSchemaVersion,
            assets::EPlatformTag::Generic,
            assets::kDefaultBinaryPayloadAlignment,
            /*_uMaxChunks=*/1u,
            _roCtx.m_uSourceAssetId) ||
        !oWriter.BeginChunk("DATA") ||
        !oWriter.WriteU32(static_cast<uint32_t>(vctSrcBytes.size())) ||
        !oWriter.WriteBytes(vctSrcBytes.data(), vctSrcBytes.size()) ||
        !oWriter.WriteU32(static_cast<uint32_t>(vctDepBytes.size())) ||
        !oWriter.WriteBytes(vctDepBytes.data(), vctDepBytes.size()) ||
        !oWriter.EndChunk() ||
        !oWriter.FinalizeContainer())
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "CBinaryWriter failed.";
      }
      return false;
    }

    cooker::SCookOutputArtifact oArt{};
    oArt.m_sOutputVirtualPath =
        assets::ReplaceNormalizedAssetExtension(_roCtx.m_svSourceVirtualPath, m_sOutputExt);
    oArt.m_uBinaryTypeId = m_uTypeId;
    oArt.m_uSchemaVersion = m_uSchemaVersion;
    oArt.m_ePlatformTag = assets::EPlatformTag::Generic;
    oArt.m_vctContainerBytes = oWriter.Buffer();
    _rvctOutArtifacts.push_back(std::move(oArt));
    return true;
  }

private:
  std::string m_sName;
  std::string m_sSourceExt;
  std::string m_sOutputExt;
  assets::BinaryAssetTypeId m_uTypeId;
  uint32_t m_uSchemaVersion;
  std::atomic<uint32_t>* m_pCookCounter;
  std::string m_sOptionalDepVirtualPath;
};

// Platform target test cooker over F8-01a containers.
class CMockPlatformTarget final : public cooker::IPlatformCookerTarget
{
public:
  CMockPlatformTarget(
      std::string _sTargetId,
      assets::EPlatformTag _ePlatformTag,
      uint64_t _uOptionsHash,
      std::atomic<uint32_t>* _pCookCounter)
      : m_sTargetId(std::move(_sTargetId))
      , m_ePlatformTag(_ePlatformTag)
      , m_uOptionsHash(_uOptionsHash)
      , m_pCookCounter(_pCookCounter)
  {
  }

  [[nodiscard]] std::string_view GetTargetId() const noexcept override
  {
    return m_sTargetId;
  }

  [[nodiscard]] assets::EPlatformTag GetPlatformTag() const noexcept override
  {
    return m_ePlatformTag;
  }

  [[nodiscard]] uint64_t GetTargetOptionsHash() const noexcept override
  {
    return m_uOptionsHash;
  }

  [[nodiscard]] bool SupportsPlatformAsset(
      std::string_view /*_svNormalizedVirtualPath*/,
      std::string_view _svNormalizedExtension) const noexcept override
  {
    return _svNormalizedExtension == ".ptex";
  }

  void PlanPlatformOutputs(
      std::string_view _svNormalizedSourceVirtualPath,
      std::string_view /*_svNormalizedExtension*/,
      std::vector<SPlannedPlatformOutput>& _rvctOutPlanned) const override
  {
    SPlannedPlatformOutput oPlan{};
    oPlan.m_sOutputVirtualPath =
        assets::ReplaceNormalizedAssetExtension(_svNormalizedSourceVirtualPath, ".ptexb");
    oPlan.m_uBinaryTypeId = kTestTypePlat;
    oPlan.m_uSchemaVersion = 1u;
    _rvctOutPlanned.push_back(std::move(oPlan));
  }

  [[nodiscard]] bool CookPlatformAsset(
      const cooker::SCookJobContext& _roCtx,
      std::vector<cooker::SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const override
  {
    if (m_pCookCounter != nullptr)
    {
      m_pCookCounter->fetch_add(1u, std::memory_order_relaxed);
    }

    std::vector<uint8_t> vctSrcBytes;
    if (!ReadFileBytes(_roCtx.m_svSourcePhysicalPath, vctSrcBytes))
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Failed to read platform source file.";
      }
      return false;
    }

    assets::CBinaryWriter oWriter;
    if (!oWriter.BeginContainer(
            kTestTypePlat,
            1u,
            m_ePlatformTag,
            assets::kDefaultBinaryPayloadAlignment,
            /*_uMaxChunks=*/1u,
            _roCtx.m_uSourceAssetId) ||
        !oWriter.BeginChunk("PLAT") ||
        !oWriter.WriteU64(m_uOptionsHash) ||
        !oWriter.WriteU32(static_cast<uint32_t>(vctSrcBytes.size())) ||
        !oWriter.WriteBytes(vctSrcBytes.data(), vctSrcBytes.size()) ||
        !oWriter.EndChunk() ||
        !oWriter.FinalizeContainer())
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "CBinaryWriter failed for platform target.";
      }
      return false;
    }

    cooker::SCookOutputArtifact oArt{};
    oArt.m_sOutputVirtualPath =
        assets::ReplaceNormalizedAssetExtension(_roCtx.m_svSourceVirtualPath, ".ptexb");
    oArt.m_uBinaryTypeId = kTestTypePlat;
    oArt.m_uSchemaVersion = 1u;
    oArt.m_ePlatformTag = m_ePlatformTag;
    oArt.m_vctContainerBytes = oWriter.Buffer();
    _rvctOutArtifacts.push_back(std::move(oArt));
    return true;
  }

private:
  std::string m_sTargetId;
  assets::EPlatformTag m_ePlatformTag;
  uint64_t m_uOptionsHash;
  std::atomic<uint32_t>* m_pCookCounter;
};

class CMockPakHook final : public cooker::IPakPackagerHook
{
public:
  mutable uint32_t m_uCallCount = 0u;
  mutable std::string m_sLastGenericDir;
  mutable std::string m_sLastTargetDir;
  mutable std::string m_sLastOutputPak;
  mutable assets::EPlatformTag m_eLastPlatform = assets::EPlatformTag::Generic;

  [[nodiscard]] bool BuildTargetPak(
      std::string_view _svGenericCookedDir,
      std::string_view _svTargetCookedDir,
      std::string_view _svOutputPakFilePath,
      assets::EPlatformTag _ePlatformTag,
      std::string_view /*_svCompressionCodec*/,
      uint64_t* _puOutPakBytes = nullptr,
      std::string* /*_pOutError*/ = nullptr) const override
  {
    ++m_uCallCount;
    m_sLastGenericDir = std::string(_svGenericCookedDir);
    m_sLastTargetDir = std::string(_svTargetCookedDir);
    m_sLastOutputPak = std::string(_svOutputPakFilePath);
    m_eLastPlatform = _ePlatformTag;
    if (_puOutPakBytes != nullptr)
    {
      *_puOutPakBytes = 1024ull;
    }
    return true;
  }
};

} // namespace

TEST_CASE("F8_02a ParseCookerCliArgs parses valid and invalid arguments", "[F8_02a][cooker]")
{
  const char* apArgv[] = {
    "engine_cooker",
    "--engine-root", "/tmp/engine",
    "--game", "/tmp/my_game",
    "-o", "/tmp/out_cooked",
    "--target", "pc-vulkan,ios-metal",
    "--pack", "pc-vulkan",
    "--compression", "zstd",
    "--jobs", "4",
    "--force",
    "--no-mesh-opt",
    "--verbose"
  };

  cooker::SCookerCliOptions oOpts{};
  std::string sErr;
  REQUIRE(cooker::ParseCookerCliArgs(static_cast<int>(std::size(apArgv)), apArgv, oOpts, &sErr));
  CHECK(sErr.empty());
  CHECK(oOpts.m_sEngineRootPath == "/tmp/engine");
  CHECK(oOpts.m_sGameProjectPath == "/tmp/my_game");
  CHECK(oOpts.m_sOutputCookedRoot == "/tmp/out_cooked");
  REQUIRE(oOpts.m_vctTargetIds.size() == 2u);
  CHECK(oOpts.m_vctTargetIds[0] == "pc-vulkan");
  CHECK(oOpts.m_vctTargetIds[1] == "ios-metal");
  REQUIRE(oOpts.m_vctPackTargetIds.size() == 1u);
  CHECK(oOpts.m_vctPackTargetIds[0] == "pc-vulkan");
  CHECK(oOpts.m_sPakCompression == "zstd");
  CHECK(oOpts.m_uWorkerThreads == 4u);
  CHECK(oOpts.m_bForceRebuild);
  CHECK_FALSE(oOpts.m_bOptimizeMeshVertexCache);
  CHECK(oOpts.m_bVerbose);

  // Unknown flag fails cleanly.
  const char* apBadArgv[] = { "engine_cooker", "--unknown-flag" };
  CHECK_FALSE(cooker::ParseCookerCliArgs(2, apBadArgv, oOpts, &sErr));
  CHECK_FALSE(sErr.empty());

  // Usage text is non-empty.
  CHECK(cooker::BuildCookerCliUsageText().find("engine_cooker") != std::string::npos);
}

TEST_CASE("F8_02a OptimizeMeshVertexCache improves ACMR and preserves geometry", "[F8_02a][cooker]")
{
  // Build a 16x16 grid mesh (256 verts, 450 triangles) with intentionally scrambled triangle order.
  assets::MeshAsset oMesh;
  constexpr uint32_t kGrid = 16u;
  oMesh.m_vctVertices.reserve(kGrid * kGrid);
  oMesh.m_vctSkinData.reserve(kGrid * kGrid);
  for (uint32_t uZ = 0u; uZ < kGrid; ++uZ)
  {
    for (uint32_t uX = 0u; uX < kGrid; ++uX)
    {
      assets::MeshVertex oV{};
      oV.m_v3Position = core::math::Vec3(static_cast<float>(uX), 0.0f, static_cast<float>(uZ));
      oMesh.m_vctVertices.push_back(oV);

      assets::MeshSkinData oSkin{};
      oSkin.m_auJoints[0] = static_cast<uint16_t>((uX + uZ) % 8u);
      oSkin.m_v4Weights = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
      oMesh.m_vctSkinData.push_back(oSkin);
    }
  }

  std::vector<std::array<uint32_t, 3>> vctTris;
  for (uint32_t uZ = 0u; uZ + 1u < kGrid; ++uZ)
  {
    for (uint32_t uX = 0u; uX + 1u < kGrid; ++uX)
    {
      const uint32_t u00 = uZ * kGrid + uX;
      const uint32_t u10 = u00 + 1u;
      const uint32_t u01 = u00 + kGrid;
      const uint32_t u11 = u01 + 1u;
      vctTris.push_back({ u00, u01, u10 });
      vctTris.push_back({ u10, u01, u11 });
    }
  }

  // Deterministic stride scramble so triangles jump across the grid (bad cache locality).
  const size_t uTriCount = vctTris.size();
  oMesh.m_vctIndices.reserve(uTriCount * 3u);
  for (size_t uIdx = 0u; uIdx < uTriCount; ++uIdx)
  {
    const size_t uPerm = (uIdx * 73u) % uTriCount;
    oMesh.m_vctIndices.push_back(vctTris[uPerm][0]);
    oMesh.m_vctIndices.push_back(vctTris[uPerm][1]);
    oMesh.m_vctIndices.push_back(vctTris[uPerm][2]);
  }

  assets::MeshSubmesh oSub{};
  oSub.m_uFirstIndex = 0u;
  oSub.m_uIndexCount = static_cast<uint32_t>(oMesh.m_vctIndices.size());
  oMesh.m_vctSubmeshes.push_back(oSub);

  cooker::SMeshVertexCacheStats oStats{};
  cooker::OptimizeMeshVertexCache(oMesh, &oStats);

  CHECK(oMesh.VertexCount() == kGrid * kGrid);
  CHECK(oMesh.m_vctSkinData.size() == kGrid * kGrid);
  CHECK(oMesh.TriangleCount() == static_cast<uint32_t>(uTriCount));
  CHECK(oStats.m_fAcMrBefore > 1.2f);
  CHECK(oStats.m_fAcMrAfter < oStats.m_fAcMrBefore);
  CHECK(oStats.m_fAcMrAfter < 0.95f);
}

TEST_CASE("F8_02a VerifyCookedContainerBytes validates headers, types, platforms, and checksums", "[F8_02a][cooker]")
{
  assets::CBinaryWriter oWriter;
  REQUIRE(oWriter.BeginContainer(kTestTypeDoc, 3u, assets::EPlatformTag::PC_Vulkan, 16u, 1u));
  REQUIRE(oWriter.BeginChunk("DATA"));
  REQUIRE(oWriter.WriteU32(0x12345678u));
  REQUIRE(oWriter.EndChunk());
  REQUIRE(oWriter.FinalizeContainer());

  std::vector<uint8_t> vctBytes = oWriter.Buffer();
  std::string sErr;
  CHECK(cooker::VerifyCookedContainerBytes(
      vctBytes.data(), vctBytes.size(), kTestTypeDoc, assets::EPlatformTag::PC_Vulkan, 3u, &sErr));

  // Type mismatch fails.
  CHECK_FALSE(cooker::VerifyCookedContainerBytes(
      vctBytes.data(), vctBytes.size(), kTestTypeCfg, assets::EPlatformTag::PC_Vulkan, 3u, &sErr));

  // Platform mismatch fails.
  CHECK_FALSE(cooker::VerifyCookedContainerBytes(
      vctBytes.data(), vctBytes.size(), kTestTypeDoc, assets::EPlatformTag::Generic, 3u, &sErr));

  // Schema mismatch fails.
  CHECK_FALSE(cooker::VerifyCookedContainerBytes(
      vctBytes.data(), vctBytes.size(), kTestTypeDoc, assets::EPlatformTag::PC_Vulkan, 4u, &sErr));

  // Bit flip in payload triggers XXHash64 checksum mismatch.
  vctBytes.back() ^= 0xFFu;
  CHECK_FALSE(cooker::VerifyCookedContainerBytes(
      vctBytes.data(), vctBytes.size(), kTestTypeDoc, assets::EPlatformTag::PC_Vulkan, 3u, &sErr));
}

TEST_CASE("F8_02a CCookCacheManifest persistence and selective invalidation", "[F8_02a][cooker]")
{
  STempTestDir oTemp("ev4_cook_cache");
  const std::filesystem::path oCachePath = oTemp.m_oRoot / "cooked" / "cook_cache.bin";

  cooker::CCookCacheManifest oManifest;
  cooker::SCookCacheRecord oRecA{};
  oRecA.m_sOutputKey = cooker::CCookCacheManifest::MakeOutputCacheKey("generic", "docs/a.tdocb");
  oRecA.m_sSourceVirtualPath = "docs/a.tdoc";
  oRecA.m_sOutputRelativePath = "generic/docs/a.tdocb";
  oRecA.m_uBinaryTypeId = kTestTypeDoc;
  oRecA.m_uSchemaVersion = 1u;
  oRecA.m_uSourceContentXXHash64 = 0xAABBCCDDull;
  oRecA.m_uOutputFileSize = 128ull;
  oManifest.UpsertRecord(oRecA);

  cooker::SCookCacheRecord oRecB{};
  oRecB.m_sOutputKey = cooker::CCookCacheManifest::MakeOutputCacheKey("generic", "cfg/b.tcfgb");
  oRecB.m_sSourceVirtualPath = "cfg/b.tcfg";
  oRecB.m_sOutputRelativePath = "generic/cfg/b.tcfgb";
  oRecB.m_uBinaryTypeId = kTestTypeCfg;
  oRecB.m_uSchemaVersion = 1u;
  oRecB.m_uSourceContentXXHash64 = 0x11223344ull;
  oRecB.m_uOutputFileSize = 64ull;
  oManifest.UpsertRecord(oRecB);

  std::string sErr;
  REQUIRE(oManifest.SaveToFile(oCachePath.string(), &sErr));

  cooker::CCookCacheManifest oLoaded;
  REQUIRE(oLoaded.LoadFromFile(oCachePath.string(), &sErr));
  CHECK(oLoaded.EntryCount() == 2u);
  REQUIRE(oLoaded.FindRecord(oRecA.m_sOutputKey) != nullptr);
  CHECK(oLoaded.FindRecord(oRecA.m_sOutputKey)->m_uSourceContentXXHash64 == 0xAABBCCDDull);

  // Invalidating mismatched schema for kTestTypeDoc leaves kTestTypeCfg intact.
  CHECK(oLoaded.InvalidateMismatchedSchema(kTestTypeDoc, 2u) == 1u);
  CHECK(oLoaded.FindRecord(oRecA.m_sOutputKey) == nullptr);
  CHECK(oLoaded.FindRecord(oRecB.m_sOutputKey) != nullptr);
}

TEST_CASE("F8_02a CCookerPipeline incremental cache, dependency tracking, schema invalidation, and domain separation", "[F8_02a][cooker]")
{
  STempTestDir oTemp("ev4_cooker_pipeline");
  const std::filesystem::path oAssetsDir = oTemp.m_oRoot / "assets";
  const std::filesystem::path oCookedDir = oTemp.m_oRoot / "cooked";

  const std::filesystem::path oDocFile = oTemp.WriteTextFile("assets/docs/hello.tdoc", "hello v1");
  const std::filesystem::path oDepFile = oTemp.WriteTextFile("assets/docs/include.txt", "dep v1");
  const std::filesystem::path oCfgFile = oTemp.WriteTextFile("assets/cfg/settings.tcfg", "cfg v1");
  const std::filesystem::path oTexFile = oTemp.WriteTextFile("assets/tex/albedo.ptex", "pixels v1");
  (void)oCfgFile;
  (void)oTexFile;

  cooker::SCookerCliOptions oOpts{};
  oOpts.m_sEngineRootPath = oAssetsDir.string();
  oOpts.m_sOutputCookedRoot = oCookedDir.string();
  oOpts.m_vctTargetIds = { "pc-vulkan" };
  oOpts.m_uWorkerThreads = 4u;
  oOpts.m_bValidateOutputs = true;

  std::atomic<uint32_t> uDocCookCalls{ 0u };
  std::atomic<uint32_t> uCfgCookCalls{ 0u };
  std::atomic<uint32_t> uPlatCookCalls{ 0u };

  auto fnBuildPipeline = [&](uint32_t _uDocSchema, uint32_t _uCfgSchema, uint64_t _uPlatOptHash)
  {
    auto pPipeline = std::make_unique<cooker::CCookerPipeline>();
    REQUIRE(pPipeline->GetRegistry().RegisterGenericCooker(
        std::make_unique<CMockGenericCooker>(
            "DocCooker", ".tdoc", ".tdocb", kTestTypeDoc, _uDocSchema, &uDocCookCalls, "docs/include.txt")));
    REQUIRE(pPipeline->GetRegistry().RegisterGenericCooker(
        std::make_unique<CMockGenericCooker>(
            "CfgCooker", ".tcfg", ".tcfgb", kTestTypeCfg, _uCfgSchema, &uCfgCookCalls)));
    REQUIRE(pPipeline->GetRegistry().RegisterPlatformTarget(
        std::make_unique<CMockPlatformTarget>(
            "pc-vulkan", assets::EPlatformTag::PC_Vulkan, _uPlatOptHash, &uPlatCookCalls)));
    return pPipeline;
  };

  // --- Pass 1: Cold cook generates generic/ and pc-vulkan/ outputs + cook_cache.bin ---
  {
    auto pPipeline = fnBuildPipeline(1u, 1u, 0x1001ull);
    cooker::SCookSessionStats oStats{};
    std::vector<cooker::SCookDiagnostic> vctDiags;
    REQUIRE(pPipeline->ExecuteSession(oOpts, &oStats, &vctDiags));

    CHECK(oStats.m_uFailedCount == 0u);
    CHECK(oStats.m_uGenericCookedCount == 2u);
    CHECK(oStats.m_uGenericSkippedUpToDateCount == 0u);
    CHECK(oStats.m_uPlatformCookedCount == 1u);
    CHECK(oStats.m_uPlatformSkippedUpToDateCount == 0u);
    CHECK(oStats.m_uValidatedArtifactCount == 3u);
    CHECK(uDocCookCalls.load() == 1u);
    CHECK(uCfgCookCalls.load() == 1u);
    CHECK(uPlatCookCalls.load() == 1u);

    // Strict separation: cooked/generic/ vs cooked/pc-vulkan/ vs cooked/cook_cache.bin.
    CHECK(std::filesystem::is_regular_file(oCookedDir / "generic" / "docs" / "hello.tdocb"));
    CHECK(std::filesystem::is_regular_file(oCookedDir / "generic" / "cfg" / "settings.tcfgb"));
    CHECK(std::filesystem::is_regular_file(oCookedDir / "pc-vulkan" / "tex" / "albedo.ptexb"));
    CHECK(std::filesystem::is_regular_file(oCookedDir / "cook_cache.bin"));
  }

  // --- Pass 2: Incremental run with zero changes -> 100% cache hit, zero re-cooks, < 1s ---
  {
    uDocCookCalls.store(0u);
    uCfgCookCalls.store(0u);
    uPlatCookCalls.store(0u);

    auto pPipeline = fnBuildPipeline(1u, 1u, 0x1001ull);
    cooker::SCookSessionStats oStats{};
    REQUIRE(pPipeline->ExecuteSession(oOpts, &oStats));

    CHECK(oStats.m_uFailedCount == 0u);
    CHECK(oStats.m_uGenericCookedCount == 0u);
    CHECK(oStats.m_uGenericSkippedUpToDateCount == 2u);
    CHECK(oStats.m_uPlatformCookedCount == 0u);
    CHECK(oStats.m_uPlatformSkippedUpToDateCount == 1u);
    CHECK(uDocCookCalls.load() == 0u);
    CHECK(uCfgCookCalls.load() == 0u);
    CHECK(uPlatCookCalls.load() == 0u);
    CHECK(oStats.m_dElapsedSeconds < 1.0);
  }

  // --- Pass 3: Modify source file hello.tdoc -> re-cooks ONLY hello.tdoc ---
  {
    uDocCookCalls.store(0u);
    uCfgCookCalls.store(0u);
    uPlatCookCalls.store(0u);

    (void)oTemp.WriteTextFile("assets/docs/hello.tdoc", "hello v2 modified content!");
    (void)oDocFile;

    auto pPipeline = fnBuildPipeline(1u, 1u, 0x1001ull);
    cooker::SCookSessionStats oStats{};
    REQUIRE(pPipeline->ExecuteSession(oOpts, &oStats));

    CHECK(oStats.m_uGenericCookedCount == 1u);
    CHECK(oStats.m_uGenericSkippedUpToDateCount == 1u);
    CHECK(oStats.m_uPlatformCookedCount == 0u);
    CHECK(oStats.m_uPlatformSkippedUpToDateCount == 1u);
    CHECK(uDocCookCalls.load() == 1u);
    CHECK(uCfgCookCalls.load() == 0u);
    CHECK(uPlatCookCalls.load() == 0u);
  }

  // --- Pass 4: Modify transitive dependency include.txt -> re-cooks ONLY hello.tdoc ---
  {
    uDocCookCalls.store(0u);
    uCfgCookCalls.store(0u);
    uPlatCookCalls.store(0u);

    (void)oTemp.WriteTextFile("assets/docs/include.txt", "dep v2 changed transitive dependency");
    (void)oDepFile;

    auto pPipeline = fnBuildPipeline(1u, 1u, 0x1001ull);
    cooker::SCookSessionStats oStats{};
    REQUIRE(pPipeline->ExecuteSession(oOpts, &oStats));

    CHECK(oStats.m_uGenericCookedCount == 1u);
    CHECK(oStats.m_uGenericSkippedUpToDateCount == 1u);
    CHECK(uDocCookCalls.load() == 1u);
    CHECK(uCfgCookCalls.load() == 0u);
    CHECK(uPlatCookCalls.load() == 0u);
  }

  // --- Pass 5: Bump SchemaVersion on CfgCooker ONLY -> re-cooks ONLY settings.tcfg ---
  {
    uDocCookCalls.store(0u);
    uCfgCookCalls.store(0u);
    uPlatCookCalls.store(0u);

    auto pPipeline = fnBuildPipeline(1u, 2u, 0x1001ull);
    cooker::SCookSessionStats oStats{};
    REQUIRE(pPipeline->ExecuteSession(oOpts, &oStats));

    CHECK(oStats.m_uGenericCookedCount == 1u);
    CHECK(oStats.m_uGenericSkippedUpToDateCount == 1u);
    CHECK(oStats.m_uPlatformCookedCount == 0u);
    CHECK(oStats.m_uPlatformSkippedUpToDateCount == 1u);
    CHECK(uDocCookCalls.load() == 0u);
    CHECK(uCfgCookCalls.load() == 1u);
    CHECK(uPlatCookCalls.load() == 0u);
  }

  // --- Pass 6: Change platform TargetOptionsHash -> re-cooks ONLY pc-vulkan target ---
  {
    uDocCookCalls.store(0u);
    uCfgCookCalls.store(0u);
    uPlatCookCalls.store(0u);

    auto pPipeline = fnBuildPipeline(1u, 2u, 0x2002ull);
    cooker::SCookSessionStats oStats{};
    REQUIRE(pPipeline->ExecuteSession(oOpts, &oStats));

    CHECK(oStats.m_uGenericCookedCount == 0u);
    CHECK(oStats.m_uGenericSkippedUpToDateCount == 2u);
    CHECK(oStats.m_uPlatformCookedCount == 1u);
    CHECK(oStats.m_uPlatformSkippedUpToDateCount == 0u);
    CHECK(uDocCookCalls.load() == 0u);
    CHECK(uCfgCookCalls.load() == 0u);
    CHECK(uPlatCookCalls.load() == 1u);
  }

  // --- Pass 7: --force rebuild + --pack hook invocation ---
  {
    uDocCookCalls.store(0u);
    uCfgCookCalls.store(0u);
    uPlatCookCalls.store(0u);

    auto pPipeline = fnBuildPipeline(1u, 2u, 0x2002ull);
    CMockPakHook oPakHook;
    pPipeline->SetPakPackagerHook(&oPakHook);

    cooker::SCookerCliOptions oForcePackOpts = oOpts;
    oForcePackOpts.m_bForceRebuild = true;
    oForcePackOpts.m_vctPackTargetIds = { "pc-vulkan" };

    cooker::SCookSessionStats oStats{};
    REQUIRE(pPipeline->ExecuteSession(oForcePackOpts, &oStats));

    CHECK(oStats.m_uGenericCookedCount == 2u);
    CHECK(oStats.m_uPlatformCookedCount == 1u);
    CHECK(oStats.m_uBuiltPakCount == 1u);
    CHECK(oPakHook.m_uCallCount == 1u);
    CHECK(oPakHook.m_eLastPlatform == assets::EPlatformTag::PC_Vulkan);
    CHECK(oPakHook.m_sLastGenericDir.find("generic") != std::string::npos);
    CHECK(oPakHook.m_sLastTargetDir.find("pc-vulkan") != std::string::npos);
    CHECK(oPakHook.m_sLastOutputPak.find("_pc-vulkan.pak") != std::string::npos);
  }
}
