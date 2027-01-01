#include "psy/ParticleSystemInstance.h"

#include "core/jobs/JobSystem.h"

#include "core/math/Quat.h"
#include "core/math/Vec4.h"
#include "psy/PsyCulling.h"
#include "psy/PsyModules.h"

#include <cmath>
#include <utility>

namespace psy
{

namespace
{

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _rv3) noexcept
{
  return std::isfinite(_rv3.m_fX) && std::isfinite(_rv3.m_fY) && std::isfinite(_rv3.m_fZ);
}

[[nodiscard]] core::math::AABB MakeOriginFallbackBounds(
    const core::math::Vec3& _rv3Origin,
    float _fPadding) noexcept
{
  const float fSafePad = (std::isfinite(_fPadding) && (_fPadding > 0.0f)) ? _fPadding : 0.0f;
  const core::math::Vec3 v3Origin = IsFiniteVec3(_rv3Origin) ? _rv3Origin : core::math::Vec3::Zero();
  const core::math::Vec3 v3Pad(fSafePad, fSafePad, fSafePad);
  return core::math::AABB(v3Origin - v3Pad, v3Origin + v3Pad);
}

} // namespace

CParticleSystemInstance::CParticleSystemInstance(CParticleSystemInstance&& _roOther) noexcept
  : m_m4PrevWorldTransform(_roOther.m_m4PrevWorldTransform)
  , m_m4CurrWorldTransform(_roOther.m_m4CurrWorldTransform)
  , m_v3WorldVelocity(_roOther.m_v3WorldVelocity)
  , m_oWorldBounds(_roOther.m_oWorldBounds)
  , m_pAsset(_roOther.m_pAsset)
  , m_hAsset(_roOther.m_hAsset)
  , m_uBoundAssetVersion(_roOther.m_uBoundAssetVersion)
  , m_oClock(_roOther.m_oClock)
  , m_oBlackboard(_roOther.m_oBlackboard)
  , m_vctSets(std::move(_roOther.m_vctSets))
  , m_vctEventBufferPtrs(std::move(_roOther.m_vctEventBufferPtrs))
  , m_uInstanceSeed(_roOther.m_uInstanceSeed)
  , m_uCompletedSteps(_roOther.m_uCompletedSteps)
  , m_fSystemAge(_roOther.m_fSystemAge)
  , m_uSystemLoopCount(_roOther.m_uSystemLoopCount)
  , m_eState(_roOther.m_eState)
  , m_bWasStoppingBeforePause(_roOther.m_bWasStoppingBeforePause)
  , m_bAutoDestroy(_roOther.m_bAutoDestroy)
  , m_bWarmupPending(_roOther.m_bWarmupPending)
  , m_bHasPrevTransform(_roOther.m_bHasPrevTransform)
  , m_bHasActiveBounds(_roOther.m_bHasActiveBounds)
  , m_bFrustumCulled(_roOther.m_bFrustumCulled)
{
  const size_t uSetCount = m_vctSets.size();
  if (m_vctEventBufferPtrs.size() == uSetCount)
  {
    for (size_t uIdx = 0u; uIdx < uSetCount; ++uIdx)
    {
      m_vctEventBufferPtrs[uIdx] = &m_vctSets[uIdx].m_oEvents;
    }
  }

  _roOther.m_pAsset = nullptr;
  _roOther.m_hAsset = {};
  _roOther.m_uBoundAssetVersion = 0u;
  _roOther.m_eState = EPlaybackState::Stopped;
  _roOther.m_bWasStoppingBeforePause = false;
  _roOther.m_bAutoDestroy = false;
  _roOther.m_bWarmupPending = false;
  _roOther.m_bHasPrevTransform = false;
  _roOther.m_bHasActiveBounds = false;
  _roOther.m_bFrustumCulled = false;
  _roOther.m_fSystemAge = 0.0f;
  _roOther.m_uSystemLoopCount = 0u;
  _roOther.m_uCompletedSteps = 0ULL;
  _roOther.m_vctSets.clear();
  _roOther.m_vctEventBufferPtrs.clear();
}

CParticleSystemInstance& CParticleSystemInstance::operator=(CParticleSystemInstance&& _roOther) noexcept
{
  if (this == &_roOther)
  {
    return *this;
  }

  Shutdown();

  m_m4PrevWorldTransform = _roOther.m_m4PrevWorldTransform;
  m_m4CurrWorldTransform = _roOther.m_m4CurrWorldTransform;
  m_v3WorldVelocity = _roOther.m_v3WorldVelocity;
  m_oWorldBounds = _roOther.m_oWorldBounds;
  m_pAsset = _roOther.m_pAsset;
  m_hAsset = _roOther.m_hAsset;
  m_uBoundAssetVersion = _roOther.m_uBoundAssetVersion;
  m_oClock = _roOther.m_oClock;
  m_oBlackboard = _roOther.m_oBlackboard;
  m_vctSets = std::move(_roOther.m_vctSets);
  m_vctEventBufferPtrs = std::move(_roOther.m_vctEventBufferPtrs);
  m_uInstanceSeed = _roOther.m_uInstanceSeed;
  m_uCompletedSteps = _roOther.m_uCompletedSteps;
  m_fSystemAge = _roOther.m_fSystemAge;
  m_uSystemLoopCount = _roOther.m_uSystemLoopCount;
  m_eState = _roOther.m_eState;
  m_bWasStoppingBeforePause = _roOther.m_bWasStoppingBeforePause;
  m_bAutoDestroy = _roOther.m_bAutoDestroy;
  m_bWarmupPending = _roOther.m_bWarmupPending;
  m_bHasPrevTransform = _roOther.m_bHasPrevTransform;
  m_bHasActiveBounds = _roOther.m_bHasActiveBounds;
  m_bFrustumCulled = _roOther.m_bFrustumCulled;

  const size_t uSetCount = m_vctSets.size();
  if (m_vctEventBufferPtrs.size() == uSetCount)
  {
    for (size_t uIdx = 0u; uIdx < uSetCount; ++uIdx)
    {
      m_vctEventBufferPtrs[uIdx] = &m_vctSets[uIdx].m_oEvents;
    }
  }

  _roOther.m_pAsset = nullptr;
  _roOther.m_hAsset = {};
  _roOther.m_uBoundAssetVersion = 0u;
  _roOther.m_eState = EPlaybackState::Stopped;
  _roOther.m_bWasStoppingBeforePause = false;
  _roOther.m_bAutoDestroy = false;
  _roOther.m_bWarmupPending = false;
  _roOther.m_bHasPrevTransform = false;
  _roOther.m_bHasActiveBounds = false;
  _roOther.m_bFrustumCulled = false;
  _roOther.m_fSystemAge = 0.0f;
  _roOther.m_uSystemLoopCount = 0u;
  _roOther.m_uCompletedSteps = 0ULL;
  _roOther.m_vctSets.clear();
  _roOther.m_vctEventBufferPtrs.clear();

  return *this;
}

bool CParticleSystemInstance::CanReuseAllocatedSets(const CParticleSystemAsset& _roAsset) const noexcept
{
  if ((m_pAsset != &_roAsset) || (m_uBoundAssetVersion != _roAsset.GetContentVersion()))
  {
    return false;
  }

  const uint32_t uSetCount = _roAsset.GetSetCount();
  if (m_vctSets.size() != uSetCount)
  {
    return false;
  }

  for (uint32_t uIdx = 0u; uIdx < uSetCount; ++uIdx)
  {
    const SParticleSetAssetDesc* pDesc = _roAsset.GetSet(uIdx);
    if (pDesc == nullptr)
    {
      return false;
    }

    const SParticleSetRuntimeState& roSet = m_vctSets[uIdx];
    if (!roSet.m_oStorage.IsInitialized() ||
        (roSet.m_oStorage.MaxParticles() != pDesc->m_uMaxParticles) ||
        (roSet.m_oStorage.GetCompactionMode() != pDesc->m_eCompactionMode))
    {
      return false;
    }

    if (!roSet.m_oEvents.IsInitialized() ||
        (roSet.m_oEvents.GetCapacity() != pDesc->m_uEventBufferCapacity))
    {
      return false;
    }
  }

  return true;
}

