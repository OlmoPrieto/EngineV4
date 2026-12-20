#include <catch2/catch_test_macros.hpp>

#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/Viewport.h"

#include <string>
#include <vector>

using render::CRenderGraph;
using render::CViewport;
using render::IRenderDevice;
using render::SRenderTarget;
using render::SRenderTargetDesc;

namespace
{
  std::unique_ptr<IRenderDevice> MakeDevice()
  {
    auto pDevice = render::CreateHeadlessDevice();
    render::WindowDesc oDesc{};
    oDesc.width = 640;
    oDesc.height = 480;
    REQUIRE(pDevice->Initialize(oDesc));
    return pDevice;
  }

  void RunFrames(IRenderDevice &oDevice, int iCount)
  {
    for (int iFrame = 0; iFrame < iCount; ++iFrame)
    {
      REQUIRE(oDevice.BeginFrame({0, 0, 0, 255}));
      oDevice.EndFrame();
    }
  }
} // namespace

TEST_CASE("Headless render target is created and destroyed deferred by kMaxFramesInFlight", "[viewport]")
{
  auto pDevice = MakeDevice();

  const SRenderTarget oTarget = pDevice->CreateRenderTarget({256, 128, "Test"});
  REQUIRE(oTarget);
  CHECK(oTarget.m_iWidth == 256);
  CHECK(oTarget.m_iHeight == 128);
  CHECK(pDevice->GetUiTextureId(oTarget.m_oColor.texture) != render::kInvalidUiTextureId);

  const std::uint32_t uBindless = pDevice->GetBindlessTextureIndex(oTarget.m_oColor.texture);
  REQUIRE(uBindless != render::kInvalidBindlessIndex);

  pDevice->DestroyRenderTarget(oTarget);
  pDevice->DestroyRenderTarget(oTarget); // Idempotent.

  // Still alive while frames that may reference it are in flight.
  CHECK(pDevice->GetBindlessTextureIndex(oTarget.m_oColor.texture) == uBindless);
  RunFrames(*pDevice, static_cast<int>(render::kMaxFramesInFlight) - 1);
  CHECK(pDevice->GetBindlessTextureIndex(oTarget.m_oColor.texture) == uBindless);
  RunFrames(*pDevice, 1);
  CHECK(pDevice->GetBindlessTextureIndex(oTarget.m_oColor.texture) == render::kInvalidBindlessIndex);
  CHECK(pDevice->GetUiTextureId(oTarget.m_oColor.texture) == render::kInvalidUiTextureId);

  pDevice->Shutdown();
}

TEST_CASE("Render target ids are invalid for zero-size handles", "[viewport]")
{
  auto pDevice = MakeDevice();
  const SRenderTarget oEmpty{};
  CHECK_FALSE(static_cast<bool>(oEmpty));
  pDevice->DestroyRenderTarget(oEmpty); // No-op.
  CHECK(pDevice->GetUiTextureId({}) == render::kInvalidUiTextureId);
  pDevice->Shutdown();
}

TEST_CASE("CRenderGraph::ImportRenderTarget emits ShaderRead <-> ColorAttachment barriers", "[viewport]")
{
  auto pDevice = MakeDevice();
  const SRenderTarget oTarget = pDevice->CreateRenderTarget({64, 64, "Test"});
  REQUIRE(oTarget);

  CRenderGraph oGraph;
  const CRenderGraph::SImportedRenderTarget oImported = oGraph.ImportRenderTarget("VP", oTarget);
  REQUIRE(oImported.m_hColor);
  REQUIRE(oImported.m_hDepth);

  const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer();
  const auto hColor = oImported.m_hColor;
  const auto hDepth = oImported.m_hDepth;
  oGraph.AddPass(
      "Offscreen",
      [hColor, hDepth](render::CRGPassBuilder &oBuilder) {
        oBuilder.WriteColor(hColor);
        oBuilder.WriteDepth(hDepth);
      },
      [](IRenderDevice &, const render::CRGPassContext &) {});
  oGraph.AddPass(
      "Ui",
      [hColor, hBackbuffer](render::CRGPassBuilder &oBuilder) {
        oBuilder.Read(hColor);
        oBuilder.WriteColor(hBackbuffer, render::ELoadOp::Load);
      },
      [](IRenderDevice &, const render::CRGPassContext &) {});

  REQUIRE(oGraph.Compile());
  REQUIRE(oGraph.GetExecutionOrder().size() == 2u);
  CHECK(std::string(oGraph.GetPassName(oGraph.GetExecutionOrder()[0])) == "Offscreen");

  const auto &vctFirst = oGraph.GetPassBarriers(oGraph.GetExecutionOrder()[0]);
  bool bColorToAttachment = false;
  for (const auto &oBarrier : vctFirst)
    if (oBarrier.m_hResource == hColor && oBarrier.m_eBefore == render::EResourceState::ShaderRead &&
        oBarrier.m_eAfter == render::EResourceState::ColorAttachment)
      bColorToAttachment = true;
  CHECK(bColorToAttachment);

  const auto &vctSecond = oGraph.GetPassBarriers(oGraph.GetExecutionOrder()[1]);
  bool bAttachmentToRead = false;
  for (const auto &oBarrier : vctSecond)
    if (oBarrier.m_hResource == hColor && oBarrier.m_eBefore == render::EResourceState::ColorAttachment &&
        oBarrier.m_eAfter == render::EResourceState::ShaderRead)
      bAttachmentToRead = true;
  CHECK(bAttachmentToRead);

  const render::RGRenderPassDesc oDesc = oGraph.GetPassRenderDesc(oGraph.GetExecutionOrder()[0]);
  CHECK(oDesc.m_bHasColor);
  CHECK(oDesc.m_bHasDepth);
  CHECK_FALSE(oDesc.m_bUseBackbuffer);
  CHECK(oDesc.m_oDepthTarget.id == oTarget.m_oDepth.id);

  CHECK_FALSE(oGraph.ImportRenderTarget("Invalid", SRenderTarget{}).m_hColor);
  pDevice->Shutdown();
}

