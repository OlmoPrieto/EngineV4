#include "psy/ParticleSystemComponent.h"

#include "core/math/MathCommon.h"
#include "ecs/ComponentReflection.h"
#include "psy/PsyHotReloader.h"
#include "scene/Transform.h"

#include <chrono>
#include <cmath>
#include <cstring>

namespace psy
{

namespace
{

void CopySetName(char* _pDst, uint32_t _uCapacity, const std::string& _rsSrc, uint32_t _uFallbackIndex) noexcept
{
  if ((_pDst == nullptr) || (_uCapacity == 0u))
  {
    return;
  }

  if (!_rsSrc.empty())
  {
    std::strncpy(_pDst, _rsSrc.c_str(), _uCapacity - 1u);
    _pDst[_uCapacity - 1u] = '\0';
    return;
  }

  std::snprintf(_pDst, _uCapacity, "Set_%u", _uFallbackIndex);
}

[[nodiscard]] float SanitizeTimeScale(float _fTimeScale) noexcept
{
  if (!std::isfinite(_fTimeScale) || (_fTimeScale < 0.0f))
  {
    return 0.0f;
  }
  return _fTimeScale;
}

} // namespace

void RegisterPsyComponents(ecs::CRegistry& _rRegistry)
{
  _rRegistry.RegisterComponent<ParticleSystemComponent>(
      "ParticleSystemComponent",
      {
          ECS_FIELD(ParticleSystemComponent, m_hAsset, ecs::EFieldType::Handle32),
          ECS_FIELD(ParticleSystemComponent, m_hInstance, ecs::EFieldType::Handle32),
          ECS_FIELD(ParticleSystemComponent, m_fTimeScale, ecs::EFieldType::Float),
          ECS_FIELD(ParticleSystemComponent, m_uSeed, ecs::EFieldType::Custom),
          ECS_FIELD(ParticleSystemComponent, m_bUseCustomSeed, ecs::EFieldType::Bool),
          ECS_FIELD(ParticleSystemComponent, m_bPlayOnAwake, ecs::EFieldType::Bool),
          ECS_FIELD(ParticleSystemComponent, m_bAutoDestroy, ecs::EFieldType::Bool),
          ECS_FIELD(ParticleSystemComponent, m_bDebugDrawBounds, ecs::EFieldType::Bool),
          ECS_FIELD(ParticleSystemComponent, m_bDebugDrawEmitters, ecs::EFieldType::Bool),
      });
}

bool CParticleSystemEcsSystem::Initialize(
    uint32_t _uMaxInstances,
    assets::CAssetManager* _pAssetManager,
    CPsyHotReloader* _pHotReloader)
{
  Shutdown();
  if (!m_oPool.Initialize(_uMaxInstances))
  {
    return false;
  }
  m_pAssetManager = _pAssetManager;
  m_pHotReloader = _pHotReloader;
  m_vctPendingImmediateDestroy.reserve(32u);
  m_oLastMetrics.m_vctSetMetrics.reserve(64u);
  return true;
}

void CParticleSystemEcsSystem::Shutdown() noexcept
{
  m_oPool.Shutdown();
  m_pAssetManager = nullptr;
  m_pHotReloader = nullptr;
  m_oLastMetrics = {};
  m_vctPendingImmediateDestroy.clear();
}

const CParticleSystemAsset* CParticleSystemEcsSystem::ResolveAsset(
    const ParticleSystemComponent& _roComp) const noexcept
{
  if (_roComp.m_pDirectAsset != nullptr)
  {
    return _roComp.m_pDirectAsset;
  }
  if ((m_pAssetManager != nullptr) && _roComp.m_hAsset.IsValid())
  {
    return m_pAssetManager->Get<CParticleSystemAsset>(_roComp.m_hAsset);
  }
  return nullptr;
}

CParticleSystemInstance* CParticleSystemEcsSystem::EnsureInstance(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity) noexcept
{
  if (!m_oPool.IsInitialized() || !_rRegistry.IsAlive(_hEntity))
  {
    return nullptr;
  }

  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return nullptr;
  }

