#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/DataProvider.h"
#include "psy/EventRingBuffer.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/ParticleSystemPool.h"
#include "psy/PsyClock.h"
#include "psy/VfxBlackboard.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace
{

using namespace psy;
using core::math::AABB;
using core::math::Mat4;
using core::math::Quat;
using core::math::Vec2;
using core::math::Vec3;
using core::math::Vec4;

[[nodiscard]] bool IsFiniteVec3(const Vec3& _rv3) noexcept
{
  return std::isfinite(_rv3.m_fX) && std::isfinite(_rv3.m_fY) && std::isfinite(_rv3.m_fZ);
}

[[nodiscard]] bool IsFiniteAABB(const AABB& _roBox) noexcept
{
  return _roBox.IsValid() && IsFiniteVec3(_roBox.m_v3Min) && IsFiniteVec3(_roBox.m_v3Max);
}

void AddStandardKinematicsChannels(SParticleSetAssetDesc& _roSet)
{
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::Age));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::Lifetime));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::PosX));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::PosY));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::PosZ));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::VelX));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::VelY));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::VelZ));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::AccX));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::AccY));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::AccZ));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::SizeX));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::SizeY));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::SizeZ));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::ColorR));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::ColorG));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::ColorB));
  REQUIRE(_roSet.AddChannel(EBuiltInChannel::ColorA));
}

struct SOrderLog
{
  std::vector<int> m_vctSteps{};
  bool m_bAccWasZeroAtFirstUpdater = true;
};

struct SInitParams
{
  float m_fLifetime = 1.0f;
  float m_fSpeedScale = 1.0f;
  SOrderLog* m_pLog = nullptr;
};

void RandomVelocityInitializer(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  const auto* pParams = static_cast<const SInitParams*>(_pPayload);
  if ((pParams != nullptr) && (pParams->m_pLog != nullptr))
  {
    pParams->m_pLog->m_vctSteps.push_back(3);
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  CPcg32& roRng = _roCtx.m_roStorage.GetRng();

  float* pLife = roStore.GetFloat(EBuiltInChannel::Lifetime);
  float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  float* pVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);

  const float fLife = (pParams != nullptr) ? pParams->m_fLifetime : 1.0f;
  const float fSpeed = (pParams != nullptr) ? pParams->m_fSpeedScale : 1.0f;

  for (uint32_t uIdx = 0u; uIdx < _roChunk.m_uCount; ++uIdx)
  {
    const uint32_t uSlot = _roChunk.m_uOffset + uIdx;
    if (pLife != nullptr)
    {
      pLife[uSlot] = fLife;
    }
    if (pPosX != nullptr)
    {
      pPosX[uSlot] = roRng.NextFloatBipolar();
    }
    if (pPosY != nullptr)
    {
      pPosY[uSlot] = roRng.NextFloat01();
    }
    if (pPosZ != nullptr)
    {
      pPosZ[uSlot] = roRng.NextFloatBipolar();
    }
    if (pVelX != nullptr)
    {
      pVelX[uSlot] = roRng.NextFloatBipolar() * fSpeed;
    }
    if (pVelY != nullptr)
    {
      pVelY[uSlot] = (1.0f + roRng.NextFloat01()) * fSpeed;
    }
    if (pVelZ != nullptr)
    {
      pVelZ[uSlot] = roRng.NextFloatBipolar() * fSpeed;
    }
  }
}

struct SGravityPayload
{
  float m_fGravityY = -9.81f;
  SOrderLog* m_pLog = nullptr;
};

void GravityUpdater(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  const auto* pGrav = static_cast<const SGravityPayload*>(_pPayload);
  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  if (pAccY == nullptr)
  {
    return;
  }

  if ((pGrav != nullptr) && (pGrav->m_pLog != nullptr))
  {
    for (uint32_t uIdx = 0u; uIdx < _roChunk.m_uCount; ++uIdx)
    {
      if (pAccY[_roChunk.m_uOffset + uIdx] != 0.0f)
      {
        pGrav->m_pLog->m_bAccWasZeroAtFirstUpdater = false;
      }
    }
    pGrav->m_pLog->m_vctSteps.push_back(5);
  }

  const float fGy = (pGrav != nullptr) ? pGrav->m_fGravityY : -9.81f;
  for (uint32_t uIdx = 0u; uIdx < _roChunk.m_uCount; ++uIdx)
  {
    pAccY[_roChunk.m_uOffset + uIdx] += fGy;
  }
}

uint32_t LoggingRenderPacker(
    const void* _pPayload,
    const SParticleRenderPackContext& _roCtx) noexcept
{
  auto* pLog = static_cast<SOrderLog*>(const_cast<void*>(_pPayload));
  if (pLog != nullptr)
  {
    pLog->m_vctSteps.push_back(7);
  }
  return _roCtx.m_uVisibleCount;
}

class CMockDataProvider final : public IDataProvider
{
public:
  explicit CMockDataProvider(const CVfxBlackboard* _pGlobal) noexcept
    : m_pGlobal(_pGlobal)
  {
  }

  [[nodiscard]] const CVfxBlackboard* GetGlobalBlackboard() const noexcept override
  {
    return m_pGlobal;
  }

  [[nodiscard]] bool QueryRay(
      const SPsyRayQuery& _roQuery,
      SPsyRayHit& _roOutHit) const noexcept override
  {
    if (_roQuery.m_fMaxDistance <= 0.0f)
    {
      return false;
    }
    _roOutHit.m_v3Position = _roQuery.m_v3Origin + _roQuery.m_v3Direction * 2.0f;
    _roOutHit.m_fDistance = 2.0f;
    _roOutHit.m_v3Normal = Vec3::Up();
    _roOutHit.m_uSurfaceMaterialId = 42u;
    return true;
  }