TEST_CASE("CViewport debounces resize, recreates the target and bumps the version", "[viewport]")
{
  auto pDevice = MakeDevice();

  CViewport oViewport;
  CViewport::SConfig oConfig{};
  oConfig.m_iInitialWidth = 200;
  oConfig.m_iInitialHeight = 100;
  oConfig.m_iMinSize = 16;
  oConfig.m_iMaxSize = 1024;
  oConfig.m_uResizeDebounceFrames = 2;
  REQUIRE(oViewport.Initialize(*pDevice, oConfig));
  CHECK(oViewport.GetWidth() == 200);
  CHECK(oViewport.GetHeight() == 100);
  CHECK(oViewport.GetAspect() == 2.0f);
  const std::uint32_t uVersion0 = oViewport.GetVersion();
  const render::Texture oOldColor = oViewport.GetTarget().m_oColor.texture;
  CHECK(oViewport.GetUiTextureId(*pDevice) != render::kInvalidUiTextureId);

  // Same size: no rebuild.
  oViewport.RequestResize(200, 100);
  CHECK_FALSE(oViewport.BeginFrame(*pDevice));

  // New size must stay stable for the debounce window.
  oViewport.RequestResize(5000, 4);
  CHECK_FALSE(oViewport.BeginFrame(*pDevice));
  CHECK_FALSE(oViewport.BeginFrame(*pDevice));
  CHECK(oViewport.BeginFrame(*pDevice));
  CHECK(oViewport.GetWidth() == 1024); // Clamped.
  CHECK(oViewport.GetHeight() == 16);
  CHECK(oViewport.GetVersion() == uVersion0 + 1u);
  CHECK(oViewport.GetTarget().m_oColor.texture.id != oOldColor.id);

  // The old target is retired, not destroyed immediately (frames in flight may still use it).
  CHECK(pDevice->GetBindlessTextureIndex(oOldColor) != render::kInvalidBindlessIndex);
  RunFrames(*pDevice, static_cast<int>(render::kMaxFramesInFlight));
  CHECK(pDevice->GetBindlessTextureIndex(oOldColor) == render::kInvalidBindlessIndex);

  // Pass registration: only the offscreen pass is added and the aspect reaches the callback.
  CRenderGraph oGraph;
  float fSeenAspect = 0.0f;
  const render::RGResourceHandle hColor = oViewport.AddToRenderGraph(
      oGraph, [&fSeenAspect](IRenderDevice &, const render::CRGPassContext &, const CViewport::SPassInfo &oInfo) {
        fSeenAspect = oInfo.m_fAspect;
      });
  CHECK(hColor);
  REQUIRE(oGraph.Compile());
  REQUIRE(pDevice->BeginFrame({0, 0, 0, 255}));
  REQUIRE(oGraph.Execute(*pDevice));
  pDevice->EndFrame();
  CHECK(oGraph.GetPassCount() == 1u);
  CHECK(fSeenAspect == 64.0f);

  oViewport.Shutdown(*pDevice);
  CHECK_FALSE(oViewport.IsInitialized());
  CHECK(oViewport.GetUiTextureId(*pDevice) == render::kInvalidUiTextureId);
  pDevice->Shutdown();
}
