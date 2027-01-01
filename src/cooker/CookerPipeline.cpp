#include "cooker/CookerPipeline.h"

#include "assets/BinaryStream.h"
#include "game/GameManifest.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cooker
{
namespace
{

[[nodiscard]] std::string ToLowerAscii(std::string_view _svText)
{
  std::string sOut;
  sOut.reserve(_svText.size());
  for (char cCh : _svText)
  {
    sOut.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(cCh))));
  }
  return sOut;
}

[[nodiscard]] bool EqualsIgnoreCase(std::string_view _svA, std::string_view _svB) noexcept
{
  if (_svA.size() != _svB.size())
  {
    return false;
  }
  for (size_t uIdx = 0u; uIdx < _svA.size(); ++uIdx)
  {
    const int iA = std::tolower(static_cast<unsigned char>(_svA[uIdx]));
    const int iB = std::tolower(static_cast<unsigned char>(_svB[uIdx]));
    if (iA != iB)
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] assets::EPlatformTag ResolvePlatformTagFromTargetId(
    const CCookerRegistry& _roRegistry,
    std::string_view _svTargetId) noexcept
{
  if (const IPlatformCookerTarget* pTarget = _roRegistry.FindPlatformTarget(_svTargetId); pTarget != nullptr)
  {
    return pTarget->GetPlatformTag();
  }

  assets::EPlatformTag eParsed = assets::EPlatformTag::Generic;
  if (assets::TryParsePlatformTag(_svTargetId, eParsed))
  {
    return eParsed;
  }

  const std::string sLower = ToLowerAscii(_svTargetId);
  if (sLower == kTargetIdPcVulkan)
  {
    return assets::EPlatformTag::PC_Vulkan;
  }
  if (sLower == kTargetIdAndroidVulkan)
  {
    return assets::EPlatformTag::Android_Vulkan;
  }
  if (sLower == kTargetIdQuestVulkan)
  {
    return assets::EPlatformTag::Quest_Vulkan;
  }
  if (sLower == kTargetIdIosMetal)
  {
    return assets::EPlatformTag::iOS_Metal;
  }

  return assets::EPlatformTag::Generic;
}

[[nodiscard]] std::string CanonicalPathString(const std::filesystem::path& _roPath)
{
  std::error_code oEc;
  const std::filesystem::path oWeak = std::filesystem::weakly_canonical(_roPath, oEc);
  if (!oEc)
  {
    return oWeak.generic_string();
  }
  return _roPath.lexically_normal().generic_string();
}

[[nodiscard]] bool IsSubpathOrEqual(
    const std::filesystem::path& _roCandidate,
    const std::filesystem::path& _roBase)
{
  const std::string sCandidate = CanonicalPathString(_roCandidate);
  const std::string sBase = CanonicalPathString(_roBase);
  if (sBase.empty() || sCandidate.size() < sBase.size())
  {
    return false;
  }
  if (sCandidate.compare(0u, sBase.size(), sBase) != 0)
  {
    return false;
  }
  return (sCandidate.size() == sBase.size()) || (sCandidate[sBase.size()] == '/');
}

[[nodiscard]] bool ShouldSkipDirectoryName(std::string_view _svDirName) noexcept
{
  if (_svDirName.empty())
  {
    return true;
  }
  if (_svDirName[0] == '.')
  {
    return true;
  }
  return _svDirName == "build" || _svDirName == "cooked" || _svDirName == "CMakeFiles";
}

[[nodiscard]] bool WriteBinaryFile(
    const std::filesystem::path& _roOutputPath,
    const uint8_t* _pData,
    size_t _uSizeBytes,
    std::mutex* _pDirMutex,
    std::string* _pOutError)
{
  std::error_code oEc;
  if (_roOutputPath.has_parent_path())
  {
    if (_pDirMutex != nullptr)
    {
      std::lock_guard<std::mutex> oLock(*_pDirMutex);
      std::filesystem::create_directories(_roOutputPath.parent_path(), oEc);
    }
    else
    {
      std::filesystem::create_directories(_roOutputPath.parent_path(), oEc);
    }
    if (oEc)
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Failed to create output directory: " + _roOutputPath.parent_path().string();
      }
      return false;
    }
  }

  const std::string sPath = _roOutputPath.string();
  std::FILE* pFile = std::fopen(sPath.c_str(), "wb");
  if (pFile == nullptr)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to open output file for writing: " + sPath;
    }
    return false;
  }

  if (_uSizeBytes > 0u)
  {
    const size_t uWritten = std::fwrite(_pData, 1u, _uSizeBytes, pFile);
    if (uWritten != _uSizeBytes)
    {
      std::fclose(pFile);
      if (_pOutError != nullptr)
      {
        *_pOutError = "Short write while writing cooked artifact: " + sPath;
      }
      return false;
    }
  }

  if (std::fclose(pFile) != 0)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to close cooked artifact file: " + sPath;
    }
    return false;
  }

  return true;
}

struct SDiscoveredSourceFile
{
  std::string m_sNormalizedVirtualPath{};
  std::string m_sPhysicalPath{};
  std::string m_sNormalizedExtension{};
  assets::AssetID m_uAssetId = assets::kInvalidAssetID;
};

struct SCookTask
{
  ECookDomain m_eDomain = ECookDomain::Generic;
  std::string m_sDomainOrTargetId{};
  const SDiscoveredSourceFile* m_pSource = nullptr;
  const IGenericAssetCooker* m_pGenericCooker = nullptr;
  const IPlatformCookerTarget* m_pPlatformTarget = nullptr;
};

struct SCookTaskResult
{
  bool m_bSucceeded = true;
  uint32_t m_uArtifactsEmitted = 0u;
  uint32_t m_uValidatedCount = 0u;
  uint64_t m_uOutputBytes = 0ull;
  std::vector<SCookCacheRecord> m_vctCacheRecords{};
  std::vector<SCookDiagnostic> m_vctDiagnostics{};
};

