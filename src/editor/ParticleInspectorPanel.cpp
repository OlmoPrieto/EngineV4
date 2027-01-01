#include "editor/ParticleInspectorPanel.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace editor
{

namespace
{

[[nodiscard]] const char* PlaybackStateLabel(psy::EPlaybackState _eState) noexcept
{
  switch (_eState)
  {
    case psy::EPlaybackState::Playing:  return "Playing";
    case psy::EPlaybackState::Paused:   return "Paused";
    case psy::EPlaybackState::Stopping: return "Stopping";
    case psy::EPlaybackState::Stopped:  return "Stopped";
  }
  return "Unknown";
}

void CopyParamName(char* _pDst, uint32_t _uCapacity, std::string_view _svSrc) noexcept
{
  if ((_pDst == nullptr) || (_uCapacity == 0u))
  {
    return;
  }
  const size_t uLen = std::min(_svSrc.size(), static_cast<size_t>(_uCapacity - 1u));
  if (uLen > 0u)
  {
    std::memcpy(_pDst, _svSrc.data(), uLen);
  }
  _pDst[uLen] = '\0';
}

} // namespace

psy::SParticleTickStats CParticleInspectorPanel::ScrubEntity(
    ecs::CRegistry& _rRegistry,
    psy::CParticleSystemEcsSystem& _rPsySystem,
    ecs::Entity _hEntity,
    float _fTargetTimeSeconds,
    const psy::IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem) noexcept
{
  const float fMaxTime = std::max(0.0f, m_oConfig.m_fMaxScrubTimeSeconds);
  const float fSafeTime =
      (!std::isfinite(_fTargetTimeSeconds)) ? 0.0f : std::clamp(_fTargetTimeSeconds, 0.0f, fMaxTime);
  m_fScrubTimeSeconds = fSafeTime;

  return _rPsySystem.ScrubToTime(
      _rRegistry,
      _hEntity,
      fSafeTime,
      m_oConfig.m_fScrubStepDeltaTime,
      m_oConfig.m_uMaxScrubWarmupSteps,
      _pDataProvider,
      _pJobSystem);
}

void CParticleInspectorPanel::RegisterBlackboardParam(
    std::string_view _svName,
    psy::EBlackboardValueType _eType)
{
  if (_svName.empty())
  {
    return;
  }
  const psy::ParamId uId = psy::HashParamName(_svName);
  if (uId == psy::kInvalidParamId)
  {
    return;
  }

  for (SBlackboardParamDescriptor& rExisting : m_vctBlackboardParams)
  {
    if (rExisting.m_uParamId == uId)
    {
      rExisting.m_eType = _eType;
      return;
    }
  }

  SBlackboardParamDescriptor oDesc{};
  CopyParamName(oDesc.m_acName, SBlackboardParamDescriptor::kMaxNameLength, _svName);
  oDesc.m_uParamId = uId;
  oDesc.m_eType = _eType;
  m_vctBlackboardParams.push_back(oDesc);
}

void CParticleInspectorPanel::DiscoverBlackboardParams(const psy::CParticleSystemAsset& _roAsset)
{
  const uint32_t uSetCount = _roAsset.GetSetCount();
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const psy::SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }

    for (const psy::SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if (roMod.m_sType != "BlackboardParam")
      {
        continue;
      }

      std::string_view svName{};
      psy::EBlackboardValueType eType = psy::EBlackboardValueType::Float;
      for (const psy::SPsyModuleParam& roParam : roMod.m_vctParams)
      {
        if (roParam.m_bIsString && (roParam.m_sName == "paramName"))
        {
          svName = roParam.m_sStringValue;
        }
        else if (!roParam.m_bIsString && (roParam.m_sName == "fallback"))
        {
          if (roParam.m_uComponentCount == 2u) { eType = psy::EBlackboardValueType::Vec2; }
          else if (roParam.m_uComponentCount == 3u) { eType = psy::EBlackboardValueType::Vec3; }
          else if (roParam.m_uComponentCount == 4u) { eType = psy::EBlackboardValueType::Vec4; }
        }
      }

      if (!svName.empty())
      {
        RegisterBlackboardParam(svName, eType);
      }
    }
  }
}

