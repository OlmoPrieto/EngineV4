#include "render/ImGuiPass.h"

#ifndef ENGINEV4_ENABLE_IMGUI
#define ENGINEV4_ENABLE_IMGUI 1
#endif

#if ENGINEV4_ENABLE_IMGUI
#include "imgui.h"
#endif

#include <utility>

namespace render
{
#if ENGINEV4_ENABLE_IMGUI
  namespace
  {
    void UpdateNullTextures(ImDrawData *pDrawData)
    {
      if (!pDrawData || !pDrawData->Textures)
        return;
      for (ImTextureData *pTex : *pDrawData->Textures)
      {
        if (!pTex || pTex->Status == ImTextureStatus_OK)
          continue;
        if (pTex->Status == ImTextureStatus_WantCreate || pTex->Status == ImTextureStatus_WantUpdates)
        {
          pTex->SetStatus(ImTextureStatus_OK);
        }
        else if (pTex->Status == ImTextureStatus_WantDestroy)
        {
          pTex->SetTexID(ImTextureID_Invalid);
          pTex->SetStatus(ImTextureStatus_Destroyed);
        }
      }
    }
  } // namespace

  bool CImGuiPass::Initialize(IRenderDevice &oDevice, const SImGuiPassConfig &oConfig)
  {
    if (m_bInitialized)
      Shutdown(oDevice);

    IMGUI_CHECKVERSION();
    m_pContext = ImGui::CreateContext();
    if (!m_pContext)
      return false;

    ImGui::SetCurrentContext(m_pContext);
    ImGuiIO &oIo = ImGui::GetIO();
#ifdef __APPLE__
    oIo.ConfigMacOSXBehaviors = true;
#endif
    if (oConfig.m_bEnableDocking)
      oIo.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    if (oConfig.m_bEnableKeyboardNav)
      oIo.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (oConfig.m_pIniFilename != nullptr)
      oIo.IniFilename = (oConfig.m_pIniFilename[0] != '\0') ? oConfig.m_pIniFilename : nullptr;

    if (oConfig.m_bApplyDarkTheme)
      ImGui::StyleColorsDark();

    if (!oDevice.InitializeImGuiBackend())
    {
      ImGui::DestroyContext(m_pContext);
      m_pContext = nullptr;
      return false;
    }

    // Headless devices succeed InitializeImGuiBackend() without registering a GPU renderer backend.
    // Enable Dear ImGui's texture/vtx-offset flags so NewFrame/Render work cleanly without a GPU.
    m_bNullRendererMode = (oIo.BackendRendererName == nullptr);
    if (m_bNullRendererMode)
    {
      oIo.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
      oIo.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    }

    m_bShowDemoWindow = oConfig.m_bShowDemoWindow;
    m_uRenderedFrames = 0u;
    m_bFrameActive = false;
    m_bInitialized = true;
    return true;
  }

  void CImGuiPass::Shutdown(IRenderDevice &oDevice)
  {
    if (!m_bInitialized || !m_pContext)
      return;

    ImGui::SetCurrentContext(m_pContext);
    if (m_bFrameActive)
    {
      ImGui::EndFrame();
      m_bFrameActive = false;
    }

    oDevice.WaitIdle();
    oDevice.ShutdownImGuiBackend();
    ImGui::DestroyContext(m_pContext);

    m_pContext = nullptr;
    m_bNullRendererMode = false;
    m_bInitialized = false;
  }

  bool CImGuiPass::BeginFrame(IRenderDevice &oDevice, float fDeltaSeconds)
  {
    if (!m_bInitialized || !m_pContext || m_bFrameActive)
      return false;

    ImGui::SetCurrentContext(m_pContext);
    oDevice.BeginImGuiBackendFrame();

    ImGuiIO &oIo = ImGui::GetIO();
    if (oIo.DisplaySize.x <= 0.0f || oIo.DisplaySize.y <= 0.0f)
    {
      const int iWidth = oDevice.GetScreenWidth();
      const int iHeight = oDevice.GetScreenHeight();
      oIo.DisplaySize = ImVec2(iWidth > 0 ? static_cast<float>(iWidth) : 1280.0f,
                               iHeight > 0 ? static_cast<float>(iHeight) : 720.0f);
    }
    if (fDeltaSeconds > 0.0f && (m_bNullRendererMode || oIo.DeltaTime <= 0.0f))
      oIo.DeltaTime = fDeltaSeconds;
    else if (oIo.DeltaTime <= 0.0f)
      oIo.DeltaTime = 1.0f / 60.0f;

    ImGui::NewFrame();
    m_bFrameActive = true;

    if (m_bShowDemoWindow)
      ImGui::ShowDemoWindow(&m_bShowDemoWindow);
    if (m_fnUiCallback)
      m_fnUiCallback();

    return true;
  }

