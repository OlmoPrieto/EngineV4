#pragma once

#include "assets/AssetTypes.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string_view>
#include <type_traits>

namespace assets
{

// ============================================================================
// EngineV4 Standard Binary Asset Container (F8-01a)
// ============================================================================
// Wire-format invariants:
// - Canonical Little-Endian byte ordering across all supported platforms
//   (PC x86_64/ARM64, consoles, Meta Quest/XR, Android, iOS).
// - Fixed 64-byte (1 cache line, alignas(16)) AssetBinaryHeader followed by an
//   optional table of 32-byte named chunks (AssetBinaryChunkEntry) and an
//   explicitly aligned payload region [m_uPayloadOffset .. m_uPayloadOffset + m_uPayloadSize).
// - Zero-filled deterministic alignment padding (never uninitialized memory).
// - Integrity verified via 64-bit XXHash64 over the chunk table + payload bytes.
// ============================================================================

#if defined(__cpp_lib_endian) && __cpp_lib_endian >= 201907L
static_assert(
    std::endian::native == std::endian::little,
    "EngineV4 binary container wire format requires a Little-Endian target or byte-swap layer.");
#elif defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__)
static_assert(
    __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__,
    "EngineV4 binary container wire format requires a Little-Endian target or byte-swap layer.");
#endif

// Deterministic 32-bit persistent asset type identifier (FourCC or FNV-1a32 hash).
// Distinct from runtime monotonic AssetTypeId, which depends on static registration order.
using BinaryAssetTypeId = uint32_t;
inline constexpr BinaryAssetTypeId kInvalidBinaryAssetTypeId = 0u;

[[nodiscard]] constexpr BinaryAssetTypeId MakeFourCC(
    char _c0,
    char _c1,
    char _c2,
    char _c3) noexcept
{
  return static_cast<BinaryAssetTypeId>(static_cast<uint8_t>(_c0)) |
         (static_cast<BinaryAssetTypeId>(static_cast<uint8_t>(_c1)) << 8u) |
         (static_cast<BinaryAssetTypeId>(static_cast<uint8_t>(_c2)) << 16u) |
         (static_cast<BinaryAssetTypeId>(static_cast<uint8_t>(_c3)) << 24u);
}

// Computes a deterministic 32-bit non-zero FNV-1a hash for custom/game binary asset types.
// Sets bit 31 to avoid accidental collisions with printable 7-bit ASCII FourCC codes.
[[nodiscard]] constexpr BinaryAssetTypeId HashBinaryAssetTypeId(std::string_view _svTypeName) noexcept
{
  if (_svTypeName.empty())
  {
    return kInvalidBinaryAssetTypeId;
  }

  uint32_t uHash = 2166136261u;
  for (char cChar : _svTypeName)
  {
    uHash ^= static_cast<uint8_t>(cChar);
    uHash *= 16777619u;
  }

  uHash |= 0x80000000u;
  return (uHash != kInvalidBinaryAssetTypeId) ? uHash : 0x80000001u;
}

// Magic 'EV4B' (0x42345645 in little-endian) and base container specification version.
inline constexpr uint32_t kAssetBinaryMagic = MakeFourCC('E', 'V', '4', 'B');
inline constexpr uint16_t kAssetBinaryContainerVersion = 1u;
inline constexpr uint32_t kDefaultBinaryPayloadAlignment = 16u;
inline constexpr uint32_t kSimdBinaryPayloadAlignment = 64u;
inline constexpr uint32_t kMaxBinaryChunkNameLength = 12u;
inline constexpr uint16_t kMaxBinaryChunksPerContainer = 256u;

// Built-in engine BinaryAssetTypeId FourCC catalog (F8-01b & F8-02b).
inline constexpr BinaryAssetTypeId kBinaryTypeMesh          = MakeFourCC('M', 'S', 'H', 'B'); // .meshb
inline constexpr BinaryAssetTypeId kBinaryTypeSkeleton      = MakeFourCC('S', 'K', 'L', 'B'); // .skelb
inline constexpr BinaryAssetTypeId kBinaryTypeAnimation     = MakeFourCC('A', 'N', 'M', 'B'); // .animb
inline constexpr BinaryAssetTypeId kBinaryTypeMaterial      = MakeFourCC('M', 'A', 'T', 'B'); // .matb
inline constexpr BinaryAssetTypeId kBinaryTypePsy           = MakeFourCC('P', 'S', 'Y', 'B'); // .psyb
inline constexpr BinaryAssetTypeId kBinaryTypeScene         = MakeFourCC('S', 'C', 'N', 'B'); // .sceneb
inline constexpr BinaryAssetTypeId kBinaryTypePrefab        = MakeFourCC('P', 'F', 'B', 'B'); // .prefabb
inline constexpr BinaryAssetTypeId kBinaryTypeUiFont        = MakeFourCC('F', 'N', 'T', 'B'); // .fontb
inline constexpr BinaryAssetTypeId kBinaryTypeAudio         = MakeFourCC('A', 'U', 'D', 'B'); // .audiob
inline constexpr BinaryAssetTypeId kBinaryTypeGameManifest  = MakeFourCC('G', 'M', 'F', 'B'); // game.bin
inline constexpr BinaryAssetTypeId kBinaryTypeInputBindings = MakeFourCC('I', 'N', 'P', 'B'); // .inputb
inline constexpr BinaryAssetTypeId kBinaryTypeTexture       = MakeFourCC('T', 'E', 'X', 'B'); // .texb
inline constexpr BinaryAssetTypeId kBinaryTypeShader        = MakeFourCC('S', 'H', 'D', 'B'); // .shdb

// Extensible target platform tag stored in AssetBinaryHeader and PakHeader.
// Generic (0) denotes platform-independent cooked assets shared across all targets.
// Reserved console profile ranges decouple public headers from proprietary console SDK identifiers.
enum class EPlatformTag : uint16_t
{
  Generic        = 0u,
  PC_Vulkan      = 1u,
  iOS_Metal      = 2u,
  Android_Vulkan = 3u,
  Quest_Vulkan   = 4u,
  MacOS_Metal    = 5u,

