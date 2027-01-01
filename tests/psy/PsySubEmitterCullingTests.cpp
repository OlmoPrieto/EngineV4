#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/jobs/JobSystem.h"
#include "core/math/Frustum.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/ParticleSystemPool.h"
#include "psy/PsyClock.h"
#include "psy/PsyCulling.h"
#include "psy/PsyEmitter.h"
#include "psy/PsyLoader.h"
#include "psy/PsyModules.h"
#include "psy/PsySubEmitter.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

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

void AddStandardChannels(SParticleSetAssetDesc& _roSet) noexcept
{
  (void)_roSet.AddChannel(EBuiltInChannel::Age);
  (void)_roSet.AddChannel(EBuiltInChannel::Lifetime);
  (void)_roSet.AddChannel(EBuiltInChannel::PosX);
  (void)_roSet.AddChannel(EBuiltInChannel::PosY);
  (void)_roSet.AddChannel(EBuiltInChannel::PosZ);
  (void)_roSet.AddChannel(EBuiltInChannel::VelX);
  (void)_roSet.AddChannel(EBuiltInChannel::VelY);
  (void)_roSet.AddChannel(EBuiltInChannel::VelZ);
  (void)_roSet.AddChannel(EBuiltInChannel::AccX);
  (void)_roSet.AddChannel(EBuiltInChannel::AccY);
  (void)_roSet.AddChannel(EBuiltInChannel::AccZ);
  (void)_roSet.AddChannel(EBuiltInChannel::ColorR);
  (void)_roSet.AddChannel(EBuiltInChannel::ColorG);
  (void)_roSet.AddChannel(EBuiltInChannel::ColorB);
  (void)_roSet.AddChannel(EBuiltInChannel::ColorA);
  (void)_roSet.AddChannel(EBuiltInChannel::SizeX);
  (void)_roSet.AddChannel(EBuiltInChannel::SizeY);
  (void)_roSet.AddChannel(EBuiltInChannel::SizeZ);
  (void)_roSet.AddChannel(EBuiltInChannel::ParticleId);
  (void)_roSet.AddChannel(EBuiltInChannel::RibbonId);
  (void)_roSet.AddChannel(EBuiltInChannel::Flags);
}

[[nodiscard]] bool IsFiniteAabb(const core::math::AABB& _roBox) noexcept
{
  return _roBox.IsValid() &&
         std::isfinite(_roBox.m_v3Min.m_fX) &&
         std::isfinite(_roBox.m_v3Min.m_fY) &&
         std::isfinite(_roBox.m_v3Min.m_fZ) &&
         std::isfinite(_roBox.m_v3Max.m_fX) &&
         std::isfinite(_roBox.m_v3Max.m_fY) &&
         std::isfinite(_roBox.m_v3Max.m_fZ);
}

[[nodiscard]] core::math::Mat4 MakeTestViewProj() noexcept
{
  // Camera at (0, 0, 10) looking toward -Z (origin) with Reverse-Z perspective.
  const core::math::Mat4 m4View = core::math::Mat4::LookAt(
      core::math::Vec3(0.0f, 0.0f, 10.0f),
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3::Up());
  const core::math::Mat4 m4Proj = core::math::Mat4::PerspectiveReverseZ(
      core::math::Radians(60.0f),
      16.0f / 9.0f,
      0.1f,
      100.0f);
  return m4Proj * m4View;
}

struct SRenderPackCounter
{
  std::atomic<uint32_t> m_uCalls{0u};
  std::atomic<uint32_t> m_uTotalParticles{0u};
};

uint32_t CountRenderPackFn(const void* _pPayload, const SParticleRenderPackContext& _roCtx) noexcept
{
  auto* pCounter = const_cast<SRenderPackCounter*>(static_cast<const SRenderPackCounter*>(_pPayload));
  if (pCounter != nullptr)
  {
    pCounter->m_uCalls.fetch_add(1u, std::memory_order_relaxed);
    pCounter->m_uTotalParticles.fetch_add(_roCtx.m_uVisibleCount, std::memory_order_relaxed);
  }
  return _roCtx.m_uVisibleCount;
}

