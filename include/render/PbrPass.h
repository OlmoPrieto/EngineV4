#pragma once

#include "assets/MaterialAsset.h"
#include "assets/MeshAsset.h"
#include "core/jobs/JobSystem.h"
#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "render/FrustumCuller.h"
#include "render/MaterialBindlessSystem.h"
#include "render/PbrTypes.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstdint>
#include <string>
#include <vector>

namespace render
{
  inline constexpr std::uint32_t kPbrMaxMaterialsPerFrame = 256u;
  inline constexpr std::uint32_t kPbrMaxDrawsPerFrame = 256u;

  // Single mesh draw submission for CPbrPass. POD with no heap allocations.
  struct SPbrDrawItem
  {
    BufferRange m_oVertices{};
    BufferRange m_oIndices{};
    IndexType m_eIndexType = IndexType::U32;
    std::uint32_t m_uIndexCount = 0u;
    std::int32_t m_iBaseVertex = 0;
    core::math::Mat4 m_m4WorldMatrix = core::math::Mat4::Identity();
    std::uint32_t m_uMaterialIndex = 0u;
    assets::EMaterialAlphaMode m_eAlphaMode = assets::EMaterialAlphaMode::Opaque;
    bool m_bDoubleSided = false;
    // GPU skinning palette slice (F5-02). When m_bSkinned is true, m_oVertices must contain
    // assets::SkinnedMeshVertex elements (80-byte stride) and the skinned PBR vertex shader reads
    // mat4 bones[m_uSkinningOffset .. m_uSkinningOffset + m_uSkinningJointCount - 1] from slot 4.
    std::uint32_t m_uSkinningOffset = 0u;
    std::uint32_t m_uSkinningJointCount = 0u;
    bool m_bSkinned = false;
    // Optional resolved textures used only on non-bindless fallback devices (ignored when Bindless is active).
    SMaterialTextureSet m_oTextures{};
    // Optional world-space bounding box for CPU frustum culling (F5-03a).
    // When m_bHasWorldBounds is true and frustum culling is enabled on CPbrPass,
    // draws outside the camera frustum are skipped before GPU submission.
    core::math::AABB m_oWorldBounds{};
    bool m_bHasWorldBounds = false;
  };

  // Generates a Right-Handed, Y-Up, CCW-wound UV sphere mesh with unit normals,
  // UVs, orthonormal tangents (w = +1), and valid local AABB.
  [[nodiscard]] assets::MeshAsset GenerateUvSphereMesh(float fRadius = 0.75f,
                                                       std::uint32_t uLongitudeSegments = 32u,
                                                       std::uint32_t uLatitudeSegments = 16u);

  // Generates a Right-Handed, Y-Up, CCW-wound horizontal XZ plane mesh centered at the origin
  // with +Y unit normals, UVs, orthonormal tangents, and valid local AABB.
  [[nodiscard]] assets::MeshAsset GeneratePlaneMesh(float fWidth = 24.0f,
                                                    float fDepth = 24.0f,
                                                    std::uint32_t uSubdivisionsX = 1u,
                                                    std::uint32_t uSubdivisionsZ = 1u);

  // PBR Metallic-Roughness render pass (F3-01) integrated with CRenderGraph.
  // Owns the PBR shader, 4 pre-baked pipeline variants (Opaque/Blend x BackCull/DoubleSided),
  // and per-frame ring SSBOs for instances (slot 0), materials (slot 1), and lights (slot 2).
  // Performs zero dynamic allocations during BeginPass / AddMaterial / SubmitDraw / Execute.
  class CPbrPass
  {
  public:
    CPbrPass() = default;
    ~CPbrPass() = default;

    CPbrPass(const CPbrPass &) = delete;
    CPbrPass &operator=(const CPbrPass &) = delete;

    bool Initialize(IRenderDevice &oDevice, Backend eBackend, std::string *pOutError = nullptr);
    void Shutdown(IRenderDevice &oDevice);

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    // Resets per-frame submission lists (without freeing reserved capacity), resets directional shadow
    // payload to disabled, and latches frame lighting + camera state.
    void BeginPass(const SGpuLightSceneData &rLightScene,
                   const core::math::Mat4 &rViewProj,
                   const core::math::Vec3 &rCameraPos) noexcept;

    // Latches per-frame directional shadow metadata uploaded to SSBO slot 3 (kPbrShadowStorageSlot)
    // and optional non-bindless shadow depth texture fallback (F3-03a / F3-03b).
    void SetDirectionalShadowData(const SGpuDirectionalShadowData &rShadowData,
                                  Texture oShadowDepthFallback = {}) noexcept;

    // Latches a non-owning view of the frame's flat GPU skinning matrix palette (produced by
    // CSkinningSystem::GetPaletteData()) to be uploaded once per frame to SSBO slot 4
    // (kPbrSkinningStorageSlot) during Execute(). Memory must remain valid until Execute() returns.
    void SetSkinningPalette(const core::math::Mat4 *pMatrices, std::uint32_t uMatrixCount) noexcept;

    // Enables or disables CPU frustum culling (F5-03a) for submitted draws with m_bHasWorldBounds == true.
    // Optional pJobSystem enables ParallelFor evaluation for large draw lists.
    void SetFrustumCullingEnabled(bool bEnabled, core::jobs::CJobSystem *pJobSystem = nullptr) noexcept;

