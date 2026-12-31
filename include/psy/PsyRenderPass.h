#pragma once

#include "assets/AssetManager.h"
#include "assets/MeshAsset.h"
#include "assets/TextureAsset.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/ParticleSystemPool.h"
#include "psy/PsyRenderTypes.h"
#include "render/LightSyncSystem.h"
#include "render/PbrTypes.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/Rhi3D.h"
#include "render/Types.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace psy
{

// Per-frame camera & Reverse-Z projection parameters supplied to CPsyRenderPass::BeginPass().
// Right-Handed, Y-Up world space; Reverse-Z NDC [0, 1] (near -> 1.0f, far -> 0.0f).
struct SPsyCameraViewDesc
{
  core::math::Mat4 m_m4ViewProj = core::math::Mat4::Identity();
  core::math::Vec3 m_v3CameraRight = core::math::Vec3::UnitX();
  core::math::Vec3 m_v3CameraUp = core::math::Vec3::UnitY();
  core::math::Vec3 m_v3CameraPos = core::math::Vec3::Zero();
  float m_fProj22 = 0.0f; // Reverse-Z P[2][2] (near / (far - near), or 0.0f for infinite far)
  float m_fProj32 = 0.1f; // Reverse-Z P[3][2] ((far * near) / (far - near), or near for infinite far)

  // Builds a complete SPsyCameraViewDesc from explicit View, Reverse-Z Projection, and eye position.
  [[nodiscard]] static SPsyCameraViewDesc FromViewAndProj(
      const core::math::Mat4& _rm4View,
      const core::math::Mat4& _rm4Proj,
      const core::math::Vec3& _rv3CameraPos) noexcept
  {
    SPsyCameraViewDesc oDesc{};
    oDesc.m_m4ViewProj = _rm4Proj * _rm4View;
    oDesc.m_v3CameraPos = _rv3CameraPos;
    core::math::Vec3 v3UnusedForward{};
    ExtractCameraBasisFromViewMatrix(_rm4View, oDesc.m_v3CameraRight, oDesc.m_v3CameraUp, v3UnusedForward);
    ExtractReverseZLinearizationParams(_rm4Proj, oDesc.m_fProj22, oDesc.m_fProj32);
    return oDesc;
  }
};

// Low-level batch submission descriptor for pre-packed SGpuParticleRenderData slices.
struct SPsyDrawBatchDesc
{
  EPsyBlendMode m_eBlendMode = EPsyBlendMode::AlphaBlend;
  bool m_bDoubleSided = true;
  bool m_bSoftParticles = false;
  float m_fAlphaCutoff = 0.5f;
  uint32_t m_uIndexCountPerSprite = kPsyQuadIndexCount;
  uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  // Optional resolved texture handle used only on non-bindless fallback devices.
  render::Texture m_oFallbackTexture{};
  // Transparency sorting controls (F6-03c).
  EPsySortMode m_eSortMode = EPsySortMode::Auto;
  int32_t m_iSortPriority = 0;
  float m_fSortBias = 0.0f;
  // Optional convex cutout polygon (default 4-vertex unit quad when m_bIsCustomCutout == 0).
  SPsyCutoutPolygon m_oCutout{};
};

// Low-level batch submission descriptor for pre-packed SGpuParticleMeshInstanceData slices (F6-03d).
struct SPsyMeshDrawBatchDesc
{
  EPsyBlendMode m_eBlendMode = EPsyBlendMode::Opaque;
  bool m_bDoubleSided = false;
  bool m_bSoftParticles = false;
  float m_fAlphaCutoff = 0.5f;
  uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  render::Texture m_oFallbackTexture{};
  // Optional explicit GPU mesh vertex/index ranges (falls back to built-in unit cube when empty).
  render::BufferRange m_oVertices{};
  render::BufferRange m_oIndices{};
  uint32_t m_uIndexCount = 0u;
  int32_t m_iBaseVertex = 0;
  EPsySortMode m_eSortMode = EPsySortMode::Auto;
  int32_t m_iSortPriority = 0;
  float m_fSortBias = 0.0f;
};

// Low-level batch submission descriptor for pre-packed SGpuParticleRibbonNodeData slices (F6-03d).
struct SPsyRibbonDrawBatchDesc
{
  EPsyBlendMode m_eBlendMode = EPsyBlendMode::AlphaBlend;
  bool m_bDoubleSided = true;
  bool m_bSoftParticles = false;
  float m_fAlphaCutoff = 0.5f;
  uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  render::Texture m_oFallbackTexture{};
  int32_t m_iSortPriority = 0;
  float m_fSortBias = 0.0f;
};

// Initialization budgets and feature toggles for CPsyRenderPass.
struct SPsyRenderPassConfig
{
  uint32_t m_uMaxParticlesPerFrame = kPsyDefaultMaxParticlesPerFrame;
  uint32_t m_uMaxBatchesPerFrame = kPsyDefaultMaxBatchesPerFrame;
  bool m_bEnableSoftParticles = true;
};

// Flat POD telemetry captured by CPsyRenderPass per rendered frame (zero heap allocations).
struct SPsyRenderStats
{
  uint32_t m_uOpaqueBatchCount = 0u;
  uint32_t m_uTransparentBatchCount = 0u;
  uint32_t m_uOpaqueParticleCount = 0u;
  uint32_t m_uTransparentParticleCount = 0u;
  uint32_t m_uTotalVerticesPulled = 0u;
  uint32_t m_uRingBytesUploaded = 0u;
  uint32_t m_uDroppedParticleCount = 0u;
  uint32_t m_uSortedTransparentBatchCount = 0u;
  uint32_t m_uSortedParticleCount = 0u;
  uint32_t m_uActiveCutoutCount = 0u;
  uint32_t m_uMeshBatchCount = 0u;
  uint32_t m_uMeshInstanceCount = 0u;
  uint32_t m_uRibbonBatchCount = 0u;
  uint32_t m_uRibbonNodeCount = 0u;
  uint32_t m_uRibbonSegmentCount = 0u;
  bool m_bUsedDepthReadOnly = false; // Vulkan path: DEPTH_ATTACHMENT -> DEPTH_STENCIL_READ_ONLY
  bool m_bUsedDepthCopy = false;     // Metal path : CopyDepthTexture before transparent pass
};

// RenderGraph handles returned by CPsyRenderPass::AddPassesToRenderGraph for downstream inspection.
struct SPsyRenderGraphPasses
{
  render::RGPassHandle m_hOpaquePass{};
  render::RGPassHandle m_hDepthCopyPass{};   // Valid only when !SupportsSimultaneousDepthReadAndTest() (Metal)
  render::RGPassHandle m_hTransparentPass{};
  render::RGResourceHandle m_hSampledDepth{}; // Original depth (Vulkan) or transient depth copy (Metal)
};

// Modern Vertex-Pulling Particle Render Pass (F6-03a, PLAN_PSY.md §5.1) for Vulkan, Metal & Headless.
//
// Architecture, Memory Ownership & Synchronization Invariants:
// 1. Pre-warmed PSOs (Zero Runtime Hitches):
//    Initialize() compiles and pre-bakes all 5 Pipeline3D variants up front with vertexStride == 0
//    and attributeCount == 0 (pure Vertex Pulling from Storage Slot 0 via gl_VertexIndex / [[vertex_id]]):
//      - OpaqueBackCull          : DepthTest GreaterOrEqual, DepthWrite ON,  Cull Back, Blend Opaque
//      - OpaqueDoubleSided       : DepthTest GreaterOrEqual, DepthWrite ON,  Cull None, Blend Opaque
//      - TransparentAlphaBlend   : DepthTest GreaterOrEqual, DepthWrite OFF, Cull None, Blend Alpha
//      - TransparentAdditive     : DepthTest GreaterOrEqual, DepthWrite OFF, Cull None, Blend Additive
//      - TransparentPremultiplied: DepthTest GreaterOrEqual, DepthWrite OFF, Cull None, Blend PremultipliedAlpha
//    Zero CreatePipeline3D calls occur during BeginPass, Submit*, or Execute*.
//
// 2. Persistently-Mapped Ring SSBO & Zero Per-Frame Allocations:
//    Owns one ring Storage Buffer (BufferDesc::ring = true, kMaxFramesInFlight = 2 regions) sized to
//    m_uMaxParticlesPerFrame * sizeof(SGpuParticleRenderData), plus pre-reserved CPU staging arrays
//    separating Opaque/AlphaTest particles from Transparent particles. ExecuteOpaque() and
//    ExecuteTransparent() each perform at most one RingAllocate() sub-allocation per frame.
//
// 3. Two-Pass RenderGraph Integration & Hazard-Free Soft Particles:
//    - Opaque / AlphaTest Pass ("PsyOpaquePass"):
//        Writes Color + Writes Depth (CompareOp::GreaterOrEqual, DepthWrite = true, EStoreOp::Store)
//        so opaque/cutout sprites properly occlude both opaque geometry and subsequent transparents.
//    - Transparent Pass ("PsyTransparentPass"):
//        * On Vulkan (IRenderDevice::SupportsSimultaneousDepthReadAndTest() == true):
//          Declares CRGPassBuilder::ReadDepthAttachment(hDepthTarget) transitioning the depth buffer to
//          EResourceState::DepthReadOnly (VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL), enabling
//          hardware depth testing (DepthWrite = false) and simultaneous fragment-shader depth sampling
//          without copying the depth buffer.
//        * On Metal (IRenderDevice::SupportsSimultaneousDepthReadAndTest() == false):
//          Acquires a transient sampleable D32Float depth texture from CRenderGraph, inserts
//          CRenderGraph::AddDepthCopyPass(hDepthTarget, hDepthCopy) prior to PsyTransparentPass, binds
//          hDepthTarget for read-only hardware depth testing, and samples hDepthCopy in the fragment
//          shader — eliminating attachment read-write hazards on Apple GPUs.
class CPsyRenderPass
{
public:
  CPsyRenderPass() = default;
  ~CPsyRenderPass() = default;

  CPsyRenderPass(const CPsyRenderPass&) = delete;
  CPsyRenderPass& operator=(const CPsyRenderPass&) = delete;

  bool Initialize(
      render::IRenderDevice& _roDevice,
      render::Backend _eBackend,
      const SPsyRenderPassConfig& _roConfig = {},
      std::string* _pOutError = nullptr);

  void Shutdown(render::IRenderDevice& _roDevice);

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_bInitialized;
  }

  // Cold-path asset pre-warming: uploads and caches any textures referenced by RenderModule:Sprite
  // modules in _roAsset into the global Bindless table so first particle emission incurs zero hitches.
  bool PrewarmAsset(
      render::IRenderDevice& _roDevice,
      const CParticleSystemAsset& _roAsset,
      const assets::CAssetManager* _pAssetManager = nullptr,
      std::string* _pOutError = nullptr);

  // Resets per-frame staging queues (retaining reserved vector capacities) and latches camera state.
  void BeginPass(const SPsyCameraViewDesc& _roCameraView) noexcept;

  // Supplies global scene lighting (1 directional + up to 64 point lights, F3-02) for Lit particles.
  // Unlit particles ignore the bound light SSBO with zero visual or pass overhead.
  void SetLightScene(const render::SGpuLightSceneData& _roLightScene) noexcept
  {
    m_oLightScene = _roLightScene;
    m_bHasExternalLightRange = false;
  }

  // Synchronizes active scene::Light entities from _roRegistry via CLightSyncSystem (F3-02, zero allocs).
  render::SLightSyncStats SyncLights(
      const ecs::CRegistry& _roRegistry,
      const render::SLightSyncConfig& _roConfig = {}) noexcept
  {
    m_bHasExternalLightRange = false;
    return render::CLightSyncSystem::SyncFromRegistry(_roRegistry, m_oLightScene, _roConfig);
  }

  // Optionally binds an already-uploaded F3-02 global light SSBO range (slot 2) shared with CPbrPass.
  void SetExternalLightBuffer(const render::BufferRange& _roLightRange) noexcept
  {
    m_oExternalLightRange = _roLightRange;
    m_bHasExternalLightRange = static_cast<bool>(_roLightRange.buffer);
  }

  void ClearExternalLightBuffer() noexcept
  {
    m_oExternalLightRange = {};
    m_bHasExternalLightRange = false;
  }

  [[nodiscard]] const render::SGpuLightSceneData& GetLightScene() const noexcept
  {
    return m_oLightScene;
  }

  // Packs all active ParticleSets of _roInstance across all bound RenderModule:Sprite modules
  // (supporting multiple RenderModules per ParticleSet) into the Opaque/AlphaTest or Transparent queues.
  // Returns total visible particle elements submitted across all modules of _roInstance.
  uint32_t SubmitInstance(
      render::IRenderDevice& _roDevice,
      const CParticleSystemInstance& _roInstance,
      const assets::CAssetManager* _pAssetManager = nullptr);

  // Packs all active Playing/Paused/Stopping instances owned by _roPool.
  uint32_t SubmitPool(
      render::IRenderDevice& _roDevice,
      const CParticleSystemPool& _roPool,
      const assets::CAssetManager* _pAssetManager = nullptr);

  // Direct submission of pre-packed SGpuParticleRenderData elements (used by unit tests & custom stages).
  // Performs zero dynamic allocations once within m_uMaxParticlesPerFrame / m_uMaxBatchesPerFrame.
  bool SubmitBatch(
      const SGpuParticleRenderData* _pParticles,
      uint32_t _uParticleCount,
      const SPsyDrawBatchDesc& _roBatchDesc) noexcept;

  // Direct submission of pre-packed hardware-instanced Mesh particles (F6-03d).
  bool SubmitMeshBatch(
      const SGpuParticleMeshInstanceData* _pInstances,
      uint32_t _uInstanceCount,
      const SPsyMeshDrawBatchDesc& _roBatchDesc) noexcept;

  // Direct submission of pre-packed Vertex-Pulled Ribbon trail nodes (F6-03d).
  bool SubmitRibbonBatch(
      const SGpuParticleRibbonNodeData* _pNodes,
      uint32_t _uNodeCount,
      const SPsyRibbonDrawBatchDesc& _roBatchDesc) noexcept;

  // Registers the Opaque / AlphaTest particle pass onto _roGraph (DepthWrite = ON, EStoreOp::Store).
  render::RGPassHandle AddOpaquePassToRenderGraph(
      render::CRenderGraph& _roGraph,
      render::RGResourceHandle _hColorTarget,
      render::RGResourceHandle _hDepthTarget,
      render::ELoadOp _eColorLoadOp = render::ELoadOp::Load,
      render::Color _oClearColor = render::Color{18, 22, 30, 255},
      render::ELoadOp _eDepthLoadOp = render::ELoadOp::Load,
      const char* _pPassName = "PsyOpaquePass");

  // Registers the Transparent particle pass (and preceding DepthCopyPass when required by the backend,
  // e.g. Metal) onto _roGraph with read-only Reverse-Z depth testing and Soft-Particle depth sampling.
  SPsyRenderGraphPasses AddTransparentPassToRenderGraph(
      render::CRenderGraph& _roGraph,
      render::IRenderDevice& _roDevice,
      render::RGResourceHandle _hColorTarget,
      render::RGResourceHandle _hDepthTarget,
      int _iTargetWidth,
      int _iTargetHeight,
      const char* _pPassName = "PsyTransparentPass",
      const char* _pCopyPassName = "PsyDepthCopyPass");

  // Convenience helper registering both PsyOpaquePass and PsyTransparentPass (plus conditional depth copy).
  SPsyRenderGraphPasses AddPassesToRenderGraph(
      render::CRenderGraph& _roGraph,
      render::IRenderDevice& _roDevice,
      render::RGResourceHandle _hColorTarget,
      render::RGResourceHandle _hDepthTarget,
      int _iTargetWidth,
      int _iTargetHeight,
      render::ELoadOp _eOpaqueColorLoadOp = render::ELoadOp::Load,
      render::Color _oClearColor = render::Color{18, 22, 30, 255},
      render::ELoadOp _eOpaqueDepthLoadOp = render::ELoadOp::Load);

  // Invoked automatically by RenderGraph pass execution callbacks (or directly in custom render loops).
  void ExecuteOpaque(render::IRenderDevice& _roDevice);
  void ExecuteTransparent(
      render::IRenderDevice& _roDevice,
      render::Texture _oSampledDepthTexture = {});

  [[nodiscard]] const SPsyRenderPassConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  [[nodiscard]] const SPsyCameraViewDesc& GetCameraView() const noexcept
  {
    return m_oCameraView;
  }

  [[nodiscard]] const SPsyRenderStats& GetLastFrameStats() const noexcept
  {
    return m_oLastFrameStats;
  }

  [[nodiscard]] uint32_t GetPendingOpaqueBatchCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctOpaqueBatches.size());
  }

  [[nodiscard]] uint32_t GetPendingTransparentBatchCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctTransparentBatches.size());
  }

  [[nodiscard]] uint32_t GetPendingOpaqueParticleCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctOpaqueParticles.size());
  }

  [[nodiscard]] uint32_t GetPendingTransparentParticleCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctTransparentParticles.size());
  }

  [[nodiscard]] uint32_t GetPendingOpaqueMeshInstanceCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctOpaqueMeshInstances.size());
  }

  [[nodiscard]] uint32_t GetPendingTransparentMeshInstanceCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctTransparentMeshInstances.size());
  }

  [[nodiscard]] uint32_t GetPendingOpaqueRibbonNodeCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctOpaqueRibbonNodes.size());
  }

  [[nodiscard]] uint32_t GetPendingTransparentRibbonNodeCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctTransparentRibbonNodes.size());
  }

  [[nodiscard]] render::Texture GetFallbackWhiteTexture() const noexcept
  {
    return m_oFallbackWhite;
  }

  [[nodiscard]] bool AreAllPipelinesValid() const noexcept
  {
    for (size_t uIdx = 0u; uIdx < static_cast<size_t>(EPipelineVariant::Count); ++uIdx)
    {
      if (!static_cast<bool>(m_aoPipelines[uIdx]) ||
          !static_cast<bool>(m_aoMeshPipelines[uIdx]) ||
          !static_cast<bool>(m_aoRibbonPipelines[uIdx]))
      {
        return false;
      }
    }
    return true;
  }

