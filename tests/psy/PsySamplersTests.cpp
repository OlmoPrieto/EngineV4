#include "core/jobs/JobSystem.h"
#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/PsyEmitter.h"
#include "psy/PsyLoader.h"
#include "psy/PsyLut.h"
#include "psy/PsyModules.h"
#include "psy/PsySamplers.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace
{

using namespace core::math;
using namespace psy;

int g_iTestsRun = 0;
int g_iTestsFailed = 0;

#define REQUIRE(cond)                                                                          \
  do                                                                                           \
  {                                                                                            \
    if (!(cond))                                                                               \
    {                                                                                          \
      std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond);                   \
      ++g_iTestsFailed;                                                                        \
      return;                                                                                  \
    }                                                                                          \
  } while (false)

#define RUN_TEST(fn)                                                                           \
  do                                                                                           \
  {                                                                                            \
    ++g_iTestsRun;                                                                             \
    const int iBefore = g_iTestsFailed;                                                        \
    fn();                                                                                      \
    if (g_iTestsFailed == iBefore)                                                             \
    {                                                                                          \
      std::printf("PASS: %s\n", #fn);                                                          \
    }                                                                                          \
  } while (false)

[[nodiscard]] bool NearlyEq(float _fA, float _fB, float _fEps = 1.0e-4f) noexcept
{
  return std::isfinite(_fA) && std::isfinite(_fB) && (std::fabs(_fA - _fB) <= _fEps);
}

[[nodiscard]] bool InitStorage(
    CParticleStorage& _roStorage,
    uint32_t _uMaxParticles,
    const ChannelId* _puChannels,
    uint32_t _uChannelCount,
    uint64_t _uSeed = kDefaultPcg32Seed,
    const CChannelRegistry* _pRegistry = nullptr) noexcept
{
  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = _uMaxParticles;
  oCfg.m_eCompactionMode = ECompactionMode::OverwriteAndPop;
  oCfg.m_eOverflowPolicy = EOverflowPolicy::DropNew;
  oCfg.m_uSeed = _uSeed;
  oCfg.m_uStream = kDefaultPcg32Stream;
  oCfg.m_puChannels = _puChannels;
  oCfg.m_uChannelCount = _uChannelCount;
  oCfg.m_pRegistry = _pRegistry;
  return _roStorage.Initialize(oCfg);
}

[[nodiscard]] SParticleSetAssetDesc MakeFullSetDesc(
    uint32_t _uMaxParticles,
    ECompactionMode _eMode = ECompactionMode::OverwriteAndPop)
{
  SParticleSetAssetDesc oSet{};
  oSet.m_sName = "SamplerSet";
  oSet.m_uMaxParticles = _uMaxParticles;
  oSet.m_eCompactionMode = _eMode;
  oSet.m_eOverflowPolicy = EOverflowPolicy::DropNew;
  oSet.m_fDuration = 10.0f;
  oSet.m_bLoop = true;
  oSet.m_uSimChunkSize = kTransientChunkSize128;

  (void)oSet.AddChannel(EBuiltInChannel::ParticleId);
  (void)oSet.AddChannel(EBuiltInChannel::RibbonId);
  (void)oSet.AddChannel(EBuiltInChannel::Flags);
  (void)oSet.AddChannel(EBuiltInChannel::Age);
  (void)oSet.AddChannel(EBuiltInChannel::Lifetime);
  (void)oSet.AddChannel(EBuiltInChannel::PosX);
  (void)oSet.AddChannel(EBuiltInChannel::PosY);
  (void)oSet.AddChannel(EBuiltInChannel::PosZ);
  (void)oSet.AddChannel(EBuiltInChannel::VelX);
  (void)oSet.AddChannel(EBuiltInChannel::VelY);
  (void)oSet.AddChannel(EBuiltInChannel::VelZ);
  (void)oSet.AddChannel(EBuiltInChannel::AccX);
  (void)oSet.AddChannel(EBuiltInChannel::AccY);
  (void)oSet.AddChannel(EBuiltInChannel::AccZ);
  (void)oSet.AddChannel(EBuiltInChannel::ColorR);
  (void)oSet.AddChannel(EBuiltInChannel::ColorG);
  (void)oSet.AddChannel(EBuiltInChannel::ColorB);
  (void)oSet.AddChannel(EBuiltInChannel::ColorA);
  (void)oSet.AddChannel(EBuiltInChannel::SizeX);
  (void)oSet.AddChannel(EBuiltInChannel::SizeY);
  (void)oSet.AddChannel(EBuiltInChannel::SizeZ);
  (void)oSet.AddChannel(EBuiltInChannel::RotX);
  (void)oSet.AddChannel(EBuiltInChannel::RotY);
  (void)oSet.AddChannel(EBuiltInChannel::RotZ);
  (void)oSet.AddChannel(EBuiltInChannel::RotW);
  (void)oSet.AddChannel(EBuiltInChannel::Roll);
  (void)oSet.AddChannel(EBuiltInChannel::AngVelX);
  (void)oSet.AddChannel(EBuiltInChannel::AngVelY);
  (void)oSet.AddChannel(EBuiltInChannel::AngVelZ);
  (void)oSet.AddChannel(EBuiltInChannel::SubUvFrame);
  return oSet;
}

// -----------------------------------------------------------------------------
// 1. All 5 InterpolationModes (including edge-case guards)
// -----------------------------------------------------------------------------
void TestInterpolationModes()
{
  CChannelRegistry oReg{};
  const ChannelId uHeatCh = oReg.RegisterChannel(
      "Particle.Heat",
      EChannelScalarType::Float32,
      SChannelDefaultValue::FromFloat(0.0f));
  REQUIRE(uHeatCh != kInvalidChannelId);

  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::Lifetime),
      uHeatCh
  };

  CParticleStorage oStorage{};
  REQUIRE(InitStorage(
      oStorage,
      4u,
      aChannels,
      static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0])),
      1234ULL,
      &oReg));

  const SSpawnResult oSpawn = oStorage.Spawn(4u);
  REQUIRE(oSpawn.m_uSpawnedCount == 4u);

  CChannelStore& roStore = oStorage.GetStore();
  float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);
  float* pfLife = roStore.GetFloat(EBuiltInChannel::Lifetime);
  float* pfHeat = roStore.GetFloat(uHeatCh);

  pfAge[0] = 0.0f;  pfLife[0] = 2.0f;  pfHeat[0] = 10.0f;
  pfAge[1] = 1.0f;  pfLife[1] = 2.0f;  pfHeat[1] = 15.0f;
  pfAge[2] = 2.0f;  pfLife[2] = 2.0f;  pfHeat[2] = 25.0f;
  pfAge[3] = 0.5f;  pfLife[3] = 0.0f;  pfHeat[3] = 5.0f; // Zero lifetime guard

  STransientScratchPad128 oScratch{};
  CVfxBlackboard oBlackboard{};
  const Mat4 m4Id = Mat4::Identity();
  const Vec3 v3Zero = Vec3::Zero();

  SParticleSimContext oCtx{
      oStorage,
      oScratch,
      oBlackboard,
      CNullDataProvider::GetDefault(),
      m4Id,
      m4Id,
      v3Zero,
      oStorage.GetActiveSpans(),
      0.016f,  // StepDt
      2.5f,    // SystemAge
      10.0f,   // SystemDuration -> 0.25
      3.0f,    // SetAge
      6.0f,    // SetDuration -> 0.50
      0u,
      128u,
      ESimulationSpace::World,
      nullptr};

  SSpanChunk oChunk{0u, 4u, 0u, 0u};
  float afOut[4]{};

  // Mode 1: DeltaTime
  EvaluateInterpolationInputChunk(SInterpolationInput::MakeDeltaTime(), oCtx, oChunk, afOut);
  for (uint32_t i = 0u; i < 4u; ++i)
  {
    REQUIRE(NearlyEq(afOut[i], 0.016f));
  }

  // Mode 2: SystemLifetime
  EvaluateInterpolationInputChunk(SInterpolationInput::MakeSystemLifetime(), oCtx, oChunk, afOut);
  for (uint32_t i = 0u; i < 4u; ++i)
  {
    REQUIRE(NearlyEq(afOut[i], 0.25f));
  }

  // Mode 3: SetLifetime
  EvaluateInterpolationInputChunk(SInterpolationInput::MakeSetLifetime(), oCtx, oChunk, afOut);
  for (uint32_t i = 0u; i < 4u; ++i)
  {
    REQUIRE(NearlyEq(afOut[i], 0.50f));
  }

  // Mode 4: ParticleLifetime (slot 3 has lifetime == 0 -> safe 1.0f / finite, no NaN)
  EvaluateInterpolationInputChunk(SInterpolationInput::MakeParticleLifetime(), oCtx, oChunk, afOut);
  REQUIRE(NearlyEq(afOut[0], 0.0f));
  REQUIRE(NearlyEq(afOut[1], 0.5f));
  REQUIRE(NearlyEq(afOut[2], 1.0f));
  REQUIRE(std::isfinite(afOut[3]));

  // Mode 5: NormalizedAttribute (range [10, 20] clamped)
  EvaluateInterpolationInputChunk(
      SInterpolationInput::MakeNormalizedAttribute(uHeatCh, 10.0f, 20.0f, true),
      oCtx,
      oChunk,
      afOut);
  REQUIRE(NearlyEq(afOut[0], 0.0f));
  REQUIRE(NearlyEq(afOut[1], 0.5f));
  REQUIRE(NearlyEq(afOut[2], 1.0f));
  REQUIRE(NearlyEq(afOut[3], 0.0f));

  // Anti-NaN guard: min == max in NormalizedAttribute
  EvaluateInterpolationInputChunk(
      SInterpolationInput::MakeNormalizedAttribute(uHeatCh, 10.0f, 10.0f, true),
      oCtx,
      oChunk,
      afOut);
  for (uint32_t i = 0u; i < 4u; ++i)
  {
    REQUIRE(NearlyEq(afOut[i], 0.0f));
  }
}

