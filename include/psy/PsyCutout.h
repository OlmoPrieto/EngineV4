#pragma once

#include "core/math/Vec2.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>

namespace psy
{

// -----------------------------------------------------------------------------
// Particle Cutout Constants & Data Types (F6-03c, PLAN_PSY.md §5.3)
// -----------------------------------------------------------------------------

inline constexpr uint32_t kPsyMinCutoutVertices = 3u;
inline constexpr uint32_t kPsyMaxCutoutVertices = 8u;
inline constexpr uint32_t kPsyDefaultCutoutQuadVertices = 4u;
inline constexpr uint32_t kPsyCutoutQuadIndexCount = 6u;
inline constexpr uint32_t kPsyCutoutMaxIndexCount = (kPsyMaxCutoutVertices - 2u) * 3u; // 18u

inline constexpr uint8_t kPsyDefaultCutoutAlphaThreshold = 0u; // Pixel visible iff alpha > threshold
inline constexpr float kPsyDefaultCutoutMinAreaSavings = 0.05f; // Fallback to quad when area > 0.95

// Configuration for automatic alpha-mask convex hull + conservative reduction cutout generation.
struct SPsyCutoutBuildConfig
{
  uint8_t m_uAlphaThreshold = kPsyDefaultCutoutAlphaThreshold;
  uint8_t m_uMaxVertices = static_cast<uint8_t>(kPsyMaxCutoutVertices);
  float m_fMinAreaSavings = kPsyDefaultCutoutMinAreaSavings;
};

// Diagnostic outcome of cutout validation or automatic alpha-mask generation.
struct SPsyCutoutBuildResult
{
  bool m_bSuccess = false;
  bool m_bUsedQuadFallback = false;
  uint32_t m_uVisiblePixelCount = 0u;
  uint32_t m_uRawHullVertexCount = 0u;
  float m_fPolygonArea = 1.0f;
  std::string m_sReason{};
};

// Convex cutout polygon of 3..8 vertices in normalized UV space [0, 1] x [0, 1].
// Canonicalized to CCW winding in local billboard XY space (x = u - 0.5, y = 0.5 - v),
// which corresponds to CW winding in top-down UV space and matches standard quad corners
// {(0,1), (1,1), (1,0), (0,0)} with triangle fan (0, k, k+1) for k = 1 .. N - 2.
struct alignas(16) SPsyCutoutPolygon
{
  core::math::Vec2 m_av2Vertices[kPsyMaxCutoutVertices] = {
      core::math::Vec2(0.0f, 1.0f),
      core::math::Vec2(1.0f, 1.0f),
      core::math::Vec2(1.0f, 0.0f),
      core::math::Vec2(0.0f, 0.0f),
      core::math::Vec2(0.0f, 0.0f),
      core::math::Vec2(0.0f, 0.0f),
      core::math::Vec2(0.0f, 0.0f),
      core::math::Vec2(0.0f, 0.0f)};
  uint32_t m_uVertexCount = kPsyDefaultCutoutQuadVertices;
  float m_fArea = 1.0f;
  uint8_t m_bIsCustomCutout = 0u;
  uint8_t m_bAutoCutout = 0u;
  uint8_t m_uAlphaThreshold = kPsyDefaultCutoutAlphaThreshold;
  uint8_t m_uMaxVertices = static_cast<uint8_t>(kPsyMaxCutoutVertices);
  float m_fMinAreaSavings = kPsyDefaultCutoutMinAreaSavings;

  [[nodiscard]] constexpr uint32_t GetVertexCount() const noexcept
  {
    return (m_uVertexCount >= kPsyMinCutoutVertices && m_uVertexCount <= kPsyMaxCutoutVertices)
               ? m_uVertexCount
               : kPsyDefaultCutoutQuadVertices;
  }

  [[nodiscard]] constexpr uint32_t GetIndexCount() const noexcept
  {
    return (GetVertexCount() - 2u) * 3u;
  }

  [[nodiscard]] constexpr bool IsCustom() const noexcept
  {
    return m_bIsCustomCutout != 0u;
  }