bool CParticleInspectorPanel::SetBlackboardFloat(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    std::string_view _svName,
    float _fValue)
{
  psy::ParticleSystemComponent* pComp = _rRegistry.TryGet<psy::ParticleSystemComponent>(_hEntity);
  if ((pComp == nullptr) || _svName.empty())
  {
    return false;
  }
  RegisterBlackboardParam(_svName, psy::EBlackboardValueType::Float);
  return pComp->m_oBlackboardOverrides.SetFloat(psy::HashParamName(_svName), _fValue);
}

bool CParticleInspectorPanel::SetBlackboardVec3(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    std::string_view _svName,
    const core::math::Vec3& _rv3Value)
{
  psy::ParticleSystemComponent* pComp = _rRegistry.TryGet<psy::ParticleSystemComponent>(_hEntity);
  if ((pComp == nullptr) || _svName.empty())
  {
    return false;
  }
  RegisterBlackboardParam(_svName, psy::EBlackboardValueType::Vec3);
  return pComp->m_oBlackboardOverrides.SetVec3(psy::HashParamName(_svName), _rv3Value);
}

bool CParticleInspectorPanel::SetBlackboardVec4(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    std::string_view _svName,
    const core::math::Vec4& _rv4Value)
{
  psy::ParticleSystemComponent* pComp = _rRegistry.TryGet<psy::ParticleSystemComponent>(_hEntity);
  if ((pComp == nullptr) || _svName.empty())
  {
    return false;
  }
  RegisterBlackboardParam(_svName, psy::EBlackboardValueType::Vec4);
  return pComp->m_oBlackboardOverrides.SetVec4(psy::HashParamName(_svName), _rv4Value);
}

void CParticleInspectorPanel::AddDemoPreset(SParticleDemoPreset _oPreset)
{
  m_vctDemoPresets.push_back(std::move(_oPreset));
}

bool CParticleInspectorPanel::SwitchToDemoPreset(
    ecs::CRegistry& _rRegistry,
    psy::CParticleSystemEcsSystem& _rPsySystem,
    ecs::Entity _hEntity,
    uint32_t _uPresetIndex) noexcept
{
  if (_uPresetIndex >= m_vctDemoPresets.size())
  {
    return false;
  }

  const SParticleDemoPreset& roPreset = m_vctDemoPresets[_uPresetIndex];
  bool bOk = false;
  if (roPreset.m_pDirectAsset != nullptr)
  {
    bOk = _rPsySystem.SetDirectAsset(_rRegistry, _hEntity, roPreset.m_pDirectAsset, true);
  }
  else if (roPreset.m_hAsset.IsValid())
  {
    bOk = _rPsySystem.SetAsset(_rRegistry, _hEntity, roPreset.m_hAsset, true);
  }

  if (bOk)
  {
    m_iActiveDemoPreset = static_cast<int32_t>(_uPresetIndex);
    m_fScrubTimeSeconds = 0.0f;
    m_pLastDiscoveredAsset = nullptr;
  }
  return bOk;
}

