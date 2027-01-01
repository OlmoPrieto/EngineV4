#pragma once

#include <cstdint>
#include <type_traits>

namespace psy
{

// Minimum positive particle lifetime threshold preventing division-by-zero and subnormal overflow in NormalizedAge.
inline constexpr float kMinSafeParticleLifetime = 1.0e-6f;
inline constexpr float kDefaultFixedDeltaTime = 1.0f / 60.0f;
inline constexpr float kDefaultMaxDeltaTime = 0.1f;
inline constexpr float kDefaultWarmupStepDeltaTime = 1.0f / 60.0f;
inline constexpr uint32_t kDefaultMaxFixedSteps = 4u;
inline constexpr uint32_t kDefaultMaxWarmupSteps = 256u;

// Safe normalized particle age in [0.0f, 1.0f] immune to Lifetime <= 0.0f, negative Age, Inf, or NaN.
// Numerical invariants:
// - Returns 0.0f if either _fAge or _fLifetime is NaN (never propagates NaNs into LUTs or Updaters).
// - Never divides when _fLifetime <= kMinSafeParticleLifetime (returns 1.0f for _fAge >= 0.0f, 0.0f otherwise).
// - Checks _fAge >= _fLifetime before dividing so (+Inf, +Inf) resolves to 1.0f instead of Inf/Inf = NaN.
[[nodiscard]] constexpr float ComputeNormalizedAge(float _fAge, float _fLifetime) noexcept
{
  if ((_fAge != _fAge) || (_fLifetime != _fLifetime))
  {
    return 0.0f;
  }
  if (!(_fLifetime > kMinSafeParticleLifetime))
  {
    return (_fAge >= 0.0f) ? 1.0f : 0.0f;
  }
  if (!(_fAge > 0.0f))
  {
    return 0.0f;
  }
  if (_fAge >= _fLifetime)
  {
    return 1.0f;
  }

  const float fRatio = _fAge / _fLifetime;
  if (!(fRatio >= 0.0f))
  {
    return 0.0f;
  }
  return (fRatio < 1.0f) ? fRatio : 1.0f;
}

// Selects which frame delta time drives a ParticleSystemInstance.
enum class ETimeMode : uint8_t
{
  Scaled = 0u,   // Uses m_fScaledDt (affected by gameplay pause / slow-motion).
  Unscaled = 1u  // Uses m_fUnscaledDt (continues ticking during gameplay pause / hitstop / UI).
};

// Dual frame delta-time input supplied to ParticleSystemInstance::Tick / ParticleSystemPool::TickAll.
struct SPsyFrameTime
{
  float m_fScaledDt = 0.0f;
  float m_fUnscaledDt = 0.0f;

  constexpr SPsyFrameTime() noexcept = default;
  constexpr SPsyFrameTime(float _fScaledDt, float _fUnscaledDt) noexcept
    : m_fScaledDt(_fScaledDt),
      m_fUnscaledDt(_fUnscaledDt)
  {
  }

