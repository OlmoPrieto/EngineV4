#pragma once

#include "psy/PsyTypes.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>

namespace psy
{

// Supported L1 stack chunk widths (64 scalars = 256 B = 4 cache lines; 128 scalars = 512 B = 8 cache lines).
inline constexpr uint32_t kTransientChunkSize64 = 64u;
inline constexpr uint32_t kTransientChunkSize128 = 128u;
inline constexpr uint32_t kDefaultTransientChunkSize = kTransientChunkSize128;
inline constexpr uint32_t kDefaultTransientLaneCount = 8u;

// Fixed-capacity, 64-byte aligned L1 stack buffer holding one scalar stream for a particle chunk.
// Passes intermediate module/sampler/bytecode results without polluting or touching CChannelStore.
template <typename TElement, uint32_t uChunkCapacity = kDefaultTransientChunkSize>
struct alignas(kPsyChannelAlignment) STransientChunk
{
  static_assert(sizeof(TElement) == sizeof(uint32_t),
                "STransientChunk only supports 32-bit scalar elements (float, uint32_t, int32_t).");
  static_assert(std::is_trivially_copyable_v<TElement>,
                "STransientChunk element type must be trivially copyable.");
  static_assert(uChunkCapacity == kTransientChunkSize64 || uChunkCapacity == kTransientChunkSize128,
                "STransientChunk capacity must be 64 or 128 particles to stay L1-resident and 64B-multiple.");

  static constexpr uint32_t kCapacity = uChunkCapacity;
  static constexpr size_t kSizeBytes = static_cast<size_t>(uChunkCapacity) * sizeof(TElement);

  alignas(kPsyChannelAlignment) TElement m_aValues[uChunkCapacity]{};

  [[nodiscard]] constexpr TElement* Data() noexcept
  {
    return m_aValues;
  }

  [[nodiscard]] constexpr const TElement* Data() const noexcept
  {
    return m_aValues;
  }

  [[nodiscard]] constexpr TElement& operator[](uint32_t _uIdx) noexcept
  {
    return m_aValues[_uIdx];
  }

  [[nodiscard]] constexpr const TElement& operator[](uint32_t _uIdx) const noexcept
  {
    return m_aValues[_uIdx];
  }

  constexpr void Fill(TElement _oValue, uint32_t _uCount = uChunkCapacity) noexcept
  {
    const uint32_t uClamped = (_uCount <= uChunkCapacity) ? _uCount : uChunkCapacity;
    for (uint32_t uIdx = 0u; uIdx < uClamped; ++uIdx)
    {
      m_aValues[uIdx] = _oValue;
    }
  }

  // Copies _uCount elements from &_pChannelBase[_uStorageOffset] into m_aValues[0 .. _uCount - 1].
  void LoadFrom(const TElement* _pChannelBase, uint32_t _uStorageOffset, uint32_t _uCount) noexcept
  {
    if (_pChannelBase == nullptr || _uCount == 0u)
    {
      return;
    }
    const uint32_t uClamped = (_uCount <= uChunkCapacity) ? _uCount : uChunkCapacity;
    std::memcpy(m_aValues, _pChannelBase + _uStorageOffset, static_cast<size_t>(uClamped) * sizeof(TElement));
  }

  // Copies _uCount elements from m_aValues[0 .. _uCount - 1] into &_pChannelBase[_uStorageOffset].
  void StoreTo(TElement* _pChannelBase, uint32_t _uStorageOffset, uint32_t _uCount) const noexcept
  {
    if (_pChannelBase == nullptr || _uCount == 0u)
    {
      return;
    }
    const uint32_t uClamped = (_uCount <= uChunkCapacity) ? _uCount : uChunkCapacity;
    std::memcpy(_pChannelBase + _uStorageOffset, m_aValues, static_cast<size_t>(uClamped) * sizeof(TElement));
  }
};

using STransientFloatChunk64 = STransientChunk<float, kTransientChunkSize64>;
using STransientUIntChunk64 = STransientChunk<uint32_t, kTransientChunkSize64>;
using STransientIntChunk64 = STransientChunk<int32_t, kTransientChunkSize64>;

using STransientFloatChunk128 = STransientChunk<float, kTransientChunkSize128>;
using STransientUIntChunk128 = STransientChunk<uint32_t, kTransientChunkSize128>;
using STransientIntChunk128 = STransientChunk<int32_t, kTransientChunkSize128>;

using STransientFloatChunk = STransientFloatChunk128;
using STransientUIntChunk = STransientUIntChunk128;
using STransientIntChunk = STransientIntChunk128;

static_assert(alignof(STransientFloatChunk64) == kPsyChannelAlignment,
              "STransientFloatChunk64 must be 64-byte aligned.");
static_assert(sizeof(STransientFloatChunk64) == 256u,
              "STransientFloatChunk64 must occupy 256 bytes (4 cache lines).");
static_assert(alignof(STransientFloatChunk128) == kPsyChannelAlignment,
              "STransientFloatChunk128 must be 64-byte aligned.");
static_assert(sizeof(STransientFloatChunk128) == 512u,
              "STransientFloatChunk128 must occupy 512 bytes (8 cache lines).");

// Stack-only L1 scratchpad providing uMaxLanes 64-byte aligned scalar registers per worker thread.
// At default settings (128 particles x 8 lanes = 4096 bytes + 64B header), fits comfortably in 32 KiB L1d.
// Heap allocation is explicitly deleted to enforce stack lifetime.
template <uint32_t uChunkCapacity = kDefaultTransientChunkSize,
          uint32_t uMaxLanes = kDefaultTransientLaneCount>
struct alignas(kPsyChannelAlignment) STransientScratchPad
{
  static_assert(uChunkCapacity == kTransientChunkSize64 || uChunkCapacity == kTransientChunkSize128,
                "STransientScratchPad chunk capacity must be 64 or 128.");
  static_assert(uMaxLanes >= 1u && uMaxLanes <= 32u,
                "STransientScratchPad lane count must stay bounded within L1 cache.");

