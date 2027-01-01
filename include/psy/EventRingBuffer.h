#pragma once

#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/PsyTypes.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace psy
{

// Simulation event categories emitted into a ParticleSet's CEventRingBuffer (PLAN_PSY.md §2 & §6.1).
enum class EParticleEventType : uint8_t
{
  Death = 0u,     // Emitted in Tick Step 4 when a live particle expires.
  Location = 1u,  // Emitted periodically / by distance for trail & follower sub-emitters.
  Collision = 2u, // Emitted upon ray/BVH contact (F6-05a) or external collision injection.
  Custom = 3u,    // User / bytecode triggered event tagged with m_uCustomEventId.
  Birth = 4u      // Emitted in Tick Step 3 after Initializers complete on newborn particles.
};

// Behaviour when a single frame pushes more events than the preallocated per-buffer capacity.
enum class EEventOverflowPolicy : uint8_t
{
  // True ring-buffer wrap: overwrites the oldest event in the current write buffer in O(1).
  OverwriteOldest = 0u,

  // Rejects excess events once the current write buffer reaches m_uCapacity.
  DropNew = 1u
};

// Exact 64-byte (1 cache line) SIMD-aligned event payload transferred across frames with zero pointers.
struct alignas(16) SParticleEvent
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  uint32_t m_uParticleId = kInvalidParticleId;

  core::math::Vec3 m_v3Velocity = core::math::Vec3::Zero();
  uint32_t m_uRibbonId = kDefaultRibbonId;

  core::math::Vec3 m_v3Normal = core::math::Vec3::Up();
  uint16_t m_uSourceSetIndex = 0u;
  EParticleEventType m_eType = EParticleEventType::Death;
  uint8_t m_uCustomEventId = 0u;

  core::math::Vec4 m_v4Color = core::math::Vec4::One();
};

