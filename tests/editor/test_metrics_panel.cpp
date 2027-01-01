#include "core/jobs/JobSystem.h"
#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Vec3.h"
#include "editor/MetricsPanel.h"
#include "render/CubeOrbitDemo.h"
#include "render/ImGuiPass.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace
{

void BusyWork(std::uint32_t _uIterations) noexcept
{
  volatile std::uint64_t uAcc = 0u;
  for (std::uint32_t i = 0u; i < _uIterations; ++i)
  {
    uAcc += static_cast<std::uint64_t>(i * 2654435761u);
  }
  (void)uAcc;
}

} // namespace

TEST_CASE("RenderGraph captures per-pass CPU timings and preserves them across Reset",
          "[metrics][rendergraph][F5-03c]")
{
  std::unique_ptr<render::IRenderDevice> spDevice = render::CreateHeadlessDevice();
  REQUIRE(spDevice != nullptr);
  render::WindowDesc oWin{};
  oWin.width = 640;
  oWin.height = 480;
  REQUIRE(spDevice->Initialize(oWin));

  render::CRenderGraph oGraph;
  REQUIRE(spDevice->BeginFrame(render::Color{0, 0, 0, 255}));

  const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");
  const render::RGResourceHandle hDepth = oGraph.ImportDepthTexture("MainDepth");
  const render::RGResourceHandle hShadow =
      oGraph.CreateTransientTexture({"ShadowMap", 256, 256, render::ETextureFormat::D32Float});

  oGraph.AddPass(
      "ShadowPass",
      [hShadow](render::CRGPassBuilder& _rBuilder) {
        _rBuilder.WriteDepth(hShadow, render::ELoadOp::Clear, render::kReverseZClearDepth, render::EStoreOp::Store);
      },
      [](render::IRenderDevice&, const render::CRGPassContext&) { BusyWork(20000u); });

  oGraph.AddPass(
      "PbrPass",
      [hBackbuffer, hDepth, hShadow](render::CRGPassBuilder& _rBuilder) {
        _rBuilder.Read(hShadow, render::EResourceState::ShaderRead);
        _rBuilder.WriteColor(hBackbuffer, render::ELoadOp::Clear, render::Color{0, 0, 0, 255});
        _rBuilder.WriteDepth(hDepth, render::ELoadOp::Clear);
      },
      [](render::IRenderDevice&, const render::CRGPassContext&) { BusyWork(40000u); });

  oGraph.AddPass(
      "ImGuiPass",
      [hBackbuffer](render::CRGPassBuilder& _rBuilder) {
        _rBuilder.WriteColor(hBackbuffer, render::ELoadOp::Load);
      },
      [](render::IRenderDevice&, const render::CRGPassContext&) { BusyWork(10000u); });

  REQUIRE(oGraph.Compile());
  REQUIRE(oGraph.Execute(*spDevice));
  spDevice->EndFrame();

  const auto& vctTimings = oGraph.GetLastPassTimings();
  REQUIRE(vctTimings.size() == 3u);
  CHECK(std::strcmp(vctTimings[0].m_acPassName, "ShadowPass") == 0);
  CHECK(std::strcmp(vctTimings[1].m_acPassName, "PbrPass") == 0);
  CHECK(std::strcmp(vctTimings[2].m_acPassName, "ImGuiPass") == 0);

  float fSumMs = 0.0f;
  for (const render::SRGPassTiming& oPass : vctTimings)
  {
    CHECK(std::isfinite(oPass.m_fCpuTimeMs));
    CHECK(oPass.m_fCpuTimeMs >= 0.0f);
    fSumMs += oPass.m_fCpuTimeMs;
  }
  CHECK(std::isfinite(oGraph.GetLastTotalExecuteMs()));
  CHECK(oGraph.GetLastTotalExecuteMs() >= fSumMs * 0.95f);

  // Timings must survive Reset() without dangling pointers (critical for next-frame ImGui draw).
  oGraph.Reset();
  REQUIRE(oGraph.GetLastPassTimings().size() == 3u);
  CHECK(std::strcmp(oGraph.GetLastPassTimings()[1].m_acPassName, "PbrPass") == 0);

  oGraph.ReleaseTransientResources(*spDevice);
  spDevice->Shutdown();
}