  // Reserved console profile slots (e.g. PS5, Xbox Series, Switch2 proprietary cooker plugins).
  Console_Profile0 = 0x0100u,
  Console_Profile1 = 0x0101u,
  Console_Profile2 = 0x0102u,
  Console_Profile3 = 0x0103u,
  Console_Profile4 = 0x0104u,
  Console_Profile5 = 0x0105u,
  Console_Profile6 = 0x0106u,
  Console_Profile7 = 0x0107u,

  // User/plugin custom platform targets start at 0x1000.
  CustomTargetBase = 0x1000u
};

[[nodiscard]] std::string_view PlatformTagToString(EPlatformTag _eTag) noexcept;
[[nodiscard]] bool TryParsePlatformTag(std::string_view _svText, EPlatformTag& _reOutTag) noexcept;

// Returns true when an asset tagged with _eAssetTag may be loaded on _eRuntimePlatform
// (Generic assets are compatible with every runtime target).
[[nodiscard]] constexpr bool IsPlatformTagCompatible(
    EPlatformTag _eAssetTag,
    EPlatformTag _eRuntimePlatform) noexcept
{
  if (_eAssetTag == EPlatformTag::Generic || _eRuntimePlatform == EPlatformTag::Generic)
  {
    return true;
  }
  return _eAssetTag == _eRuntimePlatform;
}

// Bitmask flags stored in AssetBinaryHeader::m_uFlags.
enum class EBinaryContainerFlags : uint16_t
{
  None           = 0u,
  HasChunkTable  = 1u << 0u,
  PayloadAligned = 1u << 1u,
  StreamingTail  = 1u << 2u
};

[[nodiscard]] constexpr uint16_t ToContainerFlagsMask(EBinaryContainerFlags _eFlag) noexcept
{
  return static_cast<uint16_t>(_eFlag);
}

[[nodiscard]] constexpr bool IsPowerOfTwoAlignment(uint64_t _uAlignment) noexcept
{
  return (_uAlignment != 0ull) && ((_uAlignment & (_uAlignment - 1ull)) == 0ull);
}

[[nodiscard]] constexpr uint64_t AlignUpBinaryOffset(uint64_t _uOffset, uint64_t _uAlignment) noexcept
{
  if (_uAlignment <= 1ull)
  {
    return _uOffset;
  }
  return (_uOffset + _uAlignment - 1ull) & ~(_uAlignment - 1ull);
}

// Named section / chunk descriptor (32 bytes POD).
// Allows codecs to append new named chunks in future minor revisions without breaking existing readers:
// readers query chunks by m_acName and skip unknown sections cleanly via m_uOffset + m_uSize.
struct alignas(8) AssetBinaryChunkEntry
{
  char m_acName[kMaxBinaryChunkNameLength]{}; // Null-padded ASCII chunk identifier (e.g. "META", "VERT")
  uint32_t m_uChunkVersion = 1u;              // Per-chunk minor version
  uint64_t m_uOffset = 0ull;                  // Byte offset relative to AssetBinaryHeader::m_uPayloadOffset
  uint64_t m_uSize = 0ull;                    // Unpadded byte size of this chunk's payload