struct SDependencyTrackerState
{
  std::string_view m_svSourceVirtualPath{};
  const std::unordered_map<std::string, std::string>* m_pVirtualToPhysical = nullptr;
  std::vector<std::pair<std::string, std::string>> m_vctTracked{}; // (normalizedDepKey, physicalPath)
};

bool ResolveDependencyCallback(
    void* _pUserData,
    std::string_view _svDependencyVirtualPath,
    std::string& _rsOutPhysicalPath)
{
  if (_pUserData == nullptr || _svDependencyVirtualPath.empty())
  {
    return false;
  }

  auto* pState = static_cast<SDependencyTrackerState*>(_pUserData);
  if (pState->m_pVirtualToPhysical == nullptr)
  {
    return false;
  }

  auto fnRecord = [pState, &_rsOutPhysicalPath](const std::string& _rsKey, const std::string& _rsPhys) -> bool
  {
    _rsOutPhysicalPath = _rsPhys;
    const bool bAlreadyTracked = std::any_of(
        pState->m_vctTracked.begin(),
        pState->m_vctTracked.end(),
        [&_rsKey](const std::pair<std::string, std::string>& _roPair)
        {
          return _roPair.first == _rsKey;
        });
    if (!bAlreadyTracked)
    {
      pState->m_vctTracked.emplace_back(_rsKey, _rsPhys);
    }
    return true;
  };

  // 1. Direct normalized virtual path lookup.
  const std::string sNorm = assets::NormalizeAssetPath(_svDependencyVirtualPath);
  if (!sNorm.empty())
  {
    const auto itFound = pState->m_pVirtualToPhysical->find(sNorm);
    if (itFound != pState->m_pVirtualToPhysical->end())
    {
      return fnRecord(sNorm, itFound->second);
    }
  }

  // 2. Relative to the source asset's parent virtual directory.
  const size_t uLastSlash = pState->m_svSourceVirtualPath.find_last_of('/');
  if (uLastSlash != std::string_view::npos && !sNorm.empty())
  {
    const std::string sRelative = assets::NormalizeAssetPath(
        std::string(pState->m_svSourceVirtualPath.substr(0u, uLastSlash + 1u)) + sNorm);
    const auto itRel = pState->m_pVirtualToPhysical->find(sRelative);
    if (itRel != pState->m_pVirtualToPhysical->end())
    {
      return fnRecord(sRelative, itRel->second);
    }
  }

  // 3. Direct physical file fallback (for external paths explicitly provided by a cooker).
  std::error_code oEc;
  const std::filesystem::path oPhys(_svDependencyVirtualPath);
  if (std::filesystem::is_regular_file(oPhys, oEc))
  {
    const std::string sCanon = CanonicalPathString(oPhys);
    return fnRecord(sCanon, sCanon);
  }

  return false;
}

void DiscoverFilesUnderRoot(
    const SCookSourceRoot& _roRoot,
    const std::filesystem::path& _roOutputCookedRoot,
    std::unordered_map<std::string, SDiscoveredSourceFile>& _rdctVirtualToFile)
{
  std::error_code oEc;
  const std::filesystem::path oRootPath(_roRoot.m_sPhysicalRootPath);
  const std::filesystem::file_status oStatus = std::filesystem::status(oRootPath, oEc);
  if (oEc)
  {
    return;
  }

  auto fnRegisterFile = [&](const std::filesystem::path& _roFilePath, const std::string& _rsRawVirtual)
  {
    const std::string sNormalizedVirtual = assets::NormalizeAssetPath(_rsRawVirtual);
    if (sNormalizedVirtual.empty())
    {
      return;
    }

    SDiscoveredSourceFile oFile{};
    oFile.m_sNormalizedVirtualPath = sNormalizedVirtual;
    oFile.m_sPhysicalPath = CanonicalPathString(_roFilePath);
    oFile.m_sNormalizedExtension = assets::ExtractAssetExtension(sNormalizedVirtual);
    oFile.m_uAssetId = assets::HashNormalizedAssetPath(sNormalizedVirtual);

    // Later roots (game project) override earlier roots (engine) on identical virtual paths.
    _rdctVirtualToFile.insert_or_assign(sNormalizedVirtual, std::move(oFile));
  };

  if (std::filesystem::is_regular_file(oStatus))
  {
    const std::string sVirt = _roRoot.m_sVirtualPrefix.empty()
        ? oRootPath.filename().generic_string()
        : (_roRoot.m_sVirtualPrefix + "/" + oRootPath.filename().generic_string());
    fnRegisterFile(oRootPath, sVirt);
    return;
  }

  if (!std::filesystem::is_directory(oStatus))
  {
    return;
  }

  std::filesystem::recursive_directory_iterator itDir(
      oRootPath,
      std::filesystem::directory_options::skip_permission_denied,
      oEc);
  const std::filesystem::recursive_directory_iterator itEnd;

  while (!oEc && itDir != itEnd)
  {
    const std::filesystem::directory_entry& roEntry = *itDir;
    const std::filesystem::path& roEntryPath = roEntry.path();

    std::error_code oEntryEc;
    if (roEntry.is_directory(oEntryEc))
    {
      const std::string sDirName = roEntryPath.filename().generic_string();
      if (ShouldSkipDirectoryName(sDirName) || IsSubpathOrEqual(roEntryPath, _roOutputCookedRoot))
      {
        itDir.disable_recursion_pending();
      }
    }
    else if (roEntry.is_regular_file(oEntryEc))
    {
      const std::string sFileName = roEntryPath.filename().generic_string();
      if (!sFileName.empty() && sFileName[0] != '.')
      {
        std::error_code oRelEc;
        const std::filesystem::path oRel = std::filesystem::relative(roEntryPath, oRootPath, oRelEc);
        if (!oRelEc)
        {
          const std::string sVirt = _roRoot.m_sVirtualPrefix.empty()
              ? oRel.generic_string()
              : (_roRoot.m_sVirtualPrefix + "/" + oRel.generic_string());
          fnRegisterFile(roEntryPath, sVirt);
        }
      }
    }

    itDir.increment(oEc);
  }
}