bool CParticleSystemInstance::Initialize(
    const CParticleSystemAsset& _roAsset,
    uint64_t _uSeed,
    ParticleSystemAssetHandle _hAsset) noexcept
{
  if (!_roAsset.Validate())
  {
    return false;
  }

  if (CanReuseAllocatedSets(_roAsset))
  {
    m_hAsset = _hAsset;
    m_uBoundAssetVersion = _roAsset.GetContentVersion();
    m_uInstanceSeed = _uSeed;
    m_oClock.Configure(_roAsset.GetConfig().m_oClockConfig);
    m_oBlackboard.Clear();
    m_oBlackboard.SetParent(nullptr);
    m_m4PrevWorldTransform = core::math::Mat4::Identity();
    m_m4CurrWorldTransform = core::math::Mat4::Identity();
    m_v3WorldVelocity = core::math::Vec3::Zero();
    m_bHasPrevTransform = false;
    m_bAutoDestroy = false;
    m_bFrustumCulled = false;
    ResetRuntimeState(true);
    m_eState = EPlaybackState::Stopped;
    return true;
  }

  Shutdown();

  const uint32_t uSetCount = _roAsset.GetSetCount();
  m_vctSets.resize(uSetCount);
  m_vctEventBufferPtrs.resize(uSetCount, nullptr);

  for (uint32_t uIdx = 0u; uIdx < uSetCount; ++uIdx)
  {
    const SParticleSetAssetDesc& roDesc = *_roAsset.GetSet(uIdx);
    SParticleSetRuntimeState& roSet = m_vctSets[uIdx];

    SParticleStorageConfig oStorageCfg{};
    oStorageCfg.m_uMaxParticles = roDesc.m_uMaxParticles;
    oStorageCfg.m_eCompactionMode = roDesc.m_eCompactionMode;
    oStorageCfg.m_eOverflowPolicy = roDesc.m_eOverflowPolicy;
    oStorageCfg.m_uSeed = _uSeed;
    oStorageCfg.m_uStream = kDefaultPcg32Stream + static_cast<uint64_t>(uIdx) + roDesc.m_uStreamSalt;
    oStorageCfg.m_puChannels = roDesc.m_aoChannels;
    oStorageCfg.m_uChannelCount = roDesc.m_uChannelCount;
    oStorageCfg.m_pRegistry = &_roAsset.GetChannelRegistry();

    if (!roSet.m_oStorage.Initialize(oStorageCfg))
    {
      Shutdown();
      return false;
    }

    if (!roSet.m_oEvents.Initialize(roDesc.m_uEventBufferCapacity, roDesc.m_eEventOverflowPolicy))
    {
      Shutdown();
      return false;
    }

    m_vctEventBufferPtrs[uIdx] = &roSet.m_oEvents;
  }

  m_pAsset = &_roAsset;
  m_hAsset = _hAsset;
  m_uBoundAssetVersion = _roAsset.GetContentVersion();
  m_uInstanceSeed = _uSeed;
  m_oClock.Configure(_roAsset.GetConfig().m_oClockConfig);
  m_oBlackboard.Clear();
  m_oBlackboard.SetParent(nullptr);
  m_m4PrevWorldTransform = core::math::Mat4::Identity();
  m_m4CurrWorldTransform = core::math::Mat4::Identity();
  m_v3WorldVelocity = core::math::Vec3::Zero();
  m_bHasPrevTransform = false;
  m_bAutoDestroy = false;
  m_bFrustumCulled = false;
  ResetRuntimeState(true);
  m_eState = EPlaybackState::Stopped;
  return true;
}

void CParticleSystemInstance::Shutdown() noexcept
{
  for (SParticleSetRuntimeState& roSet : m_vctSets)
  {
    roSet.m_oStorage.Shutdown();
    roSet.m_oEvents.Shutdown();
  }

  m_vctSets.clear();
  m_vctEventBufferPtrs.clear();

  m_pAsset = nullptr;
  m_hAsset = {};
  m_uBoundAssetVersion = 0u;
  m_oClock.Reset();
  m_oBlackboard.Clear();
  m_oBlackboard.SetParent(nullptr);

  m_m4PrevWorldTransform = core::math::Mat4::Identity();
  m_m4CurrWorldTransform = core::math::Mat4::Identity();
  m_v3WorldVelocity = core::math::Vec3::Zero();
  m_oWorldBounds = core::math::AABB();

  m_uInstanceSeed = kDefaultPcg32Seed;
  m_uCompletedSteps = 0ULL;
  m_fSystemAge = 0.0f;
  m_uSystemLoopCount = 0u;

  m_eState = EPlaybackState::Stopped;
  m_bWasStoppingBeforePause = false;
  m_bAutoDestroy = false;
  m_bWarmupPending = false;
  m_bHasPrevTransform = false;
  m_bHasActiveBounds = false;
  m_bFrustumCulled = false;
}

bool CParticleSystemInstance::SyncWithAsset(
    const CParticleSystemAsset& _roAsset,
    bool _bPreservePlaybackState) noexcept
{
  if (!_roAsset.Validate())
  {
    return false;
  }

  if ((m_pAsset == &_roAsset) && (m_uBoundAssetVersion == _roAsset.GetContentVersion()))
  {
    return true;
  }

  const uint64_t uSavedSeed = m_uInstanceSeed;
  const ParticleSystemAssetHandle hSavedHandle = m_hAsset;
  const core::math::Mat4 m4SavedPrevTransform = m_m4PrevWorldTransform;
  const core::math::Mat4 m4SavedCurrTransform = m_m4CurrWorldTransform;
  const core::math::Vec3 v3SavedVelocity = m_v3WorldVelocity;
  const bool bSavedHasPrevTransform = m_bHasPrevTransform;
  const bool bSavedAutoDestroy = m_bAutoDestroy;
  const EPlaybackState eSavedState = m_eState;
  const bool bWasPlayingOrStopping =
      (eSavedState == EPlaybackState::Playing) || (eSavedState == EPlaybackState::Stopping);
  const bool bWasPaused = (eSavedState == EPlaybackState::Paused);

  if (!Initialize(_roAsset, uSavedSeed, hSavedHandle))
  {
    return false;
  }

  m_m4PrevWorldTransform = m4SavedPrevTransform;
  m_m4CurrWorldTransform = m4SavedCurrTransform;
  m_v3WorldVelocity = v3SavedVelocity;
  m_bHasPrevTransform = bSavedHasPrevTransform;
  m_bAutoDestroy = bSavedAutoDestroy;

  const core::math::Vec3 v3Origin = m_m4CurrWorldTransform.TransformPoint(core::math::Vec3::Zero());
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(m_vctSets.size()); ++uIdx)
  {
    SParticleSetRuntimeState& roSet = m_vctSets[uIdx];
    const SParticleSetAssetDesc* pDesc = m_pAsset->GetSet(uIdx);
    const float fPad = (pDesc != nullptr) ? pDesc->m_fBoundsPadding : 0.0f;
    if ((pDesc != nullptr) && (pDesc->m_eBoundsMode == EBoundsMode::Fixed))
    {
      roSet.m_oLocalBounds = pDesc->m_oFixedLocalBounds;
      roSet.m_oWorldBounds = pDesc->m_oFixedLocalBounds.Transform(m_m4CurrWorldTransform);
      roSet.m_bHasActiveBounds = true;
    }
    else
    {
      roSet.m_oLocalBounds = MakeOriginFallbackBounds(core::math::Vec3::Zero(), fPad);
      roSet.m_oWorldBounds = MakeOriginFallbackBounds(v3Origin, fPad);
      roSet.m_bHasActiveBounds = false;
    }
  }
  RecomputeSystemWorldBounds();

  if (_bPreservePlaybackState)
  {
    if (bWasPlayingOrStopping)
    {
      Play();
    }
    else if (bWasPaused)
    {
      Play();
      Pause();
    }
  }

  return true;
}

void CParticleSystemInstance::ResetForReuse(uint64_t _uNewSeed, bool _bAutoDestroy) noexcept
{
  if (m_pAsset == nullptr)
  {
    return;
  }

  m_uInstanceSeed = _uNewSeed;
  m_bAutoDestroy = _bAutoDestroy;
  m_oBlackboard.Clear();
  m_oBlackboard.SetParent(nullptr);
  m_m4PrevWorldTransform = core::math::Mat4::Identity();
  m_m4CurrWorldTransform = core::math::Mat4::Identity();
  m_v3WorldVelocity = core::math::Vec3::Zero();
  m_bHasPrevTransform = false;
  m_bFrustumCulled = false;
  m_oClock.Configure(m_pAsset->GetConfig().m_oClockConfig);
  ResetRuntimeState(true);
  m_eState = EPlaybackState::Stopped;
}

void CParticleSystemInstance::ResetForPool() noexcept
{
  if (m_pAsset == nullptr)
  {
    return;
  }

  m_bAutoDestroy = false;
  m_oBlackboard.Clear();
  m_oBlackboard.SetParent(nullptr);
  m_m4PrevWorldTransform = core::math::Mat4::Identity();
  m_m4CurrWorldTransform = core::math::Mat4::Identity();
  m_v3WorldVelocity = core::math::Vec3::Zero();
  m_bHasPrevTransform = false;
  m_bFrustumCulled = false;
  ResetRuntimeState(false);
  m_eState = EPlaybackState::Stopped;
}

void CParticleSystemInstance::ResetRuntimeState(bool _bResetRngToInitialSeed) noexcept
{
  m_oClock.Reset();
  m_fSystemAge = 0.0f;
  m_uSystemLoopCount = 0u;
  m_uCompletedSteps = 0ULL;
  m_bWasStoppingBeforePause = false;
  m_bWarmupPending =
      (m_pAsset != nullptr) && (m_pAsset->GetConfig().m_oClockConfig.m_fWarmupTime > 0.0f);
  m_m4PrevWorldTransform = m_m4CurrWorldTransform;
  m_v3WorldVelocity = core::math::Vec3::Zero();

  const core::math::Vec3 v3Origin = m_m4CurrWorldTransform.TransformPoint(core::math::Vec3::Zero());

  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(m_vctSets.size()); ++uIdx)
  {
    SParticleSetRuntimeState& roSet = m_vctSets[uIdx];
    const SParticleSetAssetDesc* pDesc = (m_pAsset != nullptr) ? m_pAsset->GetSet(uIdx) : nullptr;

    roSet.m_oStorage.Reset(false);
    if (_bResetRngToInitialSeed && (pDesc != nullptr))
    {
      const uint64_t uStream =
          kDefaultPcg32Stream + static_cast<uint64_t>(uIdx) + pDesc->m_uStreamSalt;
      roSet.m_oStorage.Reseed(m_uInstanceSeed, uStream);
    }

    roSet.m_oEvents.Clear();
    roSet.m_oBurstState.Reset();
    roSet.m_fSetAge = 0.0f;
    roSet.m_fDelayElapsed = 0.0f;
    roSet.m_fSpawnAccumulator = 0.0f;
    roSet.m_fLocationEventAccumulator = 0.0f;
    roSet.m_uSetLoopCount = 0u;
    roSet.m_uPendingManualBurstCount = 0u;
    roSet.m_uLastPackedRenderCount = 0u;
    roSet.m_bEmitting = false;
    roSet.m_bDurationExpired = false;
    roSet.m_bInitialBurstFired = false;

    const float fPad = (pDesc != nullptr) ? pDesc->m_fBoundsPadding : 0.0f;
    if ((pDesc != nullptr) && (pDesc->m_eBoundsMode == EBoundsMode::Fixed))
    {
      roSet.m_oLocalBounds = pDesc->m_oFixedLocalBounds;
      roSet.m_oWorldBounds = pDesc->m_oFixedLocalBounds.Transform(m_m4CurrWorldTransform);
      roSet.m_bHasActiveBounds = true;
    }
    else
    {
      roSet.m_oLocalBounds = MakeOriginFallbackBounds(core::math::Vec3::Zero(), fPad);
      roSet.m_oWorldBounds = MakeOriginFallbackBounds(v3Origin, fPad);
      roSet.m_bHasActiveBounds = false;
    }
  }

  RecomputeSystemWorldBounds();
}

