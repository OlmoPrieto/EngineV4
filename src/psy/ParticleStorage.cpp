#include "psy/ParticleStorage.h"

namespace psy
{

namespace
{

inline constexpr uint32_t kSmallKillBatchThreshold = 64u;

void SortDescending(uint32_t* _puValues, uint32_t _uCount) noexcept
{
  for (uint32_t uIdx = 1u; uIdx < _uCount; ++uIdx)
  {
    const uint32_t uKey = _puValues[uIdx];
    uint32_t uPos = uIdx;
    while (uPos > 0u && _puValues[uPos - 1u] < uKey)
    {
      _puValues[uPos] = _puValues[uPos - 1u];
      --uPos;
    }
    _puValues[uPos] = uKey;
  }
}

} // namespace

bool CParticleStorage::Initialize(const SParticleStorageConfig& _roConfig) noexcept
{
  Shutdown();

  const CChannelRegistry& roRegistry =
      (_roConfig.m_pRegistry != nullptr) ? *_roConfig.m_pRegistry : CChannelRegistry::GetDefault();

  if (_roConfig.m_uChannelCount > 0u && _roConfig.m_puChannels == nullptr)
  {
    return false;
  }

  bool abSeen[kMaxChannelIds]{};
  ChannelId auMerged[kMaxActiveChannelsPerStore]{};
  uint32_t uMergedCount = 0u;

  const ChannelId auMandatory[3] = {
    ToChannelId(EBuiltInChannel::ParticleId),
    ToChannelId(EBuiltInChannel::RibbonId),
    ToChannelId(EBuiltInChannel::Flags)
  };

  for (ChannelId uId : auMandatory)
  {
    abSeen[uId] = true;
    auMerged[uMergedCount++] = uId;
  }

  for (uint32_t uIdx = 0u; uIdx < _roConfig.m_uChannelCount; ++uIdx)
  {
    const ChannelId uId = _roConfig.m_puChannels[uIdx];
    if (!roRegistry.IsValidChannel(uId))
    {
      return false;
    }
    if (abSeen[uId])
    {
      continue;
    }
    if (uMergedCount >= kMaxActiveChannelsPerStore)
    {
      return false;
    }
    abSeen[uId] = true;
    auMerged[uMergedCount++] = uId;
  }

  if (!m_oStore.Initialize(_roConfig.m_uMaxParticles, auMerged, uMergedCount, roRegistry))
  {
    return false;
  }

  m_uInitialSeed = _roConfig.m_uSeed;
  m_uInitialStream = _roConfig.m_uStream;
  m_oRng.Seed(m_uInitialSeed, m_uInitialStream);

  m_uMaxParticles = _roConfig.m_uMaxParticles;
  m_uOccupiedCount = 0u;
  m_uVisibleCount = 0u;
  m_uHead = 0u;
  m_uTail = 0u;
  m_uNextParticleId = kFirstParticleId;
  m_uActiveRibbonId = kDefaultRibbonId;
  m_eCompactionMode = _roConfig.m_eCompactionMode;
  m_eOverflowPolicy = _roConfig.m_eOverflowPolicy;

  return true;
}

void CParticleStorage::Shutdown() noexcept
{
  m_oStore.Shutdown();
  m_uInitialSeed = kDefaultPcg32Seed;
  m_uInitialStream = kDefaultPcg32Stream;
  m_oRng.Seed(m_uInitialSeed, m_uInitialStream);
  m_uMaxParticles = 0u;
  m_uOccupiedCount = 0u;
  m_uVisibleCount = 0u;
  m_uHead = 0u;
  m_uTail = 0u;
  m_uNextParticleId = kFirstParticleId;
  m_uActiveRibbonId = kDefaultRibbonId;
  m_eCompactionMode = ECompactionMode::OverwriteAndPop;
  m_eOverflowPolicy = EOverflowPolicy::DropNew;
}

void CParticleStorage::Reset(bool _bResetRngToInitialSeed) noexcept
{
  m_uOccupiedCount = 0u;
  m_uVisibleCount = 0u;
  m_uHead = 0u;
  m_uTail = 0u;
  m_uNextParticleId = kFirstParticleId;
  m_uActiveRibbonId = kDefaultRibbonId;

  m_oStore.ResetUniformsToDefaults();

  if (_bResetRngToInitialSeed)
  {
    m_oRng.Seed(m_uInitialSeed, m_uInitialStream);
  }
}

SSpawnResult CParticleStorage::Spawn(uint32_t _uRequestedCount, uint32_t _uRibbonId) noexcept
{
  SSpawnResult oResult{};
  if (_uRequestedCount == 0u)
  {
    return oResult;
  }

  if (!IsInitialized() || m_uMaxParticles == 0u)
  {
    oResult.m_uDroppedCount = _uRequestedCount;
    return oResult;
  }

  if (m_eCompactionMode == ECompactionMode::OverwriteAndPop)
  {
    return SpawnOverwriteAndPop(_uRequestedCount, _uRibbonId);
  }
  return SpawnRingBufferFIFO(_uRequestedCount, _uRibbonId);
}

bool CParticleStorage::KillAt(uint32_t _uStorageIndex) noexcept
{
  if (!IsIndexOccupied(_uStorageIndex))
  {
    return false;
  }

  if (m_eCompactionMode == ECompactionMode::OverwriteAndPop)
  {
    const uint32_t uLastIdx = m_uOccupiedCount - 1u;
    if (_uStorageIndex != uLastIdx)
    {
      m_oStore.CopyParticle(_uStorageIndex, uLastIdx);
    }
    --m_uOccupiedCount;
    m_uVisibleCount = m_uOccupiedCount;
    m_uTail = m_uOccupiedCount;
    return true;
  }

  // RingBufferFIFO
  if (IsNodeHidden(_uStorageIndex))
  {
    return false;
  }

  if (_uStorageIndex == m_uHead)
  {
    HideRingNode(_uStorageIndex);
    m_uHead = (m_uHead + 1u) % m_uMaxParticles;
    --m_uOccupiedCount;
    --m_uVisibleCount;
    PruneDeadHead();
    return true;
  }

  HideRingNode(_uStorageIndex);
  --m_uVisibleCount;
  return true;
}

uint32_t CParticleStorage::KillBatch(const uint32_t* _puStorageIndices, uint32_t _uCount) noexcept
{
  if (!IsInitialized() || _puStorageIndices == nullptr || _uCount == 0u || m_uOccupiedCount == 0u)
  {
    return 0u;
  }

  if (m_eCompactionMode == ECompactionMode::RingBufferFIFO)
  {
    uint32_t uKilled = 0u;
    for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
    {
      if (KillAt(_puStorageIndices[uIdx]))
      {
        ++uKilled;
      }
    }
    return uKilled;
  }

  // OverwriteAndPop: small batch uses stack sort + deduplicate in descending order.
  if (_uCount <= kSmallKillBatchThreshold)
  {
    uint32_t auSorted[kSmallKillBatchThreshold]{};
    uint32_t uValidCount = 0u;

    for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
    {
      const uint32_t uSlot = _puStorageIndices[uIdx];
      if (uSlot < m_uOccupiedCount)
      {
        auSorted[uValidCount++] = uSlot;
      }
    }

    if (uValidCount == 0u)
    {
      return 0u;
    }

    SortDescending(auSorted, uValidCount);

    uint32_t uKilled = 0u;
    uint32_t uPrevSlot = 0xFFFFFFFFu;
    for (uint32_t uIdx = 0u; uIdx < uValidCount; ++uIdx)
    {
      const uint32_t uSlot = auSorted[uIdx];
      if (uSlot == uPrevSlot)
      {
        continue;
      }
      uPrevSlot = uSlot;
      if (KillAt(uSlot))
      {
        ++uKilled;
      }
    }
    return uKilled;
  }

  // OverwriteAndPop: large batch (> 64) marks ParticleId = 0 and sweeps in reverse.
  uint32_t* pParticleIds = m_oStore.GetUInt(EBuiltInChannel::ParticleId);
  if (pParticleIds == nullptr)
  {
    return 0u;
  }

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const uint32_t uSlot = _puStorageIndices[uIdx];
    if (uSlot < m_uOccupiedCount)
    {
      pParticleIds[uSlot] = kInvalidParticleId;
    }
  }

