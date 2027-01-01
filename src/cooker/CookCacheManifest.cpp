#include "cooker/CookCacheManifest.h"

#include "assets/BinaryStream.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace cooker
{
namespace
{

constexpr assets::BinaryAssetTypeId kBinaryTypeCookCache = assets::MakeFourCC('C', 'K', 'C', 'H');
constexpr std::string_view kChunkCacheRecords = "RECS";
constexpr uint32_t kMaxCacheRecords = 1u << 20u;
constexpr uint32_t kMaxDependenciesPerRecord = 4096u;

[[nodiscard]] std::string NormalizeDomainId(std::string_view _svDomainOrTargetId)
{
  std::string sOut;
  sOut.reserve(_svDomainOrTargetId.size());
  for (char cCh : _svDomainOrTargetId)
  {
    if (!std::isspace(static_cast<unsigned char>(cCh)))
    {
      sOut.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(cCh))));
    }
  }
  return sOut;
}

[[nodiscard]] bool QueryFileMeta(
    std::string_view _svPhysicalPath,
    uint64_t& _ruOutFileSize,
    uint64_t& _ruOutLastWriteTicks) noexcept
{
  if (_svPhysicalPath.empty())
  {
    return false;
  }

  std::error_code oEc;
  const std::filesystem::path oPath(_svPhysicalPath);
  const std::filesystem::file_status oStatus = std::filesystem::status(oPath, oEc);
  if (oEc || !std::filesystem::is_regular_file(oStatus))
  {
    return false;
  }

  const uintmax_t uSize = std::filesystem::file_size(oPath, oEc);
  if (oEc)
  {
    return false;
  }

  const std::filesystem::file_time_type oWriteTime = std::filesystem::last_write_time(oPath, oEc);
  if (oEc)
  {
    return false;
  }

  const auto oDuration = std::chrono::duration_cast<std::chrono::nanoseconds>(oWriteTime.time_since_epoch());
  _ruOutFileSize = static_cast<uint64_t>(uSize);
  _ruOutLastWriteTicks = static_cast<uint64_t>(oDuration.count());
  return true;
}

[[nodiscard]] bool VerifyFileMatchesRecord(
    std::string_view _svPhysicalPath,
    uint64_t _uExpectedSize,
    uint64_t _uExpectedLastWriteTicks,
    uint64_t _uExpectedContentHash,
    bool _bFastTimestampCheck) noexcept
{
  uint64_t uCurrentSize = 0ull;
  uint64_t uCurrentTicks = 0ull;
  if (!QueryFileMeta(_svPhysicalPath, uCurrentSize, uCurrentTicks))
  {
    return false;
  }

  if (uCurrentSize != _uExpectedSize)
  {
    return false;
  }

  if (_bFastTimestampCheck && uCurrentTicks == _uExpectedLastWriteTicks)
  {
    return true;
  }

  uint64_t uCurrentHash = 0ull;
  if (!CCookCacheManifest::HashPhysicalFile(_svPhysicalPath, uCurrentHash, &uCurrentSize, nullptr))
  {
    return false;
  }

  return (uCurrentSize == _uExpectedSize) && (uCurrentHash == _uExpectedContentHash);
}

[[nodiscard]] bool ReadWholeFile(
    std::string_view _svFilePath,
    std::vector<uint8_t>& _rvctOutBytes) noexcept
{
  _rvctOutBytes.clear();
  if (_svFilePath.empty())
  {
    return false;
  }

  const std::string sPath(_svFilePath);
  std::FILE* pFile = std::fopen(sPath.c_str(), "rb");
  if (pFile == nullptr)
  {
    return false;
  }

  if (std::fseek(pFile, 0, SEEK_END) != 0)
  {
    std::fclose(pFile);
    return false;
  }

  const long lSize = std::ftell(pFile);
  if (lSize < 0)
  {
    std::fclose(pFile);
    return false;
  }

  if (std::fseek(pFile, 0, SEEK_SET) != 0)
  {
    std::fclose(pFile);
    return false;
  }

  _rvctOutBytes.resize(static_cast<size_t>(lSize));
  if (lSize > 0)
  {
    const size_t uRead = std::fread(_rvctOutBytes.data(), 1u, static_cast<size_t>(lSize), pFile);
    if (uRead != static_cast<size_t>(lSize))
    {
      std::fclose(pFile);
      _rvctOutBytes.clear();
      return false;
    }
  }

  std::fclose(pFile);
  return true;
}

