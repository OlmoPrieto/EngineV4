#pragma once

#include "assets/AssetTypes.h"
#include "assets/BinaryContainer.h"
#include "vfs/IVfsMountBackend.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// ============================================================================
// F8-03a — EngineV4 .pak Archive Binary Format, Block Compression & Reader/Builder
// ============================================================================
// Wire-format invariants:
// - Little-Endian framing with 64-byte (1 cache line) PakHeader ('EPAK', v1).
// - O(log N) lock-free lookup via 64-bit FNV-1a normalized virtual path hashes
//   (PakTocEntry[m_uEntryCount] sorted strictly ascending by m_uPathHash64).
// - Zero hash collisions tolerated: CPakArchiveBuilder verifies all normalized
//   paths during packaging and aborts cleanly if two distinct paths ever collide.
// - Per-entry power-of-two alignment (16B/64B/4096B) for uncompressed zero-copy
//   DMA/SIMD reads, plus fast random-access block compression (64 KB blocks,
//   LZ4 or Zstd) enabling streaming Seek() + Read() without full-file extraction.
// - Combines `cooked/generic/` + `cooked/<target>/` into a single platform .pak
//   (target-specific entries take precedence on identical virtual keys).
// ============================================================================

namespace vfs
{

inline constexpr uint32_t kPakMagic = assets::MakeFourCC('E', 'P', 'A', 'K');
inline constexpr uint16_t kPakFormatVersion = 1u;
inline constexpr uint32_t kDefaultPakBlockSizeBytes = 64u * 1024u; // 64 KB random-access blocks
inline constexpr uint32_t kDefaultPakEntryAlignment = 64u;
inline constexpr uint32_t kInvalidPakBlockIndex = 0xFFFFFFFFu;

enum class EPakCompression : uint8_t
{
  None = 0u, // Uncompressed aligned payload (ideal for streaming .audiob / pre-compressed media)
  LZ4  = 1u, // Ultra-fast real-time block decompression
  Zstd = 2u  // High-ratio distribution block compression
};

[[nodiscard]] std::string_view PakCompressionToString(EPakCompression _eCompression) noexcept;
[[nodiscard]] bool TryParsePakCompression(
    std::string_view _svText,
    EPakCompression& _reOutCompression) noexcept;

enum class EPakHeaderFlags : uint32_t
{
  None               = 0u,
  HasPathStringTable = 1u << 0u // Optional diagnostic string table retained for `pak --list` inspection
};

[[nodiscard]] constexpr uint32_t ToPakHeaderFlagsMask(EPakHeaderFlags _eFlag) noexcept
{
  return static_cast<uint32_t>(_eFlag);
}

// 64-byte (1 cache line) .pak archive header at file offset 0.
struct alignas(16) PakHeader
{
  uint32_t m_uMagic = kPakMagic;                                  // [0..3]   'EPAK'
  uint16_t m_uVersion = kPakFormatVersion;                        // [4..5]   Format version (1)
  assets::EPlatformTag m_ePlatformTag = assets::EPlatformTag::Generic; // [6..7]   Target platform tag
  uint32_t m_uFlags = 0u;                                         // [8..11]  EPakHeaderFlags bitmask
  uint32_t m_uBlockSize = kDefaultPakBlockSizeBytes;              // [12..15] Uncompressed block slice size
  uint32_t m_uEntryCount = 0u;                                    // [16..19] Number of sorted PakTocEntry items
  uint32_t m_uTotalBlockCount = 0u;                               // [20..23] Total PakBlockEntry items
  uint64_t m_uTocOffset = 0ull;                                   // [24..31] Absolute offset to PakTocEntry table
  uint64_t m_uBlockTableOffset = 0ull;                            // [32..39] Absolute offset to PakBlockEntry table
  uint64_t m_uStringTableOffset = 0ull;                           // [40..47] Optional virtual path table offset
  uint64_t m_uStringTableSize = 0ull;                             // [48..55] Optional virtual path table byte size
  uint64_t m_uIndexXXHash64 = 0ull;                               // [56..63] XXHash64 over TOC + Block + String tables
};

static_assert(sizeof(PakHeader) == 64u, "PakHeader must be exactly 64 bytes.");
static_assert(alignof(PakHeader) == 16u, "PakHeader must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<PakHeader>, "PakHeader must be trivially copyable.");

// 48-byte Table-of-Contents entry sorted strictly ascending by m_uPathHash64.
struct alignas(8) PakTocEntry
{
  assets::AssetID m_uPathHash64 = assets::kInvalidAssetID; // [0..7]   64-bit FNV-1a normalized virtual path hash
  uint64_t m_uDataOffset = 0ull;                           // [8..15]  Aligned absolute offset to payload / block 0
  uint64_t m_uUncompressedSize = 0ull;                     // [16..23] Logical uncompressed byte size
  uint64_t m_uStoredSize = 0ull;                           // [24..31] Total stored bytes across all blocks in .pak
  uint64_t m_uUncompressedXXHash64 = 0ull;                 // [32..39] XXHash64 checksum of uncompressed payload
  uint32_t m_uFirstBlockIndex = kInvalidPakBlockIndex;     // [40..43] First index into PakBlockEntry table
  uint16_t m_uBlockCount = 0u;                             // [44..45] Number of compressed blocks (0 if None)
  EPakCompression m_eCompression = EPakCompression::None;  // [46]     Block compression codec
  uint8_t m_uAlignmentLog2 = 6u;                           // [47]     Required alignment = (1u << m_uAlignmentLog2)

  [[nodiscard]] constexpr uint32_t RequiredAlignment() const noexcept
  {
    return (m_uAlignmentLog2 < 31u) ? (1u << m_uAlignmentLog2) : 1u;
  }
};

static_assert(sizeof(PakTocEntry) == 48u, "PakTocEntry must be exactly 48 bytes.");
static_assert(std::is_trivially_copyable_v<PakTocEntry>, "PakTocEntry must be trivially copyable.");

// 16-byte random-access compressed block descriptor.
// Note: if an individual 64 KB block is incompressible (compressed >= uncompressed),
// it is stored raw with m_uCompressedSize == m_uUncompressedSize for zero expansion.
struct alignas(8) PakBlockEntry
{
  uint64_t m_uRelativeOffset = 0ull;   // [0..7]   Offset relative to PakTocEntry::m_uDataOffset
  uint32_t m_uCompressedSize = 0u;     // [8..11]  Stored byte count in .pak
  uint32_t m_uUncompressedSize = 0u;   // [12..15] Decompressed byte count (<= PakHeader::m_uBlockSize)
};

static_assert(sizeof(PakBlockEntry) == 16u, "PakBlockEntry must be exactly 16 bytes.");
static_assert(std::is_trivially_copyable_v<PakBlockEntry>, "PakBlockEntry must be trivially copyable.");

// Extensible block compression/decompression functions (built-in LZ4 & Zstd + custom hardware hooks).
[[nodiscard]] bool CompressPakBlock(
    EPakCompression _eCodec,
    const uint8_t* _pSrc,
    uint32_t _uSrcSize,
    std::vector<uint8_t>& _rvctOutCompressed) noexcept;

[[nodiscard]] bool DecompressPakBlock(
    EPakCompression _eCodec,
    const uint8_t* _pCompressedSrc,
    uint32_t _uCompressedSize,
    uint8_t* _pUncompressedDst,
    uint32_t _uExpectedUncompressedSize) noexcept;

// ============================================================================
// CPakArchiveBuilder — Deterministic Platform .pak Packager (`--pack <target>`)
// ============================================================================
struct SPakBuildOptions
{
  assets::EPlatformTag m_ePlatformTag = assets::EPlatformTag::Generic;
  EPakCompression m_eDefaultCompression = EPakCompression::LZ4;
  uint32_t m_uBlockSizeBytes = kDefaultPakBlockSizeBytes;
  uint32_t m_uDefaultAlignment = kDefaultPakEntryAlignment;
  bool m_bStoreUncompressedAudioStreams = true; // Keeps .audiob/.ogg/.mp3/.flac uncompressed for zero-overhead ma_vfs seek
  bool m_bIncludeDebugPathStringTable = true;   // Set false in stripped shipping packages if desired
};

struct SPakBuildStats
{
  uint32_t m_uGenericEntryCount = 0u;
  uint32_t m_uPlatformEntryCount = 0u;
  uint32_t m_uTotalEntryCount = 0u;
  uint32_t m_uCompressedEntryCount = 0u;
  uint32_t m_uUncompressedEntryCount = 0u;
  uint64_t m_uTotalUncompressedBytes = 0ull;
  uint64_t m_uTotalPakFileBytes = 0ull;
};

class CPakArchiveBuilder
{
public:
  CPakArchiveBuilder() = default;
  ~CPakArchiveBuilder() noexcept = default;

  CPakArchiveBuilder(const CPakArchiveBuilder&) = delete;
  CPakArchiveBuilder& operator=(const CPakArchiveBuilder&) = delete;

  void Clear() noexcept;

  // Adds or overrides a virtual file from in-memory bytes. Rejects distinct virtual paths that
  // collide on 64-bit hash; allows platform-target override when normalized paths match identically.
  [[nodiscard]] bool AddMemoryEntry(
      std::string_view _svVirtualPath,
      const uint8_t* _pData,
      size_t _uSizeBytes,
      bool _bAllowOverrideExistingSamePath = true,
      uint32_t _uAlignmentOverride = 0u,
      bool _bForceUncompressed = false,
      std::string* _pOutError = nullptr);

  [[nodiscard]] bool AddDiskFileEntry(
      std::string_view _svVirtualPath,
      std::string_view _svPhysicalFilePath,
      bool _bAllowOverrideExistingSamePath = true,
      uint32_t _uAlignmentOverride = 0u,
      bool _bForceUncompressed = false,
      std::string* _pOutError = nullptr);

  // Recursively scans a cooked directory (e.g. `cooked/generic/` then `cooked/pc-vulkan/`).
  [[nodiscard]] bool AddDirectoryTree(
      std::string_view _svRootDirectoryPath,
      bool _bAllowOverrideExistingSamePath = true,
      uint32_t* _puOutAddedCount = nullptr,
      std::string* _pOutError = nullptr);

  // Writes the finalized .pak archive to _svOutputPakFilePath (or _rvctOutPakBytes for memory tests).
  [[nodiscard]] bool FinalizeToMemory(
      const SPakBuildOptions& _roOptions,
      std::vector<uint8_t>& _rvctOutPakBytes,
      SPakBuildStats* _pOutStats = nullptr,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] bool FinalizeToFile(
      std::string_view _svOutputPakFilePath,
      const SPakBuildOptions& _roOptions,
      SPakBuildStats* _pOutStats = nullptr,
      std::string* _pOutError = nullptr) const;

  // One-shot helper for `engine_cooker --pack <target>` combining `cooked/generic/` + `cooked/<target>/`.
  [[nodiscard]] static bool PackCookedDirectoriesToFile(
      std::string_view _svGenericCookedDir,
      std::string_view _svTargetCookedDir,
      std::string_view _svOutputPakFilePath,
      const SPakBuildOptions& _roOptions,
      SPakBuildStats* _pOutStats = nullptr,
      std::string* _pOutError = nullptr);

private:
  struct SStagedEntry
  {
    std::string m_sNormalizedVirtualPath{};
    std::string m_sSourceDiskPath{};
    std::vector<uint8_t> m_vctInlineBytes{};
    assets::AssetID m_uPathHash64 = assets::kInvalidAssetID;
    uint32_t m_uAlignmentOverride = 0u;
    bool m_bFromDisk = false;
    bool m_bForceUncompressed = false;
    bool m_bIsPlatformOverride = false;
  };

  std::vector<SStagedEntry> m_vctStagedEntries{};
};

// ============================================================================
// CPakArchiveReader — Thread-Safe O(log N) .pak Reader & Block Streamer
// ============================================================================
class CPakArchiveReader : public std::enable_shared_from_this<CPakArchiveReader>
{
public:
  CPakArchiveReader() = default;
  ~CPakArchiveReader() noexcept = default;

  CPakArchiveReader(const CPakArchiveReader&) = delete;
  CPakArchiveReader& operator=(const CPakArchiveReader&) = delete;

  // Opens and validates a .pak from disk, an in-memory buffer, or a platform IVfsReadStream
  // (such as an iOS bundle file or Android/Meta Quest APK/OBB AAsset stream).
  [[nodiscard]] static std::shared_ptr<CPakArchiveReader> OpenFromFile(
      std::string_view _svPakFilePath,
      bool _bVerifyIndexChecksum = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static std::shared_ptr<CPakArchiveReader> OpenFromStream(
      std::unique_ptr<IVfsReadStream> _pBackingStream,
      std::string_view _svDebugName = "stream.pak",
      bool _bVerifyIndexChecksum = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static std::shared_ptr<CPakArchiveReader> OpenFromMemory(
      std::vector<uint8_t> _vctPakBytes,
      std::string_view _svDebugName = "memory.pak",
      bool _bVerifyIndexChecksum = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] const PakHeader& GetHeader() const noexcept
  {
    return m_oHeader;
  }

  [[nodiscard]] std::string_view GetDebugName() const noexcept
  {
    return m_sDebugName;
  }

  [[nodiscard]] uint32_t EntryCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctToc.size());
  }

  // O(log N) binary search over sorted 64-bit path hashes (zero heap allocations).
  [[nodiscard]] const PakTocEntry* FindEntryByHash(assets::AssetID _uPathHash64) const noexcept;
  [[nodiscard]] const PakTocEntry* FindEntry(std::string_view _svVirtualPath) const;

  // Extracts and decompresses a full entry (verifying m_uUncompressedXXHash64 when _bVerifyChecksum == true).
  [[nodiscard]] bool ReadEntryBytes(
      const PakTocEntry& _roEntry,
      std::vector<uint8_t>& _rvctOutBytes,
      bool _bVerifyChecksum = true,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] bool ReadEntryAlignedBytes(
      const PakTocEntry& _roEntry,
      assets::CAlignedByteBuffer& _rOutBuffer,
      size_t _uMinAlignment = assets::kSimdBinaryPayloadAlignment,
      bool _bVerifyChecksum = true,
      std::string* _pOutError = nullptr) const;

  // Reads an arbitrary uncompressed byte slice [_uUncompressedOffset .. +_uBytesToRead)
  // decompressing ONLY the overlapped 64 KB block(s). Powers lock-free audio/mip streaming!
  [[nodiscard]] bool ReadEntrySlice(
      const PakTocEntry& _roEntry,
      uint64_t _uUncompressedOffset,
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) const noexcept;

  // Opens a random-access IVfsReadStream over _roEntry (cloneable for miniaudio streaming).
  [[nodiscard]] std::unique_ptr<IVfsReadStream> OpenEntryStream(
      const PakTocEntry& _roEntry) const noexcept;

  // Optional debug virtual path lookup when EPakHeaderFlags::HasPathStringTable is present.
  [[nodiscard]] std::string_view TryGetDebugPathForEntryIndex(uint32_t _uTocIndex) const noexcept;

private:
  [[nodiscard]] bool InitializeFromPrototypeStream(
      std::unique_ptr<IVfsReadStream> _pStream,
      std::string_view _svDebugName,
      bool _bVerifyIndexChecksum,
      std::string* _pOutError);

  PakHeader m_oHeader{};
  std::string m_sDebugName{};
  std::unique_ptr<IVfsReadStream> m_pPrototypeStream{};
  std::vector<PakTocEntry> m_vctToc{};
  std::vector<PakBlockEntry> m_vctBlocks{};
  std::vector<char> m_vctDebugStrings{};
  std::vector<uint32_t> m_vctDebugStringOffsets{};
};

} // namespace vfs
