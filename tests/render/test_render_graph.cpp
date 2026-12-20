#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "render/CubeOrbitDemo.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cmath>
#include <string>
#include <vector>

using render::Backend;
using render::CCubeOrbitDemo;
using render::Color;
using render::COrbitCamera;
using render::CRenderGraph;
using render::CRGPassBuilder;
using render::CRGPassContext;
using render::ELoadOp;
using render::EResourceState;
using render::EStoreOp;
using render::ETextureFormat;
using render::IRenderDevice;
using render::kReverseZClearDepth;
using render::RGBarrierDesc;
using render::RGCompiledBarrier;
using render::RGPassHandle;
using render::RGRenderPassDesc;
using render::RGResourceHandle;
using render::RGTextureDesc;

namespace
{
  // Lightweight recording device wrapping the HeadlessDevice contract to inspect barriers & passes.
  class CRecordingDevice final : public IRenderDevice
  {
  public:
    bool Initialize(const render::WindowDesc &) override
    {
      return true;
    }
    void Shutdown() override
    {
    }
    bool BeginFrame(Color) override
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
    void DrawRect(render::Rect, Color, float, float) override
    {
    }
    void DrawLine(render::Vec2, render::Vec2, float, Color) override
    {
    }
    void DrawTriangleFilled(render::Vec2, render::Vec2, render::Vec2, Color) override
    {
    }
    void DrawTexture(render::Texture, render::Rect, render::Rect, Color) override
    {
    }
    void DrawText(const char *, render::Vec2, float, Color) override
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
    render::RenderTexture CreateRenderTexture(int iWidth, int iHeight) override
    {
      const std::uint64_t uId = ++m_uNextId;
      ++m_uCreatedRenderTextures;
      return {uId, {uId, iWidth, iHeight, render::kInvalidBindlessIndex}};
    }
    void DestroyRenderTexture(render::RenderTexture oTarget) override
    {
      if (oTarget)
        ++m_uDestroyedRenderTextures;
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
    void EmitRenderGraphBarriers(const RGBarrierDesc *pBarriers, std::uint32_t uCount) override
    {
      for (std::uint32_t uIdx = 0; uIdx < uCount; ++uIdx)
        m_vctBarriers.push_back(pBarriers[uIdx]);
    }
    bool BeginRenderGraphPass(const RGRenderPassDesc &oDesc) override
    {
      m_vctPasses.push_back(oDesc);
      ++m_uActivePassDepth;
      return true;
    }
    void EndRenderGraphPass() override
    {
      if (m_uActivePassDepth > 0)
        --m_uActivePassDepth;
      ++m_uEndedPasses;
    }
    void *NativeWindow() const override
    {
      return nullptr;
    }

    std::vector<RGBarrierDesc> m_vctBarriers;
    std::vector<RGRenderPassDesc> m_vctPasses;
    std::uint32_t m_uCreatedRenderTextures = 0;
    std::uint32_t m_uDestroyedRenderTextures = 0;
    std::uint32_t m_uActivePassDepth = 0;
    std::uint32_t m_uEndedPasses = 0;

  private:
    std::uint64_t m_uNextId = 0;
  };
} // namespace

TEST_CASE("RenderGraph topological sort orders reverse-registered chain", "[render][rendergraph]")
{
  CRenderGraph oGraph;
  const RGResourceHandle hShadow = oGraph.CreateTransientTexture({"ShadowMap", 1024, 1024, ETextureFormat::D32Float});
  const RGResourceHandle hScene = oGraph.CreateTransientTexture({"SceneColor", 1280, 720, ETextureFormat::RGBA8Unorm});
  const RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");

  std::vector<std::string> vctExecuted;

  // Register passes in reverse dependency order: PostProcess -> MainPBR -> ShadowPass.
  const RGPassHandle hPost = oGraph.AddPass(
      "PostProcess",
      [hScene, hBackbuffer](CRGPassBuilder &oBuilder) {
        oBuilder.Read(hScene, EResourceState::ShaderRead);
        oBuilder.WriteColor(hBackbuffer, ELoadOp::Clear);
      },
      [&vctExecuted](IRenderDevice &, const CRGPassContext &) { vctExecuted.push_back("PostProcess"); });

  const RGPassHandle hMain = oGraph.AddPass(
      "MainPBR",
      [hShadow, hScene](CRGPassBuilder &oBuilder) {
        oBuilder.Read(hShadow, EResourceState::ShaderRead);
        oBuilder.WriteColor(hScene, ELoadOp::Clear);
      },
      [&vctExecuted](IRenderDevice &, const CRGPassContext &) { vctExecuted.push_back("MainPBR"); });

  const RGPassHandle hShadowPass = oGraph.AddPass(
      "ShadowPass",
      [hShadow](CRGPassBuilder &oBuilder) { oBuilder.WriteDepth(hShadow, ELoadOp::Clear, kReverseZClearDepth); },
      [&vctExecuted](IRenderDevice &, const CRGPassContext &) { vctExecuted.push_back("ShadowPass"); });

  REQUIRE(oGraph.Compile());
  const auto &vctOrder = oGraph.GetExecutionOrder();
  REQUIRE(vctOrder.size() == 3);
  REQUIRE(vctOrder[0] == hShadowPass.m_uIndex);
  REQUIRE(vctOrder[1] == hMain.m_uIndex);
  REQUIRE(vctOrder[2] == hPost.m_uIndex);

  CRecordingDevice oDevice;
  REQUIRE(oGraph.Execute(oDevice));
  REQUIRE(vctExecuted == std::vector<std::string>{"ShadowPass", "MainPBR", "PostProcess"});
  REQUIRE(oDevice.m_uActivePassDepth == 0);
  REQUIRE(oDevice.m_uEndedPasses == 3);

  // Verify automatic barriers:
  // ShadowPass: ShadowMap Undefined -> DepthAttachment
  const auto &vctShadowBarriers = oGraph.GetPassBarriers(hShadowPass.m_uIndex);
  REQUIRE(vctShadowBarriers.size() == 1);
  REQUIRE(vctShadowBarriers[0].m_hResource == hShadow);
  REQUIRE(vctShadowBarriers[0].m_eBefore == EResourceState::Undefined);
  REQUIRE(vctShadowBarriers[0].m_eAfter == EResourceState::DepthAttachment);

  // MainPBR: ShadowMap DepthAttachment -> ShaderRead, SceneColor Undefined -> ColorAttachment
  const auto &vctMainBarriers = oGraph.GetPassBarriers(hMain.m_uIndex);
  REQUIRE(vctMainBarriers.size() == 2);
  REQUIRE(vctMainBarriers[0].m_hResource == hShadow);
  REQUIRE(vctMainBarriers[0].m_eBefore == EResourceState::DepthAttachment);
  REQUIRE(vctMainBarriers[0].m_eAfter == EResourceState::ShaderRead);
  REQUIRE(vctMainBarriers[1].m_hResource == hScene);
  REQUIRE(vctMainBarriers[1].m_eBefore == EResourceState::Undefined);
  REQUIRE(vctMainBarriers[1].m_eAfter == EResourceState::ColorAttachment);

  // PostProcess: SceneColor ColorAttachment -> ShaderRead, Backbuffer Present -> ColorAttachment
  const auto &vctPostBarriers = oGraph.GetPassBarriers(hPost.m_uIndex);
  REQUIRE(vctPostBarriers.size() == 2);
  REQUIRE(vctPostBarriers[0].m_hResource == hScene);
  REQUIRE(vctPostBarriers[0].m_eBefore == EResourceState::ColorAttachment);
  REQUIRE(vctPostBarriers[0].m_eAfter == EResourceState::ShaderRead);
  REQUIRE(vctPostBarriers[1].m_hResource == hBackbuffer);
  REQUIRE(vctPostBarriers[1].m_eBefore == EResourceState::Present);
  REQUIRE(vctPostBarriers[1].m_eAfter == EResourceState::ColorAttachment);

  // Final barrier: Backbuffer ColorAttachment -> Present
  const auto &vctFinalBarriers = oGraph.GetFinalBarriers();
  REQUIRE(vctFinalBarriers.size() == 1);
  REQUIRE(vctFinalBarriers[0].m_hResource == hBackbuffer);
  REQUIRE(vctFinalBarriers[0].m_eBefore == EResourceState::ColorAttachment);
  REQUIRE(vctFinalBarriers[0].m_eAfter == EResourceState::Present);

  oGraph.ReleaseTransientResources(oDevice);
  REQUIRE(oDevice.m_uCreatedRenderTextures == 1);
  REQUIRE(oDevice.m_uDestroyedRenderTextures == 1);
}

TEST_CASE("RenderGraph topological sort handles diamond DAG deterministically", "[render][rendergraph]")
{
  CRenderGraph oGraph;
  const RGResourceHandle hA = oGraph.CreateTransientTexture({"A", 64, 64, ETextureFormat::RGBA8Unorm});
  const RGResourceHandle hB = oGraph.CreateTransientTexture({"B", 64, 64, ETextureFormat::RGBA8Unorm});
  const RGResourceHandle hC = oGraph.CreateTransientTexture({"C", 64, 64, ETextureFormat::RGBA8Unorm});
  const RGResourceHandle hOut = oGraph.ImportBackbuffer("Out");

  const RGPassHandle hPassD = oGraph.AddPass(
      "D",
      [hB, hC, hOut](CRGPassBuilder &oBuilder) {
        oBuilder.Read(hB);
        oBuilder.Read(hC);
        oBuilder.WriteColor(hOut);
      },
      nullptr);

  const RGPassHandle hPassB = oGraph.AddPass(
      "B",
      [hA, hB](CRGPassBuilder &oBuilder) {
        oBuilder.Read(hA);
        oBuilder.WriteColor(hB);
      },
      nullptr);

  const RGPassHandle hPassC = oGraph.AddPass(
      "C",
      [hA, hC](CRGPassBuilder &oBuilder) {
        oBuilder.Read(hA);
        oBuilder.WriteColor(hC);
      },
      nullptr);

  const RGPassHandle hPassA = oGraph.AddPass(
      "A", [hA](CRGPassBuilder &oBuilder) { oBuilder.WriteColor(hA); }, nullptr);

  REQUIRE(oGraph.Compile());
  const auto &vctOrder = oGraph.GetExecutionOrder();
  REQUIRE(vctOrder.size() == 4);
  REQUIRE(vctOrder[0] == hPassA.m_uIndex);
  // B was declared before C, so deterministic tie-breaking places B before C.
  REQUIRE(vctOrder[1] == hPassB.m_uIndex);
  REQUIRE(vctOrder[2] == hPassC.m_uIndex);
  REQUIRE(vctOrder[3] == hPassD.m_uIndex);

  std::uint32_t uFirst = 0, uLast = 0;
  REQUIRE(oGraph.GetResourceLifetime(hA, uFirst, uLast));
  REQUIRE(uFirst == 0);
  REQUIRE(uLast == 2);
}

TEST_CASE("RenderGraph detects dependency cycles and refuses to execute", "[render][rendergraph]")
{
  CRenderGraph oGraph;
  const RGResourceHandle hR1 = oGraph.CreateTransientTexture({"R1", 32, 32, ETextureFormat::RGBA8Unorm});
  const RGResourceHandle hR2 = oGraph.CreateTransientTexture({"R2", 32, 32, ETextureFormat::RGBA8Unorm});

  oGraph.AddPass(
      "PassA",
      [hR1, hR2](CRGPassBuilder &oBuilder) {
        oBuilder.Read(hR2);
        oBuilder.WriteColor(hR1);
      },
      nullptr);

  oGraph.AddPass(
      "PassB",
      [hR1, hR2](CRGPassBuilder &oBuilder) {
        oBuilder.Read(hR1);
        oBuilder.WriteColor(hR2);
      },
      nullptr);

  REQUIRE_FALSE(oGraph.Compile());
  REQUIRE_FALSE(oGraph.IsCompiled());

  CRecordingDevice oDevice;
  REQUIRE_FALSE(oGraph.Execute(oDevice));
}

TEST_CASE("RenderGraph preserves WAW and WAR ordering and caches transient targets", "[render][rendergraph]")
{
  CRenderGraph oGraph;
  CRecordingDevice oDevice;

  for (int iFrame = 0; iFrame < 2; ++iFrame)
  {
    oGraph.Reset();
    const RGResourceHandle hColor = oGraph.CreateTransientTexture({"Color", 256, 256, ETextureFormat::RGBA8Unorm});
    const RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");

    const RGPassHandle hP0 = oGraph.AddPass(
        "Write0", [hColor](CRGPassBuilder &oBuilder) { oBuilder.WriteColor(hColor, ELoadOp::Clear); }, nullptr);
    const RGPassHandle hP1 = oGraph.AddPass(
        "Read1",
        [hColor, hBackbuffer](CRGPassBuilder &oBuilder) {
          oBuilder.Read(hColor, EResourceState::ShaderRead);
          oBuilder.WriteColor(hBackbuffer, ELoadOp::Clear);
        },
        nullptr);
    const RGPassHandle hP2 = oGraph.AddPass(
        "Write2", [hColor](CRGPassBuilder &oBuilder) { oBuilder.WriteColor(hColor, ELoadOp::Load); }, nullptr);

    REQUIRE(oGraph.Compile());
    const auto &vctOrder = oGraph.GetExecutionOrder();
    REQUIRE(vctOrder == std::vector<std::uint32_t>{hP0.m_uIndex, hP1.m_uIndex, hP2.m_uIndex});
    REQUIRE(oGraph.Execute(oDevice));
  }

  // Transient 256x256 texture should be created once and reused on frame 2.
  REQUIRE(oDevice.m_uCreatedRenderTextures == 1);
  oGraph.ReleaseTransientResources(oDevice);
  REQUIRE(oDevice.m_uDestroyedRenderTextures == 1);
}

TEST_CASE("CubeOrbitDemo renders 3D cube with orbital camera through RenderGraph", "[render][rendergraph][cube]")
{
  auto pDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(pDevice->Initialize(oWin));

  CCubeOrbitDemo oDemo;
  REQUIRE(oDemo.Initialize(*pDevice, Backend::Headless));

  const float fInitialYaw = oDemo.GetCamera().GetYaw();
  const core::math::Vec3 v3Eye0 = oDemo.GetCamera().GetEyePosition();
  const float fDist0 = std::sqrt(v3Eye0.m_fX * v3Eye0.m_fX + v3Eye0.m_fY * v3Eye0.m_fY + v3Eye0.m_fZ * v3Eye0.m_fZ);
  REQUIRE(fDist0 == Catch::Approx(oDemo.GetCamera().GetDistance()).margin(1e-4f));

  for (int iFrame = 0; iFrame < 3; ++iFrame)
  {
    REQUIRE(pDevice->BeginFrame(Color{24, 28, 38, 255}));
    REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f));
    pDevice->EndFrame();
  }

  REQUIRE(oDemo.GetDrawCount() == 3);
  REQUIRE(oDemo.GetCamera().GetYaw() > fInitialYaw);
  REQUIRE(oDemo.GetRenderGraph().IsCompiled());
  REQUIRE(oDemo.GetRenderGraph().GetPassCount() == 1);
  REQUIRE(std::string(oDemo.GetRenderGraph().GetPassName(0)) == "Main3DCubePass");

  const RGRenderPassDesc oPassDesc = oDemo.GetRenderGraph().GetPassRenderDesc(0);
  REQUIRE(oPassDesc.m_bHasColor);
  REQUIRE(oPassDesc.m_bUseBackbuffer);
  REQUIRE(oPassDesc.m_eColorLoadOp == ELoadOp::Clear);
  REQUIRE(oPassDesc.m_bHasDepth);
  REQUIRE(oPassDesc.m_eDepthLoadOp == ELoadOp::Clear);
  REQUIRE(oPassDesc.m_fClearDepth == Catch::Approx(kReverseZClearDepth));

  oDemo.Shutdown(*pDevice);
  pDevice->Shutdown();
}

TEST_CASE("OrbitCamera keeps auto-orbiting when mouse and keyboard input are blocked", "[render][rendergraph][cube]")
{
  auto pDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 640;
  oWin.height = 480;
  REQUIRE(pDevice->Initialize(oWin));

  COrbitCamera oCamera;
  const float fInitialYaw = oCamera.GetYaw();
  oCamera.Update(0.05f, *pDevice, false, false);
  REQUIRE(oCamera.GetYaw() > fInitialYaw);

  pDevice->Shutdown();
}
