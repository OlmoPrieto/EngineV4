#include "render/ImGuiPass.h"
#include "render/MaterialMeshDemo.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{
  // Minimal mock device that does NOT support ImGui backend hooks (default IRenderDevice behavior).
  class CUnsupportedImGuiDevice final : public render::IRenderDevice
  {
  public:
    bool Initialize(const render::WindowDesc &) override
    {
      return true;
    }
    void Shutdown() override
    {
    }
    bool BeginFrame(render::Color) override
    {
      return true;
    }
    void EndFrame() override
    {
    }
    void DrawTriangle() override
    {
    }
    bool WindowShouldClose() const override
    {
      return false;
    }
    void PollEvents() override
    {
    }
    void DrawRect(render::Rect, render::Color, float, float) override
    {
    }
    void DrawLine(render::Vec2, render::Vec2, float, render::Color) override
    {
    }
    void DrawTriangleFilled(render::Vec2, render::Vec2, render::Vec2, render::Color) override
    {
    }
    void DrawTexture(render::Texture, render::Rect, render::Rect, render::Color) override
    {
    }
    void DrawText(const char *, render::Vec2, float, render::Color) override
    {
    }
    render::Vec2 MeasureText(const char *, float) const override
    {
      return {};
    }
    render::Texture CreateTexture(const render::ImageData &) override
    {
      return {};
    }
    void DestroyTexture(render::Texture) override
    {
    }
    void PushScissor(render::Rect) override
    {
    }
    void PopScissor() override
    {
    }
    void SetBlendMode(render::BlendMode) override
    {
    }
    void *NativeWindow() const override
    {
      return nullptr;
    }
  };

  // Spy device forwarding to CHeadlessDevice while recording RenderGraph pass descriptors and ImGui draw calls.
  class CImGuiSpyDevice final : public render::IRenderDevice
  {
  public:
    CImGuiSpyDevice() : m_spInner(render::CreateHeadlessDevice())
    {
    }

    bool Initialize(const render::WindowDesc &oDesc) override
    {
      return m_spInner->Initialize(oDesc);
    }
    void Shutdown() override
    {
      m_spInner->Shutdown();
    }
    bool BeginFrame(render::Color oClear) override
    {
      return m_spInner->BeginFrame(oClear);
    }
    void EndFrame() override
    {
      m_spInner->EndFrame();
    }
    void DrawTriangle() override
    {
      m_spInner->DrawTriangle();
    }
    bool WindowShouldClose() const override
    {
      return m_spInner->WindowShouldClose();
    }
    void PollEvents() override
    {
      m_spInner->PollEvents();
    }
    int GetScreenWidth() const override
    {
      return m_spInner->GetScreenWidth();
    }
    int GetScreenHeight() const override
    {
      return m_spInner->GetScreenHeight();
    }
    void DrawRect(render::Rect oR, render::Color oC, float fRad, float fB) override
    {
      m_spInner->DrawRect(oR, oC, fRad, fB);
    }
    void DrawLine(render::Vec2 v2A, render::Vec2 v2B, float fT, render::Color oC) override
    {
      m_spInner->DrawLine(v2A, v2B, fT, oC);
    }
    void DrawTriangleFilled(render::Vec2 v2A, render::Vec2 v2B, render::Vec2 v2C, render::Color oC) override
    {
      m_spInner->DrawTriangleFilled(v2A, v2B, v2C, oC);
    }
    void DrawTexture(render::Texture oT, render::Rect oS, render::Rect oD, render::Color oC) override
    {
      m_spInner->DrawTexture(oT, oS, oD, oC);
    }
    void DrawText(const char *pT, render::Vec2 v2P, float fS, render::Color oC) override
    {
      m_spInner->DrawText(pT, v2P, fS, oC);
    }
    render::Vec2 MeasureText(const char *pT, float fS) const override
    {
      return m_spInner->MeasureText(pT, fS);
    }
    render::Texture CreateTexture(const render::ImageData &oImg) override
    {
      return m_spInner->CreateTexture(oImg);
    }
    render::Texture CreateTextureWithMips(const render::TextureUploadDesc &oDesc) override
    {
      return m_spInner->CreateTextureWithMips(oDesc);
    }
    void DestroyTexture(render::Texture oT) override
    {
      m_spInner->DestroyTexture(oT);
    }
    void PushScissor(render::Rect oR) override
    {
      m_spInner->PushScissor(oR);
    }
    void PopScissor() override
    {
      m_spInner->PopScissor();
    }
    void SetBlendMode(render::BlendMode eM) override
    {
      m_spInner->SetBlendMode(eM);
    }
    bool SupportsBindless() const override
    {
      return m_spInner->SupportsBindless();
    }
    std::uint32_t GetBindlessTextureCapacity() const override
    {
      return m_spInner->GetBindlessTextureCapacity();
    }
    std::uint32_t GetBindlessTextureIndex(render::Texture oT) const override
    {
      return m_spInner->GetBindlessTextureIndex(oT);
    }
    render::Buffer CreateBuffer(const render::BufferDesc &oDesc) override
    {
      return m_spInner->CreateBuffer(oDesc);
    }
    void DestroyBuffer(render::Buffer oB) override
    {
      m_spInner->DestroyBuffer(oB);
    }
    render::RingAllocation RingAllocate(render::Buffer oB, std::uint32_t uS, std::uint32_t uA) override
    {
      return m_spInner->RingAllocate(oB, uS, uA);
    }
    render::Shader LoadShader(const std::string &sV, const std::string &sF) override
    {
      return m_spInner->LoadShader(sV, sF);
    }
    render::Pipeline3D CreatePipeline3D(const render::PipelineDesc3D &oDesc) override
    {
      return m_spInner->CreatePipeline3D(oDesc);
    }
    bool BeginRenderGraphPass(const render::RGRenderPassDesc &oDesc) override
    {
      const bool bOk = m_spInner->BeginRenderGraphPass(oDesc);
      if (bOk)
        m_vctPassDescs.push_back(oDesc);
      return bOk;
    }
    void EndRenderGraphPass() override
    {
      m_spInner->EndRenderGraphPass();
    }
    bool InitializeImGuiBackend() override
    {
      const bool bOk = m_spInner->InitializeImGuiBackend();
      if (bOk)
        ++m_uInitCount;
      return bOk;
    }
    void ShutdownImGuiBackend() override
    {
      m_spInner->ShutdownImGuiBackend();
      ++m_uShutdownCount;
    }
    void BeginImGuiBackendFrame() override
    {
      m_spInner->BeginImGuiBackendFrame();
      ++m_uBeginFrameCount;
    }
    void RenderImGuiDrawData(void *pDrawData) override
    {
      m_spInner->RenderImGuiDrawData(pDrawData);
      if (pDrawData != nullptr)
        ++m_uRenderDrawDataCount;
    }
    void *NativeWindow() const override
    {
      return nullptr;
    }

    std::vector<render::RGRenderPassDesc> m_vctPassDescs;
    std::uint32_t m_uInitCount = 0u;
    std::uint32_t m_uShutdownCount = 0u;
    std::uint32_t m_uBeginFrameCount = 0u;
    std::uint32_t m_uRenderDrawDataCount = 0u;

  private:
    std::unique_ptr<render::IRenderDevice> m_spInner;
  };
} // namespace

