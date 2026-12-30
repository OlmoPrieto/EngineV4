#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/Pcg32.h"
#include "psy/PsyEmitter.h"
#include "psy/PsyLoader.h"
#include "psy/PsyModules.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

namespace
{

using namespace psy;
using core::math::Mat4;
using core::math::Quat;
using core::math::Vec3;
using core::math::Vec4;

SParticleSetAssetDesc MakeStandardSetDesc(
    uint32_t _uMaxParticles,
    ECompactionMode _eCompaction = ECompactionMode::OverwriteAndPop,
    EOverflowPolicy _eOverflow = EOverflowPolicy::DropNew)
{
  SParticleSetAssetDesc oSet{};
  oSet.m_sName = "EmitterTestSet";
  oSet.m_uMaxParticles = _uMaxParticles;
  oSet.m_eCompactionMode = _eCompaction;
  oSet.m_eOverflowPolicy = _eOverflow;
  oSet.m_fDuration = 5.0f;
  oSet.m_bLoop = true;
  oSet.m_uSimChunkSize = kTransientChunkSize64;

  oSet.AddChannel(EBuiltInChannel::Age);
  oSet.AddChannel(EBuiltInChannel::Lifetime);
  oSet.AddChannel(EBuiltInChannel::PosX);
  oSet.AddChannel(EBuiltInChannel::PosY);
  oSet.AddChannel(EBuiltInChannel::PosZ);
  oSet.AddChannel(EBuiltInChannel::VelX);
  oSet.AddChannel(EBuiltInChannel::VelY);
  oSet.AddChannel(EBuiltInChannel::VelZ);
  oSet.AddChannel(EBuiltInChannel::AccX);
  oSet.AddChannel(EBuiltInChannel::AccY);
  oSet.AddChannel(EBuiltInChannel::AccZ);
  oSet.AddChannel(EBuiltInChannel::SizeX);
  oSet.AddChannel(EBuiltInChannel::SizeY);
  oSet.AddChannel(EBuiltInChannel::SizeZ);
  oSet.AddChannel(EBuiltInChannel::ColorR);
  oSet.AddChannel(EBuiltInChannel::ColorG);
  oSet.AddChannel(EBuiltInChannel::ColorB);
  oSet.AddChannel(EBuiltInChannel::ColorA);
  return oSet;
}

CParticleSystemAsset MakeSingleSetAsset(
    SParticleSetAssetDesc _oSet,
    ESimulationSpace _eSimSpace = ESimulationSpace::World)
{
  CParticleSystemAsset oAsset{};
  SParticleSystemConfig oCfg{};
  oCfg.m_fDuration = 10.0f;
  oCfg.m_bLoop = true;
  oCfg.m_eSimulationSpace = _eSimSpace;
  oCfg.m_oClockConfig.m_bUseFixedStep = false;
  oCfg.m_oClockConfig.m_fMaxDeltaTime = 0.5f;
  oAsset.SetConfig(oCfg);
  (void)oAsset.AddSet(std::move(_oSet));
  return oAsset;
}

struct SParticleSnapshot
{
  uint32_t m_uId = 0u;
  float m_fAge = 0.0f;
  float m_fLifetime = 0.0f;
  Vec3 m_v3Pos = Vec3::Zero();
  Vec3 m_v3Vel = Vec3::Zero();
  Vec3 m_v3Size = Vec3::One();
  Vec4 m_v4Color = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
};

std::vector<SParticleSnapshot> CaptureVisibleSnapshots(const CParticleStorage& _roStorage)
{
  std::vector<SParticleSnapshot> vctOut{};
  const CChannelStore& roStore = _roStorage.GetStore();
  const uint32_t* pIds = roStore.GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const float* pAge = roStore.GetFloat(EBuiltInChannel::Age);
  const float* pLife = roStore.GetFloat(EBuiltInChannel::Lifetime);
  const float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  const float* pSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  const float* pSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);
  const float* pSizeZ = roStore.GetFloat(EBuiltInChannel::SizeZ);
  const float* pColR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pColG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pColB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pColA = roStore.GetFloat(EBuiltInChannel::ColorA);

  const SActiveSpans oSpans = _roStorage.GetActiveSpans();
  for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
  {
    const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
    for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
    {
      const uint32_t uSlot = roSpan.m_uOffset + uLocal;
      if (!IsParticleVisibleAt(pFlags, uSlot))
      {
        continue;
      }

      SParticleSnapshot oSnap{};
      oSnap.m_uId = (pIds != nullptr) ? pIds[uSlot] : 0u;
      oSnap.m_fAge = (pAge != nullptr) ? pAge[uSlot] : 0.0f;
      oSnap.m_fLifetime = (pLife != nullptr) ? pLife[uSlot] : 0.0f;
      oSnap.m_v3Pos = Vec3(
          (pPosX != nullptr) ? pPosX[uSlot] : 0.0f,
          (pPosY != nullptr) ? pPosY[uSlot] : 0.0f,
          (pPosZ != nullptr) ? pPosZ[uSlot] : 0.0f);
      oSnap.m_v3Vel = Vec3(
          (pVelX != nullptr) ? pVelX[uSlot] : 0.0f,
          (pVelY != nullptr) ? pVelY[uSlot] : 0.0f,
          (pVelZ != nullptr) ? pVelZ[uSlot] : 0.0f);
      oSnap.m_v3Size = Vec3(
          (pSizeX != nullptr) ? pSizeX[uSlot] : 1.0f,
          (pSizeY != nullptr) ? pSizeY[uSlot] : 1.0f,
          (pSizeZ != nullptr) ? pSizeZ[uSlot] : 1.0f);
      oSnap.m_v4Color = Vec4(
          (pColR != nullptr) ? pColR[uSlot] : 1.0f,
          (pColG != nullptr) ? pColG[uSlot] : 1.0f,
          (pColB != nullptr) ? pColB[uSlot] : 1.0f,
          (pColA != nullptr) ? pColA[uSlot] : 1.0f);
      vctOut.push_back(oSnap);
    }
  }