void ExecuteSingleCookTask(
    const SCookTask& _roTask,
    const SCookerCliOptions& _roOptions,
    const std::filesystem::path& _roOutputRoot,
    const assets::CAssetCodecRegistry& _roCodecRegistry,
    const std::unordered_map<std::string, std::string>& _rdctVirtualToPhysical,
    std::mutex* _pDirMutex,
    SCookTaskResult& _rOutResult)
{
  _rOutResult = SCookTaskResult{};
  const SDiscoveredSourceFile& roSource = *_roTask.m_pSource;

  SDependencyTrackerState oDepState{};
  oDepState.m_svSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
  oDepState.m_pVirtualToPhysical = &_rdctVirtualToPhysical;

  SCookJobContext oCtx{};
  oCtx.m_svSourcePhysicalPath = roSource.m_sPhysicalPath;
  oCtx.m_svSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
  oCtx.m_svSourceExtension = roSource.m_sNormalizedExtension;
  oCtx.m_uSourceAssetId = roSource.m_uAssetId;
  oCtx.m_pCodecRegistry = &_roCodecRegistry;
  oCtx.m_bOptimizeMeshVertexCache = _roOptions.m_bOptimizeMeshVertexCache;
  oCtx.m_pfncResolveDependency = &ResolveDependencyCallback;
  oCtx.m_pDependencyUserData = &oDepState;

  std::vector<SCookOutputArtifact> vctArtifacts;
  std::string sCookError;
  bool bCookOk = false;

  if (_roTask.m_eDomain == ECookDomain::Generic)
  {
    bCookOk = _roTask.m_pGenericCooker->CookGenericAsset(oCtx, vctArtifacts, &sCookError);
  }
  else
  {
    bCookOk = _roTask.m_pPlatformTarget->CookPlatformAsset(oCtx, vctArtifacts, &sCookError);
  }

  if (!bCookOk)
  {
    _rOutResult.m_bSucceeded = false;
    SCookDiagnostic oDiag{};
    oDiag.m_eSeverity = ECookSeverity::Error;
    oDiag.m_sSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
    oDiag.m_sTargetId = _roTask.m_sDomainOrTargetId;
    oDiag.m_sMessage = sCookError.empty() ? "Cooker returned failure without error message." : std::move(sCookError);
    _rOutResult.m_vctDiagnostics.push_back(std::move(oDiag));
    return;
  }

  // Hash source file once for all emitted artifacts.
  uint64_t uSourceHash = 0ull;
  uint64_t uSourceSize = 0ull;
  uint64_t uSourceTicks = 0ull;
  if (!CCookCacheManifest::HashPhysicalFile(roSource.m_sPhysicalPath, uSourceHash, &uSourceSize, &uSourceTicks))
  {
    _rOutResult.m_bSucceeded = false;
    SCookDiagnostic oDiag{};
    oDiag.m_eSeverity = ECookSeverity::Error;
    oDiag.m_sSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
    oDiag.m_sTargetId = _roTask.m_sDomainOrTargetId;
    oDiag.m_sMessage = "Failed to hash source file: " + roSource.m_sPhysicalPath;
    _rOutResult.m_vctDiagnostics.push_back(std::move(oDiag));
    return;
  }

  // Hash all tracked transitive dependencies once.
  std::vector<SCookDependencyRecord> vctDepRecords;
  vctDepRecords.reserve(oDepState.m_vctTracked.size());
  for (const auto& rDepPair : oDepState.m_vctTracked)
  {
    SCookDependencyRecord oDepRec{};
    oDepRec.m_sNormalizedDependencyPath = rDepPair.first;
    if (CCookCacheManifest::HashPhysicalFile(
            rDepPair.second,
            oDepRec.m_uContentXXHash64,
            &oDepRec.m_uFileSizeBytes,
            &oDepRec.m_uLastWriteTicks))
    {
      vctDepRecords.push_back(std::move(oDepRec));
    }
  }

  const assets::EPlatformTag eExpectedPlatform = (_roTask.m_eDomain == ECookDomain::Generic)
      ? assets::EPlatformTag::Generic
      : _roTask.m_pPlatformTarget->GetPlatformTag();
  const uint64_t uTargetOptionsHash = (_roTask.m_eDomain == ECookDomain::Generic)
      ? 0ull
      : _roTask.m_pPlatformTarget->GetTargetOptionsHash();

  for (const SCookOutputArtifact& roArtifact : vctArtifacts)
  {
    const std::string sNormOutVirt = assets::NormalizeAssetPath(roArtifact.m_sOutputVirtualPath);
    if (sNormOutVirt.empty())
    {
      _rOutResult.m_bSucceeded = false;
      SCookDiagnostic oDiag{};
      oDiag.m_eSeverity = ECookSeverity::Error;
      oDiag.m_sSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
      oDiag.m_sTargetId = _roTask.m_sDomainOrTargetId;
      oDiag.m_sMessage = "Cooker emitted an artifact with an empty output virtual path.";
      _rOutResult.m_vctDiagnostics.push_back(std::move(oDiag));
      return;
    }

    if (_roOptions.m_bValidateOutputs)
    {
      std::string sVerifyError;
      if (!VerifyCookedContainerBytes(
              roArtifact.m_vctContainerBytes.data(),
              roArtifact.m_vctContainerBytes.size(),
              roArtifact.m_uBinaryTypeId,
              eExpectedPlatform,
              roArtifact.m_uSchemaVersion,
              &sVerifyError))
      {
        _rOutResult.m_bSucceeded = false;
        SCookDiagnostic oDiag{};
        oDiag.m_eSeverity = ECookSeverity::Error;
        oDiag.m_sSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
        oDiag.m_sTargetId = _roTask.m_sDomainOrTargetId;
        oDiag.m_sMessage = "Output validation failed for '" + sNormOutVirt + "': " + sVerifyError;
        _rOutResult.m_vctDiagnostics.push_back(std::move(oDiag));
        return;
      }
      ++_rOutResult.m_uValidatedCount;
    }

    const std::string sOutputRelative = _roTask.m_sDomainOrTargetId + "/" + sNormOutVirt;
    const std::filesystem::path oOutputPhysical = _roOutputRoot / sOutputRelative;

    std::string sWriteError;
    if (!WriteBinaryFile(
            oOutputPhysical,
            roArtifact.m_vctContainerBytes.data(),
            roArtifact.m_vctContainerBytes.size(),
            _pDirMutex,
            &sWriteError))
    {
      _rOutResult.m_bSucceeded = false;
      SCookDiagnostic oDiag{};
      oDiag.m_eSeverity = ECookSeverity::Error;
      oDiag.m_sSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
      oDiag.m_sTargetId = _roTask.m_sDomainOrTargetId;
      oDiag.m_sMessage = std::move(sWriteError);
      _rOutResult.m_vctDiagnostics.push_back(std::move(oDiag));
      return;
    }

    SCookCacheRecord oRec{};
    oRec.m_sOutputKey = CCookCacheManifest::MakeOutputCacheKey(_roTask.m_sDomainOrTargetId, sNormOutVirt);
    oRec.m_sSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
    oRec.m_sOutputRelativePath = sOutputRelative;
    oRec.m_eDomain = _roTask.m_eDomain;
    oRec.m_ePlatformTag = roArtifact.m_ePlatformTag;
    oRec.m_uBinaryTypeId = roArtifact.m_uBinaryTypeId;
    oRec.m_uSchemaVersion = roArtifact.m_uSchemaVersion;
    oRec.m_uCookerToolVersion = kCookerToolVersion;
    oRec.m_uTargetOptionsHash = uTargetOptionsHash;
    oRec.m_uSourceFileSize = uSourceSize;
    oRec.m_uSourceLastWriteTicks = uSourceTicks;
    oRec.m_uSourceContentXXHash64 = uSourceHash;
    oRec.m_uOutputFileSize = static_cast<uint64_t>(roArtifact.m_vctContainerBytes.size());
    oRec.m_uOutputContainerXXHash64 = assets::ComputeXXHash64(
        roArtifact.m_vctContainerBytes.data(),
        roArtifact.m_vctContainerBytes.size());
    oRec.m_vctDependencies = vctDepRecords;

    _rOutResult.m_vctCacheRecords.push_back(std::move(oRec));
    ++_rOutResult.m_uArtifactsEmitted;
    _rOutResult.m_uOutputBytes += static_cast<uint64_t>(roArtifact.m_vctContainerBytes.size());

    if (_roOptions.m_bVerbose)
    {
      SCookDiagnostic oInfo{};
      oInfo.m_eSeverity = ECookSeverity::Info;
      oInfo.m_sSourceVirtualPath = roSource.m_sNormalizedVirtualPath;
      oInfo.m_sTargetId = _roTask.m_sDomainOrTargetId;
      oInfo.m_sMessage = "Cooked -> " + sOutputRelative;
      _rOutResult.m_vctDiagnostics.push_back(std::move(oInfo));
    }
  }
}

} // namespace

