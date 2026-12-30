#include "assets/AssetManager.h"
#include "core/jobs/JobSystem.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "psy/ParticleStorage.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/PsyEmitter.h"
#include "psy/PsyExpression.h"
#include "psy/PsyExpressionCompiler.h"
#include "psy/PsyHotReloader.h"
#include "psy/PsyLoader.h"
#include "psy/VfxBlackboard.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <new>
#include <string>
#include <thread>
#include <vector>

// Global operator new / delete instrumentation for zero-heap-allocation verification.
namespace
{

std::atomic<bool> g_bTrackAllocs{false};
std::atomic<uint64_t> g_uAllocCount{0u};

[[nodiscard]] void* AllocUnaligned(size_t _uSize) noexcept
{
  if (g_bTrackAllocs.load(std::memory_order_relaxed))
  {
    g_uAllocCount.fetch_add(1u, std::memory_order_relaxed);
  }
  const size_t uSafeSize = (_uSize == 0u) ? 1u : _uSize;
  return std::malloc(uSafeSize);
}

[[nodiscard]] void* AllocAligned(size_t _uSize, size_t _uAlign) noexcept
{
  if (g_bTrackAllocs.load(std::memory_order_relaxed))
  {
    g_uAllocCount.fetch_add(1u, std::memory_order_relaxed);
  }
  const size_t uAlign = (_uAlign < sizeof(void*)) ? sizeof(void*) : _uAlign;
  const size_t uSafeSize = (_uSize == 0u) ? uAlign : _uSize;
  const size_t uRounded = ((uSafeSize + uAlign - 1u) / uAlign) * uAlign;
#if defined(_WIN32)
  return _aligned_malloc(uRounded, uAlign);
#else
  void* pPtr = nullptr;
  if (posix_memalign(&pPtr, uAlign, uRounded) != 0)
  {
    return nullptr;
  }
  return pPtr;
#endif
}

void FreeUnaligned(void* _pPtr) noexcept
{
  std::free(_pPtr);
}

void FreeAligned(void* _pPtr) noexcept
{
#if defined(_WIN32)
  _aligned_free(_pPtr);
#else
  std::free(_pPtr);
#endif
}

struct SAllocGuard
{
  SAllocGuard() noexcept
  {
    g_uAllocCount.store(0u, std::memory_order_release);
    g_bTrackAllocs.store(true, std::memory_order_release);
  }

  ~SAllocGuard() noexcept
  {
    g_bTrackAllocs.store(false, std::memory_order_release);
  }

  [[nodiscard]] uint64_t Count() const noexcept
  {
    return g_uAllocCount.load(std::memory_order_acquire);
  }
};

} // namespace

void* operator new(size_t _uSize)
{
  void* pPtr = AllocUnaligned(_uSize);
  if (pPtr == nullptr)
  {
    std::abort();
  }
  return pPtr;
}

void* operator new(size_t _uSize, const std::nothrow_t&) noexcept
{
  return AllocUnaligned(_uSize);
}

void* operator new[](size_t _uSize)
{
  void* pPtr = AllocUnaligned(_uSize);
  if (pPtr == nullptr)
  {
    std::abort();
  }
  return pPtr;
}

void* operator new[](size_t _uSize, const std::nothrow_t&) noexcept
{
  return AllocUnaligned(_uSize);
}

void* operator new(size_t _uSize, std::align_val_t _eAlign)
{
  void* pPtr = AllocAligned(_uSize, static_cast<size_t>(_eAlign));
  if (pPtr == nullptr)
  {
    std::abort();
  }
  return pPtr;
}

void* operator new(size_t _uSize, std::align_val_t _eAlign, const std::nothrow_t&) noexcept
{
  return AllocAligned(_uSize, static_cast<size_t>(_eAlign));
}

void* operator new[](size_t _uSize, std::align_val_t _eAlign)
{
  void* pPtr = AllocAligned(_uSize, static_cast<size_t>(_eAlign));
  if (pPtr == nullptr)
  {
    std::abort();
  }
  return pPtr;
}

void* operator new[](size_t _uSize, std::align_val_t _eAlign, const std::nothrow_t&) noexcept
{
  return AllocAligned(_uSize, static_cast<size_t>(_eAlign));
}

void operator delete(void* _pPtr) noexcept
{
  FreeUnaligned(_pPtr);
}

void operator delete(void* _pPtr, size_t) noexcept
{
  FreeUnaligned(_pPtr);
}

void operator delete(void* _pPtr, const std::nothrow_t&) noexcept
{
  FreeUnaligned(_pPtr);
}

void operator delete[](void* _pPtr) noexcept
{
  FreeUnaligned(_pPtr);
}

void operator delete[](void* _pPtr, size_t) noexcept
{
  FreeUnaligned(_pPtr);
}

void operator delete[](void* _pPtr, const std::nothrow_t&) noexcept
{
  FreeUnaligned(_pPtr);
}

void operator delete(void* _pPtr, std::align_val_t) noexcept
{
  FreeAligned(_pPtr);
}

void operator delete(void* _pPtr, size_t, std::align_val_t) noexcept
{
  FreeAligned(_pPtr);
}

void operator delete(void* _pPtr, std::align_val_t, const std::nothrow_t&) noexcept
{
  FreeAligned(_pPtr);
}