  std::sort(
      vctOut.begin(),
      vctOut.end(),
      [](const SParticleSnapshot& _roA, const SParticleSnapshot& _roB) noexcept
      {
        return _roA.m_uId < _roB.m_uId;
      });
  return vctOut;
}

} // namespace

TEST_CASE("F6-02a Shapes: 100% boundary at surfaceRatio=1 and uniform volume at surfaceRatio=0", "[psy][f6-02a][shapes]")
{
  constexpr uint32_t kSamples = 4096u;
  constexpr float kTol = 1.0e-5f;
  CPcg32 oRng(0x123456789ABCDEF0ULL, 0x1111ULL);

  SECTION("Point shape respects localOffset")
  {
    SEmitterShapeDesc oShape{};
    oShape.m_eType = EEmitterShapeType::Point;
    oShape.m_v3LocalOffset = Vec3(1.5f, -2.5f, 3.25f);
    oShape.m_fSurfaceRatio = 1.0f;

    for (uint32_t uIdx = 0u; uIdx < 64u; ++uIdx)
    {
      const SEmitterShapeSample oSample = SampleEmitterShape(oShape, oRng);
      REQUIRE(core::math::NearlyEqual(oSample.m_v3LocalPosition, oShape.m_v3LocalOffset, kTol));
      REQUIRE(oSample.m_v3LocalDirection.Length() == Catch::Approx(1.0f).margin(kTol));
    }
  }

  SECTION("Sphere shape: surfaceRatio=1 strictly on shell, surfaceRatio=0 uniform volume (cbrt)")
  {
    SEmitterShapeDesc oSurf{};
    oSurf.m_eType = EEmitterShapeType::Sphere;
    oSurf.m_fRadius = 2.5f;
    oSurf.m_v3LocalOffset = Vec3(1.0f, 2.0f, -1.0f);
    oSurf.m_fSurfaceRatio = 1.0f;

    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oSurf, oRng);
      const float fDist = (oS.m_v3LocalPosition - oSurf.m_v3LocalOffset).Length();
      REQUIRE(std::fabs(fDist - oSurf.m_fRadius) <= kTol);
      REQUIRE(std::fabs(oS.m_v3LocalDirection.Length() - 1.0f) <= kTol);
    }

    SEmitterShapeDesc oVol = oSurf;
    oVol.m_fSurfaceRatio = 0.0f;

    uint32_t uInnerHalfCount = 0u;
    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oVol, oRng);
      const float fDist = (oS.m_v3LocalPosition - oVol.m_v3LocalOffset).Length();
      REQUIRE(fDist <= oVol.m_fRadius + kTol);
      if (fDist <= (0.5f * oVol.m_fRadius))
      {
        ++uInnerHalfCount;
      }
    }

    // True uniform 3D ball: P(r <= R/2) = (1/2)^3 = 0.125 (naive linear r would give 0.50).
    const float fFracInner = static_cast<float>(uInnerHalfCount) / static_cast<float>(kSamples);
    REQUIRE(fFracInner > 0.09f);
    REQUIRE(fFracInner < 0.16f);
  }

  SECTION("Box shape: surfaceRatio=1 strictly on 6 faces, surfaceRatio=0 uniform interior")
  {
    SEmitterShapeDesc oBox{};
    oBox.m_eType = EEmitterShapeType::Box;
    oBox.m_v3BoxHalfExtents = Vec3(2.0f, 3.0f, 4.0f);
    oBox.m_v3LocalOffset = Vec3(-1.0f, 0.5f, 2.0f);
    oBox.m_fSurfaceRatio = 1.0f;

    uint32_t uFaceX = 0u;
    uint32_t uFaceY = 0u;
    uint32_t uFaceZ = 0u;

    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oBox, oRng);
      const Vec3 v3Rel = oS.m_v3LocalPosition - oBox.m_v3LocalOffset;
      const float fAx = std::fabs(v3Rel.m_fX);
      const float fAy = std::fabs(v3Rel.m_fY);
      const float fAz = std::fabs(v3Rel.m_fZ);

      REQUIRE(fAx <= oBox.m_v3BoxHalfExtents.m_fX + kTol);
      REQUIRE(fAy <= oBox.m_v3BoxHalfExtents.m_fY + kTol);
      REQUIRE(fAz <= oBox.m_v3BoxHalfExtents.m_fZ + kTol);

      const bool bOnX = std::fabs(fAx - oBox.m_v3BoxHalfExtents.m_fX) <= kTol;
      const bool bOnY = std::fabs(fAy - oBox.m_v3BoxHalfExtents.m_fY) <= kTol;
      const bool bOnZ = std::fabs(fAz - oBox.m_v3BoxHalfExtents.m_fZ) <= kTol;
      REQUIRE((bOnX || bOnY || bOnZ));

      if (bOnX)
      {
        ++uFaceX;
      }
      if (bOnY)
      {
        ++uFaceY;
      }
      if (bOnZ)
      {
        ++uFaceZ;
      }
    }

    // Area-weighted faces: YZ=12, XZ=8, XY=6 (total 26) -> uFaceX > uFaceY > uFaceZ.
    REQUIRE(uFaceX > uFaceY);
    REQUIRE(uFaceY > uFaceZ);

    oBox.m_fSurfaceRatio = 0.0f;
    uint32_t uInnerHalfBox = 0u;
    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oBox, oRng);
      const Vec3 v3Rel = oS.m_v3LocalPosition - oBox.m_v3LocalOffset;
      REQUIRE(std::fabs(v3Rel.m_fX) <= oBox.m_v3BoxHalfExtents.m_fX + kTol);
      REQUIRE(std::fabs(v3Rel.m_fY) <= oBox.m_v3BoxHalfExtents.m_fY + kTol);
      REQUIRE(std::fabs(v3Rel.m_fZ) <= oBox.m_v3BoxHalfExtents.m_fZ + kTol);

      if ((std::fabs(v3Rel.m_fX) <= 0.5f * oBox.m_v3BoxHalfExtents.m_fX) &&
          (std::fabs(v3Rel.m_fY) <= 0.5f * oBox.m_v3BoxHalfExtents.m_fY) &&
          (std::fabs(v3Rel.m_fZ) <= 0.5f * oBox.m_v3BoxHalfExtents.m_fZ))
      {
        ++uInnerHalfBox;
      }
    }

    const float fFracInner = static_cast<float>(uInnerHalfBox) / static_cast<float>(kSamples);
    REQUIRE(fFracInner > 0.09f);
    REQUIRE(fFracInner < 0.16f);
  }

  SECTION("Cone shape: surfaceRatio=1 strictly on lateral surface, surfaceRatio=0 uniform volume")
  {
    SEmitterShapeDesc oCone{};
    oCone.m_eType = EEmitterShapeType::Cone;
    oCone.m_fRadius = 1.0f;
    oCone.m_fConeLength = 3.0f;
    oCone.m_fConeAngleRad = 0.5f;
    oCone.m_v3LocalOffset = Vec3(0.0f, 1.0f, 0.0f);
    oCone.m_fSurfaceRatio = 1.0f;

    const float fTanAngle = std::tan(oCone.m_fConeAngleRad);
    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oCone, oRng);
      const Vec3 v3Rel = oS.m_v3LocalPosition - oCone.m_v3LocalOffset;
      REQUIRE(v3Rel.m_fY >= -kTol);
      REQUIRE(v3Rel.m_fY <= oCone.m_fConeLength + kTol);

      const float fRadial = std::sqrt((v3Rel.m_fX * v3Rel.m_fX) + (v3Rel.m_fZ * v3Rel.m_fZ));
      const float fExpectedR = oCone.m_fRadius + (v3Rel.m_fY * fTanAngle);
      REQUIRE(std::fabs(fRadial - fExpectedR) <= kTol);
      REQUIRE(std::fabs(oS.m_v3LocalDirection.Length() - 1.0f) <= kTol);
    }

    oCone.m_fSurfaceRatio = 0.0f;
    uint32_t uInnerHalfRadial = 0u;
    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oCone, oRng);
      const Vec3 v3Rel = oS.m_v3LocalPosition - oCone.m_v3LocalOffset;
      const float fRadial = std::sqrt((v3Rel.m_fX * v3Rel.m_fX) + (v3Rel.m_fZ * v3Rel.m_fZ));
      const float fSliceR = oCone.m_fRadius + (v3Rel.m_fY * fTanAngle);
      REQUIRE(fRadial <= fSliceR + kTol);
      if (fRadial <= (0.5f * fSliceR))
      {
        ++uInnerHalfRadial;
      }
    }

    // Disk cross-section uses sqrt(u): P(r <= 0.5 * R(y)) = 0.25.
    const float fFracInner = static_cast<float>(uInnerHalfRadial) / static_cast<float>(kSamples);
    REQUIRE(fFracInner > 0.21f);
    REQUIRE(fFracInner < 0.29f);
  }

  SECTION("Ring shape: surfaceRatio=1 strictly on outer perimeter, surfaceRatio=0 uniform disk/annulus")
  {
    SEmitterShapeDesc oRing{};
    oRing.m_eType = EEmitterShapeType::Ring;
    oRing.m_fRadius = 4.0f;
    oRing.m_fInnerRadius = 0.0f;
    oRing.m_v3LocalOffset = Vec3(2.0f, -1.0f, 0.5f);
    oRing.m_fSurfaceRatio = 1.0f;

    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oRing, oRng);
      const Vec3 v3Rel = oS.m_v3LocalPosition - oRing.m_v3LocalOffset;
      REQUIRE(std::fabs(v3Rel.m_fY) <= kTol);
      const float fRadial = std::sqrt((v3Rel.m_fX * v3Rel.m_fX) + (v3Rel.m_fZ * v3Rel.m_fZ));
      REQUIRE(std::fabs(fRadial - oRing.m_fRadius) <= kTol);
    }

    oRing.m_fSurfaceRatio = 0.0f;
    uint32_t uInnerHalf = 0u;
    for (uint32_t uIdx = 0u; uIdx < kSamples; ++uIdx)
    {
      const SEmitterShapeSample oS = SampleEmitterShape(oRing, oRng);
      const Vec3 v3Rel = oS.m_v3LocalPosition - oRing.m_v3LocalOffset;
      REQUIRE(std::fabs(v3Rel.m_fY) <= kTol);
      const float fRadial = std::sqrt((v3Rel.m_fX * v3Rel.m_fX) + (v3Rel.m_fZ * v3Rel.m_fZ));
      REQUIRE(fRadial <= oRing.m_fRadius + kTol);
      if (fRadial <= (0.5f * oRing.m_fRadius))
      {
        ++uInnerHalf;
      }
    }

    // Uniform disk: P(r <= R/2) = (1/2)^2 = 0.25 (naive linear r would give 0.50).
    const float fFracInner = static_cast<float>(uInnerHalf) / static_cast<float>(kSamples);
    REQUIRE(fFracInner > 0.21f);
    REQUIRE(fFracInner < 0.29f);
  }
}