  [[nodiscard]] bool SampleSurface(
      core::containers::RawHandle _hSource,
      float _fRandomU,
      float _fRandomV,
      SPsySurfaceSample& _roOutSample) const noexcept override
  {
    if (!_hSource.IsValid())
    {
      return false;
    }
    _roOutSample.m_v3Position = Vec3(_fRandomU, 0.0f, _fRandomV);
    _roOutSample.m_v3Normal = Vec3::Up();
    _roOutSample.m_fAreaWeight = 1.0f;
    _roOutSample.m_uSourceElementIndex = 7u;
    return true;
  }

private:
  const CVfxBlackboard* m_pGlobal = nullptr;
};

} // namespace

// ============================================================================
// 1. PsyClock & ComputeNormalizedAge
// ============================================================================

TEST_CASE("F6-01b: PsyClock scaled vs unscaled, fixed-step, and anti spiral-of-death", "[psy][F6-01b]")
{
  SECTION("Scaled vs Unscaled time selection")
  {
    SPsyClockConfig oScaledCfg{};
    oScaledCfg.m_eTimeMode = ETimeMode::Scaled;
    oScaledCfg.m_bUseFixedStep = false;
    CPsyClock oScaledClock(oScaledCfg);

    SPsyClockConfig oUnscaledCfg = oScaledCfg;
    oUnscaledCfg.m_eTimeMode = ETimeMode::Unscaled;
    CPsyClock oUnscaledClock(oUnscaledCfg);

    // Gameplay paused: scaledDt = 0, unscaledDt = 0.016
    const SPsyFrameTime oPausedFrame(0.0f, 0.016f);
    const SClockAdvanceResult oScaledRes = oScaledClock.AdvanceFrame(oPausedFrame);
    const SClockAdvanceResult oUnscaledRes = oUnscaledClock.AdvanceFrame(oPausedFrame);

    REQUIRE(oScaledRes.m_uStepCount == 0u);
    REQUIRE(oScaledRes.m_fConsumedDt == 0.0f);
    REQUIRE(oUnscaledRes.m_uStepCount == 1u);
    REQUIRE(oUnscaledRes.m_fStepDt == Catch::Approx(0.016f));
  }

  SECTION("Fixed-step accumulation and anti spiral-of-death (maxDt + maxFixedSteps)")
  {
    SPsyClockConfig oCfg{};
    oCfg.m_eTimeMode = ETimeMode::Scaled;
    oCfg.m_bUseFixedStep = true;
    oCfg.m_fFixedDeltaTime = 0.01f;
    oCfg.m_fMaxDeltaTime = 0.1f;
    oCfg.m_uMaxFixedSteps = 4u;

    CPsyClock oClock(oCfg);

    // Small frame below 1 fixed step accumulates without stepping
    const SClockAdvanceResult oR0 = oClock.AdvanceFrame(SPsyFrameTime::Uniform(0.006f));
    REQUIRE(oR0.m_uStepCount == 0u);
    REQUIRE(oClock.GetAccumulator() == Catch::Approx(0.006f));
    REQUIRE(oR0.m_fInterpolationAlpha == Catch::Approx(0.6f).margin(1.0e-4f));

    // Second small frame crosses 1 fixed step with 0.002s remainder
    const SClockAdvanceResult oR1 = oClock.AdvanceFrame(SPsyFrameTime::Uniform(0.006f));
    REQUIRE(oR1.m_uStepCount == 1u);
    REQUIRE(oR1.m_fStepDt == Catch::Approx(0.01f));
    REQUIRE(oClock.GetAccumulator() == Catch::Approx(0.002f).margin(1.0e-5f));

    // Huge hitch (2.5s): clamped to maxDt (0.1s) -> 10 available steps -> capped to 4, 6 dropped,
    // accumulator stays strictly < fixedDt (no debt carried over).
    const SClockAdvanceResult oHitch = oClock.AdvanceFrame(SPsyFrameTime::Uniform(2.5f));
    REQUIRE(oHitch.m_bDtClamped);
    REQUIRE(oHitch.m_bStepsClamped);
    REQUIRE(oHitch.m_uStepCount == 4u);
    REQUIRE(oHitch.m_uDroppedFixedSteps == 6u);
    REQUIRE(oClock.GetAccumulator() >= 0.0f);
    REQUIRE(oClock.GetAccumulator() < oCfg.m_fFixedDeltaTime);

    // NaN / negative / +Inf safety
    const float fNaN = std::numeric_limits<float>::quiet_NaN();
    const float fInf = std::numeric_limits<float>::infinity();
    const float fAccumBefore = oClock.GetAccumulator();

    const SClockAdvanceResult oNanRes = oClock.AdvanceFrame(SPsyFrameTime::Uniform(fNaN));
    REQUIRE(oNanRes.m_uStepCount == 0u);
    REQUIRE(oClock.GetAccumulator() == fAccumBefore);

    const SClockAdvanceResult oNegRes = oClock.AdvanceFrame(SPsyFrameTime::Uniform(-0.5f));
    REQUIRE(oNegRes.m_uStepCount == 0u);
    REQUIRE(oClock.GetAccumulator() == fAccumBefore);

    const SClockAdvanceResult oInfRes = oClock.AdvanceFrame(SPsyFrameTime::Uniform(fInf));
    REQUIRE(oInfRes.m_bDtClamped);
    REQUIRE(oInfRes.m_uStepCount == 4u);
    REQUIRE(std::isfinite(oClock.GetAccumulator()));
    REQUIRE(std::isfinite(oClock.GetTotalSimulatedTime()));
  }

  SECTION("Warmup plan & ComputeNormalizedAge edge cases")
  {
    SPsyClockConfig oCfg{};
    oCfg.m_fWarmupTime = 0.25f;
    oCfg.m_fWarmupStepDeltaTime = 0.1f;
    oCfg.m_uMaxWarmupSteps = 10u;
    CPsyClock oClock(oCfg);

    const SWarmupPlan oPlan = oClock.ComputeWarmupPlan();
    REQUIRE(oPlan.m_uFullSteps == 2u);
    REQUIRE(oPlan.m_fStepDt == Catch::Approx(0.1f));
    REQUIRE(oPlan.m_fRemainderDt == Catch::Approx(0.05f).margin(1.0e-5f));
    REQUIRE_FALSE(oPlan.m_bClamped);

    const float fNaN = std::numeric_limits<float>::quiet_NaN();
    const float fInf = std::numeric_limits<float>::infinity();

    REQUIRE(ComputeNormalizedAge(0.5f, 2.0f) == Catch::Approx(0.25f));
    REQUIRE(ComputeNormalizedAge(0.0f, 0.0f) == 1.0f);
    REQUIRE(ComputeNormalizedAge(-1.0f, 0.0f) == 0.0f);
    REQUIRE(ComputeNormalizedAge(1.0f, -2.0f) == 1.0f);
    REQUIRE(ComputeNormalizedAge(fNaN, 1.0f) == 0.0f);
    REQUIRE(ComputeNormalizedAge(1.0f, fNaN) == 0.0f);
    REQUIRE(ComputeNormalizedAge(fInf, fInf) == 1.0f);
    REQUIRE(ComputeNormalizedAge(-0.5f, 2.0f) == 0.0f);
    REQUIRE(ComputeNormalizedAge(5.0f, 2.0f) == 1.0f);
  }
}