TEST_CASE("CImGuiPass initializes with docking enabled and shuts down cleanly on headless device",
          "[render][imgui]")
{
  CImGuiSpyDevice oDevice;
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(oDevice.Initialize(oWin));

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oConfig{};
  oConfig.m_bEnableDocking = true;
  oConfig.m_bShowDemoWindow = true;
  oConfig.m_pIniFilename = "";

  REQUIRE(oImGuiPass.Initialize(oDevice, oConfig));
  CHECK(oImGuiPass.IsInitialized());
  CHECK(oImGuiPass.IsDockingEnabled());
  CHECK(oImGuiPass.GetShowDemoWindow());
  CHECK(oDevice.m_uInitCount == 1u);

  oImGuiPass.Shutdown(oDevice);
  CHECK_FALSE(oImGuiPass.IsInitialized());
  CHECK_FALSE(oImGuiPass.IsDockingEnabled());
  CHECK(oDevice.m_uShutdownCount == 1u);

  oDevice.Shutdown();
}

TEST_CASE("CImGuiPass fails gracefully when backend does not support ImGui", "[render][imgui]")
{
  CUnsupportedImGuiDevice oUnsupported;
  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oConfig{};
  oConfig.m_pIniFilename = "";

  CHECK_FALSE(oImGuiPass.Initialize(oUnsupported, oConfig));
  CHECK_FALSE(oImGuiPass.IsInitialized());
  CHECK(oImGuiPass.GetContext() == nullptr);
}