TEST_CASE("F6-02a Continuous spawn rate accumulator and scheduled bursts", "[psy][f6-02a][emission]")
{
  SPsyEmitterDesc oEmitter{};
  oEmitter.m_fSpawnRate = 15.0f; // 0.75 particles per 0.05s tick
  REQUIRE(oEmitter.AddBurst(SPsyBurstDesc{0.0f, 4u, 3u, 0.1f}));

  SInitLifetimeModuleDesc oLife{};
  oLife.m_oLifetime = SSamplerFloatDesc::MakeConstant(5.0f);

  SParticleSetAssetDesc oSet = MakeStandardSetDesc(128u);
  oSet.m_fDuration = 0.5f;
  oSet.m_bLoop = true;
  oSet.m_vctEmitters.push_back(MakePsyEmitterBinding(&oEmitter));
  oSet.m_vctInitializers.push_back(MakeInitLifetimeBinding(&oLife));

  CParticleSystemAsset oAsset = MakeSingleSetAsset(std::move(oSet));
  CParticleSystemInstance oInst{};
  REQUIRE(oInst.Initialize(oAsset, 42ULL));
  oInst.Play();

  // Frame 1 (t=0.05): continuous acc = 0.75 (0 spawned), burst cycle 0 (t=0.0) fires 4.
  SParticleTickStats oStats = oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  REQUIRE(oStats.m_uTotalSpawned == 4u);

  // Frame 2 (t=0.10): continuous acc = 1.50 -> spawns 1 (rem 0.50), burst cycle 1 (t=0.10) fires 4 -> 5 total.
  oStats = oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  REQUIRE(oStats.m_uTotalSpawned == 5u);

  // Frame 3 (t=0.15): continuous acc = 1.25 -> spawns 1 (rem 0.25), no burst -> 1 total.
  oStats = oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  REQUIRE(oStats.m_uTotalSpawned == 1u);

  // Frame 4 (t=0.20): continuous acc = 1.00 -> spawns 1 (rem 0.00), burst cycle 2 (t=0.20) fires 4 -> 5 total.
  oStats = oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  REQUIRE(oStats.m_uTotalSpawned == 5u);

  // Frame 5..6 (t=0.25, 0.30): all 3 burst cycles already fired -> only continuous spawns.
  oStats = oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  REQUIRE(oStats.m_uTotalSpawned == 0u);
  oStats = oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  REQUIRE(oStats.m_uTotalSpawned == 1u);

  // Restart resets both fractional accumulator and burst state.
  oInst.Restart(true);
  oStats = oInst.Tick(SPsyFrameTime{0.05f, 0.05f});
  REQUIRE(oStats.m_uTotalSpawned == 4u);
}

