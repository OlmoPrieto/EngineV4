#pragma once

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "render/CubeOrbitDemo.h"
#include "render/LightSyncSystem.h"
#include "render/MaterialBindlessSystem.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/ShadowPass.h"
#include "scene/Transform.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace render
{
  class CImGuiPass;

  // F3-01 / F3-02 validation scene: renders a row of UV spheres, each using a distinct .mat file
  // (varying metallic, roughness, albedo, and emissive), lit by 1 directional light + multiple
  // orbiting colored point lights stored as ECS scene::Light entities and synced to the global
  // lighting SSBO (slot 2) every frame via CLightSyncSystem with zero per-frame allocations.
  class CPbrSphereDemo
  {
  public:
    struct SSphereEntry
    {
      assets::MaterialAsset m_oMaterial;
      SGpuMaterialData m_oGpuMaterial{};
      SMaterialTextureSet m_oTextures{};
      core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
    };

    struct SPointLightOrbit
    {
      ecs::Entity m_hEntity = ecs::Entity::Invalid();
      float m_fOrbitRadiusX = 5.0f;
      float m_fOrbitRadiusZ = 2.5f;
      float m_fHeightBase = 1.2f;
      float m_fHeightAmp = 0.6f;
      float m_fPhaseOffset = 0.0f;
      float m_fAngularSpeed = 0.8f;
    };

    bool Initialize(IRenderDevice &oDevice,
                    Backend eBackend,
                    std::string_view sAssetRoot,
                    std::string *pOutError = nullptr);

    void Shutdown(IRenderDevice &oDevice);

    // Builds, compiles, and executes the RenderGraph for one frame (inside BeginFrame/EndFrame).
    bool RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass = nullptr);

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    [[nodiscard]] COrbitCamera &GetCamera() noexcept
    {
      return m_oCamera;
    }

    [[nodiscard]] const COrbitCamera &GetCamera() const noexcept
    {
      return m_oCamera;
    }

    [[nodiscard]] const CRenderGraph &GetRenderGraph() const noexcept
    {
      return m_oRenderGraph;
    }

    [[nodiscard]] const CPbrPass &GetPbrPass() const noexcept
    {
      return m_oPbrPass;
    }

    [[nodiscard]] const CShadowDepthPass &GetShadowPass() const noexcept
    {
      return m_oShadowPass;
    }

    [[nodiscard]] const SGpuLightSceneData &GetLightScene() const noexcept
    {
      return m_oLightScene;
    }

    [[nodiscard]] const SLightSyncStats &GetLightSyncStats() const noexcept
    {
      return m_oLastLightSyncStats;
    }

    [[nodiscard]] const ecs::CRegistry &GetRegistry() const noexcept
    {
      return m_oRegistry;
    }

    [[nodiscard]] std::uint32_t GetPointLightCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctPointLights.size());
    }

    [[nodiscard]] std::uint32_t GetSphereCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctSpheres.size());
    }

    [[nodiscard]] std::uint32_t GetTotalDrawCount() const noexcept
    {
      return m_uTotalDrawCount;
    }

  private:
    void UpdateEcsLights() noexcept;

    assets::CAssetManager m_oAssetManager;
    CMaterialBindlessSystem m_oMaterialSystem;
    CRenderGraph m_oRenderGraph;
    CShadowDepthPass m_oShadowPass;
    CPbrPass m_oPbrPass;
    COrbitCamera m_oCamera;

    ecs::CRegistry m_oRegistry;
    scene::CTransformHierarchy m_oTransformHierarchy;
    ecs::Entity m_hDirectionalLightEntity = ecs::Entity::Invalid();
    std::vector<SPointLightOrbit> m_vctPointLights;

    SGpuLightSceneData m_oLightScene{};
    SLightSyncStats m_oLastLightSyncStats{};
    std::vector<SSphereEntry> m_vctSpheres;

    Buffer m_oSphereVertexBuffer{};
    Buffer m_oSphereIndexBuffer{};
    std::uint32_t m_uSphereIndexCount = 0u;

    SSphereEntry m_oGroundPlane{};
    Buffer m_oPlaneVertexBuffer{};
    Buffer m_oPlaneIndexBuffer{};
    std::uint32_t m_uPlaneIndexCount = 0u;

    std::uint32_t m_uTotalDrawCount = 0u;
    float m_fElapsedSeconds = 0.0f;
    bool m_bInitialized = false;
  };
} // namespace render