private:
  enum class EPipelineVariant : uint8_t
  {
    OpaqueBackCull = 0u,
    OpaqueDoubleSided = 1u,
    TransparentAlphaBlend = 2u,
    TransparentAdditive = 3u,
    TransparentPremultiplied = 4u,
    Count = 5u
  };

  enum class EBatchKind : uint8_t
  {
    Sprite = 0u,
    Mesh = 1u,
    Ribbon = 2u
  };

  struct SGpuMeshEntry
  {
    render::Buffer m_oVertexBuffer{};
    render::Buffer m_oIndexBuffer{};
    uint32_t m_uIndexCount = 0u;
    std::vector<assets::MeshSubmesh> m_vctSubmeshes{};
  };

  struct SPendingBatch
  {
    EBatchKind m_eKind = EBatchKind::Sprite;
    uint32_t m_uParticleOffset = 0u;
    uint32_t m_uParticleCount = 0u;
    uint32_t m_uIndexCountPerSprite = kPsyQuadIndexCount;
    uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
    float m_fAlphaCutoff = 0.0f;
    float m_fDistanceSq = 0.0f;
    float m_fSortBias = 0.0f;
    int32_t m_iSortPriority = 0;
    uint32_t m_uSubmitOrder = 0u;
    EPsyBlendMode m_eBlendMode = EPsyBlendMode::AlphaBlend;
    bool m_bDoubleSided = true;
    bool m_bSoftParticles = false;
    render::Texture m_oFallbackTexture{};
    // Mesh-specific geometry bindings (used only when m_eKind == EBatchKind::Mesh).
    render::BufferRange m_oMeshVertices{};
    render::BufferRange m_oMeshIndices{};
    uint32_t m_uMeshIndexCount = 0u;
    int32_t m_iMeshBaseVertex = 0;
  };

  struct STextureCacheKey
  {
    assets::AssetID m_uAssetId = assets::kInvalidAssetID;
    bool m_bSrgb = true;

    bool operator==(const STextureCacheKey& _roOther) const noexcept
    {
      return (m_uAssetId == _roOther.m_uAssetId) && (m_bSrgb == _roOther.m_bSrgb);
    }
  };

  struct STextureCacheKeyHash
  {
    size_t operator()(const STextureCacheKey& _roKey) const noexcept
    {
      const size_t uH1 = static_cast<size_t>(_roKey.m_uAssetId);
      const size_t uH2 = static_cast<size_t>(_roKey.m_bSrgb ? 1u : 0u);
      return uH1 ^ (uH2 + 0x9e3779b9u + (uH1 << 6u) + (uH1 >> 2u));
    }
  };

  [[nodiscard]] render::Pipeline3D SelectPipeline(
      EBatchKind _eKind,
      EPsyBlendMode _eBlendMode,
      bool _bDoubleSided) const noexcept;

  render::Texture ResolveTextureById(
      render::IRenderDevice& _roDevice,
      assets::AssetID _uTextureAssetId,
      bool _bSrgbTexture,
      const assets::CAssetManager* _pAssetManager);

  const SGpuMeshEntry* ResolveMeshById(
      render::IRenderDevice& _roDevice,
      assets::AssetID _uMeshAssetId,
      const assets::CAssetManager* _pAssetManager);

  [[nodiscard]] uint16_t RegisterFrameCutout(const SPsyCutoutPolygon& _roCutout) noexcept;

  void ExecuteBatchList(
      render::IRenderDevice& _roDevice,
      const std::vector<SGpuParticleRenderData>& _rvctSprites,
      const std::vector<SGpuParticleMeshInstanceData>& _rvctMeshInstances,
      const std::vector<SGpuParticleRibbonNodeData>& _rvctRibbonNodes,
      const std::vector<SPendingBatch>& _rvctBatches,
      uint32_t _uDepthBindlessIndex,
      render::Texture _oDepthFallbackTexture,
      bool _bIsTransparentPass);

  SPsyRenderPassConfig m_oConfig{};
  render::Shader m_oSpriteShader{};
  render::Shader m_oMeshShader{};
  render::Shader m_oRibbonShader{};
  render::Pipeline3D m_aoPipelines[static_cast<size_t>(EPipelineVariant::Count)]{};
  render::Pipeline3D m_aoMeshPipelines[static_cast<size_t>(EPipelineVariant::Count)]{};
  render::Pipeline3D m_aoRibbonPipelines[static_cast<size_t>(EPipelineVariant::Count)]{};
  render::Buffer m_oParticleRingBuffer{};
  render::Buffer m_oCutoutRingBuffer{};
  render::Buffer m_oLightBuffer{};
  render::Buffer m_oMeshInstanceRingBuffer{};
  render::Buffer m_oRibbonNodeRingBuffer{};
  render::Texture m_oFallbackWhite{};
  SGpuMeshEntry m_oFallbackMesh{};

  SPsyCameraViewDesc m_oCameraView{};
  render::SGpuLightSceneData m_oLightScene{};
  render::BufferRange m_oExternalLightRange{};
  bool m_bHasExternalLightRange = false;
  SPsyRenderStats m_oFrameAccumStats{};
  SPsyRenderStats m_oLastFrameStats{};

  std::vector<SGpuParticleRenderData> m_vctOpaqueParticles{};
  std::vector<SGpuParticleRenderData> m_vctTransparentParticles{};
  std::vector<SGpuParticleMeshInstanceData> m_vctOpaqueMeshInstances{};
  std::vector<SGpuParticleMeshInstanceData> m_vctTransparentMeshInstances{};
  std::vector<SGpuParticleRibbonNodeData> m_vctOpaqueRibbonNodes{};
  std::vector<SGpuParticleRibbonNodeData> m_vctTransparentRibbonNodes{};
  std::vector<SPendingBatch> m_vctOpaqueBatches{};
  std::vector<SPendingBatch> m_vctTransparentBatches{};
  std::vector<SGpuParticleCutout> m_vctFrameCutouts{};
  std::vector<SPsySortKey> m_vctSortScratch{};
  uint32_t m_uNextSubmitOrder = 0u;

  std::unordered_map<STextureCacheKey, render::Texture, STextureCacheKeyHash> m_dctTextureCache{};
  std::vector<render::Texture> m_vctOwnedTextures{};
  std::unordered_map<assets::AssetID, SGpuMeshEntry> m_dctMeshCache{};

  bool m_bInitialized = false;
};

using CParticleRenderPass = CPsyRenderPass;

} // namespace psy