void operator delete[](void* _pPtr, std::align_val_t) noexcept
{
  FreeAligned(_pPtr);
}

void operator delete[](void* _pPtr, size_t, std::align_val_t) noexcept
{
  FreeAligned(_pPtr);
}

void operator delete[](void* _pPtr, std::align_val_t, const std::nothrow_t&) noexcept
{
  FreeAligned(_pPtr);
}

namespace
{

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

#define REQUIRE_FALSE(cond) REQUIRE(!(cond))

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

[[nodiscard]] bool NearlyEq(float _fA, float _fB, float _fEps = 1.0e-6f) noexcept
{
  return std::isfinite(_fA) && std::isfinite(_fB) && (std::fabs(_fA - _fB) <= _fEps);
}

[[nodiscard]] float RefSmoothStep(float _fA, float _fB, float _fX) noexcept
{
  const float fDen = _fB - _fA;
  float fT = (fDen != 0.0f) ? ((_fX - _fA) / fDen) : ((_fX >= _fA) ? 1.0f : 0.0f);
  if (fT < 0.0f)
  {
    fT = 0.0f;
  }
  else if (fT > 1.0f)
  {
    fT = 1.0f;
  }
  return fT * fT * (3.0f - 2.0f * fT);
}

[[nodiscard]] SParticleSimContext MakeSimContext(
    CParticleStorage& _roStorage,
    STransientScratchPad128& _roScratch,
    const CVfxBlackboard& _roBb) noexcept
{
  static const core::math::Mat4 s_m4Id = core::math::Mat4::Identity();
  static const core::math::Vec3 s_v3Zero{};
  return SParticleSimContext{
      _roStorage,
      _roScratch,
      _roBb,
      CNullDataProvider::GetDefault(),
      s_m4Id,
      s_m4Id,
      s_v3Zero,
      _roStorage.GetActiveSpans(),
      1.0f / 60.0f,
      0.0f,
      1.0f,
      0.0f,
      1.0f,
      0u,
      kDefaultTransientChunkSize,
      ESimulationSpace::World,
      nullptr};
}

// Case 1: 10k particles vs scalar reference <= 1e-6 in OverwriteAndPop and RingBufferFIFO (wrap-around).
void Test10kParticlesVsReferenceOverwriteAndRingWrap()
{
  const char* pExpr =
      "lerp(Particle.SizeX, sin(Particle.Age * 2.5 + Blackboard.Phase) * 1.5 + length(Particle.Vel) * 0.25, "
      "smoothstep(0.0, Particle.Lifetime, Particle.Age))";

  SExprBlackboardDecl aBbDecls[1]{
      {HashParamName("Phase"), EBlackboardValueType::Float, {}},
  };

  SExprCompileOptions oOpts{};
  oOpts.m_svTargetChannel = "Particle.SizeY";
  oOpts.m_eWriteOp = EChannelWriteOp::Set;
  oOpts.m_poBlackboardDecls = aBbDecls;
  oOpts.m_uBlackboardDeclCount = 1u;

  SExpressionProgram oProgram{};
  SExprCompileResult oCompRes{};
  REQUIRE(CompileExpression(pExpr, oOpts, oProgram, oCompRes));
  REQUIRE(oCompRes.IsSuccess());

  SExpressionModuleDesc oModDesc{};
  oModDesc.m_oProgram = oProgram;
  const SParticleModuleBinding oBinding = MakeExpressionModuleBinding(&oModDesc);

  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::RibbonId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::Lifetime),
      ToChannelId(EBuiltInChannel::VelX),
      ToChannelId(EBuiltInChannel::VelY),
      ToChannelId(EBuiltInChannel::VelZ),
      ToChannelId(EBuiltInChannel::SizeX),
      ToChannelId(EBuiltInChannel::SizeY),
  };

  constexpr uint32_t kTotalParticles = 10000u;

  for (const ECompactionMode eMode : {ECompactionMode::OverwriteAndPop, ECompactionMode::RingBufferFIFO})
  {
    CParticleStorage oStorage{};
    SParticleStorageConfig oCfg{};
    oCfg.m_uMaxParticles = kTotalParticles;
    oCfg.m_eCompactionMode = eMode;
    oCfg.m_eOverflowPolicy = EOverflowPolicy::DropNew;
    oCfg.m_puChannels = aChannels;
    oCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
    REQUIRE(oStorage.Initialize(oCfg));

    // For RingBufferFIFO, spawn 4000, expire the first 2000 (leaving head=2000, tail=4000),
    // then spawn 8000 so the ring wraps around 10000 with 2 active spans [2000,10000) and [0,2000).
    if (eMode == ECompactionMode::RingBufferFIFO)
    {
      const SSpawnResult oDummySpawn = oStorage.Spawn(4000u);
      REQUIRE(oDummySpawn.m_uSpawnedCount == 4000u);
      CChannelStore& roStore = oStorage.GetStore();
      float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);
      float* pfLife = roStore.GetFloat(EBuiltInChannel::Lifetime);
      for (uint32_t uI = 0u; uI < 2000u; ++uI)
      {
        pfAge[uI] = 2.0f;
        pfLife[uI] = 1.0f;
      }
      for (uint32_t uI = 2000u; uI < 4000u; ++uI)
      {
        pfAge[uI] = 0.0f;
        pfLife[uI] = 2.0f;
      }
      (void)oStorage.ReapExpired();
      REQUIRE(oStorage.AliveCount() == 2000u);
      const SSpawnResult oWrapSpawn = oStorage.Spawn(kTotalParticles - 2000u);
      REQUIRE(oWrapSpawn.m_uSpawnedCount == kTotalParticles - 2000u);
    }
    else
    {
      const SSpawnResult oMainSpawn = oStorage.Spawn(kTotalParticles);
      REQUIRE(oMainSpawn.m_uSpawnedCount == kTotalParticles);
    }
    REQUIRE(oStorage.AliveCount() == kTotalParticles);

    CChannelStore& roStore = oStorage.GetStore();
    const SActiveSpans oSpans = oStorage.GetActiveSpans();
    if (eMode == ECompactionMode::RingBufferFIFO)
    {
      REQUIRE(oSpans.m_uSpanCount == 2u);
    }

    float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);
    float* pfLife = roStore.GetFloat(EBuiltInChannel::Lifetime);
    float* pfVx = roStore.GetFloat(EBuiltInChannel::VelX);
    float* pfVy = roStore.GetFloat(EBuiltInChannel::VelY);
    float* pfVz = roStore.GetFloat(EBuiltInChannel::VelZ);
    float* pfSx = roStore.GetFloat(EBuiltInChannel::SizeX);
    float* pfSy = roStore.GetFloat(EBuiltInChannel::SizeY);

    uint32_t uSeedIdx = 0u;
    for (uint32_t uS = 0u; uS < oSpans.m_uSpanCount; ++uS)
    {
      const SSpanRange& roSpan = oSpans.m_aoSpans[uS];
      for (uint32_t uI = roSpan.m_uOffset; uI < roSpan.m_uOffset + roSpan.m_uCount; ++uI)
      {
        const float fFrac = static_cast<float>(uSeedIdx) / static_cast<float>(kTotalParticles);
        pfAge[uI] = 0.05f + fFrac * 1.9f;
        pfLife[uI] = 2.0f;
        pfVx[uI] = std::sin(fFrac * 13.0f);
        pfVy[uI] = std::cos(fFrac * 7.0f) * 2.0f;
        pfVz[uI] = (fFrac - 0.5f) * 3.0f;
        pfSx[uI] = 0.5f + fFrac;
        pfSy[uI] = -999.0f;
        ++uSeedIdx;
      }
    }

    CVfxBlackboard oBb{};
    REQUIRE(oBb.SetFloat(HashParamName("Phase"), 0.75f));

    STransientScratchPad128 oScratch{};
    SParticleSimContext oCtx = MakeSimContext(oStorage, oScratch, oBb);

    ExecuteModulePipeline(&oBinding, 1u, oCtx);

    for (uint32_t uS = 0u; uS < oSpans.m_uSpanCount; ++uS)
    {
      const SSpanRange& roSpan = oSpans.m_aoSpans[uS];
      for (uint32_t uI = roSpan.m_uOffset; uI < roSpan.m_uOffset + roSpan.m_uCount; ++uI)
      {
        const float fLen = std::sqrt(pfVx[uI] * pfVx[uI] + pfVy[uI] * pfVy[uI] + pfVz[uI] * pfVz[uI]);
        const float fB = std::sin(pfAge[uI] * 2.5f + 0.75f) * 1.5f + fLen * 0.25f;
        const float fT = RefSmoothStep(0.0f, pfLife[uI], pfAge[uI]);
        const float fRef = pfSx[uI] + (fB - pfSx[uI]) * fT;
        REQUIRE(NearlyEq(pfSy[uI], fRef, 1.0e-6f));
      }
    }
  }
}