CParticleSystemAsset BuildParentChildSubEmitterAsset()
{
  CParticleSystemAsset oAsset{};
  oAsset.SetName("FireworksSubEmitterTest");

  SParticleSystemConfig oSysCfg{};
  oSysCfg.m_fDuration = 10.0f;
  oSysCfg.m_bLoop = true;
  oSysCfg.m_eSimulationSpace = ESimulationSpace::World;
  oAsset.SetConfig(oSysCfg);

  // Set 0: Parent rockets emitting Death, Birth, and Location events.
  SParticleSetAssetDesc oParent{};
  oParent.m_sName = "Rockets";
  oParent.m_uMaxParticles = 64u;
  oParent.m_uEventBufferCapacity = 128u;
  oParent.m_bEmitDeathEvents = true;
  oParent.m_bEmitBirthEvents = true;
  oParent.m_bEmitLocationEvents = true;
  oParent.m_fLocationEventInterval = 0.05f;
  oParent.m_uMaxLocationEventsPerStep = 32u;
  oParent.m_uInitialBurstCount = 4u;
  oParent.m_fConstantSpawnRate = 10.0f;
  AddStandardChannels(oParent);

  // Set 1: Child sparks spawned on Parent Death with inheritance of Pos, Vel, Color, RibbonId.
  SParticleSetAssetDesc oDeathChild{};
  oDeathChild.m_sName = "DeathSparks";
  oDeathChild.m_uMaxParticles = 256u;
  oDeathChild.m_uEventBufferCapacity = 0u;
  AddStandardChannels(oDeathChild);

  SPsyEventHandlerAuthoringDesc oDeathHandler{};
  oDeathHandler.m_uSourceSetIndex = 0u;
  oDeathHandler.m_eEventType = EParticleEventType::Death;
  oDeathHandler.m_uSpawnCountMin = 3u;
  oDeathHandler.m_uSpawnCountMax = 5u;
  oDeathHandler.m_fSpawnProbability = 1.0f;
  oDeathHandler.m_bInheritPosition = true;
  oDeathHandler.m_fInheritVelocityFactor = 0.5f;
  oDeathHandler.m_bInheritColor = true;
  oDeathHandler.m_bInheritRibbonId = true;
  oDeathHandler.m_v3PositionOffset = core::math::Vec3(0.0f, 1.0f, 0.0f);
  oDeathChild.m_vctEventHandlers.push_back(oDeathHandler);

  // Set 2: Trail child spawned on Parent Location events.
  SParticleSetAssetDesc oTrailChild{};
  oTrailChild.m_sName = "LocationTrails";
  oTrailChild.m_uMaxParticles = 256u;
  oTrailChild.m_uEventBufferCapacity = 0u;
  AddStandardChannels(oTrailChild);

  SPsyEventHandlerAuthoringDesc oLocHandler{};
  oLocHandler.m_uSourceSetIndex = 0u;
  oLocHandler.m_eEventType = EParticleEventType::Location;
  oLocHandler.m_uSpawnCountMin = 1u;
  oLocHandler.m_uSpawnCountMax = 1u;
  oLocHandler.m_bInheritPosition = true;
  oLocHandler.m_bInheritRibbonId = true;
  oTrailChild.m_vctEventHandlers.push_back(oLocHandler);

  // Set 3: Flash child spawned on Parent Birth events.
  SParticleSetAssetDesc oBirthChild{};
  oBirthChild.m_sName = "BirthFlash";
  oBirthChild.m_uMaxParticles = 128u;
  oBirthChild.m_uEventBufferCapacity = 0u;
  AddStandardChannels(oBirthChild);

  SPsyEventHandlerAuthoringDesc oBirthHandler{};
  oBirthHandler.m_uSourceSetIndex = 0u;
  oBirthHandler.m_eEventType = EParticleEventType::Birth;
  oBirthHandler.m_uSpawnCountMin = 2u;
  oBirthHandler.m_uSpawnCountMax = 2u;
  oBirthHandler.m_bInheritPosition = true;
  oBirthChild.m_vctEventHandlers.push_back(oBirthHandler);

  REQUIRE(oAsset.AddSet(std::move(oParent)) == 0u);
  REQUIRE(oAsset.AddSet(std::move(oDeathChild)) == 1u);
  REQUIRE(oAsset.AddSet(std::move(oTrailChild)) == 2u);
  REQUIRE(oAsset.AddSet(std::move(oBirthChild)) == 3u);

  // Allocate init modules for parent & children in payload arena.
  const size_t uTotalBytes =
      sizeof(SInitLifetimeModuleDesc) * 2u +
      sizeof(SInitVelocityModuleDesc) +
      sizeof(SInitColorModuleDesc) +
      sizeof(SPsyEventHandlerDesc) * 3u;
  oAsset.ReserveCompiledPayloadBytes(uTotalBytes);

  SInitLifetimeModuleDesc oParentLife{};
  oParentLife.m_oLifetime = SSamplerFloatDesc::MakeConstant(0.10f);
  const auto* pParentLife = oAsset.AllocateCompiledPayload(oParentLife);
  REQUIRE(pParentLife != nullptr);

  SInitVelocityModuleDesc oParentVel{};
  oParentVel.m_oVelocity = SSamplerVec3Desc::MakeConstant(core::math::Vec3(2.0f, 10.0f, -4.0f));
  const auto* pParentVel = oAsset.AllocateCompiledPayload(oParentVel);
  REQUIRE(pParentVel != nullptr);

  SInitColorModuleDesc oParentColor{};
  oParentColor.m_oColor = SSamplerVec4Desc::MakeConstant(core::math::Vec4(4.0f, 1.5f, 0.25f, 0.9f));
  const auto* pParentColor = oAsset.AllocateCompiledPayload(oParentColor);
  REQUIRE(pParentColor != nullptr);

  SInitLifetimeModuleDesc oChildLife{};
  oChildLife.m_oLifetime = SSamplerFloatDesc::MakeConstant(0.50f);
  const auto* pChildLife = oAsset.AllocateCompiledPayload(oChildLife);
  REQUIRE(pChildLife != nullptr);

  oAsset.GetMutableSet(0u)->m_vctInitializers.push_back(MakeInitLifetimeBinding(pParentLife));
  oAsset.GetMutableSet(0u)->m_vctInitializers.push_back(MakeInitVelocityBinding(pParentVel));
  oAsset.GetMutableSet(0u)->m_vctInitializers.push_back(MakeInitColorBinding(pParentColor));

  oAsset.GetMutableSet(1u)->m_vctInitializers.push_back(MakeInitLifetimeBinding(pChildLife));
  oAsset.GetMutableSet(2u)->m_vctInitializers.push_back(MakeInitLifetimeBinding(pChildLife));
  oAsset.GetMutableSet(3u)->m_vctInitializers.push_back(MakeInitLifetimeBinding(pChildLife));

  REQUIRE(BindSubEmitterHandlers(oAsset));
  REQUIRE(oAsset.Validate());
  return oAsset;
}

} // namespace

