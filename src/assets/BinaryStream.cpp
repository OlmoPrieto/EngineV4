#include "assets/BinaryStream.h"

#include <cstring>

namespace assets
{

std::string_view BinaryErrorToString(EBinaryError _eError) noexcept
{
  switch (_eError)
  {
    case EBinaryError::None:                        return "None";
    case EBinaryError::NullBuffer:                  return "NullBuffer";
    case EBinaryError::BufferTooSmall:              return "BufferTooSmall";
    case EBinaryError::UnexpectedEof:               return "UnexpectedEof";
    case EBinaryError::AlignmentFault:              return "AlignmentFault";
    case EBinaryError::InvalidMagic:                return "InvalidMagic";
    case EBinaryError::UnsupportedContainerVersion: return "UnsupportedContainerVersion";
    case EBinaryError::AssetTypeMismatch:           return "AssetTypeMismatch";
    case EBinaryError::UnsupportedSchemaVersion:    return "UnsupportedSchemaVersion";
    case EBinaryError::PlatformMismatch:            return "PlatformMismatch";
    case EBinaryError::ChecksumMismatch:            return "ChecksumMismatch";
    case EBinaryError::InvalidChunkTable:           return "InvalidChunkTable";
    case EBinaryError::ChunkNotFound:               return "ChunkNotFound";
    case EBinaryError::ChunkLimitExceeded:          return "ChunkLimitExceeded";
    case EBinaryError::StringTooLong:               return "StringTooLong";
    case EBinaryError::CodecNotRegistered:          return "CodecNotRegistered";
    case EBinaryError::MalformedPayload:            return "MalformedPayload";
    case EBinaryError::IoFailure:                   return "IoFailure";
    default:                                        return "Unknown";
  }
}

// ============================================================================
// CBinaryWriter
// ============================================================================

CBinaryWriter::CBinaryWriter() noexcept
    : m_pActiveBuffer(&m_vctOwnedBuffer)
{
}

CBinaryWriter::CBinaryWriter(std::vector<uint8_t>& _rvctExternalBuffer) noexcept
    : m_pActiveBuffer(&_rvctExternalBuffer)
{
  Reset();
}

void CBinaryWriter::AttachExternalBuffer(std::vector<uint8_t>& _rvctExternalBuffer) noexcept
{
  m_pActiveBuffer = &_rvctExternalBuffer;
  Reset();
}

void CBinaryWriter::Reset() noexcept
{
  if (m_pActiveBuffer != nullptr)
  {
    m_pActiveBuffer->clear();
  }
  m_oActiveHeader = AssetBinaryHeader{};
  m_uReservedChunks = 0u;
  m_uWrittenChunks = 0u;
  m_iOpenChunkIndex = -1;
  m_bContainerActive = false;
  m_eError = EBinaryError::None;
}

void CBinaryWriter::Reserve(size_t _uCapacityBytes)
{
  if (m_pActiveBuffer != nullptr)
  {
    m_pActiveBuffer->reserve(_uCapacityBytes);
  }
}

bool CBinaryWriter::BeginContainer(
    BinaryAssetTypeId _uAssetTypeId,
    uint32_t _uSchemaVersion,
    EPlatformTag _ePlatformTag,
    uint32_t _uAlignment,
    uint16_t _uMaxChunks,
    AssetID _uSourceAssetId,
    uint16_t _uExtraFlags)
{
  Reset();

  if (m_pActiveBuffer == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (_uAssetTypeId == kInvalidBinaryAssetTypeId)
  {
    m_eError = EBinaryError::AssetTypeMismatch;
    return false;
  }

  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_uMaxChunks > kMaxBinaryChunksPerContainer)
  {
    m_eError = EBinaryError::ChunkLimitExceeded;
    return false;
  }

  m_oActiveHeader = AssetBinaryHeader{};
  m_oActiveHeader.m_uMagic = kAssetBinaryMagic;
  m_oActiveHeader.m_uContainerVersion = kAssetBinaryContainerVersion;
  m_oActiveHeader.m_ePlatformTag = _ePlatformTag;
  m_oActiveHeader.m_uAssetTypeId = _uAssetTypeId;
  m_oActiveHeader.m_uSchemaVersion = _uSchemaVersion;
  m_oActiveHeader.m_uAlignment = _uAlignment;
  m_oActiveHeader.m_uFlags = _uExtraFlags;
  if (_uAlignment > 1u)
  {
    m_oActiveHeader.m_uFlags |= ToContainerFlagsMask(EBinaryContainerFlags::PayloadAligned);
  }
  if (_uMaxChunks > 0u)
  {
    m_oActiveHeader.m_uFlags |= ToContainerFlagsMask(EBinaryContainerFlags::HasChunkTable);
    m_oActiveHeader.m_uChunkTableOffset = sizeof(AssetBinaryHeader);
  }
  else
  {
    m_oActiveHeader.m_uChunkTableOffset = 0ull;
  }
  m_oActiveHeader.m_uChunkCount = 0u;
  m_oActiveHeader.m_uPayloadSize = 0ull;
  m_oActiveHeader.m_uXXHash64 = 0ull;
  m_oActiveHeader.m_uSourceAssetId = _uSourceAssetId;

  const size_t uChunkTableBytes = static_cast<size_t>(_uMaxChunks) * sizeof(AssetBinaryChunkEntry);
  const size_t uHeaderAndTableBytes = sizeof(AssetBinaryHeader) + uChunkTableBytes;
  const size_t uPayloadOffset =
      static_cast<size_t>(AlignUpBinaryOffset(uHeaderAndTableBytes, _uAlignment));

  m_oActiveHeader.m_uPayloadOffset = static_cast<uint64_t>(uPayloadOffset);

  // Reserve header + zero-initialized chunk table + deterministic alignment padding.
  m_pActiveBuffer->resize(uPayloadOffset, 0u);
  std::memcpy(m_pActiveBuffer->data(), &m_oActiveHeader, sizeof(AssetBinaryHeader));

  m_uReservedChunks = _uMaxChunks;
  m_uWrittenChunks = 0u;
  m_iOpenChunkIndex = -1;
  m_bContainerActive = true;
  return true;
}

bool CBinaryWriter::BeginChunk(
    std::string_view _svChunkName,
    uint32_t _uChunkAlignment,
    uint32_t _uChunkVersion)
{
  if (HasError())
  {
    return false;
  }

  if (!m_bContainerActive || m_pActiveBuffer == nullptr)
  {
    m_eError = EBinaryError::MalformedPayload;
    return false;
  }

  if (m_iOpenChunkIndex >= 0)
  {
    if (!EndChunk())
    {
      return false;
    }
  }

  if (m_uWrittenChunks >= m_uReservedChunks)
  {
    m_eError = EBinaryError::ChunkLimitExceeded;
    return false;
  }

  if (_svChunkName.empty() || _svChunkName.size() > kMaxBinaryChunkNameLength)
  {
    m_eError = EBinaryError::InvalidChunkTable;
    return false;
  }

  if (!IsPowerOfTwoAlignment(_uChunkAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (!AlignPayloadTo(_uChunkAlignment))
  {
    return false;
  }

  AssetBinaryChunkEntry oEntry{};
  oEntry.SetName(_svChunkName);
  oEntry.m_uChunkVersion = _uChunkVersion;
  oEntry.m_uOffset =
      static_cast<uint64_t>(m_pActiveBuffer->size()) - m_oActiveHeader.m_uPayloadOffset;
  oEntry.m_uSize = 0ull;

  const size_t uEntryOffset =
      static_cast<size_t>(m_oActiveHeader.m_uChunkTableOffset) +
      static_cast<size_t>(m_uWrittenChunks) * sizeof(AssetBinaryChunkEntry);
  std::memcpy(m_pActiveBuffer->data() + uEntryOffset, &oEntry, sizeof(AssetBinaryChunkEntry));

  m_iOpenChunkIndex = static_cast<int32_t>(m_uWrittenChunks);
  ++m_uWrittenChunks;
  return true;
}

bool CBinaryWriter::EndChunk() noexcept
{
  if (!m_bContainerActive || m_pActiveBuffer == nullptr || m_iOpenChunkIndex < 0)
  {
    return false;
  }

  const size_t uEntryOffset =
      static_cast<size_t>(m_oActiveHeader.m_uChunkTableOffset) +
      static_cast<size_t>(m_iOpenChunkIndex) * sizeof(AssetBinaryChunkEntry);
  if (uEntryOffset + sizeof(AssetBinaryChunkEntry) > m_pActiveBuffer->size())
  {
    m_eError = EBinaryError::InvalidChunkTable;
    return false;
  }

  AssetBinaryChunkEntry oEntry{};
  std::memcpy(&oEntry, m_pActiveBuffer->data() + uEntryOffset, sizeof(AssetBinaryChunkEntry));

  const uint64_t uCurrentRel =
      static_cast<uint64_t>(m_pActiveBuffer->size()) - m_oActiveHeader.m_uPayloadOffset;
  if (uCurrentRel < oEntry.m_uOffset)
  {
    m_eError = EBinaryError::InvalidChunkTable;
    return false;
  }

  oEntry.m_uSize = uCurrentRel - oEntry.m_uOffset;
  std::memcpy(m_pActiveBuffer->data() + uEntryOffset, &oEntry, sizeof(AssetBinaryChunkEntry));

  m_iOpenChunkIndex = -1;
  return true;
}

bool CBinaryWriter::FinalizeContainer() noexcept
{
  if (HasError())
  {
    return false;
  }

  if (!m_bContainerActive || m_pActiveBuffer == nullptr ||
      m_pActiveBuffer->size() < sizeof(AssetBinaryHeader))
  {
    m_eError = EBinaryError::MalformedPayload;
    return false;
  }

  if (m_iOpenChunkIndex >= 0)
  {
    if (!EndChunk())
    {
      return false;
    }
  }

  m_oActiveHeader.m_uChunkCount = m_uWrittenChunks;
  if (m_uWrittenChunks == 0u)
  {
    m_oActiveHeader.m_uFlags &=
        static_cast<uint16_t>(~ToContainerFlagsMask(EBinaryContainerFlags::HasChunkTable));
    m_oActiveHeader.m_uChunkTableOffset = 0ull;
  }

  m_oActiveHeader.m_uPayloadSize =
      static_cast<uint64_t>(m_pActiveBuffer->size()) - m_oActiveHeader.m_uPayloadOffset;

  const size_t uHashedSize = m_pActiveBuffer->size() - sizeof(AssetBinaryHeader);
  m_oActiveHeader.m_uXXHash64 = ComputeXXHash64(
      m_pActiveBuffer->data() + sizeof(AssetBinaryHeader),
      uHashedSize);

  std::memcpy(m_pActiveBuffer->data(), &m_oActiveHeader, sizeof(AssetBinaryHeader));
  m_bContainerActive = false;
  return true;
}

bool CBinaryWriter::AlignTo(size_t _uAlignment)
{
  if (HasError())
  {
    return false;
  }

  if (m_pActiveBuffer == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_uAlignment <= 1u)
  {
    return true;
  }

  const size_t uCurrent = m_pActiveBuffer->size();
  const size_t uAligned = static_cast<size_t>(AlignUpBinaryOffset(uCurrent, _uAlignment));
  if (uAligned > uCurrent)
  {
    m_pActiveBuffer->resize(uAligned, 0u);
  }
  return true;
}

bool CBinaryWriter::AlignPayloadTo(size_t _uAlignment)
{
  if (HasError())
  {
    return false;
  }

  if (m_pActiveBuffer == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_uAlignment <= 1u)
  {
    return true;
  }

  const size_t uBase =
      m_bContainerActive ? static_cast<size_t>(m_oActiveHeader.m_uPayloadOffset) : 0u;
  if (m_pActiveBuffer->size() < uBase)
  {
    m_eError = EBinaryError::MalformedPayload;
    return false;
  }

  const size_t uRel = m_pActiveBuffer->size() - uBase;
  const size_t uAlignedRel = static_cast<size_t>(AlignUpBinaryOffset(uRel, _uAlignment));
  if (uAlignedRel > uRel)
  {
    m_pActiveBuffer->resize(uBase + uAlignedRel, 0u);
  }
  return true;
}

bool CBinaryWriter::WriteBytes(const void* _pSrc, size_t _uByteCount)
{
  if (HasError())
  {
    return false;
  }

  if (m_pActiveBuffer == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (_uByteCount == 0u)
  {
    return true;
  }

  if (_pSrc == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  const size_t uOldSize = m_pActiveBuffer->size();
  m_pActiveBuffer->resize(uOldSize + _uByteCount);
  std::memcpy(m_pActiveBuffer->data() + uOldSize, _pSrc, _uByteCount);
  return true;
}

bool CBinaryWriter::WriteU8(uint8_t _uValue)
{
  return WriteBytes(&_uValue, sizeof(_uValue));
}

bool CBinaryWriter::WriteU16(uint16_t _uValue)
{
  return WriteBytes(&_uValue, sizeof(_uValue));
}

bool CBinaryWriter::WriteU32(uint32_t _uValue)
{
  return WriteBytes(&_uValue, sizeof(_uValue));
}

bool CBinaryWriter::WriteU64(uint64_t _uValue)
{
  return WriteBytes(&_uValue, sizeof(_uValue));
}

bool CBinaryWriter::WriteI8(int8_t _iValue)
{
  return WriteBytes(&_iValue, sizeof(_iValue));
}

bool CBinaryWriter::WriteI16(int16_t _iValue)
{
  return WriteBytes(&_iValue, sizeof(_iValue));
}

bool CBinaryWriter::WriteI32(int32_t _iValue)
{
  return WriteBytes(&_iValue, sizeof(_iValue));
}

bool CBinaryWriter::WriteI64(int64_t _iValue)
{
  return WriteBytes(&_iValue, sizeof(_iValue));
}

bool CBinaryWriter::WriteF32(float _fValue)
{
  return WriteBytes(&_fValue, sizeof(_fValue));
}

bool CBinaryWriter::WriteF64(double _dValue)
{
  return WriteBytes(&_dValue, sizeof(_dValue));
}

bool CBinaryWriter::WriteBool(bool _bValue)
{
  const uint8_t uByte = _bValue ? 1u : 0u;
  return WriteU8(uByte);
}

bool CBinaryWriter::WriteString(std::string_view _svText)
{
  if (HasError())
  {
    return false;
  }

  if (_svText.size() > static_cast<size_t>(kMaxBinaryStringBytes))
  {
    m_eError = EBinaryError::StringTooLong;
    return false;
  }

  if (!WriteU32(static_cast<uint32_t>(_svText.size())))
  {
    return false;
  }

  if (!_svText.empty())
  {
    return WriteBytes(_svText.data(), _svText.size());
  }

  return true;
}

bool CBinaryWriter::WriteVec2(const core::math::Vec2& _rv2Value)
{
  return WriteF32(_rv2Value.m_fX) && WriteF32(_rv2Value.m_fY);
}

bool CBinaryWriter::WriteVec3(const core::math::Vec3& _rv3Value)
{
  return WriteF32(_rv3Value.m_fX) && WriteF32(_rv3Value.m_fY) && WriteF32(_rv3Value.m_fZ);
}

bool CBinaryWriter::WriteVec4(const core::math::Vec4& _rv4Value)
{
  return WriteF32(_rv4Value.m_fX) &&
         WriteF32(_rv4Value.m_fY) &&
         WriteF32(_rv4Value.m_fZ) &&
         WriteF32(_rv4Value.m_fW);
}

bool CBinaryWriter::WriteQuat(const core::math::Quat& _rqValue)
{
  return WriteF32(_rqValue.m_fX) &&
         WriteF32(_rqValue.m_fY) &&
         WriteF32(_rqValue.m_fZ) &&
         WriteF32(_rqValue.m_fW);
}

bool CBinaryWriter::WriteMat4(const core::math::Mat4& _rm4Value)
{
  return WriteVec4(_rm4Value.m_av4Columns[0]) &&
         WriteVec4(_rm4Value.m_av4Columns[1]) &&
         WriteVec4(_rm4Value.m_av4Columns[2]) &&
         WriteVec4(_rm4Value.m_av4Columns[3]);
}

bool CBinaryWriter::WriteAABB(const core::math::AABB& _roBounds)
{
  return WriteVec3(_roBounds.m_v3Min) && WriteVec3(_roBounds.m_v3Max);
}

bool CBinaryWriter::PatchU32(size_t _uAbsoluteOffset, uint32_t _uValue) noexcept
{
  if (HasError())
  {
    return false;
  }

  if (m_pActiveBuffer == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (_uAbsoluteOffset > m_pActiveBuffer->size() ||
      sizeof(uint32_t) > m_pActiveBuffer->size() - _uAbsoluteOffset)
  {
    m_eError = EBinaryError::BufferTooSmall;
    return false;
  }

  std::memcpy(m_pActiveBuffer->data() + _uAbsoluteOffset, &_uValue, sizeof(uint32_t));
  return true;
}

bool CBinaryWriter::PatchU64(size_t _uAbsoluteOffset, uint64_t _uValue) noexcept
{
  if (HasError())
  {
    return false;
  }

  if (m_pActiveBuffer == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (_uAbsoluteOffset > m_pActiveBuffer->size() ||
      sizeof(uint64_t) > m_pActiveBuffer->size() - _uAbsoluteOffset)
  {
    m_eError = EBinaryError::BufferTooSmall;
    return false;
  }

  std::memcpy(m_pActiveBuffer->data() + _uAbsoluteOffset, &_uValue, sizeof(uint64_t));
  return true;
}

// ============================================================================
// CBinaryReader
// ============================================================================

CBinaryReader::CBinaryReader(const uint8_t* _pData, size_t _uSizeBytes) noexcept
{
  Reset(_pData, _uSizeBytes);
}

CBinaryReader::CBinaryReader(const CAlignedByteBuffer& _roAlignedBuffer) noexcept
{
  Reset(_roAlignedBuffer.Data(), _roAlignedBuffer.Size());
}

CBinaryReader::CBinaryReader(const std::vector<uint8_t>& _rvctBuffer) noexcept
{
  Reset(_rvctBuffer.data(), _rvctBuffer.size());
}

void CBinaryReader::Reset(const uint8_t* _pData, size_t _uSizeBytes) noexcept
{
  m_pData = _pData;
  m_uSizeBytes = _uSizeBytes;
  m_uCursor = 0u;
  m_uPayloadBaseOffset = 0u;
  m_uLimitBytes = _uSizeBytes;
  m_pChunks = nullptr;
  m_uChunkCount = 0u;
  m_eError = EBinaryError::None;
}

bool CBinaryReader::OpenContainer(
    AssetBinaryHeader& _rOutHeader,
    bool _bVerifyChecksum,
    bool _bRequireAlignedBasePointer) noexcept
{
  m_pChunks = nullptr;
  m_uChunkCount = 0u;
  m_eError = EBinaryError::None;

  if (m_pData == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (m_uSizeBytes < sizeof(AssetBinaryHeader))
  {
    m_eError = EBinaryError::BufferTooSmall;
    return false;
  }

  std::memcpy(&_rOutHeader, m_pData, sizeof(AssetBinaryHeader));

  if (_rOutHeader.m_uMagic != kAssetBinaryMagic)
  {
    m_eError = EBinaryError::InvalidMagic;
    return false;
  }

  if (_rOutHeader.m_uContainerVersion != kAssetBinaryContainerVersion)
  {
    m_eError = EBinaryError::UnsupportedContainerVersion;
    return false;
  }

  if (!IsPowerOfTwoAlignment(_rOutHeader.m_uAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_rOutHeader.m_uPayloadOffset < sizeof(AssetBinaryHeader) ||
      (_rOutHeader.m_uPayloadOffset & (static_cast<uint64_t>(_rOutHeader.m_uAlignment) - 1ull)) != 0ull)
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_rOutHeader.m_uPayloadOffset > static_cast<uint64_t>(m_uSizeBytes) ||
      _rOutHeader.m_uPayloadSize >
          static_cast<uint64_t>(m_uSizeBytes) - _rOutHeader.m_uPayloadOffset)
  {
    m_eError = EBinaryError::BufferTooSmall;
    return false;
  }

  if (_bRequireAlignedBasePointer && _rOutHeader.m_uAlignment > 1u)
  {
    const uintptr_t uBaseAddr = reinterpret_cast<uintptr_t>(m_pData);
    if ((uBaseAddr & (static_cast<uintptr_t>(_rOutHeader.m_uAlignment) - 1u)) != 0u)
    {
      m_eError = EBinaryError::AlignmentFault;
      return false;
    }
  }

  if (_rOutHeader.HasChunkTable())
  {
    if (_rOutHeader.m_uChunkCount > kMaxBinaryChunksPerContainer)
    {
      m_eError = EBinaryError::InvalidChunkTable;
      return false;
    }

    if (_rOutHeader.m_uChunkTableOffset < sizeof(AssetBinaryHeader) ||
        (_rOutHeader.m_uChunkTableOffset % alignof(AssetBinaryChunkEntry)) != 0ull)
    {
      m_eError = EBinaryError::InvalidChunkTable;
      return false;
    }

    const uint64_t uTableBytes =
        static_cast<uint64_t>(_rOutHeader.m_uChunkCount) * sizeof(AssetBinaryChunkEntry);
    if (_rOutHeader.m_uChunkTableOffset > _rOutHeader.m_uPayloadOffset ||
        uTableBytes > _rOutHeader.m_uPayloadOffset - _rOutHeader.m_uChunkTableOffset)
    {
      m_eError = EBinaryError::InvalidChunkTable;
      return false;
    }

    for (uint16_t uIdx = 0u; uIdx < _rOutHeader.m_uChunkCount; ++uIdx)
    {
      AssetBinaryChunkEntry oEntry{};
      const size_t uEntryOff =
          static_cast<size_t>(_rOutHeader.m_uChunkTableOffset) +
          static_cast<size_t>(uIdx) * sizeof(AssetBinaryChunkEntry);
      std::memcpy(&oEntry, m_pData + uEntryOff, sizeof(AssetBinaryChunkEntry));

      if (oEntry.m_uOffset > _rOutHeader.m_uPayloadSize ||
          oEntry.m_uSize > _rOutHeader.m_uPayloadSize - oEntry.m_uOffset)
      {
        m_eError = EBinaryError::InvalidChunkTable;
        return false;
      }
    }
  }
  else if (_rOutHeader.m_uChunkCount > 0u)
  {
    m_eError = EBinaryError::InvalidChunkTable;
    return false;
  }

  const size_t uTotalSize = static_cast<size_t>(_rOutHeader.TotalContainerSize());
  if (_bVerifyChecksum)
  {
    const uint64_t uComputed = ComputeXXHash64(
        m_pData + sizeof(AssetBinaryHeader),
        uTotalSize - sizeof(AssetBinaryHeader));
    if (uComputed != _rOutHeader.m_uXXHash64)
    {
      m_eError = EBinaryError::ChecksumMismatch;
      return false;
    }
  }

  m_uPayloadBaseOffset = static_cast<size_t>(_rOutHeader.m_uPayloadOffset);
  m_uCursor = m_uPayloadBaseOffset;
  m_uLimitBytes = uTotalSize;

  if (_rOutHeader.HasChunkTable())
  {
    const uint8_t* pTablePtr = m_pData + static_cast<size_t>(_rOutHeader.m_uChunkTableOffset);
    if ((reinterpret_cast<uintptr_t>(pTablePtr) & (alignof(AssetBinaryChunkEntry) - 1u)) != 0u)
    {
      m_eError = EBinaryError::AlignmentFault;
      return false;
    }
    m_pChunks = reinterpret_cast<const AssetBinaryChunkEntry*>(pTablePtr);
    m_uChunkCount = _rOutHeader.m_uChunkCount;
  }

  return true;
}

const AssetBinaryChunkEntry* CBinaryReader::GetChunkEntry(uint16_t _uIndex) const noexcept
{
  if (m_pChunks == nullptr || _uIndex >= m_uChunkCount)
  {
    return nullptr;
  }
  return &m_pChunks[_uIndex];
}

const AssetBinaryChunkEntry* CBinaryReader::FindChunk(std::string_view _svChunkName) const noexcept
{
  if (m_pChunks == nullptr || _svChunkName.empty())
  {
    return nullptr;
  }

  for (uint16_t uIdx = 0u; uIdx < m_uChunkCount; ++uIdx)
  {
    if (m_pChunks[uIdx].MatchesName(_svChunkName))
    {
      return &m_pChunks[uIdx];
    }
  }

  return nullptr;
}

bool CBinaryReader::SeekToChunk(
    std::string_view _svChunkName,
    uint64_t* _puOutChunkSize) noexcept
{
  if (HasError())
  {
    return false;
  }

  const AssetBinaryChunkEntry* pEntry = FindChunk(_svChunkName);
  if (pEntry == nullptr)
  {
    m_eError = EBinaryError::ChunkNotFound;
    return false;
  }

  const size_t uTargetOffset = m_uPayloadBaseOffset + static_cast<size_t>(pEntry->m_uOffset);
  if (uTargetOffset > m_uLimitBytes ||
      static_cast<size_t>(pEntry->m_uSize) > m_uLimitBytes - uTargetOffset)
  {
    m_eError = EBinaryError::UnexpectedEof;
    return false;
  }

  m_uCursor = uTargetOffset;
  if (_puOutChunkSize != nullptr)
  {
    *_puOutChunkSize = pEntry->m_uSize;
  }
  return true;
}

bool CBinaryReader::OpenChunkReader(
    std::string_view _svChunkName,
    CBinaryReader& _rOutChunkReader,
    uint32_t* _puOutChunkVersion) const noexcept
{
  const AssetBinaryChunkEntry* pEntry = FindChunk(_svChunkName);
  if (pEntry == nullptr)
  {
    return false;
  }

  const size_t uStart = m_uPayloadBaseOffset + static_cast<size_t>(pEntry->m_uOffset);
  const size_t uSize = static_cast<size_t>(pEntry->m_uSize);
  if (uStart > m_uLimitBytes || uSize > m_uLimitBytes - uStart)
  {
    return false;
  }

  _rOutChunkReader.Reset(m_pData + uStart, uSize);
  if (_puOutChunkVersion != nullptr)
  {
    *_puOutChunkVersion = pEntry->m_uChunkVersion;
  }
  return true;
}

bool CBinaryReader::SeekAbsolute(size_t _uAbsoluteOffset) noexcept
{
  if (HasError())
  {
    return false;
  }

  if (_uAbsoluteOffset > m_uLimitBytes)
  {
    m_eError = EBinaryError::UnexpectedEof;
    return false;
  }

  m_uCursor = _uAbsoluteOffset;
  return true;
}

bool CBinaryReader::Skip(size_t _uByteCount) noexcept
{
  if (HasError())
  {
    return false;
  }

  if (_uByteCount > RemainingBytes())
  {
    m_eError = EBinaryError::UnexpectedEof;
    return false;
  }

  m_uCursor += _uByteCount;
  return true;
}

bool CBinaryReader::AlignTo(size_t _uAlignment) noexcept
{
  if (HasError())
  {
    return false;
  }

  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_uAlignment <= 1u)
  {
    return true;
  }

  const size_t uAligned = static_cast<size_t>(AlignUpBinaryOffset(m_uCursor, _uAlignment));
  if (uAligned > m_uLimitBytes)
  {
    m_eError = EBinaryError::UnexpectedEof;
    return false;
  }

  m_uCursor = uAligned;
  return true;
}

bool CBinaryReader::AlignPayloadTo(size_t _uAlignment) noexcept
{
  if (HasError())
  {
    return false;
  }

  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_uAlignment <= 1u)
  {
    return true;
  }

  if (m_uCursor < m_uPayloadBaseOffset)
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  const size_t uRel = m_uCursor - m_uPayloadBaseOffset;
  const size_t uAlignedRel = static_cast<size_t>(AlignUpBinaryOffset(uRel, _uAlignment));
  if (uAlignedRel > m_uLimitBytes - m_uPayloadBaseOffset)
  {
    m_eError = EBinaryError::UnexpectedEof;
    return false;
  }

  m_uCursor = m_uPayloadBaseOffset + uAlignedRel;
  return true;
}

bool CBinaryReader::ReadBytes(void* _pDst, size_t _uByteCount) noexcept
{
  if (HasError())
  {
    return false;
  }

  if (_uByteCount == 0u)
  {
    return true;
  }

  if (_pDst == nullptr || m_pData == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (_uByteCount > RemainingBytes())
  {
    m_eError = EBinaryError::UnexpectedEof;
    return false;
  }

  std::memcpy(_pDst, m_pData + m_uCursor, _uByteCount);
  m_uCursor += _uByteCount;
  return true;
}

bool CBinaryReader::ReadZeroCopyBytes(
    size_t _uByteCount,
    const uint8_t*& _rpOutPtr,
    size_t _uRequiredMemoryAlignment) noexcept
{
  _rpOutPtr = nullptr;

  if (HasError())
  {
    return false;
  }

  if (!IsPowerOfTwoAlignment(_uRequiredMemoryAlignment))
  {
    m_eError = EBinaryError::AlignmentFault;
    return false;
  }

  if (_uByteCount == 0u)
  {
    _rpOutPtr = (m_pData != nullptr) ? (m_pData + m_uCursor) : nullptr;
    return true;
  }

  if (m_pData == nullptr)
  {
    m_eError = EBinaryError::NullBuffer;
    return false;
  }

  if (_uByteCount > RemainingBytes())
  {
    m_eError = EBinaryError::UnexpectedEof;
    return false;
  }

  const uint8_t* pPtr = m_pData + m_uCursor;
  if (_uRequiredMemoryAlignment > 1u)
  {
    const uintptr_t uAddr = reinterpret_cast<uintptr_t>(pPtr);
    if ((uAddr & (static_cast<uintptr_t>(_uRequiredMemoryAlignment) - 1u)) != 0u)
    {
      m_eError = EBinaryError::AlignmentFault;
      return false;
    }
  }

  _rpOutPtr = pPtr;
  m_uCursor += _uByteCount;
  return true;
}

bool CBinaryReader::ReadU8(uint8_t& _ruOutValue) noexcept
{
  return ReadBytes(&_ruOutValue, sizeof(_ruOutValue));
}

bool CBinaryReader::ReadU16(uint16_t& _ruOutValue) noexcept
{
  return ReadBytes(&_ruOutValue, sizeof(_ruOutValue));
}

bool CBinaryReader::ReadU32(uint32_t& _ruOutValue) noexcept
{
  return ReadBytes(&_ruOutValue, sizeof(_ruOutValue));
}

bool CBinaryReader::ReadU64(uint64_t& _ruOutValue) noexcept
{
  return ReadBytes(&_ruOutValue, sizeof(_ruOutValue));
}

bool CBinaryReader::ReadI8(int8_t& _riOutValue) noexcept
{
  return ReadBytes(&_riOutValue, sizeof(_riOutValue));
}

bool CBinaryReader::ReadI16(int16_t& _riOutValue) noexcept
{
  return ReadBytes(&_riOutValue, sizeof(_riOutValue));
}

bool CBinaryReader::ReadI32(int32_t& _riOutValue) noexcept
{
  return ReadBytes(&_riOutValue, sizeof(_riOutValue));
}

bool CBinaryReader::ReadI64(int64_t& _riOutValue) noexcept
{
  return ReadBytes(&_riOutValue, sizeof(_riOutValue));
}

bool CBinaryReader::ReadF32(float& _rfOutValue) noexcept
{
  return ReadBytes(&_rfOutValue, sizeof(_rfOutValue));
}

bool CBinaryReader::ReadF64(double& _rdOutValue) noexcept
{
  return ReadBytes(&_rdOutValue, sizeof(_rdOutValue));
}

bool CBinaryReader::ReadBool(bool& _rbOutValue) noexcept
{
  uint8_t uByte = 0u;
  if (!ReadU8(uByte))
  {
    return false;
  }
  _rbOutValue = (uByte != 0u);
  return true;
}

bool CBinaryReader::ReadStringView(
    std::string_view& _rsvOutView,
    uint32_t _uMaxAllowedBytes) noexcept
{
  _rsvOutView = std::string_view{};

  uint32_t uLength = 0u;
  if (!ReadU32(uLength))
  {
    return false;
  }

  if (uLength > _uMaxAllowedBytes)
  {
    m_eError = EBinaryError::StringTooLong;
    return false;
  }

  if (uLength == 0u)
  {
    return true;
  }

  const uint8_t* pRaw = nullptr;
  if (!ReadZeroCopyBytes(static_cast<size_t>(uLength), pRaw, 1u))
  {
    return false;
  }

  _rsvOutView = std::string_view(reinterpret_cast<const char*>(pRaw), static_cast<size_t>(uLength));
  return true;
}

bool CBinaryReader::ReadString(
    std::string& _rsOutText,
    uint32_t _uMaxAllowedBytes)
{
  std::string_view svView{};
  if (!ReadStringView(svView, _uMaxAllowedBytes))
  {
    return false;
  }

  _rsOutText.assign(svView.data(), svView.size());
  return true;
}

bool CBinaryReader::ReadVec2(core::math::Vec2& _rv2OutValue) noexcept
{
  return ReadF32(_rv2OutValue.m_fX) && ReadF32(_rv2OutValue.m_fY);
}

bool CBinaryReader::ReadVec3(core::math::Vec3& _rv3OutValue) noexcept
{
  return ReadF32(_rv3OutValue.m_fX) && ReadF32(_rv3OutValue.m_fY) && ReadF32(_rv3OutValue.m_fZ);
}

bool CBinaryReader::ReadVec4(core::math::Vec4& _rv4OutValue) noexcept
{
  return ReadF32(_rv4OutValue.m_fX) &&
         ReadF32(_rv4OutValue.m_fY) &&
         ReadF32(_rv4OutValue.m_fZ) &&
         ReadF32(_rv4OutValue.m_fW);
}

bool CBinaryReader::ReadQuat(core::math::Quat& _rqOutValue) noexcept
{
  return ReadF32(_rqOutValue.m_fX) &&
         ReadF32(_rqOutValue.m_fY) &&
         ReadF32(_rqOutValue.m_fZ) &&
         ReadF32(_rqOutValue.m_fW);
}

bool CBinaryReader::ReadMat4(core::math::Mat4& _rm4OutValue) noexcept
{
  return ReadVec4(_rm4OutValue.m_av4Columns[0]) &&
         ReadVec4(_rm4OutValue.m_av4Columns[1]) &&
         ReadVec4(_rm4OutValue.m_av4Columns[2]) &&
         ReadVec4(_rm4OutValue.m_av4Columns[3]);
}

bool CBinaryReader::ReadAABB(core::math::AABB& _roOutBounds) noexcept
{
  return ReadVec3(_roOutBounds.m_v3Min) && ReadVec3(_roOutBounds.m_v3Max);
}

} // namespace assets