TEST_CASE("CJobSystem reports per-worker occupancy in multithreaded and single-threaded modes",
          "[metrics][jobs][F5-03c]")
{
  SECTION("Multithreaded workers report jobs executed and bounded occupancy")
  {
    core::jobs::CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(4u));

    // Discard init window.
    (void)oJobSystem.SampleAndResetMetrics();

    std::atomic<std::uint64_t> uTotalProcessed{0u};
    oJobSystem.ParallelFor(16u, 1u, [&uTotalProcessed](std::uint32_t _uBegin, std::uint32_t _uEnd) {
      std::this_thread::sleep_for(std::chrono::milliseconds(3));
      BusyWork(15000u);
      uTotalProcessed.fetch_add(static_cast<std::uint64_t>(_uEnd - _uBegin), std::memory_order_relaxed);
    });
    REQUIRE(uTotalProcessed.load() == 16u);

    core::jobs::SJobSystemMetrics oMetrics;
    oJobSystem.SampleAndResetMetrics(oMetrics);

    CHECK(oMetrics.m_uWorkerCount == 4u);
    REQUIRE(oMetrics.m_vctWorkers.size() == 4u);
    CHECK(oMetrics.m_uTotalJobsExecuted > 0u);
    CHECK(oMetrics.m_uActiveWorkerCount >= 1u);
    CHECK(oMetrics.m_fSampleWindowMs >= 0.0f);
    CHECK(oMetrics.m_fAverageOccupancyPercent > 0.0f);
    CHECK(oMetrics.m_fAverageOccupancyPercent <= 100.0f);

    for (std::uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
    {
      const core::jobs::SWorkerMetrics& oW = oMetrics.m_vctWorkers[uIdx];
      CHECK(oW.m_uWorkerIndex == uIdx);
      CHECK(oW.m_fBusyTimeMs >= 0.0f);
      CHECK(oW.m_fOccupancyPercent >= 0.0f);
      CHECK(oW.m_fOccupancyPercent <= 100.0f);
    }

    // Second sample with no new jobs resets counters cleanly.
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    oJobSystem.SampleAndResetMetrics(oMetrics);
    CHECK(oMetrics.m_uTotalJobsExecuted == 0u);
    CHECK(oMetrics.m_uActiveWorkerCount == 0u);
    CHECK(oMetrics.m_fAverageOccupancyPercent == Catch::Approx(0.0f));

    oJobSystem.Shutdown();
  }

  SECTION("Single-threaded mode reports main-thread jobs with zero workers")
  {
    core::jobs::CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(0u));
    (void)oJobSystem.SampleAndResetMetrics();

    std::uint32_t uSum = 0u;
    oJobSystem.ParallelFor(32u, 8u, [&uSum](std::uint32_t _uBegin, std::uint32_t _uEnd) {
      uSum += (_uEnd - _uBegin);
    });
    REQUIRE(uSum == 32u);

    const core::jobs::SJobSystemMetrics oMetrics = oJobSystem.SampleAndResetMetrics();
    CHECK(oMetrics.m_uWorkerCount == 0u);
    CHECK(oMetrics.m_vctWorkers.empty());
    CHECK(oMetrics.m_uMainThreadJobsExecuted == 4u);
    CHECK(oMetrics.m_uTotalJobsExecuted == 4u);
    CHECK(oMetrics.m_fAverageOccupancyPercent == Catch::Approx(0.0f));

    oJobSystem.Shutdown();
  }
}