void CParticleInspectorPanel::Draw(
    ecs::CRegistry& _rRegistry,
    CEditorState& _rEditorState,
    psy::CParticleSystemEcsSystem& _rPsySystem,
    psy::CPsyHotReloader* _pHotReloader,
    const psy::IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem,
    const char* _szWindowTitle)
{
  const char* szTitle = (_szWindowTitle != nullptr && _szWindowTitle[0] != '\0')
                            ? _szWindowTitle
                            : "Particle Inspector";
  if (!ImGui::Begin(szTitle))
  {
    ImGui::End();
    return;
  }

  if (!_rEditorState.ValidateSelection(_rRegistry))
  {
    ImGui::TextDisabled("No entity selected.");
    ImGui::End();
    return;
  }

  const ecs::Entity hEntity = _rEditorState.GetSelectedEntity();
  psy::ParticleSystemComponent* pComp = _rRegistry.TryGet<psy::ParticleSystemComponent>(hEntity);
  if (pComp == nullptr)
  {
    ImGui::TextDisabled("Selected entity has no ParticleSystemComponent.");
    if (ImGui::Button("Add ParticleSystemComponent"))
    {
      _rRegistry.Emplace<psy::ParticleSystemComponent>(hEntity);
    }
    ImGui::End();
    return;
  }

  const psy::CParticleSystemAsset* pAsset = _rPsySystem.ResolveAsset(*pComp);
  const psy::CParticleSystemInstance* pInstance = _rPsySystem.TryGetInstance(_rRegistry, hEntity);

  if ((pAsset != nullptr) && (pAsset != m_pLastDiscoveredAsset))
  {
    DiscoverBlackboardParams(*pAsset);
    m_pLastDiscoveredAsset = pAsset;
  }

  if (!m_vctDemoPresets.empty())
  {
    DrawDemoPresetSection(_rRegistry, hEntity, _rPsySystem);
    ImGui::Separator();
  }

  DrawTransportSection(_rRegistry, hEntity, _rPsySystem, *pComp, pInstance, _pDataProvider, _pJobSystem);
  ImGui::Separator();
  DrawBlackboardSection(*pComp, pAsset);
  ImGui::Separator();
  DrawHotReloadAndDebugSection(_rRegistry, hEntity, _rPsySystem, *pComp, pAsset, _pHotReloader);

  ImGui::End();
}

void CParticleInspectorPanel::DrawTransportSection(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    psy::CParticleSystemEcsSystem& _rPsySystem,
    psy::ParticleSystemComponent& _rComp,
    const psy::CParticleSystemInstance* _pInstance,
    const psy::IDataProvider* _pDataProvider,
    core::jobs::CJobSystem* _pJobSystem)
{
  const psy::EPlaybackState eState =
      (_pInstance != nullptr) ? _pInstance->GetState() : psy::EPlaybackState::Stopped;
  const float fAge = (_pInstance != nullptr) ? _pInstance->GetSystemAge() : 0.0f;
  const uint32_t uAlive = (_pInstance != nullptr) ? _pInstance->GetTotalAliveParticles() : 0u;
  const uint32_t uOccupied = (_pInstance != nullptr) ? _pInstance->GetTotalOccupiedParticles() : 0u;

  ImGui::Text("State: %s | Age: %.2fs | Alive: %u (Occ: %u)",
              PlaybackStateLabel(eState),
              fAge,
              uAlive,
              uOccupied);

  if (ImGui::Button("Play"))
  {
    (void)_rPsySystem.Play(_rRegistry, _hEntity);
  }
  ImGui::SameLine();
  if (ImGui::Button("Pause"))
  {
    (void)_rPsySystem.Pause(_rRegistry, _hEntity);
  }
  ImGui::SameLine();
  if (ImGui::Button("Stop"))
  {
    (void)_rPsySystem.Stop(_rRegistry, _hEntity, false);
  }
  ImGui::SameLine();
  if (ImGui::Button("Restart"))
  {
    (void)_rPsySystem.Restart(_rRegistry, _hEntity, true);
    m_fScrubTimeSeconds = 0.0f;
  }

  // Manual Burst trigger
  const int32_t iMaxSet =
      (_pInstance != nullptr && _pInstance->GetSetCount() > 0u)
          ? static_cast<int32_t>(_pInstance->GetSetCount() - 1u)
          : 0;
  m_iBurstSetIndex = std::clamp(m_iBurstSetIndex, 0, iMaxSet);
  m_iBurstCount = std::max(1, m_iBurstCount);

  ImGui::SetNextItemWidth(72.0f);
  ImGui::InputInt("Set##BurstSet", &m_iBurstSetIndex);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(80.0f);
  ImGui::InputInt("Count##BurstCount", &m_iBurstCount);
  ImGui::SameLine();
  if (ImGui::Button("Burst"))
  {
    (void)_rPsySystem.TriggerBurst(
        _rRegistry,
        _hEntity,
        static_cast<uint32_t>(std::max(0, m_iBurstSetIndex)),
        static_cast<uint32_t>(std::max(1, m_iBurstCount)));
  }

  // Playback parameters
  ImGui::DragFloat("Time Scale", &_rComp.m_fTimeScale, 0.02f, 0.0f, 10.0f, "%.2f");
  ImGui::Checkbox("Auto Destroy", &_rComp.m_bAutoDestroy);
  ImGui::SameLine();
  ImGui::Checkbox("Custom Seed", &_rComp.m_bUseCustomSeed);

  if (_rComp.m_bUseCustomSeed)
  {
    uint64_t uSeedEdit = _rComp.m_uSeed;
    if (ImGui::InputScalar("Seed", ImGuiDataType_U64, &uSeedEdit))
    {
      _rComp.m_uSeed = uSeedEdit;
    }
  }

  // Deterministic Scrubbing slider (Reset + Warmup bounded by m_uMaxScrubWarmupSteps)
  float fSliderMax = m_oConfig.m_fMaxScrubTimeSeconds;
  if ((_pInstance != nullptr) && (_pInstance->GetAsset() != nullptr))
  {
    const float fDuration = _pInstance->GetAsset()->GetConfig().m_fDuration;
    if (fDuration > 0.0f)
    {
      fSliderMax = std::min(fSliderMax, fDuration);
    }
  }
  fSliderMax = std::max(0.1f, fSliderMax);

  float fScrubEdit = (_pInstance != nullptr && _pInstance->IsPlaying()) ? fAge : m_fScrubTimeSeconds;
  if (ImGui::SliderFloat("Scrub (s)", &fScrubEdit, 0.0f, fSliderMax, "%.3f s"))
  {
    (void)ScrubEntity(_rRegistry, _rPsySystem, _hEntity, fScrubEdit, _pDataProvider, _pJobSystem);
  }
  ImGui::TextDisabled("Scrub cap: %.1fs / %u steps", fSliderMax, m_oConfig.m_uMaxScrubWarmupSteps);
}