static_assert(sizeof(SParticleEvent) == 64u, "SParticleEvent must occupy exactly 64 bytes (1 cache line).");
static_assert(alignof(SParticleEvent) == 16u, "SParticleEvent must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SParticleEvent>, "SParticleEvent must be trivially copyable.");
static_assert(std::is_standard_layout_v<SParticleEvent>, "SParticleEvent must have standard layout.");

// Contiguous read-only slice inside CEventRingBuffer's active read half-buffer.
struct SReadEventSpan
{
  const SParticleEvent* m_pEvents = nullptr;
  uint32_t m_uCount = 0u;
};

// Exposes 0, 1, or 2 contiguous chronological event slices from the frozen read buffer
// (1 slice normally; 2 slices [head..capacity) and [0..tail) when OverwriteOldest wrapped around).
struct SReadEventSpans
{
  static constexpr uint32_t kMaxSpans = 2u;

  SReadEventSpan m_aoSpans[kMaxSpans]{};
  uint32_t m_uSpanCount = 0u;

  [[nodiscard]] constexpr uint32_t TotalCount() const noexcept
  {
    uint32_t uTotal = 0u;
    const uint32_t uLimit = (m_uSpanCount <= kMaxSpans) ? m_uSpanCount : kMaxSpans;
    for (uint32_t uIdx = 0u; uIdx < uLimit; ++uIdx)
    {
      uTotal += m_aoSpans[uIdx].m_uCount;
    }
    return uTotal;
  }
};

// Lock-free double-buffered event ring buffer owned per ParticleSet.
//
// Memory & CJobSystem concurrency invariants:
// 1. Preallocates a single 64-byte aligned contiguous slab holding (2 * m_uCapacity) SParticleEvent slots
//    in Initialize() — strictly zero heap allocations in Push(), SwapBuffers(), or Clear().
// 2. Explicit double-buffering (m_uReadBufferIndex != m_uWriteBufferIndex):
//    - During simulation of step/frame N, ONLY the owning ParticleSet worker calls Push() on its writeBuffer.
//    - Concurrently, any number of sub-emitter / child ParticleSet workers may call GetRead*() on this
//      set's frozen readBuffer (populated during step/frame N - 1) with zero locks, zero atomics, and zero data races.
// 3. SwapBuffers() MUST be called exclusively at the single-threaded step/frame sync point: it swaps
//    readBuffer <-> writeBuffer and resets the new writeBuffer to empty in O(1).
class CEventRingBuffer
{
public:
  CEventRingBuffer() noexcept = default;
  ~CEventRingBuffer() noexcept;

  CEventRingBuffer(const CEventRingBuffer&) = delete;
  CEventRingBuffer& operator=(const CEventRingBuffer&) = delete;

  CEventRingBuffer(CEventRingBuffer&& _roOther) noexcept;
  CEventRingBuffer& operator=(CEventRingBuffer&& _roOther) noexcept;

  // Preallocates 2 * _uCapacityPerBuffer events in a single 64B-aligned slab.
  // Passing _uCapacityPerBuffer == 0 is valid (disables event storage with 0 bytes allocated).
  [[nodiscard]] bool Initialize(
      uint32_t _uCapacityPerBuffer,
      EEventOverflowPolicy _eOverflowPolicy = EEventOverflowPolicy::OverwriteOldest) noexcept;

  // Frees the preallocated slab and resets all state.
  void Shutdown() noexcept;

  // Resets both read and write buffers to empty without releasing memory (zero allocations).
  void Clear() noexcept;

  // Single-threaded sync-point flip: promotes current writeBuffer to readBuffer for the upcoming step
  // and clears the new writeBuffer in O(1).
  void SwapBuffers() noexcept;

  // Appends _roEvent to the active writeBuffer according to m_eOverflowPolicy.
  // Never touches readBuffer. Returns false if capacity is 0 or DropNew rejected an overflow event.
  bool Push(const SParticleEvent& _roEvent) noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_bInitialized;
  }

  [[nodiscard]] uint32_t GetCapacity() const noexcept
  {
    return m_uCapacity;
  }

  [[nodiscard]] EEventOverflowPolicy GetOverflowPolicy() const noexcept
  {
    return m_eOverflowPolicy;
  }

  void SetOverflowPolicy(EEventOverflowPolicy _ePolicy) noexcept
  {
    m_eOverflowPolicy = _ePolicy;
  }

  // Frozen read-buffer queries (events produced in previous step/frame N - 1).
  [[nodiscard]] uint32_t GetReadCount() const noexcept
  {
    return m_aoBuffers[m_uReadIndex].m_uCount;
  }

  [[nodiscard]] uint32_t GetReadOverflowCount() const noexcept
  {
    return m_aoBuffers[m_uReadIndex].m_uOverflowCount;
  }

  // Chronological random access into the frozen read buffer (0 = oldest retained event, GetReadCount() - 1 = newest).
  [[nodiscard]] const SParticleEvent& GetReadEvent(uint32_t _uChronologicalIndex) const noexcept;

  // Branchless 1–2 span view of the frozen read buffer in chronological order.
  [[nodiscard]] SReadEventSpans GetReadSpans() const noexcept;

  // Raw base pointer of the read half-buffer slab (nullptr when capacity == 0).
  [[nodiscard]] const SParticleEvent* ReadBufferData() const noexcept;

  // Write-buffer diagnostics (events produced so far in current step/frame N).
  [[nodiscard]] uint32_t GetWriteCount() const noexcept
  {
    return m_aoBuffers[m_uWriteIndex].m_uCount;
  }

  [[nodiscard]] uint32_t GetWriteOverflowCount() const noexcept
  {
    return m_aoBuffers[m_uWriteIndex].m_uOverflowCount;
  }

  // Raw base pointer of the write half-buffer slab (nullptr when capacity == 0; distinct from ReadBufferData()).
  [[nodiscard]] SParticleEvent* WriteBufferData() noexcept;
  [[nodiscard]] const SParticleEvent* WriteBufferData() const noexcept;

  [[nodiscard]] uint32_t GetReadBufferIndex() const noexcept
  {
    return m_uReadIndex;
  }

  [[nodiscard]] uint32_t GetWriteBufferIndex() const noexcept
  {
    return m_uWriteIndex;
  }

private:
  struct SBufferState
  {
    uint32_t m_uHead = 0u;
    uint32_t m_uCount = 0u;
    uint32_t m_uOverflowCount = 0u;
  };

  SParticleEvent* m_pSlab = nullptr;
  uint32_t m_uCapacity = 0u;
  uint32_t m_uReadIndex = 0u;
  uint32_t m_uWriteIndex = 1u;
  SBufferState m_aoBuffers[2]{};
  EEventOverflowPolicy m_eOverflowPolicy = EEventOverflowPolicy::OverwriteOldest;
  bool m_bInitialized = false;
};

using EventRingBuffer = CEventRingBuffer;

} // namespace psy