// Case 2: Vector ops, constructors, broadcasting, and swizzles.
void TestVectorOpsAndSwizzles()
{
  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::RibbonId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::PosX),
      ToChannelId(EBuiltInChannel::PosY),
      ToChannelId(EBuiltInChannel::PosZ),
      ToChannelId(EBuiltInChannel::VelX),
      ToChannelId(EBuiltInChannel::VelY),
      ToChannelId(EBuiltInChannel::VelZ),
      ToChannelId(EBuiltInChannel::ColorR),
      ToChannelId(EBuiltInChannel::ColorG),
      ToChannelId(EBuiltInChannel::ColorB),
      ToChannelId(EBuiltInChannel::ColorA),
      ToChannelId(EBuiltInChannel::SizeX),
  };

  CParticleStorage oStorage{};
  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 16u;
  oCfg.m_puChannels = aChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  REQUIRE(oStorage.Initialize(oCfg));
  REQUIRE(oStorage.Spawn(4u).m_uSpawnedCount == 4u);

  CChannelStore& roStore = oStorage.GetStore();
  float* pfPx = roStore.GetFloat(EBuiltInChannel::PosX);
  float* pfPy = roStore.GetFloat(EBuiltInChannel::PosY);
  float* pfPz = roStore.GetFloat(EBuiltInChannel::PosZ);
  float* pfVx = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pfVy = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pfVz = roStore.GetFloat(EBuiltInChannel::VelZ);
  for (uint32_t uI = 0u; uI < 4u; ++uI)
  {
    pfPx[uI] = 1.0f;
    pfPy[uI] = 2.0f;
    pfPz[uI] = 3.0f;
    pfVx[uI] = 0.0f;
    pfVy[uI] = 3.0f;
    pfVz[uI] = 4.0f;
  }

  // Test cross + normalize + swizzle -> Particle.Color (vec4 via vec4(vec3, scalar)).
  SExprCompileOptions oOpts{};
  oOpts.m_svTargetChannel = "Particle.Color";
  SExpressionProgram oProgColor{};
  SExprCompileResult oRes{};
  REQUIRE(CompileExpression(
      "vec4(normalize(cross(Particle.Pos, Particle.Vel)).zyx + 1.0, dot(Particle.Pos.xy, vec2(2.0, 0.5)))",
      oOpts,
      oProgColor,
      oRes));

  SExpressionModuleDesc oModDesc{oProgColor};
  const SParticleModuleBinding oBind = MakeExpressionModuleBinding(&oModDesc);
  CVfxBlackboard oBb{};
  STransientScratchPad128 oScratch{};
  SParticleSimContext oCtx = MakeSimContext(oStorage, oScratch, oBb);
  ExecuteModulePipeline(&oBind, 1u, oCtx);

  // cross((1,2,3), (0,3,4)) = (2*4-3*3, 3*0-1*4, 1*3-2*0) = (-1, -4, 3), len = sqrt(26)
  const float fInvLen = 1.0f / std::sqrt(26.0f);
  const float* pfCr = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pfCg = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pfCb = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pfCa = roStore.GetFloat(EBuiltInChannel::ColorA);
  for (uint32_t uI = 0u; uI < 4u; ++uI)
  {
    REQUIRE(NearlyEq(pfCr[uI], 3.0f * fInvLen + 1.0f));
    REQUIRE(NearlyEq(pfCg[uI], -4.0f * fInvLen + 1.0f));
    REQUIRE(NearlyEq(pfCb[uI], -1.0f * fInvLen + 1.0f));
    REQUIRE(NearlyEq(pfCa[uI], 1.0f * 2.0f + 2.0f * 0.5f));
  }

  // Test sampler Vec3 with scalar broadcast & swizzle.
  SExprCompileOptions oSamplerOpts{};
  SExpressionProgram oSamplerProg{};
  REQUIRE(CompileExpression("Particle.Color.rgb * 0.5", oSamplerOpts, oSamplerProg, oRes));
  float afX[4]{}, afY[4]{}, afZ[4]{};
  SSpanChunk oChunk{0u, 4u, 0u, 0u};
  SampleExpressionVec3Chunk(&oSamplerProg, oCtx, oChunk, afX, afY, afZ);
  for (uint32_t uI = 0u; uI < 4u; ++uI)
  {
    REQUIRE(NearlyEq(afX[uI], pfCr[uI] * 0.5f));
    REQUIRE(NearlyEq(afY[uI], pfCg[uI] * 0.5f));
    REQUIRE(NearlyEq(afZ[uI], pfCb[uI] * 0.5f));
  }
}