void CParticleInspectorPanel::DrawBlackboardSection(
    psy::ParticleSystemComponent& _rComp,
    const psy::CParticleSystemAsset* _pAsset)
{
  (void)_pAsset;
  if (!ImGui::CollapsingHeader("VFX Blackboard Overrides", ImGuiTreeNodeFlags_DefaultOpen))
  {
    return;
  }

  psy::CVfxBlackboard& rBb = _rComp.m_oBlackboardOverrides;
  ImGui::TextDisabled("Active overrides: %u / %u", rBb.Size(), rBb.Capacity());

  for (size_t uIdx = 0u; uIdx < m_vctBlackboardParams.size(); ++uIdx)
  {
    const SBlackboardParamDescriptor& roParam = m_vctBlackboardParams[uIdx];
    ImGui::PushID(static_cast<int>(uIdx));

    switch (roParam.m_eType)
    {
      case psy::EBlackboardValueType::Float:
      {
        float fVal = rBb.GetFloat(roParam.m_uParamId, 0.0f);
        if (ImGui::DragFloat(roParam.m_acName, &fVal, 0.05f))
        {
          (void)rBb.SetFloat(roParam.m_uParamId, fVal);
        }
        break;
      }
      case psy::EBlackboardValueType::Vec2:
      {
        core::math::Vec2 v2Val = rBb.GetVec2(roParam.m_uParamId, core::math::Vec2::Zero());
        float afV[2] = {v2Val.m_fX, v2Val.m_fY};
        if (ImGui::DragFloat2(roParam.m_acName, afV, 0.05f))
        {
          (void)rBb.SetVec2(roParam.m_uParamId, core::math::Vec2(afV[0], afV[1]));
        }
        break;
      }
      case psy::EBlackboardValueType::Vec3:
      {
        core::math::Vec3 v3Val = rBb.GetVec3(roParam.m_uParamId, core::math::Vec3::Zero());
        float afV[3] = {v3Val.m_fX, v3Val.m_fY, v3Val.m_fZ};
        if (ImGui::DragFloat3(roParam.m_acName, afV, 0.05f))
        {
          (void)rBb.SetVec3(roParam.m_uParamId, core::math::Vec3(afV[0], afV[1], afV[2]));
        }
        break;
      }
      case psy::EBlackboardValueType::Vec4:
      {
        core::math::Vec4 v4Val = rBb.GetVec4(roParam.m_uParamId, core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f));
        float afV[4] = {v4Val.m_fX, v4Val.m_fY, v4Val.m_fZ, v4Val.m_fW};
        if (ImGui::DragFloat4(roParam.m_acName, afV, 0.05f))
        {
          (void)rBb.SetVec4(roParam.m_uParamId, core::math::Vec4(afV[0], afV[1], afV[2], afV[3]));
        }
        break;
      }
      case psy::EBlackboardValueType::UInt32:
      {
        uint32_t uVal = rBb.GetUInt(roParam.m_uParamId, 0u);
        if (ImGui::InputScalar(roParam.m_acName, ImGuiDataType_U32, &uVal))
        {
          (void)rBb.SetUInt(roParam.m_uParamId, uVal);
        }
        break;
      }
    }

    ImGui::PopID();
  }

  // Add new named override
  ImGui::SetNextItemWidth(140.0f);
  ImGui::InputText("##NewBbName", m_acNewParamName, sizeof(m_acNewParamName));
  ImGui::SameLine();
  const char* apTypes[] = {"Float", "Vec2", "Vec3", "Vec4", "UInt32"};
  ImGui::SetNextItemWidth(76.0f);
  ImGui::Combo("##NewBbType", &m_iNewParamType, apTypes, 5);
  ImGui::SameLine();
  if (ImGui::Button("Add##BbAdd") && (m_acNewParamName[0] != '\0'))
  {
    const auto eType = static_cast<psy::EBlackboardValueType>(std::clamp(m_iNewParamType, 0, 4));
    RegisterBlackboardParam(m_acNewParamName, eType);
    m_acNewParamName[0] = '\0';
  }
}