  uint32_t uKilled = 0u;
  for (uint32_t uIdx = m_uOccupiedCount; uIdx > 0u; --uIdx)
  {
    const uint32_t uSlot = uIdx - 1u;
    if (pParticleIds[uSlot] == kInvalidParticleId)
    {
      if (KillAt(uSlot))
      {
        ++uKilled;
      }
    }
  }
  return uKilled;
}

uint32_t CParticleStorage::ReapExpired() noexcept
{
  if (!IsInitialized() || m_uOccupiedCount == 0u)
  {
    return 0u;
  }

  const float* pAge = m_oStore.GetFloat(EBuiltInChannel::Age);
  const float* pLifetime = m_oStore.GetFloat(EBuiltInChannel::Lifetime);
  if (pAge == nullptr || pLifetime == nullptr)
  {
    return 0u;
  }

  if (m_eCompactionMode == ECompactionMode::OverwriteAndPop)
  {
    uint32_t uKilled = 0u;
    for (uint32_t uIdx = m_uOccupiedCount; uIdx > 0u; --uIdx)
    {
      const uint32_t uSlot = uIdx - 1u;
      if (pLifetime[uSlot] <= 0.0f || pAge[uSlot] >= pLifetime[uSlot])
      {
        if (KillAt(uSlot))
        {
          ++uKilled;
        }
      }
    }
    return uKilled;
  }

  // RingBufferFIFO
  const uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);
  const SActiveSpans oSpans = GetActiveSpans();
  uint32_t uKilled = 0u;

  for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
  {
    const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
    for (uint32_t uIdx = 0u; uIdx < roSpan.m_uCount; ++uIdx)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uIdx;
      if (pFlags != nullptr && (pFlags[uSlot] & kParticleFlagHiddenDead) != 0u)
      {
        continue;
      }
      if (pLifetime[uSlot] <= 0.0f || pAge[uSlot] >= pLifetime[uSlot])
      {
        HideRingNode(uSlot);
        --m_uVisibleCount;
        ++uKilled;
      }
    }
  }

  if (uKilled > 0u)
  {
    PruneDeadHead();
  }
  return uKilled;
}