TEST_CASE("F5-03c DoD: rotating camera away from scene produces measurable draw call and triangle reduction",
          "[metrics][culling][dod][F5-03c]")
{
  std::unique_ptr<render::IRenderDevice> spDevice = render::CreateHeadlessDevice();
  REQUIRE(spDevice != nullptr);
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(spDevice->Initialize(oWin));

  core::jobs::CJobSystem oJobSystem;
  REQUIRE(oJobSystem.Init(2u));

  render::CPbrPass oPbrPass;
  std::string sError;
  REQUIRE(oPbrPass.Initialize(*spDevice, render::Backend::Vulkan, &sError));
  oPbrPass.SetFrustumCullingEnabled(true, &oJobSystem);

  const assets::MeshAsset oSphereMesh = render::GenerateUvSphereMesh(0.6f, 16u, 8u);
  REQUIRE_FALSE(oSphereMesh.IsEmpty());
  const std::uint32_t uSphereIndices = oSphereMesh.IndexCount();
  const std::uint64_t uSphereTriangles = static_cast<std::uint64_t>(uSphereIndices / 3u);
  REQUIRE(uSphereTriangles > 0u);

  render::BufferDesc oVbDesc{};
  oVbDesc.size = static_cast<std::uint32_t>(oSphereMesh.m_vctVertices.size() * sizeof(assets::MeshVertex));
  oVbDesc.usage = render::BufferUsage::Vertex;
  oVbDesc.initialData = oSphereMesh.m_vctVertices.data();
  const render::Buffer oVb = spDevice->CreateBuffer(oVbDesc);
  REQUIRE(static_cast<bool>(oVb));

  render::BufferDesc oIbDesc{};
  oIbDesc.size = static_cast<std::uint32_t>(oSphereMesh.m_vctIndices.size() * sizeof(std::uint32_t));
  oIbDesc.usage = render::BufferUsage::Index;
  oIbDesc.initialData = oSphereMesh.m_vctIndices.data();
  const render::Buffer oIb = spDevice->CreateBuffer(oIbDesc);
  REQUIRE(static_cast<bool>(oIb));

  // Build a 6x4 grid of 24 spheres placed in front of the origin along -Z.
  constexpr std::uint32_t kCols = 6u;
  constexpr std::uint32_t kRows = 4u;
  constexpr std::uint32_t kTotalObjects = kCols * kRows;
  std::vector<core::math::Vec3> vctPositions;
  vctPositions.reserve(kTotalObjects);
  for (std::uint32_t uRow = 0u; uRow < kRows; ++uRow)
  {
    for (std::uint32_t uCol = 0u; uCol < kCols; ++uCol)
    {
      const float fX = (static_cast<float>(uCol) - 2.5f) * 2.4f;
      const float fY = (static_cast<float>(uRow) - 1.5f) * 2.0f;
      const float fZ = -18.0f;
      vctPositions.emplace_back(fX, fY, fZ);
    }
  }

  const float fAspect = 1280.0f / 720.0f;
  const core::math::Mat4 m4Proj = core::math::Mat4::PerspectiveReverseZ(
      core::math::Radians(60.0f), fAspect, 0.1f, 100.0f);

  render::CRenderGraph oGraph;
  editor::CMetricsPanel oMetricsPanel;

  auto fnRenderWithCameraYaw = [&](float _fYawDegrees) {
    const float fYawRad = core::math::Radians(_fYawDegrees);
    // Yaw = 0 looks straight down -Z; Yaw = 180 looks straight down +Z (completely away).
    const core::math::Vec3 v3Forward(std::sin(fYawRad), 0.0f, -std::cos(fYawRad));
    const core::math::Mat4 m4View = core::math::Mat4::LookAt(
        core::math::Vec3::Zero(), v3Forward, core::math::Vec3::UnitY());
    const core::math::Mat4 m4ViewProj = m4Proj * m4View;

    REQUIRE(spDevice->BeginFrame(render::Color{12, 16, 22, 255}));

    oPbrPass.BeginPass(render::MakeDefaultPbrLightScene(), m4ViewProj, core::math::Vec3::Zero());
    const std::uint32_t uMatIdx = oPbrPass.AddMaterial(render::SGpuMaterialData{});
    REQUIRE(uMatIdx != render::kInvalidBindlessIndex);

    for (const core::math::Vec3& v3Pos : vctPositions)
    {
      render::SPbrDrawItem oItem{};
      oItem.m_oVertices = {oVb, 0u, oVb.size};
      oItem.m_oIndices = {oIb, 0u, oIb.size};
      oItem.m_eIndexType = render::IndexType::U32;
      oItem.m_uIndexCount = uSphereIndices;
      oItem.m_m4WorldMatrix = core::math::Mat4::Translate(v3Pos);
      oItem.m_uMaterialIndex = uMatIdx;
      oItem.m_bHasWorldBounds = true;
      oItem.m_oWorldBounds = core::math::AABB::FromCenterExtents(v3Pos, core::math::Vec3(0.6f));
      REQUIRE(oPbrPass.SubmitDraw(oItem));
    }

    oGraph.Reset();
    const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");
    const render::RGResourceHandle hDepth = oGraph.ImportDepthTexture("MainDepth");
    oPbrPass.AddToRenderGraph(oGraph, hBackbuffer, hDepth, render::ELoadOp::Clear,
                              render::Color{12, 16, 22, 255}, render::ELoadOp::Clear, "PbrScenePass");

    REQUIRE(oGraph.Compile());
    REQUIRE(oGraph.Execute(*spDevice));
    spDevice->EndFrame();

    editor::SMetricsCollectorSources oSources{};
    oSources.m_pRenderGraph = &oGraph;
    oSources.m_pPbrPass = &oPbrPass;
    oSources.m_pJobSystem = &oJobSystem;
    oSources.m_pDevice = spDevice.get();
    oSources.m_fDeltaSeconds = 1.0f / 60.0f;
    oMetricsPanel.CollectAndRecord(oSources);
  };

  // 1. Camera facing the scene (yaw = 0 deg): all 24 objects visible.
  fnRenderWithCameraYaw(0.0f);
  const editor::SFrameMetrics oFacingMetrics = oMetricsPanel.GetLastMetrics();
  CHECK(oFacingMetrics.m_bFrustumCullingEnabled);
  CHECK(oFacingMetrics.m_uSubmittedDrawCalls == kTotalObjects);
  CHECK(oFacingMetrics.m_uDrawCalls == kTotalObjects);
  CHECK(oFacingMetrics.m_uCulledDrawCalls == 0u);
  CHECK(oFacingMetrics.m_uTriangles == kTotalObjects * uSphereTriangles);
  CHECK(oFacingMetrics.m_uCulledTriangles == 0u);
  CHECK(oFacingMetrics.GetCullingReductionPercent() == Catch::Approx(0.0f));
  REQUIRE(oFacingMetrics.m_vctPassTimings.size() == 1u);
  CHECK(std::strcmp(oFacingMetrics.m_vctPassTimings[0].m_acName, "PbrScenePass") == 0);
  CHECK(oFacingMetrics.m_oJobMetrics.m_uWorkerCount == 2u);

  // 2. Camera rotated partially away (yaw = 55 deg): measurable partial draw call & triangle reduction.
  fnRenderWithCameraYaw(55.0f);
  const editor::SFrameMetrics oPartialMetrics = oMetricsPanel.GetLastMetrics();
  CHECK(oPartialMetrics.m_uSubmittedDrawCalls == kTotalObjects);
  CHECK(oPartialMetrics.m_uDrawCalls < oFacingMetrics.m_uDrawCalls);
  CHECK(oPartialMetrics.m_uCulledDrawCalls > 0u);
  CHECK(oPartialMetrics.m_uDrawCalls + oPartialMetrics.m_uCulledDrawCalls == kTotalObjects);
  CHECK(oPartialMetrics.m_uTriangles < oFacingMetrics.m_uTriangles);
  CHECK(oPartialMetrics.m_uTriangles + oPartialMetrics.m_uCulledTriangles == kTotalObjects * uSphereTriangles);
  CHECK(oPartialMetrics.GetCullingReductionPercent() > 0.0f);

  // 3. Camera rotated completely away from scene (yaw = 180 deg): 100% draw call reduction.
  fnRenderWithCameraYaw(180.0f);
  const editor::SFrameMetrics oAwayMetrics = oMetricsPanel.GetLastMetrics();
  CHECK(oAwayMetrics.m_uSubmittedDrawCalls == kTotalObjects);
  CHECK(oAwayMetrics.m_uDrawCalls == 0u);
  CHECK(oAwayMetrics.m_uCulledDrawCalls == kTotalObjects);
  CHECK(oAwayMetrics.m_uTriangles == 0u);
  CHECK(oAwayMetrics.m_uCulledTriangles == kTotalObjects * uSphereTriangles);
  CHECK(oAwayMetrics.GetCullingReductionPercent() == Catch::Approx(100.0f));

  // 4. Disabling frustum culling while looking away restores all 24 draws.
  oPbrPass.SetFrustumCullingEnabled(false, nullptr);
  fnRenderWithCameraYaw(180.0f);
  const editor::SFrameMetrics oNoCullMetrics = oMetricsPanel.GetLastMetrics();
  CHECK_FALSE(oNoCullMetrics.m_bFrustumCullingEnabled);
  CHECK(oNoCullMetrics.m_uDrawCalls == kTotalObjects);
  CHECK(oNoCullMetrics.m_uCulledDrawCalls == 0u);
  CHECK(oNoCullMetrics.m_uTriangles == kTotalObjects * uSphereTriangles);

  oGraph.ReleaseTransientResources(*spDevice);
  spDevice->DestroyBuffer(oIb);
  spDevice->DestroyBuffer(oVb);
  oPbrPass.Shutdown(*spDevice);
  oJobSystem.Shutdown();
  spDevice->Shutdown();
}

