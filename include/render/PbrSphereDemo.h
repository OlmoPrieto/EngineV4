#pragma once

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "core/math/Vec3.h"
#include "render/CubeOrbitDemo.h"
#include "render/MaterialBindlessSystem.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace render
{
  class CImGuiPass;

  // F3-01 validation scene: renders a row of UV spheres, each using a distinct .mat file
  // (varying metallic, roughness, albedo, and emissive), lit by a directional light through
  // CPbrPass and CRenderGraph.
  class CPbrSphereDemo
  {
  public:
    struct SSphereEntry
    {
      assets::MaterialAsset m_oMaterial;
      SGpuMaterialData m_oGpuMaterial{};
      core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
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

    [[nodiscard]] const SGpuLightSceneData &GetLightScene() const noexcept
    {
      return m_oLightScene;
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
    assets::CAssetManager m_oAssetManager;
    CMaterialBindlessSystem m_oMaterialSystem;
    CRenderGraph m_oRenderGraph;
    CPbrPass m_oPbrPass;
    COrbitCamera m_oCamera;

    SGpuLightSceneData m_oLightScene{};
    std::vector<SSphereEntry> m_vctSpheres;

    Buffer m_oSphereVertexBuffer{};
    Buffer m_oSphereIndexBuffer{};
    std::uint32_t m_uSphereIndexCount = 0u;
    std::uint32_t m_uTotalDrawCount = 0u;
    float m_fElapsedSeconds = 0.0f;
    bool m_bInitialized = false;
  };
} // namespace render