void CParticleSystemInstance::Play() noexcept
{
  if (m_pAsset == nullptr)
  {
    return;
  }

  if (m_eState == EPlaybackState::Playing)
  {
    return;
  }

  if (m_eState == EPlaybackState::Paused)
  {
    Resume();
    return;
  }

  if (m_eState == EPlaybackState::Stopped)
  {
    m_oClock.Reset();
    m_fSystemAge = 0.0f;
    m_uSystemLoopCount = 0u;
    m_bWarmupPending = (m_pAsset->GetConfig().m_oClockConfig.m_fWarmupTime > 0.0f);
    m_m4PrevWorldTransform = m_m4CurrWorldTransform;
    m_v3WorldVelocity = core::math::Vec3::Zero();

    for (SParticleSetRuntimeState& roSet : m_vctSets)
    {
      roSet.m_oBurstState.Reset();
      roSet.m_fSetAge = 0.0f;
      roSet.m_fDelayElapsed = 0.0f;
      roSet.m_fSpawnAccumulator = 0.0f;
      roSet.m_fLocationEventAccumulator = 0.0f;
      roSet.m_uSetLoopCount = 0u;
      roSet.m_bDurationExpired = false;
      roSet.m_bInitialBurstFired = false;
      roSet.m_bEmitting = true;
    }

    m_eState = EPlaybackState::Playing;
    return;
  }

  // Transitioning from Stopping back to Playing re-enables emission on non-expired sets.
  for (SParticleSetRuntimeState& roSet : m_vctSets)
  {
    if (!roSet.m_bDurationExpired)
    {
      roSet.m_bEmitting = true;
    }
  }
  m_eState = EPlaybackState::Playing;
}

void CParticleSystemInstance::Pause() noexcept
{
  if (m_eState == EPlaybackState::Playing)
  {
    m_bWasStoppingBeforePause = false;
    m_eState = EPlaybackState::Paused;
  }
  else if (m_eState == EPlaybackState::Stopping)
  {
    m_bWasStoppingBeforePause = true;
    m_eState = EPlaybackState::Paused;
  }
}

void CParticleSystemInstance::Resume() noexcept
{
  if (m_eState == EPlaybackState::Paused)
  {
    m_eState = m_bWasStoppingBeforePause ? EPlaybackState::Stopping : EPlaybackState::Playing;
    m_bWasStoppingBeforePause = false;
  }
}

void CParticleSystemInstance::Stop(bool _bForceImmediateKill) noexcept
{
  if (m_pAsset == nullptr)
  {
    m_eState = EPlaybackState::Stopped;
    return;
  }

  if (_bForceImmediateKill || (m_pAsset->GetConfig().m_eStopPolicy == EStopPolicy::Kill))
  {
    KillAllSetsImmediate();
    m_eState = EPlaybackState::Stopped;
    m_bWasStoppingBeforePause = false;
    m_bWarmupPending = false;
    RecomputeSystemWorldBounds();
    return;
  }

  EnterStoppingOrStopped();
}

void CParticleSystemInstance::EnterStoppingOrStopped() noexcept
{
  const uint32_t uSetCount = static_cast<uint32_t>(m_vctSets.size());
  for (uint32_t uIdx = 0u; uIdx < uSetCount; ++uIdx)
  {
    SParticleSetRuntimeState& roSet = m_vctSets[uIdx];
    roSet.m_bEmitting = false;
    roSet.m_uPendingManualBurstCount = 0u;

    const SParticleSetAssetDesc* pDesc = (m_pAsset != nullptr) ? m_pAsset->GetSet(uIdx) : nullptr;
    if ((pDesc != nullptr) && (pDesc->m_eStopPolicy == EStopPolicy::Kill))
    {
      KillSetImmediate(roSet);
    }
  }

  m_bWasStoppingBeforePause = false;
  m_bWarmupPending = false;

  if (GetTotalOccupiedParticles() == 0u)
  {
    m_eState = EPlaybackState::Stopped;
  }
  else
  {
    m_eState = EPlaybackState::Stopping;
  }

  RecomputeSystemWorldBounds();
}

void CParticleSystemInstance::KillAllSetsImmediate() noexcept
{
  for (SParticleSetRuntimeState& roSet : m_vctSets)
  {
    KillSetImmediate(roSet);
  }
}

void CParticleSystemInstance::KillSetImmediate(SParticleSetRuntimeState& _roSetState) noexcept
{
  _roSetState.m_oStorage.Reset(false);
  _roSetState.m_oEvents.Clear();
  _roSetState.m_oBurstState.Reset();
  _roSetState.m_bEmitting = false;
  _roSetState.m_uPendingManualBurstCount = 0u;
  _roSetState.m_fSpawnAccumulator = 0.0f;
  _roSetState.m_fLocationEventAccumulator = 0.0f;
  _roSetState.m_bHasActiveBounds = false;
}

void CParticleSystemInstance::Restart(bool _bResetRngToInitialSeed) noexcept
{
  if (m_pAsset == nullptr)
  {
    return;
  }

  ResetRuntimeState(_bResetRngToInitialSeed);
  for (SParticleSetRuntimeState& roSet : m_vctSets)
  {
    roSet.m_bEmitting = true;
  }
  m_eState = EPlaybackState::Playing;
}

void CParticleSystemInstance::SwapEventBuffers() noexcept
{
  for (SParticleSetRuntimeState& roSet : m_vctSets)
  {
    roSet.m_oEvents.SwapBuffers();
  }
}

void CParticleSystemInstance::ExecuteWarmupIfPending(
    const IDataProvider& _roDataProvider,
    SParticleTickStats& _roStats,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  if (!m_bWarmupPending || (m_eState != EPlaybackState::Playing))
  {
    return;
  }

  m_bWarmupPending = false;
  const SWarmupPlan oPlan = m_oClock.ComputeWarmupPlan();

  for (uint32_t uStep = 0u; uStep < oPlan.m_uFullSteps; ++uStep)
  {
    if (m_eState == EPlaybackState::Stopped)
    {
      return;
    }
    ExecuteSingleStep(oPlan.m_fStepDt, _roDataProvider, &_roStats, _pJobSystem, false);
    ++_roStats.m_uWarmupStepsExecuted;
  }

  if ((oPlan.m_fRemainderDt > 0.0f) && (m_eState != EPlaybackState::Stopped))
  {
    ExecuteSingleStep(oPlan.m_fRemainderDt, _roDataProvider, &_roStats, _pJobSystem, false);
    ++_roStats.m_uWarmupStepsExecuted;
  }
}

SParticleTickStats CParticleSystemInstance::ExecuteWarmup(
    float _fDurationSeconds,
    float _fStepDt,
    const IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  SParticleTickStats oStats{};
  if (m_pAsset == nullptr)
  {
    return oStats;
  }

  if (m_eState == EPlaybackState::Stopped)
  {
    Play();
  }

  m_bWarmupPending = false;

  if ((m_eState != EPlaybackState::Playing) && (m_eState != EPlaybackState::Stopping))
  {
    oStats.m_uTotalAlive = GetTotalAliveParticles();
    oStats.m_uTotalOccupied = GetTotalOccupiedParticles();
    return oStats;
  }

  const IDataProvider& roProvider =
      (_pDataProvider != nullptr) ? *_pDataProvider : CNullDataProvider::GetDefault();
  const SWarmupPlan oPlan = m_oClock.ComputeWarmupPlanForDuration(_fDurationSeconds, _fStepDt, 0u);

  for (uint32_t uStep = 0u; uStep < oPlan.m_uFullSteps; ++uStep)
  {
    if (m_eState == EPlaybackState::Stopped)
    {
      break;
    }
    ExecuteSingleStep(oPlan.m_fStepDt, roProvider, &oStats, _pJobSystem, false);
    ++oStats.m_uWarmupStepsExecuted;
  }

  if ((oPlan.m_fRemainderDt > 0.0f) && (m_eState != EPlaybackState::Stopped))
  {
    ExecuteSingleStep(oPlan.m_fRemainderDt, roProvider, &oStats, _pJobSystem, false);
    ++oStats.m_uWarmupStepsExecuted;
  }

  oStats.m_uTotalAlive = GetTotalAliveParticles();
  oStats.m_uTotalOccupied = GetTotalOccupiedParticles();
  return oStats;
}

