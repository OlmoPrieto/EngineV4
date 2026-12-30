#include <catch2/catch_test_macros.hpp>

#include "psy/ChannelStore.h"
#include "psy/ParticleStorage.h"
#include "psy/Pcg32.h"
#include "psy/PsyTypes.h"
#include "psy/TransientBuffer.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <set>
#include <vector>

#if defined(_MSC_VER)
#include <malloc.h>
#endif

// ============================================================================
// Global operator new / delete instrumentation for zero-heap-allocation test
// ============================================================================

namespace
{

std::atomic<bool> g_bTrackHeapAllocations{false};
std::atomic<uint64_t> g_uTrackedHeapAllocations{0u};

struct SHeapAllocationScope
{
  SHeapAllocationScope() noexcept
  {
    g_uTrackedHeapAllocations.store(0u, std::memory_order_seq_cst);
    g_bTrackHeapAllocations.store(true, std::memory_order_seq_cst);
  }

  ~SHeapAllocationScope() noexcept
  {
    g_bTrackHeapAllocations.store(false, std::memory_order_seq_cst);
  }

  [[nodiscard]] uint64_t Count() const noexcept
  {
    return g_uTrackedHeapAllocations.load(std::memory_order_seq_cst);
  }
};

void RecordTrackedAllocation() noexcept
{
  if (g_bTrackHeapAllocations.load(std::memory_order_relaxed))
  {
    g_uTrackedHeapAllocations.fetch_add(1u, std::memory_order_relaxed);
  }
}

void* AllocUnaligned(size_t _uSize) noexcept
{
  RecordTrackedAllocation();
  const size_t uAllocSize = (_uSize == 0u) ? 1u : _uSize;
  return std::malloc(uAllocSize);
}

void FreeUnaligned(void* _pPtr) noexcept
{
  std::free(_pPtr);
}

void* AllocAligned(size_t _uSize, size_t _uAlign) noexcept
{
  RecordTrackedAllocation();
  const size_t uAllocSize = (_uSize == 0u) ? 1u : _uSize;
  const size_t uEffectiveAlign = (_uAlign < sizeof(void*)) ? sizeof(void*) : _uAlign;
#if defined(_MSC_VER)
  return _aligned_malloc(uAllocSize, uEffectiveAlign);
#else
  void* pPtr = nullptr;
  if (posix_memalign(&pPtr, uEffectiveAlign, uAllocSize) != 0)
  {
    return nullptr;
  }
  return pPtr;
#endif
}

void FreeAligned(void* _pPtr) noexcept
{
#if defined(_MSC_VER)
  _aligned_free(_pPtr);
#else
  std::free(_pPtr);
#endif
}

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

using namespace psy;

// ============================================================================
// Test 1: ChannelStore 64B Alignment & Dynamic Schema
// ============================================================================

TEST_CASE("ChannelStore_Alignment64B_AndDynamicSchema", "[psy][F6-01a]")
{
  CChannelRegistry oRegistry{};

  // Built-in alias "Particle.ribbonId" -> EBuiltInChannel::RibbonId
  REQUIRE(oRegistry.FindChannel("Particle.RibbonId") == ToChannelId(EBuiltInChannel::RibbonId));
  REQUIRE(oRegistry.FindChannel("Particle.ribbonId") == ToChannelId(EBuiltInChannel::RibbonId));
  REQUIRE(oRegistry.RegisterChannel("Particle.ribbonId", EChannelScalarType::UInt32) ==
          ToChannelId(EBuiltInChannel::RibbonId));
  REQUIRE(oRegistry.RegisterChannel("Particle.ribbonId", EChannelScalarType::Float32) == kInvalidChannelId);

  // Namespace parsing checks
  EAttributeNamespace eNs = EAttributeNamespace::Particle;
  std::string_view svShort{};
  REQUIRE(CChannelRegistry::ParseAttributeName("Particle.CustomHeat", eNs, &svShort));
  REQUIRE(eNs == EAttributeNamespace::Particle);
  REQUIRE(svShort == "CustomHeat");
  REQUIRE(CChannelRegistry::ParseAttributeName("Set.BurstScale", eNs, &svShort));
  REQUIRE(eNs == EAttributeNamespace::Set);
  REQUIRE(svShort == "BurstScale");
  REQUIRE(CChannelRegistry::ParseAttributeName("System.WindStrength", eNs, &svShort));
  REQUIRE(eNs == EAttributeNamespace::System);
  REQUIRE(svShort == "WindStrength");
  REQUIRE_FALSE(CChannelRegistry::ParseAttributeName("Invalid.Foo", eNs));
  REQUIRE_FALSE(CChannelRegistry::ParseAttributeName("Particle.", eNs));

  // Built-in vector resolution
  SVectorChannelGroup oPosGroup{};
  REQUIRE(oRegistry.ResolveVectorGroup("Particle.Pos", oPosGroup));
  REQUIRE(oPosGroup.m_uComponentCount == 3u);
  REQUIRE(oPosGroup.m_auChannels[0] == ToChannelId(EBuiltInChannel::PosX));
  REQUIRE(oPosGroup.m_auChannels[1] == ToChannelId(EBuiltInChannel::PosY));
  REQUIRE(oPosGroup.m_auChannels[2] == ToChannelId(EBuiltInChannel::PosZ));

  SVectorChannelGroup oColorGroup{};
  REQUIRE(oRegistry.ResolveVectorGroup("Particle.Color", oColorGroup));
  REQUIRE(oColorGroup.m_uComponentCount == 4u);
  REQUIRE(oColorGroup.m_auChannels[3] == ToChannelId(EBuiltInChannel::ColorA));

  // Register custom channels across namespaces and scalar types
  const ChannelId uCustomHeat = oRegistry.RegisterChannel(
      "Particle.Heat", EChannelScalarType::Float32, SChannelDefaultValue::FromFloat(2.5f));
  const ChannelId uCustomLayer = oRegistry.RegisterChannel(
      "Particle.Layer", EChannelScalarType::Int32, SChannelDefaultValue::FromInt(-7));
  const ChannelId uCustomSetSeed = oRegistry.RegisterChannel(
      "Set.EmitterMode", EChannelScalarType::UInt32, SChannelDefaultValue::FromUInt(42u));
  const ChannelId uCustomSysWind = oRegistry.RegisterChannel(
      "System.WindGain", EChannelScalarType::Float32, SChannelDefaultValue::FromFloat(1.75f));

  REQUIRE(uCustomHeat != kInvalidChannelId);
  REQUIRE(uCustomLayer != kInvalidChannelId);
  REQUIRE(uCustomSetSeed != kInvalidChannelId);
  REQUIRE(uCustomSysWind != kInvalidChannelId);
  REQUIRE(oRegistry.FindChannel("Particle.Heat") == uCustomHeat);
  // Type conflict rejected
  REQUIRE(oRegistry.RegisterChannel("Particle.Heat", EChannelScalarType::Int32) == kInvalidChannelId);

  const uint32_t auCapacities[] = {1u, 17u, 63u, 129u, 500u};
  for (uint32_t uCap : auCapacities)
  {
    // Deliberately interleave namespaces and include duplicate ChannelIds
    const ChannelId auRequested[] = {
      ToChannelId(EBuiltInChannel::SetAge),
      ToChannelId(EBuiltInChannel::PosX),
      ToChannelId(EBuiltInChannel::ParticleId),
      uCustomSysWind,
      ToChannelId(EBuiltInChannel::PosX), // duplicate
      uCustomHeat,
      uCustomLayer,
      uCustomSetSeed,
      ToChannelId(EBuiltInChannel::SystemDeltaTime),
      ToChannelId(EBuiltInChannel::PosY),
      ToChannelId(EBuiltInChannel::SetAge) // duplicate
    };

    CChannelStore oStore{};
    REQUIRE(oStore.Initialize(uCap, auRequested, static_cast<uint32_t>(std::size(auRequested)), oRegistry));
    REQUIRE(oStore.IsInitialized());
    REQUIRE(oStore.GetParticleCapacity() == uCap);
    REQUIRE(oStore.GetParticleChannelCount() == 5u);
    REQUIRE(oStore.GetActiveChannelCount() == 9u);

    const size_t uExpectedStride = std::max<size_t>(kPsyChannelAlignment, AlignUp64(static_cast<size_t>(uCap) * 4u));
    REQUIRE(oStore.GetParticleChannelStrideBytes() == uExpectedStride);
    REQUIRE(oStore.GetTotalAllocatedBytes() == 5u * uExpectedStride + 4u * kPsyChannelAlignment);
    REQUIRE((reinterpret_cast<uintptr_t>(oStore.GetRawBuffer()) % kPsyChannelAlignment) == 0u);

    // Verify partitioning: Particle.* first, then Set.* / System.*
    const SActiveChannelSlot* pSlots = oStore.GetActiveSlots();
    size_t uRunningEnd = 0u;
    for (uint32_t uSlot = 0u; uSlot < oStore.GetActiveChannelCount(); ++uSlot)
    {
      const SActiveChannelSlot& roSlot = pSlots[uSlot];
      if (uSlot < oStore.GetParticleChannelCount())
      {
        REQUIRE(roSlot.m_eNamespace == EAttributeNamespace::Particle);
        REQUIRE(roSlot.m_uStrideBytes == uExpectedStride);
        REQUIRE(roSlot.m_uElementCapacity == uCap);
      }
      else
      {
        REQUIRE(roSlot.m_eNamespace != EAttributeNamespace::Particle);
        REQUIRE(roSlot.m_uStrideBytes == kPsyChannelAlignment);
        REQUIRE(roSlot.m_uElementCapacity == 1u);
      }

      // Non-overlapping & 64B aligned offsets
      REQUIRE((roSlot.m_uByteOffset % kPsyChannelAlignment) == 0u);
      REQUIRE(roSlot.m_uByteOffset >= uRunningEnd);
      uRunningEnd = roSlot.m_uByteOffset + roSlot.m_uStrideBytes;

      // Typed pointer alignment check
      uintptr_t uAddr = 0u;
      if (roSlot.m_eScalarType == EChannelScalarType::Float32)
      {
        const float* pPtr = oStore.GetFloat(roSlot.m_uId);
        REQUIRE(pPtr != nullptr);
        REQUIRE(oStore.GetUInt(roSlot.m_uId) == nullptr);
        REQUIRE(oStore.GetInt(roSlot.m_uId) == nullptr);
        uAddr = reinterpret_cast<uintptr_t>(pPtr);
      }
      else if (roSlot.m_eScalarType == EChannelScalarType::UInt32)
      {
        const uint32_t* pPtr = oStore.GetUInt(roSlot.m_uId);
        REQUIRE(pPtr != nullptr);
        REQUIRE(oStore.GetFloat(roSlot.m_uId) == nullptr);
        REQUIRE(oStore.GetInt(roSlot.m_uId) == nullptr);
        uAddr = reinterpret_cast<uintptr_t>(pPtr);
      }
      else
      {
        const int32_t* pPtr = oStore.GetInt(roSlot.m_uId);
        REQUIRE(pPtr != nullptr);
        REQUIRE(oStore.GetFloat(roSlot.m_uId) == nullptr);
        REQUIRE(oStore.GetUInt(roSlot.m_uId) == nullptr);
        uAddr = reinterpret_cast<uintptr_t>(pPtr);
      }
      REQUIRE((uAddr % kPsyChannelAlignment) == 0u);
    }

    // Unrequested channels return nullptr
    REQUIRE_FALSE(oStore.HasChannel(EBuiltInChannel::PosZ));
    REQUIRE(oStore.GetFloat(EBuiltInChannel::PosZ) == nullptr);
    REQUIRE(oStore.GetFloat(EBuiltInChannel::VelX) == nullptr);
    REQUIRE(oStore.GetUInt(EBuiltInChannel::RibbonId) == nullptr);

    // Uniforms initialized to defaults and writable
    REQUIRE(oStore.GetUniformFloat(uCustomSysWind) == 1.75f);
    REQUIRE(oStore.GetUniformUInt(uCustomSetSeed) == 42u);
    REQUIRE(oStore.SetUniformFloat(uCustomSysWind, 3.25f));
    REQUIRE(oStore.GetUniformFloat(uCustomSysWind) == 3.25f);
    REQUIRE(oStore.SetUniformUInt(uCustomSetSeed, 99u));
    REQUIRE(oStore.GetUniformUInt(uCustomSetSeed) == 99u);

    // Particle default reset works on custom channels
    oStore.ResetParticleSpanToDefaults(0u, uCap);
    REQUIRE(oStore.GetFloat(uCustomHeat)[0] == 2.5f);
    REQUIRE(oStore.GetInt(uCustomLayer)[uCap - 1u] == -7);
  }
}

// ============================================================================
// Test 2: Zero Heap Allocations over 10,000 Spawn/Update/Death/Reset Cycles
// ============================================================================

TEST_CASE("ParticleStorage_ZeroHeapAllocations_10kSpawnDeathCycles", "[psy][F6-01a]")
{
  const ChannelId auChannels[] = {
    ToChannelId(EBuiltInChannel::Age),
    ToChannelId(EBuiltInChannel::Lifetime),
    ToChannelId(EBuiltInChannel::PosX),
    ToChannelId(EBuiltInChannel::VelX),
    ToChannelId(EBuiltInChannel::ColorA)
  };

  const ECompactionMode aeModes[2] = {
    ECompactionMode::OverwriteAndPop,
    ECompactionMode::RingBufferFIFO
  };

  for (ECompactionMode eMode : aeModes)
  {
    SParticleStorageConfig oCfg{};
    oCfg.m_uMaxParticles = 256u;
    oCfg.m_eCompactionMode = eMode;
    oCfg.m_eOverflowPolicy = EOverflowPolicy::RecycleOldest;
    oCfg.m_uSeed = 0x123456789ABCDEF0ULL;
    oCfg.m_uStream = 7u;
    oCfg.m_puChannels = auChannels;
    oCfg.m_uChannelCount = static_cast<uint32_t>(std::size(auChannels));

    CParticleStorage oStorage{};
    REQUIRE(oStorage.Initialize(oCfg));

    STransientScratchPad128 oScratch{};
    STransientFloatChunk128 oTempPos{};
    uint32_t auKillIndices[72]{};

    // Strict zero-heap-allocation measurement window after Initialize()
    {
      SHeapAllocationScope oAllocScope{};

      float* pPosX = oStorage.GetStore().GetFloat(EBuiltInChannel::PosX);
      float* pVelX = oStorage.GetStore().GetFloat(EBuiltInChannel::VelX);
      float* pLifetime = oStorage.GetStore().GetFloat(EBuiltInChannel::Lifetime);

      for (uint32_t uCycle = 0u; uCycle < 10000u; ++uCycle)
      {
        const uint32_t uSpawnReq = (uCycle % 17u) + 1u;
        const SSpawnResult oSpawned = oStorage.Spawn(uSpawnReq);

        // Initialize newly spawned particles via SSpanChunkCursor + STransientScratchPad128
        SSpanChunkCursor oSpawnCursor(oSpawned.m_oSpawnedSpans, kTransientChunkSize128);
        SSpanChunk oChunk{};
        while (oSpawnCursor.Next(oChunk))
        {
          oScratch.ResetLanes();
          const uint32_t uLaneVel = oScratch.AcquireLane();
          float* pVelScratch = oScratch.GetFloatLane(uLaneVel);
          for (uint32_t uIdx = 0u; uIdx < oChunk.m_uCount; ++uIdx)
          {
            pVelScratch[uIdx] = oStorage.GetRng().NextFloatRange(1.0f, 5.0f);
            pLifetime[oChunk.m_uOffset + uIdx] = 0.25f;
          }
          oTempPos.Fill(0.0f, oChunk.m_uCount);
          oTempPos.StoreTo(pPosX, oChunk.m_uOffset, oChunk.m_uCount);
          std::memcpy(pVelX + oChunk.m_uOffset, pVelScratch, static_cast<size_t>(oChunk.m_uCount) * sizeof(float));
        }

        // Simulate active spans in 128-wide L1 chunks
        SSpanChunkCursor oSimCursor(oStorage.GetActiveSpans(), kTransientChunkSize128);
        while (oSimCursor.Next(oChunk))
        {
          oTempPos.LoadFrom(pPosX, oChunk.m_uOffset, oChunk.m_uCount);
          for (uint32_t uIdx = 0u; uIdx < oChunk.m_uCount; ++uIdx)
          {
            oTempPos[uIdx] += pVelX[oChunk.m_uOffset + uIdx] * 0.05f;
          }
          oTempPos.StoreTo(pPosX, oChunk.m_uOffset, oChunk.m_uCount);
        }

        (void)oStorage.AdvanceAgeAndReap(0.05f);

        // Exercise both small (<= 64) and large (> 64) KillBatch paths
        if ((uCycle % 50u) == 25u && oStorage.OccupiedCount() > 4u)
        {
          const uint32_t auSmall[4] = {0u, 2u, 2u, oStorage.OccupiedCount() - 1u};
          (void)oStorage.KillBatch(auSmall, 4u);
        }
        else if ((uCycle % 250u) == 200u && oStorage.OccupiedCount() > 72u)
        {
          for (uint32_t uIdx = 0u; uIdx < 72u; ++uIdx)
          {
            auKillIndices[uIdx] = (uIdx * 3u) % oStorage.OccupiedCount();
          }
          (void)oStorage.KillBatch(auKillIndices, 72u);
        }

        if ((uCycle % 500u) == 499u)
        {
          oStorage.Reset(true);
        }
      }

      REQUIRE(oAllocScope.Count() == 0u);
    }
  }
}

// ============================================================================
// Test 3: OverwriteAndPop Boundary/Batch Kills & RecycleOldest
// ============================================================================

TEST_CASE("OverwriteAndPop_BoundaryAndBatchKills_AndRecycleOldest", "[psy][F6-01a]")
{
  const ChannelId auChannels[] = {
    ToChannelId(EBuiltInChannel::Age),
    ToChannelId(EBuiltInChannel::Lifetime),
    ToChannelId(EBuiltInChannel::PosX)
  };

  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 8u;
  oCfg.m_eCompactionMode = ECompactionMode::OverwriteAndPop;
  oCfg.m_eOverflowPolicy = EOverflowPolicy::DropNew;
  oCfg.m_puChannels = auChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(std::size(auChannels));

  CParticleStorage oStorage{};
  REQUIRE(oStorage.Initialize(oCfg));

  // Mandatory channels auto-included
  REQUIRE(oStorage.GetStore().HasChannel(EBuiltInChannel::ParticleId));
  REQUIRE(oStorage.GetStore().HasChannel(EBuiltInChannel::RibbonId));
  REQUIRE(oStorage.GetStore().HasChannel(EBuiltInChannel::Flags));

  uint32_t* pIds = oStorage.GetStore().GetUInt(EBuiltInChannel::ParticleId);
  float* pAge = oStorage.GetStore().GetFloat(EBuiltInChannel::Age);
  float* pLife = oStorage.GetStore().GetFloat(EBuiltInChannel::Lifetime);

  // Boundary kills: 1 -> 0
  REQUIRE(oStorage.Spawn(1u).m_uSpawnedCount == 1u);
  REQUIRE(oStorage.AliveCount() == 1u);
  REQUIRE(oStorage.KillAt(0u));
  REQUIRE(oStorage.AliveCount() == 0u);
  REQUIRE(oStorage.GetActiveSpans().m_uSpanCount == 0u);
  REQUIRE_FALSE(oStorage.KillAt(0u));

  // Kill index 0 and aliveCount - 1
  oStorage.Reset(true);
  REQUIRE(oStorage.Spawn(6u).m_uSpawnedCount == 6u); // IDs: [1, 2, 3, 4, 5, 6]
  REQUIRE(oStorage.KillAt(0u));                      // slot 0 gets 6 -> [6, 2, 3, 4, 5]
  REQUIRE(oStorage.AliveCount() == 5u);
  REQUIRE(pIds[0] == 6u);
  REQUIRE(oStorage.KillAt(oStorage.AliveCount() - 1u)); // kills slot 4 (ID 5) -> [6, 2, 3, 4]
  REQUIRE(oStorage.AliveCount() == 4u);
  REQUIRE(pIds[0] == 6u);
  REQUIRE(pIds[1] == 2u);
  REQUIRE(pIds[2] == 3u);
  REQUIRE(pIds[3] == 4u);

  // KillBatch with unsorted, boundary, and duplicate indices: {4, 0, 2, 4, 3}
  oStorage.Reset(true);
  REQUIRE(oStorage.Spawn(6u).m_uSpawnedCount == 6u); // slots 0..5 -> IDs 1..6
  const uint32_t auBatch[] = {4u, 0u, 2u, 4u, 3u};
  REQUIRE(oStorage.KillBatch(auBatch, static_cast<uint32_t>(std::size(auBatch))) == 4u);
  REQUIRE(oStorage.AliveCount() == 2u);
  REQUIRE(oStorage.OccupiedCount() == 2u);
  REQUIRE(oStorage.HiddenCount() == 0u);
  // Survivors must be original slots 1 (ID 2) and 5 (ID 6), contiguous in [0..1]
  std::set<uint32_t> setSurvivors{pIds[0], pIds[1]};
  REQUIRE(setSurvivors == std::set<uint32_t>{2u, 6u});
  const SActiveSpans oSpans = oStorage.GetActiveSpans();
  REQUIRE(oSpans.m_uSpanCount == 1u);
  REQUIRE(oSpans.m_aoSpans[0].m_uOffset == 0u);
  REQUIRE(oSpans.m_aoSpans[0].m_uCount == 2u);

  // ReapExpired with consecutive deaths at the end
  oStorage.Reset(true);
  REQUIRE(oStorage.Spawn(6u).m_uSpawnedCount == 6u);
  pAge[3] = 2.0f;
  pLife[3] = 1.0f;
  pAge[4] = 1.0f;
  pLife[4] = 1.0f;
  pAge[5] = 0.0f;
  pLife[5] = 0.0f;
  REQUIRE(oStorage.ReapExpired() == 3u);
  REQUIRE(oStorage.AliveCount() == 3u);
  REQUIRE(pIds[0] == 1u);
  REQUIRE(pIds[1] == 2u);
  REQUIRE(pIds[2] == 3u);

  // DropNew vs RecycleOldest
  oStorage.Reset(true);
  oStorage.SetOverflowPolicy(EOverflowPolicy::DropNew);
  REQUIRE(oStorage.Spawn(6u).m_uSpawnedCount == 6u);
  const SSpawnResult oDropRes = oStorage.Spawn(5u);
  REQUIRE(oDropRes.m_uSpawnedCount == 2u);
  REQUIRE(oDropRes.m_uDroppedCount == 3u);
  REQUIRE(oDropRes.m_uRecycledCount == 0u);
  REQUIRE(oStorage.AliveCount() == 8u);

  // Switch to RecycleOldest: must NOT evict while below capacity
  oStorage.Reset(true);
  oStorage.SetOverflowPolicy(EOverflowPolicy::RecycleOldest);
  const SSpawnResult oUnderCap = oStorage.Spawn(5u);
  REQUIRE(oUnderCap.m_uSpawnedCount == 5u);
  REQUIRE(oUnderCap.m_uRecycledCount == 0u);

  // Fill to capacity (8), then reorder by killing slot 0 so minimum ID (2) is at slot 1, not slot 0
  REQUIRE(oStorage.Spawn(3u).m_uSpawnedCount == 3u); // IDs: [1, 2, 3, 4, 5, 6, 7, 8]
  REQUIRE(oStorage.KillAt(0u));                      // IDs: [8, 2, 3, 4, 5, 6, 7]
  REQUIRE(oStorage.Spawn(1u).m_uSpawnedCount == 1u); // IDs: [8, 2, 3, 4, 5, 6, 7, 9] (not full yet -> no recycle!)
  REQUIRE(oStorage.AliveCount() == 8u);
  REQUIRE(pIds[1] == 2u);

  // Now full: single spawn must overwrite exact slot of minimum ParticleID (slot 1, ID 2) in-place!
  const SSpawnResult oRecycleOne = oStorage.Spawn(1u);
  REQUIRE(oRecycleOne.m_uSpawnedCount == 1u);
  REQUIRE(oRecycleOne.m_uRecycledCount == 1u);
  REQUIRE(oRecycleOne.m_uDroppedCount == 0u);
  REQUIRE(oRecycleOne.m_oSpawnedSpans.m_uSpanCount == 1u);
  REQUIRE(oRecycleOne.m_oSpawnedSpans.m_aoSpans[0].m_uOffset == 1u);
  REQUIRE(oRecycleOne.m_oSpawnedSpans.m_aoSpans[0].m_uCount == 1u);
  REQUIRE(pIds[1] == 10u);

  // Multi-spawn recycle: evicts 3 smallest IDs (3, 4, 5) and returns 1 contiguous span of length 3
  const SSpawnResult oRecycleThree = oStorage.Spawn(3u);
  REQUIRE(oRecycleThree.m_uSpawnedCount == 3u);
  REQUIRE(oRecycleThree.m_uRecycledCount == 3u);
  REQUIRE(oRecycleThree.m_uDroppedCount == 0u);
  REQUIRE(oRecycleThree.m_oSpawnedSpans.m_uSpanCount == 1u);
  REQUIRE(oRecycleThree.m_oSpawnedSpans.m_aoSpans[0].m_uCount == 3u);
  REQUIRE(oStorage.AliveCount() == 8u);

  std::set<uint32_t> setAllIds(pIds, pIds + oStorage.AliveCount());
  REQUIRE(setAllIds.count(3u) == 0u);
  REQUIRE(setAllIds.count(4u) == 0u);
  REQUIRE(setAllIds.count(5u) == 0u);
  REQUIRE(setAllIds.count(11u) == 1u);
  REQUIRE(setAllIds.count(12u) == 1u);
  REQUIRE(setAllIds.count(13u) == 1u);
}

// ============================================================================
// Test 4: RingBufferFIFO Wrap-Around, Hidden Interior Dead & Head Recycle
// ============================================================================

TEST_CASE("RingBufferFIFO_MultipleWrapAround_HiddenInteriorDead_AndHeadRecycle", "[psy][F6-01a]")
{
  const ChannelId auChannels[] = {
    ToChannelId(EBuiltInChannel::Age),
    ToChannelId(EBuiltInChannel::Lifetime),
    ToChannelId(EBuiltInChannel::ColorA)
  };

  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 16u;
  oCfg.m_eCompactionMode = ECompactionMode::RingBufferFIFO;
  oCfg.m_eOverflowPolicy = EOverflowPolicy::RecycleOldest;
  oCfg.m_puChannels = auChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(std::size(auChannels));

  CParticleStorage oStorage{};
  REQUIRE(oStorage.Initialize(oCfg));

  const uint32_t* pIds = oStorage.GetStore().GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t* pRibbons = oStorage.GetStore().GetUInt(EBuiltInChannel::RibbonId);
  const uint32_t* pFlags = oStorage.GetStore().GetUInt(EBuiltInChannel::Flags);
  const float* pColorA = oStorage.GetStore().GetFloat(EBuiltInChannel::ColorA);

  auto fnAssertChronologicalOrder = [&]()
  {
    const SActiveSpans oSpans = oStorage.GetActiveSpans();
    REQUIRE(oSpans.TotalCount() == oStorage.OccupiedCount());

    uint32_t uPrevId = 0u;
    for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
    {
      const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
      for (uint32_t uIdx = 0u; uIdx < roSpan.m_uCount; ++uIdx)
      {
        const uint32_t uSlot = roSpan.m_uOffset + uIdx;
        REQUIRE(pIds[uSlot] > uPrevId);
        uPrevId = pIds[uSlot];
      }
    }
  };

  // > 5x MaxParticles wrap-arounds (16 * 6 = 96+ spawns)
  bool bSawSingleSpan = false;
  bool bSawWrappedTwoSpans = false;
  for (uint32_t uStep = 0u; uStep < 40u; ++uStep)
  {
    if ((uStep % 10u) == 0u)
    {
      (void)oStorage.StartNewRibbon();
    }
    const SSpawnResult oRes = oStorage.Spawn(3u);
    REQUIRE(oRes.m_uSpawnedCount == 3u);

    const SActiveSpans oSpans = oStorage.GetActiveSpans();
    if (oSpans.m_uSpanCount == 1u)
    {
      bSawSingleSpan = true;
    }
    else if (oSpans.m_uSpanCount == 2u)
    {
      bSawWrappedTwoSpans = true;
      REQUIRE(oSpans.m_aoSpans[0].m_uOffset == oStorage.HeadIndex());
      REQUIRE(oSpans.m_aoSpans[1].m_uOffset == 0u);
    }

    fnAssertChronologicalOrder();

    // Pop head occasionally to advance ring with partial occupancy too
    if ((uStep % 3u) == 1u && oStorage.OccupiedCount() > 0u)
    {
      REQUIRE(oStorage.KillAt(oStorage.HeadIndex()));
      fnAssertChronologicalOrder();
    }
  }

  REQUIRE(bSawSingleSpan);
  REQUIRE(bSawWrappedTwoSpans);
  REQUIRE(oStorage.GetNextParticleId() > 16u * 5u);

  // Ribbon segmentation verification
  oStorage.Reset(true);
  REQUIRE(oStorage.GetActiveRibbonId() == 0u);
  (void)oStorage.Spawn(3u);
  REQUIRE(pRibbons[0] == 0u);
  REQUIRE(pRibbons[2] == 0u);
  const uint32_t uNewRibbon = oStorage.StartNewRibbon();
  REQUIRE(uNewRibbon == 1u);
  (void)oStorage.Spawn(3u);
  REQUIRE(pRibbons[3] == 1u);
  REQUIRE(pRibbons[5] == 1u);

  // Hidden interior dead nodes + PruneDeadHead draining head + consecutive hidden nodes
  oStorage.Reset(true);
  REQUIRE(oStorage.Spawn(6u).m_uSpawnedCount == 6u); // slots 0..5, head=0, tail=6
  REQUIRE(pColorA[1] == 1.0f);
  REQUIRE(pColorA[2] == 1.0f);

  // Kill interior slots 1 and 2
  REQUIRE(oStorage.KillAt(1u));
  REQUIRE(oStorage.KillAt(2u));
  REQUIRE_FALSE(oStorage.KillAt(1u)); // already hidden

  REQUIRE(oStorage.IsNodeHidden(1u));
  REQUIRE(oStorage.IsNodeHidden(2u));
  REQUIRE((pFlags[1] & kParticleFlagHiddenDead) != 0u);
  REQUIRE((pFlags[1] & kParticleFlagVisible) == 0u);
  REQUIRE(pColorA[1] == 0.0f);
  REQUIRE(pColorA[2] == 0.0f);
  REQUIRE(oStorage.OccupiedCount() == 6u);
  REQUIRE(oStorage.AliveCount() == 4u);
  REQUIRE(oStorage.HiddenCount() == 2u);

  // Killing head (0) must prune 0, 1, and 2 in one go, advancing head to 3!
  REQUIRE(oStorage.KillAt(0u));
  REQUIRE(oStorage.HeadIndex() == 3u);
  REQUIRE(oStorage.OccupiedCount() == 3u);
  REQUIRE(oStorage.AliveCount() == 3u);
  REQUIRE(oStorage.HiddenCount() == 0u);

  // O(1) Head Recycle at full capacity + automatic drain of trailing HiddenDead at new head
  oStorage.Reset(true);
  REQUIRE(oStorage.Spawn(16u).m_uSpawnedCount == 16u); // full: head=0, tail=0
  // Hide slot 1 and 2 (right behind head=0)
  REQUIRE(oStorage.KillAt(1u));
  REQUIRE(oStorage.KillAt(2u));
  REQUIRE(oStorage.OccupiedCount() == 16u);
  REQUIRE(oStorage.AliveCount() == 14u);

  // Spawn 1 at full capacity: overwrites head=0 in O(1), advances head to 1 -> PruneDeadHead drains 1 & 2 -> head=3!
  const SSpawnResult oHeadRecycle = oStorage.Spawn(1u);
  REQUIRE(oHeadRecycle.m_uSpawnedCount == 1u);
  REQUIRE(oHeadRecycle.m_uRecycledCount == 1u);
  REQUIRE(oHeadRecycle.m_oSpawnedSpans.m_uSpanCount == 1u);
  REQUIRE(oHeadRecycle.m_oSpawnedSpans.m_aoSpans[0].m_uOffset == 0u);
  REQUIRE(oStorage.HeadIndex() == 3u);
  REQUIRE_FALSE(oStorage.IsNodeHidden(oStorage.HeadIndex()));
  REQUIRE(oStorage.OccupiedCount() == 14u);
  REQUIRE(oStorage.AliveCount() == 14u);
  REQUIRE(oStorage.HiddenCount() == 0u);
  fnAssertChronologicalOrder();
}

// ============================================================================
// Test 5: PCG32 Determinism & Stateless ParticleID Hash Invariance
// ============================================================================

TEST_CASE("Pcg32_SeedAndStreamDeterminism_AndParticleIdHash", "[psy][F6-01a]")
{
  // Bit-for-bit determinism for identical (seed, stream)
  CPcg32 oRngA(0xCAFEBABE12345678ULL, 99ULL);
  CPcg32 oRngB(0xCAFEBABE12345678ULL, 99ULL);
  REQUIRE(oRngA == oRngB);

  for (uint32_t uIdx = 0u; uIdx < 1000u; ++uIdx)
  {
    REQUIRE(oRngA.NextUInt32() == oRngB.NextUInt32());
  }
  REQUIRE(oRngA == oRngB);

  // Divergence with different seed or different stream
  CPcg32 oDiffSeed(0xCAFEBABE12345679ULL, 99ULL);
  CPcg32 oDiffStream(0xCAFEBABE12345678ULL, 100ULL);
  CPcg32 oRef(0xCAFEBABE12345678ULL, 99ULL);

  uint32_t uSeedMatches = 0u;
  uint32_t uStreamMatches = 0u;
  for (uint32_t uIdx = 0u; uIdx < 64u; ++uIdx)
  {
    const uint32_t uValRef = oRef.NextUInt32();
    if (oDiffSeed.NextUInt32() == uValRef)
    {
      ++uSeedMatches;
    }
    if (oDiffStream.NextUInt32() == uValRef)
    {
      ++uStreamMatches;
    }
  }
  REQUIRE(uSeedMatches < 4u);
  REQUIRE(uStreamMatches < 4u);

  // NextFloat01 strictly in [0.0f, 1.0f), NextFloatBipolar in [-1.0f, 1.0f), NextUInt32Bound in [0, bound)
  CPcg32 oRangeRng(42ULL, 1ULL);
  for (uint32_t uIdx = 0u; uIdx < 10000u; ++uIdx)
  {
    const float f01 = oRangeRng.NextFloat01();
    REQUIRE(f01 >= 0.0f);
    REQUIRE(f01 < 1.0f);

    const float fBi = oRangeRng.NextFloatBipolar();
    REQUIRE(fBi >= -1.0f);
    REQUIRE(fBi < 1.0f);

    const uint32_t uBound = oRangeRng.NextUInt32Bound(13u);
    REQUIRE(uBound < 13u);
  }
  REQUIRE(oRangeRng.NextUInt32Bound(0u) == 0u);
  REQUIRE(oRangeRng.NextUInt32Bound(1u) == 0u);
  REQUIRE(oRangeRng.NextFloatRange(3.5f, 3.5f) == 3.5f);

  // CParticleStorage::Reset(true) reproduces RNG sequence bit-for-bit
  SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 16u;
  oCfg.m_eCompactionMode = ECompactionMode::OverwriteAndPop;
  oCfg.m_uSeed = 0xDEADBEEF00000001ULL;
  oCfg.m_uStream = 17ULL;

  CParticleStorage oStorage{};
  REQUIRE(oStorage.Initialize(oCfg));

  uint32_t auSeq1[16]{};
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    auSeq1[uIdx] = oStorage.GetRng().NextUInt32();
  }