// ============================================================================
// 2. VfxBlackboard & IDataProvider
// ============================================================================

TEST_CASE("F6-01b: VfxBlackboard typed storage, parent fallback, and IDataProvider", "[psy][F6-01b]")
{
  constexpr ParamId kWindSpeed = HashParamName("WindSpeed");
  constexpr ParamId kWindDir = HashParamName("WindDir");
  constexpr ParamId kTint = HashParamName("Tint");
  constexpr ParamId kUvOffset = HashParamName("UvOffset");
  constexpr ParamId kTeamId = HashParamName("TeamId");

  STATIC_REQUIRE(HashParamName("") == kInvalidParamId);
  STATIC_REQUIRE(kWindSpeed != kInvalidParamId);
  STATIC_REQUIRE(kWindSpeed != kWindDir);

  CVfxBlackboard oGlobal{};
  REQUIRE(oGlobal.SetFloat(kWindSpeed, 12.5f));
  REQUIRE(oGlobal.SetVec2(kUvOffset, Vec2(0.25f, 0.75f)));
  REQUIRE(oGlobal.SetVec3(kWindDir, Vec3(1.0f, 0.0f, 0.0f)));
  REQUIRE(oGlobal.SetVec4(kTint, Vec4(1.0f, 0.5f, 0.25f, 1.0f)));
  REQUIRE(oGlobal.SetUInt(kTeamId, 7u));
  REQUIRE_FALSE(oGlobal.SetFloat(kInvalidParamId, 1.0f));

  CVfxBlackboard oLocal(&oGlobal);
  REQUIRE(oLocal.Has(kWindSpeed, true));
  REQUIRE_FALSE(oLocal.Has(kWindSpeed, false));
  REQUIRE(oLocal.GetFloat(kWindSpeed) == Catch::Approx(12.5f));

  // Local override shadows parent
  REQUIRE(oLocal.SetFloat(kWindSpeed, 3.0f));
  REQUIRE(oLocal.GetFloat(kWindSpeed) == Catch::Approx(3.0f));

  // Strict type check rejects mismatch and preserves output parameter
  uint32_t uOut = 99u;
  REQUIRE_FALSE(oLocal.TryGetUInt(kWindSpeed, uOut));
  REQUIRE(uOut == 99u);

  // Removing local override exposes parent again
  REQUIRE(oLocal.Remove(kWindSpeed));
  REQUIRE(oLocal.GetFloat(kWindSpeed) == Catch::Approx(12.5f));

  REQUIRE(oLocal.GetVec2(kUvOffset) == Vec2(0.25f, 0.75f));
  REQUIRE(oLocal.GetVec3(kWindDir) == Vec3(1.0f, 0.0f, 0.0f));
  REQUIRE(oLocal.GetVec4(kTint) == Vec4(1.0f, 0.5f, 0.25f, 1.0f));
  REQUIRE(oLocal.GetUInt(kTeamId) == 7u);

  // IDataProvider integration
  CMockDataProvider oProvider(&oGlobal);
  float fExternalWind = 0.0f;
  REQUIRE(oProvider.QueryExternalScalar(kWindSpeed, fExternalWind));
  REQUIRE(fExternalWind == Catch::Approx(12.5f));

  SPsyRayQuery oQuery{};
  oQuery.m_v3Origin = Vec3(0.0f, 1.0f, 0.0f);
  oQuery.m_v3Direction = Vec3(0.0f, -1.0f, 0.0f);
  oQuery.m_fMaxDistance = 10.0f;
  SPsyRayHit oHit{};
  REQUIRE(oProvider.QueryRay(oQuery, oHit));
  REQUIRE(oHit.m_uSurfaceMaterialId == 42u);

  SPsySurfaceSample oSample{};
  REQUIRE(oProvider.SampleSurface(core::containers::RawHandle::FromParts(0u, 1u), 0.3f, 0.7f, oSample));
  REQUIRE(oSample.m_uSourceElementIndex == 7u);
}