bool CCookerRegistry::RegisterGenericCooker(std::unique_ptr<IGenericAssetCooker> _pCooker)
{
  if (!_pCooker)
  {
    return false;
  }

  const std::string_view svName = _pCooker->GetCookerName();
  if (svName.empty())
  {
    return false;
  }

  for (const std::unique_ptr<IGenericAssetCooker>& rpExisting : m_vctGenericCookers)
  {
    if (EqualsIgnoreCase(rpExisting->GetCookerName(), svName))
    {
      return false;
    }
  }

  m_vctGenericCookers.push_back(std::move(_pCooker));
  return true;
}

bool CCookerRegistry::RegisterPlatformTarget(std::unique_ptr<IPlatformCookerTarget> _pTarget)
{
  if (!_pTarget)
  {
    return false;
  }

  const std::string_view svTargetId = _pTarget->GetTargetId();
  if (svTargetId.empty())
  {
    return false;
  }

  for (const std::unique_ptr<IPlatformCookerTarget>& rpExisting : m_vctPlatformTargets)
  {
    if (EqualsIgnoreCase(rpExisting->GetTargetId(), svTargetId))
    {
      return false;
    }
  }

  m_vctPlatformTargets.push_back(std::move(_pTarget));
  return true;
}

void CCookerRegistry::Clear() noexcept
{
  m_vctGenericCookers.clear();
  m_vctPlatformTargets.clear();
}

const IGenericAssetCooker* CCookerRegistry::FindGenericCooker(
    std::string_view _svNormalizedVirtualPath,
    std::string_view _svNormalizedExtension) const noexcept
{
  for (const std::unique_ptr<IGenericAssetCooker>& rpCooker : m_vctGenericCookers)
  {
    if (rpCooker->SupportsSourceAsset(_svNormalizedVirtualPath, _svNormalizedExtension))
    {
      return rpCooker.get();
    }
  }
  return nullptr;
}

