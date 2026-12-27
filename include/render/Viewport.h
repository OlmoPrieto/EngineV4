#pragma once

#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstdint>
#include <functional>

namespace render
{
  // Declared at namespace scope (aliased as CViewport::SConfig) so its default member initializers are
  // complete when used by CViewport's default arguments and members (Clang/MSVC requirement).
  struct SViewportConfig
  {
    int m_iInitialWidth = 1280;
    int m_iInitialHeight = 720;
    int m_iMinSize = 16; // Sizes are clamped to [m_iMinSize, m_iMaxSize] per axis.
    int m_iMaxSize = 8192;
    // Pending size must be stable this many BeginFrame calls before rebuilding (avoids thrash while
    // dragging a splitter). 0 = rebuild on the next BeginFrame.
    std::uint32_t m_uResizeDebounceFrames = 2;
  };

  // Offscreen 3D viewport (F2-02). Owns one Color+Depth SRenderTarget, handles deferred resize and
  // exposes the color texture to the UI as an opaque UiTextureId (no ImGui/Vulkan/Metal types).
  //
  // Lifecycle (single render thread, per frame):
  //   1. RequestResize(w, h)       - from UI code (any point of the frame); only stores the pending size.
  //   2. BeginFrame(device)        - applies the pending size BEFORE the graph is built: creates the new
  //                                  target, retires the old one via IRenderDevice::DestroyRenderTarget
  //                                  (backend defers kMaxFramesInFlight frames), bumps GetVersion().
  //   3. AddToRenderGraph(graph, fnRecord) - imports the target, registers the 3D pass.
  //   4. GetUiTextureId()          - consumed by ImGui::Image in the following UI build.
  // Shutdown(device) retires the target; the device drains it during its own shutdown/idle wait.
  class CViewport
  {
  public:
    using SConfig = SViewportConfig;

    // Called inside the 3D pass execute callback. Target size and aspect are provided so the caller
    // can update its camera (aspect = width / height) without touching the viewport internals.
    struct SPassInfo
    {
      int m_iWidth = 0;
      int m_iHeight = 0;
      float m_fAspect = 1.0f;
    };
    using RecordCallback = std::function<void(IRenderDevice &, const CRGPassContext &, const SPassInfo &)>;

    CViewport() = default;
    ~CViewport() = default;

    CViewport(const CViewport &) = delete;
    CViewport &operator=(const CViewport &) = delete;

    bool Initialize(IRenderDevice &oDevice, const SConfig &oConfig = {});
    void Shutdown(IRenderDevice &oDevice);

    // Stores the desired size (clamped). Cheap; safe to call every frame from ImGui layout code.
    void RequestResize(int iWidth, int iHeight) noexcept;

    // Applies a stable pending resize. Returns true if the target was recreated this call.
    bool BeginFrame(IRenderDevice &oDevice);

    // Registers the offscreen 3D pass: WriteColor(Clear) + WriteDepth(Clear, Reverse-Z) on the imported
    // target, leaving color in ShaderRead for the ImGui pass. Returns the color resource so the ImGui
    // pass (or any reader) can declare Read(color) and get the barrier from the graph.
    // Pass pOutDepth != nullptr and eDepthStoreOp = EStoreOp::Store when a follow-up pass (e.g.
    // CDebugLinePass) needs to depth-test against the viewport's Reverse-Z depth buffer.
    RGResourceHandle AddToRenderGraph(CRenderGraph &oGraph, RecordCallback fnRecord,
                                      const char *pPassName = "OffscreenViewport",
                                      EStoreOp eDepthStoreOp = EStoreOp::DontCare,
                                      RGResourceHandle *pOutDepth = nullptr);

    // Opaque ImGui texture token for the CURRENT target; kInvalidUiTextureId if not ready.
    [[nodiscard]] UiTextureId GetUiTextureId(IRenderDevice &oDevice) const;

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }
    [[nodiscard]] int GetWidth() const noexcept
    {
      return m_oTarget.m_iWidth;
    }
    [[nodiscard]] int GetHeight() const noexcept
    {
      return m_oTarget.m_iHeight;
    }
    [[nodiscard]] float GetAspect() const noexcept
    {
      return m_oTarget.m_iHeight > 0 ? static_cast<float>(m_oTarget.m_iWidth) / static_cast<float>(m_oTarget.m_iHeight)
                                     : 1.0f;
    }
    // Incremented on every target recreation; UI caches may compare it to refresh stored UiTextureIds.
    [[nodiscard]] std::uint32_t GetVersion() const noexcept
    {
      return m_uVersion;
    }
    [[nodiscard]] const SRenderTarget &GetTarget() const noexcept
    {
      return m_oTarget;
    }

  private:
    SConfig m_oConfig{};
    SRenderTarget m_oTarget{};
    int m_iPendingWidth = 0;
    int m_iPendingHeight = 0;
    std::uint32_t m_uStableFrames = 0;
    std::uint32_t m_uVersion = 0;
    bool m_bInitialized = false;
  };
} // namespace render
