#pragma once

#include "assets/AssetManager.h"
#include "core/jobs/JobSystem.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/MetricsPanel.h"
#include "editor/ParticleInspectorPanel.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemComponent.h"
#include "psy/PsyHotReloader.h"
#include "psy/PsyRenderPass.h"
#include "render/CubeOrbitDemo.h"
#include "render/DebugDraw.h"
#include "render/DebugLinePass.h"
#include "render/LightSyncSystem.h"
#include "render/MaterialBindlessSystem.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "scene/Transform.h"

#include <cstdint>
#include <string>
#include <vector>

namespace render
{
  class CImGuiPass;

  // F6 PSY Particle System interactive visual demo (--demo-psy).
  // Loads the 3 validation .psy effects (fire_torch.psy, explosion_impact.psy, spell_trail.psy)
  // with expression compilation and hot-reloading, renders them alongside PBR reference geometry
  // (floor + pillars/boxes to showcase Soft Particles and depth occlusion) through CRenderGraph,
  // and exposes live inspection, scrubbing, blackboard editing, debug draw, and telemetry via
  // CParticleInspectorPanel and CMetricsPanel.
  class CPsyParticleDemo
  {
  public:
    struct SEffectEntry
    {
      ecs::Entity m_hEntity = ecs::Entity::Invalid();
      psy::ParticleSystemAssetHandle m_hAsset = psy::ParticleSystemAssetHandle::Invalid();
      core::math::Vec3 m_v3FocusPos = core::math::Vec3::Zero();
      std::string m_sName;
      std::string m_sAssetPath;
    };

    struct SReferenceProp
    {
      core::math::Mat4 m_m4WorldMatrix = core::math::Mat4::Identity();
      bool m_bUseAccentMaterial = false;
    };

    bool Initialize(IRenderDevice &oDevice,
                    Backend eBackend,
                    const char *pAssetsRoot = "assets",
                    std::string *pOutError = nullptr);

    void Shutdown(IRenderDevice &oDevice);

    // Updates camera, hot-reloader, ECS particle simulation, PBR reference scene, PSY render pass,
    // optional debug draw, and ImGui inspector/metrics panels for one frame.
    bool RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass = nullptr);

    void SelectEffect(std::uint32_t uEffectIndex, bool bFocusCamera = true) noexcept;
    void FocusOverviewCamera() noexcept;
    void SetDebugDrawEnabled(bool bEnabled) noexcept;

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    [[nodiscard]] bool IsDebugDrawEnabled() const noexcept
    {
      return m_bDebugDrawEnabled;
    }

    [[nodiscard]] std::uint32_t GetSelectedEffectIndex() const noexcept
    {
      return m_uSelectedEffectIndex;
    }

    [[nodiscard]] COrbitCamera &GetCamera() noexcept
    {
      return m_oCamera;
    }

    [[nodiscard]] const COrbitCamera &GetCamera() const noexcept
    {
      return m_oCamera;
    }

    [[nodiscard]] psy::CParticleSystemEcsSystem &GetPsySystem() noexcept
    {
      return m_oPsySystem;
    }

    [[nodiscard]] const psy::CParticleSystemEcsSystem &GetPsySystem() const noexcept
    {
      return m_oPsySystem;
    }

    [[nodiscard]] const psy::CPsyRenderPass &GetPsyRenderPass() const noexcept
    {
      return m_oPsyRenderPass;
    }

    [[nodiscard]] editor::CParticleInspectorPanel &GetParticleInspector() noexcept
    {
      return m_oParticleInspector;
    }

    [[nodiscard]] const editor::CMetricsPanel &GetMetricsPanel() const noexcept
    {
      return m_oMetricsPanel;
    }

    [[nodiscard]] const std::vector<SEffectEntry> &GetEffects() const noexcept
    {
      return m_vctEffects;
    }

  private:
    void HandleDeviceControls(IRenderDevice &oDevice);
    void HandleImGuiControls();
    void DrawControlsOverlay();
    void UpdateLights() noexcept;
    void SyncEntityDebugFlags(bool bEnabled) noexcept;

    bool m_bInitialized = false;
    bool m_bPaused = false;
    bool m_bDebugDrawEnabled = false;
    float m_fElapsedSeconds = 0.0f;
    std::uint32_t m_uSelectedEffectIndex = 0u;

    COrbitCamera m_oCamera{};
    ecs::CRegistry m_oRegistry{};
    scene::CTransformHierarchy m_oTransformHierarchy{};
    assets::CAssetManager m_oAssetManager{};
    core::jobs::CJobSystem m_oJobSystem{};
    psy::CParticleSystemEcsSystem m_oPsySystem{};
    psy::CPsyHotReloader m_oHotReloader{};

    CMaterialBindlessSystem m_oMaterialSystem{};
    CPbrPass m_oPbrPass{};
    psy::CPsyRenderPass m_oPsyRenderPass{};
    CDebugDraw m_oDebugDraw{};
    CDebugLinePass m_oDebugLinePass{};
    CRenderGraph m_oRenderGraph{};

    editor::CEditorState m_oEditorState{};
    editor::CParticleInspectorPanel m_oParticleInspector{};
    editor::CMetricsPanel m_oMetricsPanel{};

    Buffer m_oPlaneVertexBuffer{};
    Buffer m_oPlaneIndexBuffer{};
    std::uint32_t m_uPlaneIndexCount = 0u;

    Buffer m_oBoxVertexBuffer{};
    Buffer m_oBoxIndexBuffer{};
    std::uint32_t m_uBoxIndexCount = 0u;

    SGpuMaterialData m_oGroundGpuMaterial{};
    SMaterialTextureSet m_oGroundTextures{};
    SGpuMaterialData m_oPillarGpuMaterial{};
    SMaterialTextureSet m_oPillarTextures{};
    SGpuMaterialData m_oAccentGpuMaterial{};
    SMaterialTextureSet m_oAccentTextures{};

    std::vector<SReferenceProp> m_vctReferenceProps;
    std::vector<SEffectEntry> m_vctEffects;

    ecs::Entity m_hDirLight = ecs::Entity::Invalid();
    ecs::Entity m_hFirePointLight = ecs::Entity::Invalid();
    ecs::Entity m_hSpellPointLight = ecs::Entity::Invalid();
    SGpuLightSceneData m_oLightScene{};
  };

} // namespace render