[[nodiscard]] bool WriteWholeFileAtomic(
    std::string_view _svFilePath,
    const uint8_t* _pData,
    size_t _uSizeBytes,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Cache file path is empty.";
    }
    return false;
  }

  const std::filesystem::path oTargetPath(_svFilePath);
  std::error_code oEc;
  if (oTargetPath.has_parent_path())
  {
    std::filesystem::create_directories(oTargetPath.parent_path(), oEc);
    if (oEc)
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Failed to create parent directory for cache file: " + oTargetPath.string();
      }
      return false;
    }
  }

  const std::string sTempPath = oTargetPath.string() + ".tmp";
  std::FILE* pFile = std::fopen(sTempPath.c_str(), "wb");
  if (pFile == nullptr)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to open temporary cache file for writing: " + sTempPath;
    }
    return false;
  }

  if (_uSizeBytes > 0u)
  {
    const size_t uWritten = std::fwrite(_pData, 1u, _uSizeBytes, pFile);
    if (uWritten != _uSizeBytes)
    {
      std::fclose(pFile);
      std::filesystem::remove(sTempPath, oEc);
      if (_pOutError != nullptr)
      {
        *_pOutError = "Short write while saving cache file: " + sTempPath;
      }
      return false;
    }
  }

  if (std::fclose(pFile) != 0)
  {
    std::filesystem::remove(sTempPath, oEc);
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to flush temporary cache file: " + sTempPath;
    }
    return false;
  }

  std::filesystem::rename(sTempPath, oTargetPath, oEc);
  if (oEc)
  {
    // On some filesystems (e.g. Windows), rename over an existing file can fail; remove and retry.
    std::error_code oRemoveEc;
    std::filesystem::remove(oTargetPath, oRemoveEc);
    oEc.clear();
    std::filesystem::rename(sTempPath, oTargetPath, oEc);
    if (oEc)
    {
      std::filesystem::remove(sTempPath, oRemoveEc);
      if (_pOutError != nullptr)
      {
        *_pOutError = "Failed to move cache file into place: " + oTargetPath.string();
      }
      return false;
    }
  }

  return true;
}

} // namespace

void CCookCacheManifest::Clear() noexcept
{
  m_dctRecords.clear();
}

std::string CCookCacheManifest::MakeOutputCacheKey(
    std::string_view _svDomainOrTargetId,
    std::string_view _svNormalizedOutputVirtualPath)
{
  const std::string sDomain = NormalizeDomainId(_svDomainOrTargetId);
  const std::string sNormalizedPath = assets::NormalizeAssetPath(_svNormalizedOutputVirtualPath);

  std::string sKey;
  sKey.reserve(sDomain.size() + 1u + sNormalizedPath.size());
  sKey.append(sDomain);
  sKey.push_back(':');
  sKey.append(sNormalizedPath);
  return sKey;
}

bool CCookCacheManifest::HashPhysicalFile(
    std::string_view _svPhysicalPath,
    uint64_t& _ruOutContentHash,
    uint64_t* _puOutFileSize,
    uint64_t* _puOutLastWriteTicks) noexcept
{
  uint64_t uFileSize = 0ull;
  uint64_t uWriteTicks = 0ull;
  if (!QueryFileMeta(_svPhysicalPath, uFileSize, uWriteTicks))
  {
    return false;
  }

  const std::string sPath(_svPhysicalPath);
  std::FILE* pFile = std::fopen(sPath.c_str(), "rb");
  if (pFile == nullptr)
  {
    return false;
  }

  assets::CXXHash64 oHasher;
  std::array<uint8_t, 65536u> auBuffer{};
  uint64_t uTotalRead = 0ull;

  for (;;)
  {
    const size_t uRead = std::fread(auBuffer.data(), 1u, auBuffer.size(), pFile);
    if (uRead > 0u)
    {
      oHasher.Update(auBuffer.data(), uRead);
      uTotalRead += static_cast<uint64_t>(uRead);
    }
    if (uRead < auBuffer.size())
    {
      if (std::ferror(pFile) != 0)
      {
        std::fclose(pFile);
        return false;
      }
      break;
    }
  }

  std::fclose(pFile);

  _ruOutContentHash = oHasher.Digest();
  if (_puOutFileSize != nullptr)
  {
    *_puOutFileSize = uTotalRead;
  }
  if (_puOutLastWriteTicks != nullptr)
  {
    *_puOutLastWriteTicks = uWriteTicks;
  }
  return true;
}