// -----------------------------------------------------------------------------
// 2. Generation Samplers: GaussianRandom, WeightedChoice, ParticleHash
// -----------------------------------------------------------------------------
void TestGenerationSamplers()
{
  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::SizeX)
  };

  constexpr uint32_t kCount = 4096u;
  CParticleStorage oStorage{};
  REQUIRE(InitStorage(oStorage, kCount, aChannels, 3u, 0x12345678ULL));
  REQUIRE(oStorage.Spawn(kCount).m_uSpawnedCount == kCount);

  STransientScratchPad128 oScratch{};
  CVfxBlackboard oBb{};
  const Mat4 m4Id = Mat4::Identity();
  const Vec3 v3Zero = Vec3::Zero();
  SParticleSimContext oCtx{
      oStorage,
      oScratch,
      oBb,
      CNullDataProvider::GetDefault(),
      m4Id,
      m4Id,
      v3Zero,
      oStorage.GetActiveSpans(),
      0.016f,
      0.0f,
      1.0f,
      0.0f,
      1.0f,
      0u,
      128u,
      ESimulationSpace::World,
      nullptr};

  // GaussianRandom: Box-Muller over 4096 samples (zero NaNs, mean ~ 5.0, stdDev ~ 2.0)
  SGaussianRandomSamplerDesc oGauss{};
  oGauss.m_fMean = 5.0f;
  oGauss.m_fStdDev = 2.0f;
  oGauss.m_bClamp = false;

  double dSum = 0.0;
  double dSumSq = 0.0;
  SSpanChunkCursor oCursor(oCtx.m_oTargetSpans, 128u);
  SSpanChunk oChunk{};
  float afTmp[128]{};
  while (oCursor.Next(oChunk))
  {
    SampleGaussianRandomFloatChunk(&oGauss, oCtx, oChunk, afTmp);
    for (uint32_t i = 0u; i < oChunk.m_uCount; ++i)
    {
      REQUIRE(std::isfinite(afTmp[i]));
      dSum += static_cast<double>(afTmp[i]);
      dSumSq += static_cast<double>(afTmp[i]) * static_cast<double>(afTmp[i]);
    }
  }
  const double dMean = dSum / static_cast<double>(kCount);
  const double dVar = (dSumSq / static_cast<double>(kCount)) - (dMean * dMean);
  REQUIRE(std::fabs(dMean - 5.0) < 0.15);
  REQUIRE(std::fabs(std::sqrt(dVar) - 2.0) < 0.15);

  // WeightedChoice: weights [0.1, 0.7, 0.2] -> values [10, 20, 30]
  SWeightedChoiceSamplerDesc oChoice{};
  oChoice.m_uCount = 3u;
  oChoice.m_afValues[0] = 10.0f; oChoice.m_afWeights[0] = 0.1f;
  oChoice.m_afValues[1] = 20.0f; oChoice.m_afWeights[1] = 0.7f;
  oChoice.m_afValues[2] = 30.0f; oChoice.m_afWeights[2] = 0.2f;

  uint32_t uHits0 = 0u;
  uint32_t uHits1 = 0u;
  uint32_t uHits2 = 0u;
  SSpanChunkCursor oCursor2(oCtx.m_oTargetSpans, 128u);
  while (oCursor2.Next(oChunk))
  {
    SampleWeightedChoiceFloatChunk(&oChoice, oCtx, oChunk, afTmp);
    for (uint32_t i = 0u; i < oChunk.m_uCount; ++i)
    {
      if (NearlyEq(afTmp[i], 10.0f)) { ++uHits0; }
      else if (NearlyEq(afTmp[i], 20.0f)) { ++uHits1; }
      else if (NearlyEq(afTmp[i], 30.0f)) { ++uHits2; }
      else { REQUIRE(false); }
    }
  }
  REQUIRE((uHits0 + uHits1 + uHits2) == kCount);
  REQUIRE(uHits1 > uHits2);
  REQUIRE(uHits2 > uHits0);

  // ParticleHash: stable after OverwriteAndPop kills slot 0 (which moves last particle into slot 0)
  SParticleHashSamplerDesc oHash{};
  oHash.m_fMin = 2.0f;
  oHash.m_fMax = 6.0f;
  oHash.m_uSalt = 42u;

  const uint32_t* puIds = oStorage.GetStore().GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t uLastIdBefore = puIds[kCount - 1u];

  SSpanChunk oLastChunk{kCount - 1u, 1u, 0u, 0u};
  float fHashBefore = 0.0f;
  SampleParticleHashFloatChunk(&oHash, oCtx, oLastChunk, &fHashBefore);
  REQUIRE((fHashBefore >= 2.0f) && (fHashBefore <= 6.0f));

  // Kill slot 0 -> last particle relocates to slot 0
  REQUIRE(oStorage.KillAt(0u));
  REQUIRE(puIds[0u] == uLastIdBefore);

  SSpanChunk oSlot0Chunk{0u, 1u, 0u, 0u};
  float fHashAfter = 0.0f;
  SampleParticleHashFloatChunk(&oHash, oCtx, oSlot0Chunk, &fHashAfter);
  REQUIRE(fHashBefore == fHashAfter);
}

