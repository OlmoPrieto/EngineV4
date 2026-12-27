#pragma once

#include "core/math/Mat4.h"
#include "render/DebugDraw.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstdint>
#include <string>

namespace render
{
  // Per-draw push constants for the debug line pass (64 bytes <= 128-byte RHI limit).
  // GLSL: layout(push_constant) uniform DebugLinePush
  // MSL : constant DebugLinePush &oPush [[buffer(8)]]
  struct alignas(16) SDebugLinePushConstants
  {
    float m_afViewProj[16] = {};
  };

  static_assert(sizeof(SDebugLinePushConstants) == 64u, "SDebugLinePushConstants must be 64 bytes.");
  static_assert(alignof(SDebugLinePushConstants) == 16u, "SDebugLinePushConstants must be 16-byte aligned.");

  // RenderGraph pass that renders accumulated 3D debug lines (CDebugDraw) using LineList topology
  // against the scene's Reverse-Z depth buffer (GLSL + MSL, F4-05b).
  // Performs zero dynamic allocations during AddToRenderGraph / Execute.
  class CDebugLinePass
  {
  public:
    CDebugLinePass() = default;
    ~CDebugLinePass() = default;

    CDebugLinePass(const CDebugLinePass &) = delete;
    CDebugLinePass &operator=(const CDebugLinePass &) = delete;

    bool Initialize(IRenderDevice &oDevice,
                    Backend eBackend,
                    std::uint32_t uMaxSegments = kDefaultDebugLineMaxSegments,
                    std::string *pOutError = nullptr);

    void Shutdown(IRenderDevice &oDevice);

    void SetViewProjection(const core::math::Mat4 &rViewProj) noexcept
    {
      m_m4ViewProj = rViewProj;
    }

    void SetDepthTestEnabled(bool bEnabled) noexcept
    {
      m_bDepthTestEnabled = bEnabled;
    }

    [[nodiscard]] bool IsDepthTestEnabled() const noexcept
    {
      return m_bDepthTestEnabled;
    }

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    [[nodiscard]] std::uint32_t GetMaxSegments() const noexcept
    {
      return m_uMaxSegments;
    }

    [[nodiscard]] std::uint32_t GetLastFrameSegmentCount() const noexcept
    {
      return m_uLastFrameSegmentCount;
    }

    // Registers the debug lines pass onto rGraph loading both hColorTarget and hDepthTarget
    // (preserving scene color and depth-testing against the scene's Reverse-Z depth buffer).
    RGPassHandle AddToRenderGraph(CRenderGraph &rGraph,
                                  RGResourceHandle hColorTarget,
                                  RGResourceHandle hDepthTarget,
                                  const CDebugDraw &rDebugDraw,
                                  const char *pPassName = "DebugLinesPass",
                                  EStoreOp eDepthStoreOp = EStoreOp::DontCare);

    // Uploads and draws rDebugDraw vertices inside an active graphics pass.
    void Execute(IRenderDevice &oDevice, const CDebugDraw &rDebugDraw);

  private:
    Shader m_oShader{};
    Pipeline3D m_oDepthTestedPipeline{};
    Pipeline3D m_oOverlayPipeline{};
    Buffer m_oVertexRingBuffer{};
    core::math::Mat4 m_m4ViewProj = core::math::Mat4::Identity();
    std::uint32_t m_uMaxSegments = 0u;
    std::uint32_t m_uLastFrameSegmentCount = 0u;
    bool m_bDepthTestEnabled = true;
    bool m_bInitialized = false;
  };
} // namespace render