bool CCookCacheManifest::IsEntryUpToDate(
    const SCookUpToDateQuery& _roQuery,
    const std::unordered_map<std::string, std::string>* _pVirtualToPhysicalLookup) const
{
  const SCookCacheRecord* pRecord = FindRecord(_roQuery.m_svOutputKey);
  if (pRecord == nullptr)
  {
    return false;
  }

  if (pRecord->m_ePlatformTag != _roQuery.m_ePlatformTag ||
      pRecord->m_uBinaryTypeId != _roQuery.m_uBinaryTypeId ||
      pRecord->m_uSchemaVersion != _roQuery.m_uCurrentSchemaVersion ||
      pRecord->m_uCookerToolVersion != _roQuery.m_uCookerToolVersion ||
      pRecord->m_uTargetOptionsHash != _roQuery.m_uTargetOptionsHash)
  {
    return false;
  }

  // Output artifact must still exist on disk with the recorded byte size.
  uint64_t uOutputSize = 0ull;
  uint64_t uOutputTicks = 0ull;
  if (!QueryFileMeta(_roQuery.m_svOutputPhysicalPath, uOutputSize, uOutputTicks))
  {
    return false;
  }
  if (uOutputSize != pRecord->m_uOutputFileSize)
  {
    return false;
  }

  // Verify source file matches recorded size/timestamp/content hash.
  if (!VerifyFileMatchesRecord(
          _roQuery.m_svSourcePhysicalPath,
          pRecord->m_uSourceFileSize,
          pRecord->m_uSourceLastWriteTicks,
          pRecord->m_uSourceContentXXHash64,
          _roQuery.m_bFastTimestampCheck))
  {
    return false;
  }

  // Verify all transitive dependencies are still present and unmodified.
  for (const SCookDependencyRecord& roDep : pRecord->m_vctDependencies)
  {
    std::string_view svDepPhysicalPath;
    if (_pVirtualToPhysicalLookup != nullptr)
    {
      const auto itFound = _pVirtualToPhysicalLookup->find(roDep.m_sNormalizedDependencyPath);
      if (itFound != _pVirtualToPhysicalLookup->end())
      {
        svDepPhysicalPath = itFound->second;
      }
    }

    if (svDepPhysicalPath.empty())
    {
      svDepPhysicalPath = roDep.m_sNormalizedDependencyPath;
    }

    if (!VerifyFileMatchesRecord(
            svDepPhysicalPath,
            roDep.m_uFileSizeBytes,
            roDep.m_uLastWriteTicks,
            roDep.m_uContentXXHash64,
            _roQuery.m_bFastTimestampCheck))
    {
      return false;
    }
  }

  return true;
}

void CCookCacheManifest::UpsertRecord(SCookCacheRecord _oRecord)
{
  if (_oRecord.m_sOutputKey.empty())
  {
    return;
  }
  std::string sKey = _oRecord.m_sOutputKey;
  m_dctRecords.insert_or_assign(std::move(sKey), std::move(_oRecord));
}

bool CCookCacheManifest::RemoveRecord(std::string_view _svOutputKey) noexcept
{
  const auto itFound = m_dctRecords.find(std::string(_svOutputKey));
  if (itFound == m_dctRecords.end())
  {
    return false;
  }
  m_dctRecords.erase(itFound);
  return true;
}

const SCookCacheRecord* CCookCacheManifest::FindRecord(std::string_view _svOutputKey) const noexcept
{
  const auto itFound = m_dctRecords.find(std::string(_svOutputKey));
  if (itFound == m_dctRecords.end())
  {
    return nullptr;
  }
  return &itFound->second;
}

