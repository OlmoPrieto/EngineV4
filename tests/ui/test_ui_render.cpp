#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "ui/UiFontAsset.h"
#include "ui/UiLayout.h"
#include "ui/UiRenderPass.h"

#include "assets/AssetManager.h"
#include "ui/UiTypes.h"

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{

struct SRecordedDraw
{
  render::Pipeline3D m_oPipeline{};
  render::DrawDesc m_oDraw{};
  ui::SGpuUiPushConstants m_oPush{};
  bool m_bHasPush = false;
};

class CSpyUiRenderDevice final : public render::IRenderDevice
{
public:
  CSpyUiRenderDevice()
    : m_spInner(render::CreateHeadlessDevice())
  {
  }

  bool Initialize(const render::WindowDesc& _roDesc) override
  {
    return m_spInner->Initialize(_roDesc);
  }
  void Shutdown() override
  {
    m_spInner->Shutdown();
  }
  bool BeginFrame(render::Color _oClear) override
  {
    return m_spInner->BeginFrame(_oClear);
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
  void DrawRect(render::Rect _oR, render::Color _oC, float _fRad, float _fB) override
  {
    m_spInner->DrawRect(_oR, _oC, _fRad, _fB);
  }
  void DrawLine(render::Vec2 _vA, render::Vec2 _vB, float _fT, render::Color _oC) override
  {
    m_spInner->DrawLine(_vA, _vB, _fT, _oC);
  }
  void DrawTriangleFilled(render::Vec2 _vA, render::Vec2 _vB, render::Vec2 _vC, render::Color _oC) override
  {
    m_spInner->DrawTriangleFilled(_vA, _vB, _vC, _oC);
  }
  void DrawTexture(render::Texture _oT, render::Rect _oS, render::Rect _oD, render::Color _oC) override
  {
    m_spInner->DrawTexture(_oT, _oS, _oD, _oC);
  }
  void DrawText(const char* _pT, render::Vec2 _vP, float _fS, render::Color _oC) override
  {
    m_spInner->DrawText(_pT, _vP, _fS, _oC);
  }
  render::Vec2 MeasureText(const char* _pT, float _fS) const override
  {
    return m_spInner->MeasureText(_pT, _fS);
  }
  render::Texture CreateTexture(const render::ImageData& _roImg) override
  {
    return m_spInner->CreateTexture(_roImg);
  }
  render::Texture CreateTextureWithMips(const render::TextureUploadDesc& _roDesc) override
  {
    return m_spInner->CreateTextureWithMips(_roDesc);
  }
  render::RenderTexture CreateRenderTexture(int _iW, int _iH) override
  {
    return m_spInner->CreateRenderTexture(_iW, _iH);
  }
  void DestroyRenderTexture(render::RenderTexture _oRt) override
  {
    m_spInner->DestroyRenderTexture(_oRt);
  }
  void DestroyTexture(render::Texture _oTex) override
  {
    m_spInner->DestroyTexture(_oTex);
  }
  void PushScissor(render::Rect _oR) override
  {
    m_spInner->PushScissor(_oR);
  }
  void PopScissor() override
  {
    m_spInner->PopScissor();
  }
  void SetBlendMode(render::BlendMode _eMode) override
  {
    m_spInner->SetBlendMode(_eMode);
  }
  render::Shader LoadShader(const std::string& _rsV, const std::string& _rsF) override
  {
    m_vctLoadedShaders.emplace_back(_rsV, _rsF);
    return m_spInner->LoadShader(_rsV, _rsF);
  }
  void DestroyShader(render::Shader _oS) override
  {
    m_spInner->DestroyShader(_oS);
  }
  render::Buffer CreateBuffer(const render::BufferDesc& _roDesc) override
  {
    m_vctCreatedBuffers.push_back(_roDesc);
    return m_spInner->CreateBuffer(_roDesc);
  }
  void DestroyBuffer(render::Buffer _oBuf) override
  {
    m_spInner->DestroyBuffer(_oBuf);
  }
  render::RingAllocation RingAllocate(
      render::Buffer _oBuf,
      std::uint32_t _uSize,
      std::uint32_t _uAlignment) override
  {
    ++m_uRingAllocateCount;
    return m_spInner->RingAllocate(_oBuf, _uSize, _uAlignment);
  }
  render::Pipeline3D CreatePipeline3D(const render::PipelineDesc3D& _roDesc) override
  {
    m_vctCreatedPipelines.push_back(_roDesc);
    return m_spInner->CreatePipeline3D(_roDesc);
  }
  void DestroyPipeline3D(render::Pipeline3D _oPipe) override
  {
    m_spInner->DestroyPipeline3D(_oPipe);
  }
  void BindPipeline3D(render::Pipeline3D _oPipe) override
  {
    m_oCurrentPipeline = _oPipe;
    m_spInner->BindPipeline3D(_oPipe);
  }
  void BindStorageBuffer(std::uint32_t _uSlot, const render::BufferRange& _roRange) override
  {
    m_vctBoundStorageSlots.push_back(_uSlot);
    m_spInner->BindStorageBuffer(_uSlot, _roRange);
  }
  void BindTexture3D(std::uint32_t _uSlot, render::Texture _oTex) override
  {
    m_spInner->BindTexture3D(_uSlot, _oTex);
  }
  void SetPushConstants(const void* _pData, std::uint32_t _uSize) override
  {
    if ((_pData != nullptr) && (_uSize == sizeof(ui::SGpuUiPushConstants)))
    {
      std::memcpy(&m_oLastPush, _pData, sizeof(ui::SGpuUiPushConstants));
      m_bHasLastPush = true;
    }
    m_spInner->SetPushConstants(_pData, _uSize);
  }
  void Draw(const render::DrawDesc& _roDesc) override
  {
    SRecordedDraw oRec{};
    oRec.m_oPipeline = m_oCurrentPipeline;
    oRec.m_oDraw = _roDesc;
    oRec.m_oPush = m_oLastPush;
    oRec.m_bHasPush = m_bHasLastPush;
    m_vctDraws.push_back(oRec);
    m_spInner->Draw(_roDesc);
  }
  bool SupportsBindless() const override
  {
    return m_spInner->SupportsBindless();
  }
  std::uint32_t GetBindlessTextureCapacity() const override
  {
    return m_spInner->GetBindlessTextureCapacity();
  }
  std::uint32_t GetBindlessTextureIndex(render::Texture _oTex) const override
  {
    return m_spInner->GetBindlessTextureIndex(_oTex);
  }
  void EmitRenderGraphBarriers(const render::RGBarrierDesc* _pB, std::uint32_t _uC) override
  {
    m_spInner->EmitRenderGraphBarriers(_pB, _uC);
  }
  bool BeginRenderGraphPass(const render::RGRenderPassDesc& _roDesc) override
  {
    ++m_uRenderGraphPassesBegun;
    return m_spInner->BeginRenderGraphPass(_roDesc);
  }
  void EndRenderGraphPass() override
  {
    m_spInner->EndRenderGraphPass();
  }
  void* NativeWindow() const override
  {
    return m_spInner->NativeWindow();
  }

  std::unique_ptr<render::IRenderDevice> m_spInner;
  std::vector<std::pair<std::string, std::string>> m_vctLoadedShaders;
  std::vector<render::BufferDesc> m_vctCreatedBuffers;
  std::vector<render::PipelineDesc3D> m_vctCreatedPipelines;
  std::vector<std::uint32_t> m_vctBoundStorageSlots;
  std::vector<SRecordedDraw> m_vctDraws;
  render::Pipeline3D m_oCurrentPipeline{};
  ui::SGpuUiPushConstants m_oLastPush{};
  bool m_bHasLastPush = false;
  uint32_t m_uRingAllocateCount = 0u;
  uint32_t m_uRenderGraphPassesBegun = 0u;
};

[[nodiscard]] std::string ReadTextFileToString(const std::filesystem::path& _roPath)
{
  std::ifstream oFile(_roPath, std::ios::in | std::ios::binary);
  if (!oFile.is_open())
  {
    return {};
  }
  std::ostringstream oStream;
  oStream << oFile.rdbuf();
  return oStream.str();
}

} // namespace

TEST_CASE("F7-04a: Safe Area insets combine mobile hardware insets and console TV overscan", "[ui][layout]")
{
  // Mobile notch + home indicator (1920x1080)
  const render::SafeAreaInsets oMobileInsets{44.0f, 34.0f, 44.0f, 20.0f};
  const ui::SUiSafeAreaConfig oMobileSafe = ui::SUiSafeAreaConfig::FromRenderInsets(oMobileInsets, 0.0f);
  const ui::SUiRect oMobileRect = ui::ComputeSafeAreaRect(1920.0f, 1080.0f, oMobileSafe);
  REQUIRE(oMobileRect.m_fX == Catch::Approx(44.0f));
  REQUIRE(oMobileRect.m_fY == Catch::Approx(34.0f));
  REQUIRE(oMobileRect.m_fWidth == Catch::Approx(1920.0f - 88.0f));
  REQUIRE(oMobileRect.m_fHeight == Catch::Approx(1080.0f - 54.0f));

  // Console TV 5% overscan overrides smaller hardware insets
  const ui::SUiSafeAreaConfig oConsoleSafe = ui::SUiSafeAreaConfig::FromRenderInsets(oMobileInsets, 0.05f);
  const ui::SUiRect oConsoleRect = ui::ComputeSafeAreaRect(1920.0f, 1080.0f, oConsoleSafe);
  REQUIRE(oConsoleRect.m_fX == Catch::Approx(96.0f));
  REQUIRE(oConsoleRect.m_fY == Catch::Approx(54.0f));
  REQUIRE(oConsoleRect.m_fWidth == Catch::Approx(1920.0f - 192.0f));
  REQUIRE(oConsoleRect.m_fHeight == Catch::Approx(1080.0f - 108.0f));
}

TEST_CASE("F7-04a: ResolveAnchoredRect handles all anchor presets, margins, and offsets", "[ui][layout]")
{
  const ui::SUiRect oParent{100.0f, 50.0f, 800.0f, 600.0f};
  const core::math::Vec2 v2Size(200.0f, 100.0f);
  const ui::SUiMargins oMargins = ui::SUiMargins::Symmetric(20.0f, 10.0f);

  const ui::SUiRect oTopLeft = ui::ResolveAnchoredRect(oParent, ui::EUiAnchor::TopLeft, v2Size, {5.0f, -3.0f}, oMargins);
  REQUIRE(oTopLeft.m_fX == Catch::Approx(125.0f));
  REQUIRE(oTopLeft.m_fY == Catch::Approx(57.0f));
  REQUIRE(oTopLeft.m_fWidth == Catch::Approx(200.0f));
  REQUIRE(oTopLeft.m_fHeight == Catch::Approx(100.0f));

  const ui::SUiRect oCenter = ui::ResolveAnchoredRect(oParent, ui::EUiAnchor::Center, v2Size, {}, oMargins);
  REQUIRE(oCenter.m_fX == Catch::Approx(120.0f + (760.0f - 200.0f) * 0.5f));
  REQUIRE(oCenter.m_fY == Catch::Approx(60.0f + (580.0f - 100.0f) * 0.5f));

  const ui::SUiRect oBottomRight = ui::ResolveAnchoredRect(oParent, ui::EUiAnchor::BottomRight, v2Size, {}, oMargins);
  REQUIRE(oBottomRight.m_fX == Catch::Approx(120.0f + 760.0f - 200.0f));
  REQUIRE(oBottomRight.m_fY == Catch::Approx(60.0f + 580.0f - 100.0f));

  const ui::SUiRect oStretchTop = ui::ResolveAnchoredRect(oParent, ui::EUiAnchor::StretchTop, v2Size, {}, oMargins);
  REQUIRE(oStretchTop.m_fX == Catch::Approx(120.0f));
  REQUIRE(oStretchTop.m_fY == Catch::Approx(60.0f));
  REQUIRE(oStretchTop.m_fWidth == Catch::Approx(760.0f));
  REQUIRE(oStretchTop.m_fHeight == Catch::Approx(100.0f));

  const ui::SUiRect oStretchFill = ui::ResolveAnchoredRect(oParent, ui::EUiAnchor::StretchFill, v2Size, {}, oMargins);
  REQUIRE(oStretchFill.m_fX == Catch::Approx(120.0f));
  REQUIRE(oStretchFill.m_fY == Catch::Approx(60.0f));
  REQUIRE(oStretchFill.m_fWidth == Catch::Approx(760.0f));
  REQUIRE(oStretchFill.m_fHeight == Catch::Approx(580.0f));
}

TEST_CASE("F7-04a: CUiLayoutContext builds H/V containers, clips, and Screen/World canvas slices", "[ui][layout]")
{
  ui::CUiLayoutContext oLayout;
  oLayout.Reserve(1024u, 32u, 4u);

  const ui::CUiFontAsset oFont = ui::CUiFontAsset::CreateBuiltinAsciiSdfFont();
  oLayout.SetDefaultFont(&oFont);

  const ui::SUiSafeAreaConfig oSafeArea{40.0f, 20.0f, 40.0f, 20.0f, 0.0f, 0.0f};
  oLayout.BeginFrame(1280.0f, 720.0f, oSafeArea, 1.0f);

  REQUIRE(oLayout.GetSafeAreaRect().m_fX == Catch::Approx(40.0f));
  REQUIRE(oLayout.GetSafeAreaRect().m_fWidth == Catch::Approx(1200.0f));

  // Vertical container with background panel
  ui::SUiContainerDesc oVBox{};
  oVBox.m_eAxis = ui::EUiContainerAxis::Vertical;
  oVBox.m_eAnchor = ui::EUiAnchor::TopLeft;
  oVBox.m_v2Size = core::math::Vec2(300.0f, 200.0f);
  oVBox.m_oPadding = ui::SUiMargins::Uniform(10.0f);
  oVBox.m_fItemSpacingPx = 8.0f;
  oVBox.m_bDrawBackground = true;

  REQUIRE(oLayout.BeginContainer(oVBox));
  const ui::SUiRect oSlot0 = oLayout.AllocateSlot(core::math::Vec2(0.0f, 36.0f)); // auto width = 280
  const ui::SUiRect oSlot1 = oLayout.AllocateSlot(core::math::Vec2(120.0f, 40.0f), ui::SUiMargins{4.0f, 2.0f, 0.0f, 0.0f});
  REQUIRE(oSlot0.m_fX == Catch::Approx(50.0f));
  REQUIRE(oSlot0.m_fY == Catch::Approx(30.0f));
  REQUIRE(oSlot0.m_fWidth == Catch::Approx(280.0f));
  REQUIRE(oSlot0.m_fHeight == Catch::Approx(36.0f));

  REQUIRE(oSlot1.m_fX == Catch::Approx(54.0f));
  REQUIRE(oSlot1.m_fY == Catch::Approx(30.0f + 36.0f + 8.0f + 2.0f));
  REQUIRE(oSlot1.m_fWidth == Catch::Approx(120.0f));
  REQUIRE(oSlot1.m_fHeight == Catch::Approx(40.0f));

  // Scissor clip + progress bar + text
  REQUIRE(oLayout.PushClipRect(ui::SUiRect{50.0f, 30.0f, 200.0f, 100.0f}));
  oLayout.DrawProgressBar(oSlot0, 0.5f, ui::SUiPanelStyle{}, render::Color{40, 220, 120, 255});
  const uint32_t uGlyphQuads = oLayout.DrawTextUtf8(oSlot1, "HP 50%", ui::SUiTextStyle{});
  REQUIRE(uGlyphQuads == 5u); // 'H','P','5','0','%' (space has no quad)
  oLayout.PopClipRect();
  oLayout.EndContainer();

  // Horizontal container
  ui::SUiContainerDesc oHBox{};
  oHBox.m_eAxis = ui::EUiContainerAxis::Horizontal;
  oHBox.m_eAnchor = ui::EUiAnchor::BottomLeft;
  oHBox.m_v2Size = core::math::Vec2(400.0f, 60.0f);
  oHBox.m_oPadding = ui::SUiMargins::Uniform(6.0f);
  oHBox.m_fItemSpacingPx = 10.0f;

  REQUIRE(oLayout.BeginContainer(oHBox));
  const ui::SUiRect oH0 = oLayout.AllocateSlot(core::math::Vec2(80.0f, 0.0f)); // auto height = 48
  const ui::SUiRect oH1 = oLayout.AllocateSlot(core::math::Vec2(90.0f, 30.0f));
  REQUIRE(oH0.m_fHeight == Catch::Approx(48.0f));
  REQUIRE(oH1.m_fX == Catch::Approx(oH0.m_fX + 80.0f + 10.0f));
  oLayout.EndContainer();

  // Switch to a 3D World-Space canvas
  ui::SUiWorldCanvasDesc oWorldDesc{};
  oWorldDesc.m_v3WorldCenter = core::math::Vec3(0.0f, 1.6f, -2.0f);
  oWorldDesc.m_fWorldWidthMeters = 1.6f;
  oWorldDesc.m_fWorldHeightMeters = 0.9f;
  oWorldDesc.m_fVirtualWidth = 800.0f;
  oWorldDesc.m_fVirtualHeight = 450.0f;

  constexpr ui::UiCanvasId kWorldCanvasId = 7u;
  REQUIRE(oLayout.BeginWorldCanvas(kWorldCanvasId, oWorldDesc));
  oLayout.DrawPanel(ui::SUiRect{10.0f, 10.0f, 200.0f, 80.0f}, ui::SUiPanelStyle{});
  oLayout.RegisterInteractiveWidget(ui::SUiInteractiveWidgetRecord{
      ui::HashUiWidgetId("world_btn"),
      ui::kScreenSpaceCanvasId,
      ui::SUiRect{10.0f, 10.0f, 200.0f, 80.0f}});
  oLayout.EndFrame();

  REQUIRE(oLayout.GetCanvasSlices().size() == 2u);
  const ui::SUiCanvasDrawSlice* pScreenSlice = oLayout.FindCanvasSlice(ui::kScreenSpaceCanvasId);
  const ui::SUiCanvasDrawSlice* pWorldSlice = oLayout.FindCanvasSlice(kWorldCanvasId);
  REQUIRE(pScreenSlice != nullptr);
  REQUIRE(pWorldSlice != nullptr);
  REQUIRE(pScreenSlice->m_eProjectionMode == ui::EUiProjectionMode::ScreenSpace2D);
  REQUIRE(pScreenSlice->m_uQuadCount == 1u + 2u + 5u); // VBox bg + progress track/fill + 5 glyphs
  REQUIRE(pWorldSlice->m_eProjectionMode == ui::EUiProjectionMode::WorldSpace3D);
  REQUIRE(pWorldSlice->m_uQuadCount == 1u);

  // Verify interactive widget auto-captured the active world canvas ID
  REQUIRE(oLayout.GetInteractiveWidgets().size() == 1u);
  REQUIRE(oLayout.GetInteractiveWidgets()[0].m_uCanvasId == kWorldCanvasId);

  // Verify clip rect was recorded on progress bar quad
  const ui::SGpuUiQuad& roClippedQuad = oLayout.GetQuads()[1];
  REQUIRE(roClippedQuad.m_afClipRect[0] == Catch::Approx(50.0f));
  REQUIRE(roClippedQuad.m_afClipRect[1] == Catch::Approx(30.0f));
  REQUIRE(roClippedQuad.m_afClipRect[2] == Catch::Approx(250.0f));
  REQUIRE(roClippedQuad.m_afClipRect[3] == Catch::Approx(130.0f));
}

TEST_CASE("F7-04a: World-Space canvas matrix and raycast intersection round-trip accurately", "[ui][world]")
{
  ui::SUiWorldCanvasDesc oCanvas{};
  oCanvas.m_v3WorldCenter = core::math::Vec3(1.0f, 2.0f, -3.0f);
  oCanvas.m_qWorldRotation = core::math::Quat::FromAxisAngle(
      core::math::Vec3(0.0f, 1.0f, 0.0f),
      core::math::Radians(30.0f));
  oCanvas.m_fWorldWidthMeters = 2.0f;
  oCanvas.m_fWorldHeightMeters = 1.0f;
  oCanvas.m_fVirtualWidth = 1000.0f;
  oCanvas.m_fVirtualHeight = 500.0f;
  oCanvas.m_bDoubleSided = false;

  const core::math::Mat4 m4CanvasToWorld = oCanvas.BuildCanvasToWorldMatrix();

  // Center of virtual canvas maps to m_v3WorldCenter
  const core::math::Vec3 v3MappedCenter = m4CanvasToWorld.TransformPoint(core::math::Vec3(500.0f, 250.0f, 0.0f));
  REQUIRE(v3MappedCenter.m_fX == Catch::Approx(1.0f).margin(1e-4f));
  REQUIRE(v3MappedCenter.m_fY == Catch::Approx(2.0f).margin(1e-4f));
  REQUIRE(v3MappedCenter.m_fZ == Catch::Approx(-3.0f).margin(1e-4f));

  // Shoot a front-facing ray at a known virtual point (250, 125)
  const core::math::Vec3 v3TargetWorld = m4CanvasToWorld.TransformPoint(core::math::Vec3(250.0f, 125.0f, 0.0f));
  const core::math::Vec3 v3Origin(1.0f, 2.0f, 0.0f);
  const core::math::Vec3 v3Dir = core::math::Normalize(v3TargetWorld - v3Origin);

  const ui::SUiWorldRayHit oHit = ui::IntersectRayWithWorldCanvas(v3Origin, v3Dir, oCanvas, 10.0f);
  REQUIRE(oHit.m_bHit);
  REQUIRE(oHit.m_v2CanvasPosition.m_fX == Catch::Approx(250.0f).margin(1e-2f));
  REQUIRE(oHit.m_v2CanvasPosition.m_fY == Catch::Approx(125.0f).margin(1e-2f));
  REQUIRE(oHit.m_v3WorldHitPoint.m_fX == Catch::Approx(v3TargetWorld.m_fX).margin(1e-4f));
  REQUIRE(oHit.m_v3WorldHitPoint.m_fY == Catch::Approx(v3TargetWorld.m_fY).margin(1e-4f));
  REQUIRE(oHit.m_v3WorldHitPoint.m_fZ == Catch::Approx(v3TargetWorld.m_fZ).margin(1e-4f));

  // Back-facing ray misses when m_bDoubleSided == false, hits when true
  const core::math::Vec3 v3BackOrigin(1.0f, 2.0f, -6.0f);
  const core::math::Vec3 v3BackDir = core::math::Normalize(v3TargetWorld - v3BackOrigin);
  REQUIRE_FALSE(ui::IntersectRayWithWorldCanvas(v3BackOrigin, v3BackDir, oCanvas, 10.0f).m_bHit);

  oCanvas.m_bDoubleSided = true;
  REQUIRE(ui::IntersectRayWithWorldCanvas(v3BackOrigin, v3BackDir, oCanvas, 10.0f).m_bHit);
}

TEST_CASE("F7-04a: CUiFontAsset built-in SDF atlas, JSON v1 round-trip, msdf-atlas-gen import, and CAssetManager", "[ui][font]")
{
  // 1. Built-in procedural ASCII SDF font
  std::vector<uint8_t> vctAtlas;
  uint32_t uW = 0u;
  uint32_t uH = 0u;
  const ui::CUiFontAsset oBuiltin = ui::CUiFontAsset::CreateBuiltinAsciiSdfFont(&vctAtlas, &uW, &uH);

  REQUIRE(oBuiltin.IsValid());
  REQUIRE(oBuiltin.m_eAtlasKind == ui::EUiFontAtlasKind::Sdf);
  REQUIRE(oBuiltin.m_vctGlyphs.size() == 95u);
  REQUIRE(uW == 256u);
  REQUIRE(uH == 128u);
  REQUIRE(vctAtlas.size() == static_cast<size_t>(uW) * static_cast<size_t>(uH) * 4u);

  // Check SDF atlas contains both interior (>128) and exterior (<128) samples
  bool bHasInside = false;
  bool bHasOutside = false;
  for (size_t uIdx = 0u; uIdx < vctAtlas.size(); uIdx += 4u)
  {
    if (vctAtlas[uIdx] > 140u)
    {
      bHasInside = true;
    }
    if (vctAtlas[uIdx] < 110u)
    {
      bHasOutside = true;
    }
  }
  REQUIRE(bHasInside);
  REQUIRE(bHasOutside);

  REQUIRE(oBuiltin.FindGlyph(static_cast<uint32_t>('A')) != nullptr);
  REQUIRE(oBuiltin.FindGlyph(static_cast<uint32_t>('A'))->m_bHasQuad);
  REQUIRE(oBuiltin.FindGlyph(static_cast<uint32_t>(' ')) != nullptr);
  REQUIRE_FALSE(oBuiltin.FindGlyph(static_cast<uint32_t>(' '))->m_bHasQuad);
  // Unknown Unicode falls back to '?'
  const ui::SUiGlyphMetrics* pFallback = oBuiltin.FindGlyph(0x2603u);
  REQUIRE(pFallback != nullptr);
  REQUIRE(pFallback->m_uCodepoint == static_cast<uint32_t>('?'));

  const ui::SUiTextMeasureResult oMeasured = oBuiltin.MeasureTextUtf8("Hello\nWorld!", 20.0f);
  REQUIRE(oMeasured.m_uLineCount == 2u);
  REQUIRE(oMeasured.m_uVisibleGlyphCount == 11u);
  REQUIRE(oMeasured.m_v2Size.m_fX > 0.0f);
  REQUIRE(oMeasured.m_v2Size.m_fY == Catch::Approx(2.0f * oBuiltin.m_fLineHeightEm * 20.0f));

  // 2. EngineV4 .font JSON v1 round-trip with kerning and Unicode glyph
  ui::CUiFontAsset oCustom = oBuiltin;
  oCustom.m_sFontName = "TestMsdfFont";
  oCustom.m_eAtlasKind = ui::EUiFontAtlasKind::Msdf;
  oCustom.m_sAtlasTexturePath = "fonts/test_msdf.png";
  oCustom.m_vctKerningPairs.push_back(ui::SUiKerningPair{static_cast<uint32_t>('A'), static_cast<uint32_t>('V'), -0.08f});
  ui::SUiGlyphMetrics oUnicodeGlyph{};
  oUnicodeGlyph.m_uCodepoint = 0x00F1u; // 'ñ'
  oUnicodeGlyph.m_fAdvanceEm = 0.65f;
  oUnicodeGlyph.m_fAtlasU0 = 0.1f;
  oUnicodeGlyph.m_fAtlasV0 = 0.1f;
  oUnicodeGlyph.m_fAtlasU1 = 0.2f;
  oUnicodeGlyph.m_fAtlasV1 = 0.2f;
  oUnicodeGlyph.m_bHasQuad = true;
  oCustom.m_vctGlyphs.push_back(oUnicodeGlyph);
  oCustom.FinalizeLookupTables();

  std::string sSerialized;
  std::string sError;
  REQUIRE(ui::CUiFontLoader::SerializeToJsonString(oCustom, sSerialized, false, &sError));

  ui::CUiFontAsset oLoaded;
  REQUIRE(ui::CUiFontLoader::LoadFromJsonString(sSerialized, oLoaded, &sError));
  REQUIRE(oLoaded.m_sFontName == "TestMsdfFont");
  REQUIRE(oLoaded.m_eAtlasKind == ui::EUiFontAtlasKind::Msdf);
  REQUIRE(oLoaded.GetKerningEm(static_cast<uint32_t>('A'), static_cast<uint32_t>('V')) == Catch::Approx(-0.08f));
  REQUIRE(oLoaded.FindGlyph(0x00F1u) != nullptr);
  REQUIRE(oLoaded.FindGlyph(0x00F1u)->m_uCodepoint == 0x00F1u);

  // 3. msdf-atlas-gen JSON format compatibility
  const char* pMsdfGenJson = R"({
    "atlas": { "type": "msdf", "distanceRange": 6.0, "size": 48.0, "width": 512, "height": 512, "yOrigin": "bottom" },
    "metrics": { "emSize": 1.0, "lineHeight": 1.2, "ascender": 0.9, "descender": -0.3 },
    "glyphs": [
      { "unicode": 65, "advance": 0.72, "planeBounds": { "left": 0.0, "bottom": 0.0, "right": 0.7, "top": 0.75 },
        "atlasBounds": { "left": 64.0, "bottom": 128.0, "right": 128.0, "top": 256.0 } }
    ],
    "kerning": [
      { "unicode1": 65, "unicode2": 84, "advance": -0.06 }
    ]
  })";
  ui::CUiFontAsset oMsdfGenFont;
  REQUIRE(ui::CUiFontLoader::LoadFromJsonString(pMsdfGenJson, oMsdfGenFont, &sError));
  REQUIRE(oMsdfGenFont.m_eAtlasKind == ui::EUiFontAtlasKind::Msdf);
  REQUIRE(oMsdfGenFont.m_fDistanceRangePx == Catch::Approx(6.0f));
  const ui::SUiGlyphMetrics* pGlyphA = oMsdfGenFont.FindGlyph(65u);
  REQUIRE(pGlyphA != nullptr);
  REQUIRE(pGlyphA->m_bHasQuad);
  REQUIRE(pGlyphA->m_fAtlasU0 == Catch::Approx(64.0f / 512.0f));
  REQUIRE(pGlyphA->m_fAtlasV0 == Catch::Approx(1.0f - 256.0f / 512.0f));
  REQUIRE(oMsdfGenFont.GetKerningEm(65u, 84u) == Catch::Approx(-0.06f));

  // 4. CAssetManager integration via CUiFontLoader
  const std::filesystem::path oTempDir = std::filesystem::temp_directory_path() / "enginev4_f7_04a_font_test";
  std::filesystem::create_directories(oTempDir);
  const std::filesystem::path oFontPath = oTempDir / "hud.font";
  REQUIRE(ui::CUiFontLoader::SaveToFile(oFontPath.string(), oCustom, true, &sError));

  assets::CAssetManager oAssets;
  oAssets.SetAssetRoot(oTempDir.string());
  REQUIRE(oAssets.RegisterLoader<ui::CUiFontAsset>(".font", std::make_unique<ui::CUiFontLoader>()));

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::Success;
  const scene::UiFontHandle hFont = oAssets.Load<ui::CUiFontAsset>("hud.font", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hFont.IsValid());
  const ui::CUiFontAsset* pManagedFont = oAssets.Get(hFont);
  REQUIRE(pManagedFont != nullptr);
  REQUIRE(pManagedFont->m_sFontName == "TestMsdfFont");

  oAssets.Unload(hFont);
  std::error_code oEc;
  std::filesystem::remove_all(oTempDir, oEc);
}