TEST_CASE("F6-04a Sub-Emitters: Parent->Child Birth/Location/Death inheritance & parallel determinism",
          "[psy][F6-04a][subemitter]")
{
  const CParticleSystemAsset oAsset = BuildParentChildSubEmitterAsset();

  CParticleSystemInstance oSeqInst{};
  CParticleSystemInstance oParInst{};
  constexpr uint64_t kSeed = 0xCAFEBABE12345678ULL;
  REQUIRE(oSeqInst.Initialize(oAsset, kSeed));
  REQUIRE(oParInst.Initialize(oAsset, kSeed));

  oSeqInst.Play();
  oParInst.Play();

  core::jobs::CJobSystem oJobSystem;
  REQUIRE(oJobSystem.Init(4u));

  const float fDt = 1.0f / 60.0f;
  uint32_t uTotalBirthWritten = 0u;
  uint32_t uTotalDeathWritten = 0u;
  uint32_t uTotalLocWritten = 0u;
  uint32_t uTotalEventSpawns = 0u;

  for (uint32_t uFrame = 0u; uFrame < 20u; ++uFrame)
  {
    const SParticleTickStats oSeqStats = oSeqInst.Tick(SPsyFrameTime::Uniform(fDt), nullptr, nullptr);
    const SParticleTickStats oParStats = oParInst.Tick(SPsyFrameTime::Uniform(fDt), nullptr, &oJobSystem);

    REQUIRE(oSeqStats.m_uTotalSpawned == oParStats.m_uTotalSpawned);
    REQUIRE(oSeqStats.m_uTotalExpired == oParStats.m_uTotalExpired);
    REQUIRE(oSeqStats.m_uBirthEventsWritten == oParStats.m_uBirthEventsWritten);
    REQUIRE(oSeqStats.m_uDeathEventsWritten == oParStats.m_uDeathEventsWritten);
    REQUIRE(oSeqStats.m_uLocationEventsWritten == oParStats.m_uLocationEventsWritten);
    REQUIRE(oSeqStats.m_uEventsConsumed == oParStats.m_uEventsConsumed);
    REQUIRE(oSeqStats.m_uEventSpawns == oParStats.m_uEventSpawns);
    REQUIRE(oSeqStats.m_uTotalAlive == oParStats.m_uTotalAlive);

    uTotalBirthWritten += oSeqStats.m_uBirthEventsWritten;
    uTotalDeathWritten += oSeqStats.m_uDeathEventsWritten;
    uTotalLocWritten += oSeqStats.m_uLocationEventsWritten;
    uTotalEventSpawns += oSeqStats.m_uEventSpawns;
  }

  oJobSystem.Shutdown();

  REQUIRE(uTotalBirthWritten > 0u);
  REQUIRE(uTotalDeathWritten > 0u);
  REQUIRE(uTotalLocWritten > 0u);
  REQUIRE(uTotalEventSpawns > 0u);

  // Verify all 3 child sets received spawns and match bit-for-bit between sequential & parallel.
  for (uint32_t uSetIdx = 0u; uSetIdx < 4u; ++uSetIdx)
  {
    const SParticleSetRuntimeState* pSeqSet = oSeqInst.GetSetState(uSetIdx);
    const SParticleSetRuntimeState* pParSet = oParInst.GetSetState(uSetIdx);
    REQUIRE(pSeqSet != nullptr);
    REQUIRE(pParSet != nullptr);
    REQUIRE(pSeqSet->m_oStorage.AliveCount() > 0u);
    REQUIRE(pSeqSet->m_oStorage.AliveCount() == pParSet->m_oStorage.AliveCount());

    const uint32_t uAlive = pSeqSet->m_oStorage.AliveCount();
    const CChannelStore& roSeqStore = pSeqSet->m_oStorage.GetStore();
    const CChannelStore& roParStore = pParSet->m_oStorage.GetStore();

    for (uint32_t uSlot = 0u; uSlot < uAlive; ++uSlot)
    {
      REQUIRE(roSeqStore.GetUInt(EBuiltInChannel::ParticleId)[uSlot] ==
              roParStore.GetUInt(EBuiltInChannel::ParticleId)[uSlot]);
      REQUIRE(roSeqStore.GetUInt(EBuiltInChannel::RibbonId)[uSlot] ==
              roParStore.GetUInt(EBuiltInChannel::RibbonId)[uSlot]);
      REQUIRE(roSeqStore.GetFloat(EBuiltInChannel::PosX)[uSlot] ==
              roParStore.GetFloat(EBuiltInChannel::PosX)[uSlot]);
      REQUIRE(roSeqStore.GetFloat(EBuiltInChannel::PosY)[uSlot] ==
              roParStore.GetFloat(EBuiltInChannel::PosY)[uSlot]);
      REQUIRE(roSeqStore.GetFloat(EBuiltInChannel::PosZ)[uSlot] ==
              roParStore.GetFloat(EBuiltInChannel::PosZ)[uSlot]);
      REQUIRE(roSeqStore.GetFloat(EBuiltInChannel::VelX)[uSlot] ==
              roParStore.GetFloat(EBuiltInChannel::VelX)[uSlot]);
      REQUIRE(roSeqStore.GetFloat(EBuiltInChannel::VelY)[uSlot] ==
              roParStore.GetFloat(EBuiltInChannel::VelY)[uSlot]);
      REQUIRE(roSeqStore.GetFloat(EBuiltInChannel::VelZ)[uSlot] ==
              roParStore.GetFloat(EBuiltInChannel::VelZ)[uSlot]);
    }
  }

  // Verify DeathSparks inherited velocity (0.5 * parent vel = (1, 5, -2)), color (4, 1.5, 0.25, 0.9),
  // and parent ParticleID as RibbonId (> 0).
  const CChannelStore& roDeathStore = oSeqInst.GetSetState(1u)->m_oStorage.GetStore();
  REQUIRE(roDeathStore.GetFloat(EBuiltInChannel::VelX)[0u] == Catch::Approx(1.0f));
  REQUIRE(roDeathStore.GetFloat(EBuiltInChannel::VelY)[0u] == Catch::Approx(5.0f));
  REQUIRE(roDeathStore.GetFloat(EBuiltInChannel::VelZ)[0u] == Catch::Approx(-2.0f));
  REQUIRE(roDeathStore.GetFloat(EBuiltInChannel::ColorR)[0u] == Catch::Approx(4.0f));
  REQUIRE(roDeathStore.GetFloat(EBuiltInChannel::ColorG)[0u] == Catch::Approx(1.5f));
  REQUIRE(roDeathStore.GetFloat(EBuiltInChannel::ColorB)[0u] == Catch::Approx(0.25f));
  REQUIRE(roDeathStore.GetFloat(EBuiltInChannel::ColorA)[0u] == Catch::Approx(0.9f));
  REQUIRE(roDeathStore.GetUInt(EBuiltInChannel::RibbonId)[0u] >= 1u);
}