  if (pComp->m_hInstance.IsValid())
  {
    if (CParticleSystemInstance* pExisting = m_oPool.TryGet(pComp->m_hInstance))
    {
      return pExisting;
    }
    pComp->m_hInstance = ParticleSystemInstanceHandle::Invalid();
  }

  const CParticleSystemAsset* pAsset = ResolveAsset(*pComp);
  if ((pAsset == nullptr) || (pAsset->GetSetCount() == 0u))
  {
    return nullptr;
  }

  SParticleSpawnParams oParams{};
  if (const scene::Transform* pTransform = _rRegistry.TryGet<scene::Transform>(_hEntity))
  {
    oParams.m_m4WorldTransform = pTransform->m_m4WorldMatrix;
  }
  oParams.m_uSeedOverride = pComp->m_uSeed;
  oParams.m_bUseSeedOverride = pComp->m_bUseCustomSeed;
  // Pool-side autoDestroy is disabled so CParticleSystemEcsSystem controls entity destruction cleanly.
  oParams.m_bAutoDestroy = false;
  oParams.m_bAutoPlay = false;

  const ParticleSystemInstanceHandle hInst = m_oPool.Spawn(*pAsset, oParams, pComp->m_hAsset);
  if (!hInst.IsValid())
  {
    return nullptr;
  }

  pComp->m_hInstance = hInst;
  pComp->m_bTeleportNextSync = true;

  CParticleSystemInstance* pInstance = m_oPool.TryGet(hInst);
  if (pInstance != nullptr)
  {
    SyncTransformToInstance(_rRegistry, _hEntity, *pComp, *pInstance, 0.0f);
    SyncBlackboardOverrides(*pComp, *pInstance);
  }
  return pInstance;
}

CParticleSystemInstance* CParticleSystemEcsSystem::TryGetInstance(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity) noexcept
{
  if (!_rRegistry.IsAlive(_hEntity))
  {
    return nullptr;
  }
  const ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if ((pComp == nullptr) || !pComp->m_hInstance.IsValid())
  {
    return nullptr;
  }
  return m_oPool.TryGet(pComp->m_hInstance);
}

const CParticleSystemInstance* CParticleSystemEcsSystem::TryGetInstance(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity) const noexcept
{
  if (!_rRegistry.IsAlive(_hEntity))
  {
    return nullptr;
  }
  const ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if ((pComp == nullptr) || !pComp->m_hInstance.IsValid())
  {
    return nullptr;
  }
  return m_oPool.TryGet(pComp->m_hInstance);
}

bool CParticleSystemEcsSystem::Play(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept
{
  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return false;
  }

  CParticleSystemInstance* pInstance = EnsureInstance(_rRegistry, _hEntity);
  if (pInstance == nullptr)
  {
    pComp->m_bPendingPlay = true;
    return false;
  }

  SyncTransformToInstance(_rRegistry, _hEntity, *pComp, *pInstance, 0.0f);
  SyncBlackboardOverrides(*pComp, *pInstance);
  if (pInstance->IsPaused())
  {
    pInstance->Resume();
  }
  else
  {
    pInstance->Play();
  }
  pComp->m_bHasStartedPlayback = true;
  pComp->m_bPendingPlay = false;
  return true;
}

bool CParticleSystemEcsSystem::Pause(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept
{
  CParticleSystemInstance* pInstance = TryGetInstance(_rRegistry, _hEntity);
  if (pInstance == nullptr)
  {
    return false;
  }
  pInstance->Pause();
  return true;
}

bool CParticleSystemEcsSystem::Stop(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    bool _bForceImmediateKill) noexcept
{
  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return false;
  }
  pComp->m_bPendingPlay = false;
  CParticleSystemInstance* pInstance = TryGetInstance(_rRegistry, _hEntity);
  if (pInstance == nullptr)
  {
    return false;
  }
  pInstance->Stop(_bForceImmediateKill);
  return true;
}

