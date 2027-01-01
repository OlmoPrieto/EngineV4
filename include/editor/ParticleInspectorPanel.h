#pragma once

#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "psy/ParticleSystemComponent.h"
#include "psy/PsyHotReloader.h"
#include "psy/VfxBlackboard.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace core::jobs
{
class CJobSystem;
} // namespace core::jobs

namespace editor
{

// Configuration for CParticleInspectorPanel scrubbing limits and burst defaults (F6-04b).
struct SParticleInspectorConfig
{
  float m_fMaxScrubTimeSeconds = psy::kDefaultMaxScrubTimeSeconds;
  float m_fScrubStepDeltaTime = psy::kDefaultWarmupStepDeltaTime;
  uint32_t m_uMaxScrubWarmupSteps = psy::kDefaultMaxScrubWarmupSteps;
  uint32_t m_uDefaultBurstCount = 16u;
};

// Named blackboard parameter entry shown in the live Blackboard editor section.
struct SBlackboardParamDescriptor
{
  static constexpr uint32_t kMaxNameLength = 64u;

  char m_acName[kMaxNameLength]{};
  psy::ParamId m_uParamId = psy::kInvalidParamId;
  psy::EBlackboardValueType m_eType = psy::EBlackboardValueType::Float;
};

// Registered quick-switch demo effect entry for testing validation ".psy" effects in the editor.
struct SParticleDemoPreset
{
  std::string m_sLabel;
  std::string m_sAssetPath;
  psy::ParticleSystemAssetHandle m_hAsset = psy::ParticleSystemAssetHandle::Invalid();
  const psy::CParticleSystemAsset* m_pDirectAsset = nullptr;
};

// Dear ImGui panel & headless controller for inspecting, previewing, and scrubbing
// psy::ParticleSystemComponent entities (F6-04b, PLAN_PSY.md §6.2).
class CParticleInspectorPanel
{
public:
  CParticleInspectorPanel() = default;
  ~CParticleInspectorPanel() = default;

  void SetConfig(const SParticleInspectorConfig& _roConfig) noexcept
  {
    m_oConfig = _roConfig;
  }

  [[nodiscard]] const SParticleInspectorConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  // Headless-testable deterministic scrubbing: clamps _fTargetTimeSeconds to [0, m_fMaxScrubTimeSeconds]
  // and runs Reset + Warmup bounded by m_uMaxScrubWarmupSteps.
  psy::SParticleTickStats ScrubEntity(
      ecs::CRegistry& _rRegistry,
      psy::CParticleSystemEcsSystem& _rPsySystem,
      ecs::Entity _hEntity,
      float _fTargetTimeSeconds,
      const psy::IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;

  // Registers a named parameter so it appears in the live Blackboard editor (deduplicated by ParamId).
  void RegisterBlackboardParam(std::string_view _svName, psy::EBlackboardValueType _eType);

  // Scans _roAsset's declarative modules (e.g. BlackboardParam) and registers discovered parameter names.
  void DiscoverBlackboardParams(const psy::CParticleSystemAsset& _roAsset);

  void ClearBlackboardParams() noexcept
  {
    m_vctBlackboardParams.clear();
  }

  [[nodiscard]] const std::vector<SBlackboardParamDescriptor>& GetBlackboardParams() const noexcept
  {
    return m_vctBlackboardParams;
  }

  // Headless-testable Blackboard override helpers.
  bool SetBlackboardFloat(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      std::string_view _svName,
      float _fValue);
  bool SetBlackboardVec3(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      std::string_view _svName,
      const core::math::Vec3& _rv3Value);
  bool SetBlackboardVec4(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      std::string_view _svName,
      const core::math::Vec4& _rv4Value);

  // Demo effect quick-switcher helpers (for alternating the 3 validation .psy effects).
  void AddDemoPreset(SParticleDemoPreset _oPreset);
  void ClearDemoPresets() noexcept
  {
    m_vctDemoPresets.clear();
    m_iActiveDemoPreset = -1;
  }
  [[nodiscard]] const std::vector<SParticleDemoPreset>& GetDemoPresets() const noexcept
  {
    return m_vctDemoPresets;
  }
  [[nodiscard]] int32_t GetActiveDemoPresetIndex() const noexcept
  {
    return m_iActiveDemoPreset;
  }
  bool SwitchToDemoPreset(
      ecs::CRegistry& _rRegistry,
      psy::CParticleSystemEcsSystem& _rPsySystem,
      ecs::Entity _hEntity,
      uint32_t _uPresetIndex) noexcept;

  [[nodiscard]] float GetLastScrubTime() const noexcept
  {
    return m_fScrubTimeSeconds;
  }

  // Draws the Particle Inspector ImGui window (must be called inside an active ImGui frame).
  void Draw(
      ecs::CRegistry& _rRegistry,
      CEditorState& _rEditorState,
      psy::CParticleSystemEcsSystem& _rPsySystem,
      psy::CPsyHotReloader* _pHotReloader = nullptr,
      const psy::IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      const char* _szWindowTitle = "Particle Inspector");

private:
  void DrawTransportSection(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      psy::CParticleSystemEcsSystem& _rPsySystem,
      psy::ParticleSystemComponent& _rComp,
      const psy::CParticleSystemInstance* _pInstance,
      const psy::IDataProvider* _pDataProvider,
      core::jobs::CJobSystem* _pJobSystem);

  void DrawBlackboardSection(
      psy::ParticleSystemComponent& _rComp,
      const psy::CParticleSystemAsset* _pAsset);

  void DrawHotReloadAndDebugSection(
      const ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      psy::CParticleSystemEcsSystem& _rPsySystem,
      psy::ParticleSystemComponent& _rComp,
      const psy::CParticleSystemAsset* _pAsset,
      psy::CPsyHotReloader* _pHotReloader);

  void DrawDemoPresetSection(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      psy::CParticleSystemEcsSystem& _rPsySystem);

  SParticleInspectorConfig m_oConfig{};
  std::vector<SBlackboardParamDescriptor> m_vctBlackboardParams{};
  std::vector<SParticleDemoPreset> m_vctDemoPresets{};
  const psy::CParticleSystemAsset* m_pLastDiscoveredAsset = nullptr;
  float m_fScrubTimeSeconds = 0.0f;
  int32_t m_iBurstSetIndex = 0;
  int32_t m_iBurstCount = 16;
  int32_t m_iNewParamType = 0;
  int32_t m_iActiveDemoPreset = -1;
  char m_acNewParamName[SBlackboardParamDescriptor::kMaxNameLength]{};
};

} // namespace editor