  void SetName(std::string_view _svName) noexcept
  {
    std::memset(m_acName, 0, sizeof(m_acName));
    const size_t uCopyLen =
        (_svName.size() < kMaxBinaryChunkNameLength) ? _svName.size() : kMaxBinaryChunkNameLength;
    if (uCopyLen > 0u)
    {
      std::memcpy(m_acName, _svName.data(), uCopyLen);
    }
  }

  [[nodiscard]] std::string_view GetName() const noexcept
  {
    size_t uLen = 0u;
    while (uLen < kMaxBinaryChunkNameLength && m_acName[uLen] != '\0')
    {
      ++uLen;
    }
    return std::string_view(m_acName, uLen);
  }

  [[nodiscard]] bool MatchesName(std::string_view _svName) const noexcept
  {
    return GetName() == _svName;
  }
};

static_assert(sizeof(AssetBinaryChunkEntry) == 32u, "AssetBinaryChunkEntry must be exactly 32 bytes.");
static_assert(
    std::is_trivially_copyable_v<AssetBinaryChunkEntry>,
    "AssetBinaryChunkEntry must be trivially copyable.");

// Standard 64-byte (1 cache line) binary container header prepended to all cooked EngineV4 assets.
// Checksum invariant: m_uXXHash64 is computed over all bytes following this 64-byte header
// [sizeof(AssetBinaryHeader) .. m_uPayloadOffset + m_uPayloadSize), covering both the optional
// chunk table (and alignment zero-padding) and the payload region.
struct alignas(16) AssetBinaryHeader
{
  uint32_t m_uMagic = kAssetBinaryMagic;                      // [0..3]   'EV4B'
  uint16_t m_uContainerVersion = kAssetBinaryContainerVersion; // [4..5]   Container framing version
  EPlatformTag m_ePlatformTag = EPlatformTag::Generic;        // [6..7]   Target platform tag
  BinaryAssetTypeId m_uAssetTypeId = kInvalidBinaryAssetTypeId; // [8..11]  FourCC or 32-bit type hash
  uint32_t m_uSchemaVersion = 1u;                             // [12..15] Codec payload schema version
  uint32_t m_uAlignment = kDefaultBinaryPayloadAlignment;     // [16..19] Required power-of-two alignment
  uint16_t m_uFlags = 0u;                                     // [20..21] EBinaryContainerFlags bitmask
  uint16_t m_uChunkCount = 0u;                                // [22..23] Optional chunk count
  uint64_t m_uChunkTableOffset = 0ull;                        // [24..31] Absolute offset to chunk table (0 if none)
  uint64_t m_uPayloadOffset = 64ull;                          // [32..39] Aligned absolute offset to payload start
  uint64_t m_uPayloadSize = 0ull;                             // [40..47] Total payload byte size
  uint64_t m_uXXHash64 = 0ull;                                // [48..55] XXHash64 over [64 .. PayloadEnd)
  AssetID m_uSourceAssetId = kInvalidAssetID;                 // [56..63] Optional logical 64-bit AssetID

  [[nodiscard]] constexpr bool HasChunkTable() const noexcept
  {
    return (m_uChunkCount > 0u) &&
           ((m_uFlags & ToContainerFlagsMask(EBinaryContainerFlags::HasChunkTable)) != 0u);
  }

