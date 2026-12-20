#pragma once

#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstdint>
#include <functional>

struct ImGuiContext;

namespace render
{
  struct SImGuiPassConfig
  {
    bool m_bEnableDocking = true;
    bool m_bEnableKeyboardNav = true;
    bool m_bShowDemoWindow = false;
    bool m_bApplyDarkTheme = true;
    // nullptr keeps ImGui default ("imgui.ini"); "" disables .ini disk I/O (recommended for headless tests).
    const char *m_pIniFilename = nullptr;
  };

  // Dear ImGui RenderGraph pass controller (F2-01).
  // Owns the ImGuiContext lifetime, delegates platform/GPU backend operations through IRenderDevice,
  // and registers a final backbuffer color-load pass (no depth attachment) in CRenderGraph.
  class CImGuiPass
  {
  public:
    using UiCallback = std::function<void()>;

    CImGuiPass() = default;
    ~CImGuiPass() = default;

    CImGuiPass(const CImGuiPass &) = delete;
    CImGuiPass &operator=(const CImGuiPass &) = delete;

    bool Initialize(IRenderDevice &oDevice, const SImGuiPassConfig &oConfig = {});
    void Shutdown(IRenderDevice &oDevice);

    // Starts a new Dear ImGui frame (backend NewFrame + ImGui::NewFrame).
    // If m_bShowDemoWindow is true, submits ImGui::ShowDemoWindow automatically.
    bool BeginFrame(IRenderDevice &oDevice, float fDeltaSeconds = 0.0f);

    // Finalizes an active frame without rendering if the RenderGraph did not execute this frame.
    void EndFrameIfUnused();

    // Registers ImGui as a graphics pass on hBackbuffer with ELoadOp::Load and no depth attachment,
    // ensuring it runs after any prior 3D pass writing to hBackbuffer without clearing or altering depth.
    // Optional hSampledColor (e.g. the offscreen viewport color) is declared as a Read so the graph emits
    // the ColorAttachment -> ShaderRead barrier before the ImGui draw.
    RGPassHandle AddToRenderGraph(CRenderGraph &oGraph,
                                  RGResourceHandle hBackbuffer,
                                  const char *pPassName = "ImGuiPass",
                                  RGResourceHandle hSampledColor = {});

    // Optional callback invoked inside BeginFrame right after ImGui::NewFrame().
    void SetUiCallback(UiCallback fnCallback);

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    [[nodiscard]] bool IsFrameActive() const noexcept
    {
      return m_bFrameActive;
    }

    [[nodiscard]] bool IsDockingEnabled() const noexcept;
    [[nodiscard]] bool WantCaptureMouse() const noexcept;
    [[nodiscard]] bool WantCaptureKeyboard() const noexcept;

    void SetShowDemoWindow(bool bShow) noexcept
    {
      m_bShowDemoWindow = bShow;
    }

    [[nodiscard]] bool GetShowDemoWindow() const noexcept
    {
      return m_bShowDemoWindow;
    }

    [[nodiscard]] std::uint64_t GetRenderedFrameCount() const noexcept
    {
      return m_uRenderedFrames;
    }

    [[nodiscard]] ImGuiContext *GetContext() const noexcept
    {
      return m_pContext;
    }

  private:
    void RenderCurrentFrame(IRenderDevice &oDevice);

    ImGuiContext *m_pContext = nullptr;
    UiCallback m_fnUiCallback;
    std::uint64_t m_uRenderedFrames = 0u;
    bool m_bInitialized = false;
    bool m_bFrameActive = false;
    bool m_bShowDemoWindow = false;
    bool m_bNullRendererMode = false;
  };
} // namespace render
