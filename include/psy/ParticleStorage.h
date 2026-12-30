#pragma once

#include "psy/ChannelStore.h"
#include "psy/Pcg32.h"
#include "psy/PsyTypes.h"

#include <cstdint>
#include <type_traits>

namespace psy
{

// Initialization contract for a single ParticleSet's SoA memory, compaction strategy, and PRNG.
struct SParticleStorageConfig
{
  uint32_t m_uMaxParticles = 0u;
  ECompactionMode m_eCompactionMode = ECompactionMode::OverwriteAndPop;
  EOverflowPolicy m_eOverflowPolicy = EOverflowPolicy::DropNew;
  uint64_t m_uSeed = kDefaultPcg32Seed;
  uint64_t m_uStream = kDefaultPcg32Stream;
  const ChannelId* m_puChannels = nullptr;
  uint32_t m_uChannelCount = 0u;
  const CChannelRegistry* m_pRegistry = nullptr;
};

// Flat POD report returned by CParticleStorage::Spawn (zero heap allocations).
// m_oSpawnedSpans exposes 1 or 2 contiguous index spans ready for chunked Initializer execution.
struct SSpawnResult
{
  SActiveSpans m_oSpawnedSpans{};
  uint32_t m_uSpawnedCount = 0u;
  uint32_t m_uDroppedCount = 0u;
  uint32_t m_uRecycledCount = 0u;
};

static_assert(std::is_trivially_copyable_v<SSpawnResult>, "SSpawnResult must be trivially copyable.");

// Per-ParticleSet runtime SoA container unifying CChannelStore, dual compaction, identity, and PCG32.
//
// Architectural invariants:
// 1. Zero per-frame allocations: Initialize() performs the single 64B-aligned CChannelStore allocation;
//    Spawn(), KillAt(), KillBatch(), ReapExpired(), AdvanceAgeAndReap(), and Reset() allocate 0 bytes.
// 2. Mandatory identity & control channels: Initialize() automatically includes BuiltIn::ParticleId,
//    BuiltIn::RibbonId, and BuiltIn::Flags even if omitted from SParticleStorageConfig::m_puChannels.
// 3. Monotonic ParticleID: every newly spawned particle receives m_uNextParticleId++ (>= kFirstParticleId = 1).
// 4. OverwriteAndPop invariants:
//    - Live particles are strictly contiguous in [0 .. m_uOccupiedCount - 1] (m_uVisibleCount == m_uOccupiedCount).
//    - KillAt(i) overwrites slot i with slot (m_uOccupiedCount - 1) and decrements m_uOccupiedCount.
//    - RecycleOldest NEVER evicts while m_uOccupiedCount < m_uMaxParticles; once full, single spawn overwrites
//      the exact slot of minimum ParticleID in-place, and multi-spawn evicts the R particles of smallest
//      ParticleID while compacting survivors so all newly spawned particles form 1 contiguous span.
// 5. RingBufferFIFO invariants:
//    - Occupied ring slots span [m_uHead .. m_uTail) modulo m_uMaxParticles in chronological birth order.
//    - If an interior node (index != m_uHead) dies, it remains in place marked hidden
//      (Flags &= ~kParticleFlagVisible, Flags |= kParticleFlagHiddenDead, and ColorA = 0.0f if allocated)
//      until reaching m_uHead, where PruneDeadHead() pops all consecutive dead head nodes.
//    - RecycleOldest at full capacity overwrites m_uHead in O(1) and advances head/tail (draining any
//      immediately trailing HiddenDead nodes at the new head so m_uHead always points to a live node).
class CParticleStorage
{
public:
  CParticleStorage() noexcept = default;
  ~CParticleStorage() noexcept = default;

  CParticleStorage(const CParticleStorage&) = delete;
  CParticleStorage& operator=(const CParticleStorage&) = delete;

  CParticleStorage(CParticleStorage&&) noexcept = default;
  CParticleStorage& operator=(CParticleStorage&&) noexcept = default;

  // Preallocates the single 64B-aligned CChannelStore slab and seeds the per-set CPcg32 PRNG.
  [[nodiscard]] bool Initialize(const SParticleStorageConfig& _roConfig) noexcept;

  // Releases the underlying CChannelStore memory and resets all counters.
  void Shutdown() noexcept;

  // Clears all active particles, resets monotonic ParticleID / ActiveRibbonId counters, and optionally
  // restores CPcg32 to its initial (seed, stream) — performing zero heap allocations.
  void Reset(bool _bResetRngToInitialSeed = true) noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_oStore.IsInitialized();
  }

  // Spawns up to _uRequestedCount particles tagged with _uRibbonId according to m_eOverflowPolicy.
  // Initializes all active Particle.* channels to descriptor defaults, assigns monotonic ParticleID,
  // sets RibbonId = _uRibbonId and Flags = kParticleFlagVisible, and returns the 1–2 spawned spans.
  [[nodiscard]] SSpawnResult Spawn(uint32_t _uRequestedCount, uint32_t _uRibbonId) noexcept;

  // Overload using the current active ribbon identifier (m_uActiveRibbonId).
  [[nodiscard]] SSpawnResult Spawn(uint32_t _uRequestedCount) noexcept
  {
    return Spawn(_uRequestedCount, m_uActiveRibbonId);
  }

  // Increments and returns m_uActiveRibbonId to mark a topological cut between independent ribbons.
  uint32_t StartNewRibbon() noexcept
  {
    return ++m_uActiveRibbonId;
  }