// -----------------------------------------------------------------------------
// 3. Curves & Remap: Linear (Easing), CurveLUT, ColorGradientLUT (HDR), Remap
// -----------------------------------------------------------------------------
void TestCurvesAndRemap()
{
  REQUIRE(NearlyEq(EvaluateEasing(0.5f, EEasingMode::Linear), 0.5f));
  REQUIRE(NearlyEq(EvaluateEasing(0.5f, EEasingMode::SmoothStep), 0.5f));
  REQUIRE(NearlyEq(EvaluateEasing(0.25f, EEasingMode::SmoothStep), 0.15625f));
  REQUIRE(NearlyEq(EvaluateEasing(0.5f, EEasingMode::EaseIn), 0.25f));
  REQUIRE(NearlyEq(EvaluateEasing(0.5f, EEasingMode::EaseOut), 0.75f));

  CCurveLut oCurve{};
  const SCurveKeyframe aKeys[2] = {
      {0.0f, 1.0f, ECurveInterpolation::Linear, {}},
      {1.0f, 5.0f, ECurveInterpolation::Linear, {}}
  };
  REQUIRE(oCurve.Bake(aKeys, 2u, 64u));

  CColorGradientLut oGrad{};
  const SColorGradientKeyframe aGradKeys[2] = {
      {Vec4(4.0f, 2.0f, 0.5f, 1.0f), 0.0f, ECurveInterpolation::Linear, {}},
      {Vec4(0.0f, 0.0f, 0.0f, 0.0f), 1.0f, ECurveInterpolation::Linear, {}}
  };
  REQUIRE(oGrad.Bake(aGradKeys, 2u, 64u));

  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::Lifetime)
  };
  CParticleStorage oStorage{};
  REQUIRE(InitStorage(oStorage, 3u, aChannels, 2u));
  REQUIRE(oStorage.Spawn(3u).m_uSpawnedCount == 3u);
  float* pfAge = oStorage.GetStore().GetFloat(EBuiltInChannel::Age);
  float* pfLife = oStorage.GetStore().GetFloat(EBuiltInChannel::Lifetime);
  pfAge[0] = 0.0f; pfLife[0] = 2.0f;
  pfAge[1] = 1.0f; pfLife[1] = 2.0f;
  pfAge[2] = 2.0f; pfLife[2] = 2.0f;

  STransientScratchPad128 oScratch{};
  CVfxBlackboard oBb{};
  const Mat4 m4Id = Mat4::Identity();
  const Vec3 v3Zero = Vec3::Zero();
  SParticleSimContext oCtx{
      oStorage, oScratch, oBb, CNullDataProvider::GetDefault(),
      m4Id, m4Id, v3Zero, oStorage.GetActiveSpans(),
      0.016f, 0.0f, 1.0f, 0.0f, 1.0f, 0u, 128u, ESimulationSpace::World, nullptr};
  SSpanChunk oChunk{0u, 3u, 0u, 0u};

  // CurveLUT
  SCurveLutSamplerDesc oCurveDesc{};
  oCurveDesc.m_pLut = &oCurve;
  oCurveDesc.m_oInput = SInterpolationInput::MakeParticleLifetime();
  oCurveDesc.m_fScale = 2.0f;
  oCurveDesc.m_fBias = 0.5f;
  float afOut[3]{};
  SampleCurveLutFloatChunk(&oCurveDesc, oCtx, oChunk, afOut);
  REQUIRE(NearlyEq(afOut[0], 2.5f));
  REQUIRE(NearlyEq(afOut[1], 6.5f));
  REQUIRE(NearlyEq(afOut[2], 10.5f));

  // ColorGradientLUT (HDR > 1.0 preserved)
  SColorGradientLutSamplerDesc oGradDesc{};
  oGradDesc.m_pLut = &oGrad;
  oGradDesc.m_oInput = SInterpolationInput::MakeParticleLifetime();
  float afR[3]{}, afG[3]{}, afB[3]{}, afA[3]{};
  SampleColorGradientLutVec4Chunk(&oGradDesc, oCtx, oChunk, afR, afG, afB, afA);
  REQUIRE(NearlyEq(afR[0], 4.0f));
  REQUIRE(NearlyEq(afG[0], 2.0f));
  REQUIRE(NearlyEq(afR[1], 2.0f, 0.05f));
  REQUIRE(NearlyEq(afA[2], 0.0f));

  // Remap (normal + anti-NaN degenerate range)
  SRemapSamplerDesc oRemap{};
  oRemap.m_oInput = SInterpolationInput::MakeParticleLifetime();
  oRemap.m_fInMin = 0.25f;
  oRemap.m_fInMax = 0.75f;
  oRemap.m_fOutMin = 10.0f;
  oRemap.m_fOutMax = 20.0f;
  oRemap.m_bClamp = true;
  SampleRemapFloatChunk(&oRemap, oCtx, oChunk, afOut);
  REQUIRE(NearlyEq(afOut[0], 10.0f));
  REQUIRE(NearlyEq(afOut[1], 15.0f));
  REQUIRE(NearlyEq(afOut[2], 20.0f));

  oRemap.m_fInMax = oRemap.m_fInMin;
  SampleRemapFloatChunk(&oRemap, oCtx, oChunk, afOut);
  REQUIRE(NearlyEq(afOut[1], 10.0f));
}

// -----------------------------------------------------------------------------
// 4. Noise & Organic Motion: SimplexNoise 1D/3D, CurlNoise3D, Oscillator
// -----------------------------------------------------------------------------
void TestNoiseAndOscillator()
{
  // SimplexNoise 1D & 3D range & determinism
  for (int i = -50; i <= 50; ++i)
  {
    const float fX = static_cast<float>(i) * 0.17f;
    const float fN1 = SimplexNoise1D(fX, 7u);
    REQUIRE(std::isfinite(fN1) && (fN1 >= -1.0f) && (fN1 <= 1.0f));
    REQUIRE(fN1 == SimplexNoise1D(fX, 7u));

    const float fN3 = SimplexNoise3D(fX, fX * 0.5f, -fX * 0.3f, 13u);
    REQUIRE(std::isfinite(fN3) && (fN3 >= -1.0f) && (fN3 <= 1.0f));
    REQUIRE(fN3 == SimplexNoise3D(fX, fX * 0.5f, -fX * 0.3f, 13u));
  }

  // CurlNoise3D: real divergence-free check (div(curl(Psi)) ~ 0) + tiny epsilon guard
  const Vec3 v3P(1.23f, -2.45f, 0.78f);
  const Vec3 v3C = CurlNoise3D(v3P, 0.01f, 99u);
  REQUIRE(std::isfinite(v3C.m_fX) && std::isfinite(v3C.m_fY) && std::isfinite(v3C.m_fZ));
  REQUIRE(v3C.LengthSquared() > 1.0e-6f);

  const float fH = 0.005f;
  const float fDCx_dX = (CurlNoise3D(v3P + Vec3(fH, 0.0f, 0.0f), 0.01f, 99u).m_fX -
                         CurlNoise3D(v3P - Vec3(fH, 0.0f, 0.0f), 0.01f, 99u).m_fX) / (2.0f * fH);
  const float fDCy_dY = (CurlNoise3D(v3P + Vec3(0.0f, fH, 0.0f), 0.01f, 99u).m_fY -
                         CurlNoise3D(v3P - Vec3(0.0f, fH, 0.0f), 0.01f, 99u).m_fY) / (2.0f * fH);
  const float fDCz_dZ = (CurlNoise3D(v3P + Vec3(0.0f, 0.0f, fH), 0.01f, 99u).m_fZ -
                         CurlNoise3D(v3P - Vec3(0.0f, 0.0f, fH), 0.01f, 99u).m_fZ) / (2.0f * fH);
  const float fDiv = fDCx_dX + fDCy_dY + fDCz_dZ;
  REQUIRE(std::fabs(fDiv) < 0.05f);

  // Zero/negative epsilon guard
  const Vec3 v3Safe = CurlNoise3D(v3P, 0.0f, 99u);
  REQUIRE(std::isfinite(v3Safe.m_fX) && std::isfinite(v3Safe.m_fY) && std::isfinite(v3Safe.m_fZ));

  // Oscillator: Sin, Triangle, Sawtooth
  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::Lifetime)
  };
  CParticleStorage oStorage{};
  REQUIRE(InitStorage(oStorage, 4u, aChannels, 2u));
  REQUIRE(oStorage.Spawn(4u).m_uSpawnedCount == 4u);
  float* pfAge = oStorage.GetStore().GetFloat(EBuiltInChannel::Age);
  float* pfLife = oStorage.GetStore().GetFloat(EBuiltInChannel::Lifetime);
  pfAge[0] = 0.0f;  pfLife[0] = 1.0f;
  pfAge[1] = 0.25f; pfLife[1] = 1.0f;
  pfAge[2] = 0.5f;  pfLife[2] = 1.0f;
  pfAge[3] = 0.75f; pfLife[3] = 1.0f;

  STransientScratchPad128 oScratch{};
  CVfxBlackboard oBb{};
  const Mat4 m4Id = Mat4::Identity();
  const Vec3 v3Zero = Vec3::Zero();
  SParticleSimContext oCtx{
      oStorage, oScratch, oBb, CNullDataProvider::GetDefault(),
      m4Id, m4Id, v3Zero, oStorage.GetActiveSpans(),
      0.016f, 0.0f, 1.0f, 0.0f, 1.0f, 0u, 128u, ESimulationSpace::World, nullptr};
  SSpanChunk oChunk{0u, 4u, 0u, 0u};

  float afOut[4]{};
  SOscillatorSamplerDesc oOsc{};
  oOsc.m_oInput = SInterpolationInput::MakeParticleLifetime();
  oOsc.m_fFrequency = 1.0f;
  oOsc.m_fAmplitude = 1.0f;

  oOsc.m_eWaveform = EOscillatorWaveform::Sin;
  SampleOscillatorFloatChunk(&oOsc, oCtx, oChunk, afOut);
  REQUIRE(NearlyEq(afOut[0], 0.0f));
  REQUIRE(NearlyEq(afOut[1], 1.0f));
  REQUIRE(NearlyEq(afOut[2], 0.0f));
  REQUIRE(NearlyEq(afOut[3], -1.0f));

  oOsc.m_eWaveform = EOscillatorWaveform::Triangle;
  SampleOscillatorFloatChunk(&oOsc, oCtx, oChunk, afOut);
  REQUIRE(NearlyEq(afOut[0], -1.0f));
  REQUIRE(NearlyEq(afOut[1], 0.0f));
  REQUIRE(NearlyEq(afOut[2], 1.0f));
  REQUIRE(NearlyEq(afOut[3], 0.0f));

  oOsc.m_eWaveform = EOscillatorWaveform::Sawtooth;
  SampleOscillatorFloatChunk(&oOsc, oCtx, oChunk, afOut);
  REQUIRE(NearlyEq(afOut[0], -1.0f));
  REQUIRE(NearlyEq(afOut[1], -0.5f));
  REQUIRE(NearlyEq(afOut[2], 0.0f));
  REQUIRE(NearlyEq(afOut[3], 0.5f));
}

