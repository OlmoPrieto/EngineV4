#pragma once

#include "core/math/Vec4.h"
#include "psy/PsyTypes.h"

#include <cstdint>
#include <type_traits>

namespace psy
{

// Supported pre-baked LUT sample counts (64 by default, up to 128 for high-frequency curves/gradients).
inline constexpr uint32_t kPsyLutMinSampleCount = 2u;
inline constexpr uint32_t kPsyLutDefaultSampleCount = 64u;
inline constexpr uint32_t kPsyLutMaxSampleCount = 128u;

// Interpolation mode between adjacent keyframes during cold-path LUT baking.
enum class ECurveInterpolation : uint8_t
{
  Linear = 0u,
  Step = 1u,
  SmoothStep = 2u
};

// Cold-path scalar curve keyframe used to bake a CCurveLut at load time.
// Invariants: m_fTime must be finite and in [0.0f, 1.0f]; m_fValue must be finite.
struct SCurveKeyframe
{
  float m_fTime = 0.0f;
  float m_fValue = 0.0f;
  ECurveInterpolation m_eInterpolation = ECurveInterpolation::Linear;
  uint8_t m_auPad[3]{};
};

static_assert(sizeof(SCurveKeyframe) == 12u, "SCurveKeyframe must be 12 bytes.");
static_assert(std::is_trivially_copyable_v<SCurveKeyframe>, "SCurveKeyframe must be trivially copyable.");
static_assert(std::is_standard_layout_v<SCurveKeyframe>, "SCurveKeyframe must have standard layout.");

// Cold-path linear HDR RGBA color keyframe used to bake a CColorGradientLut at load time.
// Invariants:
// - m_v4LinearColor is in linear HDR space: RGB components must be finite and >= 0.0f
//   (values > 1.0f are explicitly permitted for emissive/bloom effects); alpha must be finite in [0.0f, 1.0f].
// - m_fTime must be finite and in [0.0f, 1.0f].
struct alignas(16) SColorGradientKeyframe
{
  core::math::Vec4 m_v4LinearColor = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
  float m_fTime = 0.0f;
  ECurveInterpolation m_eInterpolation = ECurveInterpolation::Linear;
  uint8_t m_auPad[11]{};
};

static_assert(sizeof(SColorGradientKeyframe) == 32u, "SColorGradientKeyframe must be 32 bytes.");
static_assert(alignof(SColorGradientKeyframe) == 16u, "SColorGradientKeyframe must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SColorGradientKeyframe>,
              "SColorGradientKeyframe must be trivially copyable.");
static_assert(std::is_standard_layout_v<SColorGradientKeyframe>,
              "SColorGradientKeyframe must have standard layout.");

// Pre-baked 1D scalar lookup table (64 or 128 contiguous floats, inline 64-byte aligned storage).
//
// Runtime invariants:
// - Zero heap allocations and zero polymorphic pointers.
// - O(1) clamp + lerp evaluation (NaN-safe, noexcept, SIMD/chunk friendly).
class alignas(64) CCurveLut
{
public:
  constexpr CCurveLut() noexcept = default;

  // Pre-bakes _uSampleCount (in [kPsyLutMinSampleCount, kPsyLutMaxSampleCount], typically 64 or 128)
  // uniform samples over [0.0f, 1.0f] from _poKeyframes (sorted deterministically by m_fTime).
  // Returns false without mutating this LUT if inputs are null, empty, out of range, or non-finite.
  [[nodiscard]] bool Bake(
      const SCurveKeyframe* _poKeyframes,
      uint32_t _uKeyframeCount,
      uint32_t _uSampleCount = kPsyLutDefaultSampleCount) noexcept;

  // Fills all samples with a constant finite value.
  [[nodiscard]] bool BakeConstant(
      float _fValue,
      uint32_t _uSampleCount = kPsyLutDefaultSampleCount) noexcept;

  // O(1) NaN-safe clamp + linear interpolation in [0.0f, 1.0f].
  [[nodiscard]] inline float Evaluate(float _fT) const noexcept
  {
    const uint32_t uCount = (m_uSampleCount >= kPsyLutMinSampleCount && m_uSampleCount <= kPsyLutMaxSampleCount)
                                ? m_uSampleCount
                                : kPsyLutDefaultSampleCount;

    // NaN-safe clamp to [0.0f, 1.0f] (NaN fails > 0.0f and maps cleanly to 0.0f).
    float fClamped = 0.0f;
    if (_fT > 0.0f)
    {
      fClamped = (_fT < 1.0f) ? _fT : 1.0f;
    }

    const float fMaxIndex = static_cast<float>(uCount - 1u);
    const float fScaled = fClamped * fMaxIndex;
    const uint32_t uIdx0 = static_cast<uint32_t>(fScaled);
    const uint32_t uIdx1 = (uIdx0 + 1u < uCount) ? (uIdx0 + 1u) : uIdx0;
    const float fFrac = fScaled - static_cast<float>(uIdx0);

    const float fV0 = m_afSamples[uIdx0];
    const float fV1 = m_afSamples[uIdx1];
    return fV0 + (fV1 - fV0) * fFrac;
  }

  // SIMD/chunk-friendly batch evaluation over _uCount normalized parameters in [0.0f, 1.0f].
  void EvaluateChunk(
      const float* _pfNormalizedT,
      float* _pfOutValues,
      uint32_t _uCount) const noexcept;