SParticleTickStats CParticleSystemInstance::ScrubToTime(
    float _fTargetTimeSeconds,
    float _fStepDt,
    const IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  SParticleTickStats oStats{};
  if (m_pAsset == nullptr)
  {
    return oStats;
  }

  Restart(true);
  m_bWarmupPending = false;

  if (!std::isfinite(_fTargetTimeSeconds) || !(_fTargetTimeSeconds > 0.0f))
  {
    oStats.m_uTotalAlive = GetTotalAliveParticles();
    oStats.m_uTotalOccupied = GetTotalOccupiedParticles();
    return oStats;
  }

  return ExecuteWarmup(_fTargetTimeSeconds, _fStepDt, _pDataProvider, _pJobSystem);
}

SParticleTickStats CParticleSystemInstance::Tick(
    const SPsyFrameTime& _roFrameTime,
    const IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  SParticleTickStats oStats{};

  if ((m_pAsset == nullptr) ||
      (m_eState == EPlaybackState::Stopped) ||
      (m_eState == EPlaybackState::Paused))
  {
    oStats.m_uTotalAlive = GetTotalAliveParticles();
    oStats.m_uTotalOccupied = GetTotalOccupiedParticles();
    return oStats;
  }

  if (!ShouldSimulate())
  {
    oStats.m_bSkippedByFrustumCull = true;
    oStats.m_uTotalAlive = GetTotalAliveParticles();
    oStats.m_uTotalOccupied = GetTotalOccupiedParticles();
    return oStats;
  }

  const IDataProvider& roProvider =
      (_pDataProvider != nullptr) ? *_pDataProvider : CNullDataProvider::GetDefault();

  ExecuteWarmupIfPending(roProvider, oStats, _pJobSystem);
  if (m_eState == EPlaybackState::Stopped)
  {
    oStats.m_uTotalAlive = GetTotalAliveParticles();
    oStats.m_uTotalOccupied = GetTotalOccupiedParticles();
    return oStats;
  }

  const SClockAdvanceResult oClockRes = m_oClock.AdvanceFrame(_roFrameTime);
  oStats.m_uDroppedFixedSteps = oClockRes.m_uDroppedFixedSteps;
  oStats.m_bDtClamped = oClockRes.m_bDtClamped;
  oStats.m_bFixedStepsClamped = oClockRes.m_bStepsClamped;

  for (uint32_t uStep = 0u; uStep < oClockRes.m_uStepCount; ++uStep)
  {
    if (m_eState == EPlaybackState::Stopped)
    {
      break;
    }
    ExecuteSingleStep(oClockRes.m_fStepDt, roProvider, &oStats, _pJobSystem);
  }

  if (oClockRes.m_uStepCount > 0u)
  {
    m_m4PrevWorldTransform = m_m4CurrWorldTransform;
    m_v3WorldVelocity = core::math::Vec3::Zero();
  }

  oStats.m_uTotalAlive = GetTotalAliveParticles();
  oStats.m_uTotalOccupied = GetTotalOccupiedParticles();
  return oStats;
}

void CParticleSystemInstance::ExecuteSingleStep(
    float _fStepDt,
    const IDataProvider& _roDataProvider,
    SParticleTickStats* _pOutAccumStats,
    core::jobs::CJobSystem* _pJobSystem,
    bool _bRunRenderPack) noexcept
{
  if ((m_pAsset == nullptr) ||
      (m_eState == EPlaybackState::Stopped) ||
      (m_eState == EPlaybackState::Paused) ||
      !std::isfinite(_fStepDt) ||
      (_fStepDt < 0.0f))
  {
    return;
  }

  SParticleTickStats oLocalStats{};
  SParticleTickStats& roStats = (_pOutAccumStats != nullptr) ? *_pOutAccumStats : oLocalStats;

  // Pre-step sync point: flip writeBuffer -> readBuffer across all sets.
  SwapEventBuffers();

  // Step 1 (System-level clock advance & loop/stop policy).
  const SParticleSystemConfig& roSysCfg = m_pAsset->GetConfig();
  m_fSystemAge += _fStepDt;

  if ((roSysCfg.m_fDuration > 0.0f) && (m_fSystemAge >= roSysCfg.m_fDuration))
  {
    if (roSysCfg.m_bLoop)
    {
      const uint32_t uWraps = static_cast<uint32_t>(m_fSystemAge / roSysCfg.m_fDuration);
      m_uSystemLoopCount += uWraps;
      m_fSystemAge = std::fmod(m_fSystemAge, roSysCfg.m_fDuration);
    }
    else
    {
      m_fSystemAge = roSysCfg.m_fDuration;
      if (m_eState == EPlaybackState::Playing)
      {
        if (roSysCfg.m_eStopPolicy == EStopPolicy::Kill)
        {
          KillAllSetsImmediate();
          m_eState = EPlaybackState::Stopped;
          RecomputeSystemWorldBounds();
          ++roStats.m_uStepsExecuted;
          ++m_uCompletedSteps;
          roStats.m_uTotalAlive = 0u;
          roStats.m_uTotalOccupied = 0u;
          return;
        }
        else
        {
          EnterStoppingOrStopped();
          if (m_eState == EPlaybackState::Stopped)
          {
            ++roStats.m_uStepsExecuted;
            ++m_uCompletedSteps;
            roStats.m_uTotalAlive = 0u;
            roStats.m_uTotalOccupied = 0u;
            return;
          }
        }
      }
    }
  }

  // Execute deterministic 7-step simulation per ParticleSet (1 active ParticleSet per job when CJobSystem is supplied).
  const uint32_t uSetCount = static_cast<uint32_t>(m_vctSets.size());
  if ((_pJobSystem != nullptr) && _pJobSystem->IsInitialized() && (uSetCount > 1u))
  {
    // Fixed stack array bounded by kMaxParticleSetsPerSystem (32): zero heap allocations, zero data races.
    SParticleTickStats aoSetStats[kMaxParticleSetsPerSystem]{};
    const uint32_t uClampedSets =
        (uSetCount <= kMaxParticleSetsPerSystem) ? uSetCount : kMaxParticleSetsPerSystem;

    _pJobSystem->ParallelFor(
        uClampedSets,
        1u,
        [this, _fStepDt, &_roDataProvider, &aoSetStats, _bRunRenderPack](uint32_t _uBegin, uint32_t _uEnd) noexcept
        {
          for (uint32_t uSetIdx = _uBegin; uSetIdx < _uEnd; ++uSetIdx)
          {
            TickSetSingleStep(uSetIdx, _fStepDt, _roDataProvider, aoSetStats[uSetIdx], _bRunRenderPack);
          }
        });

    for (uint32_t uSetIdx = 0u; uSetIdx < uClampedSets; ++uSetIdx)
    {
      roStats.m_uTotalSpawned += aoSetStats[uSetIdx].m_uTotalSpawned;
      roStats.m_uTotalExpired += aoSetStats[uSetIdx].m_uTotalExpired;
      roStats.m_uBirthEventsWritten += aoSetStats[uSetIdx].m_uBirthEventsWritten;
      roStats.m_uDeathEventsWritten += aoSetStats[uSetIdx].m_uDeathEventsWritten;
      roStats.m_uLocationEventsWritten += aoSetStats[uSetIdx].m_uLocationEventsWritten;
      roStats.m_uEventsConsumed += aoSetStats[uSetIdx].m_uEventsConsumed;
      roStats.m_uEventSpawns += aoSetStats[uSetIdx].m_uEventSpawns;
    }
  }
  else
  {
    for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
    {
      TickSetSingleStep(uSetIdx, _fStepDt, _roDataProvider, roStats, _bRunRenderPack);
    }
  }

  if ((m_eState == EPlaybackState::Stopping) && (GetTotalOccupiedParticles() == 0u))
  {
    m_eState = EPlaybackState::Stopped;
  }

  RecomputeSystemWorldBounds();

  ++roStats.m_uStepsExecuted;
  ++m_uCompletedSteps;
  roStats.m_uTotalAlive = GetTotalAliveParticles();
  roStats.m_uTotalOccupied = GetTotalOccupiedParticles();
}

void CParticleSystemInstance::SyncBuiltInUniformChannels(
    uint32_t _uSetIndex,
    float _fStepDt) noexcept
{
  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);
  const SParticleSystemConfig& roSysCfg = m_pAsset->GetConfig();
  CChannelStore& roStore = roSet.m_oStorage.GetStore();

  (void)roStore.SetUniformFloat(ToChannelId(EBuiltInChannel::SystemAge), m_fSystemAge);
  (void)roStore.SetUniformFloat(ToChannelId(EBuiltInChannel::SystemDuration), roSysCfg.m_fDuration);
  (void)roStore.SetUniformFloat(ToChannelId(EBuiltInChannel::SystemDeltaTime), _fStepDt);
  (void)roStore.SetUniformFloat(ToChannelId(EBuiltInChannel::SetAge), roSet.m_fSetAge);
  (void)roStore.SetUniformFloat(ToChannelId(EBuiltInChannel::SetDuration), roDesc.m_fDuration);
}