// -----------------------------------------------------------------------------
// 5. Kinematics, Forces & Orientation Anti-NaN Edge Cases
// -----------------------------------------------------------------------------
void TestKinematicsForcesAndOrientation()
{
  SParticleSetAssetDesc oSet = MakeFullSetDesc(4u);

  SUpdateDragModuleDesc oDrag{};
  oDrag.m_fDrag = 10.0f; // Large drag

  SUpdateAngularDragModuleDesc oAngDrag{};
  oAngDrag.m_fDrag = 10.0f;

  SUpdatePointForceModuleDesc oPointForce{};
  oPointForce.m_v3Position = Vec3(0.0f, 0.0f, 0.0f);
  oPointForce.m_fStrength = 10.0f;
  oPointForce.m_fEpsilon = 0.0f; // Clamped safely internally

  SUpdateVortexModuleDesc oVortex{};
  oVortex.m_v3Center = Vec3(0.0f, 0.0f, 0.0f);
  oVortex.m_v3Axis = Vec3::Up();
  oVortex.m_fTangentialStrength = 5.0f;
  oVortex.m_fRadialPull = 1.0f;
  oVortex.m_fEpsilon = 0.0f;

  SUpdateRotationFacingVelocityModuleDesc oFaceVel{};
  oFaceVel.m_v3ReferenceUp = Vec3::Up();

  SUpdateStretchByVelocityModuleDesc oStretch{};
  oStretch.m_v3BaseSize = Vec3(1.0f, 1.0f, 1.0f);
  oStretch.m_fVelocityScale = 0.5f;
  oStretch.m_fMinStretch = 1.0f;
  oStretch.m_fMaxStretch = 4.0f;
  oStretch.m_uStretchAxis = 1u;

  CParticleStorage oStorage{};
  REQUIRE(InitStorage(oStorage, 4u, oSet.m_aoChannels, oSet.m_uChannelCount));
  REQUIRE(oStorage.Spawn(4u).m_uSpawnedCount == 4u);

  CChannelStore& roStore = oStorage.GetStore();
  float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  float* pfAccX = roStore.GetFloat(EBuiltInChannel::AccX);
  float* pfAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  float* pfAccZ = roStore.GetFloat(EBuiltInChannel::AccZ);
  float* pfRotX = roStore.GetFloat(EBuiltInChannel::RotX);
  float* pfRotY = roStore.GetFloat(EBuiltInChannel::RotY);
  float* pfRotZ = roStore.GetFloat(EBuiltInChannel::RotZ);
  float* pfRotW = roStore.GetFloat(EBuiltInChannel::RotW);
  float* pfAngZ = roStore.GetFloat(EBuiltInChannel::AngVelZ);
  float* pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);

  // Slot 0: at origin (dist == 0 for PointForce & Vortex), velocity == 0 (zero-vel guard for RotationFacingVelocity)
  pfPosX[0] = 0.0f; pfPosY[0] = 0.0f; pfPosZ[0] = 0.0f;
  pfVelX[0] = 0.0f; pfVelY[0] = 0.0f; pfVelZ[0] = 0.0f;
  pfRotX[0] = 0.0f; pfRotY[0] = 0.0f; pfRotZ[0] = 0.0f; pfRotW[0] = 1.0f;
  pfAngZ[0] = 4.0f;

  // Slot 1: velocity parallel to ReferenceUp (0, +5, 0) -> collinear-up guard
  pfPosX[1] = 2.0f; pfPosY[1] = 0.0f; pfPosZ[1] = 0.0f;
  pfVelX[1] = 0.0f; pfVelY[1] = 5.0f; pfVelZ[1] = 0.0f;
  pfAngZ[1] = -3.0f;

  // Slot 2: velocity antiparallel to ReferenceUp (0, -10, 0) -> collinear-up guard + max stretch clamp
  pfPosX[2] = 0.0f; pfPosY[2] = 3.0f; pfPosZ[2] = 0.0f; // On vortex axis (radial dist == 0)
  pfVelX[2] = 0.0f; pfVelY[2] = -10.0f; pfVelZ[2] = 0.0f;
  pfAngZ[2] = 8.0f;

  // Slot 3: general velocity (3, 0, -4) -> speed 5
  pfPosX[3] = 1.0f; pfPosY[3] = 0.0f; pfPosZ[3] = 0.0f;
  pfVelX[3] = 3.0f; pfVelY[3] = 0.0f; pfVelZ[3] = -4.0f;
  pfAngZ[3] = 2.0f;

  STransientScratchPad128 oScratch{};
  CVfxBlackboard oBb{};
  const Mat4 m4Id = Mat4::Identity();
  const Vec3 v3Zero = Vec3::Zero();
  const float fHugeDt = 25.0f;

  SParticleSimContext oCtx{
      oStorage, oScratch, oBb, CNullDataProvider::GetDefault(),
      m4Id, m4Id, v3Zero, oStorage.GetActiveSpans(),
      fHugeDt, 0.0f, 1.0f, 0.0f, 1.0f, 0u, 128u, ESimulationSpace::World, nullptr};
  SSpanChunk oChunk{0u, 4u, 0u, 0u};

  // Drag with huge dt must not reverse velocity after vel += acc * dt
  ExecuteUpdateDrag(&oDrag, oCtx, oChunk);
  for (uint32_t i = 0u; i < 4u; ++i)
  {
    const float fNextVy = pfVelY[i] + (pfAccY[i] * fHugeDt);
    REQUIRE(std::isfinite(fNextVy));
    if (pfVelY[i] > 0.0f) { REQUIRE(fNextVy >= -1.0e-5f); }
    if (pfVelY[i] < 0.0f) { REQUIRE(fNextVy <= 1.0e-5f); }
    pfAccX[i] = 0.0f; pfAccY[i] = 0.0f; pfAccZ[i] = 0.0f;
  }

  // AngularDrag with huge dt decays exponentially without reversing sign
  ExecuteUpdateAngularDrag(&oAngDrag, oCtx, oChunk);
  REQUIRE(std::isfinite(pfAngZ[0]) && (pfAngZ[0] >= 0.0f) && (pfAngZ[0] < 4.0f));
  REQUIRE(std::isfinite(pfAngZ[1]) && (pfAngZ[1] <= 0.0f) && (pfAngZ[1] > -3.0f));

  // PointForce at distance 0 (slot 0) -> 0 force, no NaN; slot 1 at (+2,0,0) -> pulled toward -X
  ExecuteUpdatePointForce(&oPointForce, oCtx, oChunk);
  REQUIRE(NearlyEq(pfAccX[0], 0.0f) && NearlyEq(pfAccY[0], 0.0f) && NearlyEq(pfAccZ[0], 0.0f));
  REQUIRE(std::isfinite(pfAccX[1]) && (pfAccX[1] < 0.0f));
  for (uint32_t i = 0u; i < 4u; ++i)
  {
    pfAccX[i] = 0.0f; pfAccY[i] = 0.0f; pfAccZ[i] = 0.0f;
  }

  // Vortex at origin (slot 0) and on axis (slot 2) -> 0 NaN; slot 1 at (+2,0,0) with axis +Y -> tangent is -Z
  ExecuteUpdateVortex(&oVortex, oCtx, oChunk);
  REQUIRE(NearlyEq(pfAccX[0], 0.0f) && NearlyEq(pfAccY[0], 0.0f) && NearlyEq(pfAccZ[0], 0.0f));
  REQUIRE(NearlyEq(pfAccX[2], 0.0f) && NearlyEq(pfAccY[2], 0.0f) && NearlyEq(pfAccZ[2], 0.0f));
  REQUIRE(std::isfinite(pfAccZ[1]) && (pfAccZ[1] < 0.0f)); // Cross((0,1,0), (1,0,0)) = (0,0,-1)
  REQUIRE(std::isfinite(pfAccX[1]) && (pfAccX[1] < 0.0f)); // Radial pull inward toward -X

  // RotationFacingVelocity: zero-velocity guard, collinear-up guard, and forward alignment
  ExecuteUpdateRotationFacingVelocity(&oFaceVel, oCtx, oChunk);
  // Slot 0 preserved identity
  REQUIRE(NearlyEq(pfRotW[0], 1.0f));
  for (uint32_t i = 0u; i < 4u; ++i)
  {
    const Quat q(pfRotX[i], pfRotY[i], pfRotZ[i], pfRotW[i]);
    REQUIRE(std::isfinite(q.m_fX) && std::isfinite(q.m_fY) && std::isfinite(q.m_fZ) && std::isfinite(q.m_fW));
    REQUIRE(NearlyEq(q.Length(), 1.0f, 1.0e-3f));
  }
  const Quat q1(pfRotX[1], pfRotY[1], pfRotZ[1], pfRotW[1]);
  const Vec3 v3Fwd1 = q1.Rotate(Vec3::Forward());
  REQUIRE(NearlyEq(v3Fwd1.m_fX, 0.0f, 1.0e-3f) && NearlyEq(v3Fwd1.m_fY, 1.0f, 1.0e-3f) && NearlyEq(v3Fwd1.m_fZ, 0.0f, 1.0e-3f));

  const Quat q2(pfRotX[2], pfRotY[2], pfRotZ[2], pfRotW[2]);
  const Vec3 v3Fwd2 = q2.Rotate(Vec3::Forward());
  REQUIRE(NearlyEq(v3Fwd2.m_fY, -1.0f, 1.0e-3f));

  const Quat q3(pfRotX[3], pfRotY[3], pfRotZ[3], pfRotW[3]);
  const Vec3 v3Fwd3 = q3.Rotate(Vec3::Forward());
  REQUIRE(NearlyEq(v3Fwd3.m_fX, 0.6f, 1.0e-3f) && NearlyEq(v3Fwd3.m_fY, 0.0f, 1.0e-3f) && NearlyEq(v3Fwd3.m_fZ, -0.8f, 1.0e-3f));

  // StretchByVelocity: slot 0 speed 0 -> 1.0; slot 1 speed 5 -> 3.5; slot 2 speed 10 -> clamped 4.0
  ExecuteUpdateStretchByVelocity(&oStretch, oCtx, oChunk);
  REQUIRE(NearlyEq(pfSizeY[0], 1.0f));
  REQUIRE(NearlyEq(pfSizeY[1], 3.5f));
  REQUIRE(NearlyEq(pfSizeY[2], 4.0f));
  REQUIRE(NearlyEq(pfSizeY[3], 3.5f));
}

