#include "psy/ParticleSystemAsset.h"

#include <cmath>
#include <utility>

namespace psy
{

bool SParticleSetAssetDesc::AddChannel(ChannelId _uId) noexcept
{
  if ((_uId == kInvalidChannelId) || (_uId >= kMaxChannelIds))
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < m_uChannelCount; ++uIdx)
  {
    if (m_aoChannels[uIdx] == _uId)
    {
      return true;
    }
  }

  if (m_uChannelCount >= kMaxActiveChannelsPerStore)
  {
    return false;
  }

  m_aoChannels[m_uChannelCount++] = _uId;
  return true;
}

uint16_t CParticleSystemAsset::AddSet(const SParticleSetAssetDesc& _roSetDesc)
{
  if (m_vctSets.size() >= kMaxParticleSetsPerSystem)
  {
    return kInvalidSetIndex;
  }

  const uint16_t uIndex = static_cast<uint16_t>(m_vctSets.size());
  m_vctSets.push_back(_roSetDesc);
  return uIndex;
}

uint16_t CParticleSystemAsset::AddSet(SParticleSetAssetDesc&& _roSetDesc)
{
  if (m_vctSets.size() >= kMaxParticleSetsPerSystem)
  {
    return kInvalidSetIndex;
  }

  const uint16_t uIndex = static_cast<uint16_t>(m_vctSets.size());
  m_vctSets.push_back(std::move(_roSetDesc));
  return uIndex;
}

void CParticleSystemAsset::ClearSets() noexcept
{
  m_vctSets.clear();
}

const SParticleSetAssetDesc* CParticleSystemAsset::GetSet(uint32_t _uSetIndex) const noexcept
{
  if (_uSetIndex >= m_vctSets.size())
  {
    return nullptr;
  }
  return &m_vctSets[_uSetIndex];
}

SParticleSetAssetDesc* CParticleSystemAsset::GetMutableSet(uint32_t _uSetIndex) noexcept
{
  if (_uSetIndex >= m_vctSets.size())
  {
    return nullptr;
  }
  return &m_vctSets[_uSetIndex];
}

ESimulationSpace CParticleSystemAsset::ResolveSetSimulationSpace(uint32_t _uSetIndex) const noexcept
{
  if (_uSetIndex < m_vctSets.size())
  {
    const SParticleSetAssetDesc& roSet = m_vctSets[_uSetIndex];
    if (roSet.m_bOverrideSimulationSpace)
    {
      return roSet.m_eSimulationSpace;
    }
  }
  return m_oConfig.m_eSimulationSpace;
}

bool CParticleSystemAsset::Validate() const noexcept
{
  if (!std::isfinite(m_oConfig.m_fDuration) || (m_oConfig.m_fDuration < 0.0f))
  {
    return false;
  }

  const SPsyClockConfig& roClock = m_oConfig.m_oClockConfig;
  if (!std::isfinite(roClock.m_fFixedDeltaTime) || !(roClock.m_fFixedDeltaTime > 0.0f))
  {
    return false;
  }
  if (!std::isfinite(roClock.m_fMaxDeltaTime) || (roClock.m_fMaxDeltaTime < 0.0f))
  {
    return false;
  }
  if (!std::isfinite(roClock.m_fWarmupTime) || (roClock.m_fWarmupTime < 0.0f))
  {
    return false;
  }
  if (!std::isfinite(roClock.m_fWarmupStepDeltaTime) || !(roClock.m_fWarmupStepDeltaTime > 0.0f))
  {
    return false;
  }

  if ((m_oConfig.m_eBoundsMode == EBoundsMode::Fixed) && !m_oConfig.m_oFixedLocalBounds.IsValid())
  {
    return false;
  }

  if (m_vctSets.size() > kMaxParticleSetsPerSystem)
  {
    return false;
  }

  const uint32_t uSetCount = static_cast<uint32_t>(m_vctSets.size());
  for (uint32_t uIdx = 0u; uIdx < uSetCount; ++uIdx)
  {
    const SParticleSetAssetDesc& roSet = m_vctSets[uIdx];

    if (!std::isfinite(roSet.m_fDuration) || (roSet.m_fDuration < 0.0f))
    {
      return false;
    }
    if (!std::isfinite(roSet.m_fStartDelay) || (roSet.m_fStartDelay < 0.0f))
    {
      return false;
    }
    if (!std::isfinite(roSet.m_fConstantSpawnRate) || (roSet.m_fConstantSpawnRate < 0.0f))
    {
      return false;
    }
    if (!std::isfinite(roSet.m_fBoundsPadding) || (roSet.m_fBoundsPadding < 0.0f))
    {
      return false;
    }

    if ((roSet.m_uSimChunkSize != kTransientChunkSize64) &&
        (roSet.m_uSimChunkSize != kTransientChunkSize128))
    {
      return false;
    }

    if (roSet.m_uChannelCount > kMaxActiveChannelsPerStore)
    {
      return false;
    }

    for (uint32_t uCh = 0u; uCh < roSet.m_uChannelCount; ++uCh)
    {
      if (!m_oChannelRegistry.IsValidChannel(roSet.m_aoChannels[uCh]))
      {
        return false;
      }
    }

    if ((roSet.m_uEventSourceSetIndex != kInvalidSetIndex) &&
        (roSet.m_uEventSourceSetIndex >= uSetCount))
    {
      return false;
    }

    if ((roSet.m_eBoundsMode == EBoundsMode::Fixed) && !roSet.m_oFixedLocalBounds.IsValid())
    {
      return false;
    }
  }

  return true;
}

} // namespace psy