uint32_t CParticleStorage::AdvanceAgeAndReap(float _fDt) noexcept
{
  if (!IsInitialized() || m_uOccupiedCount == 0u)
  {
    return 0u;
  }

  float* pAge = m_oStore.GetFloat(EBuiltInChannel::Age);
  if (pAge != nullptr && _fDt > 0.0f)
  {
    const SActiveSpans oSpans = GetActiveSpans();
    if (m_eCompactionMode == ECompactionMode::OverwriteAndPop)
    {
      for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
      {
        const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
        for (uint32_t uIdx = 0u; uIdx < roSpan.m_uCount; ++uIdx)
        {
          pAge[roSpan.m_uOffset + uIdx] += _fDt;
        }
      }
    }
    else
    {
      const uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);
      for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
      {
        const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
        for (uint32_t uIdx = 0u; uIdx < roSpan.m_uCount; ++uIdx)
        {
          const uint32_t uSlot = roSpan.m_uOffset + uIdx;
          if (pFlags == nullptr || (pFlags[uSlot] & kParticleFlagHiddenDead) == 0u)
          {
            pAge[uSlot] += _fDt;
          }
        }
      }
    }
  }

  return ReapExpired();
}

SActiveSpans CParticleStorage::GetActiveSpans() const noexcept
{
  SActiveSpans oSpans{};
  if (!IsInitialized() || m_uOccupiedCount == 0u || m_uMaxParticles == 0u)
  {
    return oSpans;
  }

  if (m_eCompactionMode == ECompactionMode::OverwriteAndPop)
  {
    oSpans.m_uSpanCount = 1u;
    oSpans.m_aoSpans[0].m_uOffset = 0u;
    oSpans.m_aoSpans[0].m_uCount = m_uOccupiedCount;
    return oSpans;
  }

  const uint32_t uFirstLen = m_uMaxParticles - m_uHead;
  if (m_uOccupiedCount <= uFirstLen)
  {
    oSpans.m_uSpanCount = 1u;
    oSpans.m_aoSpans[0].m_uOffset = m_uHead;
    oSpans.m_aoSpans[0].m_uCount = m_uOccupiedCount;
  }
  else
  {
    oSpans.m_uSpanCount = 2u;
    oSpans.m_aoSpans[0].m_uOffset = m_uHead;
    oSpans.m_aoSpans[0].m_uCount = uFirstLen;
    oSpans.m_aoSpans[1].m_uOffset = 0u;
    oSpans.m_aoSpans[1].m_uCount = m_uOccupiedCount - uFirstLen;
  }
  return oSpans;
}