TEST_CASE("F6-02a Sub-stepping interpolation, frame 0, teleport, restart, and stationary frames", "[psy][f6-02a][substep]")
{
  SPsyEmitterDesc oEmitter{};
  oEmitter.m_oShape.m_eType = EEmitterShapeType::Point;
  oEmitter.m_fSpawnRate = 100.0f; // 10 particles per 0.1s frame
  oEmitter.m_bSubStepping = true;

  SInitLifetimeModuleDesc oLife{};
  oLife.m_oLifetime = SSamplerFloatDesc::MakeConstant(5.0f);

  SParticleSetAssetDesc oSet = MakeStandardSetDesc(256u);
  oSet.m_vctEmitters.push_back(MakePsyEmitterBinding(&oEmitter));
  oSet.m_vctInitializers.push_back(MakeInitLifetimeBinding(&oLife));

  CParticleSystemAsset oAsset = MakeSingleSetAsset(std::move(oSet), ESimulationSpace::World);
  CParticleSystemInstance oInst{};
  REQUIRE(oInst.Initialize(oAsset, 777ULL));

  // Frame 0: emitter starts at non-zero world position (10, 20, 30) -> NO streak from (0,0,0).
  const Vec3 v3StartPos(10.0f, 20.0f, 30.0f);
  oInst.SetWorldTransform(Mat4::Translate(v3StartPos), 0.1f, false);
  oInst.Play();

  SParticleTickStats oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
  REQUIRE(oStats.m_uTotalSpawned == 10u);

  auto vctFrame0 = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
  REQUIRE(vctFrame0.size() == 10u);
  for (const SParticleSnapshot& roP : vctFrame0)
  {
    REQUIRE(core::math::NearlyEqual(roP.m_v3Pos, v3StartPos, 1.0e-4f));
  }

  // Frame 1: move smoothly from (10, 20, 30) to (20, 20, 30) over dt = 0.1s -> linear sub-stepping.
  const Vec3 v3MovedPos(20.0f, 20.0f, 30.0f);
  oInst.SetWorldTransform(Mat4::Translate(v3MovedPos), 0.1f, false);
  oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
  REQUIRE(oStats.m_uTotalSpawned == 10u);

  auto vctFrame1 = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
  REQUIRE(vctFrame1.size() == 20u);
  for (uint32_t uK = 0u; uK < 10u; ++uK)
  {
    const SParticleSnapshot& roNewborn = vctFrame1[10u + uK];
    const float fAlpha = (static_cast<float>(uK) + 0.5f) / 10.0f;
    const float fExpectedX = 10.0f + (10.0f * fAlpha);
    const float fExpectedAge = (1.0f - fAlpha) * 0.1f;

    REQUIRE(roNewborn.m_v3Pos.m_fX == Catch::Approx(fExpectedX).margin(1.0e-4f));
    REQUIRE(roNewborn.m_v3Pos.m_fY == Catch::Approx(20.0f).margin(1.0e-4f));
    REQUIRE(roNewborn.m_v3Pos.m_fZ == Catch::Approx(30.0f).margin(1.0e-4f));
    REQUIRE(roNewborn.m_fAge == Catch::Approx(fExpectedAge).margin(1.0e-4f));
  }

  // Frame 2: stationary frame WITHOUT calling SetWorldTransform -> must NOT repeat old (10->20) streak!
  oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
  REQUIRE(oStats.m_uTotalSpawned == 10u);
  auto vctFrame2 = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
  REQUIRE(vctFrame2.size() == 30u);
  for (uint32_t uK = 0u; uK < 10u; ++uK)
  {
    REQUIRE(core::math::NearlyEqual(vctFrame2[20u + uK].m_v3Pos, v3MovedPos, 1.0e-4f));
  }

  // Frame 3: teleport to (100, -50, 0) -> must NOT streak from (20, 20, 30).
  const Vec3 v3TeleportPos(100.0f, -50.0f, 0.0f);
  oInst.SetWorldTransform(Mat4::Translate(v3TeleportPos), 0.1f, true);
  oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
  REQUIRE(oStats.m_uTotalSpawned == 10u);
  auto vctFrame3 = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
  for (uint32_t uK = 0u; uK < 10u; ++uK)
  {
    REQUIRE(core::math::NearlyEqual(vctFrame3[30u + uK].m_v3Pos, v3TeleportPos, 1.0e-4f));
  }

  // Restart after movement -> must NOT streak.
  oInst.SetWorldTransform(Mat4::Translate(Vec3(200.0f, 0.0f, 0.0f)), 0.1f, false);
  oInst.Restart(true);
  oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
  REQUIRE(oStats.m_uTotalSpawned == 10u);
  auto vctAfterRestart = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
  for (const SParticleSnapshot& roP : vctAfterRestart)
  {
    REQUIRE(core::math::NearlyEqual(roP.m_v3Pos, Vec3(200.0f, 0.0f, 0.0f), 1.0e-4f));
  }
}