void CParticleSystemInstance::TickSetSingleStep(
    uint32_t _uSetIndex,
    float _fStepDt,
    const IDataProvider& _roDataProvider,
    SParticleTickStats& _roStats,
    bool _bRunRenderPack) noexcept
{
  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);

  // Step 1: Set clock & start delay.
  const float fPrevSetAge = roSet.m_fSetAge;
  bool bDelayActive = false;
  float fEffectiveEmitDt = _fStepDt;

  if ((roDesc.m_fStartDelay > 0.0f) && (roSet.m_fDelayElapsed < roDesc.m_fStartDelay))
  {
    roSet.m_fDelayElapsed += _fStepDt;
    if (roSet.m_fDelayElapsed < roDesc.m_fStartDelay)
    {
      bDelayActive = true;
      fEffectiveEmitDt = 0.0f;
    }
    else
    {
      fEffectiveEmitDt = roSet.m_fDelayElapsed - roDesc.m_fStartDelay;
      roSet.m_fDelayElapsed = roDesc.m_fStartDelay;
    }
  }

  if (!bDelayActive)
  {
    roSet.m_fSetAge += fEffectiveEmitDt;
    if ((roDesc.m_fDuration > 0.0f) && (roSet.m_fSetAge >= roDesc.m_fDuration))
    {
      if (roDesc.m_bLoop)
      {
        const uint32_t uWraps = static_cast<uint32_t>(roSet.m_fSetAge / roDesc.m_fDuration);
        roSet.m_uSetLoopCount += uWraps;
        roSet.m_fSetAge = std::fmod(roSet.m_fSetAge, roDesc.m_fDuration);
        roSet.m_bInitialBurstFired = false;
        roSet.m_oBurstState.Reset();
        roSet.m_oBurstState.m_uLastObservedLoopCount = roSet.m_uSetLoopCount;
      }
      else
      {
        roSet.m_fSetAge = roDesc.m_fDuration;
        roSet.m_bDurationExpired = true;
        roSet.m_bEmitting = false;
        if (roDesc.m_eStopPolicy == EStopPolicy::Kill)
        {
          KillSetImmediate(roSet);
        }
      }
    }
  }

  SyncBuiltInUniformChannels(_uSetIndex, _fStepDt);

  // Step 2 (Emission) & Step 3 (Initializers on newborn spans).
  const uint32_t uFirstNewbornParticleId = roSet.m_oStorage.GetNextParticleId();

  struct SImmediateEmitState
  {
    CParticleSystemInstance* m_pInstance = nullptr;
    const IDataProvider* m_pProvider = nullptr;
    SParticleTickStats* m_pStats = nullptr;
    uint32_t m_uSetIndex = 0u;
    float m_fStepDt = 0.0f;
  };

  SImmediateEmitState oImmediateState{};
  oImmediateState.m_pInstance = this;
  oImmediateState.m_pProvider = &_roDataProvider;
  oImmediateState.m_pStats = &_roStats;
  oImmediateState.m_uSetIndex = _uSetIndex;
  oImmediateState.m_fStepDt = _fStepDt;

  auto EmitBatchNow = [](void* _pState, uint32_t _uCount, uint32_t _uRibbonId) noexcept -> SSpawnResult
  {
    auto* pState = static_cast<SImmediateEmitState*>(_pState);
    SParticleSetRuntimeState& roTargetSet = pState->m_pInstance->m_vctSets[pState->m_uSetIndex];
    const SSpawnResult oRes = roTargetSet.m_oStorage.Spawn(_uCount, _uRibbonId);
    pState->m_pStats->m_uTotalSpawned += oRes.m_uSpawnedCount;
    if (oRes.m_uSpawnedCount > 0u)
    {
      pState->m_pInstance->RunSetInitializers(
          pState->m_uSetIndex,
          oRes.m_oSpawnedSpans,
          pState->m_fStepDt,
          *pState->m_pProvider);
      pState->m_pInstance->EmitSetBirthEvents(
          pState->m_uSetIndex,
          oRes.m_oSpawnedSpans,
          *pState->m_pStats);
    }
    return oRes;
  };

  SEmissionContext oEmitCtx{
      roSet.m_oStorage,
      m_oBlackboard,
      _roDataProvider,
      m_vctEventBufferPtrs.data(),
      static_cast<uint32_t>(m_vctEventBufferPtrs.size()),
      _uSetIndex,
      m_m4PrevWorldTransform,
      m_m4CurrWorldTransform,
      m_v3WorldVelocity,
      fEffectiveEmitDt,
      fPrevSetAge,
      roSet.m_fSetAge,
      roSet.m_fSpawnAccumulator,
      m_pAsset->ResolveSetSimulationSpace(_uSetIndex),
      0u,
      EmitBatchNow,
      &oImmediateState,
      &roSet.m_oBurstState,
      roSet.m_uSetLoopCount,
      m_pAsset,
      0u,
      0u};

  const bool bCanEmit =
      (m_eState == EPlaybackState::Playing) && roSet.m_bEmitting && !roSet.m_bDurationExpired && !bDelayActive;

  if (bCanEmit)
  {
    if (!roSet.m_bInitialBurstFired && (roDesc.m_uInitialBurstCount > 0u))
    {
      roSet.m_bInitialBurstFired = true;
      oEmitCtx.RequestSpawn(roDesc.m_uInitialBurstCount);
    }

    float fRateScale =
        roSet.m_oStorage.GetStore().GetUniformFloat(ToChannelId(EBuiltInChannel::SetSpawnRateScale), 1.0f);
    if (!std::isfinite(fRateScale) || (fRateScale < 0.0f))
    {
      fRateScale = 0.0f;
    }

    const float fEffectiveRate = roDesc.m_fConstantSpawnRate * fRateScale;
    if ((fEffectiveRate > 0.0f) && (fEffectiveEmitDt > 0.0f))
    {
      roSet.m_fSpawnAccumulator += fEffectiveRate * fEffectiveEmitDt;
      if (std::isfinite(roSet.m_fSpawnAccumulator) && (roSet.m_fSpawnAccumulator >= 1.0f))
      {
        const uint32_t uRateSpawn = static_cast<uint32_t>(roSet.m_fSpawnAccumulator);
        roSet.m_fSpawnAccumulator -= static_cast<float>(uRateSpawn);
        oEmitCtx.RequestSpawn(uRateSpawn);
      }
    }

    if ((roDesc.m_uEventSourceSetIndex != kInvalidSetIndex) && (roDesc.m_uSpawnPerReadEvent > 0u))
    {
      const CEventRingBuffer* pSrcEvents = oEmitCtx.GetSourceEventBuffer(roDesc.m_uEventSourceSetIndex);
      if (pSrcEvents != nullptr)
      {
        const SReadEventSpans oReadSpans = pSrcEvents->GetReadSpans();
        uint32_t uMatchingEvents = 0u;
        for (uint32_t uSpan = 0u; uSpan < oReadSpans.m_uSpanCount; ++uSpan)
        {
          const SReadEventSpan& roSpan = oReadSpans.m_aoSpans[uSpan];
          for (uint32_t uEv = 0u; uEv < roSpan.m_uCount; ++uEv)
          {
            if (roSpan.m_pEvents[uEv].m_eType == roDesc.m_eTriggerEventType)
            {
              ++uMatchingEvents;
            }
          }
        }
        if (uMatchingEvents > 0u)
        {
          const uint32_t uLegacySpawns =
              uMatchingEvents * static_cast<uint32_t>(roDesc.m_uSpawnPerReadEvent);
          oEmitCtx.m_uEventsConsumed += uMatchingEvents;
          oEmitCtx.m_uEventSpawns += uLegacySpawns;
          oEmitCtx.RequestSpawn(uLegacySpawns);
        }
      }
    }

    for (const SParticleEmitterBinding& roEmitter : roDesc.m_vctEmitters)
    {
      if (roEmitter.m_pfncEmit != nullptr)
      {
        roEmitter.m_pfncEmit(roEmitter.m_pPayload, oEmitCtx);
      }
    }
  }

  if ((m_eState == EPlaybackState::Playing) && (roSet.m_uPendingManualBurstCount > 0u))
  {
    oEmitCtx.RequestSpawn(roSet.m_uPendingManualBurstCount);
    roSet.m_uPendingManualBurstCount = 0u;
  }

  if (oEmitCtx.m_uCoalescedRequestCount > 0u)
  {
    const SSpawnResult oSpawnRes = roSet.m_oStorage.Spawn(oEmitCtx.m_uCoalescedRequestCount);
    _roStats.m_uTotalSpawned += oSpawnRes.m_uSpawnedCount;
    if (oSpawnRes.m_uSpawnedCount > 0u)
    {
      RunSetInitializers(_uSetIndex, oSpawnRes.m_oSpawnedSpans, _fStepDt, _roDataProvider);
      EmitSetBirthEvents(_uSetIndex, oSpawnRes.m_oSpawnedSpans, _roStats);
    }
  }

  _roStats.m_uEventsConsumed += oEmitCtx.m_uEventsConsumed;
  _roStats.m_uEventSpawns += oEmitCtx.m_uEventSpawns;

  // Step 4: Aging & Death Pass (with Death Event emission before slot overwrite).
  RunSetAgingAndDeathPass(_uSetIndex, uFirstNewbornParticleId, _fStepDt, _roStats);

  // Step 5: Updaters (resetting AccX/Y/Z before forces).
  RunSetUpdaters(_uSetIndex, _fStepDt, _roDataProvider);

  // Step 6: Semi-implicit Euler integration.
  RunSetSemiImplicitEuler(_uSetIndex, _fStepDt);

  // Periodic Location Event generation (writes exclusively to this set's writeBuffer).
  EmitSetLocationEvents(_uSetIndex, _fStepDt, _roStats);

  // Step 7: Bounds update & RHI-decoupled render packing.
  RunSetBoundsAndRenderPack(_uSetIndex, _bRunRenderPack);
}