void CParticleInspectorPanel::DrawHotReloadAndDebugSection(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    psy::CParticleSystemEcsSystem& _rPsySystem,
    psy::ParticleSystemComponent& _rComp,
    const psy::CParticleSystemAsset* _pAsset,
    psy::CPsyHotReloader* _pHotReloader)
{
  if (ImGui::CollapsingHeader("Hot-Reload & Debug Draw", ImGuiTreeNodeFlags_DefaultOpen))
  {
    ImGui::Checkbox("Debug Draw AABB Bounds", &_rComp.m_bDebugDrawBounds);
    ImGui::Checkbox("Debug Draw Emitter Shapes", &_rComp.m_bDebugDrawEmitters);

    const uint32_t uVersion = (_pAsset != nullptr) ? _pAsset->GetContentVersion() : 0u;
    ImGui::Text("Asset Version: v%u", uVersion);

    if (_pHotReloader != nullptr)
    {
      const psy::SPsyHotReloadStats oStats = _pHotReloader->GetStats();
      ImGui::Text("Hot-Reload: %u watched | %u ok | %u rolled back",
                  oStats.m_uWatchedCount,
                  oStats.m_uReloadsSucceeded,
                  oStats.m_uReloadsRolledBack);

      if (ImGui::Button("Reload .psy Now"))
      {
        (void)_rPsySystem.TriggerHotReload(_rRegistry, _hEntity);
      }
    }
    else
    {
      ImGui::TextDisabled("Hot-Reloader not attached.");
    }
  }
}

void CParticleInspectorPanel::DrawDemoPresetSection(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    psy::CParticleSystemEcsSystem& _rPsySystem)
{
  if (!ImGui::CollapsingHeader("VFX Validation Presets", ImGuiTreeNodeFlags_DefaultOpen))
  {
    return;
  }

  for (uint32_t uIdx = 0u; uIdx < m_vctDemoPresets.size(); ++uIdx)
  {
    if (uIdx > 0u)
    {
      ImGui::SameLine();
    }
    const bool bSelected = (static_cast<int32_t>(uIdx) == m_iActiveDemoPreset);
    if (bSelected)
    {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.24f, 0.52f, 0.85f, 1.0f));
    }
    if (ImGui::Button(m_vctDemoPresets[uIdx].m_sLabel.c_str()))
    {
      (void)SwitchToDemoPreset(_rRegistry, _rPsySystem, _hEntity, uIdx);
    }
    if (bSelected)
    {
      ImGui::PopStyleColor();
    }
  }
}

} // namespace editor