bool CParticleSystemEcsSystem::Restart(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    bool _bResetRngToSeed) noexcept
{
  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return false;
  }

  CParticleSystemInstance* pInstance = EnsureInstance(_rRegistry, _hEntity);
  if (pInstance == nullptr)
  {
    return false;
  }

  if (pComp->m_bUseCustomSeed && (pInstance->GetInstanceSeed() != pComp->m_uSeed))
  {
    pInstance->ResetForReuse(pComp->m_uSeed, false);
  }

  pComp->m_bTeleportNextSync = true;
  SyncTransformToInstance(_rRegistry, _hEntity, *pComp, *pInstance, 0.0f);
  SyncBlackboardOverrides(*pComp, *pInstance);
  pInstance->Restart(_bResetRngToSeed);
  pComp->m_bHasStartedPlayback = true;
  pComp->m_bPendingPlay = false;
  return true;
}

bool CParticleSystemEcsSystem::TriggerBurst(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    uint32_t _uSetIndex,
    uint32_t _uCount) noexcept
{
  CParticleSystemInstance* pInstance = EnsureInstance(_rRegistry, _hEntity);
  if (pInstance == nullptr)
  {
    return false;
  }
  return pInstance->TriggerBurst(_uSetIndex, _uCount);
}

SParticleTickStats CParticleSystemEcsSystem::ScrubToTime(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    float _fTargetTimeSeconds,
    float _fStepDt,
    uint32_t _uMaxWarmupSteps,
    const IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  SParticleTickStats oStats{};
  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return oStats;
  }

  CParticleSystemInstance* pInstance = EnsureInstance(_rRegistry, _hEntity);
  if (pInstance == nullptr)
  {
    return oStats;
  }

  if (pComp->m_bUseCustomSeed && (pInstance->GetInstanceSeed() != pComp->m_uSeed))
  {
    pInstance->ResetForReuse(pComp->m_uSeed, false);
  }

  pComp->m_bTeleportNextSync = true;
  SyncTransformToInstance(_rRegistry, _hEntity, *pComp, *pInstance, 0.0f);
  SyncBlackboardOverrides(*pComp, *pInstance);

  const float fClampedTime =
      (!std::isfinite(_fTargetTimeSeconds) || (_fTargetTimeSeconds <= 0.0f)) ? 0.0f : _fTargetTimeSeconds;

  // Reset deterministically to seed at t = 0 and advance in fixed steps bounded by _uMaxWarmupSteps.
  pInstance->Restart(true);
  pComp->m_bHasStartedPlayback = true;
  pComp->m_bPendingPlay = false;

  if (fClampedTime <= 0.0f)
  {
    oStats.m_uTotalAlive = pInstance->GetTotalAliveParticles();
    oStats.m_uTotalOccupied = pInstance->GetTotalOccupiedParticles();
    return oStats;
  }

  const uint32_t uMaxSteps = (_uMaxWarmupSteps > 0u) ? _uMaxWarmupSteps : kDefaultMaxScrubWarmupSteps;
  const SWarmupPlan oPlan =
      pInstance->GetClock().ComputeWarmupPlanForDuration(fClampedTime, _fStepDt, uMaxSteps);

  const CNullDataProvider oNullProvider{};
  const IDataProvider& roProvider = (_pDataProvider != nullptr) ? *_pDataProvider : oNullProvider;

  for (uint32_t uStep = 0u; uStep < oPlan.m_uFullSteps; ++uStep)
  {
    if (pInstance->IsStopped())
    {
      break;
    }
    pInstance->ExecuteSingleStep(oPlan.m_fStepDt, roProvider, &oStats, _pJobSystem, false);
    ++oStats.m_uWarmupStepsExecuted;
  }

  if ((oPlan.m_fRemainderDt > 0.0f) && !pInstance->IsStopped())
  {
    pInstance->ExecuteSingleStep(oPlan.m_fRemainderDt, roProvider, &oStats, _pJobSystem, false);
    ++oStats.m_uWarmupStepsExecuted;
  }

  oStats.m_bFixedStepsClamped = oPlan.m_bClamped;
  oStats.m_uTotalAlive = pInstance->GetTotalAliveParticles();
  oStats.m_uTotalOccupied = pInstance->GetTotalOccupiedParticles();
  return oStats;
}