TEST_CASE("CImGuiPass executes as final RenderGraph pass preserving 3D color and omitting depth",
          "[render][imgui][render_graph]")
{
  CImGuiSpyDevice oDevice;
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(oDevice.Initialize(oWin));

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oConfig{};
  oConfig.m_bEnableDocking = true;
  oConfig.m_bShowDemoWindow = true;
  oConfig.m_pIniFilename = "";
  REQUIRE(oImGuiPass.Initialize(oDevice, oConfig));

  render::CRenderGraph oGraph;
  std::vector<std::string> vctExecutedPasses;

  REQUIRE(oDevice.BeginFrame({20, 24, 32, 255}));

  const render::RGResourceHandle hBackbuffer =
      oGraph.ImportBackbuffer("Backbuffer", render::EResourceState::Present, render::EResourceState::Present);
  const render::RGResourceHandle hDepth =
      oGraph.ImportDepthTexture("MainDepth", {}, render::EResourceState::Undefined, render::EResourceState::Undefined);

  const render::RGPassHandle hScenePass = oGraph.AddPass(
      "Scene3DPass",
      [hBackbuffer, hDepth](render::CRGPassBuilder &oBuilder) {
        oBuilder.WriteColor(hBackbuffer, render::ELoadOp::Clear, {20, 24, 32, 255}, render::EStoreOp::Store);
        oBuilder.WriteDepth(hDepth, render::ELoadOp::Clear, render::kReverseZClearDepth, render::EStoreOp::DontCare);
      },
      [&vctExecutedPasses](render::IRenderDevice &, const render::CRGPassContext &) {
        vctExecutedPasses.emplace_back("Scene3DPass");
      });

  REQUIRE(oImGuiPass.BeginFrame(oDevice, 1.0f / 60.0f));
  const render::RGPassHandle hImGuiPass = oImGuiPass.AddToRenderGraph(oGraph, hBackbuffer, "ImGuiPass");

  REQUIRE(oGraph.Compile());

  // 1. Deterministic topological order: Scene3DPass must execute strictly before ImGuiPass.
  const auto &vctOrder = oGraph.GetExecutionOrder();
  REQUIRE(vctOrder.size() == 2u);
  CHECK(vctOrder[0] == hScenePass.m_uIndex);
  CHECK(vctOrder[1] == hImGuiPass.m_uIndex);
  CHECK(std::strcmp(oGraph.GetPassName(vctOrder[0]), "Scene3DPass") == 0);
  CHECK(std::strcmp(oGraph.GetPassName(vctOrder[1]), "ImGuiPass") == 0);

  // 2. Render pass descriptors: 3D clears color+depth; ImGui loads color and does NOT attach depth.
  const render::RGRenderPassDesc oSceneDesc = oGraph.GetPassRenderDesc(hScenePass.m_uIndex);
  CHECK(oSceneDesc.m_bHasColor);
  CHECK(oSceneDesc.m_bUseBackbuffer);
  CHECK(oSceneDesc.m_eColorLoadOp == render::ELoadOp::Clear);
  CHECK(oSceneDesc.m_bHasDepth);

  const render::RGRenderPassDesc oImGuiDesc = oGraph.GetPassRenderDesc(hImGuiPass.m_uIndex);
  CHECK(oImGuiDesc.m_bHasColor);
  CHECK(oImGuiDesc.m_bUseBackbuffer);
  CHECK(oImGuiDesc.m_eColorLoadOp == render::ELoadOp::Load);
  CHECK(oImGuiDesc.m_eColorStoreOp == render::EStoreOp::Store);
  CHECK_FALSE(oImGuiDesc.m_bHasDepth);

  // 3. Barriers: WAW ColorAttachment -> ColorAttachment before ImGuiPass, ColorAttachment -> Present after.
  const auto &vctImGuiBarriers = oGraph.GetPassBarriers(hImGuiPass.m_uIndex);
  REQUIRE(vctImGuiBarriers.size() == 1u);
  CHECK(vctImGuiBarriers[0].m_hResource == hBackbuffer);
  CHECK(vctImGuiBarriers[0].m_eBefore == render::EResourceState::ColorAttachment);
  CHECK(vctImGuiBarriers[0].m_eAfter == render::EResourceState::ColorAttachment);

  const auto &vctFinalBarriers = oGraph.GetFinalBarriers();
  REQUIRE(vctFinalBarriers.size() == 1u);
  CHECK(vctFinalBarriers[0].m_hResource == hBackbuffer);
  CHECK(vctFinalBarriers[0].m_eBefore == render::EResourceState::ColorAttachment);
  CHECK(vctFinalBarriers[0].m_eAfter == render::EResourceState::Present);

  // 4. Execution: both passes run, ImGui submits draw data inside its color-load pass.
  REQUIRE(oGraph.Execute(oDevice));
  oDevice.EndFrame();

  REQUIRE(vctExecutedPasses.size() == 1u);
  CHECK(vctExecutedPasses[0] == "Scene3DPass");
  CHECK(oDevice.m_vctPassDescs.size() == 2u);
  CHECK(oDevice.m_vctPassDescs[0].m_eColorLoadOp == render::ELoadOp::Clear);
  CHECK(oDevice.m_vctPassDescs[0].m_bHasDepth);
  CHECK(oDevice.m_vctPassDescs[1].m_eColorLoadOp == render::ELoadOp::Load);
  CHECK_FALSE(oDevice.m_vctPassDescs[1].m_bHasDepth);
  CHECK(oDevice.m_uBeginFrameCount == 1u);
  CHECK(oDevice.m_uRenderDrawDataCount == 1u);
  CHECK(oImGuiPass.GetRenderedFrameCount() == 1u);
  CHECK_FALSE(oImGuiPass.IsFrameActive());

  oImGuiPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE("CMaterialMeshDemo renders 3D pass and ImGui demo window together without interference",
          "[render][imgui][demo]")
{
  const std::filesystem::path oTempRoot =
      std::filesystem::temp_directory_path() / "enginev4_f2_01_imgui_demo_test";
  std::error_code oEc;
  std::filesystem::remove_all(oTempRoot, oEc);
  std::filesystem::create_directories(oTempRoot / "meshes", oEc);
  std::filesystem::create_directories(oTempRoot / "materials", oEc);

  {
    std::ofstream oObj(oTempRoot / "meshes/tri.obj", std::ios::binary);
    oObj << "v 0.0 0.5 0.0\n"
            "v -0.5 -0.5 0.0\n"
            "v 0.5 -0.5 0.0\n"
            "vt 0.5 1.0\n"
            "vt 0.0 0.0\n"
            "vt 1.0 0.0\n"
            "vn 0.0 0.0 1.0\n"
            "f 1/1/1 2/2/1 3/3/1\n";
  }
  {
    std::ofstream oMat(oTempRoot / "materials/plain.mat", std::ios::binary);
    oMat << "{\n"
            "  \"version\": 1,\n"
            "  \"name\": \"PlainTest\",\n"
            "  \"albedoFactor\": [0.8, 0.5, 0.2, 1.0],\n"
            "  \"metallicFactor\": 0.1,\n"
            "  \"roughnessFactor\": 0.6\n"
            "}\n";
  }

  CImGuiSpyDevice oDevice;
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(oDevice.Initialize(oWin));

  render::CMaterialMeshDemo oDemo;
  std::string sError;
  REQUIRE(oDemo.Initialize(oDevice, render::Backend::Headless, oTempRoot.string(), "meshes/tri.obj",
                           "materials/plain.mat", &sError));

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oConfig{};
  oConfig.m_bEnableDocking = true;
  oConfig.m_bShowDemoWindow = true;
  oConfig.m_pIniFilename = "";
  REQUIRE(oImGuiPass.Initialize(oDevice, oConfig));

  for (int iFrame = 0; iFrame < 3; ++iFrame)
  {
    REQUIRE(oDevice.BeginFrame({20, 24, 32, 255}));
    REQUIRE(oDemo.RenderFrame(oDevice, 1.0f / 60.0f, &oImGuiPass));
    oDevice.EndFrame();
  }

  CHECK(oDemo.GetDrawCount() == 3u);
  CHECK(oImGuiPass.GetRenderedFrameCount() == 3u);
  CHECK(oDevice.m_uRenderDrawDataCount == 3u);

  const render::CRenderGraph &oGraph = oDemo.GetRenderGraph();
  REQUIRE(oGraph.GetExecutionOrder().size() == 2u);
  CHECK(std::strcmp(oGraph.GetPassName(oGraph.GetExecutionOrder()[0]), "MaterialMeshPass") == 0);
  CHECK(std::strcmp(oGraph.GetPassName(oGraph.GetExecutionOrder()[1]), "ImGuiPass") == 0);

  oImGuiPass.Shutdown(oDevice);
  oDemo.Shutdown(oDevice);
  oDevice.Shutdown();
  std::filesystem::remove_all(oTempRoot, oEc);
}