  void CImGuiPass::EndFrameIfUnused()
  {
    if (!m_bInitialized || !m_pContext || !m_bFrameActive)
      return;

    ImGui::SetCurrentContext(m_pContext);
    ImGui::EndFrame();
    m_bFrameActive = false;
  }

  RGPassHandle CImGuiPass::AddToRenderGraph(CRenderGraph &oGraph,
                                            RGResourceHandle hBackbuffer,
                                            const char *pPassName,
                                            RGResourceHandle hSampledColor)
  {
    return oGraph.AddPass(
        pPassName ? pPassName : "ImGuiPass",
        [hBackbuffer, hSampledColor](CRGPassBuilder &oBuilder) {
          if (hSampledColor)
            oBuilder.Read(hSampledColor, EResourceState::ShaderRead);
          // Load existing color from the 3D pass and omit depth so ImGui never interferes with 3D depth state.
          oBuilder.WriteColor(hBackbuffer, ELoadOp::Load, Color{0, 0, 0, 255}, EStoreOp::Store);
        },
        [this](IRenderDevice &oDev, const CRGPassContext &) {
          RenderCurrentFrame(oDev);
        });
  }

  void CImGuiPass::SetUiCallback(UiCallback fnCallback)
  {
    m_fnUiCallback = std::move(fnCallback);
  }

  bool CImGuiPass::IsDockingEnabled() const noexcept
  {
    if (!m_bInitialized || !m_pContext)
      return false;
    ImGui::SetCurrentContext(m_pContext);
    return (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_DockingEnable) != 0;
  }

  bool CImGuiPass::WantCaptureMouse() const noexcept
  {
    if (!m_bInitialized || !m_pContext)
      return false;
    ImGui::SetCurrentContext(m_pContext);
    return ImGui::GetIO().WantCaptureMouse;
  }

  bool CImGuiPass::WantCaptureKeyboard() const noexcept
  {
    if (!m_bInitialized || !m_pContext)
      return false;
    ImGui::SetCurrentContext(m_pContext);
    const ImGuiIO &rIo = ImGui::GetIO();
    return rIo.WantCaptureKeyboard || rIo.WantTextInput;
  }

  void CImGuiPass::RenderCurrentFrame(IRenderDevice &oDevice)
  {
    if (!m_bInitialized || !m_pContext || !m_bFrameActive)
      return;

    ImGui::SetCurrentContext(m_pContext);
    ImGui::Render();
    ImDrawData *pDrawData = ImGui::GetDrawData();
    if (pDrawData)
    {
      if (m_bNullRendererMode)
        UpdateNullTextures(pDrawData);
      oDevice.RenderImGuiDrawData(pDrawData);
      ++m_uRenderedFrames;
    }
    m_bFrameActive = false;
  }
#else
  bool CImGuiPass::Initialize(IRenderDevice &oDevice, const SImGuiPassConfig &oConfig)
  {
    (void)oDevice;
    (void)oConfig;
    return false;
  }

  void CImGuiPass::Shutdown(IRenderDevice &oDevice)
  {
    (void)oDevice;
    m_pContext = nullptr;
    m_bNullRendererMode = false;
    m_bFrameActive = false;
    m_bInitialized = false;
  }

  bool CImGuiPass::BeginFrame(IRenderDevice &oDevice, float fDeltaSeconds)
  {
    (void)oDevice;
    (void)fDeltaSeconds;
    return false;
  }

  void CImGuiPass::EndFrameIfUnused()
  {
    m_bFrameActive = false;
  }

  RGPassHandle CImGuiPass::AddToRenderGraph(CRenderGraph &oGraph,
                                            RGResourceHandle hBackbuffer,
                                            const char *pPassName,
                                            RGResourceHandle hSampledColor)
  {
    (void)oGraph;
    (void)hBackbuffer;
    (void)pPassName;
    (void)hSampledColor;
    return {};
  }

  void CImGuiPass::SetUiCallback(UiCallback fnCallback)
  {
    m_fnUiCallback = std::move(fnCallback);
  }

  bool CImGuiPass::IsDockingEnabled() const noexcept
  {
    return false;
  }

  bool CImGuiPass::WantCaptureMouse() const noexcept
  {
    return false;
  }

  bool CImGuiPass::WantCaptureKeyboard() const noexcept
  {
    return false;
  }

  void CImGuiPass::RenderCurrentFrame(IRenderDevice &oDevice)
  {
    (void)oDevice;
    m_bFrameActive = false;
  }
#endif
} // namespace render
