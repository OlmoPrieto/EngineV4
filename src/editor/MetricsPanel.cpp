#include "editor/MetricsPanel.h"

#include "psy/ParticleSystemComponent.h"
#include "psy/PsyRenderPass.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/ShadowPass.h"

#include "imgui.h"

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace editor
{

namespace
{

constexpr float kEmaAlpha = 0.12f;

void CopyFixedName(char* _pDst, std::uint32_t _uCapacity, const char* _pSrc) noexcept
{
  if (_pDst == nullptr || _uCapacity == 0u)
  {
    return;
  }
  const char* pSafe = (_pSrc != nullptr && _pSrc[0] != '\0') ? _pSrc : "UnnamedPass";
  std::strncpy(_pDst, pSafe, _uCapacity - 1u);
  _pDst[_uCapacity - 1u] = '\0';
}

} // namespace

float SFrameMetrics::GetCullingReductionPercent() const noexcept
{
  if (m_uSubmittedDrawCalls == 0u)
  {
    return 0.0f;
  }
  const double dPct =
      (static_cast<double>(m_uCulledDrawCalls) / static_cast<double>(m_uSubmittedDrawCalls)) * 100.0;
  return static_cast<float>(std::clamp(dPct, 0.0, 100.0));
}

void CollectFrameMetrics(const SMetricsCollectorSources& _rSources, SFrameMetrics& _rOutMetrics) noexcept
{
  const float fDt = (_rSources.m_fDeltaSeconds > 0.0f) ? _rSources.m_fDeltaSeconds : 0.0f;
  _rOutMetrics.m_fDeltaSeconds = fDt;
  _rOutMetrics.m_fFps = (fDt > 1e-6f) ? (1.0f / fDt) : 0.0f;
  _rOutMetrics.m_fCpuFrameTimeMs =
      (_rSources.m_pDevice != nullptr) ? _rSources.m_pDevice->GetCpuFrameTimeMs() : (fDt * 1000.0f);
  _rOutMetrics.m_fGpuFrameTimeMs =
      (_rSources.m_pDevice != nullptr) ? _rSources.m_pDevice->GetGpuFrameTimeMs() : 0.0f;

  // Draw calls, triangles, and frustum culling telemetry.
  std::uint32_t uDrawCalls = _rSources.m_uExtraDrawCalls;
  std::uint32_t uSubmittedDraws = _rSources.m_uExtraDrawCalls;
  std::uint32_t uCulledDraws = 0u;
  std::uint64_t uTriangles = _rSources.m_uExtraTriangles;
  std::uint64_t uCulledTriangles = 0u;
  bool bFrustumCullingEnabled = false;

  if (_rSources.m_pPbrPass != nullptr)
  {
    uDrawCalls += _rSources.m_pPbrPass->GetLastFrameDrawCount();
    uSubmittedDraws += _rSources.m_pPbrPass->GetLastFrameSubmittedDrawCount();
    uCulledDraws += _rSources.m_pPbrPass->GetLastFrameCulledDrawCount();
    uTriangles += _rSources.m_pPbrPass->GetLastFrameTriangleCount();
    uCulledTriangles += _rSources.m_pPbrPass->GetLastFrameCulledTriangleCount();
    bFrustumCullingEnabled = _rSources.m_pPbrPass->IsFrustumCullingEnabled();
  }

  if (_rSources.m_pShadowPass != nullptr)
  {
    const std::uint32_t uShadowDraws = _rSources.m_pShadowPass->GetLastFrameDrawCount();
    uDrawCalls += uShadowDraws;
    uSubmittedDraws += uShadowDraws;
    uTriangles += _rSources.m_pShadowPass->GetLastFrameTriangleCount();
  }

  // PSY Particle System live telemetry (F6-04b).
  _rOutMetrics.m_oPsyMetrics.m_uActiveSystems = 0u;
  _rOutMetrics.m_oPsyMetrics.m_uTotalAliveParticles = 0u;
  _rOutMetrics.m_oPsyMetrics.m_uTotalOccupiedParticles = 0u;
  _rOutMetrics.m_oPsyMetrics.m_uTotalCapacity = 0u;
  _rOutMetrics.m_oPsyMetrics.m_uDrawCalls = 0u;
  _rOutMetrics.m_oPsyMetrics.m_uGpuBytesUploaded = 0u;
  _rOutMetrics.m_oPsyMetrics.m_fCpuSimulationTimeMs = 0.0f;
  _rOutMetrics.m_oPsyMetrics.m_vctSetMetrics.clear();

  if (_rSources.m_pPsySystem != nullptr)
  {
    const psy::SPsyEcsTickMetrics& rPsy = _rSources.m_pPsySystem->GetLastMetrics();
    _rOutMetrics.m_oPsyMetrics.m_uActiveSystems = rPsy.m_uTickedInstances;
    _rOutMetrics.m_oPsyMetrics.m_uTotalAliveParticles = rPsy.m_uTotalAliveParticles;
    _rOutMetrics.m_oPsyMetrics.m_uTotalOccupiedParticles = rPsy.m_uTotalOccupiedParticles;
    _rOutMetrics.m_oPsyMetrics.m_uTotalCapacity = rPsy.m_uTotalCapacity;
    _rOutMetrics.m_oPsyMetrics.m_fCpuSimulationTimeMs = rPsy.m_fCpuSimulationTimeMs;
    _rOutMetrics.m_oPsyMetrics.m_vctSetMetrics.resize(rPsy.m_vctSetMetrics.size());
    for (std::size_t uIdx = 0u; uIdx < rPsy.m_vctSetMetrics.size(); ++uIdx)
    {
      CopyFixedName(_rOutMetrics.m_oPsyMetrics.m_vctSetMetrics[uIdx].m_acName,
                    SPsySetMetric::kMaxNameLength,
                    rPsy.m_vctSetMetrics[uIdx].m_acName);
      _rOutMetrics.m_oPsyMetrics.m_vctSetMetrics[uIdx].m_uAliveParticles =
          rPsy.m_vctSetMetrics[uIdx].m_uAliveParticles;
      _rOutMetrics.m_oPsyMetrics.m_vctSetMetrics[uIdx].m_uOccupiedParticles =
          rPsy.m_vctSetMetrics[uIdx].m_uOccupiedParticles;
      _rOutMetrics.m_oPsyMetrics.m_vctSetMetrics[uIdx].m_uCapacity =
          rPsy.m_vctSetMetrics[uIdx].m_uCapacity;
    }
  }

  if (_rSources.m_pPsyRenderPass != nullptr)
  {
    const psy::SPsyRenderStats& rPsyRender = _rSources.m_pPsyRenderPass->GetLastFrameStats();
    const std::uint32_t uPsyDraws = rPsyRender.m_uOpaqueBatchCount + rPsyRender.m_uTransparentBatchCount;
    _rOutMetrics.m_oPsyMetrics.m_uDrawCalls = uPsyDraws;
    _rOutMetrics.m_oPsyMetrics.m_uGpuBytesUploaded = rPsyRender.m_uRingBytesUploaded;
    uDrawCalls += uPsyDraws;
    uSubmittedDraws += uPsyDraws;
  }

  _rOutMetrics.m_uDrawCalls = uDrawCalls;
  _rOutMetrics.m_uSubmittedDrawCalls = uSubmittedDraws;
  _rOutMetrics.m_uCulledDrawCalls = uCulledDraws;
  _rOutMetrics.m_uTriangles = uTriangles;
  _rOutMetrics.m_uCulledTriangles = uCulledTriangles;
  _rOutMetrics.m_bFrustumCullingEnabled = bFrustumCullingEnabled;

  // RenderGraph per-pass CPU timings.
  _rOutMetrics.m_vctPassTimings.clear();
  if (_rSources.m_pRenderGraph != nullptr)
  {
    _rOutMetrics.m_fRenderGraphTotalMs = _rSources.m_pRenderGraph->GetLastTotalExecuteMs();
    const auto& vctTimings = _rSources.m_pRenderGraph->GetLastPassTimings();
    _rOutMetrics.m_vctPassTimings.resize(vctTimings.size());
    for (std::size_t uIdx = 0u; uIdx < vctTimings.size(); ++uIdx)
    {
      CopyFixedName(_rOutMetrics.m_vctPassTimings[uIdx].m_acName,
                    SPassMetric::kMaxNameLength,
                    vctTimings[uIdx].m_acPassName);
      _rOutMetrics.m_vctPassTimings[uIdx].m_fCpuTimeMs = vctTimings[uIdx].m_fCpuTimeMs;
    }
  }
  else
  {
    _rOutMetrics.m_fRenderGraphTotalMs = 0.0f;
  }

  // JobSystem worker occupancy.
  if (_rSources.m_pJobSystem != nullptr)
  {
    _rSources.m_pJobSystem->SampleAndResetMetrics(_rOutMetrics.m_oJobMetrics);
  }
  else
  {
    _rOutMetrics.m_oJobMetrics.m_uWorkerCount = 0u;
    _rOutMetrics.m_oJobMetrics.m_uActiveWorkerCount = 0u;
    _rOutMetrics.m_oJobMetrics.m_uTotalJobsExecuted = 0u;
    _rOutMetrics.m_oJobMetrics.m_uMainThreadJobsExecuted = 0u;
    _rOutMetrics.m_oJobMetrics.m_fSampleWindowMs = 0.0f;
    _rOutMetrics.m_oJobMetrics.m_fAverageOccupancyPercent = 0.0f;
    _rOutMetrics.m_oJobMetrics.m_vctWorkers.clear();
  }
}

void CMetricsPanel::Reset() noexcept
{
  m_oLastMetrics = {};
  std::memset(m_afFrameTimeHistoryMs, 0, sizeof(m_afFrameTimeHistoryMs));
  std::memset(m_afDrawCallHistory, 0, sizeof(m_afDrawCallHistory));
  std::memset(m_afWorkerOccupancyHistory, 0, sizeof(m_afWorkerOccupancyHistory));
  m_uHistoryWriteIndex = 0u;
  m_uHistoryCount = 0u;
  m_uRecordedFrameCount = 0u;
  m_fSmoothedFps = 0.0f;
  m_fSmoothedFrameTimeMs = 0.0f;
}

void CMetricsPanel::RecordFrame(const SFrameMetrics& _rMetrics) noexcept
{
  m_oLastMetrics = _rMetrics;

  const float fFrameMs = (_rMetrics.m_fDeltaSeconds > 0.0f)
                             ? (_rMetrics.m_fDeltaSeconds * 1000.0f)
                             : _rMetrics.m_fRenderGraphTotalMs;
  if (m_uRecordedFrameCount == 0u)
  {
    m_fSmoothedFps = _rMetrics.m_fFps;
    m_fSmoothedFrameTimeMs = fFrameMs;
  }
  else
  {
    m_fSmoothedFps = m_fSmoothedFps + kEmaAlpha * (_rMetrics.m_fFps - m_fSmoothedFps);
    m_fSmoothedFrameTimeMs = m_fSmoothedFrameTimeMs + kEmaAlpha * (fFrameMs - m_fSmoothedFrameTimeMs);
  }

  m_afFrameTimeHistoryMs[m_uHistoryWriteIndex] = fFrameMs;
  m_afDrawCallHistory[m_uHistoryWriteIndex] = static_cast<float>(_rMetrics.m_uDrawCalls);
  m_afWorkerOccupancyHistory[m_uHistoryWriteIndex] = _rMetrics.m_oJobMetrics.m_fAverageOccupancyPercent;

  m_uHistoryWriteIndex = (m_uHistoryWriteIndex + 1u) % kHistorySize;
  if (m_uHistoryCount < kHistorySize)
  {
    ++m_uHistoryCount;
  }
  ++m_uRecordedFrameCount;
}

void CMetricsPanel::CollectAndRecord(const SMetricsCollectorSources& _rSources) noexcept
{
  CollectFrameMetrics(_rSources, m_oLastMetrics);

  const float fFrameMs = (m_oLastMetrics.m_fDeltaSeconds > 0.0f)
                             ? (m_oLastMetrics.m_fDeltaSeconds * 1000.0f)
                             : m_oLastMetrics.m_fRenderGraphTotalMs;
  if (m_uRecordedFrameCount == 0u)
  {
    m_fSmoothedFps = m_oLastMetrics.m_fFps;
    m_fSmoothedFrameTimeMs = fFrameMs;
  }
  else
  {
    m_fSmoothedFps = m_fSmoothedFps + kEmaAlpha * (m_oLastMetrics.m_fFps - m_fSmoothedFps);
    m_fSmoothedFrameTimeMs = m_fSmoothedFrameTimeMs + kEmaAlpha * (fFrameMs - m_fSmoothedFrameTimeMs);
  }

  m_afFrameTimeHistoryMs[m_uHistoryWriteIndex] = fFrameMs;
  m_afDrawCallHistory[m_uHistoryWriteIndex] = static_cast<float>(m_oLastMetrics.m_uDrawCalls);
  m_afWorkerOccupancyHistory[m_uHistoryWriteIndex] = m_oLastMetrics.m_oJobMetrics.m_fAverageOccupancyPercent;

  m_uHistoryWriteIndex = (m_uHistoryWriteIndex + 1u) % kHistorySize;
  if (m_uHistoryCount < kHistorySize)
  {
    ++m_uHistoryCount;
  }
  ++m_uRecordedFrameCount;
}

void CMetricsPanel::Draw(const char* _szWindowTitle)
{
  const char* szTitle = (_szWindowTitle != nullptr && _szWindowTitle[0] != '\0') ? _szWindowTitle : "Metrics";
  if (!ImGui::Begin(szTitle))
  {
    ImGui::End();
    return;
  }

  const int iHistoryOffset =
      (m_uHistoryCount == kHistorySize) ? static_cast<int>(m_uHistoryWriteIndex) : 0;
  const int iHistoryCount = static_cast<int>(m_uHistoryCount);

  // ---- 1. Frame & Timing ----
  if (ImGui::CollapsingHeader("Frame & Timing", ImGuiTreeNodeFlags_DefaultOpen))
  {
    ImGui::Text("FPS: %.1f (smoothed: %.1f)", m_oLastMetrics.m_fFps, m_fSmoothedFps);
    ImGui::Text("Frame Time: %.2f ms (CPU: %.2f ms | GPU: %.2f ms)",
                m_fSmoothedFrameTimeMs,
                m_oLastMetrics.m_fCpuFrameTimeMs,
                m_oLastMetrics.m_fGpuFrameTimeMs);
    if (iHistoryCount > 0)
    {
      ImGui::PlotLines("Frame (ms)",
                       m_afFrameTimeHistoryMs,
                       iHistoryCount,
                       iHistoryOffset,
                       nullptr,
                       0.0f,
                       33.3f,
                       ImVec2(-1.0f, 44.0f));
    }
  }

  // ---- 2. Rendering & Frustum Culling ----
  if (ImGui::CollapsingHeader("Rendering & Culling", ImGuiTreeNodeFlags_DefaultOpen))
  {
    const float fReductionPct = m_oLastMetrics.GetCullingReductionPercent();
    ImGui::Text("Draw Calls: %u / %u submitted",
                m_oLastMetrics.m_uDrawCalls,
                m_oLastMetrics.m_uSubmittedDrawCalls);
    ImGui::Text("Culled Draws: %u (%.1f%% reduced) [%s]",
                m_oLastMetrics.m_uCulledDrawCalls,
                fReductionPct,
                m_oLastMetrics.m_bFrustumCullingEnabled ? "Culling ON" : "Culling OFF");
    ImGui::Text("Triangles: %" PRIu64 " rendered | %" PRIu64 " culled",
                m_oLastMetrics.m_uTriangles,
                m_oLastMetrics.m_uCulledTriangles);

    if (iHistoryCount > 0)
    {
      float fMaxDraws = 1.0f;
      for (int i = 0; i < iHistoryCount; ++i)
      {
        fMaxDraws = std::max(fMaxDraws, m_afDrawCallHistory[i]);
      }
      ImGui::PlotLines("Draw Calls",
                       m_afDrawCallHistory,
                       iHistoryCount,
                       iHistoryOffset,
                       nullptr,
                       0.0f,
                       fMaxDraws * 1.15f,
                       ImVec2(-1.0f, 40.0f));
    }
  }

  // ---- 3. RenderGraph Pass Timings ----
  if (ImGui::CollapsingHeader("RenderGraph Passes", ImGuiTreeNodeFlags_DefaultOpen))
  {
    ImGui::Text("Total Graph Execute: %.3f ms (%zu passes)",
                m_oLastMetrics.m_fRenderGraphTotalMs,
                m_oLastMetrics.m_vctPassTimings.size());

    if (!m_oLastMetrics.m_vctPassTimings.empty() &&
        ImGui::BeginTable("##RGPassTimingsTable",
                          3,
                          ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
      ImGui::TableSetupColumn("Pass", ImGuiTableColumnFlags_WidthStretch, 2.0f);
      ImGui::TableSetupColumn("CPU (ms)", ImGuiTableColumnFlags_WidthFixed, 72.0f);
      ImGui::TableSetupColumn("Share", ImGuiTableColumnFlags_WidthStretch, 1.5f);
      ImGui::TableHeadersRow();

      const float fTotalMs = std::max(m_oLastMetrics.m_fRenderGraphTotalMs, 1e-4f);
      for (const SPassMetric& oPass : m_oLastMetrics.m_vctPassTimings)
      {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(oPass.m_acName);

        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%.3f", oPass.m_fCpuTimeMs);

        ImGui::TableSetColumnIndex(2);
        const float fFraction = std::clamp(oPass.m_fCpuTimeMs / fTotalMs, 0.0f, 1.0f);
        char acOverlay[32]{};
        std::snprintf(acOverlay, sizeof(acOverlay), "%.1f%%", fFraction * 100.0f);
        ImGui::ProgressBar(fFraction, ImVec2(-1.0f, 0.0f), acOverlay);
      }

      ImGui::EndTable();
    }
    else if (m_oLastMetrics.m_vctPassTimings.empty())
    {
      ImGui::TextDisabled("No RenderGraph passes recorded yet.");
    }
  }

  // ---- 4. Job System Worker Occupancy ----
  if (ImGui::CollapsingHeader("Job System Workers", ImGuiTreeNodeFlags_DefaultOpen))
  {
    const core::jobs::SJobSystemMetrics& oJobs = m_oLastMetrics.m_oJobMetrics;
    ImGui::Text("Workers: %u (%u active) | Avg Occupancy: %.1f%%",
                oJobs.m_uWorkerCount,
                oJobs.m_uActiveWorkerCount,
                oJobs.m_fAverageOccupancyPercent);
    ImGui::Text("Jobs Executed: %" PRIu64 " (main thread: %" PRIu64 ") | Window: %.2f ms",
                oJobs.m_uTotalJobsExecuted,
                oJobs.m_uMainThreadJobsExecuted,
                oJobs.m_fSampleWindowMs);

    if (iHistoryCount > 0 && oJobs.m_uWorkerCount > 0u)
    {
      ImGui::PlotLines("Avg Occ (%)",
                       m_afWorkerOccupancyHistory,
                       iHistoryCount,
                       iHistoryOffset,
                       nullptr,
                       0.0f,
                       100.0f,
                       ImVec2(-1.0f, 36.0f));
    }

    for (const core::jobs::SWorkerMetrics& oWorker : oJobs.m_vctWorkers)
    {
      char acOverlay[64]{};
      std::snprintf(acOverlay,
                    sizeof(acOverlay),
                    "W%u: %.1f%% (%.2f ms, %" PRIu64 " jobs)",
                    oWorker.m_uWorkerIndex,
                    oWorker.m_fOccupancyPercent,
                    oWorker.m_fBusyTimeMs,
                    oWorker.m_uJobsExecuted);
      const float fFraction = std::clamp(oWorker.m_fOccupancyPercent / 100.0f, 0.0f, 1.0f);
      ImGui::ProgressBar(fFraction, ImVec2(-1.0f, 0.0f), acOverlay);
    }

    if (oJobs.m_uWorkerCount == 0u)
    {
      ImGui::TextDisabled("Running in single-threaded mode (0 workers).");
    }
  }

  // ---- 5. Particle Systems (PSY) ----
  const ImGuiTreeNodeFlags ePsyHeaderFlags =
      (m_oLastMetrics.m_oPsyMetrics.m_uActiveSystems > 0u) ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None;
  if (ImGui::CollapsingHeader("Particles (PSY)", ePsyHeaderFlags))
  {
    const SPsyFrameMetrics& rPsy = m_oLastMetrics.m_oPsyMetrics;
    ImGui::Text("Systems: %u | Particles: %u alive / %u occupied / %u cap",
                rPsy.m_uActiveSystems,
                rPsy.m_uTotalAliveParticles,
                rPsy.m_uTotalOccupiedParticles,
                rPsy.m_uTotalCapacity);
    ImGui::Text("PSY Draw Calls: %u | Sim CPU: %.3f ms | GPU Upload: %u B (%.2f KB)",
                rPsy.m_uDrawCalls,
                rPsy.m_fCpuSimulationTimeMs,
                rPsy.m_uGpuBytesUploaded,
                static_cast<float>(rPsy.m_uGpuBytesUploaded) / 1024.0f);

    if (!rPsy.m_vctSetMetrics.empty() &&
        ImGui::BeginTable("##PsySetMetricsTable",
                          3,
                          ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
    {
      ImGui::TableSetupColumn("ParticleSet", ImGuiTableColumnFlags_WidthStretch, 2.0f);
      ImGui::TableSetupColumn("Alive / Cap", ImGuiTableColumnFlags_WidthFixed, 96.0f);
      ImGui::TableSetupColumn("Usage", ImGuiTableColumnFlags_WidthStretch, 1.2f);
      ImGui::TableHeadersRow();

      for (const SPsySetMetric& rSet : rPsy.m_vctSetMetrics)
      {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::TextUnformatted(rSet.m_acName);

        ImGui::TableSetColumnIndex(1);
        ImGui::Text("%u / %u", rSet.m_uAliveParticles, rSet.m_uCapacity);

        ImGui::TableSetColumnIndex(2);
        const float fFill = (rSet.m_uCapacity > 0u)
                                ? std::clamp(static_cast<float>(rSet.m_uOccupiedParticles) /
                                                 static_cast<float>(rSet.m_uCapacity),
                                             0.0f,
                                             1.0f)
                                : 0.0f;
        char acOverlay[32]{};
        std::snprintf(acOverlay, sizeof(acOverlay), "%.0f%%", fFill * 100.0f);
        ImGui::ProgressBar(fFill, ImVec2(-1.0f, 0.0f), acOverlay);
      }

      ImGui::EndTable();
    }
    else if (rPsy.m_vctSetMetrics.empty())
    {
      ImGui::TextDisabled("No active PSY particle sets.");
    }
  }

  ImGui::End();
}

} // namespace editor
