#pragma once

#include "core/math/Mat4.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/Rhi3D.h"
#include "ui/UiLayout.h"

#include <cstdint>
#include <string>
#include <vector>

namespace assets
{
class CAssetManager;
} // namespace assets

namespace ui
{

// Initialization budgets and optional asset resolver for CUiRenderPass (F7-04a).
struct SUiRenderPassConfig
{
  uint32_t m_uMaxQuadsPerFrame = 16384u;
  uint32_t m_uMaxCanvasesPerFrame = 32u;
  const assets::CAssetManager* m_pAssetManager = nullptr;
};

// Flat POD per-frame telemetry captured by CUiRenderPass (zero heap allocations).
struct SUiRenderStats
{
  uint32_t m_uScreenSpaceCanvasCount = 0u;
  uint32_t m_uWorldSpaceCanvasCount = 0u;
  uint32_t m_uScreenSpaceQuadCount = 0u;
  uint32_t m_uWorldSpaceQuadCount = 0u;
  uint32_t m_uDrawCallCount = 0u;
  uint32_t m_uRingBytesUploaded = 0u;
  uint32_t m_uDroppedQuadCount = 0u;
};

// Dedicated DOD In-Game UI RenderGraph Pass (Vulkan GLSL + Metal MSL, F7-04a).
//
// Architecture, Ownership & Synchronization Invariants:
// 1. Complete ImGui Independence: Renders exclusively via EngineV4 Rhi3D Vertex Pulling
//    (vertexStride = 0, attributeCount = 0, 6 vertices per SGpuUiQuad from Storage Buffer slot 0)
//    and global Bindless texture descriptors (SDF/MSDF font atlases + HUD icons).
// 2. Pre-warmed PSOs at Initialize():
//    - ScreenSpaceOverlay : DepthFormat::None (or DepthTest OFF, DepthWrite OFF), Cull None, Blend Alpha.
//    - WorldSpaceDepthBack: D32Float Reverse-Z CompareOp::GreaterOrEqual, DepthWrite OFF, Cull Back, Blend Alpha.
//    - WorldSpaceDepthNone: D32Float Reverse-Z CompareOp::GreaterOrEqual, DepthWrite OFF, Cull None, Blend Alpha.
//    - WorldSpaceNoDepth  : DepthTest OFF, DepthWrite OFF, Cull None, Blend Alpha.
// 3. Persistently-Mapped Ring SSBO: Single RingAllocate() upload per Execute*() call across
//    kMaxFramesInFlight = 2 frames in flight, zero dynamic allocations during steady-state rendering.
class CUiRenderPass
{
public:
  CUiRenderPass() = default;
  ~CUiRenderPass() = default;

  CUiRenderPass(const CUiRenderPass&) = delete;
  CUiRenderPass& operator=(const CUiRenderPass&) = delete;

  bool Initialize(
      render::IRenderDevice& _roDevice,
      render::Backend _eBackend,
      const SUiRenderPassConfig& _roConfig = {},
      std::string* _pOutError = nullptr);

  void Shutdown(render::IRenderDevice& _roDevice);

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_bInitialized;
  }

  // Resets per-frame staging lists (retaining reserved vector capacities) and sets the 3D camera
  // ViewProj matrix used to project World-Space 3D canvases (Reverse-Z, Right-Handed Y-Up).
  void BeginPass(const core::math::Mat4& _rm4WorldViewProj = core::math::Mat4::Identity()) noexcept;

  // Stages all Screen-Space and World-Space canvases produced by _roLayoutContext.
  uint32_t SubmitLayoutContext(const CUiLayoutContext& _roLayoutContext) noexcept;

  // Direct low-level submission for unit tests and custom UI renderers.
  bool SubmitCanvasQuads(
      const SGpuUiQuad* _pQuads,
      uint32_t _uQuadCount,
      const SUiCanvasDrawSlice& _roCanvasDesc) noexcept;

  // Adds the 3D World-Space UI pass (for XR / diegetic canvases requiring Reverse-Z depth occlusion)
  // before post-UI overlays in CRenderGraph.
  render::RGPassHandle AddWorldSpacePassToRenderGraph(
      render::CRenderGraph& _roGraph,
      render::RGResourceHandle _hColorTarget,
      render::RGResourceHandle _hDepthTarget,
      const char* _pPassName = "UiWorldSpacePass");

  // Adds the final 2D Screen-Space HUD pass at the end of CRenderGraph (either targeting the
  // swapchain Backbuffer in standalone/shipping or CViewport's color target during PIE in F7-03b).
  render::RGPassHandle AddScreenSpacePassToRenderGraph(
      render::CRenderGraph& _roGraph,
      render::RGResourceHandle _hColorTarget,
      render::ELoadOp _eColorLoadOp = render::ELoadOp::Load,
      render::Color _oClearColor = render::Color{0, 0, 0, 255},
      const char* _pPassName = "UiScreenSpacePass");

  // Executed by CRenderGraph callbacks (or directly in headless/custom render loops).
  void ExecuteWorldSpace(render::IRenderDevice& _roDevice);
  void ExecuteScreenSpace(render::IRenderDevice& _roDevice);

  [[nodiscard]] const SUiRenderPassConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  [[nodiscard]] const SUiRenderStats& GetLastFrameStats() const noexcept
  {
    return m_oLastFrameStats;
  }

  [[nodiscard]] uint32_t GetPendingScreenQuadCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctScreenQuads.size());
  }

  [[nodiscard]] uint32_t GetPendingWorldQuadCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctWorldQuads.size());
  }

  [[nodiscard]] render::Texture GetFallbackWhiteTexture() const noexcept
  {
    return m_oFallbackWhite;
  }

  [[nodiscard]] const CUiFontAsset& GetBuiltinFallbackFont() const noexcept
  {
    return m_oBuiltinFont;
  }

private:
  enum class EPipelineVariant : uint8_t
  {
    ScreenSpaceOverlay = 0u,
    WorldSpaceDepthBackCull = 1u,
    WorldSpaceDepthDoubleSided = 2u,
    WorldSpaceNoDepth = 3u,
    Count = 4u
  };

  SUiRenderPassConfig m_oConfig{};
  render::Shader m_oUiShader{};
  render::Pipeline3D m_aoPipelines[static_cast<size_t>(EPipelineVariant::Count)]{};
  render::Buffer m_oQuadRingBuffer{};
  render::Texture m_oFallbackWhite{};
  render::Texture m_oBuiltinFontAtlasTexture{};
  CUiFontAsset m_oBuiltinFont{};

  core::math::Mat4 m_m4WorldViewProj = core::math::Mat4::Identity();
  SUiRenderStats m_oAccumStats{};
  SUiRenderStats m_oLastFrameStats{};

  std::vector<SGpuUiQuad> m_vctScreenQuads{};
  std::vector<SUiCanvasDrawSlice> m_vctScreenCanvases{};
  std::vector<SGpuUiQuad> m_vctWorldQuads{};
  std::vector<SUiCanvasDrawSlice> m_vctWorldCanvases{};

  bool m_bInitialized = false;
};

} // namespace ui