const IPlatformCookerTarget* CCookerRegistry::FindPlatformTarget(std::string_view _svTargetId) const noexcept
{
  for (const std::unique_ptr<IPlatformCookerTarget>& rpTarget : m_vctPlatformTargets)
  {
    if (EqualsIgnoreCase(rpTarget->GetTargetId(), _svTargetId))
    {
      return rpTarget.get();
    }
  }
  return nullptr;
}

bool VerifyCookedContainerBytes(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    assets::BinaryAssetTypeId _uExpectedTypeId,
    assets::EPlatformTag _eExpectedPlatformTag,
    uint32_t _uExpectedSchemaVersion,
    std::string* _pOutError) noexcept
{
  auto fnFail = [_pOutError](const char* _szMessage) noexcept -> bool
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = _szMessage;
    }
    return false;
  };

  if (_pData == nullptr || _uSizeBytes < sizeof(assets::AssetBinaryHeader))
  {
    return fnFail("Container buffer is null or smaller than 64-byte AssetBinaryHeader.");
  }

  assets::CBinaryReader oReader(_pData, _uSizeBytes);
  assets::AssetBinaryHeader oHeader{};
  if (!oReader.OpenContainer(oHeader, /*_bVerifyChecksum=*/true, /*_bRequireAlignedBasePointer=*/false))
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Container header/checksum validation failed: " +
          std::string(assets::BinaryErrorToString(oReader.GetError()));
    }
    return false;
  }

  if (_uExpectedTypeId != assets::kInvalidBinaryAssetTypeId &&
      oHeader.m_uAssetTypeId != _uExpectedTypeId)
  {
    return fnFail("Container BinaryAssetTypeId does not match expected type.");
  }

  if (oHeader.m_ePlatformTag != _eExpectedPlatformTag)
  {
    return fnFail("Container EPlatformTag does not match expected target platform.");
  }

  if (oHeader.m_uSchemaVersion != _uExpectedSchemaVersion)
  {
    return fnFail("Container SchemaVersion does not match expected version.");
  }

  // Validate every chunk entry lies strictly within [0, m_uPayloadSize].
  const uint16_t uChunkCount = oReader.GetChunkCount();
  for (uint16_t uIdx = 0u; uIdx < uChunkCount; ++uIdx)
  {
    const assets::AssetBinaryChunkEntry* pEntry = oReader.GetChunkEntry(uIdx);
    if (pEntry == nullptr)
    {
      return fnFail("Chunk table entry out of bounds.");
    }
    if (pEntry->m_uOffset > oHeader.m_uPayloadSize ||
        pEntry->m_uSize > (oHeader.m_uPayloadSize - pEntry->m_uOffset))
    {
      return fnFail("Chunk entry offset/size exceeds container payload bounds.");
    }
  }

  return true;
}

bool CCookerPipeline::ResolveSourceRoots(
    const SCookerCliOptions& _roOptions,
    std::vector<SCookSourceRoot>& _rvctOutRoots,
    std::string* _pOutGameId,
    std::string* _pOutError)
{
  _rvctOutRoots.clear();
  if (_pOutGameId != nullptr)
  {
    _pOutGameId->clear();
  }

  auto fnAppendRootIfExists = [&_rvctOutRoots](
      const std::filesystem::path& _roPath,
      std::string _sVirtualPrefix,
      bool _bIsGameRoot) -> bool
  {
    std::error_code oEc;
    if (!std::filesystem::exists(_roPath, oEc))
    {
      return false;
    }

    const std::string sCanon = CanonicalPathString(_roPath);
    for (const SCookSourceRoot& roExisting : _rvctOutRoots)
    {
      if (roExisting.m_sPhysicalRootPath == sCanon &&
          roExisting.m_sVirtualPrefix == _sVirtualPrefix)
      {
        return true;
      }
    }

    SCookSourceRoot oRoot{};
    oRoot.m_sPhysicalRootPath = sCanon;
    oRoot.m_sVirtualPrefix = std::move(_sVirtualPrefix);
    oRoot.m_bIsGameProjectRoot = _bIsGameRoot;
    _rvctOutRoots.push_back(std::move(oRoot));
    return true;
  };

  // 1. Explicit --engine-root
  if (!_roOptions.m_sEngineRootPath.empty())
  {
    const std::filesystem::path oEnginePath(_roOptions.m_sEngineRootPath);
    const std::filesystem::path oEngineAssets = oEnginePath / "assets";
    std::error_code oEc;
    if (std::filesystem::is_directory(oEngineAssets, oEc))
    {
      fnAppendRootIfExists(oEngineAssets, "", false);
    }
    else if (std::filesystem::is_directory(oEnginePath, oEc))
    {
      fnAppendRootIfExists(oEnginePath, "", false);
    }
    else
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Engine root directory does not exist: " + _roOptions.m_sEngineRootPath;
      }
      return false;
    }
  }

  // 2. Explicit --game <project_dir>
  if (!_roOptions.m_sGameProjectPath.empty())
  {
    const std::filesystem::path oGameDir(_roOptions.m_sGameProjectPath);
    std::error_code oEc;
    if (!std::filesystem::is_directory(oGameDir, oEc))
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Game project directory does not exist: " + _roOptions.m_sGameProjectPath;
      }
      return false;
    }

    const std::filesystem::path oManifestPath = oGameDir / std::string(game::kDefaultGameManifestFileName);
    if (std::filesystem::is_regular_file(oManifestPath, oEc))
    {
      game::SGameManifest oManifest{};
      std::string sManifestErr;
      if (!game::CGameManifestLoader::LoadFromFile(oManifestPath.string(), oManifest, &sManifestErr))
      {
        if (_pOutError != nullptr)
        {
          *_pOutError = "Failed to parse game.json: " + sManifestErr;
        }
        return false;
      }

      if (_pOutGameId != nullptr)
      {
        *_pOutGameId = oManifest.m_sGameId;
      }

      // If --engine-root was not explicitly passed, discover engine assets from game.json.
      if (_roOptions.m_sEngineRootPath.empty() && !oManifest.m_sEngineAssetsRoot.empty())
      {
        const std::filesystem::path oResolvedEngine = oGameDir / oManifest.m_sEngineAssetsRoot;
        fnAppendRootIfExists(oResolvedEngine, "", false);
      }

      // Add game assets root and game.json itself.
      if (!oManifest.m_sGameAssetsRoot.empty())
      {
        const std::filesystem::path oResolvedGameAssets = oGameDir / oManifest.m_sGameAssetsRoot;
        fnAppendRootIfExists(oResolvedGameAssets, "", true);
      }
      fnAppendRootIfExists(oManifestPath, "", true);
    }
    else
    {
      // No game.json: treat the directory itself as a game asset root.
      fnAppendRootIfExists(oGameDir, "", true);
    }
  }

  // 3. Auto-detect "./assets" when neither --engine-root nor --game was given.
  if (_rvctOutRoots.empty() && _roOptions.m_sEngineRootPath.empty() && _roOptions.m_sGameProjectPath.empty())
  {
    const std::filesystem::path oDefaultAssets = std::filesystem::current_path() / "assets";
    fnAppendRootIfExists(oDefaultAssets, "", false);
  }

  if (_rvctOutRoots.empty())
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "No valid source asset roots found. Specify --engine-root <dir> and/or --game <project_dir>.";
    }
    return false;
  }

  return true;
}

