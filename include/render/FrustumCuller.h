#pragma once

#include "core/jobs/JobSystem.h"
#include "core/math/AABB.h"
#include "core/math/Frustum.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"

#include <cstdint>
#include <vector>

namespace render
{

// SIMD-friendly SoA representation of 6 inward-facing frustum planes.
// Planes 0..5 correspond to core::math::EFrustumPlane (Left, Right, Bottom, Top, Near, Far).
// Planes 6..7 are padded with neutral always-pass planes (0, 0, 0, +1) for clean 4/8-wide access.
// Precomputes |normal| so AABB p-vertex distance is evaluated branchlessly as:
//   (dot(normal, center) + distance) + dot(|normal|, halfExtents) >= 0.0f
struct alignas(16) SCullFrustum
{
  float m_afNormalX[8]{};
  float m_afNormalY[8]{};
  float m_afNormalZ[8]{};
  float m_afDistance[8]{};
  float m_afAbsNormalX[8]{};
  float m_afAbsNormalY[8]{};
  float m_afAbsNormalZ[8]{};

  [[nodiscard]] static SCullFrustum FromFrustum(const core::math::Frustum& _rFrustum) noexcept;
  [[nodiscard]] static SCullFrustum FromViewProj(const core::math::Mat4& _m4ViewProj,
                                                 bool _bNormalizePlanes = true) noexcept;
};

static_assert(alignof(SCullFrustum) == 16u, "SCullFrustum must be 16-byte aligned.");

// Contiguous Structure-of-Arrays (SoA) storage for AABB centers and half-extents.
// Designed for cache-friendly, SIMD-vectorized frustum culling with zero per-frame allocations
// once Reserve() has been called.
struct SCullBoundsSoA
{
  std::vector<float> m_vctCenterX;
  std::vector<float> m_vctCenterY;
  std::vector<float> m_vctCenterZ;
  std::vector<float> m_vctExtentX;
  std::vector<float> m_vctExtentY;
  std::vector<float> m_vctExtentZ;

  void Reserve(std::uint32_t _uCapacity);
  void Clear() noexcept;
  void Resize(std::uint32_t _uCount);

  void Add(const core::math::AABB& _rBox);
  void AddCenterExtents(const core::math::Vec3& _v3Center, const core::math::Vec3& _v3HalfExtents);
  void SetFromAABBs(const core::math::AABB* _pBoxes, std::uint32_t _uCount);

  [[nodiscard]] std::uint32_t Count() const noexcept
  {
    return static_cast<std::uint32_t>(m_vctCenterX.size());
  }

  [[nodiscard]] bool Empty() const noexcept
  {
    return m_vctCenterX.empty();
  }

  [[nodiscard]] const float* CenterX() const noexcept { return m_vctCenterX.data(); }
  [[nodiscard]] const float* CenterY() const noexcept { return m_vctCenterY.data(); }
  [[nodiscard]] const float* CenterZ() const noexcept { return m_vctCenterZ.data(); }
  [[nodiscard]] const float* ExtentX() const noexcept { return m_vctExtentX.data(); }
  [[nodiscard]] const float* ExtentY() const noexcept { return m_vctExtentY.data(); }
  [[nodiscard]] const float* ExtentZ() const noexcept { return m_vctExtentZ.data(); }
};

// Parallelization tuning for CFrustumCuller.
struct SFrustumCullConfig
{
  // Below this AABB count (or when pJobSystem is null / single-threaded), culling runs inline.
  std::uint32_t m_uParallelThreshold = 256u;
  // Items per ParallelFor batch. Rounded up internally to a multiple of 4 for SIMD lane alignment.
  std::uint32_t m_uParallelBatchSize = 256u;
};

// Telemetry returned by frustum culling passes.
struct SFrustumCullStats
{
  std::uint32_t m_uTotalCount = 0u;
  std::uint32_t m_uVisibleCount = 0u;
  std::uint32_t m_uCulledCount = 0u;
  bool m_bUsedParallelFor = false;
};

// CPU Frustum Culler (F5-03a).
//
// - Evaluates contiguous AABB arrays (SoA or AoS) against 6 frustum planes using branchless
//   4-wide SIMD (NEON on ARM64, SSE2 on x86_64, portable scalar fallback otherwise).
// - Dispatches large batches via core::jobs::CJobSystem::ParallelFor with 100% deterministic
//   bit-identical parity against sequential execution.
// - Performs zero dynamic allocations in steady state after Reserve().
class CFrustumCuller
{
public:
  CFrustumCuller() = default;
  ~CFrustumCuller() = default;