bool CParticleStorage::IsIndexOccupied(uint32_t _uStorageIndex) const noexcept
{
  if (!IsInitialized() || m_uOccupiedCount == 0u || _uStorageIndex >= m_uMaxParticles)
  {
    return false;
  }

  if (m_eCompactionMode == ECompactionMode::OverwriteAndPop)
  {
    return _uStorageIndex < m_uOccupiedCount;
  }

  if (m_uOccupiedCount == m_uMaxParticles)
  {
    return true;
  }

  if (m_uHead < m_uTail)
  {
    return (_uStorageIndex >= m_uHead) && (_uStorageIndex < m_uTail);
  }
  return (_uStorageIndex >= m_uHead) || (_uStorageIndex < m_uTail);
}

bool CParticleStorage::IsNodeHidden(uint32_t _uStorageIndex) const noexcept
{
  if (!IsIndexOccupied(_uStorageIndex))
  {
    return false;
  }

  const uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);
  return (pFlags != nullptr) && ((pFlags[_uStorageIndex] & kParticleFlagHiddenDead) != 0u);
}

void CParticleStorage::Reseed(uint64_t _uSeed, uint64_t _uStream) noexcept
{
  m_uInitialSeed = _uSeed;
  m_uInitialStream = _uStream;
  m_oRng.Seed(m_uInitialSeed, m_uInitialStream);
}

void CParticleStorage::InitSpawnedSlot(uint32_t _uStorageIndex, uint32_t _uRibbonId) noexcept
{
  m_oStore.ResetParticleToDefaults(_uStorageIndex);

  uint32_t* pIds = m_oStore.GetUInt(EBuiltInChannel::ParticleId);
  uint32_t* pRibbons = m_oStore.GetUInt(EBuiltInChannel::RibbonId);
  uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);

  if (pIds != nullptr)
  {
    pIds[_uStorageIndex] = m_uNextParticleId++;
  }
  if (pRibbons != nullptr)
  {
    pRibbons[_uStorageIndex] = _uRibbonId;
  }
  if (pFlags != nullptr)
  {
    pFlags[_uStorageIndex] = kParticleFlagVisible;
  }
}

void CParticleStorage::InitSpawnedSpan(uint32_t _uOffset, uint32_t _uCount, uint32_t _uRibbonId) noexcept
{
  if (_uCount == 0u)
  {
    return;
  }

  m_oStore.ResetParticleSpanToDefaults(_uOffset, _uCount);

  uint32_t* pIds = m_oStore.GetUInt(EBuiltInChannel::ParticleId);
  uint32_t* pRibbons = m_oStore.GetUInt(EBuiltInChannel::RibbonId);
  uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const uint32_t uSlot = _uOffset + uIdx;
    if (pIds != nullptr)
    {
      pIds[uSlot] = m_uNextParticleId++;
    }
    if (pRibbons != nullptr)
    {
      pRibbons[uSlot] = _uRibbonId;
    }
    if (pFlags != nullptr)
    {
      pFlags[uSlot] = kParticleFlagVisible;
    }
  }
}

void CParticleStorage::HideRingNode(uint32_t _uStorageIndex) noexcept
{
  uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);
  if (pFlags != nullptr)
  {
    pFlags[_uStorageIndex] = (pFlags[_uStorageIndex] & ~kParticleFlagVisible) | kParticleFlagHiddenDead;
  }

  float* pColorA = m_oStore.GetFloat(EBuiltInChannel::ColorA);
  if (pColorA != nullptr)
  {
    pColorA[_uStorageIndex] = 0.0f;
  }
}

void CParticleStorage::PruneDeadHead() noexcept
{
  const uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);
  while (m_uOccupiedCount > 0u && pFlags != nullptr &&
         ((pFlags[m_uHead] & kParticleFlagHiddenDead) != 0u))
  {
    m_uHead = (m_uHead + 1u) % m_uMaxParticles;
    --m_uOccupiedCount;
  }

  if (m_uOccupiedCount == 0u)
  {
    m_uHead = 0u;
    m_uTail = 0u;
    m_uVisibleCount = 0u;
  }
}