  oStorage.Reset(true);
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    REQUIRE(oStorage.GetRng().NextUInt32() == auSeq1[uIdx]);
  }

  // Reset(false) does NOT rewind the RNG
  const uint32_t uNextExpected = oStorage.GetRng().GetState() != 0ULL ? 1u : 1u;
  (void)uNextExpected;
  const CPcg32 oSnapshotAfterRun = oStorage.GetRng();
  oStorage.Reset(false);
  REQUIRE(oStorage.GetRng() == oSnapshotAfterRun);

  // HashParticleId / HashParticleFloat01 invariance across OverwriteAndPop slot reordering
  oStorage.Reset(true);
  REQUIRE(oStorage.Spawn(6u).m_uSpawnedCount == 6u); // slots 0..5 -> IDs 1..6
  const uint32_t* pIds = oStorage.GetStore().GetUInt(EBuiltInChannel::ParticleId);

  const uint32_t uTrackedId = pIds[5]; // ID 6 currently at slot 5
  const uint32_t uHashBefore = HashParticleId(uTrackedId, 0x55AAu);
  const float fHashBefore = HashParticleFloat01(uTrackedId, 0x55AAu);
  REQUIRE(fHashBefore >= 0.0f);
  REQUIRE(fHashBefore < 1.0f);

  // Kill slot 0 -> particle ID 6 moves from slot 5 to slot 0
  REQUIRE(oStorage.KillAt(0u));
  REQUIRE(pIds[0] == uTrackedId);
  REQUIRE(HashParticleId(pIds[0], 0x55AAu) == uHashBefore);
  REQUIRE(HashParticleFloat01(pIds[0], 0x55AAu) == fHashBefore);

  // Different salts produce distinct hashes
  REQUIRE(HashParticleId(uTrackedId, 1u) != HashParticleId(uTrackedId, 2u));
}