bool CParticleSystemEcsSystem::ReleaseInstance(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept
{
  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return false;
  }

  bool bReleased = false;
  if (pComp->m_hInstance.IsValid())
  {
    bReleased = m_oPool.Destroy(pComp->m_hInstance);
    pComp->m_hInstance = ParticleSystemInstanceHandle::Invalid();
  }
  pComp->m_bHasStartedPlayback = false;
  pComp->m_bPendingPlay = false;
  return bReleased;
}

bool CParticleSystemEcsSystem::SetAsset(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    ParticleSystemAssetHandle _hAsset,
    bool _bAutoPlay) noexcept
{
  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return false;
  }

  (void)ReleaseInstance(_rRegistry, _hEntity);
  pComp->m_hAsset = _hAsset;
  pComp->m_pDirectAsset = nullptr;
  pComp->m_bPlayOnAwake = _bAutoPlay;
  pComp->m_bTeleportNextSync = true;
  if (_bAutoPlay)
  {
    return Play(_rRegistry, _hEntity);
  }
  return true;
}

bool CParticleSystemEcsSystem::SetDirectAsset(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const CParticleSystemAsset* _pAsset,
    bool _bAutoPlay) noexcept
{
  ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if (pComp == nullptr)
  {
    return false;
  }

  (void)ReleaseInstance(_rRegistry, _hEntity);
  pComp->m_hAsset = ParticleSystemAssetHandle::Invalid();
  pComp->m_pDirectAsset = _pAsset;
  pComp->m_bPlayOnAwake = _bAutoPlay;
  pComp->m_bTeleportNextSync = true;
  if (_bAutoPlay && (_pAsset != nullptr))
  {
    return Play(_rRegistry, _hEntity);
  }
  return true;
}

bool CParticleSystemEcsSystem::TriggerHotReload(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity)
{
  if ((m_pHotReloader == nullptr) || !_rRegistry.IsAlive(_hEntity))
  {
    return false;
  }
  const ParticleSystemComponent* pComp = _rRegistry.TryGet<ParticleSystemComponent>(_hEntity);
  if ((pComp == nullptr) || !pComp->m_hAsset.IsValid())
  {
    return false;
  }
  return m_pHotReloader->TriggerReloadNow(pComp->m_hAsset);
}