TEST_CASE("F6-04a Sub-Emitters: Overflow hard caps & anti-cycle / max-depth graph validation",
          "[psy][F6-04a][subemitter]")
{
  SECTION("Cycle and depth validation")
  {
    // Self-loop: 0 -> 0
    {
      CParticleSystemAsset oSelfLoop{};
      SParticleSetAssetDesc oSet0{};
      oSet0.m_sName = "A";
      SPsyEventHandlerAuthoringDesc oH{};
      oH.m_uSourceSetIndex = 0u;
      oSet0.m_vctEventHandlers.push_back(oH);
      oSelfLoop.AddSet(oSet0);

      const SSubEmitterGraphValidation oVal = ValidateSubEmitterGraph(oSelfLoop);
      REQUIRE_FALSE(oVal.m_bValid);
      REQUIRE(oVal.m_bHasCycle);
      REQUIRE_FALSE(oSelfLoop.Validate());
      REQUIRE_FALSE(BindSubEmitterHandlers(oSelfLoop));
    }

    // 3-node cycle: 0 -> 1 -> 2 -> 0
    {
      CParticleSystemAsset oCycle{};
      for (uint16_t uIdx = 0u; uIdx < 3u; ++uIdx)
      {
        SParticleSetAssetDesc oSet{};
        SPsyEventHandlerAuthoringDesc oH{};
        oH.m_uSourceSetIndex = static_cast<uint16_t>((uIdx + 2u) % 3u);
        oSet.m_vctEventHandlers.push_back(oH);
        oCycle.AddSet(oSet);
      }

      const SSubEmitterGraphValidation oVal = ValidateSubEmitterGraph(oCycle);
      REQUIRE_FALSE(oVal.m_bValid);
      REQUIRE(oVal.m_bHasCycle);
      REQUIRE_FALSE(oCycle.Validate());
    }

    // Depth chain: 0 -> 1 -> 2 -> 3 (depth = 3)
    {
      CParticleSystemAsset oChain{};
      SParticleSetAssetDesc oRoot{};
      oChain.AddSet(oRoot);
      for (uint16_t uIdx = 1u; uIdx <= 3u; ++uIdx)
      {
        SParticleSetAssetDesc oChild{};
        SPsyEventHandlerAuthoringDesc oH{};
        oH.m_uSourceSetIndex = static_cast<uint16_t>(uIdx - 1u);
        oChild.m_vctEventHandlers.push_back(oH);
        oChain.AddSet(oChild);
      }

      const SSubEmitterGraphValidation oOk = ValidateSubEmitterGraph(oChain, 3u);
      REQUIRE(oOk.m_bValid);
      REQUIRE(oOk.m_uMaxObservedDepth == 3u);

      const SSubEmitterGraphValidation oTooDeep = ValidateSubEmitterGraph(oChain, 2u);
      REQUIRE_FALSE(oTooDeep.m_bValid);
      REQUIRE(oTooDeep.m_bDepthExceeded);
      REQUIRE(oTooDeep.m_uMaxObservedDepth == 3u);
    }

    // Invalid out-of-bounds source set
    {
      CParticleSystemAsset oBad{};
      SParticleSetAssetDesc oSet{};
      SPsyEventHandlerAuthoringDesc oH{};
      oH.m_uSourceSetIndex = 7u;
      oSet.m_vctEventHandlers.push_back(oH);
      oBad.AddSet(oSet);

      const SSubEmitterGraphValidation oVal = ValidateSubEmitterGraph(oBad);
      REQUIRE_FALSE(oVal.m_bValid);
      REQUIRE(oVal.m_bInvalidSourceSet);
    }
  }

  SECTION("Per-step event and spawn hard caps prevent exponential blowups")
  {
    CParticleSystemAsset oAsset{};
    SParticleSetAssetDesc oParent{};
    oParent.m_sName = "FloodParent";
    oParent.m_uMaxParticles = 100u;
    oParent.m_uEventBufferCapacity = 100u;
    oParent.m_uInitialBurstCount = 50u;
    oParent.m_bEmitBirthEvents = true;
    AddStandardChannels(oParent);

    SParticleSetAssetDesc oChild{};
    oChild.m_sName = "CappedChild";
    oChild.m_uMaxParticles = 500u;
    AddStandardChannels(oChild);

    SPsyEventHandlerAuthoringDesc oH{};
    oH.m_uSourceSetIndex = 0u;
    oH.m_eEventType = EParticleEventType::Birth;
    oH.m_uSpawnCountMin = 10u;
    oH.m_uSpawnCountMax = 10u;
    oH.m_uMaxEventsPerStep = 4u;
    oH.m_uMaxSpawnsPerStep = 25u; // Strictly caps spawns to 25 even though 4 * 10 = 40.
    oChild.m_vctEventHandlers.push_back(oH);

    oAsset.AddSet(oParent);
    oAsset.AddSet(oChild);
    REQUIRE(BindSubEmitterHandlers(oAsset));
    REQUIRE(oAsset.Validate());

    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 42ULL));
    oInst.Play();

    // Frame 1: parent spawns 50 particles -> writes 50 Birth events into writeBuffer.
    const SParticleTickStats oS1 = oInst.Tick(SPsyFrameTime::Uniform(1.0f / 60.0f));
    REQUIRE(oS1.m_uBirthEventsWritten == 50u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 0u);

    // Frame 2: SwapEventBuffers promotes 50 Birth events -> child capped at 25 spawns.
    const SParticleTickStats oS2 = oInst.Tick(SPsyFrameTime::Uniform(1.0f / 60.0f));
    REQUIRE(oS2.m_uEventSpawns == 25u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 25u);
  }
}