// ============================================================================
// 3. EventRingBuffer (Double-Buffered Lock-Free)
// ============================================================================

TEST_CASE("F6-01b: EventRingBuffer double-buffering, wrap-around spans, and overflow policies", "[psy][F6-01b]")
{
  SECTION("Frame N write isolated from readBuffer; exposed on Frame N+1 after SwapBuffers")
  {
    CEventRingBuffer oBuf{};
    REQUIRE(oBuf.Initialize(4u, EEventOverflowPolicy::OverwriteOldest));
    REQUIRE(oBuf.ReadBufferData() != nullptr);
    REQUIRE(oBuf.WriteBufferData() != nullptr);
    REQUIRE(oBuf.ReadBufferData() != oBuf.WriteBufferData());
    REQUIRE((reinterpret_cast<uintptr_t>(oBuf.ReadBufferData()) % kPsyChannelAlignment) == 0u);
    REQUIRE((reinterpret_cast<uintptr_t>(oBuf.WriteBufferData()) % kPsyChannelAlignment) == 0u);

    for (uint32_t uId = 1u; uId <= 6u; ++uId)
    {
      SParticleEvent oEv{};
      oEv.m_uParticleId = uId;
      oEv.m_eType = EParticleEventType::Death;
      REQUIRE(oBuf.Push(oEv));
    }

    // Read buffer is still empty in frame N
    REQUIRE(oBuf.GetReadCount() == 0u);
    REQUIRE(oBuf.GetWriteCount() == 4u);
    REQUIRE(oBuf.GetWriteOverflowCount() == 2u);

    // Swap at frame sync point -> frame N+1 reads events {3, 4, 5, 6} in 2 contiguous wrapped spans
    oBuf.SwapBuffers();
    REQUIRE(oBuf.GetWriteCount() == 0u);
    REQUIRE(oBuf.GetReadCount() == 4u);
    REQUIRE(oBuf.GetReadOverflowCount() == 2u);

    const SReadEventSpans oSpans = oBuf.GetReadSpans();
    REQUIRE(oSpans.m_uSpanCount == 2u);
    REQUIRE(oSpans.TotalCount() == 4u);

    std::vector<uint32_t> vctFromSpans;
    for (uint32_t uS = 0u; uS < oSpans.m_uSpanCount; ++uS)
    {
      for (uint32_t uI = 0u; uI < oSpans.m_aoSpans[uS].m_uCount; ++uI)
      {
        vctFromSpans.push_back(oSpans.m_aoSpans[uS].m_pEvents[uI].m_uParticleId);
      }
    }

    REQUIRE(vctFromSpans == std::vector<uint32_t>{3u, 4u, 5u, 6u});
    for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
    {
      REQUIRE(oBuf.GetReadEvent(uIdx).m_uParticleId == (3u + uIdx));
    }

    // Pushing into frame N+1 writeBuffer must not mutate frame N+1 readBuffer
    SParticleEvent oNextEv{};
    oNextEv.m_uParticleId = 99u;
    REQUIRE(oBuf.Push(oNextEv));
    REQUIRE(oBuf.GetReadCount() == 4u);
    REQUIRE(oBuf.GetReadEvent(0u).m_uParticleId == 3u);
  }

  SECTION("DropNew overflow policy rejects excess events")
  {
    CEventRingBuffer oBuf{};
    REQUIRE(oBuf.Initialize(2u, EEventOverflowPolicy::DropNew));

    SParticleEvent oEv{};
    oEv.m_uParticleId = 10u;
    REQUIRE(oBuf.Push(oEv));
    oEv.m_uParticleId = 20u;
    REQUIRE(oBuf.Push(oEv));
    oEv.m_uParticleId = 30u;
    REQUIRE_FALSE(oBuf.Push(oEv));
    REQUIRE(oBuf.GetWriteOverflowCount() == 1u);

    oBuf.SwapBuffers();
    REQUIRE(oBuf.GetReadCount() == 2u);
    REQUIRE(oBuf.GetReadEvent(0u).m_uParticleId == 10u);
    REQUIRE(oBuf.GetReadEvent(1u).m_uParticleId == 20u);
  }
}

// ============================================================================
// 4. Lifecycle, Kill vs Complete, autoDestroy & ParticleSystemPool
// ============================================================================