uint32_t CCookCacheManifest::InvalidateMismatchedSchema(
    assets::BinaryAssetTypeId _uBinaryTypeId,
    uint32_t _uExpectedSchemaVersion) noexcept
{
  uint32_t uInvalidated = 0u;
  for (auto it = m_dctRecords.begin(); it != m_dctRecords.end();)
  {
    if (it->second.m_uBinaryTypeId == _uBinaryTypeId &&
        it->second.m_uSchemaVersion != _uExpectedSchemaVersion)
    {
      it = m_dctRecords.erase(it);
      ++uInvalidated;
    }
    else
    {
      ++it;
    }
  }
  return uInvalidated;
}

bool CCookCacheManifest::LoadFromFile(
    std::string_view _svCacheFilePath,
    std::string* _pOutError)
{
  std::vector<uint8_t> vctBytes;
  if (!ReadWholeFile(_svCacheFilePath, vctBytes))
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Unable to read cook cache file: " + std::string(_svCacheFilePath);
    }
    return false;
  }

  assets::CBinaryReader oReader(vctBytes);
  assets::AssetBinaryHeader oHeader{};
  if (!oReader.OpenContainer(oHeader, /*_bVerifyChecksum=*/true, /*_bRequireAlignedBasePointer=*/false))
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Corrupt or invalid cook cache container: " +
          std::string(assets::BinaryErrorToString(oReader.GetError()));
    }
    return false;
  }

  if (oHeader.m_uAssetTypeId != kBinaryTypeCookCache ||
      oHeader.m_uSchemaVersion != kCookCacheFormatVersion)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Cook cache file has incompatible type or format version.";
    }
    return false;
  }

  assets::CBinaryReader oChunkReader;
  if (!oReader.OpenChunkReader(kChunkCacheRecords, oChunkReader))
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Cook cache container missing RECS chunk.";
    }
    return false;
  }

  uint32_t uRecordCount = 0u;
  if (!oChunkReader.ReadU32(uRecordCount) || uRecordCount > kMaxCacheRecords)
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Cook cache record count is corrupt or out of bounds.";
    }
    return false;
  }

  std::unordered_map<std::string, SCookCacheRecord> dctLoaded;
  dctLoaded.reserve(uRecordCount);

  for (uint32_t uIdx = 0u; uIdx < uRecordCount; ++uIdx)
  {
    SCookCacheRecord oRec{};
    uint8_t uDomain = 0u;
    uint16_t uPlatformTag = 0u;
    uint32_t uDepCount = 0u;

    const bool bHeaderOk =
        oChunkReader.ReadString(oRec.m_sOutputKey) &&
        oChunkReader.ReadString(oRec.m_sSourceVirtualPath) &&
        oChunkReader.ReadString(oRec.m_sOutputRelativePath) &&
        oChunkReader.ReadU8(uDomain) &&
        oChunkReader.ReadU16(uPlatformTag) &&
        oChunkReader.ReadU32(oRec.m_uBinaryTypeId) &&
        oChunkReader.ReadU32(oRec.m_uSchemaVersion) &&
        oChunkReader.ReadU32(oRec.m_uCookerToolVersion) &&
        oChunkReader.ReadU64(oRec.m_uTargetOptionsHash) &&
        oChunkReader.ReadU64(oRec.m_uSourceFileSize) &&
        oChunkReader.ReadU64(oRec.m_uSourceLastWriteTicks) &&
        oChunkReader.ReadU64(oRec.m_uSourceContentXXHash64) &&
        oChunkReader.ReadU64(oRec.m_uOutputFileSize) &&
        oChunkReader.ReadU64(oRec.m_uOutputContainerXXHash64) &&
        oChunkReader.ReadU32(uDepCount);

    if (!bHeaderOk || uDepCount > kMaxDependenciesPerRecord)
    {
      if (_pOutError != nullptr)
      {
        *_pOutError = "Malformed record in cook cache file.";
      }
      return false;
    }

    oRec.m_eDomain = static_cast<ECookDomain>(uDomain);
    oRec.m_ePlatformTag = static_cast<assets::EPlatformTag>(uPlatformTag);
    oRec.m_vctDependencies.reserve(uDepCount);

    for (uint32_t uDep = 0u; uDep < uDepCount; ++uDep)
    {
      SCookDependencyRecord oDep{};
      const bool bDepOk =
          oChunkReader.ReadString(oDep.m_sNormalizedDependencyPath) &&
          oChunkReader.ReadU64(oDep.m_uContentXXHash64) &&
          oChunkReader.ReadU64(oDep.m_uFileSizeBytes) &&
          oChunkReader.ReadU64(oDep.m_uLastWriteTicks);
      if (!bDepOk)
      {
        if (_pOutError != nullptr)
        {
          *_pOutError = "Malformed dependency entry in cook cache file.";
        }
        return false;
      }
      oRec.m_vctDependencies.push_back(std::move(oDep));
    }

    if (!oRec.m_sOutputKey.empty())
    {
      std::string sKey = oRec.m_sOutputKey;
      dctLoaded.insert_or_assign(std::move(sKey), std::move(oRec));
    }
  }

  m_dctRecords = std::move(dctLoaded);
  return true;
}