// Case 3: select(cond, a, b) must never propagate NaN from the discarded branch.
void TestSelectDiscardsNaN()
{
  CChannelRegistry oRegistry{};
  const ChannelId uNanId =
      oRegistry.RegisterChannel("Particle.NaNInput", EChannelScalarType::Float32, SChannelDefaultValue{});
  REQUIRE(uNanId != kInvalidChannelId);

  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::RibbonId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::SizeX),
      ToChannelId(EBuiltInChannel::SizeY),
      uNanId,
  };

  CParticleStorage oStorage{};
  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 16u;
  oCfg.m_puChannels = aChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  oCfg.m_pRegistry = &oRegistry;
  REQUIRE(oStorage.Initialize(oCfg));
  REQUIRE(oStorage.Spawn(4u).m_uSpawnedCount == 4u);

  CChannelStore& roStore = oStorage.GetStore();
  float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);
  float* pfSx = roStore.GetFloat(EBuiltInChannel::SizeX);
  float* pfNan = roStore.GetFloat(uNanId);
  const float fQuietNaN = std::numeric_limits<float>::quiet_NaN();

  // Lanes 0, 2: cond true -> select Particle.SizeX, discard NaNInput.
  // Lanes 1, 3: cond false -> select Particle.SizeX (second arg), discard NaNInput.
  pfAge[0] = 1.0f;
  pfAge[1] = 0.0f;
  pfAge[2] = 1.0f;
  pfAge[3] = 0.0f;
  for (uint32_t uI = 0u; uI < 4u; ++uI)
  {
    pfSx[uI] = 10.0f + static_cast<float>(uI);
    pfNan[uI] = fQuietNaN;
  }

  SExprCompileOptions oOpts{};
  oOpts.m_pRegistry = &oRegistry;
  oOpts.m_svTargetChannel = "Particle.SizeY";

  // Program A: select(Particle.Age > 0.5, Particle.SizeX, Particle.NaNInput)
  SExpressionProgram oProgA{};
  SExprCompileResult oRes{};
  REQUIRE(CompileExpression("select(Particle.Age > 0.5, Particle.SizeX, Particle.NaNInput)", oOpts, oProgA, oRes));
  SExpressionModuleDesc oModA{oProgA};
  const SParticleModuleBinding oBindA = MakeExpressionModuleBinding(&oModA);

  CVfxBlackboard oBb{};
  STransientScratchPad128 oScratch{};
  SParticleSimContext oCtx = MakeSimContext(oStorage, oScratch, oBb);
  ExecuteModulePipeline(&oBindA, 1u, oCtx);

  const float* pfSy = roStore.GetFloat(EBuiltInChannel::SizeY);
  REQUIRE(NearlyEq(pfSy[0], 10.0f));
  REQUIRE(NearlyEq(pfSy[2], 12.0f));

  // Program B: select(Particle.Age > 0.5, Particle.NaNInput, Particle.SizeX) -> lanes 1, 3 must be finite SizeX.
  SExpressionProgram oProgB{};
  REQUIRE(CompileExpression("select(Particle.Age > 0.5, Particle.NaNInput, Particle.SizeX)", oOpts, oProgB, oRes));
  SExpressionModuleDesc oModB{oProgB};
  const SParticleModuleBinding oBindB = MakeExpressionModuleBinding(&oModB);
  ExecuteModulePipeline(&oBindB, 1u, oCtx);

  REQUIRE(NearlyEq(pfSy[1], 11.0f));
  REQUIRE(NearlyEq(pfSy[3], 13.0f));
}