TEST_CASE("F6-01b: Lifecycle state machine, Kill vs Complete policies, and CParticleSystemPool", "[psy][F6-01b]")
{
  SECTION("Playing -> Paused -> Stopping -> Stopped with mixed Complete/Kill child sets")
  {
    CParticleSystemAsset oAsset{};
    SParticleSystemConfig oSysCfg{};
    oSysCfg.m_fDuration = 10.0f;
    oSysCfg.m_bLoop = false;
    oSysCfg.m_eStopPolicy = EStopPolicy::Complete;
    oAsset.SetConfig(oSysCfg);

    SInitParams oInitParams{};
    oInitParams.m_fLifetime = 0.2f;

    // Set 0: Complete policy
    SParticleSetAssetDesc oSet0{};
    oSet0.m_uMaxParticles = 16u;
    oSet0.m_uInitialBurstCount = 4u;
    oSet0.m_eStopPolicy = EStopPolicy::Complete;
    AddStandardKinematicsChannels(oSet0);
    oSet0.m_vctInitializers.push_back({&RandomVelocityInitializer, &oInitParams});
    REQUIRE(oAsset.AddSet(oSet0) == 0u);

    // Set 1: Kill policy
    SParticleSetAssetDesc oSet1 = oSet0;
    oSet1.m_eStopPolicy = EStopPolicy::Kill;
    REQUIRE(oAsset.AddSet(oSet1) == 1u);

    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 12345ULL));
    REQUIRE(oInst.IsStopped());

    oInst.Play();
    REQUIRE(oInst.IsPlaying());

    // Frame 1: spawns 4 particles per set (8 total), newborns do not age on birth frame
    const SParticleTickStats oS1 = oInst.Tick(SPsyFrameTime::Uniform(0.05f));
    REQUIRE(oS1.m_uTotalSpawned == 8u);
    REQUIRE(oInst.GetSetState(0u)->m_oStorage.AliveCount() == 4u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 4u);

    // Pause freezes simulation
    oInst.Pause();
    REQUIRE(oInst.IsPaused());
    const SParticleTickStats oPausedStats = oInst.Tick(SPsyFrameTime::Uniform(0.5f));
    REQUIRE(oPausedStats.m_uStepsExecuted == 0u);
    REQUIRE(oInst.GetTotalAliveParticles() == 8u);

    oInst.Resume();
    REQUIRE(oInst.IsPlaying());

    // Stop (System=Complete): Set 1 (Kill) dies immediately; Set 0 (Complete) drains in Stopping
    oInst.Stop(false);
    REQUIRE(oInst.IsStopping());
    REQUIRE(oInst.GetSetState(0u)->m_oStorage.AliveCount() == 4u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 0u);

    // Pause while Stopping must resume into Stopping
    oInst.Pause();
    REQUIRE(oInst.IsPaused());
    oInst.Resume();
    REQUIRE(oInst.IsStopping());

    // Advance past lifetime (0.2s) -> Set 0 expires -> system transitions to Stopped
    (void)oInst.Tick(SPsyFrameTime::Uniform(0.1f));
    REQUIRE(oInst.IsStopping());
    (void)oInst.Tick(SPsyFrameTime::Uniform(0.1f));
    REQUIRE(oInst.IsStopped());
    REQUIRE(oInst.GetTotalAliveParticles() == 0u);
  }

  SECTION("CParticleSystemPool Prewarm, autoDestroy, stale handle rejection, and slab reuse")
  {
    CParticleSystemAsset oAsset{};
    SParticleSystemConfig oSysCfg{};
    oSysCfg.m_fDuration = 0.05f;
    oSysCfg.m_bLoop = false;
    oSysCfg.m_eStopPolicy = EStopPolicy::Complete;
    oAsset.SetConfig(oSysCfg);

    SInitParams oInitParams{};
    oInitParams.m_fLifetime = 0.1f;

    SParticleSetAssetDesc oSet{};
    oSet.m_uMaxParticles = 16u;
    oSet.m_uInitialBurstCount = 3u;
    AddStandardKinematicsChannels(oSet);
    oSet.m_vctInitializers.push_back({&RandomVelocityInitializer, &oInitParams});
    REQUIRE(oAsset.AddSet(oSet) == 0u);

    CParticleSystemPool oPool{};
    REQUIRE(oPool.Initialize(4u));
    REQUIRE(oPool.Prewarm(oAsset, 2u) == 2u);
    REQUIRE(oPool.ActiveCount() == 0u);
    REQUIRE(oPool.DormantCount() == 4u);

    SParticleSpawnParams oParams{};
    oParams.m_bAutoDestroy = true;
    oParams.m_bAutoPlay = true;
    const ParticleSystemInstanceHandle hFirst = oPool.Spawn(oAsset, oParams);
    REQUIRE(hFirst.IsValid());
    REQUIRE(oPool.IsValid(hFirst));
    REQUIRE(oPool.ActiveCount() == 1u);

    const void* pRawSlabFirst = oPool.TryGet(hFirst)->GetSetState(0u)->m_oStorage.GetStore().GetRawBuffer();
    REQUIRE(pRawSlabFirst != nullptr);

    // Tick 1 (0.04s): spawns 3 particles, system age = 0.04s (< 0.05s)
    SPoolTickStats oPoolS1 = oPool.TickAll(SPsyFrameTime::Uniform(0.04f));
    REQUIRE(oPoolS1.m_uInstancesTicked == 1u);
    REQUIRE(oPoolS1.m_uInstancesAutoDestroyed == 0u);
    REQUIRE(oPoolS1.m_uTotalAliveParticles == 3u);

    // Tick 2 (0.04s): system duration (0.05s) expires -> Stopping; particles age to 0.04s
    (void)oPool.TickAll(SPsyFrameTime::Uniform(0.04f));
    REQUIRE(oPool.IsValid(hFirst));
    REQUIRE(oPool.TryGet(hFirst)->IsStopping());

    // Tick 3 (0.08s): particles age to 0.12s >= 0.1s -> Stopped -> autoDestroyed
    const SPoolTickStats oPoolS3 = oPool.TickAll(SPsyFrameTime::Uniform(0.08f));
    REQUIRE(oPoolS3.m_uInstancesAutoDestroyed == 1u);
    REQUIRE(oPool.ActiveCount() == 0u);
    REQUIRE(oPool.DormantCount() == 4u);
    REQUIRE_FALSE(oPool.IsValid(hFirst));
    REQUIRE(oPool.TryGet(hFirst) == nullptr);

    // Re-spawning reuses the warm backing slab with 0 reallocations and a bumped handle generation
    const ParticleSystemInstanceHandle hSecond = oPool.Spawn(oAsset, oParams);
    REQUIRE(hSecond.IsValid());
    REQUIRE(hSecond != hFirst);
    REQUIRE_FALSE(oPool.IsValid(hFirst));
    const void* pRawSlabSecond = oPool.TryGet(hSecond)->GetSetState(0u)->m_oStorage.GetStore().GetRawBuffer();
    REQUIRE(pRawSlabSecond == pRawSlabFirst);
  }
}