    [[nodiscard]] bool IsFrustumCullingEnabled() const noexcept
    {
      return m_bFrustumCullingEnabled;
    }

    // Appends a material to the frame's Material SSBO and returns its index (or kInvalidBindlessIndex if full).
    [[nodiscard]] std::uint32_t AddMaterial(const SGpuMaterialData &rMaterial) noexcept;

    // Appends a draw item referencing a material index previously added via AddMaterial().
    // Returns false if the per-frame draw budget (kPbrMaxDrawsPerFrame) is exceeded or item is invalid.
    bool SubmitDraw(const SPbrDrawItem &rItem) noexcept;

    // Registers the PBR graphics pass onto rGraph writing to hColorTarget and hDepthTarget.
    // When hShadowDepthRead is valid, declares Read(hShadowDepthRead, ShaderRead) so CRenderGraph
    // schedules the directional shadow pass before PbrPass and emits DEPTH_ATTACHMENT -> SHADER_READ.
    void AddToRenderGraph(CRenderGraph &rGraph,
                          RGResourceHandle hColorTarget,
                          RGResourceHandle hDepthTarget,
                          ELoadOp eColorLoadOp = ELoadOp::Clear,
                          Color oClearColor = Color{18, 22, 30, 255},
                          ELoadOp eDepthLoadOp = ELoadOp::Clear,
                          const char *pPassName = "PbrPass",
                          RGResourceHandle hShadowDepthRead = {},
                          EStoreOp eDepthStoreOp = EStoreOp::DontCare);

    // Executes all submitted draws (invoked automatically by the RenderGraph pass callback).
    void Execute(IRenderDevice &oDevice);

    [[nodiscard]] std::uint32_t GetSubmittedMaterialCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctMaterials.size());
    }

    [[nodiscard]] std::uint32_t GetSubmittedDrawCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctDrawItems.size());
    }

    [[nodiscard]] std::uint32_t GetLastFrameDrawCount() const noexcept
    {
      return m_uLastFrameDrawCount;
    }

    [[nodiscard]] std::uint32_t GetLastFrameSubmittedDrawCount() const noexcept
    {
      return m_uLastFrameSubmittedDrawCount;
    }

    [[nodiscard]] std::uint32_t GetLastFrameCulledDrawCount() const noexcept
    {
      return m_uLastFrameCulledDrawCount;
    }

    [[nodiscard]] std::uint64_t GetLastFrameTriangleCount() const noexcept
    {
      return m_uLastFrameTriangleCount;
    }

    [[nodiscard]] std::uint64_t GetLastFrameCulledTriangleCount() const noexcept
    {
      return m_uLastFrameCulledTriangleCount;
    }

    [[nodiscard]] const SGpuDirectionalShadowData &GetDirectionalShadowData() const noexcept
    {
      return m_oShadowData;
    }

  private:
    enum class EPipelineVariant : std::uint8_t
    {
      OpaqueBackCull = 0u,
      OpaqueDoubleSided = 1u,
      BlendBackCull = 2u,
      BlendDoubleSided = 3u,
      Count = 4u
    };

    [[nodiscard]] Pipeline3D SelectPipeline(assets::EMaterialAlphaMode eAlphaMode,
                                            bool bDoubleSided,
                                            bool bSkinned = false) const noexcept;

    Shader m_oShader{};
    Shader m_oSkinnedShader{};
    Pipeline3D m_aPipelines[static_cast<std::size_t>(EPipelineVariant::Count)]{};
    Pipeline3D m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::Count)]{};
    Buffer m_oInstanceBuffer{};
    Buffer m_oMaterialBuffer{};
    Buffer m_oLightBuffer{};
    Buffer m_oShadowBuffer{};
    Buffer m_oSkinningBuffer{};
    Texture m_oFallbackWhite{};
    Texture m_oFallbackNormal{};
    Texture m_oShadowDepthFallback{};

    SGpuLightSceneData m_oLightScene{};
    SGpuDirectionalShadowData m_oShadowData{};
    core::math::Mat4 m_m4ViewProj = core::math::Mat4::Identity();
    core::math::Vec3 m_v3CameraPos = core::math::Vec3::Zero();
    const core::math::Mat4 *m_pSkinningMatrices = nullptr;
    std::uint32_t m_uSkinningMatrixCount = 0u;

    std::vector<SGpuMaterialData> m_vctMaterials;
    std::vector<SPbrDrawItem> m_vctDrawItems;
    SCullBoundsSoA m_oCullBounds;
    CFrustumCuller m_oFrustumCuller;
    std::vector<std::uint32_t> m_vctCullItemMap;
    core::jobs::CJobSystem *m_pCullJobSystem = nullptr;

    std::uint32_t m_uLastFrameDrawCount = 0u;
    std::uint32_t m_uLastFrameSubmittedDrawCount = 0u;
    std::uint32_t m_uLastFrameCulledDrawCount = 0u;
    std::uint64_t m_uLastFrameTriangleCount = 0u;
    std::uint64_t m_uLastFrameCulledTriangleCount = 0u;
    bool m_bFrustumCullingEnabled = false;
    bool m_bInitialized = false;
  };
} // namespace render