  [[nodiscard]] static constexpr SPsyFrameTime Uniform(float _fDt) noexcept
  {
    return SPsyFrameTime(_fDt, _fDt);
  }
};

static_assert(std::is_trivially_copyable_v<SPsyFrameTime>, "SPsyFrameTime must be trivially copyable.");

// Clock, fixed-step, anti-spiral-of-death, and warmup policy declared per ParticleSystemAsset.
struct SPsyClockConfig
{
  ETimeMode m_eTimeMode = ETimeMode::Scaled;
  bool m_bUseFixedStep = false;
  float m_fFixedDeltaTime = kDefaultFixedDeltaTime;
  float m_fMaxDeltaTime = kDefaultMaxDeltaTime;
  uint32_t m_uMaxFixedSteps = kDefaultMaxFixedSteps;
  float m_fWarmupTime = 0.0f;
  float m_fWarmupStepDeltaTime = kDefaultWarmupStepDeltaTime;
  uint32_t m_uMaxWarmupSteps = kDefaultMaxWarmupSteps;
};

static_assert(std::is_trivially_copyable_v<SPsyClockConfig>, "SPsyClockConfig must be trivially copyable.");

// Deterministic step plan computed by CPsyClock::AdvanceFrame for the current frame.
struct SClockAdvanceResult
{
  uint32_t m_uStepCount = 0u;
  float m_fStepDt = 0.0f;
  float m_fConsumedDt = 0.0f;
  float m_fInterpolationAlpha = 0.0f;
  uint32_t m_uDroppedFixedSteps = 0u;
  bool m_bDtClamped = false;
  bool m_bStepsClamped = false;
};

static_assert(std::is_trivially_copyable_v<SClockAdvanceResult>, "SClockAdvanceResult must be trivially copyable.");

// Fixed-step warmup plan computed once when a ParticleSystemInstance starts playing.
struct SWarmupPlan
{
  uint32_t m_uFullSteps = 0u;
  float m_fStepDt = 0.0f;
  float m_fRemainderDt = 0.0f;
  bool m_bClamped = false;
};

static_assert(std::is_trivially_copyable_v<SWarmupPlan>, "SWarmupPlan must be trivially copyable.");

// Stateful per-instance clock encapsulating scaled/unscaled time selection, fixed-step accumulation,
// and anti-spiral-of-death clamping (maxDt + maxFixedSteps).
//
// Numerical invariants:
// - Negative or NaN incoming delta times produce 0 steps and 0 accumulator change.
// - +Inf or dt > m_fMaxDeltaTime is clamped to m_fMaxDeltaTime (flagging m_bDtClamped = true).
// - In fixed-step mode, if accumulated time exceeds m_uMaxFixedSteps * fFixedDt, step count is capped
//   to m_uMaxFixedSteps and excess whole-step debt is discarded (keeping m_fAccumulator in [0, fFixedDt))
//   so consecutive heavy frames cannot trigger a spiral of death.
class CPsyClock
{
public:
  CPsyClock() noexcept = default;
  explicit CPsyClock(const SPsyClockConfig& _roConfig) noexcept;

  // Applies and sanitizes configuration (enforcing positive fixedDt, maxDt >= 0, warmupStepDt > 0).
  void Configure(const SPsyClockConfig& _roConfig) noexcept;

  // Resets fixed-step accumulator and elapsed counter to 0.0f.
  void Reset() noexcept;

  // Advances the clock for one frame and returns the exact number and size of simulation steps to execute.
  [[nodiscard]] SClockAdvanceResult AdvanceFrame(const SPsyFrameTime& _roFrameTime) noexcept;

  // Computes a deterministic fixed-step warmup plan from the active configuration.
  [[nodiscard]] SWarmupPlan ComputeWarmupPlan() const noexcept;

  // Computes a deterministic fixed-step warmup/scrub plan for an arbitrary duration _fDurationSeconds.
  // Passing _fStepDeltaTime <= 0.0f uses m_oConfig.m_fWarmupStepDeltaTime; _uMaxSteps == 0u uses m_oConfig.m_uMaxWarmupSteps.
  [[nodiscard]] SWarmupPlan ComputeWarmupPlanForDuration(
      float _fDurationSeconds,
      float _fStepDeltaTime = 0.0f,
      uint32_t _uMaxSteps = 0u) const noexcept;

  [[nodiscard]] const SPsyClockConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  [[nodiscard]] float GetAccumulator() const noexcept
  {
    return m_fAccumulator;
  }

  [[nodiscard]] float GetTotalSimulatedTime() const noexcept
  {
    return m_fTotalSimulatedTime;
  }

private:
  SPsyClockConfig m_oConfig{};
  float m_fAccumulator = 0.0f;
  float m_fTotalSimulatedTime = 0.0f;
};

using PsyClock = CPsyClock;

} // namespace psy