TEST_CASE("F6-04a Warmup & ScrubToTime: Deterministic frame-0 activity without intermediate render packs",
          "[psy][F6-04a][warmup]")
{
  SRenderPackCounter oPackCounter{};

  CParticleSystemAsset oAsset{};
  SParticleSystemConfig oCfg{};
  oCfg.m_fDuration = 5.0f;
  oCfg.m_bLoop = true;
  oCfg.m_oClockConfig.m_fWarmupTime = 0.5f;
  oCfg.m_oClockConfig.m_fWarmupStepDeltaTime = 1.0f / 60.0f;
  oAsset.SetConfig(oCfg);

  SParticleSetAssetDesc oSet{};
  oSet.m_sName = "Smoke";
  oSet.m_uMaxParticles = 256u;
  oSet.m_fConstantSpawnRate = 60.0f;
  AddStandardChannels(oSet);
  oSet.m_vctRenderPackers.push_back(SParticleRenderBinding{&CountRenderPackFn, &oPackCounter});
  oAsset.AddSet(oSet);

  oAsset.ReserveCompiledPayloadBytes(sizeof(SInitLifetimeModuleDesc) + sizeof(SInitVelocityModuleDesc));
  SInitLifetimeModuleDesc oLife{};
  oLife.m_oLifetime = SSamplerFloatDesc::MakeUniformRandom(0.8f, 1.2f);
  SInitVelocityModuleDesc oVel{};
  oVel.m_oVelocity = SSamplerVec3Desc::MakeUniformRandom(
      core::math::Vec3(-1.0f, 1.0f, -1.0f),
      core::math::Vec3(1.0f, 3.0f, 1.0f));
  oAsset.GetMutableSet(0u)->m_vctInitializers.push_back(
      MakeInitLifetimeBinding(oAsset.AllocateCompiledPayload(oLife)));
  oAsset.GetMutableSet(0u)->m_vctInitializers.push_back(
      MakeInitVelocityBinding(oAsset.AllocateCompiledPayload(oVel)));

  REQUIRE(oAsset.Validate());

  CParticleSystemInstance oInstA{};
  CParticleSystemInstance oInstB{};
  REQUIRE(oInstA.Initialize(oAsset, 777ULL));
  REQUIRE(oInstB.Initialize(oAsset, 777ULL));

  // Explicit ExecuteWarmup: zero render pack invocations, active particles & finite bounds ready at frame 0.
  const SParticleTickStats oWarmStats = oInstA.ExecuteWarmup(0.5f, 1.0f / 60.0f);
  REQUIRE(oWarmStats.m_uWarmupStepsExecuted == 30u);
  REQUIRE(oInstA.GetTotalAliveParticles() > 0u);
  REQUIRE(oInstA.HasActiveBounds());
  REQUIRE(IsFiniteAabb(oInstA.GetWorldBounds()));
  REQUIRE(oPackCounter.m_uCalls.load() == 0u);

  // ScrubToTime on oInstB must match oInstA bit-for-bit and emit 0 render packs.
  const SParticleTickStats oScrubStats = oInstB.ScrubToTime(0.5f, 1.0f / 60.0f);
  REQUIRE(oScrubStats.m_uWarmupStepsExecuted == 30u);
  REQUIRE(oPackCounter.m_uCalls.load() == 0u);
  REQUIRE(oInstA.GetTotalAliveParticles() == oInstB.GetTotalAliveParticles());

  const uint32_t uAlive = oInstA.GetSetState(0u)->m_oStorage.AliveCount();
  const CChannelStore& roStoreA = oInstA.GetSetState(0u)->m_oStorage.GetStore();
  const CChannelStore& roStoreB = oInstB.GetSetState(0u)->m_oStorage.GetStore();
  for (uint32_t uIdx = 0u; uIdx < uAlive; ++uIdx)
  {
    REQUIRE(roStoreA.GetUInt(EBuiltInChannel::ParticleId)[uIdx] ==
            roStoreB.GetUInt(EBuiltInChannel::ParticleId)[uIdx]);
    REQUIRE(roStoreA.GetFloat(EBuiltInChannel::Age)[uIdx] ==
            roStoreB.GetFloat(EBuiltInChannel::Age)[uIdx]);
    REQUIRE(roStoreA.GetFloat(EBuiltInChannel::PosX)[uIdx] ==
            roStoreB.GetFloat(EBuiltInChannel::PosX)[uIdx]);
    REQUIRE(roStoreA.GetFloat(EBuiltInChannel::PosY)[uIdx] ==
            roStoreB.GetFloat(EBuiltInChannel::PosY)[uIdx]);
    REQUIRE(roStoreA.GetFloat(EBuiltInChannel::PosZ)[uIdx] ==
            roStoreB.GetFloat(EBuiltInChannel::PosZ)[uIdx]);
  }

  // First normal Tick (frame 0) DOES run render pack exactly once (not 31 times).
  (void)oInstA.Tick(SPsyFrameTime::Uniform(1.0f / 60.0f));
  REQUIRE(oPackCounter.m_uCalls.load() == 1u);
}

