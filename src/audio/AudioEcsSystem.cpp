#include "audio/AudioEcsSystem.h"

#include "assets/AssetManager.h"
#include "core/math/Mat4.h"

#include <algorithm>

namespace audio
{

namespace
{

[[nodiscard]] EAudioBus ToAudioBus(uint8_t _uBus) noexcept
{
  if (_uBus < static_cast<uint8_t>(EAudioBus::Count))
  {
    return static_cast<EAudioBus>(_uBus);
  }
  return EAudioBus::SFX;
}

[[nodiscard]] EAudioAttenuationModel ToAttenuationModel(uint8_t _uModel) noexcept
{
  switch (_uModel)
  {
    case 0u:
      return EAudioAttenuationModel::None;
    case 1u:
      return EAudioAttenuationModel::InverseDistanceClamped;
    case 2u:
      return EAudioAttenuationModel::LinearClamped;
    case 3u:
      return EAudioAttenuationModel::ExponentialClamped;
    default:
      return EAudioAttenuationModel::InverseDistanceClamped;
  }
}

void ExtractWorldPose(
    const scene::Transform& _roTransform,
    core::math::Vec3& _rv3OutPosition,
    core::math::Quat& _rqOutRotation) noexcept
{
  if (_roTransform.IsDirty() && !_roTransform.HasParent())
  {
    _rv3OutPosition = _roTransform.m_v3LocalPosition;
    _rqOutRotation = _roTransform.m_qLocalRotation.Normalize();
    return;
  }

  _rv3OutPosition = _roTransform.WorldPosition();

  const core::math::Vec3 v3Right = _roTransform.WorldRight().Normalize();
  const core::math::Vec3 v3Up = _roTransform.WorldUp().Normalize();
  const core::math::Vec3 v3Back = (-_roTransform.WorldForward()).Normalize();

  const core::math::Mat4 m4Rot(
      core::math::Vec4(v3Right, 0.0f),
      core::math::Vec4(v3Up, 0.0f),
      core::math::Vec4(v3Back, 0.0f),
      core::math::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
  _rqOutRotation = core::math::Quat::FromMat4(m4Rot).Normalize();
}

[[nodiscard]] AudioSourceDesc BuildSourceDesc(const scene::AudioSource& _roSource) noexcept
{
  AudioSourceDesc oDesc{};
  oDesc.m_hClip = _roSource.m_hClip;
  oDesc.m_fVolume = _roSource.m_fVolume;
  oDesc.m_fPitch = _roSource.m_fPitch;
  oDesc.m_fMinDistance = _roSource.m_fMinDistance;
  oDesc.m_fMaxDistance = _roSource.m_fMaxDistance;
  oDesc.m_bLooping = _roSource.m_bLooping;
  oDesc.m_bSpatialized = _roSource.m_bSpatialized;
  oDesc.m_eBus = ToAudioBus(_roSource.m_uBus);
  oDesc.m_eAttenuation = ToAttenuationModel(_roSource.m_uAttenuationModel);
  oDesc.m_bStreaming = _roSource.m_bStreaming;
  oDesc.m_bLevelScoped = !_roSource.m_bPersistentAcrossScenes;
  oDesc.m_bEnableHrtf = _roSource.m_bEnableHrtf;
  return oDesc;
}

} // namespace

bool CAudioEcsSystem::Initialize(
    IAudioBackend* _pBackend,
    assets::CAssetManager* _pAssetManager,
    const SAudioEcsSystemConfig& _roConfig)
{
  if (m_bInitialized)
  {
    Shutdown();
  }

  if (_pBackend == nullptr)
  {
    return false;
  }

  m_pBackend = _pBackend;
  m_pAssetManager = _pAssetManager;
  m_oConfig = _roConfig;
  if (m_oConfig.m_uMaxPhysicalVoices == 0u)
  {
    m_oConfig.m_uMaxPhysicalVoices = 64u;
  }

  m_oLastStats = SAudioEcsTickStats{};
  m_v3CachedListenerPos = core::math::Vec3::Zero();
  m_qCachedListenerRot = core::math::Quat::Identity();
  m_vctTrackedBindings.clear();
  m_dctEntityRawToBindingIndex.clear();
  m_vctTrackedBindings.reserve(m_oConfig.m_uMaxPhysicalVoices);
  m_dctEntityRawToBindingIndex.reserve(m_oConfig.m_uMaxPhysicalVoices);

  m_bInitialized = true;
  return true;
}

void CAudioEcsSystem::Shutdown() noexcept
{
  (void)ReleaseAllTrackedVoices();
  m_oLastStats = SAudioEcsTickStats{};
  m_v3CachedListenerPos = core::math::Vec3::Zero();
  m_qCachedListenerRot = core::math::Quat::Identity();
  m_bInitialized = false;
}

SAudioEcsTickStats CAudioEcsSystem::Tick(ecs::CRegistry& _rRegistry, float _fDeltaSeconds) noexcept
{
  SAudioEcsTickStats oStats{};
  if (!IsInitialized() || !m_pBackend->IsInitialized())
  {
    m_oLastStats = oStats;
    return oStats;
  }

  // 1. Reclaim voices whose owning entity was destroyed or lost its AudioSource component.
  for (size_t uIdx = m_vctTrackedBindings.size(); uIdx > 0u; --uIdx)
  {
    const size_t uSlot = uIdx - 1u;
    const STrackedVoiceBinding oBinding = m_vctTrackedBindings[uSlot];

    const bool bStillValid =
        _rRegistry.IsAlive(oBinding.m_hEntity) &&
        _rRegistry.Has<scene::AudioSource>(oBinding.m_hEntity);

    if (!bStillValid)
    {
      if (oBinding.m_hRuntimeSource.IsValid())
      {
        if (m_pSpatializer != nullptr)
        {
          m_pSpatializer->OnVoiceReleased(oBinding.m_hRuntimeSource);
        }
        (void)m_pBackend->Stop(oBinding.m_hRuntimeSource);
        (void)m_pBackend->DestroySource(oBinding.m_hRuntimeSource);
      }

      m_dctEntityRawToBindingIndex.erase(oBinding.m_hEntity.Raw());
      const size_t uLast = m_vctTrackedBindings.size() - 1u;
      if (uSlot != uLast)
      {
        m_vctTrackedBindings[uSlot] = m_vctTrackedBindings[uLast];
        m_dctEntityRawToBindingIndex[m_vctTrackedBindings[uSlot].m_hEntity.Raw()] =
            static_cast<uint32_t>(uSlot);
      }
      m_vctTrackedBindings.pop_back();
      ++oStats.m_uReclaimedDestroyedEntityVoices;
    }
  }

  // 2. Synchronize active AudioListener transform to the audio backend.
  {
    auto oListenerView = _rRegistry.View<scene::AudioListener, scene::Transform>();
    for (auto oIt = oListenerView.begin(); oIt != oListenerView.end(); ++oIt)
    {
      auto [hEntity, rListener, rTransform] = *oIt;
      (void)hEntity;
      if (!rListener.m_bActive)
      {
        continue;
      }

      ++oStats.m_uActiveListeners;
      if (oStats.m_uActiveListeners == 1u)
      {
        ExtractWorldPose(rTransform, m_v3CachedListenerPos, m_qCachedListenerRot);
        oStats.m_v3ListenerPosition = m_v3CachedListenerPos;
        m_pBackend->SetListenerTransform(
            m_v3CachedListenerPos,
            m_qCachedListenerRot,
            rListener.m_fMasterVolume);
      }
    }

    if (oStats.m_uActiveListeners == 0u)
    {
      auto oListenerOnlyView = _rRegistry.View<scene::AudioListener>();
      for (auto oIt = oListenerOnlyView.begin(); oIt != oListenerOnlyView.end(); ++oIt)
      {
        auto [hEntity, rListener] = *oIt;
        (void)hEntity;
        if (!rListener.m_bActive)
        {
          continue;
        }
        ++oStats.m_uActiveListeners;
        if (oStats.m_uActiveListeners == 1u)
        {
          m_v3CachedListenerPos = core::math::Vec3::Zero();
          m_qCachedListenerRot = core::math::Quat::Identity();
          oStats.m_v3ListenerPosition = m_v3CachedListenerPos;
          m_pBackend->SetListenerTransform(
              m_v3CachedListenerPos,
              m_qCachedListenerRot,
              rListener.m_fMasterVolume);
        }
      }
    }
  }

  // 3. Synchronize all AudioSource entities, trigger PlayOnAwake, and propagate 3D transforms.
  {
    auto oSourceView = _rRegistry.View<scene::AudioSource>();
    for (auto oIt = oSourceView.begin(); oIt != oSourceView.end(); ++oIt)
    {
      auto [hEntity, rSource] = *oIt;
      ++oStats.m_uSyncedSourceEntities;

      if (!rSource.m_hClip.IsValid() &&
          (rSource.m_uClipAssetId != kInvalidAssetId) &&
          m_oConfig.m_bAutoLoadClipsByAssetId &&
          (m_pAssetManager != nullptr))
      {
        rSource.m_hClip = m_pAssetManager->FindHandle<AudioClipAsset>(rSource.m_uClipAssetId);
      }

      const auto oFound = m_dctEntityRawToBindingIndex.find(hEntity.Raw());
      const bool bHasBinding = (oFound != m_dctEntityRawToBindingIndex.end());

      if (bHasBinding)
      {
        STrackedVoiceBinding& rBinding = m_vctTrackedBindings[oFound->second];
        rBinding.m_bPersistentAcrossScenes = rSource.m_bPersistentAcrossScenes;
        if (rBinding.m_hRuntimeSource.IsValid() && !m_pBackend->IsSourceValid(rBinding.m_hRuntimeSource))
        {
          rBinding.m_hRuntimeSource = AudioSourceHandle::Invalid();
          rSource.m_hRuntimeSource = AudioSourceHandle::Invalid();
        }
        else if (rBinding.m_hRuntimeSource.IsValid())
        {
          rSource.m_hRuntimeSource = rBinding.m_hRuntimeSource;
        }
      }

      if (rSource.m_bPlayOnAwake)
      {
        const bool bAlreadyTriggered =
            bHasBinding && m_vctTrackedBindings[oFound->second].m_bAwakeTriggered;
        if (!bAlreadyTriggered)
        {
          if (PlayEntity(_rRegistry, hEntity))
          {
            const auto oAfterPlay = m_dctEntityRawToBindingIndex.find(hEntity.Raw());
            if (oAfterPlay != m_dctEntityRawToBindingIndex.end())
            {
              m_vctTrackedBindings[oAfterPlay->second].m_bAwakeTriggered = true;
            }
          }
        }
      }

      if (!rSource.m_hRuntimeSource.IsValid() || !m_pBackend->IsSourceValid(rSource.m_hRuntimeSource))
      {
        continue;
      }

      const AudioSourceHandle hVoice = rSource.m_hRuntimeSource;
      (void)m_pBackend->SetSourceVolume(hVoice, rSource.m_fVolume);
      (void)m_pBackend->SetSourceLooping(hVoice, rSource.m_bLooping);
      (void)m_pBackend->SetSourceBus(hVoice, ToAudioBus(rSource.m_uBus));
      (void)m_pBackend->SetSourceDistanceRange(
          hVoice,
          rSource.m_fMinDistance,
          rSource.m_fMaxDistance,
          ToAttenuationModel(rSource.m_uAttenuationModel));

      float fEffectivePitch = rSource.m_fPitch;
      if (const scene::Transform* pTransform = _rRegistry.TryGet<scene::Transform>(hEntity))
      {
        core::math::Vec3 v3Pos = core::math::Vec3::Zero();
        core::math::Quat qRot = core::math::Quat::Identity();
        ExtractWorldPose(*pTransform, v3Pos, qRot);
        (void)m_pBackend->SetSourceTransform(hVoice, v3Pos, qRot);

        if (rSource.m_bSpatialized)
        {
          SSpatialVoiceEvaluation oEval = EvaluateSpatialVoice3D(
              v3Pos,
              m_v3CachedListenerPos,
              m_qCachedListenerRot,
              rSource.m_fMinDistance,
              rSource.m_fMaxDistance,
              ToAttenuationModel(rSource.m_uAttenuationModel));

          if (rSource.m_bEnableHrtf && (m_pSpatializer != nullptr))
          {
            m_pSpatializer->EvaluateBinauralVoice(
                hVoice,
                v3Pos,
                m_v3CachedListenerPos,
                m_qCachedListenerRot,
                oEval);
          }

          (void)m_pBackend->SetSourcePan(hVoice, oEval.m_fStereoPan);
          fEffectivePitch *= oEval.m_fDopplerPitchScale;
        }
        else
        {
          (void)m_pBackend->SetSourcePan(hVoice, 0.0f);
        }
      }
      else
      {
        (void)m_pBackend->SetSourcePan(hVoice, 0.0f);
      }

      (void)m_pBackend->SetSourcePitch(hVoice, fEffectivePitch);
    }
  }

  for (const STrackedVoiceBinding& roBinding : m_vctTrackedBindings)
  {
    if (roBinding.m_hRuntimeSource.IsValid() && m_pBackend->IsSourceValid(roBinding.m_hRuntimeSource))
    {
      ++oStats.m_uActiveVoices;
    }
  }

  m_pBackend->Update(_fDeltaSeconds);
  m_oLastStats = oStats;
  return oStats;
}

bool CAudioEcsSystem::PlayEntity(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept
{
  if (!IsInitialized() || !m_pBackend->IsInitialized() || !_rRegistry.IsAlive(_hEntity))
  {
    return false;
  }

  scene::AudioSource* pSource = _rRegistry.TryGet<scene::AudioSource>(_hEntity);
  if (pSource == nullptr)
  {
    return false;
  }

  if (!pSource->m_hClip.IsValid() &&
      (pSource->m_uClipAssetId != kInvalidAssetId) &&
      m_oConfig.m_bAutoLoadClipsByAssetId &&
      (m_pAssetManager != nullptr))
  {
    pSource->m_hClip = m_pAssetManager->FindHandle<AudioClipAsset>(pSource->m_uClipAssetId);
  }

  AudioSourceHandle hVoice = pSource->m_hRuntimeSource;
  const auto oExisting = m_dctEntityRawToBindingIndex.find(_hEntity.Raw());
  if (oExisting != m_dctEntityRawToBindingIndex.end())
  {
    const AudioSourceHandle hTracked = m_vctTrackedBindings[oExisting->second].m_hRuntimeSource;
    if (hTracked.IsValid() && m_pBackend->IsSourceValid(hTracked))
    {
      hVoice = hTracked;
    }
  }

  if (!hVoice.IsValid() || !m_pBackend->IsSourceValid(hVoice))
  {
    // Voice pooling: if we reached the physical voice limit, recycle a stopped voice first.
    if (m_vctTrackedBindings.size() >= m_oConfig.m_uMaxPhysicalVoices)
    {
      bool bEvicted = false;
      for (size_t uIdx = 0u; uIdx < m_vctTrackedBindings.size(); ++uIdx)
      {
        const STrackedVoiceBinding oCandidate = m_vctTrackedBindings[uIdx];
        if (!oCandidate.m_hRuntimeSource.IsValid() || !m_pBackend->IsPlaying(oCandidate.m_hRuntimeSource))
        {
          if (oCandidate.m_hRuntimeSource.IsValid())
          {
            if (m_pSpatializer != nullptr)
            {
              m_pSpatializer->OnVoiceReleased(oCandidate.m_hRuntimeSource);
            }
            (void)m_pBackend->DestroySource(oCandidate.m_hRuntimeSource);
          }

          if (_rRegistry.IsAlive(oCandidate.m_hEntity))
          {
            if (scene::AudioSource* pOldSrc = _rRegistry.TryGet<scene::AudioSource>(oCandidate.m_hEntity))
            {
              pOldSrc->m_hRuntimeSource = AudioSourceHandle::Invalid();
            }
          }

          m_dctEntityRawToBindingIndex.erase(oCandidate.m_hEntity.Raw());
          const size_t uLast = m_vctTrackedBindings.size() - 1u;
          if (uIdx != uLast)
          {
            m_vctTrackedBindings[uIdx] = m_vctTrackedBindings[uLast];
            m_dctEntityRawToBindingIndex[m_vctTrackedBindings[uIdx].m_hEntity.Raw()] =
                static_cast<uint32_t>(uIdx);
          }
          m_vctTrackedBindings.pop_back();
          bEvicted = true;
          break;
        }
      }

      if (!bEvicted)
      {
        return false;
      }
    }

    const AudioSourceDesc oDesc = BuildSourceDesc(*pSource);
    hVoice = m_pBackend->CreateSource(oDesc);
    if (!hVoice.IsValid())
    {
      return false;
    }

    pSource->m_hRuntimeSource = hVoice;

    const auto oSlotIt = m_dctEntityRawToBindingIndex.find(_hEntity.Raw());
    if (oSlotIt != m_dctEntityRawToBindingIndex.end())
    {
      STrackedVoiceBinding& rBinding = m_vctTrackedBindings[oSlotIt->second];
      rBinding.m_hRuntimeSource = hVoice;
      rBinding.m_bPersistentAcrossScenes = pSource->m_bPersistentAcrossScenes;
    }
    else
    {
      STrackedVoiceBinding oBinding{};
      oBinding.m_hEntity = _hEntity;
      oBinding.m_hRuntimeSource = hVoice;
      oBinding.m_bPersistentAcrossScenes = pSource->m_bPersistentAcrossScenes;
      oBinding.m_bAwakeTriggered = false;
      const uint32_t uIndex = static_cast<uint32_t>(m_vctTrackedBindings.size());
      m_vctTrackedBindings.push_back(oBinding);
      m_dctEntityRawToBindingIndex[_hEntity.Raw()] = uIndex;
    }
  }

  if (const scene::Transform* pTransform = _rRegistry.TryGet<scene::Transform>(_hEntity))
  {
    core::math::Vec3 v3Pos = core::math::Vec3::Zero();
    core::math::Quat qRot = core::math::Quat::Identity();
    ExtractWorldPose(*pTransform, v3Pos, qRot);
    (void)m_pBackend->SetSourceTransform(hVoice, v3Pos, qRot);
  }

  return m_pBackend->Play(hVoice);
}

bool CAudioEcsSystem::StopEntity(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept
{
  if (!IsInitialized() || !m_pBackend->IsInitialized() || !_rRegistry.IsAlive(_hEntity))
  {
    return false;
  }

  scene::AudioSource* pSource = _rRegistry.TryGet<scene::AudioSource>(_hEntity);
  if ((pSource == nullptr) || !pSource->m_hRuntimeSource.IsValid())
  {
    return false;
  }

  return m_pBackend->Stop(pSource->m_hRuntimeSource);
}

bool CAudioEcsSystem::ReleaseEntityVoice(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  bool bReleased = false;
  const auto oFound = m_dctEntityRawToBindingIndex.find(_hEntity.Raw());
  if (oFound != m_dctEntityRawToBindingIndex.end())
  {
    const size_t uSlot = static_cast<size_t>(oFound->second);
    const STrackedVoiceBinding oBinding = m_vctTrackedBindings[uSlot];

    if (oBinding.m_hRuntimeSource.IsValid())
    {
      if (m_pSpatializer != nullptr)
      {
        m_pSpatializer->OnVoiceReleased(oBinding.m_hRuntimeSource);
      }
      if ((m_pBackend != nullptr) && m_pBackend->IsInitialized())
      {
        (void)m_pBackend->Stop(oBinding.m_hRuntimeSource);
        (void)m_pBackend->DestroySource(oBinding.m_hRuntimeSource);
      }
      bReleased = true;
    }

    m_dctEntityRawToBindingIndex.erase(oFound);
    const size_t uLast = m_vctTrackedBindings.size() - 1u;
    if (uSlot != uLast)
    {
      m_vctTrackedBindings[uSlot] = m_vctTrackedBindings[uLast];
      m_dctEntityRawToBindingIndex[m_vctTrackedBindings[uSlot].m_hEntity.Raw()] =
          static_cast<uint32_t>(uSlot);
    }
    m_vctTrackedBindings.pop_back();
  }

  if (_rRegistry.IsAlive(_hEntity))
  {
    if (scene::AudioSource* pSource = _rRegistry.TryGet<scene::AudioSource>(_hEntity))
    {
      if (pSource->m_hRuntimeSource.IsValid() && !bReleased &&
          (m_pBackend != nullptr) && m_pBackend->IsInitialized())
      {
        if (m_pSpatializer != nullptr)
        {
          m_pSpatializer->OnVoiceReleased(pSource->m_hRuntimeSource);
        }
        (void)m_pBackend->Stop(pSource->m_hRuntimeSource);
        (void)m_pBackend->DestroySource(pSource->m_hRuntimeSource);
        bReleased = true;
      }
      pSource->m_hRuntimeSource = AudioSourceHandle::Invalid();
    }
  }

  return bReleased;
}

bool CAudioEcsSystem::IsEntityPlaying(const ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) const noexcept
{
  if (!IsInitialized() || !m_pBackend->IsInitialized() || !_rRegistry.IsAlive(_hEntity))
  {
    return false;
  }

  const scene::AudioSource* pSource = _rRegistry.TryGet<scene::AudioSource>(_hEntity);
  if ((pSource == nullptr) || !pSource->m_hRuntimeSource.IsValid())
  {
    return false;
  }

  return m_pBackend->IsPlaying(pSource->m_hRuntimeSource);
}

SSpatialVoiceEvaluation CAudioEcsSystem::EvaluateEntitySpatialState(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity) const noexcept
{
  SSpatialVoiceEvaluation oEval{};
  if (!_rRegistry.IsAlive(_hEntity))
  {
    return oEval;
  }

  const scene::AudioSource* pSource = _rRegistry.TryGet<scene::AudioSource>(_hEntity);
  if (pSource == nullptr)
  {
    return oEval;
  }

  core::math::Vec3 v3SrcPos = core::math::Vec3::Zero();
  if (const scene::Transform* pTransform = _rRegistry.TryGet<scene::Transform>(_hEntity))
  {
    core::math::Quat qUnused = core::math::Quat::Identity();
    ExtractWorldPose(*pTransform, v3SrcPos, qUnused);
  }

  if (!pSource->m_bSpatialized)
  {
    oEval.m_fDistance = (v3SrcPos - m_v3CachedListenerPos).Length();
    oEval.m_fAttenuationGain = 1.0f;
    oEval.m_fStereoPan = 0.0f;
    return oEval;
  }

  oEval = EvaluateSpatialVoice3D(
      v3SrcPos,
      m_v3CachedListenerPos,
      m_qCachedListenerRot,
      pSource->m_fMinDistance,
      pSource->m_fMaxDistance,
      ToAttenuationModel(pSource->m_uAttenuationModel));

  if (pSource->m_bEnableHrtf && (m_pSpatializer != nullptr))
  {
    m_pSpatializer->EvaluateBinauralVoice(
        pSource->m_hRuntimeSource,
        v3SrcPos,
        m_v3CachedListenerPos,
        m_qCachedListenerRot,
        oEval);
  }

  return oEval;
}

uint32_t CAudioEcsSystem::StopAllLevelVoices(
    ecs::CRegistry& _rRegistry,
    bool _bIncludePersistent) noexcept
{
  if (!IsInitialized())
  {
    return 0u;
  }

  uint32_t uStoppedCount = 0u;
  for (size_t uIdx = m_vctTrackedBindings.size(); uIdx > 0u; --uIdx)
  {
    const size_t uSlot = uIdx - 1u;
    const STrackedVoiceBinding oBinding = m_vctTrackedBindings[uSlot];

    scene::AudioSource* pSource = nullptr;
    bool bPersistent = oBinding.m_bPersistentAcrossScenes;
    if (_rRegistry.IsAlive(oBinding.m_hEntity))
    {
      pSource = _rRegistry.TryGet<scene::AudioSource>(oBinding.m_hEntity);
      if (pSource != nullptr)
      {
        bPersistent = pSource->m_bPersistentAcrossScenes;
      }
    }

    if (!_bIncludePersistent && bPersistent)
    {
      continue;
    }

    if (oBinding.m_hRuntimeSource.IsValid())
    {
      if (m_pSpatializer != nullptr)
      {
        m_pSpatializer->OnVoiceReleased(oBinding.m_hRuntimeSource);
      }
      if ((m_pBackend != nullptr) && m_pBackend->IsInitialized())
      {
        (void)m_pBackend->Stop(oBinding.m_hRuntimeSource);
        (void)m_pBackend->DestroySource(oBinding.m_hRuntimeSource);
      }
      ++uStoppedCount;
    }

    if (pSource != nullptr)
    {
      pSource->m_hRuntimeSource = AudioSourceHandle::Invalid();
    }

    m_dctEntityRawToBindingIndex.erase(oBinding.m_hEntity.Raw());
    const size_t uLast = m_vctTrackedBindings.size() - 1u;
    if (uSlot != uLast)
    {
      m_vctTrackedBindings[uSlot] = m_vctTrackedBindings[uLast];
      m_dctEntityRawToBindingIndex[m_vctTrackedBindings[uSlot].m_hEntity.Raw()] =
          static_cast<uint32_t>(uSlot);
    }
    m_vctTrackedBindings.pop_back();
  }

  return uStoppedCount;
}

uint32_t CAudioEcsSystem::ReleaseAllTrackedVoices() noexcept
{
  uint32_t uReleasedCount = 0u;
  for (const STrackedVoiceBinding& roBinding : m_vctTrackedBindings)
  {
    if (roBinding.m_hRuntimeSource.IsValid())
    {
      if (m_pSpatializer != nullptr)
      {
        m_pSpatializer->OnVoiceReleased(roBinding.m_hRuntimeSource);
      }
      if ((m_pBackend != nullptr) && m_pBackend->IsInitialized())
      {
        (void)m_pBackend->Stop(roBinding.m_hRuntimeSource);
        (void)m_pBackend->DestroySource(roBinding.m_hRuntimeSource);
      }
      ++uReleasedCount;
    }
  }

  m_vctTrackedBindings.clear();
  m_dctEntityRawToBindingIndex.clear();
  return uReleasedCount;
}

} // namespace audio