// -----------------------------------------------------------------------------
// 6. Textures & External: Flipbook (UV Clamp + Blending), RandomSubUV, BlackboardParam
// -----------------------------------------------------------------------------
void TestFlipbookRandomSubUvAndBlackboard()
{
  // Flipbook UV clamp anti-bleeding on 4x4 atlas (cell size = 0.25) with half-texel inset
  const float fInset = 0.5f / 256.0f;
  const SFlipbookSample oSample = EvaluateFlipbookSample(
      0.5f, 4u, 4u, 16u, 0u, 1.0f, false, true, fInset, fInset);
  // 0.5 * 15 = 7.5 -> frame0 = 7, frame1 = 8, blend = 0.5
  REQUIRE(oSample.m_uFrame0 == 7u);
  REQUIRE(oSample.m_uFrame1 == 8u);
  REQUIRE(NearlyEq(oSample.m_fBlend, 0.5f));
  // Cell 7 is col=3, row=1 -> raw U in [0.75, 1.0], raw V in [0.25, 0.5]
  REQUIRE(oSample.m_oUv0.m_fU0 > 0.75f);
  REQUIRE(oSample.m_oUv0.m_fU1 < 1.0f);
  REQUIRE(oSample.m_oUv0.m_fV0 > 0.25f);
  REQUIRE(oSample.m_oUv0.m_fV1 < 0.5f);
  REQUIRE(oSample.m_oUv0.m_fU0 < oSample.m_oUv0.m_fU1);
  REQUIRE(oSample.m_oUv0.m_fV0 < oSample.m_oUv0.m_fV1);

  // Non-blending mode sets blend == 0
  const SFlipbookSample oNoBlend = EvaluateFlipbookSample(
      0.5f, 4u, 4u, 16u, 0u, 1.0f, false, false, fInset, fInset);
  REQUIRE(oNoBlend.m_uFrame0 == 7u);
  REQUIRE(NearlyEq(oNoBlend.m_fBlend, 0.0f));

  // RandomSubUV & BlackboardParam
  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::SubUvFrame)
  };
  CParticleStorage oStorage{};
  REQUIRE(InitStorage(oStorage, 8u, aChannels, 2u));
  REQUIRE(oStorage.Spawn(8u).m_uSpawnedCount == 8u);

  CVfxBlackboard oParentBb{};
  const ParamId uWindId = HashParamName("WindForce");
  const ParamId uMissingId = HashParamName("DoesNotExist");
  REQUIRE(oParentBb.SetVec3(uWindId, Vec3(1.5f, 2.5f, -3.5f)));

  CVfxBlackboard oChildBb(&oParentBb);
  STransientScratchPad128 oScratch{};
  const Mat4 m4Id = Mat4::Identity();
  const Vec3 v3Zero = Vec3::Zero();
  SParticleSimContext oCtx{
      oStorage, oScratch, oChildBb, CNullDataProvider::GetDefault(),
      m4Id, m4Id, v3Zero, oStorage.GetActiveSpans(),
      0.016f, 0.0f, 1.0f, 0.0f, 1.0f, 0u, 128u, ESimulationSpace::World, nullptr};
  SSpanChunk oChunk{0u, 8u, 0u, 0u};

  SRandomSubUvSamplerDesc oSubUv{};
  oSubUv.m_uColumns = 4u;
  oSubUv.m_uRows = 4u;
  oSubUv.m_uFrameCount = 16u;
  oSubUv.m_uSalt = 7u;
  float afFrames[8]{};
  SampleRandomSubUvFloatChunk(&oSubUv, oCtx, oChunk, afFrames);
  for (uint32_t i = 0u; i < 8u; ++i)
  {
    REQUIRE((afFrames[i] >= 0.0f) && (afFrames[i] <= 15.0f));
    REQUIRE(NearlyEq(afFrames[i], std::floor(afFrames[i])));
  }

  SBlackboardParamSamplerDesc oBbVec3{};
  oBbVec3.m_uParamId = uWindId;
  oBbVec3.m_v4Fallback = Vec4(9.0f, 9.0f, 9.0f, 9.0f);
  float afX[8]{}, afY[8]{}, afZ[8]{};
  SampleBlackboardVec3Chunk(&oBbVec3, oCtx, oChunk, afX, afY, afZ);
  REQUIRE(NearlyEq(afX[0], 1.5f) && NearlyEq(afY[0], 2.5f) && NearlyEq(afZ[0], -3.5f));

  SBlackboardParamSamplerDesc oBbMissing{};
  oBbMissing.m_uParamId = uMissingId;
  oBbMissing.m_v4Fallback = Vec4(4.25f, 0.0f, 0.0f, 0.0f);
  float afFallback[8]{};
  SampleBlackboardFloatChunk(&oBbMissing, oCtx, oChunk, afFallback);
  REQUIRE(NearlyEq(afFallback[0], 4.25f));
}