void CParticleSystemEcsSystem::Tick(
    ecs::CRegistry& _rRegistry,
    const SPsyFrameTime& _roFrameTime,
    ecs::CCommandBuffer* _pCmdBuffer,
    const IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  const auto oStartTime = std::chrono::steady_clock::now();

  m_oLastMetrics.m_uActiveComponents = 0u;
  m_oLastMetrics.m_uTickedInstances = 0u;
  m_oLastMetrics.m_uAutoDestroyedEntities = 0u;
  m_oLastMetrics.m_uHotReloadedInstances = 0u;
  m_oLastMetrics.m_uTotalAliveParticles = 0u;
  m_oLastMetrics.m_uTotalOccupiedParticles = 0u;
  m_oLastMetrics.m_uTotalCapacity = 0u;
  m_oLastMetrics.m_vctSetMetrics.clear();
  m_vctPendingImmediateDestroy.clear();

  if (!m_oPool.IsInitialized())
  {
    m_oLastMetrics.m_fCpuSimulationTimeMs = 0.0f;
    return;
  }

  for (auto [hEntity, rComp] : _rRegistry.View<ParticleSystemComponent>())
  {
    ++m_oLastMetrics.m_uActiveComponents;

    const CParticleSystemAsset* pAsset = ResolveAsset(rComp);
    if ((pAsset == nullptr) || (pAsset->GetSetCount() == 0u))
    {
      continue;
    }

    CParticleSystemInstance* pInstance = nullptr;
    if (rComp.m_hInstance.IsValid())
    {
      pInstance = m_oPool.TryGet(rComp.m_hInstance);
      if (pInstance == nullptr)
      {
        rComp.m_hInstance = ParticleSystemInstanceHandle::Invalid();
      }
    }

    if (pInstance == nullptr)
    {
      if (!rComp.m_bPlayOnAwake && !rComp.m_bPendingPlay)
      {
        continue;
      }

      pInstance = EnsureInstance(_rRegistry, hEntity);
      if (pInstance == nullptr)
      {
        continue;
      }

      pInstance->Play();
      rComp.m_bHasStartedPlayback = true;
      rComp.m_bPendingPlay = false;
    }
    else if (pInstance->NeedsAssetSync(*pAsset))
    {
      if (pInstance->SyncWithAsset(*pAsset, true))
      {
        ++m_oLastMetrics.m_uHotReloadedInstances;
      }
    }

    const float fTimeScale = SanitizeTimeScale(rComp.m_fTimeScale);
    const SPsyFrameTime oEffectiveTime(
        _roFrameTime.m_fScaledDt * fTimeScale,
        _roFrameTime.m_fUnscaledDt);
    const float fRefDt =
        (pInstance->GetClock().GetConfig().m_eTimeMode == ETimeMode::Unscaled)
            ? oEffectiveTime.m_fUnscaledDt
            : oEffectiveTime.m_fScaledDt;

    SyncTransformToInstance(_rRegistry, hEntity, rComp, *pInstance, fRefDt);
    SyncBlackboardOverrides(rComp, *pInstance);

    if (rComp.m_bPendingPlay)
    {
      pInstance->Play();
      rComp.m_bHasStartedPlayback = true;
      rComp.m_bPendingPlay = false;
    }

    (void)pInstance->Tick(oEffectiveTime, _pDataProvider, _pJobSystem);
    ++m_oLastMetrics.m_uTickedInstances;

    const uint32_t uSetCount = pInstance->GetSetCount();
    const uint32_t uTotalOccupied = pInstance->GetTotalOccupiedParticles();

    // AutoDestroy fires ONLY when playback has finished (Stopped) AND every set (parents + child
    // sub-emitters) has 0 occupied particles AND no pending events remain in any ring buffer.
    if (rComp.m_bAutoDestroy &&
        rComp.m_bHasStartedPlayback &&
        pInstance->IsStopped() &&
        (uTotalOccupied == 0u) &&
        !HasPendingEvents(*pInstance))
    {
      (void)m_oPool.Destroy(rComp.m_hInstance);
      rComp.m_hInstance = ParticleSystemInstanceHandle::Invalid();
      ++m_oLastMetrics.m_uAutoDestroyedEntities;

      if (_pCmdBuffer != nullptr)
      {
        _pCmdBuffer->DestroyEntity(hEntity);
      }
      else
      {
        m_vctPendingImmediateDestroy.push_back(hEntity);
      }
      continue;
    }

    for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
    {
      const SParticleSetRuntimeState* pSetState = pInstance->GetSetState(uSetIdx);
      const SParticleSetAssetDesc* pSetDesc = pAsset->GetSet(uSetIdx);
      if ((pSetState == nullptr) || (pSetDesc == nullptr))
      {
        continue;
      }

      const uint32_t uAlive = pSetState->m_oStorage.AliveCount();
      const uint32_t uOccupied = pSetState->m_oStorage.OccupiedCount();
      const uint32_t uCap = pSetState->m_oStorage.MaxParticles();

      m_oLastMetrics.m_uTotalAliveParticles += uAlive;
      m_oLastMetrics.m_uTotalOccupiedParticles += uOccupied;
      m_oLastMetrics.m_uTotalCapacity += uCap;

      SPsyEcsSetMetric oSetMetric{};
      CopySetName(oSetMetric.m_acName, SPsyEcsSetMetric::kMaxNameLength, pSetDesc->m_sName, uSetIdx);
      oSetMetric.m_uAliveParticles = uAlive;
      oSetMetric.m_uOccupiedParticles = uOccupied;
      oSetMetric.m_uCapacity = uCap;
      m_oLastMetrics.m_vctSetMetrics.push_back(oSetMetric);
    }
  }

  for (ecs::Entity hEntity : m_vctPendingImmediateDestroy)
  {
    if (_rRegistry.IsAlive(hEntity))
    {
      _rRegistry.DestroyEntity(hEntity);
    }
  }

  const auto oEndTime = std::chrono::steady_clock::now();
  const double dElapsedMs =
      std::chrono::duration<double, std::milli>(oEndTime - oStartTime).count();
  m_oLastMetrics.m_fCpuSimulationTimeMs = static_cast<float>(dElapsedMs);
}