TEST_CASE("F6-04a Culling: FixedBounds, DynamicBounds (including 0 alive), ECullPolicy & zero allocs",
          "[psy][F6-04a][culling]")
{
  SECTION("DynamicBounds with 0 alive particles returns finite degenerate AABB (no FLT_MAX / NaN)")
  {
    CParticleSystemAsset oAsset{};
    SParticleSystemConfig oCfg{};
    oCfg.m_eBoundsMode = EBoundsMode::Dynamic;
    oCfg.m_fDynamicBoundsPadding = 0.25f;
    oAsset.SetConfig(oCfg);

    SParticleSetAssetDesc oSet{};
    oSet.m_uMaxParticles = 16u;
    oSet.m_eBoundsMode = EBoundsMode::Dynamic;
    AddStandardChannels(oSet);
    oAsset.AddSet(oSet);

    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 1ULL));
    oInst.SetWorldTransform(core::math::Mat4::Translate(core::math::Vec3(5.0f, 2.0f, -3.0f)), 0.0f, true);
    oInst.Play();

    (void)oInst.Tick(SPsyFrameTime::Uniform(1.0f / 60.0f));
    REQUIRE(oInst.GetTotalAliveParticles() == 0u);
    REQUIRE_FALSE(oInst.HasActiveBounds());

    const core::math::AABB oWorldBox = oInst.GetWorldBounds();
    REQUIRE(IsFiniteAabb(oWorldBox));
    REQUIRE(oWorldBox.m_v3Min.m_fX == Catch::Approx(4.75f));
    REQUIRE(oWorldBox.m_v3Max.m_fX == Catch::Approx(5.25f));
    REQUIRE(oWorldBox.m_v3Min.m_fY == Catch::Approx(1.75f));
    REQUIRE(oWorldBox.m_v3Max.m_fY == Catch::Approx(2.25f));
  }

  SECTION("ECullPolicy behaviors & zero heap allocations in CPsyFrustumCuller + CParticleSystemPool")
  {
    auto MakePolicyAsset = [](ECullPolicy _ePolicy, EBoundsMode _eBoundsMode) -> CParticleSystemAsset
    {
      CParticleSystemAsset oAsset{};
      SParticleSystemConfig oCfg{};
      oCfg.m_eBoundsMode = _eBoundsMode;
      oCfg.m_oFixedLocalBounds = core::math::AABB(core::math::Vec3(-1.0f), core::math::Vec3(1.0f));
      oCfg.m_eCullPolicy = _ePolicy;
      oAsset.SetConfig(oCfg);

      SParticleSetAssetDesc oSet{};
      oSet.m_uMaxParticles = 32u;
      oSet.m_eBoundsMode = _eBoundsMode;
      oSet.m_oFixedLocalBounds = oCfg.m_oFixedLocalBounds;
      oSet.m_fConstantSpawnRate = 60.0f;
      AddStandardChannels(oSet);
      oAsset.AddSet(oSet);
      return oAsset;
    };

    const CParticleSystemAsset oSkipRenderAsset =
        MakePolicyAsset(ECullPolicy::SkipRenderOnly, EBoundsMode::Fixed);
    const CParticleSystemAsset oPauseSimAsset =
        MakePolicyAsset(ECullPolicy::PauseSimulation, EBoundsMode::Fixed);
    const CParticleSystemAsset oAlwaysAsset =
        MakePolicyAsset(ECullPolicy::AlwaysSimulateAndRender, EBoundsMode::Fixed);

    CParticleSystemPool oPool{};
    REQUIRE(oPool.Initialize(8u));
    (void)oPool.Prewarm(oSkipRenderAsset, 2u);
    (void)oPool.Prewarm(oPauseSimAsset, 2u);
    (void)oPool.Prewarm(oAlwaysAsset, 2u);

    SParticleSpawnParams oInsideParams{};
    oInsideParams.m_m4WorldTransform = core::math::Mat4::Translate(core::math::Vec3(0.0f, 0.0f, 0.0f));
    oInsideParams.m_bAutoDestroy = false;

    SParticleSpawnParams oOutsideParams{};
    oOutsideParams.m_m4WorldTransform = core::math::Mat4::Translate(core::math::Vec3(500.0f, 0.0f, 0.0f));
    oOutsideParams.m_bAutoDestroy = false;

    const auto hInSkip = oPool.Spawn(oSkipRenderAsset, oInsideParams);
    const auto hOutSkip = oPool.Spawn(oSkipRenderAsset, oOutsideParams);
    const auto hOutPause = oPool.Spawn(oPauseSimAsset, oOutsideParams);
    const auto hOutAlways = oPool.Spawn(oAlwaysAsset, oOutsideParams);
    REQUIRE(hInSkip.IsValid());
    REQUIRE(hOutSkip.IsValid());
    REQUIRE(hOutPause.IsValid());
    REQUIRE(hOutAlways.IsValid());

    CPsyFrustumCuller oCuller{};
    oCuller.Reserve(8u);

    const core::math::Mat4 m4ViewProj = MakeTestViewProj();
    const render::SCullFrustum oFrustum = render::SCullFrustum::FromViewProj(m4ViewProj);

    // Steady-state culling + ticking MUST perform strictly 0 heap allocations.
    SPsyCullStats oCullStats{};
    SPoolTickStats oTickStats{};
    {
      SAllocGuard oGuard{};
      oCullStats = oCuller.CullPool(oFrustum, oPool, nullptr, true);
      oTickStats = oPool.TickAll(SPsyFrameTime::Uniform(1.0f / 60.0f));
      REQUIRE(oGuard.Count() == 0u);
    }

    REQUIRE(oCullStats.m_uTotalSystems == 4u);
    REQUIRE(oCullStats.m_uVisibleSystems == 2u);      // hInSkip + hOutAlways
    REQUIRE(oCullStats.m_uCulledSystems == 2u);       // hOutSkip + hOutPause
    REQUIRE(oCullStats.m_uPausedByCullSystems == 1u); // hOutPause
    REQUIRE(oCullStats.m_uAlwaysVisibleSystems == 1u);

    // Verify per-instance flags & simulation progress.
    REQUIRE(oPool.TryGet(hInSkip)->ShouldRender());
    REQUIRE(oPool.TryGet(hInSkip)->ShouldSimulate());
    REQUIRE(oPool.TryGet(hInSkip)->GetCompletedSteps() == 1ULL);

    REQUIRE_FALSE(oPool.TryGet(hOutSkip)->ShouldRender());
    REQUIRE(oPool.TryGet(hOutSkip)->ShouldSimulate());
    REQUIRE(oPool.TryGet(hOutSkip)->GetCompletedSteps() == 1ULL);

    REQUIRE_FALSE(oPool.TryGet(hOutPause)->ShouldRender());
    REQUIRE_FALSE(oPool.TryGet(hOutPause)->ShouldSimulate());
    REQUIRE(oPool.TryGet(hOutPause)->GetCompletedSteps() == 0ULL);

    REQUIRE(oPool.TryGet(hOutAlways)->ShouldRender());
    REQUIRE(oPool.TryGet(hOutAlways)->ShouldSimulate());
    REQUIRE(oPool.TryGet(hOutAlways)->GetCompletedSteps() == 1ULL);

    REQUIRE(oTickStats.m_uInstancesTicked == 3u);
    REQUIRE(oTickStats.m_uInstancesSkippedByCull == 1u);

    // Move hOutPause back inside the frustum -> resumes automatically on next cull + tick.
    oPool.TryGet(hOutPause)->SetWorldTransform(
        core::math::Mat4::Translate(core::math::Vec3(0.0f, 0.0f, 0.0f)), 0.0f, true);
    (void)oCuller.CullPool(oFrustum, oPool, nullptr, true);
    REQUIRE(oPool.TryGet(hOutPause)->ShouldSimulate());
    (void)oPool.TickAll(SPsyFrameTime::Uniform(1.0f / 60.0f));
    REQUIRE(oPool.TryGet(hOutPause)->GetCompletedSteps() == 1ULL);
  }
}