// ============================================================================
// 5. Deterministic 7-Step Tick, Sub-Emitter Death Events & Seed Determinism
// ============================================================================

TEST_CASE("F6-01b: Deterministic 7-step tick order, death-event sub-emitter, and seed parity", "[psy][F6-01b]")
{
  SECTION("7-step order, Acc reset, Semi-implicit Euler, Death events N -> N+1, and Bounds")
  {
    SOrderLog oLog{};
    SInitParams oParentInit{};
    oParentInit.m_fLifetime = 0.05f;
    oParentInit.m_fSpeedScale = 2.0f;
    oParentInit.m_pLog = &oLog;

    SGravityPayload oGrav{};
    oGrav.m_fGravityY = -10.0f;
    oGrav.m_pLog = &oLog;

    CParticleSystemAsset oAsset{};
    SParticleSystemConfig oSysCfg{};
    oSysCfg.m_fDuration = 5.0f;
    oSysCfg.m_bLoop = true;
    oAsset.SetConfig(oSysCfg);

    // Set 0: Parent emitting Death events
    SParticleSetAssetDesc oParentSet{};
    oParentSet.m_uMaxParticles = 32u;
    oParentSet.m_uEventBufferCapacity = 32u;
    oParentSet.m_uInitialBurstCount = 2u;
    oParentSet.m_bEmitDeathEvents = true;
    AddStandardKinematicsChannels(oParentSet);
    REQUIRE(oParentSet.AddChannel(EBuiltInChannel::RotX));
    REQUIRE(oParentSet.AddChannel(EBuiltInChannel::RotY));
    REQUIRE(oParentSet.AddChannel(EBuiltInChannel::RotZ));
    REQUIRE(oParentSet.AddChannel(EBuiltInChannel::RotW));
    REQUIRE(oParentSet.AddChannel(EBuiltInChannel::Roll));
    REQUIRE(oParentSet.AddChannel(EBuiltInChannel::AngVelZ));
    oParentSet.m_vctInitializers.push_back({&RandomVelocityInitializer, &oParentInit});
    oParentSet.m_vctUpdaters.push_back({&GravityUpdater, &oGrav});
    oParentSet.m_vctRenderPackers.push_back({&LoggingRenderPacker, &oLog});
    REQUIRE(oAsset.AddSet(oParentSet) == 0u);

    // Set 1: Child sub-emitter spawning 3 particles per Death event from Set 0
    SInitParams oChildInit{};
    oChildInit.m_fLifetime = 1.0f;
    SParticleSetAssetDesc oChildSet{};
    oChildSet.m_uMaxParticles = 32u;
    oChildSet.m_uEventSourceSetIndex = 0u;
    oChildSet.m_uSpawnPerReadEvent = 3u;
    oChildSet.m_eTriggerEventType = EParticleEventType::Death;
    AddStandardKinematicsChannels(oChildSet);
    oChildSet.m_vctInitializers.push_back({&RandomVelocityInitializer, &oChildInit});
    REQUIRE(oAsset.AddSet(oChildSet) == 1u);

    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 777ULL));
    oInst.Play();

    // Step 1 (dt = 0.05s): Set 0 spawns 2 newborns (age = 0), runs Init(3)->Updater(5)->RenderPack(7)
    const SParticleTickStats oStep1 = oInst.Tick(SPsyFrameTime::Uniform(0.05f));
    REQUIRE(oStep1.m_uTotalSpawned == 2u);
    REQUIRE(oStep1.m_uDeathEventsWritten == 0u);
    REQUIRE(oInst.GetSetState(0u)->m_oStorage.AliveCount() == 2u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 0u);
    REQUIRE(oLog.m_vctSteps == std::vector<int>{3, 5, 7});
    REQUIRE(oLog.m_bAccWasZeroAtFirstUpdater);
    REQUIRE(oInst.GetSetState(0u)->m_uLastPackedRenderCount == 2u);
    REQUIRE(IsFiniteAABB(oInst.GetWorldBounds()));

    // Step 2 (dt = 0.05s): Set 0's 2 particles age to 0.05 >= 0.05 -> expire & write 2 Death events to writeBuffer.
    // Set 1 still sees 0 read events in Step 2 (double-buffer isolation!).
    const SParticleTickStats oStep2 = oInst.Tick(SPsyFrameTime::Uniform(0.05f));
    REQUIRE(oStep2.m_uTotalExpired == 2u);
    REQUIRE(oStep2.m_uDeathEventsWritten == 2u);
    REQUIRE(oInst.GetSetState(0u)->m_oStorage.AliveCount() == 0u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 0u);

    // Step 3 (dt = 0.05s): Pre-step SwapEventBuffers exposes Set 0's 2 Death events -> Set 1 spawns 2 * 3 = 6 particles!
    const SParticleTickStats oStep3 = oInst.Tick(SPsyFrameTime::Uniform(0.05f));
    REQUIRE(oStep3.m_uTotalSpawned == 6u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 6u);
  }

  SECTION("Bit-for-bit seed determinism across two instances and after Restart")
  {
    SInitParams oInitParams{};
    oInitParams.m_fLifetime = 0.4f;
    oInitParams.m_fSpeedScale = 5.0f;

    SGravityPayload oGrav{};
    oGrav.m_fGravityY = -9.81f;

    CParticleSystemAsset oAsset{};
    SParticleSystemConfig oSysCfg{};
    oSysCfg.m_fDuration = 2.0f;
    oSysCfg.m_bLoop = true;
    oSysCfg.m_oClockConfig.m_bUseFixedStep = true;
    oSysCfg.m_oClockConfig.m_fFixedDeltaTime = 1.0f / 60.0f;
    oAsset.SetConfig(oSysCfg);

    SParticleSetAssetDesc oSet{};
    oSet.m_uMaxParticles = 128u;
    oSet.m_uEventBufferCapacity = 64u;
    oSet.m_fConstantSpawnRate = 60.0f;
    oSet.m_uInitialBurstCount = 5u;
    oSet.m_bEmitDeathEvents = true;
    AddStandardKinematicsChannels(oSet);
    oSet.m_vctInitializers.push_back({&RandomVelocityInitializer, &oInitParams});
    oSet.m_vctUpdaters.push_back({&GravityUpdater, &oGrav});
    REQUIRE(oAsset.AddSet(oSet) == 0u);

    CParticleSystemInstance oA{};
    CParticleSystemInstance oB{};
    CParticleSystemInstance oC{};
    REQUIRE(oA.Initialize(oAsset, 0xCAFEBABEULL));
    REQUIRE(oB.Initialize(oAsset, 0xCAFEBABEULL));
    REQUIRE(oC.Initialize(oAsset, 0xDEADBEEFULL));

    oA.Play();
    oB.Play();
    oC.Play();

    for (uint32_t uFrame = 0u; uFrame < 45u; ++uFrame)
    {
      const SPsyFrameTime oFt = SPsyFrameTime::Uniform(1.0f / 60.0f);
      (void)oA.Tick(oFt);
      (void)oB.Tick(oFt);
      (void)oC.Tick(oFt);
    }

    const CParticleStorage& roStoreA = oA.GetSetState(0u)->m_oStorage;
    const CParticleStorage& roStoreB = oB.GetSetState(0u)->m_oStorage;
    const CParticleStorage& roStoreC = oC.GetSetState(0u)->m_oStorage;

    REQUIRE(roStoreA.AliveCount() > 0u);
    REQUIRE(roStoreA.AliveCount() == roStoreB.AliveCount());
    REQUIRE(oA.GetWorldBounds() == oB.GetWorldBounds());

    const float* pPosXA = roStoreA.GetStore().GetFloat(EBuiltInChannel::PosX);
    const float* pPosXB = roStoreB.GetStore().GetFloat(EBuiltInChannel::PosX);
    const float* pPosXC = roStoreC.GetStore().GetFloat(EBuiltInChannel::PosX);
    const float* pPosYA = roStoreA.GetStore().GetFloat(EBuiltInChannel::PosY);
    const float* pPosYB = roStoreB.GetStore().GetFloat(EBuiltInChannel::PosY);
    const uint32_t* pIdA = roStoreA.GetStore().GetUInt(EBuiltInChannel::ParticleId);
    const uint32_t* pIdB = roStoreB.GetStore().GetUInt(EBuiltInChannel::ParticleId);

    bool bCDiffers = false;
    for (uint32_t uIdx = 0u; uIdx < roStoreA.AliveCount(); ++uIdx)
    {
      REQUIRE(pIdA[uIdx] == pIdB[uIdx]);
      REQUIRE(pPosXA[uIdx] == pPosXB[uIdx]);
      REQUIRE(pPosYA[uIdx] == pPosYB[uIdx]);
      if ((uIdx < roStoreC.AliveCount()) && (pPosXA[uIdx] != pPosXC[uIdx]))
      {
        bCDiffers = true;
      }
    }
    REQUIRE(bCDiffers);

    // Restart(true) on oA must reproduce the exact same trajectory bit-for-bit
    oA.Restart(true);
    for (uint32_t uFrame = 0u; uFrame < 45u; ++uFrame)
    {
      (void)oA.Tick(SPsyFrameTime::Uniform(1.0f / 60.0f));
    }
    REQUIRE(oA.GetSetState(0u)->m_oStorage.AliveCount() == roStoreB.AliveCount());
    REQUIRE(oA.GetWorldBounds() == oB.GetWorldBounds());
    for (uint32_t uIdx = 0u; uIdx < roStoreB.AliveCount(); ++uIdx)
    {
      REQUIRE(pPosXA[uIdx] == pPosXB[uIdx]);
    }
  }
}