bool CCookCacheManifest::SaveToFile(
    std::string_view _svCacheFilePath,
    std::string* _pOutError) const
{
  // Sort records deterministically by key for bit-exact reproducible cache files.
  std::vector<const SCookCacheRecord*> vctSorted;
  vctSorted.reserve(m_dctRecords.size());
  for (const auto& rPair : m_dctRecords)
  {
    vctSorted.push_back(&rPair.second);
  }
  std::sort(
      vctSorted.begin(),
      vctSorted.end(),
      [](const SCookCacheRecord* _pA, const SCookCacheRecord* _pB)
      {
        return _pA->m_sOutputKey < _pB->m_sOutputKey;
      });

  assets::CBinaryWriter oWriter;
  if (!oWriter.BeginContainer(
          kBinaryTypeCookCache,
          kCookCacheFormatVersion,
          assets::EPlatformTag::Generic,
          assets::kDefaultBinaryPayloadAlignment,
          /*_uMaxChunks=*/1u) ||
      !oWriter.BeginChunk(kChunkCacheRecords))
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to begin binary container for cook cache.";
    }
    return false;
  }

  bool bOk = oWriter.WriteU32(static_cast<uint32_t>(vctSorted.size()));
  for (const SCookCacheRecord* pRec : vctSorted)
  {
    if (!bOk)
    {
      break;
    }

    bOk =
        oWriter.WriteString(pRec->m_sOutputKey) &&
        oWriter.WriteString(pRec->m_sSourceVirtualPath) &&
        oWriter.WriteString(pRec->m_sOutputRelativePath) &&
        oWriter.WriteU8(static_cast<uint8_t>(pRec->m_eDomain)) &&
        oWriter.WriteU16(static_cast<uint16_t>(pRec->m_ePlatformTag)) &&
        oWriter.WriteU32(pRec->m_uBinaryTypeId) &&
        oWriter.WriteU32(pRec->m_uSchemaVersion) &&
        oWriter.WriteU32(pRec->m_uCookerToolVersion) &&
        oWriter.WriteU64(pRec->m_uTargetOptionsHash) &&
        oWriter.WriteU64(pRec->m_uSourceFileSize) &&
        oWriter.WriteU64(pRec->m_uSourceLastWriteTicks) &&
        oWriter.WriteU64(pRec->m_uSourceContentXXHash64) &&
        oWriter.WriteU64(pRec->m_uOutputFileSize) &&
        oWriter.WriteU64(pRec->m_uOutputContainerXXHash64) &&
        oWriter.WriteU32(static_cast<uint32_t>(pRec->m_vctDependencies.size()));

    for (const SCookDependencyRecord& roDep : pRec->m_vctDependencies)
    {
      if (!bOk)
      {
        break;
      }
      bOk =
          oWriter.WriteString(roDep.m_sNormalizedDependencyPath) &&
          oWriter.WriteU64(roDep.m_uContentXXHash64) &&
          oWriter.WriteU64(roDep.m_uFileSizeBytes) &&
          oWriter.WriteU64(roDep.m_uLastWriteTicks);
    }
  }

  if (!bOk || !oWriter.EndChunk() || !oWriter.FinalizeContainer())
  {
    if (_pOutError != nullptr)
    {
      *_pOutError = "Failed to serialize cook cache container: " +
          std::string(assets::BinaryErrorToString(oWriter.GetError()));
    }
    return false;
  }

  return WriteWholeFileAtomic(_svCacheFilePath, oWriter.Data(), oWriter.Size(), _pOutError);
}

} // namespace cooker