bool CCookerPipeline::ExecuteSession(
    const SCookerCliOptions& _roOptions,
    SCookSessionStats* _pOutStats,
    std::vector<SCookDiagnostic>* _pvctOutDiagnostics)
{
  const auto oStartTime = std::chrono::steady_clock::now();

  SCookSessionStats oStats{};
  std::vector<SCookDiagnostic> vctLocalDiagnostics;
  std::vector<SCookDiagnostic>& rvctDiags = (_pvctOutDiagnostics != nullptr)
      ? *_pvctOutDiagnostics
      : vctLocalDiagnostics;

  auto fnPushDiag = [&rvctDiags](
      ECookSeverity _eSeverity,
      std::string _sSourceVirt,
      std::string _sTargetId,
      std::string _sMessage)
  {
    SCookDiagnostic oDiag{};
    oDiag.m_eSeverity = _eSeverity;
    oDiag.m_sSourceVirtualPath = std::move(_sSourceVirt);
    oDiag.m_sTargetId = std::move(_sTargetId);
    oDiag.m_sMessage = std::move(_sMessage);
    rvctDiags.push_back(std::move(oDiag));
  };

  auto fnFinalize = [&]() -> bool
  {
    const auto oEndTime = std::chrono::steady_clock::now();
    oStats.m_dElapsedSeconds = std::chrono::duration<double>(oEndTime - oStartTime).count();
    if (_pOutStats != nullptr)
    {
      *_pOutStats = oStats;
    }
    return oStats.m_uFailedCount == 0u;
  };

  // 1. Resolve source roots.
  std::vector<SCookSourceRoot> vctRoots;
  std::string sGameId;
  std::string sRootError;
  if (!ResolveSourceRoots(_roOptions, vctRoots, &sGameId, &sRootError))
  {
    ++oStats.m_uFailedCount;
    fnPushDiag(ECookSeverity::Error, "", "", sRootError);
    return fnFinalize();
  }

  const std::filesystem::path oOutputRoot(
      _roOptions.m_sOutputCookedRoot.empty()
          ? std::string(kDefaultCookedRootDirName)
          : _roOptions.m_sOutputCookedRoot);

  // 2. Discover source files across all roots (game project overrides engine on identical virtual paths).
  std::unordered_map<std::string, SDiscoveredSourceFile> dctDiscovered;
  for (const SCookSourceRoot& roRoot : vctRoots)
  {
    DiscoverFilesUnderRoot(roRoot, oOutputRoot, dctDiscovered);
  }

  std::vector<SDiscoveredSourceFile> vctSources;
  vctSources.reserve(dctDiscovered.size());
  std::unordered_map<std::string, std::string> dctVirtualToPhysical;
  dctVirtualToPhysical.reserve(dctDiscovered.size());

  for (auto& rPair : dctDiscovered)
  {
    dctVirtualToPhysical.emplace(rPair.first, rPair.second.m_sPhysicalPath);
    vctSources.push_back(std::move(rPair.second));
  }

  // Deterministic processing order.
  std::sort(
      vctSources.begin(),
      vctSources.end(),
      [](const SDiscoveredSourceFile& _roA, const SDiscoveredSourceFile& _roB)
      {
        return _roA.m_sNormalizedVirtualPath < _roB.m_sNormalizedVirtualPath;
      });

  oStats.m_uDiscoveredSourceFiles = static_cast<uint32_t>(vctSources.size());

  // 3. Load incremental cook cache manifest (unless --force).
  const std::filesystem::path oCacheFilePath = oOutputRoot / std::string(kDefaultCacheFileName);
  if (_roOptions.m_bForceRebuild)
  {
    m_oCacheManifest.Clear();
  }
  else
  {
    std::error_code oEc;
    if (std::filesystem::is_regular_file(oCacheFilePath, oEc))
    {
      std::string sCacheLoadErr;
      if (!m_oCacheManifest.LoadFromFile(oCacheFilePath.string(), &sCacheLoadErr))
      {
        m_oCacheManifest.Clear();
        fnPushDiag(
            ECookSeverity::Warning,
            "",
            "",
            "Incremental cook cache could not be loaded (" + sCacheLoadErr + "); rebuilding cleanly.");
      }
    }
    else
    {
      m_oCacheManifest.Clear();
    }
  }

  // 4. Plan tasks and filter out up-to-date entries via incremental cache.
  std::vector<SCookTask> vctTasks;

  // 4a. Generic domain pass -> cooked/generic/
  if (_roOptions.m_bCookGeneric)
  {
    const std::string sGenericDomain(kGenericCookedSubdirName);
    std::vector<IGenericAssetCooker::SPlannedGenericOutput> vctPlanned;

    for (const SDiscoveredSourceFile& roSource : vctSources)
    {
      const IGenericAssetCooker* pCooker = m_oRegistry.FindGenericCooker(
          roSource.m_sNormalizedVirtualPath,
          roSource.m_sNormalizedExtension);
      if (pCooker == nullptr)
      {
        continue;
      }

      vctPlanned.clear();
      pCooker->PlanOutputs(
          roSource.m_sNormalizedVirtualPath,
          roSource.m_sNormalizedExtension,
          vctPlanned);

      bool bAllUpToDate = !_roOptions.m_bForceRebuild && !vctPlanned.empty();
      if (bAllUpToDate)
      {
        for (const IGenericAssetCooker::SPlannedGenericOutput& roPlan : vctPlanned)
        {
          const std::string sNormOut = assets::NormalizeAssetPath(roPlan.m_sOutputVirtualPath);
          const std::string sKey = CCookCacheManifest::MakeOutputCacheKey(sGenericDomain, sNormOut);
          const std::filesystem::path oOutPhys = oOutputRoot / sGenericDomain / sNormOut;
          const std::string sOutPhysStr = oOutPhys.string();

          SCookUpToDateQuery oQuery{};
          oQuery.m_svOutputKey = sKey;
          oQuery.m_svSourcePhysicalPath = roSource.m_sPhysicalPath;
          oQuery.m_svOutputPhysicalPath = sOutPhysStr;
          oQuery.m_ePlatformTag = assets::EPlatformTag::Generic;
          oQuery.m_uBinaryTypeId = roPlan.m_uBinaryTypeId;
          oQuery.m_uCurrentSchemaVersion = roPlan.m_uSchemaVersion;
          oQuery.m_uCookerToolVersion = kCookerToolVersion;
          oQuery.m_uTargetOptionsHash = 0ull;
          oQuery.m_bFastTimestampCheck = true;

          if (!m_oCacheManifest.IsEntryUpToDate(oQuery, &dctVirtualToPhysical))
          {
            bAllUpToDate = false;
            break;
          }
        }
      }

      if (bAllUpToDate)
      {
        oStats.m_uGenericSkippedUpToDateCount += static_cast<uint32_t>(vctPlanned.size());
      }
      else
      {
        SCookTask oTask{};
        oTask.m_eDomain = ECookDomain::Generic;
        oTask.m_sDomainOrTargetId = sGenericDomain;
        oTask.m_pSource = &roSource;
        oTask.m_pGenericCooker = pCooker;
        vctTasks.push_back(std::move(oTask));
      }
    }
  }

  // 4b. Platform target passes -> cooked/<target>/
  for (const std::string& rsTargetId : _roOptions.m_vctTargetIds)
  {
    const IPlatformCookerTarget* pTarget = m_oRegistry.FindPlatformTarget(rsTargetId);
    if (pTarget == nullptr)
    {
      ++oStats.m_uFailedCount;
      fnPushDiag(
          ECookSeverity::Error,
          "",
          rsTargetId,
          "Platform target '" + rsTargetId + "' is not registered in CCookerRegistry.");
      continue;
    }

    const std::string sCanonicalTargetId = ToLowerAscii(pTarget->GetTargetId());
    const assets::EPlatformTag ePlatformTag = pTarget->GetPlatformTag();
    const uint64_t uOptionsHash = pTarget->GetTargetOptionsHash();
    std::vector<IPlatformCookerTarget::SPlannedPlatformOutput> vctPlanned;

    for (const SDiscoveredSourceFile& roSource : vctSources)
    {
      if (!pTarget->SupportsPlatformAsset(
              roSource.m_sNormalizedVirtualPath,
              roSource.m_sNormalizedExtension))
      {
        continue;
      }

      vctPlanned.clear();
      pTarget->PlanPlatformOutputs(
          roSource.m_sNormalizedVirtualPath,
          roSource.m_sNormalizedExtension,
          vctPlanned);

      bool bAllUpToDate = !_roOptions.m_bForceRebuild && !vctPlanned.empty();
      if (bAllUpToDate)
      {
        for (const IPlatformCookerTarget::SPlannedPlatformOutput& roPlan : vctPlanned)
        {
          const std::string sNormOut = assets::NormalizeAssetPath(roPlan.m_sOutputVirtualPath);
          const std::string sKey = CCookCacheManifest::MakeOutputCacheKey(sCanonicalTargetId, sNormOut);
          const std::filesystem::path oOutPhys = oOutputRoot / sCanonicalTargetId / sNormOut;
          const std::string sOutPhysStr = oOutPhys.string();

          SCookUpToDateQuery oQuery{};
          oQuery.m_svOutputKey = sKey;
          oQuery.m_svSourcePhysicalPath = roSource.m_sPhysicalPath;
          oQuery.m_svOutputPhysicalPath = sOutPhysStr;
          oQuery.m_ePlatformTag = ePlatformTag;
          oQuery.m_uBinaryTypeId = roPlan.m_uBinaryTypeId;
          oQuery.m_uCurrentSchemaVersion = roPlan.m_uSchemaVersion;
          oQuery.m_uCookerToolVersion = kCookerToolVersion;
          oQuery.m_uTargetOptionsHash = uOptionsHash;
          oQuery.m_bFastTimestampCheck = true;

          if (!m_oCacheManifest.IsEntryUpToDate(oQuery, &dctVirtualToPhysical))
          {
            bAllUpToDate = false;
            break;
          }
        }
      }

      if (bAllUpToDate)
      {
        oStats.m_uPlatformSkippedUpToDateCount += static_cast<uint32_t>(vctPlanned.size());
      }
      else
      {
        SCookTask oTask{};
        oTask.m_eDomain = ECookDomain::PlatformTarget;
        oTask.m_sDomainOrTargetId = sCanonicalTargetId;
        oTask.m_pSource = &roSource;
        oTask.m_pPlatformTarget = pTarget;
        vctTasks.push_back(std::move(oTask));
      }
    }
  }

  // 5. Execute scheduled cook jobs (parallelized via CJobSystem when multiple tasks exist).
  if (!vctTasks.empty())
  {
    std::vector<SCookTaskResult> vctResults(vctTasks.size());
    std::mutex oDirMutex;

    const uint32_t uTaskCount = static_cast<uint32_t>(vctTasks.size());
    const uint32_t uWorkerCount = (_roOptions.m_uWorkerThreads == 0u)
        ? core::jobs::CJobSystem::DefaultWorkerCount()
        : (_roOptions.m_uWorkerThreads > 1u ? (_roOptions.m_uWorkerThreads - 1u) : 0u);

    if (uTaskCount > 1u && uWorkerCount > 0u)
    {
      core::jobs::CJobSystem oJobSystem;
      oJobSystem.Init(std::min(uWorkerCount, uTaskCount - 1u));
      oJobSystem.ParallelFor(
          uTaskCount,
          1u,
          [&](uint32_t _uBegin, uint32_t _uEnd)
          {
            for (uint32_t uIdx = _uBegin; uIdx < _uEnd; ++uIdx)
            {
              ExecuteSingleCookTask(
                  vctTasks[uIdx],
                  _roOptions,
                  oOutputRoot,
                  m_oCodecRegistry,
                  dctVirtualToPhysical,
                  &oDirMutex,
                  vctResults[uIdx]);
            }
          });
      oJobSystem.Shutdown();
    }
    else
    {
      for (uint32_t uIdx = 0u; uIdx < uTaskCount; ++uIdx)
      {
        ExecuteSingleCookTask(
            vctTasks[uIdx],
            _roOptions,
            oOutputRoot,
            m_oCodecRegistry,
            dctVirtualToPhysical,
            nullptr,
            vctResults[uIdx]);
      }
    }

    // 6. Merge results and update incremental cache manifest deterministically.
    for (uint32_t uIdx = 0u; uIdx < uTaskCount; ++uIdx)
    {
      SCookTaskResult& rRes = vctResults[uIdx];
      for (SCookDiagnostic& rDiag : rRes.m_vctDiagnostics)
      {
        rvctDiags.push_back(std::move(rDiag));
      }

      if (!rRes.m_bSucceeded)
      {
        ++oStats.m_uFailedCount;
        continue;
      }

      if (vctTasks[uIdx].m_eDomain == ECookDomain::Generic)
      {
        oStats.m_uGenericCookedCount += rRes.m_uArtifactsEmitted;
      }
      else
      {
        oStats.m_uPlatformCookedCount += rRes.m_uArtifactsEmitted;
      }

      oStats.m_uValidatedArtifactCount += rRes.m_uValidatedCount;
      oStats.m_uTotalOutputBytes += rRes.m_uOutputBytes;

      for (SCookCacheRecord& rRec : rRes.m_vctCacheRecords)
      {
        m_oCacheManifest.UpsertRecord(std::move(rRec));
      }
    }

    // Persist updated cache manifest to cooked/cook_cache.bin.
    std::string sSaveErr;
    if (!m_oCacheManifest.SaveToFile(oCacheFilePath.string(), &sSaveErr))
    {
      ++oStats.m_uFailedCount;
      fnPushDiag(ECookSeverity::Error, "", "", "Failed to save cook_cache.bin: " + sSaveErr);
    }
  }

  // 7. Optional --pack <target> pass (delegated to IPakPackagerHook for F8-03a).
  if (!_roOptions.m_vctPackTargetIds.empty() && oStats.m_uFailedCount == 0u)
  {
    if (m_pPakHook == nullptr)
    {
      ++oStats.m_uFailedCount;
      fnPushDiag(
          ECookSeverity::Error,
          "",
          "",
          "--pack requested but no IPakPackagerHook is registered in CCookerPipeline.");
    }
    else
    {
      const std::string sGenericDir = (oOutputRoot / std::string(kGenericCookedSubdirName)).string();
      const std::string sPakPrefix = sGameId.empty() ? "engine" : sGameId;

      for (const std::string& rsPackTarget : _roOptions.m_vctPackTargetIds)
      {
        const std::string sNormTarget = ToLowerAscii(rsPackTarget);
        const std::string sTargetDir = (oOutputRoot / sNormTarget).string();
        const std::string sPakFilePath = (oOutputRoot / (sPakPrefix + "_" + sNormTarget + ".pak")).string();
        const assets::EPlatformTag eTag = ResolvePlatformTagFromTargetId(m_oRegistry, sNormTarget);

        uint64_t uPakBytes = 0ull;
        std::string sPakErr;
        if (!m_pPakHook->BuildTargetPak(
                sGenericDir,
                sTargetDir,
                sPakFilePath,
                eTag,
                _roOptions.m_sPakCompression,
                &uPakBytes,
                &sPakErr))
        {
          ++oStats.m_uFailedCount;
          fnPushDiag(
              ECookSeverity::Error,
              "",
              sNormTarget,
              sPakErr.empty() ? ("Failed to build .pak for target '" + sNormTarget + "'.") : sPakErr);
        }
        else
        {
          ++oStats.m_uBuiltPakCount;
          oStats.m_uTotalOutputBytes += uPakBytes;
        }
      }
    }
  }

  return fnFinalize();
}

} // namespace cooker