// -----------------------------------------------------------------------------
// 7. PsyLoader JSON Integration for All F6-02b Samplers & Modules
// -----------------------------------------------------------------------------
void TestPsyLoaderJsonBinding()
{
  const char* kJson = R"json(
{
  "schemaVersion": 1,
  "name": "AllSamplersJsonTest",
  "system": {
    "duration": 5.0,
    "loop": true,
    "simulationSpace": "World",
    "baseSeed": 777,
    "deterministicSeed": true
  },
  "customChannels": [
    { "name": "Particle.Heat", "type": "Float32", "default": 0.5 },
    { "name": "Particle.Wave", "type": "Float32", "default": 0.0 },
    { "name": "Particle.HashVal", "type": "Float32", "default": 0.0 },
    { "name": "Particle.Choice", "type": "Float32", "default": 0.0 }
  ],
  "curves": [
    {
      "name": "SizeCurve",
      "sampleCount": 64,
      "keyframes": [
        { "time": 0.0, "value": 0.5, "interp": "Linear" },
        { "time": 1.0, "value": 2.5, "interp": "SmoothStep" }
      ]
    }
  ],
  "gradients": [
    {
      "name": "HdrFire",
      "sampleCount": 64,
      "keyframes": [
        { "time": 0.0, "color": [5.0, 2.5, 0.5, 1.0], "interp": "Linear" },
        { "time": 1.0, "color": [0.1, 0.05, 0.02, 0.0], "interp": "Linear" }
      ]
    }
  ],
  "sets": [
    {
      "name": "MainSet",
      "maxParticles": 64,
      "duration": 5.0,
      "loop": true,
      "initialBurstCount": 32,
      "simChunkSize": 64,
      "channels": [
        "Particle.ParticleID",
        "Particle.Flags",
        "Particle.Age",
        "Particle.Lifetime",
        "Particle.Pos",
        "Particle.Vel",
        "Particle.Acc",
        "Particle.Color",
        "Particle.Size",
        "Particle.Rot",
        "Particle.Roll",
        "Particle.AngVel",
        "Particle.SubUvFrame",
        "Particle.Heat",
        "Particle.Wave",
        "Particle.HashVal",
        "Particle.Choice"
      ],
      "modules": [
        {
          "stage": "Initializer",
          "type": "GaussianRandom",
          "targetChannel": "Particle.Lifetime",
          "params": { "mean": 2.0, "stdDev": 0.2, "min": 1.0, "max": 3.0 }
        },
        {
          "stage": "Initializer",
          "type": "WeightedChoice",
          "targetChannel": "Particle.Choice",
          "params": { "values": [1.0, 2.0, 4.0], "weights": [0.2, 0.5, 0.3], "useParticleHash": true }
        },
        {
          "stage": "Initializer",
          "type": "ParticleHash",
          "targetChannel": "Particle.HashVal",
          "params": { "min": 10.0, "max": 20.0, "salt": 11 }
        },
        {
          "stage": "Initializer",
          "type": "InitVelocity",
          "params": { "value": [2.0, 3.0, -1.0] }
        },
        {
          "stage": "Initializer",
          "type": "AngularVelocity",
          "params": { "value": [0.0, 0.0, 3.0] }
        },
        {
          "stage": "Initializer",
          "type": "RandomSubUV",
          "targetChannel": "Particle.SubUvFrame",
          "params": { "columns": 4, "rows": 4, "frameCount": 16, "salt": 3 }
        },
        {
          "stage": "Updater",
          "type": "CurveLUT",
          "targetChannel": "Particle.SizeX",
          "lutName": "SizeCurve",
          "params": { "interpolationMode": "ParticleLifetime", "scale": 1.0, "bias": 0.0 }
        },
        {
          "stage": "Updater",
          "type": "ColorGradientLUT",
          "targetChannel": "Particle.Color",
          "lutName": "HdrFire",
          "params": { "interpolationMode": "ParticleLifetime", "intensityScale": 1.0 }
        },
        {
          "stage": "Updater",
          "type": "Linear",
          "targetChannel": "Particle.Heat",
          "params": { "interpolationMode": "SetLifetime", "start": 0.0, "end": 10.0, "easing": "SmoothStep" }
        },
        {
          "stage": "Updater",
          "type": "Oscillator",
          "targetChannel": "Particle.Wave",
          "params": { "interpolationMode": "ParticleLifetime", "waveform": "Triangle", "frequency": 2.0, "amplitude": 1.5 }
        },
        {
          "stage": "Updater",
          "type": "CurlNoise3D",
          "params": { "frequency": 0.5, "strength": 2.0, "epsilon": 0.01, "space": "World" }
        },
        {
          "stage": "Updater",
          "type": "PointForce",
          "params": { "position": [0.0, 2.0, 0.0], "strength": 5.0, "falloffExponent": 2.0, "epsilon": 0.1, "space": "World" }
        },
        {
          "stage": "Updater",
          "type": "Vortex",
          "params": { "center": [0.0, 0.0, 0.0], "axis": [0.0, 1.0, 0.0], "tangentialStrength": 3.0, "epsilon": 0.1 }
        },
        {
          "stage": "Updater",
          "type": "AngularDrag",
          "params": { "drag": 1.0 }
        },
        {
          "stage": "Updater",
          "type": "RotationFacingVelocity",
          "params": { "up": [0.0, 1.0, 0.0], "minSpeed": 0.001 }
        },
        {
          "stage": "Updater",
          "type": "StretchByVelocity",
          "params": { "baseSize": [1.0, 1.0, 1.0], "velocityScale": 0.2, "minStretch": 1.0, "maxStretch": 4.0, "stretchAxis": 1 }
        },
        {
          "stage": "Updater",
          "type": "Flipbook",
          "targetChannel": "Particle.SubUvFrame",
          "params": { "columns": 4, "rows": 4, "frameCount": 16, "frameBlending": true, "interpolationMode": "ParticleLifetime" }
        },
        {
          "stage": "Updater",
          "type": "BlackboardParam",
          "targetChannel": "Particle.SizeZ",
          "params": { "paramName": "GlobalScale", "fallback": 1.25 }
        }
      ]
    }
  ]
}
)json";

  CParticleSystemAsset oAsset{};
  SPsyLoadResult oLoadRes{};
  REQUIRE(CPsyLoader::LoadFromJsonString(kJson, oAsset, &oLoadRes));
  REQUIRE(oLoadRes.m_bSuccess);
  REQUIRE(oAsset.GetSetCount() == 1u);

  // Verify copy safety of compiled asset payloads (zero dangling LUT or payload pointers).
  CParticleSystemAsset oAssetCopy = oAsset;
  REQUIRE(oAssetCopy.Validate());

  CParticleSystemInstance oInst{};
  REQUIRE(oInst.Initialize(oAssetCopy, 777ULL));
  REQUIRE(oInst.GetBlackboard().SetFloat(HashParamName("GlobalScale"), 3.75f));
  oInst.Play();

  for (uint32_t uFrame = 0u; uFrame < 5u; ++uFrame)
  {
    (void)oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  }

  const SParticleSetRuntimeState* pSetState = oInst.GetSetState(0u);
  REQUIRE(pSetState != nullptr);
  REQUIRE(pSetState->m_oStorage.AliveCount() == 32u);

  const CChannelStore& roStore = pSetState->m_oStorage.GetStore();
  const float* pfColorR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pfSizeZ = roStore.GetFloat(EBuiltInChannel::SizeZ);
  const float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pfRotW = roStore.GetFloat(EBuiltInChannel::RotW);
  const ChannelId uHashCh = oAssetCopy.GetChannelRegistry().FindChannel("Particle.HashVal");
  const float* pfHash = roStore.GetFloat(uHashCh);

  REQUIRE((pfColorR != nullptr) && (pfSizeZ != nullptr) && (pfPosX != nullptr) && (pfRotW != nullptr) && (pfHash != nullptr));
  for (uint32_t i = 0u; i < 32u; ++i)
  {
    REQUIRE(std::isfinite(pfPosX[i]));
    REQUIRE(std::isfinite(pfRotW[i]));
    REQUIRE(pfColorR[i] > 1.0f); // HDR color preserved
    REQUIRE(NearlyEq(pfSizeZ[i], 3.75f)); // BlackboardParam applied
    REQUIRE((pfHash[i] >= 10.0f) && (pfHash[i] <= 20.0f));
  }
}