uint32_t CParticleStorage::FindOldestSlotInRange(uint32_t _uCount) const noexcept
{
  const uint32_t* pIds = m_oStore.GetUInt(EBuiltInChannel::ParticleId);
  if (pIds == nullptr || _uCount == 0u)
  {
    return 0u;
  }

  uint32_t uBestIdx = 0u;
  uint32_t uMinId = pIds[0u];
  for (uint32_t uIdx = 1u; uIdx < _uCount; ++uIdx)
  {
    if (pIds[uIdx] < uMinId)
    {
      uMinId = pIds[uIdx];
      uBestIdx = uIdx;
    }
  }
  return uBestIdx;
}

SSpawnResult CParticleStorage::SpawnOverwriteAndPop(uint32_t _uRequestedCount, uint32_t _uRibbonId) noexcept
{
  SSpawnResult oResult{};
  const uint32_t uFree = m_uMaxParticles - m_uOccupiedCount;

  if (_uRequestedCount <= uFree)
  {
    const uint32_t uStart = m_uOccupiedCount;
    InitSpawnedSpan(uStart, _uRequestedCount, _uRibbonId);

    m_uOccupiedCount += _uRequestedCount;
    m_uVisibleCount = m_uOccupiedCount;
    m_uTail = m_uOccupiedCount;

    oResult.m_oSpawnedSpans.m_uSpanCount = 1u;
    oResult.m_oSpawnedSpans.m_aoSpans[0] = SSpanRange{uStart, _uRequestedCount};
    oResult.m_uSpawnedCount = _uRequestedCount;
    return oResult;
  }

  if (m_eOverflowPolicy == EOverflowPolicy::DropNew)
  {
    oResult.m_uSpawnedCount = uFree;
    oResult.m_uDroppedCount = _uRequestedCount - uFree;

    if (uFree > 0u)
    {
      const uint32_t uStart = m_uOccupiedCount;
      InitSpawnedSpan(uStart, uFree, _uRibbonId);

      m_uOccupiedCount = m_uMaxParticles;
      m_uVisibleCount = m_uOccupiedCount;
      m_uTail = m_uOccupiedCount;

      oResult.m_oSpawnedSpans.m_uSpanCount = 1u;
      oResult.m_oSpawnedSpans.m_aoSpans[0] = SSpanRange{uStart, uFree};
    }
    return oResult;
  }

  // EOverflowPolicy::RecycleOldest
  if (_uRequestedCount >= m_uMaxParticles)
  {
    const uint32_t uRecycled = m_uOccupiedCount;
    InitSpawnedSpan(0u, m_uMaxParticles, _uRibbonId);

    m_uOccupiedCount = m_uMaxParticles;
    m_uVisibleCount = m_uMaxParticles;
    m_uTail = m_uMaxParticles;

    oResult.m_oSpawnedSpans.m_uSpanCount = 1u;
    oResult.m_oSpawnedSpans.m_aoSpans[0] = SSpanRange{0u, m_uMaxParticles};
    oResult.m_uSpawnedCount = m_uMaxParticles;
    oResult.m_uDroppedCount = _uRequestedCount - m_uMaxParticles;
    oResult.m_uRecycledCount = uRecycled;
    return oResult;
  }

  if (_uRequestedCount == 1u && uFree == 0u)
  {
    const uint32_t uOldestIdx = FindOldestSlotInRange(m_uOccupiedCount);
    InitSpawnedSlot(uOldestIdx, _uRibbonId);

    oResult.m_oSpawnedSpans.m_uSpanCount = 1u;
    oResult.m_oSpawnedSpans.m_aoSpans[0] = SSpanRange{uOldestIdx, 1u};
    oResult.m_uSpawnedCount = 1u;
    oResult.m_uRecycledCount = 1u;
    return oResult;
  }

  const uint32_t uEvictCount = _uRequestedCount - uFree;
  for (uint32_t uIdx = 0u; uIdx < uEvictCount; ++uIdx)
  {
    const uint32_t uOldestIdx = FindOldestSlotInRange(m_uOccupiedCount);
    (void)KillAt(uOldestIdx);
  }

  const uint32_t uStart = m_uOccupiedCount;
  InitSpawnedSpan(uStart, _uRequestedCount, _uRibbonId);

  m_uOccupiedCount = m_uMaxParticles;
  m_uVisibleCount = m_uOccupiedCount;
  m_uTail = m_uOccupiedCount;

  oResult.m_oSpawnedSpans.m_uSpanCount = 1u;
  oResult.m_oSpawnedSpans.m_aoSpans[0] = SSpanRange{uStart, _uRequestedCount};
  oResult.m_uSpawnedCount = _uRequestedCount;
  oResult.m_uRecycledCount = uEvictCount;
  return oResult;
}