void CParticleSystemInstance::RunSetInitializers(
    uint32_t _uSetIndex,
    const SActiveSpans& _roNewbornSpans,
    float _fStepDt,
    const IDataProvider& _roDataProvider) noexcept
{
  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);
  if (roDesc.m_vctInitializers.empty() || _roNewbornSpans.IsEmpty())
  {
    return;
  }

  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  STransientScratchPad128 oScratchPad{};

  SParticleSimContext oCtx{
      roSet.m_oStorage,
      oScratchPad,
      m_oBlackboard,
      _roDataProvider,
      m_m4PrevWorldTransform,
      m_m4CurrWorldTransform,
      m_v3WorldVelocity,
      _roNewbornSpans,
      _fStepDt,
      m_fSystemAge,
      m_pAsset->GetConfig().m_fDuration,
      roSet.m_fSetAge,
      roDesc.m_fDuration,
      _uSetIndex,
      roDesc.m_uSimChunkSize,
      m_pAsset->ResolveSetSimulationSpace(_uSetIndex),
      m_pAsset,
      &roSet.m_oEvents};

  (void)ExecuteModulePipeline(
      roDesc.m_vctInitializers.data(),
      static_cast<uint32_t>(roDesc.m_vctInitializers.size()),
      oCtx);
}

void CParticleSystemInstance::EmitSetBirthEvents(
    uint32_t _uSetIndex,
    const SActiveSpans& _roNewbornSpans,
    SParticleTickStats& _roStats) noexcept
{
  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);
  if (!roDesc.m_bEmitBirthEvents || _roNewbornSpans.IsEmpty())
  {
    return;
  }

  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  if (roSet.m_oEvents.GetCapacity() == 0u)
  {
    return;
  }

  const CChannelStore& roStore = roSet.m_oStorage.GetStore();
  const uint32_t* pParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t* pRibbonId = roStore.GetUInt(EBuiltInChannel::RibbonId);
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  const float* pColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pColorA = roStore.GetFloat(EBuiltInChannel::ColorA);

  for (uint32_t uSpan = 0u; uSpan < _roNewbornSpans.m_uSpanCount; ++uSpan)
  {
    const SSpanRange& roSpan = _roNewbornSpans.m_aoSpans[uSpan];
    for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      if ((pFlags != nullptr) && ((pFlags[uSlot] & kParticleFlagHiddenDead) != 0u))
      {
        continue;
      }

      SParticleEvent oEv{};
      oEv.m_uParticleId = (pParticleId != nullptr) ? pParticleId[uSlot] : kInvalidParticleId;
      oEv.m_uRibbonId = (pRibbonId != nullptr) ? pRibbonId[uSlot] : kDefaultRibbonId;
      oEv.m_uSourceSetIndex = static_cast<uint16_t>(_uSetIndex);
      oEv.m_eType = EParticleEventType::Birth;
      oEv.m_uCustomEventId = 0u;
      oEv.m_v3Position = core::math::Vec3(
          (pPosX != nullptr) ? pPosX[uSlot] : 0.0f,
          (pPosY != nullptr) ? pPosY[uSlot] : 0.0f,
          (pPosZ != nullptr) ? pPosZ[uSlot] : 0.0f);
      oEv.m_v3Velocity = core::math::Vec3(
          (pVelX != nullptr) ? pVelX[uSlot] : 0.0f,
          (pVelY != nullptr) ? pVelY[uSlot] : 0.0f,
          (pVelZ != nullptr) ? pVelZ[uSlot] : 0.0f);
      oEv.m_v3Normal = core::math::Vec3::Up();
      oEv.m_v4Color = core::math::Vec4(
          (pColorR != nullptr) ? pColorR[uSlot] : 1.0f,
          (pColorG != nullptr) ? pColorG[uSlot] : 1.0f,
          (pColorB != nullptr) ? pColorB[uSlot] : 1.0f,
          (pColorA != nullptr) ? pColorA[uSlot] : 1.0f);

      if (roSet.m_oEvents.Push(oEv))
      {
        ++_roStats.m_uBirthEventsWritten;
      }
    }
  }
}

void CParticleSystemInstance::EmitSetLocationEvents(
    uint32_t _uSetIndex,
    float _fStepDt,
    SParticleTickStats& _roStats) noexcept
{
  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);
  if (!roDesc.m_bEmitLocationEvents || (roDesc.m_uMaxLocationEventsPerStep == 0u))
  {
    return;
  }

  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  if ((roSet.m_oStorage.AliveCount() == 0u) || (roSet.m_oEvents.GetCapacity() == 0u))
  {
    return;
  }

  if (std::isfinite(roDesc.m_fLocationEventInterval) && (roDesc.m_fLocationEventInterval > 0.0f))
  {
    roSet.m_fLocationEventAccumulator += _fStepDt;
    if (roSet.m_fLocationEventAccumulator < roDesc.m_fLocationEventInterval)
    {
      return;
    }
    roSet.m_fLocationEventAccumulator =
        std::fmod(roSet.m_fLocationEventAccumulator, roDesc.m_fLocationEventInterval);
  }

  const CChannelStore& roStore = roSet.m_oStorage.GetStore();
  const uint32_t* pParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t* pRibbonId = roStore.GetUInt(EBuiltInChannel::RibbonId);
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  const float* pColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pColorA = roStore.GetFloat(EBuiltInChannel::ColorA);

  uint32_t uEmitted = 0u;
  const SActiveSpans oSpans = roSet.m_oStorage.GetActiveSpans();
  for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
  {
    const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
    for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
    {
      if (uEmitted >= roDesc.m_uMaxLocationEventsPerStep)
      {
        return;
      }

      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      if ((pFlags != nullptr) && ((pFlags[uSlot] & kParticleFlagHiddenDead) != 0u))
      {
        continue;
      }

      SParticleEvent oEv{};
      oEv.m_uParticleId = (pParticleId != nullptr) ? pParticleId[uSlot] : kInvalidParticleId;
      oEv.m_uRibbonId = (pRibbonId != nullptr) ? pRibbonId[uSlot] : kDefaultRibbonId;
      oEv.m_uSourceSetIndex = static_cast<uint16_t>(_uSetIndex);
      oEv.m_eType = EParticleEventType::Location;
      oEv.m_uCustomEventId = 0u;
      oEv.m_v3Position = core::math::Vec3(
          (pPosX != nullptr) ? pPosX[uSlot] : 0.0f,
          (pPosY != nullptr) ? pPosY[uSlot] : 0.0f,
          (pPosZ != nullptr) ? pPosZ[uSlot] : 0.0f);
      oEv.m_v3Velocity = core::math::Vec3(
          (pVelX != nullptr) ? pVelX[uSlot] : 0.0f,
          (pVelY != nullptr) ? pVelY[uSlot] : 0.0f,
          (pVelZ != nullptr) ? pVelZ[uSlot] : 0.0f);
      oEv.m_v3Normal = core::math::Vec3::Up();
      oEv.m_v4Color = core::math::Vec4(
          (pColorR != nullptr) ? pColorR[uSlot] : 1.0f,
          (pColorG != nullptr) ? pColorG[uSlot] : 1.0f,
          (pColorB != nullptr) ? pColorB[uSlot] : 1.0f,
          (pColorA != nullptr) ? pColorA[uSlot] : 1.0f);

      if (roSet.m_oEvents.Push(oEv))
      {
        ++uEmitted;
        ++_roStats.m_uLocationEventsWritten;
      }
    }
  }
}

