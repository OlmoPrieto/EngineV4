#pragma once

#include "assets/AssetTypes.h"
#include "assets/BinaryContainer.h"
#include "cooker/CookerTypes.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace cooker
{

inline constexpr uint32_t kCookCacheFormatVersion = 1u;

// Transitive file dependency tracked for composite assets (e.g. a .psy referencing a cutout texture,
// a .font referencing an atlas, or a .gltf referencing external .bin buffers).
struct SCookDependencyRecord
{
  std::string m_sNormalizedDependencyPath{};
  uint64_t m_uContentXXHash64 = 0ull;
  uint64_t m_uFileSizeBytes = 0ull;
  uint64_t m_uLastWriteTicks = 0ull;
};

// Incremental cache key & output fingerprint for a single cooked artifact (F8-02a).
//
// Invalidation rules (any mismatch forces a deterministic re-cook of ONLY affected entries):
// 1. m_uSourceContentXXHash64 differs from the current source file content hash.
// 2. Any transitive SCookDependencyRecord file is missing or its content hash changed.
// 3. m_uSchemaVersion differs from the active cooker's current SchemaVersion for m_uBinaryTypeId
//    (bumping SchemaVersion on .matb re-cooks ONLY .matb assets, leaving all other types untouched).
// 4. m_uCookerToolVersion or m_uTargetOptionsHash differs from the active tool/target configuration.
// 5. The output file in cooked/generic/ or cooked/<target>/ is missing or its size mismatches.
struct SCookCacheRecord
{
  std::string m_sOutputKey{}; // Domain-qualified key: "<target_or_generic>:<normalized_output_virtual_path>"
  std::string m_sSourceVirtualPath{};
  std::string m_sOutputRelativePath{}; // Relative to cooked root (e.g. "generic/meshes/cube.meshb")
  ECookDomain m_eDomain = ECookDomain::Generic;
  assets::EPlatformTag m_ePlatformTag = assets::EPlatformTag::Generic;
  assets::BinaryAssetTypeId m_uBinaryTypeId = assets::kInvalidBinaryAssetTypeId;
  uint32_t m_uSchemaVersion = 1u;
  uint32_t m_uCookerToolVersion = kCookerToolVersion;
  uint64_t m_uTargetOptionsHash = 0ull;

  uint64_t m_uSourceFileSize = 0ull;
  uint64_t m_uSourceLastWriteTicks = 0ull;
  uint64_t m_uSourceContentXXHash64 = 0ull;

  uint64_t m_uOutputFileSize = 0ull;
  uint64_t m_uOutputContainerXXHash64 = 0ull;

  std::vector<SCookDependencyRecord> m_vctDependencies{};
};

// Query parameters used to test whether a source asset can be skipped in <1s incremental runs.
struct SCookUpToDateQuery
{
  std::string_view m_svOutputKey{};
  std::string_view m_svSourcePhysicalPath{};
  std::string_view m_svOutputPhysicalPath{};
  assets::EPlatformTag m_ePlatformTag = assets::EPlatformTag::Generic;
  assets::BinaryAssetTypeId m_uBinaryTypeId = assets::kInvalidBinaryAssetTypeId;
  uint32_t m_uCurrentSchemaVersion = 1u;
  uint32_t m_uCookerToolVersion = kCookerToolVersion;
  uint64_t m_uTargetOptionsHash = 0ull;
  bool m_bFastTimestampCheck = true; // Reuses cached XXHash64 when size + mtime ticks match identically
};

// Persistent incremental cook cache & dependency manifest stored in `cooked/cook_cache.bin`.
class CCookCacheManifest
{
public:
  CCookCacheManifest() = default;
  ~CCookCacheManifest() noexcept = default;

  CCookCacheManifest(const CCookCacheManifest&) = default;
  CCookCacheManifest& operator=(const CCookCacheManifest&) = default;

  CCookCacheManifest(CCookCacheManifest&&) noexcept = default;
  CCookCacheManifest& operator=(CCookCacheManifest&&) noexcept = default;

  void Clear() noexcept;

  [[nodiscard]] uint32_t EntryCount() const noexcept
  {
    return static_cast<uint32_t>(m_dctRecords.size());
  }

  // Builds a canonical cache key ("generic:meshes/cube.meshb" or "pc-vulkan:textures/albedo.texb").
  [[nodiscard]] static std::string MakeOutputCacheKey(
      std::string_view _svDomainOrTargetId,
      std::string_view _svNormalizedOutputVirtualPath);

  // Computes file metadata + XXHash64 from disk (exception-free).
  [[nodiscard]] static bool HashPhysicalFile(
      std::string_view _svPhysicalPath,
      uint64_t& _ruOutContentHash,
      uint64_t* _puOutFileSize = nullptr,
      uint64_t* _puOutLastWriteTicks = nullptr) noexcept;

  // Returns true iff a matching cache entry exists, source + all transitive dependencies match,
  // SchemaVersion + tool version + platform tag + options hash match, and output file exists on disk.
  [[nodiscard]] bool IsEntryUpToDate(
      const SCookUpToDateQuery& _roQuery,
      const std::unordered_map<std::string, std::string>* _pVirtualToPhysicalLookup = nullptr) const;

  void UpsertRecord(SCookCacheRecord _oRecord);
  bool RemoveRecord(std::string_view _svOutputKey) noexcept;
  [[nodiscard]] const SCookCacheRecord* FindRecord(std::string_view _svOutputKey) const noexcept;

  // Explicitly invalidates all cached entries of a given BinaryAssetTypeId whose recorded
  // SchemaVersion differs from _uExpectedSchemaVersion. Returns number of invalidated entries.
  uint32_t InvalidateMismatchedSchema(
      assets::BinaryAssetTypeId _uBinaryTypeId,
      uint32_t _uExpectedSchemaVersion) noexcept;

  // Binary persistence using standard CBinaryWriter / CBinaryReader framing.
  [[nodiscard]] bool LoadFromFile(
      std::string_view _svCacheFilePath,
      std::string* _pOutError = nullptr);

  [[nodiscard]] bool SaveToFile(
      std::string_view _svCacheFilePath,
      std::string* _pOutError = nullptr) const;

private:
  std::unordered_map<std::string, SCookCacheRecord> m_dctRecords{};
};

} // namespace cooker