// Case 4: Anti-NaN guards (pow base<=0, div by 0, sqrt neg, normalize zero, smoothstep equal edges, tan pi/2).
void TestAntiNaNGuards()
{
  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::RibbonId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::VelX),
      ToChannelId(EBuiltInChannel::VelY),
      ToChannelId(EBuiltInChannel::VelZ),
      ToChannelId(EBuiltInChannel::SizeX),
      ToChannelId(EBuiltInChannel::ColorR),
      ToChannelId(EBuiltInChannel::ColorG),
      ToChannelId(EBuiltInChannel::ColorB),
  };

  CParticleStorage oStorage{};
  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 8u;
  oCfg.m_puChannels = aChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  REQUIRE(oStorage.Initialize(oCfg));
  REQUIRE(oStorage.Spawn(2u).m_uSpawnedCount == 2u);

  CChannelStore& roStore = oStorage.GetStore();
  float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);
  float* pfVx = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pfVy = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pfVz = roStore.GetFloat(EBuiltInChannel::VelZ);
  pfAge[0] = 0.0f;
  pfAge[1] = -3.0f;
  pfVx[0] = 0.0f;
  pfVy[0] = 0.0f;
  pfVz[0] = 0.0f;
  pfVx[1] = 1.0e-12f;
  pfVy[1] = 0.0f;
  pfVz[1] = 0.0f;

  CVfxBlackboard oBb{};
  STransientScratchPad128 oScratch{};
  SParticleSimContext oCtx = MakeSimContext(oStorage, oScratch, oBb);

  const auto EvalScalar = [&](const char* _pSrc, float _fExpected0, float _fExpected1)
  {
    SExprCompileOptions oOpts{};
    oOpts.m_svTargetChannel = "Particle.SizeX";
    SExpressionProgram oProg{};
    SExprCompileResult oRes{};
    REQUIRE(CompileExpression(_pSrc, oOpts, oProg, oRes));
    SExpressionModuleDesc oMod{oProg};
    const SParticleModuleBinding oBind = MakeExpressionModuleBinding(&oMod);
    ExecuteModulePipeline(&oBind, 1u, oCtx);
    const float* pfSx = roStore.GetFloat(EBuiltInChannel::SizeX);
    REQUIRE(std::isfinite(pfSx[0]) && std::isfinite(pfSx[1]));
    REQUIRE(NearlyEq(pfSx[0], _fExpected0, 1.0e-5f));
    REQUIRE(NearlyEq(pfSx[1], _fExpected1, 1.0e-5f));
  };

  EvalScalar("pow(Particle.Age, 0.5)", 0.0f, 0.0f);
  EvalScalar("pow(Particle.Age, 0.0)", 1.0f, 0.0f);
}

