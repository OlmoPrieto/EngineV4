#include "psy/PsyClock.h"

#include <cmath>

namespace psy
{

CPsyClock::CPsyClock(const SPsyClockConfig& _roConfig) noexcept
{
  Configure(_roConfig);
}

void CPsyClock::Configure(const SPsyClockConfig& _roConfig) noexcept
{
  m_oConfig = _roConfig;

  if (!std::isfinite(m_oConfig.m_fFixedDeltaTime) || !(m_oConfig.m_fFixedDeltaTime > 0.0f))
  {
    m_oConfig.m_fFixedDeltaTime = kDefaultFixedDeltaTime;
  }

  if (!std::isfinite(m_oConfig.m_fMaxDeltaTime) || (m_oConfig.m_fMaxDeltaTime < 0.0f))
  {
    m_oConfig.m_fMaxDeltaTime = kDefaultMaxDeltaTime;
  }

  if (!std::isfinite(m_oConfig.m_fWarmupTime) || (m_oConfig.m_fWarmupTime < 0.0f))
  {
    m_oConfig.m_fWarmupTime = 0.0f;
  }

  if (!std::isfinite(m_oConfig.m_fWarmupStepDeltaTime) || !(m_oConfig.m_fWarmupStepDeltaTime > 0.0f))
  {
    m_oConfig.m_fWarmupStepDeltaTime = kDefaultWarmupStepDeltaTime;
  }

  if (!std::isfinite(m_fAccumulator) || (m_fAccumulator < 0.0f))
  {
    m_fAccumulator = 0.0f;
  }
}

void CPsyClock::Reset() noexcept
{
  m_fAccumulator = 0.0f;
  m_fTotalSimulatedTime = 0.0f;
}

SClockAdvanceResult CPsyClock::AdvanceFrame(const SPsyFrameTime& _roFrameTime) noexcept
{
  SClockAdvanceResult oResult{};

  const float fFixedDt = m_oConfig.m_fFixedDeltaTime;
  auto ComputeAlpha = [this, fFixedDt]() noexcept -> float
  {
    if (!m_oConfig.m_bUseFixedStep || !(fFixedDt > 0.0f))
    {
      return 0.0f;
    }
    const float fAlpha = m_fAccumulator / fFixedDt;
    if (!std::isfinite(fAlpha) || (fAlpha <= 0.0f))
    {
      return 0.0f;
    }
    return (fAlpha < 1.0f) ? fAlpha : 1.0f;
  };

  float fRawDt = (m_oConfig.m_eTimeMode == ETimeMode::Unscaled)
                     ? _roFrameTime.m_fUnscaledDt
                     : _roFrameTime.m_fScaledDt;

  if (std::isnan(fRawDt) || !(fRawDt > 0.0f))
  {
    oResult.m_fInterpolationAlpha = ComputeAlpha();
    return oResult;
  }

  if (std::isinf(fRawDt) || (fRawDt > m_oConfig.m_fMaxDeltaTime))
  {
    fRawDt = m_oConfig.m_fMaxDeltaTime;
    oResult.m_bDtClamped = true;
  }

  if (!(fRawDt > 0.0f))
  {
    oResult.m_fInterpolationAlpha = ComputeAlpha();
    return oResult;
  }

  if (!m_oConfig.m_bUseFixedStep)
  {
    oResult.m_uStepCount = 1u;
    oResult.m_fStepDt = fRawDt;
    oResult.m_fConsumedDt = fRawDt;
    oResult.m_fInterpolationAlpha = 0.0f;
    m_fTotalSimulatedTime += fRawDt;
    return oResult;
  }

  const double dAccum = static_cast<double>(m_fAccumulator) + static_cast<double>(fRawDt);
  const double dFixed = static_cast<double>(fFixedDt);

  const double dStepsFloor = std::floor(dAccum / dFixed);
  const uint64_t uAvailableSteps = (dStepsFloor > 0.0) ? static_cast<uint64_t>(dStepsFloor) : 0ULL;

  if (uAvailableSteps > static_cast<uint64_t>(m_oConfig.m_uMaxFixedSteps))
  {
    oResult.m_uStepCount = m_oConfig.m_uMaxFixedSteps;
    const uint64_t uDropped = uAvailableSteps - static_cast<uint64_t>(m_oConfig.m_uMaxFixedSteps);
    oResult.m_uDroppedFixedSteps =
        (uDropped > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : static_cast<uint32_t>(uDropped);
    oResult.m_bStepsClamped = true;
  }
  else
  {
    oResult.m_uStepCount = static_cast<uint32_t>(uAvailableSteps);
  }

  const double dRemainder = dAccum - static_cast<double>(uAvailableSteps) * dFixed;
  m_fAccumulator = static_cast<float>(dRemainder);
  if (!std::isfinite(m_fAccumulator) || (m_fAccumulator < 0.0f) || (m_fAccumulator >= fFixedDt))
  {
    m_fAccumulator = 0.0f;
  }

  oResult.m_fStepDt = fFixedDt;
  oResult.m_fConsumedDt = static_cast<float>(static_cast<double>(oResult.m_uStepCount) * dFixed);
  m_fTotalSimulatedTime += oResult.m_fConsumedDt;
  oResult.m_fInterpolationAlpha = ComputeAlpha();
  return oResult;
}

SWarmupPlan CPsyClock::ComputeWarmupPlan() const noexcept
{
  return ComputeWarmupPlanForDuration(
      m_oConfig.m_fWarmupTime,
      m_oConfig.m_fWarmupStepDeltaTime,
      m_oConfig.m_uMaxWarmupSteps);
}

SWarmupPlan CPsyClock::ComputeWarmupPlanForDuration(
    float _fDurationSeconds,
    float _fStepDeltaTime,
    uint32_t _uMaxSteps) const noexcept
{
  SWarmupPlan oPlan{};

  if (!std::isfinite(_fDurationSeconds) || !(_fDurationSeconds > 0.0f))
  {
    return oPlan;
  }

  float fStepDt = kDefaultWarmupStepDeltaTime;
  if (std::isfinite(_fStepDeltaTime) && (_fStepDeltaTime > 0.0f))
  {
    fStepDt = _fStepDeltaTime;
  }
  else if (std::isfinite(m_oConfig.m_fWarmupStepDeltaTime) && (m_oConfig.m_fWarmupStepDeltaTime > 0.0f))
  {
    fStepDt = m_oConfig.m_fWarmupStepDeltaTime;
  }

  const uint32_t uMaxSteps =
      (_uMaxSteps > 0u)
          ? _uMaxSteps
          : ((m_oConfig.m_uMaxWarmupSteps > 0u) ? m_oConfig.m_uMaxWarmupSteps : kDefaultMaxWarmupSteps);

  oPlan.m_fStepDt = fStepDt;

  const double dWarmup = static_cast<double>(_fDurationSeconds);
  const double dStep = static_cast<double>(fStepDt);
  const uint64_t uFullSteps = static_cast<uint64_t>(std::floor(dWarmup / dStep));
  double dRem = dWarmup - static_cast<double>(uFullSteps) * dStep;
  if (dRem < 1.0e-6)
  {
    dRem = 0.0;
  }

  if (uFullSteps > static_cast<uint64_t>(uMaxSteps))
  {
    oPlan.m_uFullSteps = uMaxSteps;
    oPlan.m_fRemainderDt = 0.0f;
    oPlan.m_bClamped = true;
  }
  else if ((uFullSteps == static_cast<uint64_t>(uMaxSteps)) && (dRem > 0.0))
  {
    oPlan.m_uFullSteps = static_cast<uint32_t>(uFullSteps);
    oPlan.m_fRemainderDt = 0.0f;
    oPlan.m_bClamped = true;
  }
  else
  {
    oPlan.m_uFullSteps = static_cast<uint32_t>(uFullSteps);
    oPlan.m_fRemainderDt = static_cast<float>(dRem);
    oPlan.m_bClamped = false;
  }

  return oPlan;
}

} // namespace psy