SSpawnResult CParticleStorage::SpawnRingBufferFIFO(uint32_t _uRequestedCount, uint32_t _uRibbonId) noexcept
{
  SSpawnResult oResult{};
  const uint32_t uFree = m_uMaxParticles - m_uOccupiedCount;

  auto fnAppendAtTail = [&](uint32_t _uCount) noexcept
  {
    if (_uCount == 0u)
    {
      return;
    }

    const uint32_t uFirstLen = m_uMaxParticles - m_uTail;
    if (_uCount <= uFirstLen)
    {
      InitSpawnedSpan(m_uTail, _uCount, _uRibbonId);
      oResult.m_oSpawnedSpans.m_uSpanCount = 1u;
      oResult.m_oSpawnedSpans.m_aoSpans[0] = SSpanRange{m_uTail, _uCount};
    }
    else
    {
      const uint32_t uSecondLen = _uCount - uFirstLen;
      InitSpawnedSpan(m_uTail, uFirstLen, _uRibbonId);
      InitSpawnedSpan(0u, uSecondLen, _uRibbonId);
      oResult.m_oSpawnedSpans.m_uSpanCount = 2u;
      oResult.m_oSpawnedSpans.m_aoSpans[0] = SSpanRange{m_uTail, uFirstLen};
      oResult.m_oSpawnedSpans.m_aoSpans[1] = SSpanRange{0u, uSecondLen};
    }

    m_uTail = (m_uTail + _uCount) % m_uMaxParticles;
  };

  if (_uRequestedCount <= uFree)
  {
    fnAppendAtTail(_uRequestedCount);
    m_uOccupiedCount += _uRequestedCount;
    m_uVisibleCount += _uRequestedCount;
    oResult.m_uSpawnedCount = _uRequestedCount;
    return oResult;
  }

  if (m_eOverflowPolicy == EOverflowPolicy::DropNew)
  {
    fnAppendAtTail(uFree);
    m_uOccupiedCount += uFree;
    m_uVisibleCount += uFree;
    oResult.m_uSpawnedCount = uFree;
    oResult.m_uDroppedCount = _uRequestedCount - uFree;
    return oResult;
  }

  // EOverflowPolicy::RecycleOldest
  const uint32_t uSpawnCount = (_uRequestedCount <= m_uMaxParticles) ? _uRequestedCount : m_uMaxParticles;
  const uint32_t uDropped = _uRequestedCount - uSpawnCount;
  const uint32_t uEvictSlots = uSpawnCount - uFree;

  const uint32_t* pFlags = m_oStore.GetUInt(EBuiltInChannel::Flags);
  uint32_t uEvictedVisible = 0u;
  for (uint32_t uIdx = 0u; uIdx < uEvictSlots; ++uIdx)
  {
    const uint32_t uSlot = (m_uHead + uIdx) % m_uMaxParticles;
    if (pFlags == nullptr || (pFlags[uSlot] & kParticleFlagHiddenDead) == 0u)
    {
      ++uEvictedVisible;
    }
  }

  m_uHead = (m_uHead + uEvictSlots) % m_uMaxParticles;
  m_uOccupiedCount -= uEvictSlots;
  m_uVisibleCount -= uEvictedVisible;

  fnAppendAtTail(uSpawnCount);
  m_uOccupiedCount += uSpawnCount;
  m_uVisibleCount += uSpawnCount;

  PruneDeadHead();

  oResult.m_uSpawnedCount = uSpawnCount;
  oResult.m_uDroppedCount = uDropped;
  oResult.m_uRecycledCount = uEvictSlots;
  return oResult;
}

} // namespace psy