void TestAntiNaNGuardsExtended()
{
  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::RibbonId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::VelX),
      ToChannelId(EBuiltInChannel::VelY),
      ToChannelId(EBuiltInChannel::VelZ),
      ToChannelId(EBuiltInChannel::SizeX),
      ToChannelId(EBuiltInChannel::ColorR),
      ToChannelId(EBuiltInChannel::ColorG),
      ToChannelId(EBuiltInChannel::ColorB),
  };

  CParticleStorage oStorage{};
  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 8u;
  oCfg.m_puChannels = aChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  REQUIRE(oStorage.Initialize(oCfg));
  REQUIRE(oStorage.Spawn(2u).m_uSpawnedCount == 2u);

  CChannelStore& roStore = oStorage.GetStore();
  float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);
  float* pfVx = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pfVy = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pfVz = roStore.GetFloat(EBuiltInChannel::VelZ);
  pfAge[0] = 0.0f;
  pfAge[1] = -4.0f;
  pfVx[0] = 0.0f;
  pfVy[0] = 0.0f;
  pfVz[0] = 0.0f;
  pfVx[1] = 1.0e-12f;
  pfVy[1] = 0.0f;
  pfVz[1] = 0.0f;

  CVfxBlackboard oBb{};
  STransientScratchPad128 oScratch{};
  SParticleSimContext oCtx = MakeSimContext(oStorage, oScratch, oBb);

  const auto EvalScalar = [&](const char* _pSrc, float _fExpected0, float _fExpected1)
  {
    SExprCompileOptions oOpts{};
    oOpts.m_svTargetChannel = "Particle.SizeX";
    SExpressionProgram oProg{};
    SExprCompileResult oRes{};
    REQUIRE(CompileExpression(_pSrc, oOpts, oProg, oRes));
    SExpressionModuleDesc oMod{oProg};
    const SParticleModuleBinding oBind = MakeExpressionModuleBinding(&oMod);
    ExecuteModulePipeline(&oBind, 1u, oCtx);
    const float* pfSx = roStore.GetFloat(EBuiltInChannel::SizeX);
    REQUIRE(std::isfinite(pfSx[0]) && std::isfinite(pfSx[1]));
    REQUIRE(NearlyEq(pfSx[0], _fExpected0, 1.0e-5f));
    REQUIRE(NearlyEq(pfSx[1], _fExpected1, 1.0e-5f));
  };

  EvalScalar("10.0 / (Particle.Age * 0.0)", 0.0f, 0.0f);
  EvalScalar("sqrt(Particle.Age - 1.0)", 0.0f, 0.0f);
  EvalScalar("smoothstep(1.0, 1.0, Particle.Age + 1.5)", 1.0f, 0.0f);

  // tan near pi/2 must stay finite.
  {
    SExprCompileOptions oOpts{};
    oOpts.m_svTargetChannel = "Particle.SizeX";
    SExpressionProgram oProg{};
    SExprCompileResult oRes{};
    REQUIRE(CompileExpression("tan(1.57079632679 + Particle.Age * 0.0)", oOpts, oProg, oRes));
    SExpressionModuleDesc oMod{oProg};
    const SParticleModuleBinding oBind = MakeExpressionModuleBinding(&oMod);
    ExecuteModulePipeline(&oBind, 1u, oCtx);
    const float* pfSx = roStore.GetFloat(EBuiltInChannel::SizeX);
    REQUIRE(std::isfinite(pfSx[0]) && std::isfinite(pfSx[1]));
  }

  // normalize(zero/near-zero) -> (0,0,0).
  {
    SExprCompileOptions oOpts{};
    oOpts.m_svTargetChannel = "Particle.Color";
    SExpressionProgram oProg{};
    SExprCompileResult oRes{};
    REQUIRE(CompileExpression("vec4(normalize(Particle.Vel), 1.0)", oOpts, oProg, oRes));
    SExpressionModuleDesc oMod{oProg};
    const SParticleModuleBinding oBind = MakeExpressionModuleBinding(&oMod);
    ExecuteModulePipeline(&oBind, 1u, oCtx);
    const float* pfCr = roStore.GetFloat(EBuiltInChannel::ColorR);
    const float* pfCg = roStore.GetFloat(EBuiltInChannel::ColorG);
    const float* pfCb = roStore.GetFloat(EBuiltInChannel::ColorB);
    for (uint32_t uI = 0u; uI < 2u; ++uI)
    {
      REQUIRE(NearlyEq(pfCr[uI], 0.0f));
      REQUIRE(NearlyEq(pfCg[uI], 0.0f));
      REQUIRE(NearlyEq(pfCb[uI], 0.0f));
    }
  }
}