TEST_CASE("F6-02a InheritVelocityFactor in World and Local spaces with dt=0 safety", "[psy][f6-02a][inherit-vel]")
{
  // Direct helper safety check for dt == 0 / negative / NaN.
  const Mat4 m4A = Mat4::Translate(Vec3(0.0f, 0.0f, 0.0f));
  const Mat4 m4B = Mat4::Translate(Vec3(10.0f, 0.0f, 0.0f));
  const Vec3 v3ZeroDt = ComputeEmitterStepVelocity(m4A, m4B, 0.0f);
  REQUIRE(v3ZeroDt == Vec3::Zero());
  REQUIRE(std::isfinite(v3ZeroDt.m_fX));

  const Vec3 v3ValidDt = ComputeEmitterStepVelocity(m4A, m4B, 0.1f);
  REQUIRE(core::math::NearlyEqual(v3ValidDt, Vec3(100.0f, 0.0f, 0.0f), 1.0e-4f));

  // World space simulation
  {
    SPsyEmitterDesc oEmitter{};
    oEmitter.m_oShape.m_eType = EEmitterShapeType::Point;
    oEmitter.m_fSpawnRate = 10.0f;
    oEmitter.m_fInheritVelocityFactor = 0.5f;

    SParticleSetAssetDesc oSet = MakeStandardSetDesc(32u);
    oSet.m_vctEmitters.push_back(MakePsyEmitterBinding(&oEmitter));
    CParticleSystemAsset oAsset = MakeSingleSetAsset(std::move(oSet), ESimulationSpace::World);

    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 101ULL));
    oInst.SetWorldTransform(Mat4::Translate(Vec3(0.0f, 0.0f, 0.0f)), 0.1f, true);
    oInst.Play();

    // Move +10 along X in dt = 0.1s -> emitter velocity = (100, 0, 0), inherited = (50, 0, 0).
    oInst.SetWorldTransform(Mat4::Translate(Vec3(10.0f, 0.0f, 0.0f)), 0.1f, false);
    const SParticleTickStats oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
    REQUIRE(oStats.m_uTotalSpawned == 1u);

    const auto vctSnaps = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
    REQUIRE(vctSnaps.size() == 1u);
    REQUIRE(core::math::NearlyEqual(vctSnaps[0u].m_v3Vel, Vec3(50.0f, 0.0f, 0.0f), 1.0e-3f));
  }

  // Local space simulation with +90 deg rotation around Y: world +X maps to local +Z.
  {
    SPsyEmitterDesc oEmitter{};
    oEmitter.m_oShape.m_eType = EEmitterShapeType::Point;
    oEmitter.m_fSpawnRate = 10.0f;
    oEmitter.m_fInheritVelocityFactor = 0.5f;

    SParticleSetAssetDesc oSet = MakeStandardSetDesc(32u);
    oSet.m_vctEmitters.push_back(MakePsyEmitterBinding(&oEmitter));
    CParticleSystemAsset oAsset = MakeSingleSetAsset(std::move(oSet), ESimulationSpace::Local);

    const Quat qRotY90 = Quat::FromAxisAngle(Vec3::UnitY(), core::math::kHalfPi);
    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 102ULL));
    oInst.SetWorldTransform(Mat4::TRS(Vec3::Zero(), qRotY90, Vec3::One()), 0.1f, true);
    oInst.Play();

    oInst.SetWorldTransform(Mat4::TRS(Vec3(10.0f, 0.0f, 0.0f), qRotY90, Vec3::One()), 0.1f, false);
    const SParticleTickStats oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
    REQUIRE(oStats.m_uTotalSpawned == 1u);

    const auto vctSnaps = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
    REQUIRE(vctSnaps.size() == 1u);
    // R_y(+90) maps local +Z -> world +X, so R^T maps world +X -> local +Z.
    REQUIRE(core::math::NearlyEqual(vctSnaps[0u].m_v3Vel, Vec3(0.0f, 0.0f, 50.0f), 1.0e-3f));
  }
}