  void SetActiveRibbonId(uint32_t _uRibbonId) noexcept
  {
    m_uActiveRibbonId = _uRibbonId;
  }

  [[nodiscard]] uint32_t GetActiveRibbonId() const noexcept
  {
    return m_uActiveRibbonId;
  }

  // Kills the particle at raw storage slot _uStorageIndex.
  // Returns false if _uStorageIndex is outside the occupied range (or already HiddenDead in RingBufferFIFO).
  bool KillAt(uint32_t _uStorageIndex) noexcept;

  // Kills an arbitrary batch of storage indices (tolerates unsorted, boundary, and duplicate indices
  // without index-shift corruption or heap allocations). Returns the number of live particles killed.
  uint32_t KillBatch(const uint32_t* _puStorageIndices, uint32_t _uCount) noexcept;

  // Scans active particles and kills/hides any with (Age >= Lifetime) or (Lifetime <= 0.0f).
  // No-op returning 0 if Age or Lifetime channels are not allocated. Zero heap allocations.
  uint32_t ReapExpired() noexcept;

  // Convenience pass: advances Age += _fDt (when _fDt > 0) across active live particles and runs ReapExpired().
  uint32_t AdvanceAgeAndReap(float _fDt) noexcept;

  // Returns 0, 1, or 2 contiguous storage spans covering the active simulation window.
  [[nodiscard]] SActiveSpans GetActiveSpans() const noexcept;

  // Number of currently live, visible particles (excludes HiddenDead interior nodes in RingBufferFIFO).
  [[nodiscard]] uint32_t AliveCount() const noexcept
  {
    return m_uVisibleCount;
  }

  // Total occupied slots in storage (equals AliveCount() in OverwriteAndPop; includes HiddenDead in RingBufferFIFO).
  [[nodiscard]] uint32_t OccupiedCount() const noexcept
  {
    return m_uOccupiedCount;
  }

  // Number of interior dead nodes awaiting FIFO head eviction (always 0 in OverwriteAndPop).
  [[nodiscard]] uint32_t HiddenCount() const noexcept
  {
    return m_uOccupiedCount - m_uVisibleCount;
  }

  [[nodiscard]] uint32_t MaxParticles() const noexcept
  {
    return m_uMaxParticles;
  }

  [[nodiscard]] ECompactionMode GetCompactionMode() const noexcept
  {
    return m_eCompactionMode;
  }

  [[nodiscard]] EOverflowPolicy GetOverflowPolicy() const noexcept
  {
    return m_eOverflowPolicy;
  }

  void SetOverflowPolicy(EOverflowPolicy _ePolicy) noexcept
  {
    m_eOverflowPolicy = _ePolicy;
  }

  [[nodiscard]] uint32_t GetNextParticleId() const noexcept
  {
    return m_uNextParticleId;
  }

  // RingBufferFIFO inspection helpers (in OverwriteAndPop: Head == 0, Tail == m_uOccupiedCount).
  [[nodiscard]] uint32_t HeadIndex() const noexcept
  {
    return m_uHead;
  }

  [[nodiscard]] uint32_t TailIndex() const noexcept
  {
    return m_uTail;
  }

  [[nodiscard]] bool IsIndexOccupied(uint32_t _uStorageIndex) const noexcept;
  [[nodiscard]] bool IsNodeHidden(uint32_t _uStorageIndex) const noexcept;

  [[nodiscard]] CChannelStore& GetStore() noexcept
  {
    return m_oStore;
  }

  [[nodiscard]] const CChannelStore& GetStore() const noexcept
  {
    return m_oStore;
  }

  [[nodiscard]] CPcg32& GetRng() noexcept
  {
    return m_oRng;
  }

  [[nodiscard]] const CPcg32& GetRng() const noexcept
  {
    return m_oRng;
  }

  void Reseed(uint64_t _uSeed, uint64_t _uStream = kDefaultPcg32Stream) noexcept;

private:
  void InitSpawnedSlot(uint32_t _uStorageIndex, uint32_t _uRibbonId) noexcept;
  void InitSpawnedSpan(uint32_t _uOffset, uint32_t _uCount, uint32_t _uRibbonId) noexcept;
  void HideRingNode(uint32_t _uStorageIndex) noexcept;
  void PruneDeadHead() noexcept;
  [[nodiscard]] uint32_t FindOldestSlotInRange(uint32_t _uCount) const noexcept;

  SSpawnResult SpawnOverwriteAndPop(uint32_t _uRequestedCount, uint32_t _uRibbonId) noexcept;
  SSpawnResult SpawnRingBufferFIFO(uint32_t _uRequestedCount, uint32_t _uRibbonId) noexcept;

  CChannelStore m_oStore{};
  CPcg32 m_oRng{};

  uint64_t m_uInitialSeed = kDefaultPcg32Seed;
  uint64_t m_uInitialStream = kDefaultPcg32Stream;

  uint32_t m_uMaxParticles = 0u;
  uint32_t m_uOccupiedCount = 0u;
  uint32_t m_uVisibleCount = 0u;
  uint32_t m_uHead = 0u;
  uint32_t m_uTail = 0u;
  uint32_t m_uNextParticleId = kFirstParticleId;
  uint32_t m_uActiveRibbonId = kDefaultRibbonId;

  ECompactionMode m_eCompactionMode = ECompactionMode::OverwriteAndPop;
  EOverflowPolicy m_eOverflowPolicy = EOverflowPolicy::DropNew;
};

using ParticleStorage = CParticleStorage;

} // namespace psy