  [[nodiscard]] constexpr uint64_t TotalContainerSize() const noexcept
  {
    return m_uPayloadOffset + m_uPayloadSize;
  }
};

static_assert(sizeof(AssetBinaryHeader) == 64u, "AssetBinaryHeader must be exactly 64 bytes.");
static_assert(alignof(AssetBinaryHeader) == 16u, "AssetBinaryHeader must be 16-byte aligned.");
static_assert(
    std::is_trivially_copyable_v<AssetBinaryHeader>,
    "AssetBinaryHeader must be trivially copyable.");

// Standalone deterministic XXHash64 implementation (zero third-party dependencies).
inline constexpr uint64_t kDefaultXXHash64Seed = 0ull;

class CXXHash64
{
public:
  explicit CXXHash64(uint64_t _uSeed = kDefaultXXHash64Seed) noexcept;

  void Reset(uint64_t _uSeed = kDefaultXXHash64Seed) noexcept;
  void Update(const void* _pData, size_t _uSizeBytes) noexcept;
  [[nodiscard]] uint64_t Digest() const noexcept;

private:
  uint64_t m_auAccumulators[4]{};
  uint64_t m_uSeed = kDefaultXXHash64Seed;
  uint64_t m_uTotalLength = 0ull;
  uint8_t m_auMemBuffer[32]{};
  uint32_t m_uMemSize = 0u;
};

[[nodiscard]] uint64_t ComputeXXHash64(
    const void* _pData,
    size_t _uSizeBytes,
    uint64_t _uSeed = kDefaultXXHash64Seed) noexcept;

// Move-only RAII byte buffer guaranteeing arbitrary power-of-two memory alignment
// (16, 32, 64, or 4096 bytes) via ::operator new(size, std::align_val_t) for zero-copy
// SIMD/GPU payload reads under ASan without redundant reallocations.
class CAlignedByteBuffer
{
public:
  CAlignedByteBuffer() noexcept = default;
  ~CAlignedByteBuffer() noexcept;

  CAlignedByteBuffer(const CAlignedByteBuffer&) = delete;
  CAlignedByteBuffer& operator=(const CAlignedByteBuffer&) = delete;

  CAlignedByteBuffer(CAlignedByteBuffer&& _roOther) noexcept;
  CAlignedByteBuffer& operator=(CAlignedByteBuffer&& _roOther) noexcept;

  // Ensures capacity >= _uCapacityBytes with base alignment >= _uAlignment (power of two).
  // Reuses the existing allocation without reallocating when capacity and alignment already suffice.
  [[nodiscard]] bool Reserve(size_t _uCapacityBytes, size_t _uAlignment = kSimdBinaryPayloadAlignment) noexcept;

  // Resizes logical byte length to _uSizeBytes (allocating if needed). Does not zero existing bytes unless requested.
  [[nodiscard]] bool Resize(
      size_t _uSizeBytes,
      size_t _uAlignment = kSimdBinaryPayloadAlignment,
      bool _bZeroFillNewBytes = false) noexcept;

  void Clear() noexcept
  {
    m_uSize = 0u;
  }

  void Release() noexcept;

  [[nodiscard]] uint8_t* Data() noexcept
  {
    return m_pData;
  }

  [[nodiscard]] const uint8_t* Data() const noexcept
  {
    return m_pData;
  }

  [[nodiscard]] size_t Size() const noexcept
  {
    return m_uSize;
  }

  [[nodiscard]] size_t Capacity() const noexcept
  {
    return m_uCapacity;
  }

  [[nodiscard]] size_t Alignment() const noexcept
  {
    return m_uAlignment;
  }

  [[nodiscard]] bool IsEmpty() const noexcept
  {
    return m_uSize == 0u;
  }

  [[nodiscard]] bool IsAlignedTo(size_t _uRequiredAlignment) const noexcept
  {
    if (_uRequiredAlignment <= 1u)
    {
      return true;
    }
    return (m_pData != nullptr) &&
           ((reinterpret_cast<uintptr_t>(m_pData) & (_uRequiredAlignment - 1u)) == 0u);
  }

private:
  uint8_t* m_pData = nullptr;
  size_t m_uSize = 0u;
  size_t m_uCapacity = 0u;
  size_t m_uAlignment = kSimdBinaryPayloadAlignment;
};

} // namespace assets