TEST_CASE("F6-04a PsyLoader: JSON parsing of eventHandlers, warmup, bounds, cullPolicy & cycle rejection",
          "[psy][F6-04a][loader]")
{
  SECTION("Valid .psy with sub-emitters, warmup, fixed bounds & cullPolicy")
  {
    const char* pJson = R"json(
    {
      "schemaVersion": 1,
      "name": "LoaderF604aTest",
      "system": {
        "duration": 6.0,
        "loop": true,
        "boundsMode": "Fixed",
        "bounds": { "min": [-2.0, -1.0, -2.0], "max": [2.0, 5.0, 2.0] },
        "dynamicBoundsPadding": 0.5,
        "cullPolicy": "PauseSimulation",
        "maxSubEmitterDepth": 3,
        "warmupTime": 0.25,
        "warmupStep": 0.016666668
      },
      "sets": [
        {
          "name": "ParentSet",
          "maxParticles": 32,
          "eventBufferCapacity": 64,
          "emitBirthEvents": true,
          "emitDeathEvents": true,
          "emitLocationEvents": true,
          "locationEventInterval": 0.1,
          "maxLocationEventsPerStep": 16,
          "initialBurstCount": 4,
          "channels": ["Particle.Age", "Particle.Lifetime", "Particle.Pos", "Particle.Vel", "Particle.Color", "Particle.ParticleID", "Particle.RibbonId", "Particle.Flags"]
        },
        {
          "name": "ChildSet",
          "maxParticles": 128,
          "channels": ["Particle.Age", "Particle.Lifetime", "Particle.Pos", "Particle.Vel", "Particle.Color", "Particle.ParticleID", "Particle.RibbonId", "Particle.Flags"],
          "eventHandlers": [
            {
              "sourceSet": "ParentSet",
              "eventType": "Birth",
              "spawnCountMin": 2,
              "spawnCountMax": 2,
              "spawnProbability": 1.0,
              "inheritPosition": true,
              "inheritVelocityFactor": 0.25,
              "inheritColor": true,
              "inheritRibbonId": true,
              "maxEventsPerStep": 32,
              "maxSpawnsPerStep": 64
            }
          ]
        }
      ]
    }
    )json";

    CParticleSystemAsset oAsset{};
    SPsyLoadResult oRes{};
    REQUIRE(CPsyLoader::LoadFromJsonString(pJson, oAsset, &oRes));
    REQUIRE(oRes.m_bSuccess);

    const SParticleSystemConfig& roCfg = oAsset.GetConfig();
    REQUIRE(roCfg.m_eBoundsMode == EBoundsMode::Fixed);
    REQUIRE(roCfg.m_oFixedLocalBounds.m_v3Min.m_fX == Catch::Approx(-2.0f));
    REQUIRE(roCfg.m_oFixedLocalBounds.m_v3Max.m_fY == Catch::Approx(5.0f));
    REQUIRE(roCfg.m_fDynamicBoundsPadding == Catch::Approx(0.5f));
    REQUIRE(roCfg.m_eCullPolicy == ECullPolicy::PauseSimulation);
    REQUIRE(roCfg.m_uMaxSubEmitterDepth == 3u);
    REQUIRE(roCfg.m_oClockConfig.m_fWarmupTime == Catch::Approx(0.25f));

    REQUIRE(oAsset.GetSetCount() == 2u);
    const SParticleSetAssetDesc* pParent = oAsset.GetSet(0u);
    const SParticleSetAssetDesc* pChild = oAsset.GetSet(1u);
    REQUIRE(pParent->m_bEmitBirthEvents);
    REQUIRE(pParent->m_bEmitDeathEvents);
    REQUIRE(pParent->m_bEmitLocationEvents);
    REQUIRE(pParent->m_fLocationEventInterval == Catch::Approx(0.1f));
    REQUIRE(pParent->m_uMaxLocationEventsPerStep == 16u);
    REQUIRE(pChild->m_vctEventHandlers.size() == 1u);
    REQUIRE(pChild->m_vctEventHandlers[0u].m_uSourceSetIndex == 0u);
    REQUIRE(pChild->m_vctEventHandlers[0u].m_eEventType == EParticleEventType::Birth);
    REQUIRE(pChild->m_vctEmitters.size() == 1u);

    // Instantiate and verify warmup triggers birth events & child spawns.
    CParticleSystemInstance oInst{};
    REQUIRE(oInst.Initialize(oAsset, 99ULL));
    oInst.Play();
    (void)oInst.Tick(SPsyFrameTime::Uniform(1.0f / 60.0f));
    REQUIRE(oInst.GetSetState(0u)->m_oStorage.AliveCount() == 4u);
    REQUIRE(oInst.GetSetState(1u)->m_oStorage.AliveCount() == 8u);
  }

  SECTION("Loader rejects cyclic sub-emitter JSON cleanly with diagnostic")
  {
    const char* pCycleJson = R"json(
    {
      "schemaVersion": 1,
      "name": "CyclicPsy",
      "sets": [
        {
          "name": "A",
          "maxParticles": 16,
          "subEmitters": [{ "sourceSet": "B", "eventType": "Death", "spawnCount": 1 }]
        },
        {
          "name": "B",
          "maxParticles": 16,
          "subEmitters": [{ "sourceSet": "A", "eventType": "Death", "spawnCount": 1 }]
        }
      ]
    }
    )json";

    CParticleSystemAsset oAsset{};
    SPsyLoadResult oRes{};
    REQUIRE_FALSE(CPsyLoader::LoadFromJsonString(pCycleJson, oAsset, &oRes));
    REQUIRE(oRes.HasErrors());
  }
}
