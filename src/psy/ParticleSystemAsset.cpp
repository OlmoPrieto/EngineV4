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

void CParticleSystemAsset::Reset() noexcept
{
  m_uSchemaVersion = kPsySchemaVersion;
  m_uContentVersion = 1u;
  m_sName.clear();
  m_oConfig = SParticleSystemConfig{};
  m_oChannelRegistry.ResetToBuiltIns();
  m_vctSets.clear();
  m_vctCurves.clear();
  m_vctColorGradients.clear();
  m_vctExpressions.clear();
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

uint32_t CParticleSystemAsset::AddCurveLut(std::string_view _svName, const CCurveLut& _roLut)
{
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(m_vctCurves.size()); ++uIdx)
  {
    if (m_vctCurves[uIdx].m_sName == _svName)
    {
      m_vctCurves[uIdx].m_oLut = _roLut;
      return uIdx;
    }
  }

  SNamedCurveLut oEntry{};
  oEntry.m_sName.assign(_svName.begin(), _svName.end());
  oEntry.m_oLut = _roLut;
  m_vctCurves.push_back(std::move(oEntry));
  return static_cast<uint32_t>(m_vctCurves.size() - 1u);
}

const CCurveLut* CParticleSystemAsset::FindCurveLut(std::string_view _svName) const noexcept
{
  for (const SNamedCurveLut& roEntry : m_vctCurves)
  {
    if (roEntry.m_sName == _svName)
    {
      return &roEntry.m_oLut;
    }
  }
  return nullptr;
}

uint32_t CParticleSystemAsset::AddColorGradientLut(
    std::string_view _svName,
    const CColorGradientLut& _roLut)
{
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(m_vctColorGradients.size()); ++uIdx)
  {
    if (m_vctColorGradients[uIdx].m_sName == _svName)
    {
      m_vctColorGradients[uIdx].m_oLut = _roLut;
      return uIdx;
    }
  }

  SNamedColorGradientLut oEntry{};
  oEntry.m_sName.assign(_svName.begin(), _svName.end());
  oEntry.m_oLut = _roLut;
  m_vctColorGradients.push_back(std::move(oEntry));
  return static_cast<uint32_t>(m_vctColorGradients.size() - 1u);
}

const CColorGradientLut* CParticleSystemAsset::FindColorGradientLut(std::string_view _svName) const noexcept
{
  for (const SNamedColorGradientLut& roEntry : m_vctColorGradients)
  {
    if (roEntry.m_sName == _svName)
    {
      return &roEntry.m_oLut;
    }
  }
  return nullptr;
}

uint32_t CParticleSystemAsset::AddExpression(SPsyExpressionRecord _oRecord)
{
  m_vctExpressions.push_back(std::move(_oRecord));
  return static_cast<uint32_t>(m_vctExpressions.size() - 1u);
}

bool CParticleSystemAsset::Validate() const noexcept
{
  if (m_uSchemaVersion != kPsySchemaVersion)
  {
    return false;
  }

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