void CParticleSystemInstance::RunSetAgingAndDeathPass(
    uint32_t _uSetIndex,
    uint32_t _uFirstNewbornParticleId,
    float _fStepDt,
    SParticleTickStats& _roStats) noexcept
{
  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);
  CChannelStore& roStore = roSet.m_oStorage.GetStore();

  if (roSet.m_oStorage.OccupiedCount() == 0u)
  {
    return;
  }

  float* pAge = roStore.GetFloat(EBuiltInChannel::Age);
  const float* pLifetime = roStore.GetFloat(EBuiltInChannel::Lifetime);
  if ((pAge == nullptr) || (pLifetime == nullptr))
  {
    return;
  }

  const uint32_t* pParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t* pRibbonId = roStore.GetUInt(EBuiltInChannel::RibbonId);
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);

  // Advance Age ONLY on pre-existing live particles (modular ParticleID < _uFirstNewbornParticleId).
  if (_fStepDt > 0.0f)
  {
    const SActiveSpans oSpans = roSet.m_oStorage.GetActiveSpans();
    for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
    {
      const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
      for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
      {
        const uint32_t uSlot = roSpan.m_uOffset + uLocal;
        if ((pFlags != nullptr) && ((pFlags[uSlot] & kParticleFlagHiddenDead) != 0u))
        {
          continue;
        }

        const bool bIsPreExisting =
            (pParticleId != nullptr)
                ? (static_cast<int32_t>(pParticleId[uSlot] - _uFirstNewbornParticleId) < 0)
                : true;
        if (bIsPreExisting)
        {
          pAge[uSlot] += _fStepDt;
        }
      }
    }
  }

  const float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  const float* pColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pColorG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pColorB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pColorA = roStore.GetFloat(EBuiltInChannel::ColorA);

  auto EmitDeathEventForSlot = [&](uint32_t _uSlot) noexcept
  {
    if (!roDesc.m_bEmitDeathEvents)
    {
      return;
    }

    SParticleEvent oEv{};
    oEv.m_uParticleId = (pParticleId != nullptr) ? pParticleId[_uSlot] : kInvalidParticleId;
    oEv.m_uRibbonId = (pRibbonId != nullptr) ? pRibbonId[_uSlot] : kDefaultRibbonId;
    oEv.m_uSourceSetIndex = static_cast<uint16_t>(_uSetIndex);
    oEv.m_eType = EParticleEventType::Death;
    oEv.m_uCustomEventId = 0u;
    oEv.m_v3Position = core::math::Vec3(
        (pPosX != nullptr) ? pPosX[_uSlot] : 0.0f,
        (pPosY != nullptr) ? pPosY[_uSlot] : 0.0f,
        (pPosZ != nullptr) ? pPosZ[_uSlot] : 0.0f);
    oEv.m_v3Velocity = core::math::Vec3(
        (pVelX != nullptr) ? pVelX[_uSlot] : 0.0f,
        (pVelY != nullptr) ? pVelY[_uSlot] : 0.0f,
        (pVelZ != nullptr) ? pVelZ[_uSlot] : 0.0f);
    oEv.m_v3Normal = core::math::Vec3::Up();
    oEv.m_v4Color = core::math::Vec4(
        (pColorR != nullptr) ? pColorR[_uSlot] : 1.0f,
        (pColorG != nullptr) ? pColorG[_uSlot] : 1.0f,
        (pColorB != nullptr) ? pColorB[_uSlot] : 1.0f,
        (pColorA != nullptr) ? pColorA[_uSlot] : 1.0f);

    if (roSet.m_oEvents.Push(oEv))
    {
      ++_roStats.m_uDeathEventsWritten;
    }
  };

  auto IsSlotExpired = [pAge, pLifetime](uint32_t _uSlot) noexcept -> bool
  {
    const float fLife = pLifetime[_uSlot];
    const float fAge = pAge[_uSlot];
    // Negated comparisons catch NaN as well as Lifetime <= 0.0f and Age >= Lifetime.
    return !(fLife > kMinSafeParticleLifetime) || !(fAge < fLife);
  };

  if (roSet.m_oStorage.GetCompactionMode() == ECompactionMode::OverwriteAndPop)
  {
    // Reverse traversal guarantees that KillAt(uSlot) swaps with an already-checked tail slot.
    const uint32_t uOccupied = roSet.m_oStorage.OccupiedCount();
    for (uint32_t uRev = uOccupied; uRev > 0u; --uRev)
    {
      const uint32_t uSlot = uRev - 1u;
      if (IsSlotExpired(uSlot))
      {
        EmitDeathEventForSlot(uSlot);
        if (roSet.m_oStorage.KillAt(uSlot))
        {
          ++_roStats.m_uTotalExpired;
        }
      }
    }
  }
  else
  {
    // RingBufferFIFO never relocates surviving slots; snapshot spans and reap in chronological order.
    const SActiveSpans oSpans = roSet.m_oStorage.GetActiveSpans();
    for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
    {
      const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
      for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
      {
        const uint32_t uSlot = roSpan.m_uOffset + uLocal;
        if ((pFlags != nullptr) && ((pFlags[uSlot] & kParticleFlagHiddenDead) != 0u))
        {
          continue;
        }

        if (IsSlotExpired(uSlot))
        {
          EmitDeathEventForSlot(uSlot);
          if (roSet.m_oStorage.KillAt(uSlot))
          {
            ++_roStats.m_uTotalExpired;
          }
        }
      }
    }
  }
}

void CParticleSystemInstance::RunSetUpdaters(
    uint32_t _uSetIndex,
    float _fStepDt,
    const IDataProvider& _roDataProvider) noexcept
{
  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  if (roSet.m_oStorage.OccupiedCount() == 0u)
  {
    return;
  }

  const SActiveSpans oActiveSpans = roSet.m_oStorage.GetActiveSpans();
  CChannelStore& roStore = roSet.m_oStorage.GetStore();

  // Reset acceleration accumulators before forces/updaters execute.
  float* pAccX = roStore.GetFloat(EBuiltInChannel::AccX);
  float* pAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  float* pAccZ = roStore.GetFloat(EBuiltInChannel::AccZ);
  if ((pAccX != nullptr) || (pAccY != nullptr) || (pAccZ != nullptr))
  {
    for (uint32_t uSpan = 0u; uSpan < oActiveSpans.m_uSpanCount; ++uSpan)
    {
      const SSpanRange& roSpan = oActiveSpans.m_aoSpans[uSpan];
      for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
      {
        const uint32_t uSlot = roSpan.m_uOffset + uLocal;
        if (pAccX != nullptr)
        {
          pAccX[uSlot] = 0.0f;
        }
        if (pAccY != nullptr)
        {
          pAccY[uSlot] = 0.0f;
        }
        if (pAccZ != nullptr)
        {
          pAccZ[uSlot] = 0.0f;
        }
      }
    }
  }

  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);
  if (roDesc.m_vctUpdaters.empty())
  {
    return;
  }

  STransientScratchPad128 oScratchPad{};
  SParticleSimContext oCtx{
      roSet.m_oStorage,
      oScratchPad,
      m_oBlackboard,
      _roDataProvider,
      m_m4PrevWorldTransform,
      m_m4CurrWorldTransform,
      m_v3WorldVelocity,
      oActiveSpans,
      _fStepDt,
      m_fSystemAge,
      m_pAsset->GetConfig().m_fDuration,
      roSet.m_fSetAge,
      roDesc.m_fDuration,
      _uSetIndex,
      roDesc.m_uSimChunkSize,
      m_pAsset->ResolveSetSimulationSpace(_uSetIndex),
      m_pAsset,
      &roSet.m_oEvents};

  (void)ExecuteModulePipeline(
      roDesc.m_vctUpdaters.data(),
      static_cast<uint32_t>(roDesc.m_vctUpdaters.size()),
      oCtx);
}

void CParticleSystemInstance::RunSetSemiImplicitEuler(
    uint32_t _uSetIndex,
    float _fStepDt) noexcept
{
  if (!std::isfinite(_fStepDt) || !(_fStepDt > 0.0f))
  {
    return;
  }

  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  if (roSet.m_oStorage.OccupiedCount() == 0u)
  {
    return;
  }

  CChannelStore& roStore = roSet.m_oStorage.GetStore();
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);

  float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);

  float* pVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);

  const float* pAccX = roStore.GetFloat(EBuiltInChannel::AccX);
  const float* pAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  const float* pAccZ = roStore.GetFloat(EBuiltInChannel::AccZ);

  float* pRotX = roStore.GetFloat(EBuiltInChannel::RotX);
  float* pRotY = roStore.GetFloat(EBuiltInChannel::RotY);
  float* pRotZ = roStore.GetFloat(EBuiltInChannel::RotZ);
  float* pRotW = roStore.GetFloat(EBuiltInChannel::RotW);
  float* pRoll = roStore.GetFloat(EBuiltInChannel::Roll);

  const float* pAngVelX = roStore.GetFloat(EBuiltInChannel::AngVelX);
  const float* pAngVelY = roStore.GetFloat(EBuiltInChannel::AngVelY);
  const float* pAngVelZ = roStore.GetFloat(EBuiltInChannel::AngVelZ);

  const bool bHasQuat =
      (pRotX != nullptr) && (pRotY != nullptr) && (pRotZ != nullptr) && (pRotW != nullptr) &&
      ((pAngVelX != nullptr) || (pAngVelY != nullptr) || (pAngVelZ != nullptr));
  const bool bHasRoll = (pRoll != nullptr) && (pAngVelZ != nullptr);

  const SActiveSpans oSpans = roSet.m_oStorage.GetActiveSpans();
  for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
  {
    const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
    for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      if ((pFlags != nullptr) && ((pFlags[uSlot] & kParticleFlagHiddenDead) != 0u))
      {
        continue;
      }

      if ((pVelX != nullptr) && (pAccX != nullptr))
      {
        pVelX[uSlot] += pAccX[uSlot] * _fStepDt;
      }
      if ((pVelY != nullptr) && (pAccY != nullptr))
      {
        pVelY[uSlot] += pAccY[uSlot] * _fStepDt;
      }
      if ((pVelZ != nullptr) && (pAccZ != nullptr))
      {
        pVelZ[uSlot] += pAccZ[uSlot] * _fStepDt;
      }

      if ((pPosX != nullptr) && (pVelX != nullptr))
      {
        pPosX[uSlot] += pVelX[uSlot] * _fStepDt;
      }
      if ((pPosY != nullptr) && (pVelY != nullptr))
      {
        pPosY[uSlot] += pVelY[uSlot] * _fStepDt;
      }
      if ((pPosZ != nullptr) && (pVelZ != nullptr))
      {
        pPosZ[uSlot] += pVelZ[uSlot] * _fStepDt;
      }

      if (bHasQuat)
      {
        const float fWx = (pAngVelX != nullptr) ? pAngVelX[uSlot] : 0.0f;
        const float fWy = (pAngVelY != nullptr) ? pAngVelY[uSlot] : 0.0f;
        const float fWz = (pAngVelZ != nullptr) ? pAngVelZ[uSlot] : 0.0f;

        const core::math::Quat qCurr(pRotX[uSlot], pRotY[uSlot], pRotZ[uSlot], pRotW[uSlot]);
        const core::math::Quat qOmega(fWx, fWy, fWz, 0.0f);
        const core::math::Quat qDelta = (qOmega * qCurr) * (0.5f * _fStepDt);
        const core::math::Quat qNext = qCurr + qDelta;
        const float fLenSq = qNext.LengthSquared();

        if (std::isfinite(fLenSq) && (fLenSq > 1.0e-12f))
        {
          const float fInvLen = 1.0f / std::sqrt(fLenSq);
          pRotX[uSlot] = qNext.m_fX * fInvLen;
          pRotY[uSlot] = qNext.m_fY * fInvLen;
          pRotZ[uSlot] = qNext.m_fZ * fInvLen;
          pRotW[uSlot] = qNext.m_fW * fInvLen;
        }
        else
        {
          pRotX[uSlot] = 0.0f;
          pRotY[uSlot] = 0.0f;
          pRotZ[uSlot] = 0.0f;
          pRotW[uSlot] = 1.0f;
        }
      }

      if (bHasRoll)
      {
        pRoll[uSlot] += pAngVelZ[uSlot] * _fStepDt;
      }
    }
  }
}