TEST_CASE("CMetricsPanel renders cleanly in headless ImGui across history wrap-around and CubeOrbitDemo",
          "[metrics][imgui][F5-03c]")
{
  std::unique_ptr<render::IRenderDevice> spDevice = render::CreateHeadlessDevice();
  REQUIRE(spDevice != nullptr);
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(spDevice->Initialize(oWin));

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oImGuiCfg{};
  oImGuiCfg.m_pIniFilename = "";
  REQUIRE(oImGuiPass.Initialize(*spDevice, oImGuiCfg));

  editor::CMetricsPanel oPanel;
  render::CRenderGraph oGraph;

  // Record more than kHistorySize frames to exercise ring-buffer wrap-around and draw inside ImGui.
  constexpr std::uint32_t kTotalFrames = editor::CMetricsPanel::kHistorySize + 15u;
  for (std::uint32_t uFrame = 0u; uFrame < kTotalFrames; ++uFrame)
  {
    editor::SFrameMetrics oMetrics{};
    oMetrics.m_fDeltaSeconds = 1.0f / 60.0f;
    oMetrics.m_fFps = 60.0f;
    oMetrics.m_fCpuFrameTimeMs = 4.2f;
    oMetrics.m_fGpuFrameTimeMs = 3.1f;
    oMetrics.m_fRenderGraphTotalMs = 2.5f;
    oMetrics.m_uSubmittedDrawCalls = 32u;
    oMetrics.m_uCulledDrawCalls = (uFrame % 2u == 0u) ? 0u : 20u;
    oMetrics.m_uDrawCalls = oMetrics.m_uSubmittedDrawCalls - oMetrics.m_uCulledDrawCalls;
    oMetrics.m_uTriangles = static_cast<std::uint64_t>(oMetrics.m_uDrawCalls) * 512u;
    oMetrics.m_uCulledTriangles = static_cast<std::uint64_t>(oMetrics.m_uCulledDrawCalls) * 512u;
    oMetrics.m_bFrustumCullingEnabled = true;

    editor::SPassMetric oPass0{};
    std::strncpy(oPass0.m_acName, "DirectionalShadowPass", editor::SPassMetric::kMaxNameLength - 1u);
    oPass0.m_fCpuTimeMs = 0.8f;
    editor::SPassMetric oPass1{};
    std::strncpy(oPass1.m_acName, "PbrPass", editor::SPassMetric::kMaxNameLength - 1u);
    oPass1.m_fCpuTimeMs = 1.4f;
    oMetrics.m_vctPassTimings = {oPass0, oPass1};

    oMetrics.m_oJobMetrics.m_uWorkerCount = 2u;
    oMetrics.m_oJobMetrics.m_uActiveWorkerCount = 2u;
    oMetrics.m_oJobMetrics.m_uTotalJobsExecuted = 16u;
    oMetrics.m_oJobMetrics.m_fSampleWindowMs = 16.6f;
    oMetrics.m_oJobMetrics.m_fAverageOccupancyPercent = 45.0f;
    oMetrics.m_oJobMetrics.m_vctWorkers = {
        {0u, 8u, 7.5f, 45.0f, false},
        {1u, 8u, 7.5f, 45.0f, false},
    };

    oPanel.RecordFrame(oMetrics);

    // Draw the ImGui panel on the first, middle, and last frames (including after wrap-around).
    if (uFrame == 0u || uFrame == 60u || uFrame == kTotalFrames - 1u)
    {
      REQUIRE(spDevice->BeginFrame(render::Color{0, 0, 0, 255}));
      REQUIRE(oImGuiPass.BeginFrame(*spDevice, 1.0f / 60.0f));
      oPanel.Draw("Metrics");

      oGraph.Reset();
      const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");
      oImGuiPass.AddToRenderGraph(oGraph, hBackbuffer, "ImGuiPass");
      REQUIRE(oGraph.Compile());
      REQUIRE(oGraph.Execute(*spDevice));
      spDevice->EndFrame();
    }
  }

  CHECK(oPanel.GetRecordedFrameCount() == kTotalFrames);
  CHECK(oPanel.GetSmoothedFps() == Catch::Approx(60.0f).margin(0.5f));
  CHECK(oPanel.GetSmoothedFrameTimeMs() == Catch::Approx(1000.0f / 60.0f).margin(0.5f));
  CHECK(oImGuiPass.GetRenderedFrameCount() == 3u);

  oPanel.Reset();
  CHECK(oPanel.GetRecordedFrameCount() == 0u);
  CHECK(oPanel.GetLastMetrics().m_uDrawCalls == 0u);

  // Verify CCubeOrbitDemo integrates CMetricsPanel cleanly in headless editor mode.
  render::CCubeOrbitDemo oDemo;
  REQUIRE(oDemo.Initialize(*spDevice, render::Backend::Vulkan));
  for (int i = 0; i < 3; ++i)
  {
    REQUIRE(spDevice->BeginFrame(render::Color{18, 22, 30, 255}));
    REQUIRE(oDemo.RenderFrame(*spDevice, 1.0f / 60.0f, &oImGuiPass));
    spDevice->EndFrame();
  }
  CHECK(oDemo.GetMetricsPanel().GetRecordedFrameCount() == 3u);
  CHECK_FALSE(oDemo.GetMetricsPanel().GetLastMetrics().m_vctPassTimings.empty());
  CHECK(oDemo.GetMetricsPanel().GetLastMetrics().m_uDrawCalls >= 1u);

  oDemo.Shutdown(*spDevice);
  oGraph.ReleaseTransientResources(*spDevice);
  oImGuiPass.Shutdown(*spDevice);
  spDevice->Shutdown();
}