// Case 5: Compile error category + byte offset, loader rollback, hot-reload rollback, corrupt .psyb.
void TestErrorCategoryOffsetRollbackAndCorruptPsyb()
{
  // 5a. Direct CompileExpression error categories & exact byte offsets.
  {
    SExprCompileOptions oOpts{};
    SExpressionProgram oProg{};
    oProg.m_oHeader.m_uSourceHash = 0x12345678u;
    SExprCompileResult oRes{};

    REQUIRE_FALSE(CompileExpression("1.0 + unknownFn(2.0)", oOpts, oProg, oRes));
    REQUIRE(oRes.m_eError == EExprCompileError::UnknownFunction);
    REQUIRE(oRes.m_uErrorOffset == 6u);
    REQUIRE(oProg.m_oHeader.m_uSourceHash == 0x12345678u); // Untouched on failure.

    REQUIRE_FALSE(CompileExpression("vec2(1.0, 2.0) + vec3(1.0)", oOpts, oProg, oRes));
    REQUIRE(oRes.m_eError == EExprCompileError::TypeMismatch);
    REQUIRE(oRes.m_uErrorOffset == 15u);

    REQUIRE_FALSE(CompileExpression("Particle.Vel.xr", oOpts, oProg, oRes));
    REQUIRE(oRes.m_eError == EExprCompileError::InvalidSwizzle);
    REQUIRE(oRes.m_uErrorOffset == 13u);
  }

  // 5b. Loader rollback + diagnostic with offset, and Hot-Reload rollback.
  const std::filesystem::path oTmpDir =
      std::filesystem::temp_directory_path() / "engine_v4_psy_expr_test";
  std::error_code oEc{};
  std::filesystem::create_directories(oTmpDir, oEc);
  const std::filesystem::path oPsyPath = oTmpDir / "expr_hot_reload.psy";

  const char* pValidJson = R"json(
{
  "schemaVersion": 1,
  "name": "ExprHotReloadV1",
  "sets": [
    {
      "name": "Main",
      "maxParticles": 64,
      "channels": ["Particle.Age", "Particle.Lifetime", "Particle.SizeX"],
      "modules": [
        {
          "stage": "Updater",
          "type": "Expression",
          "targetChannel": "Particle.SizeX",
          "expression": "1.0 + Particle.Age * 2.0"
        }
      ]
    }
  ]
}
)json";

  const char* pBrokenJson = R"json(
{
  "schemaVersion": 1,
  "name": "ExprHotReloadBroken",
  "sets": [
    {
      "name": "Main",
      "maxParticles": 64,
      "channels": ["Particle.Age", "Particle.Lifetime", "Particle.SizeX"],
      "modules": [
        {
          "stage": "Updater",
          "type": "Expression",
          "targetChannel": "Particle.SizeX",
          "expression": "1.0 + badFunc(Particle.Age)"
        }
      ]
    }
  ]
}
)json";

  {
    std::ofstream oOut(oPsyPath, std::ios::binary | std::ios::trunc);
    REQUIRE(oOut.is_open());
    oOut << pValidJson;
  }

  SPsyLoadOptions oLoadOpts{};
  oLoadOpts.m_oExpressionCompiler = MakeExpressionCompilerHook();

  CParticleSystemAsset oAsset{};
  SPsyLoadResult oLoadRes{};
  REQUIRE(CPsyLoader::LoadFromFile(oPsyPath.string(), oAsset, &oLoadRes, oLoadOpts));
  REQUIRE(oAsset.GetName() == "ExprHotReloadV1");
  REQUIRE(oAsset.GetSet(0u)->m_vctUpdaters.size() == 1u);

  // Direct LoadFromJsonString failure preserves oAsset and includes offset in diagnostic.
  SPsyLoadResult oFailRes{};
  REQUIRE_FALSE(CPsyLoader::LoadFromJsonString(pBrokenJson, oAsset, &oFailRes, oLoadOpts));
  REQUIRE_FALSE(oFailRes.m_vctDiagnostics.empty());
  REQUIRE(oFailRes.m_vctDiagnostics[0u].m_sReason.find("offset 6") != std::string::npos);
  REQUIRE(oAsset.GetName() == "ExprHotReloadV1");

  // Hot-Reload rollback via CAssetManager + CPsyHotReloader.
  core::jobs::CJobSystem oJobSystem{};
  REQUIRE(oJobSystem.Init(2u));
  auto pLoader = std::make_unique<CPsyLoader>(MakeExpressionCompilerHook());
  CPsyLoader* pRawLoader = pLoader.get();

  assets::CAssetManager oManager{};
  oManager.SetAssetRoot(oTmpDir.string());
  oManager.SetJobSystem(&oJobSystem);
  REQUIRE(oManager.RegisterLoader<CParticleSystemAsset>(".psy", std::move(pLoader)));

  const ParticleSystemAssetHandle hEffect = oManager.Load<CParticleSystemAsset>("expr_hot_reload.psy");
  REQUIRE(hEffect.IsValid());
  REQUIRE(oManager.Get(hEffect) != nullptr);
  REQUIRE(oManager.Get(hEffect)->GetName() == "ExprHotReloadV1");

  CPsyHotReloader oReloader{};
  SPsyHotReloaderConfig oHrCfg{};
  oHrCfg.m_fPollIntervalSeconds = 0.0f;
  oHrCfg.m_bFlushUploadsOnPoll = true;
  REQUIRE(oReloader.Initialize(&oManager, oHrCfg));
  REQUIRE(oReloader.Watch(hEffect));

  {
    std::ofstream oOut(oPsyPath, std::ios::binary | std::ios::trunc);
    REQUIRE(oOut.is_open());
    oOut << pBrokenJson;
  }
  const auto oNow = std::filesystem::last_write_time(oPsyPath, oEc);
  std::filesystem::last_write_time(oPsyPath, oNow + std::chrono::seconds(2), oEc);

  std::vector<SPsyHotReloadEvent> vctEvents{};
  (void)oReloader.Poll(0.016f, true, &vctEvents);
  (void)oReloader.WaitAndFlushPendingReloads(&vctEvents);

  REQUIRE(vctEvents.size() == 1u);
  REQUIRE(vctEvents[0u].m_eOutcome == EPsyHotReloadOutcome::RolledBack);
  REQUIRE(oManager.Get(hEffect) != nullptr);
  REQUIRE(oManager.Get(hEffect)->GetName() == "ExprHotReloadV1");
  REQUIRE_FALSE(pRawLoader->GetLastDiagnostics().empty());
  REQUIRE(pRawLoader->GetLastDiagnostics()[0u].m_sReason.find("offset 6") != std::string::npos);

  oReloader.Shutdown();
  oManager.UnloadAll();
  oJobSystem.Shutdown();
  std::filesystem::remove_all(oTmpDir, oEc);

  // 5c. Corrupt .psyb rejected by DeserializeExpressionProgram and BindExpressionModule.
  SExprCompileOptions oOpts{};
  oOpts.m_svTargetChannel = "Particle.SizeX";
  SExpressionProgram oValidProg{};
  SExprCompileResult oCompRes{};
  REQUIRE(CompileExpression("1.0 + 2.0", oOpts, oValidProg, oCompRes));

  std::vector<uint8_t> vctBytes(GetSerializedExpressionSize(oValidProg));
  REQUIRE(SerializeExpressionProgram(oValidProg, vctBytes.data(), vctBytes.size()) == vctBytes.size());

  SExpressionProgram oOutProg{};
  // Truncated
  REQUIRE_FALSE(DeserializeExpressionProgram(vctBytes.data(), vctBytes.size() - 1u, oOutProg));
  // Bad magic
  {
    std::vector<uint8_t> vctBad = vctBytes;
    vctBad[0] ^= 0xFFu;
    REQUIRE_FALSE(DeserializeExpressionProgram(vctBad.data(), vctBad.size(), oOutProg));
  }
  // BindExpressionModule rejects corrupt .psyb in asset
  {
    CParticleSystemAsset oCorruptAsset{};
    REQUIRE(CPsyLoader::LoadFromJsonString(pValidJson, oCorruptAsset, nullptr, oLoadOpts));
    oCorruptAsset.GetMutableExpressions()[0u].m_vctBytecode[0] ^= 0xFFu;
    REQUIRE_FALSE(BindDeclarativeModules(oCorruptAsset));
  }
}