  static constexpr uint32_t kChunkCapacity = uChunkCapacity;
  static constexpr uint32_t kMaxLanes = uMaxLanes;
  static constexpr uint32_t kInvalidLane = 0xFFFFFFFFu;
  static constexpr size_t kLaneByteSize = static_cast<size_t>(uChunkCapacity) * sizeof(uint32_t);

  struct alignas(kPsyChannelAlignment) SLaneStorage
  {
    std::byte m_abBytes[kLaneByteSize]{};
  };

  SLaneStorage m_aoLanes[uMaxLanes]{};
  uint32_t m_uAcquiredLaneCount = 0u;

  // Forbid dynamic heap allocation: transient scratchpads must live on the worker stack.
  static void* operator new(size_t) = delete;
  static void* operator new[](size_t) = delete;
  static void* operator new(size_t, std::align_val_t) = delete;
  static void* operator new[](size_t, std::align_val_t) = delete;

  constexpr void ResetLanes() noexcept
  {
    m_uAcquiredLaneCount = 0u;
  }

  // Acquires the next free scratch lane for the current chunk, or kInvalidLane if exhausted.
  [[nodiscard]] constexpr uint32_t AcquireLane() noexcept
  {
    if (m_uAcquiredLaneCount >= uMaxLanes)
    {
      return kInvalidLane;
    }
    return m_uAcquiredLaneCount++;
  }

  [[nodiscard]] float* GetFloatLane(uint32_t _uLaneIndex) noexcept
  {
    if (_uLaneIndex >= uMaxLanes)
    {
      return nullptr;
    }
    return reinterpret_cast<float*>(m_aoLanes[_uLaneIndex].m_abBytes);
  }

  [[nodiscard]] const float* GetFloatLane(uint32_t _uLaneIndex) const noexcept
  {
    if (_uLaneIndex >= uMaxLanes)
    {
      return nullptr;
    }
    return reinterpret_cast<const float*>(m_aoLanes[_uLaneIndex].m_abBytes);
  }

  [[nodiscard]] uint32_t* GetUIntLane(uint32_t _uLaneIndex) noexcept
  {
    if (_uLaneIndex >= uMaxLanes)
    {
      return nullptr;
    }
    return reinterpret_cast<uint32_t*>(m_aoLanes[_uLaneIndex].m_abBytes);
  }

  [[nodiscard]] const uint32_t* GetUIntLane(uint32_t _uLaneIndex) const noexcept
  {
    if (_uLaneIndex >= uMaxLanes)
    {
      return nullptr;
    }
    return reinterpret_cast<const uint32_t*>(m_aoLanes[_uLaneIndex].m_abBytes);
  }

  [[nodiscard]] int32_t* GetIntLane(uint32_t _uLaneIndex) noexcept
  {
    if (_uLaneIndex >= uMaxLanes)
    {
      return nullptr;
    }
    return reinterpret_cast<int32_t*>(m_aoLanes[_uLaneIndex].m_abBytes);
  }

  [[nodiscard]] const int32_t* GetIntLane(uint32_t _uLaneIndex) const noexcept
  {
    if (_uLaneIndex >= uMaxLanes)
    {
      return nullptr;
    }
    return reinterpret_cast<const int32_t*>(m_aoLanes[_uLaneIndex].m_abBytes);
  }
};

using STransientScratchPad64 = STransientScratchPad<kTransientChunkSize64, kDefaultTransientLaneCount>;
using STransientScratchPad128 = STransientScratchPad<kTransientChunkSize128, kDefaultTransientLaneCount>;

static_assert(alignof(STransientScratchPad64) == kPsyChannelAlignment,
              "STransientScratchPad64 must be 64-byte aligned.");
static_assert(alignof(STransientScratchPad128) == kPsyChannelAlignment,
              "STransientScratchPad128 must be 64-byte aligned.");

} // namespace psy