void CParticleSystemEcsSystem::SyncTransformToInstance(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    ParticleSystemComponent& _rComp,
    CParticleSystemInstance& _rInstance,
    float _fReferenceDt) noexcept
{
  const scene::Transform* pTransform = _rRegistry.TryGet<scene::Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return;
  }

  _rInstance.SetWorldTransform(pTransform->m_m4WorldMatrix, _fReferenceDt, _rComp.m_bTeleportNextSync);
  _rComp.m_bTeleportNextSync = false;
}

void CParticleSystemEcsSystem::SyncBlackboardOverrides(
    const ParticleSystemComponent& _roComp,
    CParticleSystemInstance& _rInstance) noexcept
{
  CVfxBlackboard& rDst = _rInstance.GetBlackboard();
  const CVfxBlackboard* pParent = rDst.GetParent();
  rDst.Clear();
  rDst.SetParent(pParent);

  const uint32_t uCount = _roComp.m_oBlackboardOverrides.Size();
  const SBlackboardEntry* pEntries = _roComp.m_oBlackboardOverrides.Entries();
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const SBlackboardEntry& roEntry = pEntries[uIdx];
    switch (roEntry.m_eType)
    {
      case EBlackboardValueType::Float:
      {
        float fVal = 0.0f;
        if (_roComp.m_oBlackboardOverrides.TryGetFloat(roEntry.m_uId, fVal))
        {
          (void)rDst.SetFloat(roEntry.m_uId, fVal);
        }
        break;
      }
      case EBlackboardValueType::Vec2:
      {
        core::math::Vec2 v2Val{};
        if (_roComp.m_oBlackboardOverrides.TryGetVec2(roEntry.m_uId, v2Val))
        {
          (void)rDst.SetVec2(roEntry.m_uId, v2Val);
        }
        break;
      }
      case EBlackboardValueType::Vec3:
      {
        core::math::Vec3 v3Val{};
        if (_roComp.m_oBlackboardOverrides.TryGetVec3(roEntry.m_uId, v3Val))
        {
          (void)rDst.SetVec3(roEntry.m_uId, v3Val);
        }
        break;
      }
      case EBlackboardValueType::Vec4:
      {
        core::math::Vec4 v4Val{};
        if (_roComp.m_oBlackboardOverrides.TryGetVec4(roEntry.m_uId, v4Val))
        {
          (void)rDst.SetVec4(roEntry.m_uId, v4Val);
        }
        break;
      }
      case EBlackboardValueType::UInt32:
      {
        uint32_t uVal = 0u;
        if (_roComp.m_oBlackboardOverrides.TryGetUInt(roEntry.m_uId, uVal))
        {
          (void)rDst.SetUInt(roEntry.m_uId, uVal);
        }
        break;
      }
    }
  }
}

bool CParticleSystemEcsSystem::HasPendingEvents(const CParticleSystemInstance& _roInstance) noexcept
{
  const uint32_t uSetCount = _roInstance.GetSetCount();
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetRuntimeState* pSetState = _roInstance.GetSetState(uSetIdx);
    if (pSetState != nullptr)
    {
      if ((pSetState->m_oEvents.GetReadCount() > 0u) || (pSetState->m_oEvents.GetWriteCount() > 0u))
      {
        return true;
      }
    }
  }
  return false;
}

} // namespace psy
