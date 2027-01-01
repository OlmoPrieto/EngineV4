#include "psy/ParticleSystemPool.h"

#include <limits>

namespace psy
{

namespace
{

inline constexpr uint32_t kInvalidBackingSlot = std::numeric_limits<uint32_t>::max();

[[nodiscard]] uint64_t MixSeedSplitMix64(uint64_t _uValue) noexcept
{
  uint64_t uZ = _uValue + 0x9E3779B97F4A7C15ULL;
  uZ = (uZ ^ (uZ >> 30u)) * 0xBF58476D1CE4E5B9ULL;
  uZ = (uZ ^ (uZ >> 27u)) * 0x94D049BB133111EBULL;
  return uZ ^ (uZ >> 31u);
}

} // namespace

bool CParticleSystemPool::Initialize(uint32_t _uMaxInstances)
{
  Shutdown();

  if ((_uMaxInstances == 0u) || (_uMaxInstances > core::containers::kMaxHandleSlots))
  {
    return false;
  }

  m_oActivePool.Reserve(_uMaxInstances);
  m_vctBackingInstances.resize(_uMaxInstances);
  m_vctDormantSlots.reserve(_uMaxInstances);
  for (uint32_t uIdx = _uMaxInstances; uIdx > 0u; --uIdx)
  {
    m_vctDormantSlots.push_back(uIdx - 1u);
  }
  m_vctPendingAutoDestroy.reserve(_uMaxInstances);
  m_uSpawnCounter = 0ULL;
  m_uMaxInstances = _uMaxInstances;
  return true;
}

void CParticleSystemPool::Shutdown() noexcept
{
  m_oActivePool.Clear();
  for (CParticleSystemInstance& roInstance : m_vctBackingInstances)
  {
    roInstance.Shutdown();
  }
  m_vctBackingInstances.clear();
  m_vctDormantSlots.clear();
  m_vctPendingAutoDestroy.clear();
  m_uSpawnCounter = 0ULL;
  m_uMaxInstances = 0u;
}

uint32_t CParticleSystemPool::Prewarm(
    const CParticleSystemAsset& _roAsset,
    uint32_t _uCount,
    ParticleSystemAssetHandle _hAsset) noexcept
{
  if (!IsInitialized() || !_roAsset.Validate())
  {
    return 0u;
  }

  uint32_t uWarmCount = 0u;
  for (uint32_t uSlot : m_vctDormantSlots)
  {
    if (m_vctBackingInstances[uSlot].GetAsset() == &_roAsset)
    {
      ++uWarmCount;
    }
  }

  if (uWarmCount >= _uCount)
  {
    return uWarmCount;
  }

  for (uint32_t uSlot : m_vctDormantSlots)
  {
    if (uWarmCount >= _uCount)
    {
      break;
    }

    CParticleSystemInstance& roInst = m_vctBackingInstances[uSlot];
    if (roInst.GetAsset() == nullptr)
    {
      if (roInst.Initialize(_roAsset, _roAsset.GetConfig().m_uBaseSeed, _hAsset))
      {
        ++uWarmCount;
      }
    }
  }

  return uWarmCount;
}

uint32_t CParticleSystemPool::AcquireDormantBackingSlot(
    const CParticleSystemAsset& _roAsset) noexcept
{
  if (m_vctDormantSlots.empty())
  {
    return kInvalidBackingSlot;
  }

  // First preference: a dormant slot already preallocated for &_roAsset (0 heap allocations).
  for (size_t uRev = m_vctDormantSlots.size(); uRev > 0u; --uRev)
  {
    const size_t uIdx = uRev - 1u;
    const uint32_t uSlot = m_vctDormantSlots[uIdx];
    if (m_vctBackingInstances[uSlot].GetAsset() == &_roAsset)
    {
      m_vctDormantSlots[uIdx] = m_vctDormantSlots.back();
      m_vctDormantSlots.pop_back();
      return uSlot;
    }
  }

  // Second preference: an uninitialized dormant slot (avoids evicting another prewarmed asset).
  for (size_t uRev = m_vctDormantSlots.size(); uRev > 0u; --uRev)
  {
    const size_t uIdx = uRev - 1u;
    const uint32_t uSlot = m_vctDormantSlots[uIdx];
    if (m_vctBackingInstances[uSlot].GetAsset() == nullptr)
    {
      m_vctDormantSlots[uIdx] = m_vctDormantSlots.back();
      m_vctDormantSlots.pop_back();
      return uSlot;
    }
  }

  // Fallback: recycle the most recently returned dormant slot.
  const uint32_t uSlot = m_vctDormantSlots.back();
  m_vctDormantSlots.pop_back();
  return uSlot;
}

uint64_t CParticleSystemPool::ResolveSpawnSeed(
    const CParticleSystemAsset& _roAsset,
    const SParticleSpawnParams& _roParams) noexcept
{
  ++m_uSpawnCounter;

  if (_roParams.m_bUseSeedOverride)
  {
    return _roParams.m_uSeedOverride;
  }

  if (_roAsset.GetConfig().m_bDeterministicSeed)
  {
    return _roAsset.GetConfig().m_uBaseSeed;
  }

  return MixSeedSplitMix64(_roAsset.GetConfig().m_uBaseSeed ^ m_uSpawnCounter);
}

ParticleSystemInstanceHandle CParticleSystemPool::Spawn(
    const CParticleSystemAsset& _roAsset,
    const SParticleSpawnParams& _roParams,
    ParticleSystemAssetHandle _hAsset) noexcept
{
  if (!IsInitialized() || m_vctDormantSlots.empty() || !_roAsset.Validate())
  {
    return ParticleSystemInstanceHandle::Invalid();
  }

  const uint32_t uSlot = AcquireDormantBackingSlot(_roAsset);
  if (uSlot >= m_uMaxInstances)
  {
    return ParticleSystemInstanceHandle::Invalid();
  }

  const uint64_t uSeed = ResolveSpawnSeed(_roAsset, _roParams);
  CParticleSystemInstance& roInst = m_vctBackingInstances[uSlot];

  if (roInst.GetAsset() == &_roAsset)
  {
    roInst.ResetForReuse(uSeed, _roParams.m_bAutoDestroy);
  }
  else
  {
    if (!roInst.Initialize(_roAsset, uSeed, _hAsset))
    {
      m_vctDormantSlots.push_back(uSlot);
      return ParticleSystemInstanceHandle::Invalid();
    }
    roInst.SetAutoDestroy(_roParams.m_bAutoDestroy);
  }

  roInst.SetWorldTransform(_roParams.m_m4WorldTransform, 0.0f, true);
  if (_roParams.m_bAutoPlay)
  {
    roInst.Play();
  }

  const ParticleSystemInstanceHandle hHandle = m_oActivePool.Create(uSlot);
  if (!hHandle.IsValid())
  {
    roInst.ResetForPool();
    m_vctDormantSlots.push_back(uSlot);
    return ParticleSystemInstanceHandle::Invalid();
  }

  return hHandle;
}

bool CParticleSystemPool::Destroy(ParticleSystemInstanceHandle _hInstance) noexcept
{
  uint32_t* puSlot = m_oActivePool.TryGet(_hInstance);
  if (puSlot == nullptr)
  {
    return false;
  }

  const uint32_t uSlot = *puSlot;
  if (!m_oActivePool.Destroy(_hInstance))
  {
    return false;
  }

  m_vctBackingInstances[uSlot].ResetForPool();
  m_vctDormantSlots.push_back(uSlot);
  return true;
}

void CParticleSystemPool::ClearActive() noexcept
{
  while (m_oActivePool.Size() > 0u)
  {
    const ParticleSystemInstanceHandle hHandle = m_oActivePool.DenseHandles()[0];
    (void)Destroy(hHandle);
  }
}

SPoolTickStats CParticleSystemPool::TickAll(
    const SPsyFrameTime& _roFrameTime,
    const IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  SPoolTickStats oPoolStats{};
  m_vctPendingAutoDestroy.clear();

  const uint32_t uActive = m_oActivePool.Size();
  const ParticleSystemInstanceHandle* pHandles = m_oActivePool.DenseHandles();
  const uint32_t* pSlots = m_oActivePool.DenseData();

  for (uint32_t uIdx = 0u; uIdx < uActive; ++uIdx)
  {
    CParticleSystemInstance& roInst = m_vctBackingInstances[pSlots[uIdx]];
    const SParticleTickStats oInstStats = roInst.Tick(_roFrameTime, _pDataProvider, _pJobSystem);

    if (oInstStats.m_bSkippedByFrustumCull)
    {
      ++oPoolStats.m_uInstancesSkippedByCull;
    }
    else
    {
      ++oPoolStats.m_uInstancesTicked;
    }
    oPoolStats.m_uTotalStepsExecuted += oInstStats.m_uStepsExecuted;

    if (roInst.ShouldAutoDestroy())
    {
      m_vctPendingAutoDestroy.push_back(pHandles[uIdx]);
    }
    else
    {
      oPoolStats.m_uTotalAliveParticles += oInstStats.m_uTotalAlive;
    }
  }

  for (const ParticleSystemInstanceHandle hHandle : m_vctPendingAutoDestroy)
  {
    if (Destroy(hHandle))
    {
      ++oPoolStats.m_uInstancesAutoDestroyed;
    }
  }

  m_vctPendingAutoDestroy.clear();
  return oPoolStats;
}

CParticleSystemInstance* CParticleSystemPool::TryGet(
    ParticleSystemInstanceHandle _hInstance) noexcept
{
  uint32_t* puSlot = m_oActivePool.TryGet(_hInstance);
  if (puSlot == nullptr)
  {
    return nullptr;
  }
  return &m_vctBackingInstances[*puSlot];
}

const CParticleSystemInstance* CParticleSystemPool::TryGet(
    ParticleSystemInstanceHandle _hInstance) const noexcept
{
  const uint32_t* puSlot = m_oActivePool.TryGet(_hInstance);
  if (puSlot == nullptr)
  {
    return nullptr;
  }
  return &m_vctBackingInstances[*puSlot];
}

CParticleSystemInstance* CParticleSystemPool::GetActiveInstanceAt(
    uint32_t _uDenseActiveIndex) noexcept
{
  if (_uDenseActiveIndex >= m_oActivePool.Size())
  {
    return nullptr;
  }
  const uint32_t uSlot = m_oActivePool.DenseData()[_uDenseActiveIndex];
  return &m_vctBackingInstances[uSlot];
}

const CParticleSystemInstance* CParticleSystemPool::GetActiveInstanceAt(
    uint32_t _uDenseActiveIndex) const noexcept
{
  if (_uDenseActiveIndex >= m_oActivePool.Size())
  {
    return nullptr;
  }
  const uint32_t uSlot = m_oActivePool.DenseData()[_uDenseActiveIndex];
  return &m_vctBackingInstances[uSlot];
}

} // namespace psy