TEST_CASE("F6-02a Explicit EParentScalePolicy (None, ShapeOnly, ShapeAndSize, All)", "[psy][f6-02a][scale-policy]")
{
  const Vec3 v3ParentPos(10.0f, 0.0f, 0.0f);
  const Vec3 v3ParentScale(2.0f, 3.0f, 4.0f);
  const Mat4 m4Parent = Mat4::TRS(v3ParentPos, Quat::Identity(), v3ParentScale);

  const auto RunWithPolicy = [&](EParentScalePolicy _ePolicy) -> SParticleSnapshot
  {
    SPsyEmitterDesc oEmitter{};
    oEmitter.m_oShape.m_eType = EEmitterShapeType::Point;
    oEmitter.m_oShape.m_v3LocalOffset = Vec3(1.0f, 2.0f, 3.0f);
    oEmitter.m_fSpawnRate = 0.0f;
    oEmitter.m_fShapeSpeed = 5.0f; // Point direction is +Y -> (0, 5, 0)
    oEmitter.m_eParentScalePolicy = _ePolicy;
    REQUIRE(oEmitter.AddBurst(SPsyBurstDesc{0.0f, 1u, 1u, 0.0f}));

    SInitSizeModuleDesc oSize{};
    oSize.m_oSize = SSamplerVec3Desc::MakeConstant(Vec3(1.0f, 2.0f, 3.0f));

    SInitVelocityModuleDesc oVel{};
    oVel.m_oVelocity = SSamplerVec3Desc::MakeConstant(Vec3(1.0f, 0.0f, 0.0f));
    oVel.m_eVelocitySpace = ESimulationSpace::Local;
    oVel.m_bAdditive = true;

    SParticleSetAssetDesc oSet = MakeStandardSetDesc(16u);
    oSet.m_vctEmitters.push_back(MakePsyEmitterBinding(&oEmitter));
    oSet.m_vctInitializers.push_back(MakeInitSizeBinding(&oSize));
    oSet.m_vctInitializers.push_back(MakeInitVelocityBinding(&oVel));

    CParticleSystemAsset oAsset = MakeSingleSetAsset(std::move(oSet), ESimulationSpace::World);
    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 55ULL));
    oInst.SetWorldTransform(m4Parent, 0.0f, true);
    oInst.Play();

    // Execute a single step with dt = 0.0f so Step 6 Euler does not shift spawned positions.
    SParticleTickStats oStats{};
    oInst.ExecuteSingleStep(0.0f, CNullDataProvider::GetDefault(), &oStats);
    REQUIRE(oStats.m_uTotalSpawned == 1u);

    const auto vctSnaps = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
    REQUIRE(vctSnaps.size() == 1u);
    return vctSnaps[0u];
  };

  // None: ignores scale for position, size, and velocity.
  {
    const SParticleSnapshot oP = RunWithPolicy(EParentScalePolicy::None);
    REQUIRE(core::math::NearlyEqual(oP.m_v3Pos, Vec3(11.0f, 2.0f, 3.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Size, Vec3(1.0f, 2.0f, 3.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Vel, Vec3(1.0f, 5.0f, 0.0f), 1.0e-4f));
  }

  // ShapeOnly: scales shape offset only; size and velocity unscaled.
  {
    const SParticleSnapshot oP = RunWithPolicy(EParentScalePolicy::ShapeOnly);
    REQUIRE(core::math::NearlyEqual(oP.m_v3Pos, Vec3(12.0f, 6.0f, 12.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Size, Vec3(1.0f, 2.0f, 3.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Vel, Vec3(1.0f, 5.0f, 0.0f), 1.0e-4f));
  }

  // ShapeAndSize: scales shape offset AND size; velocity unscaled.
  {
    const SParticleSnapshot oP = RunWithPolicy(EParentScalePolicy::ShapeAndSize);
    REQUIRE(core::math::NearlyEqual(oP.m_v3Pos, Vec3(12.0f, 6.0f, 12.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Size, Vec3(2.0f, 6.0f, 12.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Vel, Vec3(1.0f, 5.0f, 0.0f), 1.0e-4f));
  }

  // All: scales shape offset, size, AND local/shape initial velocity.
  {
    const SParticleSnapshot oP = RunWithPolicy(EParentScalePolicy::All);
    REQUIRE(core::math::NearlyEqual(oP.m_v3Pos, Vec3(12.0f, 6.0f, 12.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Size, Vec3(2.0f, 6.0f, 12.0f), 1.0e-4f));
    REQUIRE(core::math::NearlyEqual(oP.m_v3Vel, Vec3(2.0f, 15.0f, 0.0f), 1.0e-4f));
  }
}

TEST_CASE("F6-02a Unified Initializer/Updater parity: OverwriteAndPop vs RingBufferFIFO with wrap-around", "[psy][f6-02a][parity]")
{
  SPsyEmitterDesc oEmitter{};
  oEmitter.m_oShape.m_eType = EEmitterShapeType::Sphere;
  oEmitter.m_oShape.m_fRadius = 2.0f;
  oEmitter.m_oShape.m_fSurfaceRatio = 0.5f;
  oEmitter.m_fSpawnRate = 60.0f; // 6 particles per 0.1s frame
  oEmitter.m_fShapeSpeed = 3.0f;

  SInitLifetimeModuleDesc oLife{};
  oLife.m_oLifetime = SSamplerFloatDesc::MakeUniformRandom(0.25f, 0.55f);

  SInitColorModuleDesc oColor{};
  oColor.m_oColor = SSamplerVec4Desc::MakeUniformRandom(
      Vec4(0.1f, 0.2f, 0.3f, 0.5f),
      Vec4(1.0f, 0.9f, 0.8f, 1.0f),
      false);

  SInitSizeModuleDesc oSize{};
  oSize.m_oSize = SSamplerVec3Desc::MakeUniformRandom(
      Vec3(0.5f, 0.5f, 0.5f),
      Vec3(2.0f, 2.0f, 2.0f),
      true);

  SInitVelocityModuleDesc oVel{};
  oVel.m_oVelocity = SSamplerVec3Desc::MakeUniformRandom(
      Vec3(-1.0f, 0.5f, -1.0f),
      Vec3(1.0f, 2.5f, 1.0f),
      false);
  oVel.m_eVelocitySpace = ESimulationSpace::Local;
  oVel.m_bAdditive = true;

  SUpdateGravityModuleDesc oGrav{};
  oGrav.m_v3Gravity = Vec3(0.0f, -9.81f, 0.0f);
  oGrav.m_eForceSpace = ESimulationSpace::World;

  SUpdateDragModuleDesc oDrag{};
  oDrag.m_fDrag = 1.5f;

  auto BuildAsset = [&](ECompactionMode _eMode) -> CParticleSystemAsset
  {
    SParticleSetAssetDesc oSet = MakeStandardSetDesc(20u, _eMode, EOverflowPolicy::RecycleOldest);
    oSet.m_vctEmitters.push_back(MakePsyEmitterBinding(&oEmitter));
    oSet.m_vctInitializers.push_back(MakeInitLifetimeBinding(&oLife));
    oSet.m_vctInitializers.push_back(MakeInitColorBinding(&oColor));
    oSet.m_vctInitializers.push_back(MakeInitSizeBinding(&oSize));
    oSet.m_vctInitializers.push_back(MakeInitVelocityBinding(&oVel));
    oSet.m_vctUpdaters.push_back(MakeUpdateGravityBinding(&oGrav));
    oSet.m_vctUpdaters.push_back(MakeUpdateDragBinding(&oDrag));
    return MakeSingleSetAsset(std::move(oSet), ESimulationSpace::World);
  };

  CParticleSystemAsset oAssetPop = BuildAsset(ECompactionMode::OverwriteAndPop);
  CParticleSystemAsset oAssetRing = BuildAsset(ECompactionMode::RingBufferFIFO);

  CParticleSystemInstance oInstPop{};
  CParticleSystemInstance oInstRing{};
  REQUIRE(oInstPop.Initialize(oAssetPop, 0xCAFEBABEULL));
  REQUIRE(oInstRing.Initialize(oAssetRing, 0xCAFEBABEULL));

  oInstPop.Play();
  oInstRing.Play();

  bool bObservedTwoSpansInRing = false;

  for (uint32_t uFrame = 0u; uFrame < 25u; ++uFrame)
  {
    (void)oInstPop.Tick(SPsyFrameTime{0.1f, 0.1f});
    (void)oInstRing.Tick(SPsyFrameTime{0.1f, 0.1f});

    const CParticleStorage& roPopStore = oInstPop.GetSetState(0u)->m_oStorage;
    const CParticleStorage& roRingStore = oInstRing.GetSetState(0u)->m_oStorage;

    if (roRingStore.GetActiveSpans().m_uSpanCount == 2u)
    {
      bObservedTwoSpansInRing = true;
    }

    const auto vctPop = CaptureVisibleSnapshots(roPopStore);
    const auto vctRing = CaptureVisibleSnapshots(roRingStore);

    REQUIRE(vctPop.size() == vctRing.size());
    for (size_t uIdx = 0u; uIdx < vctPop.size(); ++uIdx)
    {
      REQUIRE(vctPop[uIdx].m_uId == vctRing[uIdx].m_uId);
      REQUIRE(vctPop[uIdx].m_fAge == Catch::Approx(vctRing[uIdx].m_fAge).margin(1.0e-5f));
      REQUIRE(vctPop[uIdx].m_fLifetime == Catch::Approx(vctRing[uIdx].m_fLifetime).margin(1.0e-5f));
      REQUIRE(core::math::NearlyEqual(vctPop[uIdx].m_v3Pos, vctRing[uIdx].m_v3Pos, 1.0e-4f));
      REQUIRE(core::math::NearlyEqual(vctPop[uIdx].m_v3Vel, vctRing[uIdx].m_v3Vel, 1.0e-4f));
      REQUIRE(core::math::NearlyEqual(vctPop[uIdx].m_v3Size, vctRing[uIdx].m_v3Size, 1.0e-5f));
      REQUIRE(core::math::NearlyEqual(vctPop[uIdx].m_v4Color, vctRing[uIdx].m_v4Color, 1.0e-5f));
    }
  }

  REQUIRE(bObservedTwoSpansInRing);
}

TEST_CASE("F6-02a Declarative .psy JSON loads and binds Emitter, InitLifetime, and UpdateGravity", "[psy][f6-02a][loader]")
{
  constexpr std::string_view kJson = R"json(
  {
    "schemaVersion": 1,
    "name": "DeclarativeF602aTest",
    "system": {
      "duration": 5.0,
      "loop": true,
      "simulationSpace": "World",
      "clock": {
        "useFixedStep": false,
        "maxDeltaTime": 0.25
      }
    },
    "sets": [
      {
        "name": "Sparks",
        "maxParticles": 64,
        "duration": 5.0,
        "loop": true,
        "channels": [
          "Particle.Age",
          "Particle.Lifetime",
          "Particle.Pos",
          "Particle.Vel",
          "Particle.Acc",
          "Particle.Size",
          "Particle.Color"
        ],
        "modules": [
          {
            "stage": "Emitter",
            "type": "Emitter",
            "params": {
              "spawnRate": 0.0,
              "burst": [0.0, 8, 1, 0.0],
              "shapeType": 1,
              "radius": 2.0,
              "surfaceRatio": 1.0
            }
          },
          {
            "stage": "Initializer",
            "type": "InitLifetime",
            "params": {
              "value": 2.5
            }
          },
          {
            "stage": "Initializer",
            "type": "InitSize",
            "params": {
              "value": [0.5, 0.5, 0.5]
            }
          },
          {
            "stage": "Updater",
            "type": "UpdateGravity",
            "params": {
              "gravity": [0.0, -10.0, 0.0]
            }
          },
          {
            "stage": "Updater",
            "type": "FutureUnrecognizedModule",
            "params": {
              "strength": 1.0
            }
          }
        ]
      }
    ]
  }
  )json";

  CParticleSystemAsset oAsset{};
  SPsyLoadResult oLoadResult{};
  REQUIRE(CPsyLoader::LoadFromJsonString(kJson, oAsset, &oLoadResult));
  REQUIRE(oLoadResult.m_bSuccess);
  REQUIRE(oAsset.GetSetCount() == 1u);
  REQUIRE(oAsset.GetCompiledPayloadBytes() > 0u);

  const SParticleSetAssetDesc* pSet = oAsset.GetSet(0u);
  REQUIRE(pSet != nullptr);
  REQUIRE(pSet->m_vctEmitters.size() == 1u);
  REQUIRE(pSet->m_vctInitializers.size() == 2u);
  REQUIRE(pSet->m_vctUpdaters.size() == 1u);

  CParticleSystemInstance oInst{};
  REQUIRE(oInst.Initialize(oAsset, 999ULL));
  oInst.Play();

  const SParticleTickStats oStats = oInst.Tick(SPsyFrameTime{0.1f, 0.1f});
  REQUIRE(oStats.m_uTotalSpawned == 8u);
  REQUIRE(oStats.m_uTotalAlive == 8u);

  const auto vctSnaps = CaptureVisibleSnapshots(oInst.GetSetState(0u)->m_oStorage);
  REQUIRE(vctSnaps.size() == 8u);
  for (const SParticleSnapshot& roP : vctSnaps)
  {
    REQUIRE(roP.m_fLifetime == Catch::Approx(2.5f).margin(1.0e-5f));
    REQUIRE(core::math::NearlyEqual(roP.m_v3Size, Vec3(0.5f, 0.5f, 0.5f), 1.0e-5f));
    // After 1 step of dt=0.1s with gravity -10: VelY == -1.0f.
    REQUIRE(roP.m_v3Vel.m_fY == Catch::Approx(-1.0f).margin(1.0e-4f));
  }
}