  [[nodiscard]] constexpr uint32_t GetSampleCount() const noexcept
  {
    return m_uSampleCount;
  }

  [[nodiscard]] constexpr const float* GetSamples() const noexcept
  {
    return m_afSamples;
  }

private:
  float m_afSamples[kPsyLutMaxSampleCount]{};
  uint32_t m_uSampleCount = kPsyLutDefaultSampleCount;
};

static_assert(alignof(CCurveLut) == 64u, "CCurveLut must be 64-byte aligned for cache-line/SIMD access.");
static_assert(std::is_trivially_copyable_v<CCurveLut>, "CCurveLut must be trivially copyable.");
static_assert(std::is_standard_layout_v<CCurveLut>, "CCurveLut must have standard layout.");

// Pre-baked linear HDR RGBA color gradient lookup table (64 or 128 contiguous Vec4 samples).
//
// Runtime invariants:
// - Inline 64-byte aligned contiguous storage (zero heap allocations, zero virtual dispatch).
// - Preserves linear HDR RGB values > 1.0f without clamping during baking or evaluation.
// - O(1) clamp + lerp evaluation (NaN-safe, noexcept, SIMD/chunk & SoA friendly).
class alignas(64) CColorGradientLut
{
public:
  constexpr CColorGradientLut() noexcept = default;

  // Pre-bakes _uSampleCount (in [kPsyLutMinSampleCount, kPsyLutMaxSampleCount], typically 64 or 128)
  // uniform linear HDR RGBA samples over [0.0f, 1.0f] from _poKeyframes.
  // Returns false without mutating this LUT if inputs are null, empty, out of range, negative RGB,
  // alpha outside [0.0f, 1.0f], or non-finite.
  [[nodiscard]] bool Bake(
      const SColorGradientKeyframe* _poKeyframes,
      uint32_t _uKeyframeCount,
      uint32_t _uSampleCount = kPsyLutDefaultSampleCount) noexcept;

  // Fills all samples with a constant linear HDR RGBA color.
  [[nodiscard]] bool BakeConstant(
      const core::math::Vec4& _rv4LinearColor,
      uint32_t _uSampleCount = kPsyLutDefaultSampleCount) noexcept;

  // O(1) NaN-safe clamp + component-wise linear interpolation in linear HDR RGBA space.
  [[nodiscard]] inline core::math::Vec4 Evaluate(float _fT) const noexcept
  {
    const uint32_t uCount = (m_uSampleCount >= kPsyLutMinSampleCount && m_uSampleCount <= kPsyLutMaxSampleCount)
                                ? m_uSampleCount
                                : kPsyLutDefaultSampleCount;

    float fClamped = 0.0f;
    if (_fT > 0.0f)
    {
      fClamped = (_fT < 1.0f) ? _fT : 1.0f;
    }

    const float fMaxIndex = static_cast<float>(uCount - 1u);
    const float fScaled = fClamped * fMaxIndex;
    const uint32_t uIdx0 = static_cast<uint32_t>(fScaled);
    const uint32_t uIdx1 = (uIdx0 + 1u < uCount) ? (uIdx0 + 1u) : uIdx0;
    const float fFrac = fScaled - static_cast<float>(uIdx0);

    const core::math::Vec4& rv4C0 = m_av4Samples[uIdx0];
    const core::math::Vec4& rv4C1 = m_av4Samples[uIdx1];
    return core::math::Vec4(
        rv4C0.m_fX + (rv4C1.m_fX - rv4C0.m_fX) * fFrac,
        rv4C0.m_fY + (rv4C1.m_fY - rv4C0.m_fY) * fFrac,
        rv4C0.m_fZ + (rv4C1.m_fZ - rv4C0.m_fZ) * fFrac,
        rv4C0.m_fW + (rv4C1.m_fW - rv4C0.m_fW) * fFrac);
  }

  // SIMD/chunk-friendly AoS batch evaluation.
  void EvaluateChunk(
      const float* _pfNormalizedT,
      core::math::Vec4* _pv4OutColors,
      uint32_t _uCount) const noexcept;

  // SIMD/chunk-friendly SoA batch evaluation directly into separate R/G/B/A channel pointers
  // (any output channel pointer may be nullptr to skip writing that component).
  void EvaluateChunkSoA(
      const float* _pfNormalizedT,
      float* _pfOutR,
      float* _pfOutG,
      float* _pfOutB,
      float* _pfOutA,
      uint32_t _uCount) const noexcept;

  [[nodiscard]] constexpr uint32_t GetSampleCount() const noexcept
  {
    return m_uSampleCount;
  }

  [[nodiscard]] constexpr const core::math::Vec4* GetSamples() const noexcept
  {
    return m_av4Samples;
  }

private:
  core::math::Vec4 m_av4Samples[kPsyLutMaxSampleCount]{};
  uint32_t m_uSampleCount = kPsyLutDefaultSampleCount;
};

static_assert(alignof(CColorGradientLut) == 64u, "CColorGradientLut must be 64-byte aligned for cache-line/SIMD access.");
static_assert(std::is_trivially_copyable_v<CColorGradientLut>, "CColorGradientLut must be trivially copyable.");
static_assert(std::is_standard_layout_v<CColorGradientLut>, "CColorGradientLut must have standard layout.");

using CurveLut = CCurveLut;
using ColorGradientLut = CColorGradientLut;

} // namespace psy
