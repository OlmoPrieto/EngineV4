#include "assets/BinaryContainer.h"

#include <cctype>
#include <cstring>
#include <new>

namespace assets
{
namespace
{

inline constexpr uint64_t kXXH64Prime1 = 11400714785074694791ull;
inline constexpr uint64_t kXXH64Prime2 = 14029467366897019727ull;
inline constexpr uint64_t kXXH64Prime3 = 1609587929392839161ull;
inline constexpr uint64_t kXXH64Prime4 = 9650029242287828579ull;
inline constexpr uint64_t kXXH64Prime5 = 2870177450012600261ull;

[[nodiscard]] constexpr uint64_t Rotl64(uint64_t _uValue, uint32_t _uShift) noexcept
{
  return (_uValue << _uShift) | (_uValue >> (64u - _uShift));
}

[[nodiscard]] uint64_t ReadU64LE(const uint8_t* _pData) noexcept
{
  uint64_t uValue = 0ull;
  std::memcpy(&uValue, _pData, sizeof(uint64_t));
  return uValue;
}

[[nodiscard]] uint32_t ReadU32LE(const uint8_t* _pData) noexcept
{
  uint32_t uValue = 0u;
  std::memcpy(&uValue, _pData, sizeof(uint32_t));
  return uValue;
}

[[nodiscard]] constexpr uint64_t XXH64Round(uint64_t _uAcc, uint64_t _uInput) noexcept
{
  _uAcc += _uInput * kXXH64Prime2;
  _uAcc = Rotl64(_uAcc, 31u);
  _uAcc *= kXXH64Prime1;
  return _uAcc;
}

[[nodiscard]] constexpr uint64_t XXH64MergeRound(uint64_t _uAcc, uint64_t _uVal) noexcept
{
  const uint64_t uMixed = XXH64Round(0ull, _uVal);
  _uAcc ^= uMixed;
  _uAcc = _uAcc * kXXH64Prime1 + kXXH64Prime4;
  return _uAcc;
}

[[nodiscard]] constexpr uint64_t XXH64Avalanche(uint64_t _uHash) noexcept
{
  _uHash ^= _uHash >> 33u;
  _uHash *= kXXH64Prime2;
  _uHash ^= _uHash >> 29u;
  _uHash *= kXXH64Prime3;
  _uHash ^= _uHash >> 32u;
  return _uHash;
}

[[nodiscard]] char NormalizeTagChar(char _cChar) noexcept
{
  if (_cChar == '_')
  {
    return '-';
  }
  return static_cast<char>(std::tolower(static_cast<unsigned char>(_cChar)));
}

[[nodiscard]] bool EqualsTagNormalized(std::string_view _svA, std::string_view _svB) noexcept
{
  if (_svA.size() != _svB.size())
  {
    return false;
  }
  for (size_t uIdx = 0u; uIdx < _svA.size(); ++uIdx)
  {
    if (NormalizeTagChar(_svA[uIdx]) != NormalizeTagChar(_svB[uIdx]))
    {
      return false;
    }
  }
  return true;
}

} // namespace

// ============================================================================
// EPlatformTag utilities
// ============================================================================

std::string_view PlatformTagToString(EPlatformTag _eTag) noexcept
{
  switch (_eTag)
  {
    case EPlatformTag::Generic:          return "generic";
    case EPlatformTag::PC_Vulkan:        return "pc-vulkan";
    case EPlatformTag::iOS_Metal:        return "ios-metal";
    case EPlatformTag::Android_Vulkan:   return "android-vulkan";
    case EPlatformTag::Quest_Vulkan:     return "quest-vulkan";
    case EPlatformTag::MacOS_Metal:      return "macos-metal";
    case EPlatformTag::Console_Profile0: return "console-profile0";
    case EPlatformTag::Console_Profile1: return "console-profile1";
    case EPlatformTag::Console_Profile2: return "console-profile2";
    case EPlatformTag::Console_Profile3: return "console-profile3";
    case EPlatformTag::Console_Profile4: return "console-profile4";
    case EPlatformTag::Console_Profile5: return "console-profile5";
    case EPlatformTag::Console_Profile6: return "console-profile6";
    case EPlatformTag::Console_Profile7: return "console-profile7";
    case EPlatformTag::CustomTargetBase: return "custom-target";
    default:                             return "unknown";
  }
}

bool TryParsePlatformTag(std::string_view _svText, EPlatformTag& _reOutTag) noexcept
{
  if (_svText.empty())
  {
    return false;
  }

  if (EqualsTagNormalized(_svText, "generic"))
  {
    _reOutTag = EPlatformTag::Generic;
    return true;
  }
  if (EqualsTagNormalized(_svText, "pc-vulkan"))
  {
    _reOutTag = EPlatformTag::PC_Vulkan;
    return true;
  }
  if (EqualsTagNormalized(_svText, "ios-metal"))
  {
    _reOutTag = EPlatformTag::iOS_Metal;
    return true;
  }
  if (EqualsTagNormalized(_svText, "android-vulkan"))
  {
    _reOutTag = EPlatformTag::Android_Vulkan;
    return true;
  }
  if (EqualsTagNormalized(_svText, "quest-vulkan"))
  {
    _reOutTag = EPlatformTag::Quest_Vulkan;
    return true;
  }
  if (EqualsTagNormalized(_svText, "macos-metal"))
  {
    _reOutTag = EPlatformTag::MacOS_Metal;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile0"))
  {
    _reOutTag = EPlatformTag::Console_Profile0;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile1"))
  {
    _reOutTag = EPlatformTag::Console_Profile1;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile2"))
  {
    _reOutTag = EPlatformTag::Console_Profile2;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile3"))
  {
    _reOutTag = EPlatformTag::Console_Profile3;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile4"))
  {
    _reOutTag = EPlatformTag::Console_Profile4;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile5"))
  {
    _reOutTag = EPlatformTag::Console_Profile5;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile6"))
  {
    _reOutTag = EPlatformTag::Console_Profile6;
    return true;
  }
  if (EqualsTagNormalized(_svText, "console-profile7"))
  {
    _reOutTag = EPlatformTag::Console_Profile7;
    return true;
  }
  if (EqualsTagNormalized(_svText, "custom-target"))
  {
    _reOutTag = EPlatformTag::CustomTargetBase;
    return true;
  }

  return false;
}

// ============================================================================
// CXXHash64
// ============================================================================

CXXHash64::CXXHash64(uint64_t _uSeed) noexcept
{
  Reset(_uSeed);
}

void CXXHash64::Reset(uint64_t _uSeed) noexcept
{
  m_uSeed = _uSeed;
  m_auAccumulators[0] = _uSeed + kXXH64Prime1 + kXXH64Prime2;
  m_auAccumulators[1] = _uSeed + kXXH64Prime2;
  m_auAccumulators[2] = _uSeed;
  m_auAccumulators[3] = _uSeed - kXXH64Prime1;
  m_uTotalLength = 0ull;
  m_uMemSize = 0u;
}

void CXXHash64::Update(const void* _pData, size_t _uSizeBytes) noexcept
{
  if (_pData == nullptr || _uSizeBytes == 0u)
  {
    return;
  }

  const uint8_t* pPtr = static_cast<const uint8_t*>(_pData);
  const uint8_t* const pEnd = pPtr + _uSizeBytes;
  m_uTotalLength += static_cast<uint64_t>(_uSizeBytes);

  if (static_cast<size_t>(m_uMemSize) + _uSizeBytes < 32u)
  {
    std::memcpy(m_auMemBuffer + m_uMemSize, pPtr, _uSizeBytes);
    m_uMemSize += static_cast<uint32_t>(_uSizeBytes);
    return;
  }

  if (m_uMemSize > 0u)
  {
    const size_t uFillBytes = 32u - static_cast<size_t>(m_uMemSize);
    std::memcpy(m_auMemBuffer + m_uMemSize, pPtr, uFillBytes);

    m_auAccumulators[0] = XXH64Round(m_auAccumulators[0], ReadU64LE(m_auMemBuffer + 0u));
    m_auAccumulators[1] = XXH64Round(m_auAccumulators[1], ReadU64LE(m_auMemBuffer + 8u));
    m_auAccumulators[2] = XXH64Round(m_auAccumulators[2], ReadU64LE(m_auMemBuffer + 16u));
    m_auAccumulators[3] = XXH64Round(m_auAccumulators[3], ReadU64LE(m_auMemBuffer + 24u));

    pPtr += uFillBytes;
    m_uMemSize = 0u;
  }

  if (pPtr + 32u <= pEnd)
  {
    const uint8_t* const pLimit = pEnd - 32u;
    uint64_t uV1 = m_auAccumulators[0];
    uint64_t uV2 = m_auAccumulators[1];
    uint64_t uV3 = m_auAccumulators[2];
    uint64_t uV4 = m_auAccumulators[3];

    do
    {
      uV1 = XXH64Round(uV1, ReadU64LE(pPtr + 0u));
      uV2 = XXH64Round(uV2, ReadU64LE(pPtr + 8u));
      uV3 = XXH64Round(uV3, ReadU64LE(pPtr + 16u));
      uV4 = XXH64Round(uV4, ReadU64LE(pPtr + 24u));
      pPtr += 32u;
    } while (pPtr <= pLimit);

    m_auAccumulators[0] = uV1;
    m_auAccumulators[1] = uV2;
    m_auAccumulators[2] = uV3;
    m_auAccumulators[3] = uV4;
  }

  if (pPtr < pEnd)
  {
    const size_t uRemaining = static_cast<size_t>(pEnd - pPtr);
    std::memcpy(m_auMemBuffer, pPtr, uRemaining);
    m_uMemSize = static_cast<uint32_t>(uRemaining);
  }
}

uint64_t CXXHash64::Digest() const noexcept
{
  uint64_t uHash = 0ull;

  if (m_uTotalLength >= 32ull)
  {
    const uint64_t uV1 = m_auAccumulators[0];
    const uint64_t uV2 = m_auAccumulators[1];
    const uint64_t uV3 = m_auAccumulators[2];
    const uint64_t uV4 = m_auAccumulators[3];

    uHash = Rotl64(uV1, 1u) + Rotl64(uV2, 7u) + Rotl64(uV3, 12u) + Rotl64(uV4, 18u);
    uHash = XXH64MergeRound(uHash, uV1);
    uHash = XXH64MergeRound(uHash, uV2);
    uHash = XXH64MergeRound(uHash, uV3);
    uHash = XXH64MergeRound(uHash, uV4);
  }
  else
  {
    uHash = m_uSeed + kXXH64Prime5;
  }

  uHash += m_uTotalLength;

  const uint8_t* pPtr = m_auMemBuffer;
  const uint8_t* const pEnd = m_auMemBuffer + m_uMemSize;

  while (pPtr + 8u <= pEnd)
  {
    const uint64_t uK1 = XXH64Round(0ull, ReadU64LE(pPtr));
    uHash ^= uK1;
    uHash = Rotl64(uHash, 27u) * kXXH64Prime1 + kXXH64Prime4;
    pPtr += 8u;
  }

  if (pPtr + 4u <= pEnd)
  {
    uHash ^= static_cast<uint64_t>(ReadU32LE(pPtr)) * kXXH64Prime1;
    uHash = Rotl64(uHash, 23u) * kXXH64Prime2 + kXXH64Prime3;
    pPtr += 4u;
  }

  while (pPtr < pEnd)
  {
    uHash ^= static_cast<uint64_t>(*pPtr) * kXXH64Prime5;
    uHash = Rotl64(uHash, 11u) * kXXH64Prime1;
    ++pPtr;
  }

  return XXH64Avalanche(uHash);
}

uint64_t ComputeXXHash64(
    const void* _pData,
    size_t _uSizeBytes,
    uint64_t _uSeed) noexcept
{
  CXXHash64 oHasher(_uSeed);
  oHasher.Update(_pData, _uSizeBytes);
  return oHasher.Digest();
}

// ============================================================================
// CAlignedByteBuffer
// ============================================================================

CAlignedByteBuffer::~CAlignedByteBuffer() noexcept
{
  Release();
}

CAlignedByteBuffer::CAlignedByteBuffer(CAlignedByteBuffer&& _roOther) noexcept
    : m_pData(_roOther.m_pData)
    , m_uSize(_roOther.m_uSize)
    , m_uCapacity(_roOther.m_uCapacity)
    , m_uAlignment(_roOther.m_uAlignment)
{
  _roOther.m_pData = nullptr;
  _roOther.m_uSize = 0u;
  _roOther.m_uCapacity = 0u;
  _roOther.m_uAlignment = kSimdBinaryPayloadAlignment;
}

CAlignedByteBuffer& CAlignedByteBuffer::operator=(CAlignedByteBuffer&& _roOther) noexcept
{
  if (this == &_roOther)
  {
    return *this;
  }

  Release();

  m_pData = _roOther.m_pData;
  m_uSize = _roOther.m_uSize;
  m_uCapacity = _roOther.m_uCapacity;
  m_uAlignment = _roOther.m_uAlignment;

  _roOther.m_pData = nullptr;
  _roOther.m_uSize = 0u;
  _roOther.m_uCapacity = 0u;
  _roOther.m_uAlignment = kSimdBinaryPayloadAlignment;

  return *this;
}

bool CAlignedByteBuffer::Reserve(size_t _uCapacityBytes, size_t _uAlignment) noexcept
{
  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    return false;
  }

  const size_t uEffectiveAlign = (_uAlignment < alignof(void*)) ? alignof(void*) : _uAlignment;

  if (_uCapacityBytes == 0u)
  {
    if (m_pData == nullptr)
    {
      m_uAlignment = uEffectiveAlign;
    }
    return true;
  }

  if (m_pData != nullptr && m_uCapacity >= _uCapacityBytes && m_uAlignment >= uEffectiveAlign)
  {
    return true;
  }

  const size_t uNewAlign =
      (m_pData != nullptr && m_uAlignment > uEffectiveAlign) ? m_uAlignment : uEffectiveAlign;
  const size_t uNewCapacity = (_uCapacityBytes > m_uCapacity) ? _uCapacityBytes : m_uCapacity;

  void* pNewData = ::operator new(uNewCapacity, std::align_val_t(uNewAlign), std::nothrow);
  if (pNewData == nullptr)
  {
    return false;
  }

  if (m_pData != nullptr && m_uSize > 0u)
  {
    std::memcpy(pNewData, m_pData, m_uSize);
  }

  if (m_pData != nullptr)
  {
    ::operator delete(m_pData, std::align_val_t(m_uAlignment));
  }

  m_pData = static_cast<uint8_t*>(pNewData);
  m_uCapacity = uNewCapacity;
  m_uAlignment = uNewAlign;
  return true;
}

bool CAlignedByteBuffer::Resize(
    size_t _uSizeBytes,
    size_t _uAlignment,
    bool _bZeroFillNewBytes) noexcept
{
  if (!IsPowerOfTwoAlignment(_uAlignment))
  {
    return false;
  }

  const size_t uEffectiveAlign = (_uAlignment < alignof(void*)) ? alignof(void*) : _uAlignment;

  if (_uSizeBytes > m_uCapacity ||
      (_uSizeBytes > 0u && m_pData == nullptr) ||
      (m_pData != nullptr && m_uAlignment < uEffectiveAlign))
  {
    if (!Reserve(_uSizeBytes, uEffectiveAlign))
    {
      return false;
    }
  }

  if (_bZeroFillNewBytes && _uSizeBytes > m_uSize && m_pData != nullptr)
  {
    std::memset(m_pData + m_uSize, 0, _uSizeBytes - m_uSize);
  }

  m_uSize = _uSizeBytes;
  return true;
}

void CAlignedByteBuffer::Release() noexcept
{
  if (m_pData != nullptr)
  {
    ::operator delete(m_pData, std::align_val_t(m_uAlignment));
    m_pData = nullptr;
  }
  m_uSize = 0u;
  m_uCapacity = 0u;
  m_uAlignment = kSimdBinaryPayloadAlignment;
}

} // namespace assets