  CFrustumCuller(const CFrustumCuller&) = delete;
  CFrustumCuller& operator=(const CFrustumCuller&) = delete;
  CFrustumCuller(CFrustumCuller&&) noexcept = default;
  CFrustumCuller& operator=(CFrustumCuller&&) noexcept = default;

  void Reserve(std::uint32_t _uMaxItems);

  void SetConfig(const SFrustumCullConfig& _rConfig) noexcept
  {
    m_oConfig = _rConfig;
  }

  [[nodiscard]] const SFrustumCullConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  // Culls a pre-packed SoA bounds array. Writes visibility flags (1 = visible, 0 = culled)
  // and optionally compacts visible item indices in deterministic ascending order.
  SFrustumCullStats CullSoA(const SCullFrustum& _rFrustum,
                            const SCullBoundsSoA& _rBounds,
                            core::jobs::CJobSystem* _pJobSystem = nullptr,
                            bool _bBuildVisibleIndices = true);

  // Culls a contiguous AoS array of core::math::AABB directly without an extra copy pass.
  SFrustumCullStats CullAABBs(const SCullFrustum& _rFrustum,
                              const core::math::AABB* _pBoxes,
                              std::uint32_t _uCount,
                              core::jobs::CJobSystem* _pJobSystem = nullptr,
                              bool _bBuildVisibleIndices = true);

  SFrustumCullStats CullAABBs(const core::math::Frustum& _rFrustum,
                              const core::math::AABB* _pBoxes,
                              std::uint32_t _uCount,
                              core::jobs::CJobSystem* _pJobSystem = nullptr,
                              bool _bBuildVisibleIndices = true);

  // Stateless zero-allocation entry points writing directly into a caller-provided buffer
  // of length >= _rBounds.Count() / _uCount (1 = visible, 0 = culled).
  static SFrustumCullStats CullSoAToBuffer(const SCullFrustum& _rFrustum,
                                           const SCullBoundsSoA& _rBounds,
                                           std::uint8_t* _pOutVisibility,
                                           core::jobs::CJobSystem* _pJobSystem = nullptr,
                                           const SFrustumCullConfig& _rConfig = {}) noexcept;

  static SFrustumCullStats CullAABBsToBuffer(const SCullFrustum& _rFrustum,
                                             const core::math::AABB* _pBoxes,
                                             std::uint32_t _uCount,
                                             std::uint8_t* _pOutVisibility,
                                             core::jobs::CJobSystem* _pJobSystem = nullptr,
                                             const SFrustumCullConfig& _rConfig = {}) noexcept;

  [[nodiscard]] const std::vector<std::uint8_t>& GetVisibilityFlags() const noexcept
  {
    return m_vctVisibility;
  }

  [[nodiscard]] const std::vector<std::uint32_t>& GetVisibleIndices() const noexcept
  {
    return m_vctVisibleIndices;
  }

  [[nodiscard]] bool IsVisible(std::uint32_t _uIndex) const noexcept
  {
    return (_uIndex < m_vctVisibility.size()) && (m_vctVisibility[_uIndex] != 0u);
  }

  [[nodiscard]] const SFrustumCullStats& GetLastStats() const noexcept
  {
    return m_oLastStats;
  }

private:
  void FinalizeOutput(std::uint32_t _uCount, bool _bBuildVisibleIndices);

  SFrustumCullConfig m_oConfig{};
  SFrustumCullStats m_oLastStats{};
  std::vector<std::uint8_t> m_vctVisibility;
  std::vector<std::uint32_t> m_vctVisibleIndices;
};

} // namespace render