  [[nodiscard]] static constexpr SPsyCutoutPolygon MakeDefaultQuad() noexcept
  {
    return SPsyCutoutPolygon{};
  }
};

static_assert(sizeof(SPsyCutoutPolygon) == 80u,
              "SPsyCutoutPolygon must be exactly 80 bytes (5 x 16B blocks).");
static_assert(alignof(SPsyCutoutPolygon) == 16u,
              "SPsyCutoutPolygon must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyCutoutPolygon>,
              "SPsyCutoutPolygon must be trivially copyable.");
static_assert(std::is_standard_layout_v<SPsyCutoutPolygon>,
              "SPsyCutoutPolygon must have standard layout.");

// Maps normalized UV coordinate (u, v) in [0, 1]^2 to local billboard corner (x, y) in [-0.5, 0.5]^2.
// Matches 1:1 with psy_particle.vert and psy_particle.metal:
//   UV (0, 1) -> (-0.5, -0.5) [bottom-left]
//   UV (1, 1) -> (+0.5, -0.5) [bottom-right]
//   UV (1, 0) -> (+0.5, +0.5) [top-right]
//   UV (0, 0) -> (-0.5, +0.5) [top-left]
[[nodiscard]] inline constexpr core::math::Vec2 CutoutUvToLocalCorner(
    const core::math::Vec2& _rv2Uv) noexcept
{
  return core::math::Vec2(_rv2Uv.m_fX - 0.5f, 0.5f - _rv2Uv.m_fY);
}

// Triangle-fan vertex index mapping for an N-vertex convex polygon (3 <= N <= 8).
// Triangle t = localVertexIndex / 3 uses fan vertices (0, t + 1, t + 2), matching GLSL & MSL 1:1.
// For N = 4, produces {0, 1, 2, 0, 2, 3}, identical to the default quad index table.
[[nodiscard]] inline constexpr uint32_t ComputeCutoutFanVertexIndex(
    uint32_t _uLocalVertexIndex,
    uint32_t _uVertexCount) noexcept
{
  const uint32_t uSafeCount =
      (_uVertexCount >= kPsyMinCutoutVertices && _uVertexCount <= kPsyMaxCutoutVertices)
          ? _uVertexCount
          : kPsyDefaultCutoutQuadVertices;
  const uint32_t uTriIndex = _uLocalVertexIndex / 3u;
  const uint32_t uTriCorner = _uLocalVertexIndex % 3u;
  const uint32_t uPolyIdx = (uTriCorner == 0u) ? 0u : (uTriIndex + uTriCorner);
  return (uPolyIdx < uSafeCount) ? uPolyIdx : (uSafeCount - 1u);
}

// Computes signed shoelace area of a 2D polygon in UV space.
// Note: CW in top-down UV space (CCW in billboard XY space) has negative UV signed area.
[[nodiscard]] float ComputePolygonSignedAreaUv(
    const core::math::Vec2* _pVertices,
    uint32_t _uVertexCount) noexcept;

[[nodiscard]] float ComputePolygonAreaUv(
    const core::math::Vec2* _pVertices,
    uint32_t _uVertexCount) noexcept;

// Returns true if _rv2Point lies inside or on the boundary of the convex cutout polygon (within _fEpsilon).
[[nodiscard]] bool IsPointInsideCutoutPolygon(
    const SPsyCutoutPolygon& _roPolygon,
    const core::math::Vec2& _rv2Point,
    float _fEpsilon = 1e-5f) noexcept;

// Validates an explicit 3..8 vertex cutout polygon in [0, 1]^2:
// - Checks vertex count in [3, 8], finite coordinates in [0, 1], non-degenerate edges,
//   strict convexity, consistent simple winding, and positive area.
// - Canonicalizes stored vertex order to CCW in local billboard XY space (CW in top-down UV space).
// - On failure, leaves _roOutPolygon untouched and writes a diagnostic message to _pOutError.
[[nodiscard]] bool ValidateAndBuildCutoutPolygon(
    const core::math::Vec2* _pVertices,
    uint32_t _uVertexCount,
    SPsyCutoutPolygon& _roOutPolygon,
    std::string* _pOutError = nullptr) noexcept;

// Precomputes a conservative convex cutout polygon (3..8 vertices) from an RGBA8 alpha mask:
// 1. Collects extreme pixel bounding-box corners for all pixels with alpha > m_uAlphaThreshold.
// 2. Computes the 2D convex hull via Andrew's monotone chain.
// 3. Conservatively reduces vertex count to <= m_uMaxVertices by expanding adjacent edges outward
//    (minimum added-area triangle per step), guaranteeing 100% containment of all visible pixels.
// 4. Falls back automatically to the 4-vertex unit quad (6 indices) if the image is invalid,
//    has no visible pixels, or area savings vs [0, 1]^2 are below m_fMinAreaSavings.
[[nodiscard]] SPsyCutoutPolygon ComputeCutoutFromAlphaMask(
    const uint8_t* _pRgba,
    uint32_t _uWidth,
    uint32_t _uHeight,
    const SPsyCutoutBuildConfig& _roConfig = {},
    SPsyCutoutBuildResult* _pOutResult = nullptr) noexcept;

} // namespace psy
