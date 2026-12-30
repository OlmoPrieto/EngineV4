#pragma once

#include "core/jobs/JobSystem.h"

#include <cstdint>
#include <vector>

namespace render
{
  class CPbrPass;
  class CRenderGraph;
  class CShadowDepthPass;
  class IRenderDevice;
} // namespace render

namespace editor
{

// Single RenderGraph pass timing entry copied into a fixed-size name buffer (zero dangling pointers).
struct SPassMetric
{
  static constexpr std::uint32_t kMaxNameLength = 64u;

  char m_acName[kMaxNameLength]{};
  float m_fCpuTimeMs = 0.0f;
};

// Complete per-frame engine telemetry snapshot consumed by CMetricsPanel (F5-03c).
struct SFrameMetrics
{
  float m_fDeltaSeconds = 0.0f;
  float m_fFps = 0.0f;
  float m_fCpuFrameTimeMs = 0.0f;
  float m_fGpuFrameTimeMs = 0.0f;
  float m_fRenderGraphTotalMs = 0.0f;

  std::uint32_t m_uDrawCalls = 0u;
  std::uint32_t m_uSubmittedDrawCalls = 0u;
  std::uint32_t m_uCulledDrawCalls = 0u;
  std::uint64_t m_uTriangles = 0u;
  std::uint64_t m_uCulledTriangles = 0u;
  bool m_bFrustumCullingEnabled = false;

  std::vector<SPassMetric> m_vctPassTimings;
  core::jobs::SJobSystemMetrics m_oJobMetrics;

  // Percentage of submitted draw calls eliminated by frustum culling in [0, 100].
  [[nodiscard]] float GetCullingReductionPercent() const noexcept;
};

// Optional non-owning pointers used to populate an SFrameMetrics snapshot in one call.
struct SMetricsCollectorSources
{
  const render::CRenderGraph* m_pRenderGraph = nullptr;
  const render::CPbrPass* m_pPbrPass = nullptr;
  const render::CShadowDepthPass* m_pShadowPass = nullptr;
  core::jobs::CJobSystem* m_pJobSystem = nullptr;
  const render::IRenderDevice* m_pDevice = nullptr;
  std::uint32_t m_uExtraDrawCalls = 0u;
  std::uint64_t m_uExtraTriangles = 0u;
  float m_fDeltaSeconds = 0.0f;
};

// Aggregates draw calls, triangles, RenderGraph pass timings, and CJobSystem worker occupancy
// into _rOutMetrics while reusing existing vector capacities.
void CollectFrameMetrics(const SMetricsCollectorSources& _rSources, SFrameMetrics& _rOutMetrics) noexcept;

// Dear ImGui Metrics & Profiler panel (F5-03c): displays frame timing, draw calls, triangles,
// frustum culling savings, RenderGraph pass breakdown, and CJobSystem worker occupancy.
class CMetricsPanel
{
public:
  static constexpr std::uint32_t kHistorySize = 120u;

  CMetricsPanel() = default;
  ~CMetricsPanel() = default;

  void Reset() noexcept;
  void RecordFrame(const SFrameMetrics& _rMetrics) noexcept;
  void CollectAndRecord(const SMetricsCollectorSources& _rSources) noexcept;

  // Draws the Metrics ImGui window (must be called inside an active ImGui frame).
  void Draw(const char* _szWindowTitle = "Metrics");

  [[nodiscard]] const SFrameMetrics& GetLastMetrics() const noexcept
  {
    return m_oLastMetrics;
  }

  [[nodiscard]] float GetSmoothedFps() const noexcept
  {
    return m_fSmoothedFps;
  }

  [[nodiscard]] float GetSmoothedFrameTimeMs() const noexcept
  {
    return m_fSmoothedFrameTimeMs;
  }

  [[nodiscard]] std::uint32_t GetRecordedFrameCount() const noexcept
  {
    return m_uRecordedFrameCount;
  }

  [[nodiscard]] float GetCullingReductionPercent() const noexcept
  {
    return m_oLastMetrics.GetCullingReductionPercent();
  }

private:
  SFrameMetrics m_oLastMetrics;
  float m_afFrameTimeHistoryMs[kHistorySize]{};
  float m_afDrawCallHistory[kHistorySize]{};
  float m_afWorkerOccupancyHistory[kHistorySize]{};
  std::uint32_t m_uHistoryWriteIndex = 0u;
  std::uint32_t m_uHistoryCount = 0u;
  std::uint32_t m_uRecordedFrameCount = 0u;
  float m_fSmoothedFps = 0.0f;
  float m_fSmoothedFrameTimeMs = 0.0f;
};

} // namespace editor
