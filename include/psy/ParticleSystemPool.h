#pragma once

#include "core/containers/Handle.h"
#include "core/containers/ResourcePool.h"
#include "core/math/Mat4.h"
#include "psy/DataProvider.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/PsyClock.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <vector>

namespace psy
{

// Spawn parameters for acquiring a persistent or one-shot CParticleSystemInstance from CParticleSystemPool.
struct SParticleSpawnParams
{
  core::math::Mat4 m_m4WorldTransform = core::math::Mat4::Identity();
  uint64_t m_uSeedOverride = kDefaultPcg32Seed;
  bool m_bUseSeedOverride = false;
  bool m_bAutoDestroy = true;
  bool m_bAutoPlay = true;
};

// Aggregate frame statistics returned by CParticleSystemPool::TickAll.
struct SPoolTickStats
{
  uint32_t m_uInstancesTicked = 0u;
  uint32_t m_uInstancesSkippedByCull = 0u;
  uint32_t m_uInstancesAutoDestroyed = 0u;
  uint32_t m_uTotalAliveParticles = 0u;
  uint32_t m_uTotalStepsExecuted = 0u;
};

// Generational handle-backed pool of CParticleSystemInstances for persistent and one-shot VFX (PLAN_PSY.md §2).
//
// Zero-allocation pooling architecture (F0-02 CResourcePool + persistent backing slots):
// - m_oActivePool (core::containers::CResourcePool<uint32_t, scene::ParticleEmitterTag>) maps generational
//   ParticleSystemInstanceHandles (20-bit index + 12-bit generation) to stable indices in m_vctBackingInstances.
// - Destroying or auto-destroying an instance calls m_oActivePool.Destroy(handle) — immediately advancing
//   the slot's 12-bit generation to catch stale handles (use-after-free) in O(1) — while calling
//   ResetForPool() on the backing CParticleSystemInstance and returning its index to m_vctDormantSlots
//   WITHOUT deallocating its 64B CChannelStore or CEventRingBuffer slabs.
// - Prewarm(asset, count) pre-initializes dormant backing slots for an asset on the cold path so runtime
//   Spawn() -> TickAll() -> autoDestroy -> Spawn() loops execute with strictly 0 dynamic allocations.
class CParticleSystemPool
{
public:
  CParticleSystemPool() noexcept = default;
  ~CParticleSystemPool() noexcept = default;

  CParticleSystemPool(const CParticleSystemPool&) = delete;
  CParticleSystemPool& operator=(const CParticleSystemPool&) = delete;

  CParticleSystemPool(CParticleSystemPool&&) noexcept = default;
  CParticleSystemPool& operator=(CParticleSystemPool&&) noexcept = default;

  // Preallocates _uMaxInstances backing slots, dormant free-list, and generational CResourcePool tables.
  [[nodiscard]] bool Initialize(uint32_t _uMaxInstances);

  // Shuts down all active and dormant instances and releases pool memory.
  void Shutdown() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_uMaxInstances > 0u;
  }

  // Pre-initializes up to _uCount dormant backing slots for _roAsset on the cold path.
  // Returns the number of dormant slots now warm and ready for _roAsset.
  uint32_t Prewarm(
      const CParticleSystemAsset& _roAsset,
      uint32_t _uCount,
      ParticleSystemAssetHandle _hAsset = {}) noexcept;

  // Acquires a dormant backing slot (preferring a slot already warm for &_roAsset), resets/seeds it,
  // assigns _roParams, and returns a generational ParticleSystemInstanceHandle.
  // Returns ParticleSystemInstanceHandle::Invalid() if all m_uMaxInstances slots are active or asset is invalid.
  [[nodiscard]] ParticleSystemInstanceHandle Spawn(
      const CParticleSystemAsset& _roAsset,
      const SParticleSpawnParams& _roParams = {},
      ParticleSystemAssetHandle _hAsset = {}) noexcept;

  // Releases _hInstance back to the dormant pool in O(1), invalidating _hInstance immediately via generation bump
  // while retaining the backing instance's allocated SoA and event slabs for future reuse.
  bool Destroy(ParticleSystemInstanceHandle _hInstance) noexcept;

  // Releases all currently active instances back to the dormant pool (advancing all active handle generations).
  void ClearActive() noexcept;

  // Ticks all active instances densely (respecting per-instance ECullPolicy) and recycles
  // any instance with ShouldAutoDestroy() == true (0 heap allocations).
  SPoolTickStats TickAll(
      const SPsyFrameTime& _roFrameTime,
      const IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;

  [[nodiscard]] bool IsValid(ParticleSystemInstanceHandle _hInstance) const noexcept
  {
    return m_oActivePool.IsValid(_hInstance);
  }

  [[nodiscard]] CParticleSystemInstance* TryGet(ParticleSystemInstanceHandle _hInstance) noexcept;
  [[nodiscard]] const CParticleSystemInstance* TryGet(ParticleSystemInstanceHandle _hInstance) const noexcept;

  [[nodiscard]] uint32_t ActiveCount() const noexcept
  {
    return m_oActivePool.Size();
  }

  [[nodiscard]] uint32_t DormantCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctDormantSlots.size());
  }

  [[nodiscard]] uint32_t MaxInstances() const noexcept
  {
    return m_uMaxInstances;
  }

  // Contiguous array of ActiveCount() live generational handles (order may change on Destroy / autoDestroy).
  [[nodiscard]] const ParticleSystemInstanceHandle* ActiveHandles() const noexcept
  {
    return m_oActivePool.DenseHandles();
  }

  // Direct read/write access by dense active index [0 .. ActiveCount() - 1].
  [[nodiscard]] CParticleSystemInstance* GetActiveInstanceAt(uint32_t _uDenseActiveIndex) noexcept;
  [[nodiscard]] const CParticleSystemInstance* GetActiveInstanceAt(uint32_t _uDenseActiveIndex) const noexcept;

private:
  [[nodiscard]] uint32_t AcquireDormantBackingSlot(const CParticleSystemAsset& _roAsset) noexcept;
  [[nodiscard]] uint64_t ResolveSpawnSeed(
      const CParticleSystemAsset& _roAsset,
      const SParticleSpawnParams& _roParams) noexcept;

  core::containers::CResourcePool<uint32_t, scene::ParticleEmitterTag> m_oActivePool{};
  std::vector<CParticleSystemInstance> m_vctBackingInstances{};
  std::vector<uint32_t> m_vctDormantSlots{};
  std::vector<ParticleSystemInstanceHandle> m_vctPendingAutoDestroy{};
  uint64_t m_uSpawnCounter = 0ULL;
  uint32_t m_uMaxInstances = 0u;
};

using ParticleSystemPool = CParticleSystemPool;

} // namespace psy
