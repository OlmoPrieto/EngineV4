#pragma once

#include "assets/BinaryContainer.h"
#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace assets
{

// Safety upper bound on single string deserialization length to reject corrupt lengths cleanly without OOM.
inline constexpr uint32_t kMaxBinaryStringBytes = 16u * 1024u * 1024u;

// Explicit error codes returned by CBinaryWriter, CBinaryReader, and CAssetCodecRegistry (zero exceptions).
enum class EBinaryError : uint8_t
{
  None = 0u,
  NullBuffer,
  BufferTooSmall,
  UnexpectedEof,
  AlignmentFault,
  InvalidMagic,
  UnsupportedContainerVersion,
  AssetTypeMismatch,
  UnsupportedSchemaVersion,
  PlatformMismatch,
  ChecksumMismatch,
  InvalidChunkTable,
  ChunkNotFound,
  ChunkLimitExceeded,
  StringTooLong,
  CodecNotRegistered,
  MalformedPayload,
  IoFailure
};

[[nodiscard]] std::string_view BinaryErrorToString(EBinaryError _eError) noexcept;

// ============================================================================
// CBinaryWriter — Deterministic Little-Endian Binary Container & Payload Writer
// ============================================================================
// Supports writing either into an owned internal std::vector<uint8_t> or into a
// caller-supplied reusable scratch std::vector<uint8_t> so batch cooking and
// round-trip tests perform zero unnecessary heap allocations.
class CBinaryWriter
{
public:
  CBinaryWriter() noexcept;
  explicit CBinaryWriter(std::vector<uint8_t>& _rvctExternalBuffer) noexcept;
  ~CBinaryWriter() noexcept = default;

  CBinaryWriter(const CBinaryWriter&) = delete;
  CBinaryWriter& operator=(const CBinaryWriter&) = delete;

  CBinaryWriter(CBinaryWriter&&) noexcept = delete;
  CBinaryWriter& operator=(CBinaryWriter&&) noexcept = delete;

  // Binds an external vector as the active output sink and clears its size while preserving capacity.
  void AttachExternalBuffer(std::vector<uint8_t>& _rvctExternalBuffer) noexcept;

  // Clears written size to 0 while keeping underlying buffer capacity intact for reuse.
  void Reset() noexcept;
  void Reserve(size_t _uCapacityBytes);

  // Begins framing a standard 64-byte AssetBinaryHeader + optional pre-allocated chunk table
  // of _uMaxChunks entries, aligning the payload start to _uAlignment.
  bool BeginContainer(
      BinaryAssetTypeId _uAssetTypeId,
      uint32_t _uSchemaVersion,
      EPlatformTag _ePlatformTag = EPlatformTag::Generic,
      uint32_t _uAlignment = kDefaultBinaryPayloadAlignment,
      uint16_t _uMaxChunks = 0u,
      AssetID _uSourceAssetId = kInvalidAssetID,
      uint16_t _uExtraFlags = 0u);

  // Opens a named chunk inside the active container (aligning its start relative to m_uPayloadOffset).
  bool BeginChunk(
      std::string_view _svChunkName,
      uint32_t _uChunkAlignment = kDefaultBinaryPayloadAlignment,
      uint32_t _uChunkVersion = 1u);

  // Closes the currently open chunk and records its final unpadded byte size in the chunk table.
  bool EndChunk() noexcept;

  // Finalizes any open chunk, computes m_uPayloadSize and m_uXXHash64 over [64 .. End),
  // and patches the 64-byte AssetBinaryHeader at offset 0.
  [[nodiscard]] bool FinalizeContainer() noexcept;

  // Pads the write cursor up to _uAlignment (power of two) using deterministic zero bytes.
  bool AlignTo(size_t _uAlignment);

  // Pads the write cursor relative to the active container's m_uPayloadOffset.
  bool AlignPayloadTo(size_t _uAlignment);

  // Raw and typed Little-Endian primitive writers.
  bool WriteBytes(const void* _pSrc, size_t _uByteCount);
  bool WriteU8(uint8_t _uValue);
  bool WriteU16(uint16_t _uValue);
  bool WriteU32(uint32_t _uValue);
  bool WriteU64(uint64_t _uValue);
  bool WriteI8(int8_t _iValue);
  bool WriteI16(int16_t _iValue);
  bool WriteI32(int32_t _iValue);
  bool WriteI64(int64_t _iValue);
  bool WriteF32(float _fValue);
  bool WriteF64(double _dValue);
  bool WriteBool(bool _bValue);

  // Length-prefixed UTF-8 string (uint32_t byteLength + raw UTF-8 bytes, no trailing null required).
  bool WriteString(std::string_view _svText);

  // Engine math types (deterministic component-order floats).
  bool WriteVec2(const core::math::Vec2& _rv2Value);
  bool WriteVec3(const core::math::Vec3& _rv3Value);
  bool WriteVec4(const core::math::Vec4& _rv4Value);
  bool WriteQuat(const core::math::Quat& _rqValue);
  bool WriteMat4(const core::math::Mat4& _rm4Value);
  bool WriteAABB(const core::math::AABB& _roBounds);

  // Bulk aligned POD array writer (aligns payload cursor to _uAlignment before copying).
  template <typename TPod>
  bool WritePodArray(
      const TPod* _pItems,
      uint32_t _uCount,
      size_t _uAlignment = alignof(TPod))
  {
    static_assert(
        std::is_trivially_copyable_v<TPod>,
        "CBinaryWriter::WritePodArray requires a trivially copyable POD element type.");
    if (_uCount == 0u)
    {
      return true;
    }
    if (_pItems == nullptr)
    {
      m_eError = EBinaryError::NullBuffer;
      return false;
    }
    if (!AlignPayloadTo(_uAlignment))
    {
      return false;
    }
    return WriteBytes(_pItems, static_cast<size_t>(_uCount) * sizeof(TPod));
  }

  // Patches a previously reserved uint32_t / uint64_t at _uAbsoluteOffset without moving the end cursor.
  bool PatchU32(size_t _uAbsoluteOffset, uint32_t _uValue) noexcept;
  bool PatchU64(size_t _uAbsoluteOffset, uint64_t _uValue) noexcept;

  [[nodiscard]] const uint8_t* Data() const noexcept
  {
    return m_pActiveBuffer->data();
  }

  [[nodiscard]] size_t Size() const noexcept
  {
    return m_pActiveBuffer->size();
  }

  [[nodiscard]] uint64_t PayloadOffset() const noexcept
  {
    return m_oActiveHeader.m_uPayloadOffset;
  }

  [[nodiscard]] const std::vector<uint8_t>& Buffer() const noexcept
  {
    return *m_pActiveBuffer;
  }

  [[nodiscard]] EBinaryError GetError() const noexcept
  {
    return m_eError;
  }

  [[nodiscard]] bool HasError() const noexcept
  {
    return m_eError != EBinaryError::None;
  }

private:
  std::vector<uint8_t> m_vctOwnedBuffer{};
  std::vector<uint8_t>* m_pActiveBuffer = nullptr;
  AssetBinaryHeader m_oActiveHeader{};
  uint16_t m_uReservedChunks = 0u;
  uint16_t m_uWrittenChunks = 0u;
  int32_t m_iOpenChunkIndex = -1;
  bool m_bContainerActive = false;
  EBinaryError m_eError = EBinaryError::None;
};

// ============================================================================
// CBinaryReader — Bounds-Checked Zero-Copy Little-Endian Binary Reader
// ============================================================================
class CBinaryReader
{
public:
  CBinaryReader() noexcept = default;
  CBinaryReader(const uint8_t* _pData, size_t _uSizeBytes) noexcept;
  explicit CBinaryReader(const CAlignedByteBuffer& _roAlignedBuffer) noexcept;
  explicit CBinaryReader(const std::vector<uint8_t>& _rvctBuffer) noexcept;

  void Reset(const uint8_t* _pData, size_t _uSizeBytes) noexcept;

  // Parses and validates the 64-byte AssetBinaryHeader, optional chunk table bounds,
  // optional base-pointer alignment, and XXHash64 checksum, positioning the cursor at m_uPayloadOffset.
  [[nodiscard]] bool OpenContainer(
      AssetBinaryHeader& _rOutHeader,
      bool _bVerifyChecksum = true,
      bool _bRequireAlignedBasePointer = false) noexcept;

  // Optional chunk table inspection (valid after OpenContainer succeeds).
  [[nodiscard]] uint16_t GetChunkCount() const noexcept
  {
    return m_uChunkCount;
  }

  [[nodiscard]] const AssetBinaryChunkEntry* GetChunkEntry(uint16_t _uIndex) const noexcept;
  [[nodiscard]] const AssetBinaryChunkEntry* FindChunk(std::string_view _svChunkName) const noexcept;
  [[nodiscard]] bool HasChunk(std::string_view _svChunkName) const noexcept
  {
    return FindChunk(_svChunkName) != nullptr;
  }

  // Moves the main cursor to the beginning of _svChunkName.
  [[nodiscard]] bool SeekToChunk(
      std::string_view _svChunkName,
      uint64_t* _puOutChunkSize = nullptr) noexcept;

  // Creates an isolated sub-reader strictly bounded to [_svChunkName.offset, offset + size)
  // so reading inside a chunk can never overrun into subsequent chunks.
  [[nodiscard]] bool OpenChunkReader(
      std::string_view _svChunkName,
      CBinaryReader& _rOutChunkReader,
      uint32_t* _puOutChunkVersion = nullptr) const noexcept;

  // Cursor control & alignment.
  [[nodiscard]] bool SeekAbsolute(size_t _uAbsoluteOffset) noexcept;
  [[nodiscard]] bool Skip(size_t _uByteCount) noexcept;
  [[nodiscard]] bool AlignTo(size_t _uAlignment) noexcept;
  [[nodiscard]] bool AlignPayloadTo(size_t _uAlignment) noexcept;

  // Raw and typed Little-Endian primitive readers (sticky error state on EOF/bounds failure).
  [[nodiscard]] bool ReadBytes(void* _pDst, size_t _uByteCount) noexcept;
  [[nodiscard]] bool ReadZeroCopyBytes(
      size_t _uByteCount,
      const uint8_t*& _rpOutPtr,
      size_t _uRequiredMemoryAlignment = 1u) noexcept;

  [[nodiscard]] bool ReadU8(uint8_t& _ruOutValue) noexcept;
  [[nodiscard]] bool ReadU16(uint16_t& _ruOutValue) noexcept;
  [[nodiscard]] bool ReadU32(uint32_t& _ruOutValue) noexcept;
  [[nodiscard]] bool ReadU64(uint64_t& _ruOutValue) noexcept;
  [[nodiscard]] bool ReadI8(int8_t& _riOutValue) noexcept;
  [[nodiscard]] bool ReadI16(int16_t& _riOutValue) noexcept;
  [[nodiscard]] bool ReadI32(int32_t& _riOutValue) noexcept;
  [[nodiscard]] bool ReadI64(int64_t& _riOutValue) noexcept;
  [[nodiscard]] bool ReadF32(float& _rfOutValue) noexcept;
  [[nodiscard]] bool ReadF64(double& _rdOutValue) noexcept;
  [[nodiscard]] bool ReadBool(bool& _rbOutValue) noexcept;

  [[nodiscard]] bool ReadString(
      std::string& _rsOutText,
      uint32_t _uMaxAllowedBytes = kMaxBinaryStringBytes);
  [[nodiscard]] bool ReadStringView(
      std::string_view& _rsvOutView,
      uint32_t _uMaxAllowedBytes = kMaxBinaryStringBytes) noexcept;

  // Engine math types.
  [[nodiscard]] bool ReadVec2(core::math::Vec2& _rv2OutValue) noexcept;
  [[nodiscard]] bool ReadVec3(core::math::Vec3& _rv3OutValue) noexcept;
  [[nodiscard]] bool ReadVec4(core::math::Vec4& _rv4OutValue) noexcept;
  [[nodiscard]] bool ReadQuat(core::math::Quat& _rqOutValue) noexcept;
  [[nodiscard]] bool ReadMat4(core::math::Mat4& _rm4OutValue) noexcept;
  [[nodiscard]] bool ReadAABB(core::math::AABB& _roOutBounds) noexcept;

  // Zero-copy aligned POD array view (validates payload alignment, host pointer alignment, and bounds).
  template <typename TPod>
  [[nodiscard]] bool ReadAlignedSpan(
      uint32_t _uCount,
      const TPod*& _rpOutItems,
      size_t _uAlignment = alignof(TPod)) noexcept
  {
    static_assert(
        std::is_trivially_copyable_v<TPod>,
        "CBinaryReader::ReadAlignedSpan requires a trivially copyable POD element type.");
    _rpOutItems = nullptr;
    if (_uCount == 0u)
    {
      return !HasError();
    }
    if (!AlignPayloadTo(_uAlignment))
    {
      return false;
    }
    const uint8_t* pRaw = nullptr;
    if (!ReadZeroCopyBytes(static_cast<size_t>(_uCount) * sizeof(TPod), pRaw, _uAlignment))
    {
      return false;
    }
    _rpOutItems = reinterpret_cast<const TPod*>(pRaw);
    return true;
  }

  // Copies _uCount POD elements into _pDst (safe even when source buffer is unaligned in memory).
  template <typename TPod>
  [[nodiscard]] bool ReadPodArray(
      TPod* _pDst,
      uint32_t _uCount,
      size_t _uAlignment = alignof(TPod)) noexcept
  {
    static_assert(
        std::is_trivially_copyable_v<TPod>,
        "CBinaryReader::ReadPodArray requires a trivially copyable POD element type.");
    if (_uCount == 0u)
    {
      return !HasError();
    }
    if (_pDst == nullptr)
    {
      m_eError = EBinaryError::NullBuffer;
      return false;
    }
    if (!AlignPayloadTo(_uAlignment))
    {
      return false;
    }
    return ReadBytes(_pDst, static_cast<size_t>(_uCount) * sizeof(TPod));
  }

  [[nodiscard]] const uint8_t* Data() const noexcept
  {
    return m_pData;
  }

  [[nodiscard]] size_t Size() const noexcept
  {
    return m_uSizeBytes;
  }

  [[nodiscard]] size_t Tell() const noexcept
  {
    return m_uCursor;
  }

  [[nodiscard]] size_t RemainingBytes() const noexcept
  {
    return (m_uCursor <= m_uLimitBytes) ? (m_uLimitBytes - m_uCursor) : 0u;
  }

  [[nodiscard]] size_t PayloadBaseOffset() const noexcept
  {
    return m_uPayloadBaseOffset;
  }

  [[nodiscard]] EBinaryError GetError() const noexcept
  {
    return m_eError;
  }

  [[nodiscard]] bool HasError() const noexcept
  {
    return m_eError != EBinaryError::None;
  }

private:
  const uint8_t* m_pData = nullptr;
  size_t m_uSizeBytes = 0u;
  size_t m_uCursor = 0u;
  size_t m_uPayloadBaseOffset = 0u;
  size_t m_uLimitBytes = 0u;
  const AssetBinaryChunkEntry* m_pChunks = nullptr;
  uint16_t m_uChunkCount = 0u;
  EBinaryError m_eError = EBinaryError::None;
};

} // namespace assets
