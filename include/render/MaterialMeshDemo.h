#pragma once

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/MeshAsset.h"
#include "render/CubeOrbitDemo.h"
#include "render/MaterialBindlessSystem.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace render
{
  class CImGuiPass;

  // End-to-end F1-05b validation renderer:
  // Loads a mesh (.obj / .fbx / .gltf / .glb) and a custom .mat file via CAssetManager,
  // decodes its textures with stb_image + CPU mipmaps, uploads them to the global Bindless table,
  // and renders the mesh with COrbitCamera through CRenderGraph.
  class CMaterialMeshDemo
  {
  public:
    struct alignas(16) SPushConstants
    {
      float m_afViewProj[16] = {};
      float m_afCameraPos[3] = {0.0f, 0.0f, 0.0f};
      std::uint32_t m_uMaterialIndex = 0u;
    };

    static_assert(sizeof(SPushConstants) == 80u, "MaterialMesh push constants must be 80 bytes (<= 128).");

    bool Initialize(IRenderDevice &oDevice,
                    Backend eBackend,
                    std::string_view sAssetRoot,
                    std::string_view sMeshVirtualPath,
                    std::string_view sMaterialVirtualPath,
                    std::string *pOutError = nullptr);

    void Shutdown(IRenderDevice &oDevice);

    // Builds, compiles, and executes the RenderGraph for one frame (must be called inside BeginFrame/EndFrame).
    // When pImGuiPass is non-null and initialized, appends it as the final backbuffer color-load pass.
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

    [[nodiscard]] const CMaterialBindlessSystem &GetMaterialSystem() const noexcept
    {
      return m_oMaterialSystem;
    }

    [[nodiscard]] const assets::MaterialAsset &GetResolvedMaterial() const noexcept
    {
      return m_oResolvedMaterial;
    }

    [[nodiscard]] const SGpuMaterialData &GetGpuMaterialData() const noexcept
    {
      return m_oGpuMaterialData;
    }

    [[nodiscard]] std::uint32_t GetMeshVertexCount() const noexcept
    {
      return m_uVertexCount;
    }

    [[nodiscard]] std::uint32_t GetMeshIndexCount() const noexcept
    {
      return m_uIndexCount;
    }

    [[nodiscard]] std::uint32_t GetDrawCount() const noexcept
    {
      return m_uDrawCount;
    }

  private:
    assets::CAssetManager m_oAssetManager;
    CMaterialBindlessSystem m_oMaterialSystem;
    CRenderGraph m_oRenderGraph;
    COrbitCamera m_oCamera;

    assets::MaterialAsset m_oResolvedMaterial;
    SGpuMaterialData m_oGpuMaterialData{};

    Shader m_oShader{};
    Pipeline3D m_oPipeline{};
    Buffer m_oVertexBuffer{};
    Buffer m_oIndexBuffer{};
    Buffer m_oInstanceBuffer{};
    Buffer m_oMaterialBuffer{};

    std::uint32_t m_uVertexCount = 0u;
    std::uint32_t m_uIndexCount = 0u;
    std::uint32_t m_uDrawCount = 0u;
    bool m_bInitialized = false;
  };
} // namespace render
