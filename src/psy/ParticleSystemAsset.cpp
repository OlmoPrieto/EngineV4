#include "psy/ParticleSystemAsset.h"

#include "psy/PsySubEmitter.h"

#include <cmath>
#include <cstdint>
#include <utility>

namespace psy
{

namespace
{

void RebasePayloadPointers(
    std::vector<SParticleSetAssetDesc>& _rvctSets,
    const SPsyPayloadBlock16* _pOldBase,
    size_t _uBlockCount,
    const SPsyPayloadBlock16* _pNewBase) noexcept
{
  if ((_pOldBase == nullptr) || (_pNewBase == nullptr) || (_uBlockCount == 0u) || (_pOldBase == _pNewBase))
  {
    return;
  }

  const auto uOldStart = reinterpret_cast<uintptr_t>(_pOldBase);
  const auto uOldEnd = uOldStart + (_uBlockCount * sizeof(SPsyPayloadBlock16));
  const auto uNewStart = reinterpret_cast<uintptr_t>(_pNewBase);

  auto Rebase = [uOldStart, uOldEnd, uNewStart](const void*& _rpPtr) noexcept
  {
    if (_rpPtr == nullptr)
    {
      return;
    }
    const auto uAddr = reinterpret_cast<uintptr_t>(_rpPtr);
    if ((uAddr >= uOldStart) && (uAddr < uOldEnd))
    {
      _rpPtr = reinterpret_cast<const void*>(uNewStart + (uAddr - uOldStart));
    }
  };

  for (SParticleSetAssetDesc& roSet : _rvctSets)
  {
    for (SParticleEmitterBinding& roBind : roSet.m_vctEmitters)
    {
      Rebase(roBind.m_pPayload);
    }
    for (SParticleModuleBinding& roBind : roSet.m_vctInitializers)
    {
      Rebase(roBind.m_pPayload);
    }
    for (SParticleModuleBinding& roBind : roSet.m_vctUpdaters)
    {
      Rebase(roBind.m_pPayload);
    }
    for (SParticleRenderBinding& roBind : roSet.m_vctRenderPackers)
    {
      Rebase(roBind.m_pPayload);
    }
  }
}

} // namespace

CParticleSystemAsset::CParticleSystemAsset(const CParticleSystemAsset& _roOther)
  : m_uSchemaVersion(_roOther.m_uSchemaVersion)
  , m_uContentVersion(_roOther.m_uContentVersion)
  , m_sName(_roOther.m_sName)
  , m_oConfig(_roOther.m_oConfig)
  , m_oChannelRegistry(_roOther.m_oChannelRegistry)
  , m_vctSets(_roOther.m_vctSets)
  , m_vctCurves(_roOther.m_vctCurves)
  , m_vctColorGradients(_roOther.m_vctColorGradients)
  , m_vctExpressions(_roOther.m_vctExpressions)
  , m_vctCompiledPayloads(_roOther.m_vctCompiledPayloads)
{
  RebasePayloadPointers(
      m_vctSets,
      _roOther.m_vctCompiledPayloads.data(),
      _roOther.m_vctCompiledPayloads.size(),
      m_vctCompiledPayloads.data());
}

CParticleSystemAsset& CParticleSystemAsset::operator=(const CParticleSystemAsset& _roOther)
{
  if (this == &_roOther)
  {
    return *this;
  }

  m_uSchemaVersion = _roOther.m_uSchemaVersion;
  m_uContentVersion = _roOther.m_uContentVersion;
  m_sName = _roOther.m_sName;
  m_oConfig = _roOther.m_oConfig;
  m_oChannelRegistry = _roOther.m_oChannelRegistry;
  m_vctSets = _roOther.m_vctSets;
  m_vctCurves = _roOther.m_vctCurves;
  m_vctColorGradients = _roOther.m_vctColorGradients;
  m_vctExpressions = _roOther.m_vctExpressions;
  m_vctCompiledPayloads = _roOther.m_vctCompiledPayloads;

  RebasePayloadPointers(
      m_vctSets,
      _roOther.m_vctCompiledPayloads.data(),
      _roOther.m_vctCompiledPayloads.size(),
      m_vctCompiledPayloads.data());
  return *this;
}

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
  m_vctCompiledPayloads.clear();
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
  const uint32_t uIdx = FindCurveLutIndex(_svName);
  return (uIdx != kInvalidLutIndex) ? &m_vctCurves[uIdx].m_oLut : nullptr;
}

uint32_t CParticleSystemAsset::FindCurveLutIndex(std::string_view _svName) const noexcept
{
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(m_vctCurves.size()); ++uIdx)
  {
    if (m_vctCurves[uIdx].m_sName == _svName)
    {
      return uIdx;
    }
  }
  return kInvalidLutIndex;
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
  const uint32_t uIdx = FindColorGradientLutIndex(_svName);
  return (uIdx != kInvalidLutIndex) ? &m_vctColorGradients[uIdx].m_oLut : nullptr;
}

uint32_t CParticleSystemAsset::FindColorGradientLutIndex(std::string_view _svName) const noexcept
{
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(m_vctColorGradients.size()); ++uIdx)
  {
    if (m_vctColorGradients[uIdx].m_sName == _svName)
    {
      return uIdx;
    }
  }
  return kInvalidLutIndex;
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

  if (!std::isfinite(m_oConfig.m_fDynamicBoundsPadding) || (m_oConfig.m_fDynamicBoundsPadding < 0.0f))
  {
    return false;
  }

  if ((m_oConfig.m_uMaxSubEmitterDepth == 0u) || (m_oConfig.m_uMaxSubEmitterDepth > kMaxSubEmitterDepth))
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
    if (!std::isfinite(roSet.m_fLocationEventInterval) || (roSet.m_fLocationEventInterval < 0.0f))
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

    for (const SPsyEventHandlerAuthoringDesc& roHandler : roSet.m_vctEventHandlers)
    {
      if ((roHandler.m_uSourceSetIndex == kInvalidSetIndex) ||
          (roHandler.m_uSourceSetIndex >= uSetCount))
      {
        return false;
      }
      if (!std::isfinite(roHandler.m_fSpawnProbability) ||
          (roHandler.m_fSpawnProbability < 0.0f) ||
          (roHandler.m_fSpawnProbability > 1.0f))
      {
        return false;
      }
      if (roHandler.m_uSpawnCountMin > roHandler.m_uSpawnCountMax)
      {
        return false;
      }
      if (!std::isfinite(roHandler.m_fInheritVelocityFactor) ||
          !std::isfinite(roHandler.m_fNormalSpeed) ||
          !std::isfinite(roHandler.m_v3PositionOffset.m_fX) ||
          !std::isfinite(roHandler.m_v3PositionOffset.m_fY) ||
          !std::isfinite(roHandler.m_v3PositionOffset.m_fZ))
      {
        return false;
      }
    }

    if ((roSet.m_eBoundsMode == EBoundsMode::Fixed) && !roSet.m_oFixedLocalBounds.IsValid())
    {
      return false;
    }
  }

  const SSubEmitterGraphValidation oGraphVal =
      ValidateSubEmitterGraph(*this, m_oConfig.m_uMaxSubEmitterDepth);
  if (!oGraphVal.m_bValid)
  {
    return false;
  }

  return true;
}

} // namespace psy
