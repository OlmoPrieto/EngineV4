#pragma once

#include "core/math/AABB.h"
#include "core/math/Frustum.h"
#include "core/math/Mat4.h"
#include "psy/ParticleStorage.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/ParticleSystemPool.h"
#include "render/FrustumCuller.h"

#include <cstdint>
#include <type_traits>
#include <vector>

namespace core::jobs
{
class CJobSystem;
}

namespace psy
{

// -----------------------------------------------------------------------------
// Deterministic Set Bounds Calculation (FixedBounds & DynamicBounds, F6-04a)
// -----------------------------------------------------------------------------

// Result of computing a ParticleSet's local and world AABBs.
// Numerical invariant:
// - Both m_oLocalBounds and m_oWorldBounds are ALWAYS finite (min <= max, zero FLT_MAX/Inf/NaN),
//   even when active particle count is 0 (in which case m_bHasActiveParticles is false and
//   bounds collapse cleanly to the emitter's origin).
struct SPsyBoundsResult
{
  core::math::AABB m_oLocalBounds{};
  core::math::AABB m_oWorldBounds{};
  bool m_bHasActiveParticles = false;
};

static_assert(std::is_trivially_copyable_v<SPsyBoundsResult>,
              "SPsyBoundsResult must be trivially copyable.");

// Computes deterministic local & world AABBs for a ParticleSet:
// - EBoundsMode::Fixed: uses _roFixedLocalBounds (sanitized to finite min <= max) transformed by
//   _rm4WorldTransform at O(1) cost; sets m_bHasActiveParticles = true.
// - EBoundsMode::Dynamic: scans the 1–2 ActiveSpans of _roStorage (skipping kParticleFlagHiddenDead
//   in RingBufferFIFO), expands each live particle's finite position by its half-size padding
//   (0.5 * max(|SizeX|, |SizeY|, |SizeZ|) when size channels exist) plus _fExtraPadding, and
//   transforms to world space if _eSimSpace == ESimulationSpace::Local. When visibleCount == 0,
//   returns finite degenerate bounds at the emitter origin with m_bHasActiveParticles = false.
[[nodiscard]] SPsyBoundsResult ComputeParticleSetBounds(
    const CParticleStorage& _roStorage,
    EBoundsMode _eBoundsMode,
    ESimulationSpace _eSimSpace,
    const core::math::AABB& _roFixedLocalBounds,
    float _fExtraPadding,
    const core::math::Mat4& _rm4WorldTransform) noexcept;

// -----------------------------------------------------------------------------
// SIMD Frustum Culling Integration (F5-03a render::CFrustumCuller + F6-04a)
// -----------------------------------------------------------------------------

// Flat POD telemetry returned by CPsyFrustumCuller passes.
struct SPsyCullStats
{
  uint32_t m_uTotalSystems = 0u;
  uint32_t m_uVisibleSystems = 0u;
  uint32_t m_uCulledSystems = 0u;
  uint32_t m_uPausedByCullSystems = 0u;
  uint32_t m_uAlwaysVisibleSystems = 0u;
  bool m_bUsedParallelFor = false;
};

static_assert(std::is_trivially_copyable_v<SPsyCullStats>,
              "SPsyCullStats must be trivially copyable.");

// Zero-allocation batch Frustum Culler for PSY particle systems built directly on top of
// render::CFrustumCuller (F5-03a SIMD 4-wide NEON/SSE2 + CJobSystem::ParallelFor).
//
// Design & RHI-decoupling invariants:
// - Strictly CPU-side (zero Vulkan/Metal/RHI dependencies).
// - Zero dynamic allocations per frame once Reserve(_uMaxSystems) has been called.
// - Respects each instance's ECullPolicy:
//   * AlwaysSimulateAndRender: forced visible (SetFrustumCulled(false)), never culled.
//   * SkipRenderOnly: SetFrustumCulled(!inFrustum); skips render while continuing simulation.
//   * PauseSimulation: SetFrustumCulled(!inFrustum); skips both render and Tick() while culled.
class CPsyFrustumCuller
{
public:
  CPsyFrustumCuller() noexcept = default;
  ~CPsyFrustumCuller() noexcept = default;

  CPsyFrustumCuller(const CPsyFrustumCuller&) = delete;
  CPsyFrustumCuller& operator=(const CPsyFrustumCuller&) = delete;

  CPsyFrustumCuller(CPsyFrustumCuller&&) noexcept = default;
  CPsyFrustumCuller& operator=(CPsyFrustumCuller&&) noexcept = default;

  // Preallocates SoA bounds, visibility flags, and visible index buffers for _uMaxSystems.
  void Reserve(uint32_t _uMaxSystems);

  void SetConfig(const render::SFrustumCullConfig& _roConfig) noexcept
  {
    m_oFrustumCuller.SetConfig(_roConfig);
  }

  [[nodiscard]] const render::SFrustumCullConfig& GetConfig() const noexcept
  {
    return m_oFrustumCuller.GetConfig();
  }

  // Culls a caller-provided array of CParticleSystemInstance pointers using F5-03a SIMD culling.
  // When _bApplyCullFlags is true, updates each non-null instance's SetFrustumCulled() state.
  SPsyCullStats CullInstances(
      const render::SCullFrustum& _roFrustum,
      CParticleSystemInstance* const* _ppInstances,
      uint32_t _uCount,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      bool _bApplyCullFlags = true);

  SPsyCullStats CullInstances(
      const core::math::Frustum& _roFrustum,
      CParticleSystemInstance* const* _ppInstances,
      uint32_t _uCount,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      bool _bApplyCullFlags = true);

  SPsyCullStats CullInstances(
      const core::math::Mat4& _rm4ViewProj,
      CParticleSystemInstance* const* _ppInstances,
      uint32_t _uCount,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      bool _bApplyCullFlags = true);

  // Culls all active instances inside _roPool densely in a single SIMD pass (0 heap allocs after Reserve).
  SPsyCullStats CullPool(
      const render::SCullFrustum& _roFrustum,
      CParticleSystemPool& _roPool,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      bool _bApplyCullFlags = true);

  SPsyCullStats CullPool(
      const core::math::Frustum& _roFrustum,
      CParticleSystemPool& _roPool,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      bool _bApplyCullFlags = true);

  SPsyCullStats CullPool(
      const core::math::Mat4& _rm4ViewProj,
      CParticleSystemPool& _roPool,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      bool _bApplyCullFlags = true);

  // Effective visibility flags after applying ECullPolicy (1 = visible/should render, 0 = culled).
  [[nodiscard]] const std::vector<uint8_t>& GetVisibilityFlags() const noexcept
  {
    return m_vctEffectiveVisibility;
  }

  // Deterministic ascending indices of visible instances from the last cull pass.
  [[nodiscard]] const std::vector<uint32_t>& GetVisibleIndices() const noexcept
  {
    return m_vctVisibleIndices;
  }

  [[nodiscard]] bool IsVisible(uint32_t _uIndex) const noexcept
  {
    return (_uIndex < m_vctEffectiveVisibility.size()) && (m_vctEffectiveVisibility[_uIndex] != 0u);
  }

  [[nodiscard]] const SPsyCullStats& GetLastStats() const noexcept
  {
    return m_oLastStats;
  }

private:
  render::SCullBoundsSoA m_oBoundsSoA{};
  render::CFrustumCuller m_oFrustumCuller{};
  std::vector<uint8_t> m_vctEffectiveVisibility{};
  std::vector<uint32_t> m_vctVisibleIndices{};
  SPsyCullStats m_oLastStats{};
};

using PsyFrustumCuller = CPsyFrustumCuller;

} // namespace psy