// ============================================================================
// 6. Edge Cases & NaN Immunity
// ============================================================================

TEST_CASE("F6-01b: Edge cases (lifetime == 0, dt == 0, NaN/Inf, zero quat) produce zero NaNs", "[psy][F6-01b]")
{
  auto ZeroLifetimeInit = [](const void*, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept
  {
    CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
    float* pLife = roStore.GetFloat(EBuiltInChannel::Lifetime);
    float* pRotX = roStore.GetFloat(EBuiltInChannel::RotX);
    float* pRotY = roStore.GetFloat(EBuiltInChannel::RotY);
    float* pRotZ = roStore.GetFloat(EBuiltInChannel::RotZ);
    float* pRotW = roStore.GetFloat(EBuiltInChannel::RotW);
    float* pAngZ = roStore.GetFloat(EBuiltInChannel::AngVelZ);

    for (uint32_t uIdx = 0u; uIdx < _roChunk.m_uCount; ++uIdx)
    {
      const uint32_t uSlot = _roChunk.m_uOffset + uIdx;
      if (pLife != nullptr)
      {
        // Alternate between 0.0f (immediate safe expiry) and 1.0f (survives to Euler step)
        pLife[uSlot] = ((uIdx & 1u) == 0u) ? 0.0f : 1.0f;
      }
      if ((pRotX != nullptr) && (pRotY != nullptr) && (pRotZ != nullptr) && (pRotW != nullptr))
      {
        // Degenerate zero quaternion must recover cleanly to identity without NaN
        pRotX[uSlot] = 0.0f;
        pRotY[uSlot] = 0.0f;
        pRotZ[uSlot] = 0.0f;
        pRotW[uSlot] = 0.0f;
      }
      if (pAngZ != nullptr)
      {
        pAngZ[uSlot] = 3.1415926f;
      }
    }
  };

  CParticleSystemAsset oAsset{};
  SParticleSystemConfig oSysCfg{};
  oSysCfg.m_fDuration = 5.0f;
  oSysCfg.m_bLoop = true;
  oSysCfg.m_oClockConfig.m_fMaxDeltaTime = 0.05f;
  oAsset.SetConfig(oSysCfg);

  SParticleSetAssetDesc oSet{};
  oSet.m_uMaxParticles = 16u;
  oSet.m_uEventBufferCapacity = 16u;
  oSet.m_uInitialBurstCount = 6u;
  oSet.m_bEmitDeathEvents = true;
  AddStandardKinematicsChannels(oSet);
  REQUIRE(oSet.AddChannel(EBuiltInChannel::RotX));
  REQUIRE(oSet.AddChannel(EBuiltInChannel::RotY));
  REQUIRE(oSet.AddChannel(EBuiltInChannel::RotZ));
  REQUIRE(oSet.AddChannel(EBuiltInChannel::RotW));
  REQUIRE(oSet.AddChannel(EBuiltInChannel::Roll));
  REQUIRE(oSet.AddChannel(EBuiltInChannel::AngVelZ));
  oSet.m_vctInitializers.push_back({ZeroLifetimeInit, nullptr});
  REQUIRE(oAsset.AddSet(oSet) == 0u);

  CParticleSystemInstance oInst{};
  REQUIRE(oInst.Initialize(oAsset, 42ULL));
  oInst.SetWorldTransform(Mat4::Translate(Vec3(10.0f, 2.0f, -3.0f)), 0.0f, true);
  oInst.Play();

  // dt == 0, negative dt, NaN dt -> no crash, no NaNs, 0 steps
  const float fNaN = std::numeric_limits<float>::quiet_NaN();
  const float fInf = std::numeric_limits<float>::infinity();
  REQUIRE(oInst.Tick(SPsyFrameTime::Uniform(0.0f)).m_uStepsExecuted == 0u);
  REQUIRE(oInst.Tick(SPsyFrameTime::Uniform(-1.0f)).m_uStepsExecuted == 0u);
  REQUIRE(oInst.Tick(SPsyFrameTime::Uniform(fNaN)).m_uStepsExecuted == 0u);
  REQUIRE(IsFiniteAABB(oInst.GetWorldBounds()));

  // +Inf dt clamped to maxDt (0.05s): 6 spawned, 3 with lifetime==0 expire safely, 3 survive with finite quats
  const SParticleTickStats oInfStats = oInst.Tick(SPsyFrameTime::Uniform(fInf));
  REQUIRE(oInfStats.m_bDtClamped);
  REQUIRE(oInfStats.m_uStepsExecuted == 1u);
  REQUIRE(oInfStats.m_uTotalSpawned == 6u);
  REQUIRE(oInfStats.m_uTotalExpired == 3u);
  REQUIRE(oInfStats.m_uDeathEventsWritten == 3u);
  REQUIRE(oInfStats.m_uTotalAlive == 3u);
  REQUIRE(IsFiniteAABB(oInst.GetWorldBounds()));

  const CChannelStore& roStore = oInst.GetSetState(0u)->m_oStorage.GetStore();
  const float* pRotX = roStore.GetFloat(EBuiltInChannel::RotX);
  const float* pRotY = roStore.GetFloat(EBuiltInChannel::RotY);
  const float* pRotZ = roStore.GetFloat(EBuiltInChannel::RotZ);
  const float* pRotW = roStore.GetFloat(EBuiltInChannel::RotW);
  const float* pRoll = roStore.GetFloat(EBuiltInChannel::Roll);
  const float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);

  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    REQUIRE(std::isfinite(pRotX[uIdx]));
    REQUIRE(std::isfinite(pRotY[uIdx]));
    REQUIRE(std::isfinite(pRotZ[uIdx]));
    REQUIRE(std::isfinite(pRotW[uIdx]));
    REQUIRE(std::isfinite(pRoll[uIdx]));
    REQUIRE(std::isfinite(pPosX[uIdx]));
    const float fQuatLen = std::sqrt(
        pRotX[uIdx] * pRotX[uIdx] + pRotY[uIdx] * pRotY[uIdx] +
        pRotZ[uIdx] * pRotZ[uIdx] + pRotW[uIdx] * pRotW[uIdx]);
    REQUIRE(fQuatLen == Catch::Approx(1.0f).margin(1.0e-4f));
  }
}