TEST_CASE("F7-04a: CUiRenderPass pre-warms 4 Vertex-Pulling PSOs and executes Screen/World passes in CRenderGraph", "[ui][render]")
{
  CSpyUiRenderDevice oDevice;
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(oDevice.Initialize(oWin));

  ui::CUiRenderPass oUiPass;
  ui::SUiRenderPassConfig oConfig{};
  oConfig.m_uMaxQuadsPerFrame = 512u;
  oConfig.m_uMaxCanvasesPerFrame = 8u;

  std::string sError;
  REQUIRE(oUiPass.Initialize(oDevice, render::Backend::Vulkan, oConfig, &sError));
  REQUIRE(oUiPass.IsInitialized());
  REQUIRE(oUiPass.GetFallbackWhiteTexture().id != 0u);
  REQUIRE(oUiPass.GetBuiltinFallbackFont().IsValid());

  // Verify Vulkan shader paths
  REQUIRE(oDevice.m_vctLoadedShaders.size() == 1u);
  REQUIRE(oDevice.m_vctLoadedShaders[0].first == "shaders/ui_quad.vert.spv");
  REQUIRE(oDevice.m_vctLoadedShaders[0].second == "shaders/ui_quad.frag.spv");

  // Verify all 4 pre-warmed Vertex-Pulling PSOs
  REQUIRE(oDevice.m_vctCreatedPipelines.size() == 4u);
  for (const render::PipelineDesc3D& roPipe : oDevice.m_vctCreatedPipelines)
  {
    REQUIRE(roPipe.vertexStride == 0u);
    REQUIRE(roPipe.attributeCount == 0u);
    REQUIRE(roPipe.raster.blend == render::BlendMode::Alpha);
    REQUIRE_FALSE(roPipe.depth.write);
  }
  // 0: Screen-Space Overlay (no depth)
  REQUIRE(oDevice.m_vctCreatedPipelines[0].depth.format == render::DepthFormat::None);
  REQUIRE_FALSE(oDevice.m_vctCreatedPipelines[0].depth.test);
  REQUIRE(oDevice.m_vctCreatedPipelines[0].raster.cull == render::CullMode::None);
  // 1: World-Space Reverse-Z Depth + Back Cull
  REQUIRE(oDevice.m_vctCreatedPipelines[1].depth.format == render::DepthFormat::D32Float);
  REQUIRE(oDevice.m_vctCreatedPipelines[1].depth.test);
  REQUIRE(oDevice.m_vctCreatedPipelines[1].depth.compare == render::CompareOp::GreaterOrEqual);
  REQUIRE(oDevice.m_vctCreatedPipelines[1].raster.cull == render::CullMode::Back);
  // 2: World-Space Reverse-Z Depth + Double Sided
  REQUIRE(oDevice.m_vctCreatedPipelines[2].depth.test);
  REQUIRE(oDevice.m_vctCreatedPipelines[2].raster.cull == render::CullMode::None);
  // 3: World-Space No Depth
  REQUIRE_FALSE(oDevice.m_vctCreatedPipelines[3].depth.test);

  // Verify Ring SSBO creation
  REQUIRE(oDevice.m_vctCreatedBuffers.size() == 1u);
  REQUIRE(oDevice.m_vctCreatedBuffers[0].usage == render::BufferUsage::Storage);
  REQUIRE(oDevice.m_vctCreatedBuffers[0].ring);
  REQUIRE(oDevice.m_vctCreatedBuffers[0].size == 512u * sizeof(ui::SGpuUiQuad));

  // Build layout with both Screen-Space and World-Space quads
  ui::CUiLayoutContext oLayout;
  oLayout.Reserve(512u, 16u, 4u);
  oLayout.SetDefaultFont(&oUiPass.GetBuiltinFallbackFont());
  oLayout.BeginFrame(1280.0f, 720.0f);
  oLayout.DrawPanel(ui::SUiRect{20.0f, 20.0f, 240.0f, 60.0f}, ui::SUiPanelStyle{});
  oLayout.DrawTextUtf8(ui::SUiRect{20.0f, 20.0f, 240.0f, 60.0f}, "PLAY", ui::SUiTextStyle{});

  ui::SUiWorldCanvasDesc oWorldCanvas{};
  oWorldCanvas.m_bDepthTest = true;
  oWorldCanvas.m_bDoubleSided = true;
  REQUIRE(oLayout.BeginWorldCanvas(1u, oWorldCanvas));
  oLayout.DrawPanel(ui::SUiRect{0.0f, 0.0f, 400.0f, 200.0f}, ui::SUiPanelStyle{});
  oLayout.EndFrame();

  // Execute inside CRenderGraph
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  oUiPass.BeginPass(core::math::Mat4::Identity());
  const uint32_t uSubmitted = oUiPass.SubmitLayoutContext(oLayout);
  REQUIRE(uSubmitted == 6u); // 1 panel + 4 glyphs (screen) + 1 panel (world)
  REQUIRE(oUiPass.GetPendingScreenQuadCount() == 5u);
  REQUIRE(oUiPass.GetPendingWorldQuadCount() == 1u);

  render::CRenderGraph oGraph;
  const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");
  const render::RGResourceHandle hDepth = oGraph.ImportDepthTexture("SceneDepth");
  REQUIRE(static_cast<bool>(oUiPass.AddWorldSpacePassToRenderGraph(oGraph, hBackbuffer, hDepth)));
  REQUIRE(static_cast<bool>(oUiPass.AddScreenSpacePassToRenderGraph(oGraph, hBackbuffer)));
  REQUIRE(oGraph.Compile());
  REQUIRE(oGraph.Execute(oDevice));
  oDevice.EndFrame();

  REQUIRE(oDevice.m_uRenderGraphPassesBegun == 2u);
  REQUIRE(oDevice.m_uRingAllocateCount == 2u); // 1 for WorldSpace, 1 for ScreenSpace
  REQUIRE(oDevice.m_vctDraws.size() == 2u);

  // Draw 0: World-Space (1 quad = 6 vertices)
  REQUIRE(oDevice.m_vctDraws[0].m_oDraw.vertexCount == 6u);
  REQUIRE(oDevice.m_vctDraws[0].m_bHasPush);
  REQUIRE(oDevice.m_vctDraws[0].m_oPush.m_uCanvasFlags == 1u);

  // Draw 1: Screen-Space (5 quads = 30 vertices)
  REQUIRE(oDevice.m_vctDraws[1].m_oDraw.vertexCount == 30u);
  REQUIRE(oDevice.m_vctDraws[1].m_bHasPush);
  REQUIRE(oDevice.m_vctDraws[1].m_oPush.m_uCanvasFlags == 0u);

  const ui::SUiRenderStats& roStats = oUiPass.GetLastFrameStats();
  REQUIRE(roStats.m_uScreenSpaceCanvasCount == 1u);
  REQUIRE(roStats.m_uWorldSpaceCanvasCount == 1u);
  REQUIRE(roStats.m_uScreenSpaceQuadCount == 5u);
  REQUIRE(roStats.m_uWorldSpaceQuadCount == 1u);
  REQUIRE(roStats.m_uDrawCallCount == 2u);
  REQUIRE(roStats.m_uRingBytesUploaded == 6u * sizeof(ui::SGpuUiQuad));
  REQUIRE(roStats.m_uDroppedQuadCount == 0u);

  // Verify Metal backend loads unified logical path ui_quad.metal
  oUiPass.Shutdown(oDevice);
  oDevice.m_vctLoadedShaders.clear();
  REQUIRE(oUiPass.Initialize(oDevice, render::Backend::Metal, oConfig, &sError));
  REQUIRE(oDevice.m_vctLoadedShaders.size() == 1u);
  REQUIRE(oDevice.m_vctLoadedShaders[0].first == "shaders/ui_quad.metal");
  REQUIRE(oDevice.m_vctLoadedShaders[0].second == "shaders/ui_quad.metal");

  // Verify CAssetManager multi-root resolution when m_pAssetManager is provided
  const std::filesystem::path oTempRoot =
      std::filesystem::temp_directory_path() / "enginev4_ui_shader_resolve_test";
  std::error_code oEc;
  std::filesystem::remove_all(oTempRoot, oEc);
  const std::filesystem::path oGameRoot = oTempRoot / "game_assets";
  const std::filesystem::path oEngineRoot = oTempRoot / "engine_assets";
  std::filesystem::create_directories(oGameRoot / "shaders", oEc);
  std::filesystem::create_directories(oEngineRoot / "shaders", oEc);
  {
    std::ofstream oMetalFile(oEngineRoot / "shaders" / "ui_quad.metal");
    oMetalFile << "// metal";
    std::ofstream oVertFile(oGameRoot / "shaders" / "ui_quad.vert.spv");
    oVertFile << "spv";
    std::ofstream oFragFile(oEngineRoot / "shaders" / "ui_quad.frag.spv");
    oFragFile << "spv";
  }

  assets::CAssetManager oAssets;
  oAssets.AddSearchRoot(oGameRoot.string());
  oAssets.AddSearchRoot(oEngineRoot.string());

  ui::SUiRenderPassConfig oResolvedConfig = oConfig;
  oResolvedConfig.m_pAssetManager = &oAssets;

  oUiPass.Shutdown(oDevice);
  oDevice.m_vctLoadedShaders.clear();
  REQUIRE(oUiPass.Initialize(oDevice, render::Backend::Metal, oResolvedConfig, &sError));
  REQUIRE(oDevice.m_vctLoadedShaders.size() == 1u);
  REQUIRE(oDevice.m_vctLoadedShaders[0].first == (oEngineRoot / "shaders" / "ui_quad.metal").generic_string());

  oUiPass.Shutdown(oDevice);
  oDevice.m_vctLoadedShaders.clear();
  REQUIRE(oUiPass.Initialize(oDevice, render::Backend::Vulkan, oResolvedConfig, &sError));
  REQUIRE(oDevice.m_vctLoadedShaders.size() == 1u);
  REQUIRE(oDevice.m_vctLoadedShaders[0].first == (oGameRoot / "shaders" / "ui_quad.vert.spv").generic_string());
  REQUIRE(oDevice.m_vctLoadedShaders[0].second == (oEngineRoot / "shaders" / "ui_quad.frag.spv").generic_string());

  std::filesystem::remove_all(oTempRoot, oEc);

  oUiPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE("F7-04a: GLSL and MSL UI shaders exist and match the Vertex-Pulling & Bindless contract", "[ui][shaders]")
{
  const std::filesystem::path oRoot = std::filesystem::current_path();
  const std::filesystem::path oVertPath = oRoot / "assets/shaders/ui_quad.vert";
  const std::filesystem::path oFragPath = oRoot / "assets/shaders/ui_quad.frag";
  const std::filesystem::path oMetalPath = oRoot / "assets/shaders/ui_quad.metal";

  // Locate assets/shaders relative to CWD or parent directories (ctest runs in build/debug)
  auto ResolveShaderPath = [](const char* _pRelPath) -> std::filesystem::path
  {
    std::filesystem::path oDir = std::filesystem::current_path();
    for (int iDepth = 0; iDepth < 5; ++iDepth)
    {
      const std::filesystem::path oCandidate = oDir / _pRelPath;
      if (std::filesystem::exists(oCandidate))
      {
        return oCandidate;
      }
      if (!oDir.has_parent_path())
      {
        break;
      }
      oDir = oDir.parent_path();
    }
    return std::filesystem::path(_pRelPath);
  };

  const std::string sVert = ReadTextFileToString(ResolveShaderPath("assets/shaders/ui_quad.vert"));
  const std::string sFrag = ReadTextFileToString(ResolveShaderPath("assets/shaders/ui_quad.frag"));
  const std::string sMetal = ReadTextFileToString(ResolveShaderPath("assets/shaders/ui_quad.metal"));

  (void)oVertPath;
  (void)oFragPath;
  (void)oMetalPath;

  REQUIRE_FALSE(sVert.empty());
  REQUIRE(sVert.find("layout(std430, set = 0, binding = 0)") != std::string::npos);
  REQUIRE(sVert.find("gl_VertexIndex") != std::string::npos);
  REQUIRE(sVert.find("canvasToClip") != std::string::npos);

  REQUIRE_FALSE(sFrag.empty());
  REQUIRE(sFrag.find("layout(set = 1, binding = 0) uniform sampler2D uBindlessTextures[]") != std::string::npos);
  REQUIRE(sFrag.find("RoundedBoxSdf") != std::string::npos);
  REQUIRE(sFrag.find("Median3") != std::string::npos);

  REQUIRE_FALSE(sMetal.empty());
  REQUIRE(sMetal.find("UiQuadVertexMain") != std::string::npos);
  REQUIRE(sMetal.find("UiQuadFragmentMain") != std::string::npos);
  REQUIRE(sMetal.find("[[buffer(1)]]") != std::string::npos);
  REQUIRE(sMetal.find("[[buffer(8)]]") != std::string::npos);
  REQUIRE(sMetal.find("[[buffer(9)]]") != std::string::npos);
  REQUIRE(sMetal.find("RoundedBoxSdf") != std::string::npos);
  REQUIRE(sMetal.find("Median3") != std::string::npos);
}