// -----------------------------------------------------------------------------
// 8. 50,000-Particle Parallel Stress & Determinism Test on CJobSystem
// -----------------------------------------------------------------------------
void TestParallel50kStressDeterminism()
{
  constexpr uint32_t kSetCount = 8u;
  constexpr uint32_t kParticlesPerSet = 6250u; // 8 * 6250 = 50,000 particles!
  constexpr uint64_t kSeed = 0xDEADBEEFCAFE1234ULL;

  CParticleSystemAsset oAsset{};
  oAsset.SetName("Stress50kParallel");
  SParticleSystemConfig oCfg = oAsset.GetConfig();
  oCfg.m_fDuration = 10.0f;
  oCfg.m_bLoop = true;
  oCfg.m_eSimulationSpace = ESimulationSpace::World;
  oCfg.m_uBaseSeed = kSeed;
  oCfg.m_bDeterministicSeed = true;
  oAsset.SetConfig(oCfg);

  CCurveLut oSizeCurve{};
  const SCurveKeyframe aCurveKeys[2] = {
      {0.0f, 0.5f, ECurveInterpolation::Linear, {}},
      {1.0f, 2.0f, ECurveInterpolation::SmoothStep, {}}
  };
  REQUIRE(oSizeCurve.Bake(aCurveKeys, 2u, 64u));
  const uint32_t uCurveIdx = oAsset.AddCurveLut("SizeCurve", oSizeCurve);

  CColorGradientLut oHdrGrad{};
  const SColorGradientKeyframe aGradKeys[2] = {
      {Vec4(3.5f, 1.5f, 0.25f, 1.0f), 0.0f, ECurveInterpolation::Linear, {}},
      {Vec4(0.2f, 0.1f, 0.05f, 0.0f), 1.0f, ECurveInterpolation::Linear, {}}
  };
  REQUIRE(oHdrGrad.Bake(aGradKeys, 2u, 64u));
  const uint32_t uGradIdx = oAsset.AddColorGradientLut("HdrGrad", oHdrGrad);

  // Module payloads owned on stack (outlive both test instances).
  SPsyEmitterDesc oEmitter{};
  oEmitter.m_fSpawnRate = 0.0f;
  oEmitter.m_fShapeSpeed = 2.0f;
  oEmitter.m_oShape.m_eType = EEmitterShapeType::Sphere;
  oEmitter.m_oShape.m_fRadius = 3.0f;
  oEmitter.m_oShape.m_fSurfaceRatio = 0.5f;
  SPsyBurstDesc oBurst{};
  oBurst.m_fTime = 0.0f;
  oBurst.m_uCount = kParticlesPerSet;
  oBurst.m_uCycles = 1u;
  REQUIRE(oEmitter.AddBurst(oBurst));

  SGaussianRandomChannelModuleDesc oInitLife{};
  oInitLife.m_oSampler.m_fMean = 5.0f;
  oInitLife.m_oSampler.m_fStdDev = 0.5f;
  oInitLife.m_oSampler.m_fMinClamp = 2.0f;
  oInitLife.m_oSampler.m_fMaxClamp = 8.0f;
  oInitLife.m_oSampler.m_bClamp = true;
  oInitLife.m_oTarget = STargetChannelBinding::MakeScalar(EBuiltInChannel::Lifetime);

  SAngularVelocityModuleDesc oInitAngVel{};
  oInitAngVel.m_oAngularVelocity = SSamplerVec3Desc::MakeUniformRandom(Vec3(-2.0f), Vec3(2.0f), false);

  SUpdateGravityModuleDesc oGrav{};
  oGrav.m_v3Gravity = Vec3(0.0f, -4.0f, 0.0f);

  SUpdateCurlNoise3DModuleDesc oCurl{};
  oCurl.m_oSampler.m_fFrequency = 0.35f;
  oCurl.m_oSampler.m_fStrength = 1.5f;
  oCurl.m_oSampler.m_fEpsilon = 0.02f;
  oCurl.m_oSampler.m_uSeed = 17u;

  SUpdatePointForceModuleDesc oPointForce{};
  oPointForce.m_v3Position = Vec3(0.0f, 1.0f, 0.0f);
  oPointForce.m_fStrength = 3.0f;
  oPointForce.m_fFalloffExponent = 2.0f;
  oPointForce.m_fEpsilon = 0.25f;

  SUpdateVortexModuleDesc oVortex{};
  oVortex.m_v3Center = Vec3::Zero();
  oVortex.m_v3Axis = Vec3::Up();
  oVortex.m_fTangentialStrength = 2.5f;
  oVortex.m_fEpsilon = 0.25f;

  SUpdateDragModuleDesc oDrag{};
  oDrag.m_fDrag = 0.5f;

  SUpdateAngularDragModuleDesc oAngDrag{};
  oAngDrag.m_fDrag = 0.5f;

  SCurveLutChannelModuleDesc oSizeCurveMod{};
  oSizeCurveMod.m_oSampler.m_uLutIndex = uCurveIdx;
  oSizeCurveMod.m_oSampler.m_oInput = SInterpolationInput::MakeParticleLifetime();
  oSizeCurveMod.m_oTarget = STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX);

  SColorGradientLutChannelModuleDesc oColorMod{};
  oColorMod.m_oSampler.m_uLutIndex = uGradIdx;
  oColorMod.m_oSampler.m_oInput = SInterpolationInput::MakeParticleLifetime();

  SUpdateRotationFacingVelocityModuleDesc oFaceVel{};
  SUpdateStretchByVelocityModuleDesc oStretch{};
  oStretch.m_v3BaseSize = Vec3(1.0f, 1.0f, 1.0f);
  oStretch.m_fVelocityScale = 0.1f;
  oStretch.m_fMaxStretch = 3.0f;

  SFlipbookChannelModuleDesc oFlipbook{};
  oFlipbook.m_oSampler.m_uColumns = 4u;
  oFlipbook.m_oSampler.m_uRows = 4u;
  oFlipbook.m_oSampler.m_uFrameCount = 16u;
  oFlipbook.m_oSampler.m_bFrameBlending = true;

  for (uint32_t uSet = 0u; uSet < kSetCount; ++uSet)
  {
    SParticleSetAssetDesc oSet = MakeFullSetDesc(kParticlesPerSet);
    oSet.m_sName = "Set_" + std::to_string(uSet);
    oSet.m_uStreamSalt = static_cast<uint64_t>(uSet) * 97ULL;
    oSet.m_vctEmitters.push_back(MakePsyEmitterBinding(&oEmitter));
    oSet.m_vctInitializers.push_back(MakeGaussianRandomChannelBinding(&oInitLife));
    oSet.m_vctInitializers.push_back(MakeAngularVelocityBinding(&oInitAngVel));
    oSet.m_vctUpdaters.push_back(MakeUpdateGravityBinding(&oGrav));
    oSet.m_vctUpdaters.push_back(MakeUpdateCurlNoise3DBinding(&oCurl));
    oSet.m_vctUpdaters.push_back(MakeUpdatePointForceBinding(&oPointForce));
    oSet.m_vctUpdaters.push_back(MakeUpdateVortexBinding(&oVortex));
    oSet.m_vctUpdaters.push_back(MakeUpdateDragBinding(&oDrag));
    oSet.m_vctUpdaters.push_back(MakeUpdateAngularDragBinding(&oAngDrag));
    oSet.m_vctUpdaters.push_back(MakeCurveLutChannelBinding(&oSizeCurveMod));
    oSet.m_vctUpdaters.push_back(MakeColorGradientLutChannelBinding(&oColorMod));
    oSet.m_vctUpdaters.push_back(MakeUpdateRotationFacingVelocityBinding(&oFaceVel));
    oSet.m_vctUpdaters.push_back(MakeUpdateStretchByVelocityBinding(&oStretch));
    oSet.m_vctUpdaters.push_back(MakeFlipbookChannelBinding(&oFlipbook));
    REQUIRE(oAsset.AddSet(std::move(oSet)) != kInvalidSetIndex);
  }
  REQUIRE(oAsset.Validate());

  // JobSystem 0 workers (single-threaded deterministic baseline)
  core::jobs::CJobSystem oJobsSingle{};
  REQUIRE(oJobsSingle.Init(0u));

  // JobSystem 4 workers (multi-threaded parallel execution: 1 ParticleSet per job)
  core::jobs::CJobSystem oJobsParallel{};
  REQUIRE(oJobsParallel.Init(4u));

  CParticleSystemInstance oInstSingle{};
  CParticleSystemInstance oInstParallel{};
  REQUIRE(oInstSingle.Initialize(oAsset, kSeed));
  REQUIRE(oInstParallel.Initialize(oAsset, kSeed));

  oInstSingle.Play();
  oInstParallel.Play();

  constexpr uint32_t kFrames = 6u;
  SParticleTickStats oStatsSingle{};
  SParticleTickStats oStatsParallel{};
  for (uint32_t uFrame = 0u; uFrame < kFrames; ++uFrame)
  {
    oStatsSingle = oInstSingle.Tick(SPsyFrameTime{0.016f, 0.016f}, nullptr, &oJobsSingle);
    oStatsParallel = oInstParallel.Tick(SPsyFrameTime{0.016f, 0.016f}, nullptr, &oJobsParallel);
    REQUIRE(oStatsSingle.m_uTotalAlive == oStatsParallel.m_uTotalAlive);
    REQUIRE(oStatsSingle.m_uTotalSpawned == oStatsParallel.m_uTotalSpawned);
    REQUIRE(oStatsSingle.m_uTotalExpired == oStatsParallel.m_uTotalExpired);
  }

  REQUIRE(oStatsSingle.m_uTotalAlive == (kSetCount * kParticlesPerSet));
  REQUIRE(oStatsParallel.m_uTotalAlive == 50000u);

  // Bit-for-bit parity check across all 8 sets and all 50,000 particles + zero NaN check.
  for (uint32_t uSet = 0u; uSet < kSetCount; ++uSet)
  {
    const SParticleSetRuntimeState* pS = oInstSingle.GetSetState(uSet);
    const SParticleSetRuntimeState* pP = oInstParallel.GetSetState(uSet);
    REQUIRE((pS != nullptr) && (pP != nullptr));
    REQUIRE(pS->m_oStorage.AliveCount() == kParticlesPerSet);
    REQUIRE(pP->m_oStorage.AliveCount() == kParticlesPerSet);

    const CChannelStore& roStoreS = pS->m_oStorage.GetStore();
    const CChannelStore& roStoreP = pP->m_oStorage.GetStore();

    const EBuiltInChannel aCheckFloatChannels[] = {
        EBuiltInChannel::Age, EBuiltInChannel::Lifetime,
        EBuiltInChannel::PosX, EBuiltInChannel::PosY, EBuiltInChannel::PosZ,
        EBuiltInChannel::VelX, EBuiltInChannel::VelY, EBuiltInChannel::VelZ,
        EBuiltInChannel::ColorR, EBuiltInChannel::ColorG, EBuiltInChannel::ColorB, EBuiltInChannel::ColorA,
        EBuiltInChannel::SizeX, EBuiltInChannel::SizeY, EBuiltInChannel::SizeZ,
        EBuiltInChannel::RotX, EBuiltInChannel::RotY, EBuiltInChannel::RotZ, EBuiltInChannel::RotW,
        EBuiltInChannel::AngVelX, EBuiltInChannel::AngVelY, EBuiltInChannel::AngVelZ,
        EBuiltInChannel::SubUvFrame
    };

    for (EBuiltInChannel eCh : aCheckFloatChannels)
    {
      const float* pfS = roStoreS.GetFloat(eCh);
      const float* pfP = roStoreP.GetFloat(eCh);
      REQUIRE((pfS != nullptr) && (pfP != nullptr));
      REQUIRE(std::memcmp(pfS, pfP, kParticlesPerSet * sizeof(float)) == 0);
      for (uint32_t i = 0u; i < kParticlesPerSet; ++i)
      {
        REQUIRE(std::isfinite(pfP[i]));
      }
    }

    const uint32_t* puIdS = roStoreS.GetUInt(EBuiltInChannel::ParticleId);
    const uint32_t* puIdP = roStoreP.GetUInt(EBuiltInChannel::ParticleId);
    REQUIRE(std::memcmp(puIdS, puIdP, kParticlesPerSet * sizeof(uint32_t)) == 0);
  }

  REQUIRE(oInstSingle.GetWorldBounds().m_v3Min == oInstParallel.GetWorldBounds().m_v3Min);
  REQUIRE(oInstSingle.GetWorldBounds().m_v3Max == oInstParallel.GetWorldBounds().m_v3Max);

  oJobsParallel.Shutdown();
  oJobsSingle.Shutdown();
}

} // namespace

int main()
{
  RUN_TEST(TestInterpolationModes);
  RUN_TEST(TestGenerationSamplers);
  RUN_TEST(TestCurvesAndRemap);
  RUN_TEST(TestNoiseAndOscillator);
  RUN_TEST(TestKinematicsForcesAndOrientation);
  RUN_TEST(TestFlipbookRandomSubUvAndBlackboard);
  RUN_TEST(TestPsyLoaderJsonBinding);
  RUN_TEST(TestParallel50kStressDeterminism);

  std::printf("\nPSY Samplers Tests: %d run, %d failed\n", g_iTestsRun, g_iTestsFailed);
  return (g_iTestsFailed == 0) ? 0 : 1;
}