void CParticleSystemInstance::RunSetBoundsAndRenderPack(
    uint32_t _uSetIndex,
    bool _bRunRenderPack) noexcept
{
  SParticleSetRuntimeState& roSet = m_vctSets[_uSetIndex];
  const SParticleSetAssetDesc& roDesc = *m_pAsset->GetSet(_uSetIndex);
  const ESimulationSpace eSpace = m_pAsset->ResolveSetSimulationSpace(_uSetIndex);

  const SPsyBoundsResult oBoundsRes = ComputeParticleSetBounds(
      roSet.m_oStorage,
      roDesc.m_eBoundsMode,
      eSpace,
      roDesc.m_oFixedLocalBounds,
      roDesc.m_fBoundsPadding,
      m_m4CurrWorldTransform);

  roSet.m_oLocalBounds = oBoundsRes.m_oLocalBounds;
  roSet.m_oWorldBounds = oBoundsRes.m_oWorldBounds;
  roSet.m_bHasActiveBounds = oBoundsRes.m_bHasActiveParticles;

  if (!_bRunRenderPack)
  {
    return;
  }

  roSet.m_uLastPackedRenderCount = 0u;
  if (!roDesc.m_vctRenderPackers.empty())
  {
    SParticleRenderPackContext oPackCtx{
        roSet.m_oStorage,
        roSet.m_oStorage.GetActiveSpans(),
        roSet.m_oLocalBounds,
        roSet.m_oWorldBounds,
        m_m4CurrWorldTransform,
        _uSetIndex,
        roSet.m_oStorage.AliveCount(),
        eSpace,
        roSet.m_pRenderTargetBuffer,
        roSet.m_uRenderTargetBufferBytes};

    for (const SParticleRenderBinding& roPacker : roDesc.m_vctRenderPackers)
    {
      if (roPacker.m_pfncPack != nullptr)
      {
        roSet.m_uLastPackedRenderCount += roPacker.m_pfncPack(roPacker.m_pPayload, oPackCtx);
      }
    }
  }
}

void CParticleSystemInstance::RecomputeSystemWorldBounds() noexcept
{
  const core::math::Vec3 v3Origin = m_m4CurrWorldTransform.TransformPoint(core::math::Vec3::Zero());

  if (m_pAsset == nullptr)
  {
    m_oWorldBounds = MakeOriginFallbackBounds(v3Origin, 0.0f);
    m_bHasActiveBounds = false;
    return;
  }

  const SParticleSystemConfig& roSysCfg = m_pAsset->GetConfig();
  if (roSysCfg.m_eBoundsMode == EBoundsMode::Fixed)
  {
    const core::math::AABB oWorld = roSysCfg.m_oFixedLocalBounds.Transform(m_m4CurrWorldTransform);
    m_oWorldBounds =
        (oWorld.IsValid() && IsFiniteVec3(oWorld.m_v3Min) && IsFiniteVec3(oWorld.m_v3Max))
            ? oWorld
            : MakeOriginFallbackBounds(v3Origin, 0.0f);
    m_bHasActiveBounds = true;
    return;
  }

  const float fSysPad =
      (std::isfinite(roSysCfg.m_fDynamicBoundsPadding) && (roSysCfg.m_fDynamicBoundsPadding > 0.0f))
          ? roSysCfg.m_fDynamicBoundsPadding
          : 0.0f;

  if (m_vctSets.empty())
  {
    m_oWorldBounds = MakeOriginFallbackBounds(v3Origin, fSysPad);
    m_bHasActiveBounds = false;
    return;
  }

  core::math::AABB oMerged = core::math::AABB::Empty();
  bool bAnyActive = false;
  for (const SParticleSetRuntimeState& roSet : m_vctSets)
  {
    if (roSet.m_bHasActiveBounds &&
        roSet.m_oWorldBounds.IsValid() &&
        IsFiniteVec3(roSet.m_oWorldBounds.m_v3Min) &&
        IsFiniteVec3(roSet.m_oWorldBounds.m_v3Max))
    {
      oMerged.Expand(roSet.m_oWorldBounds);
      bAnyActive = true;
    }
  }

  if (bAnyActive)
  {
    if (fSysPad > 0.0f)
    {
      const core::math::Vec3 v3Pad(fSysPad, fSysPad, fSysPad);
      oMerged.m_v3Min = oMerged.m_v3Min - v3Pad;
      oMerged.m_v3Max = oMerged.m_v3Max + v3Pad;
    }
    m_oWorldBounds = oMerged;
    m_bHasActiveBounds = true;
  }
  else
  {
    m_oWorldBounds = MakeOriginFallbackBounds(v3Origin, fSysPad);
    m_bHasActiveBounds = false;
  }
}

bool CParticleSystemInstance::TriggerBurst(uint32_t _uSetIndex, uint32_t _uCount) noexcept
{
  if ((_uSetIndex >= m_vctSets.size()) || (_uCount == 0u))
  {
    return false;
  }

  m_vctSets[_uSetIndex].m_uPendingManualBurstCount += _uCount;
  return true;
}

bool CParticleSystemInstance::SetSetRenderTargetBuffer(
    uint32_t _uSetIndex,
    void* _pBuffer,
    size_t _uBufferBytes) noexcept
{
  if (_uSetIndex >= m_vctSets.size())
  {
    return false;
  }

  m_vctSets[_uSetIndex].m_pRenderTargetBuffer = _pBuffer;
  m_vctSets[_uSetIndex].m_uRenderTargetBufferBytes = _uBufferBytes;
  return true;
}

void CParticleSystemInstance::SetWorldTransform(
    const core::math::Mat4& _rm4WorldTransform,
    float _fReferenceDt,
    bool _bTeleport) noexcept
{
  const core::math::Vec3 v3NewPos = _rm4WorldTransform.TransformPoint(core::math::Vec3::Zero());

  if (_bTeleport || !m_bHasPrevTransform)
  {
    m_m4PrevWorldTransform = _rm4WorldTransform;
    m_m4CurrWorldTransform = _rm4WorldTransform;
    m_v3WorldVelocity = core::math::Vec3::Zero();
    m_bHasPrevTransform = true;
    if ((m_pAsset != nullptr) &&
        ((m_pAsset->GetConfig().m_eBoundsMode == EBoundsMode::Fixed) || !m_bHasActiveBounds))
    {
      RecomputeSystemWorldBounds();
    }
    return;
  }

  const core::math::Vec3 v3OldPos = m_m4CurrWorldTransform.TransformPoint(core::math::Vec3::Zero());
  m_m4PrevWorldTransform = m_m4CurrWorldTransform;
  m_m4CurrWorldTransform = _rm4WorldTransform;

  if (std::isfinite(_fReferenceDt) && (_fReferenceDt > kMinSafeParticleLifetime))
  {
    m_v3WorldVelocity = (v3NewPos - v3OldPos) * (1.0f / _fReferenceDt);
  }
  else
  {
    m_v3WorldVelocity = core::math::Vec3::Zero();
  }

  if ((m_pAsset != nullptr) &&
      ((m_pAsset->GetConfig().m_eBoundsMode == EBoundsMode::Fixed) || !m_bHasActiveBounds))
  {
    RecomputeSystemWorldBounds();
  }
}

SParticleSetRuntimeState* CParticleSystemInstance::GetSetState(uint32_t _uSetIndex) noexcept
{
  if (_uSetIndex >= m_vctSets.size())
  {
    return nullptr;
  }
  return &m_vctSets[_uSetIndex];
}

const SParticleSetRuntimeState* CParticleSystemInstance::GetSetState(uint32_t _uSetIndex) const noexcept
{
  if (_uSetIndex >= m_vctSets.size())
  {
    return nullptr;
  }
  return &m_vctSets[_uSetIndex];
}

uint32_t CParticleSystemInstance::GetTotalAliveParticles() const noexcept
{
  uint32_t uTotal = 0u;
  for (const SParticleSetRuntimeState& roSet : m_vctSets)
  {
    uTotal += roSet.m_oStorage.AliveCount();
  }
  return uTotal;
}

uint32_t CParticleSystemInstance::GetTotalOccupiedParticles() const noexcept
{
  uint32_t uTotal = 0u;
  for (const SParticleSetRuntimeState& roSet : m_vctSets)
  {
    uTotal += roSet.m_oStorage.OccupiedCount();
  }
  return uTotal;
}

} // namespace psy