// Case 6: Bit-by-bit round-trip serialization + execution parity.
void TestBitwiseRoundTrip()
{
  SExprCompileOptions oOpts{};
  oOpts.m_svTargetChannel = "Particle.SizeX";
  SExpressionProgram oProgA{};
  SExprCompileResult oRes{};
  REQUIRE(CompileExpression("clamp(sin(Particle.Age * 3.14) + 0.5, 0.1, 2.0)", oOpts, oProgA, oRes));
  REQUIRE(ValidateExpressionProgram(oProgA));

  const size_t uSize = GetSerializedExpressionSize(oProgA);
  std::vector<uint8_t> vctBytesA(uSize);
  REQUIRE(SerializeExpressionProgram(oProgA, vctBytesA.data(), vctBytesA.size()) == uSize);

  SExpressionProgram oProgB{};
  REQUIRE(DeserializeExpressionProgram(vctBytesA.data(), vctBytesA.size(), oProgB));
  REQUIRE(ValidateExpressionProgram(oProgB));

  std::vector<uint8_t> vctBytesB(GetSerializedExpressionSize(oProgB));
  REQUIRE(SerializeExpressionProgram(oProgB, vctBytesB.data(), vctBytesB.size()) == uSize);
  REQUIRE(vctBytesA == vctBytesB);
  REQUIRE(std::memcmp(&oProgA, &oProgB, sizeof(SExpressionProgram)) == 0);
}

// Case 7: Zero heap allocations in runtime VM and in CompileExpression.
void TestZeroHeapAllocations()
{
  SExprCompileOptions oOpts{};
  oOpts.m_svTargetChannel = "Particle.SizeX";
  SExpressionProgram oProg{};
  SExprCompileResult oRes{};

  {
    SAllocGuard oGuard{};
    const bool bOk = CompileExpression(
        "lerp(Particle.SizeX, sin(Particle.Age * 2.0) + length(Particle.Vel), 0.5)",
        oOpts,
        oProg,
        oRes);
    REQUIRE(bOk);
    REQUIRE(oGuard.Count() == 0u);
  }

  const ChannelId aChannels[] = {
      ToChannelId(EBuiltInChannel::ParticleId),
      ToChannelId(EBuiltInChannel::RibbonId),
      ToChannelId(EBuiltInChannel::Flags),
      ToChannelId(EBuiltInChannel::Age),
      ToChannelId(EBuiltInChannel::VelX),
      ToChannelId(EBuiltInChannel::VelY),
      ToChannelId(EBuiltInChannel::VelZ),
      ToChannelId(EBuiltInChannel::SizeX),
  };

  CParticleStorage oStorage{};
  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 128u;
  oCfg.m_puChannels = aChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  REQUIRE(oStorage.Initialize(oCfg));
  REQUIRE(oStorage.Spawn(128u).m_uSpawnedCount == 128u);

  SExpressionModuleDesc oMod{oProg};
  const SParticleModuleBinding oBind = MakeExpressionModuleBinding(&oMod);
  CVfxBlackboard oBb{};
  STransientScratchPad128 oScratch{};
  SParticleSimContext oCtx = MakeSimContext(oStorage, oScratch, oBb);

  {
    SAllocGuard oGuard{};
    ExecuteModulePipeline(&oBind, 1u, oCtx);
    REQUIRE(oGuard.Count() == 0u);
  }
}

} // namespace

int main()
{
  RUN_TEST(Test10kParticlesVsReferenceOverwriteAndRingWrap);
  RUN_TEST(TestVectorOpsAndSwizzles);
  RUN_TEST(TestSelectDiscardsNaN);
  RUN_TEST(TestAntiNaNGuards);
  RUN_TEST(TestAntiNaNGuardsExtended);
  RUN_TEST(TestErrorCategoryOffsetRollbackAndCorruptPsyb);
  RUN_TEST(TestBitwiseRoundTrip);
  RUN_TEST(TestZeroHeapAllocations);

  std::printf("PsyExpressionTests: %d/%d passed.\n", g_iTestsRun - g_iTestsFailed, g_iTestsRun);
  return (g_iTestsFailed == 0) ? 0 : 1;
}
