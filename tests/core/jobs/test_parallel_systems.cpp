#include <catch2/catch_test_macros.hpp>

#include "core/jobs/JobSystem.h"
#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/CommandBuffer.h"
#include "ecs/Registry.h"
#include "physics/CollisionLayer.h"
#include "physics/ConvexHull.h"
#include "physics/DynamicBVH.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsQueries.h"
#include "physics/PhysicsWorld.h"
#include "scene/Transform.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace
{

struct STrackedPosition
{
  float m_fX = 0.0f;
  float m_fY = 0.0f;
  float m_fZ = 0.0f;
  uint32_t m_uTag = 0u;
};

struct alignas(16) SAlignedPayload
{
  core::math::Mat4 m_m4Data = core::math::Mat4::Identity();
  uint32_t m_uOwner = 0u;
  uint32_t m_auPad[3] = { 0u, 0u, 0u };
};

struct STagComponent
{
  uint32_t m_uFlags = 0u;
};

struct SDtorCounterPayload
{
  std::atomic<uint32_t>* m_pDtorCount = nullptr;
  uint32_t m_uValue = 0u;

  SDtorCounterPayload() noexcept = default;
  SDtorCounterPayload(std::atomic<uint32_t>* _pCounter, uint32_t _uVal) noexcept
    : m_pDtorCount(_pCounter)
    , m_uValue(_uVal)
  {
  }

  SDtorCounterPayload(SDtorCounterPayload&& _oOther) noexcept
    : m_pDtorCount(_oOther.m_pDtorCount)
    , m_uValue(_oOther.m_uValue)
  {
    _oOther.m_pDtorCount = nullptr;
  }

  SDtorCounterPayload& operator=(SDtorCounterPayload&& _oOther) noexcept
  {
    if (this != &_oOther)
    {
      if (m_pDtorCount != nullptr)
      {
        m_pDtorCount->fetch_add(1u, std::memory_order_relaxed);
      }
      m_pDtorCount = _oOther.m_pDtorCount;
      m_uValue = _oOther.m_uValue;
      _oOther.m_pDtorCount = nullptr;
    }
    return *this;
  }

  ~SDtorCounterPayload() noexcept
  {
    if (m_pDtorCount != nullptr)
    {
      m_pDtorCount->fetch_add(1u, std::memory_order_relaxed);
    }
  }
};

// Deterministic pseudo-random generator (xorshift32) for reproducible test scenes.
struct STestRng
{
  uint32_t m_uState = 0x12345678u;

  uint32_t NextU32() noexcept
  {
    uint32_t uX = m_uState;
    uX ^= uX << 13u;
    uX ^= uX >> 17u;
    uX ^= uX << 5u;
    m_uState = uX;
    return uX;
  }

  float NextFloat01() noexcept
  {
    return static_cast<float>(NextU32() & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
  }

  float NextRange(float _fMin, float _fMax) noexcept
  {
    return _fMin + (_fMax - _fMin) * NextFloat01();
  }
};

bool Mat4BitEqual(const core::math::Mat4& _rA, const core::math::Mat4& _rB) noexcept
{
  return std::memcmp(&_rA, &_rB, sizeof(core::math::Mat4)) == 0;
}

bool BVHRayHitBitEqual(const physics::SBVHRayHit& _rA, const physics::SBVHRayHit& _rB) noexcept
{
  return std::memcmp(&_rA, &_rB, sizeof(physics::SBVHRayHit)) == 0;
}

bool RaycastHitBitEqual(const physics::SRaycastHit& _rA, const physics::SRaycastHit& _rB) noexcept
{
  return std::memcmp(&_rA.m_v3Point, &_rB.m_v3Point, sizeof(core::math::Vec3)) == 0 &&
         std::memcmp(&_rA.m_v3Normal, &_rB.m_v3Normal, sizeof(core::math::Vec3)) == 0 &&
         std::memcmp(&_rA.m_fDistance, &_rB.m_fDistance, sizeof(float)) == 0 &&
         std::memcmp(&_rA.m_fFraction, &_rB.m_fFraction, sizeof(float)) == 0 &&
         _rA.m_hBody == _rB.m_hBody &&
         _rA.m_hEntity == _rB.m_hEntity &&
         _rA.m_iProxyId == _rB.m_iProxyId &&
         _rA.m_uLayerBits == _rB.m_uLayerBits &&
         _rA.m_uFlags == _rB.m_uFlags;
}

void RecordItemCommands(
    ecs::CCommandBuffer& _rCmd,
    uint32_t _uItemIndex,
    const std::vector<ecs::Entity>& _rvctBaseEntities)
{
  // Use 1-based key so key != 0 activates deterministic key-ordered merge.
  _rCmd.SetOrderKey(static_cast<uint64_t>(_uItemIndex) + 1ull);

  const ecs::Entity hLive = _rvctBaseEntities[_uItemIndex];
  const uint32_t uMode = _uItemIndex % 5u;

  if (uMode == 0u)
  {
    // Spawn a deferred entity, attach aligned + POD components, and remove a tag.
    const ecs::DeferredEntity hDef = _rCmd.CreateEntity();
    _rCmd.Emplace<STrackedPosition>(
        hDef,
        static_cast<float>(_uItemIndex) * 1.5f,
        -static_cast<float>(_uItemIndex) * 0.25f,
        static_cast<float>(_uItemIndex % 17u),
        _uItemIndex);
    _rCmd.Emplace<STagComponent>(hDef, _uItemIndex ^ 0xA5A5u);
    _rCmd.Emplace<SAlignedPayload>(
        hDef,
        core::math::Mat4::Translate(core::math::Vec3(
            static_cast<float>(_uItemIndex), 2.0f, -3.0f)),
        _uItemIndex);
    if ((_uItemIndex % 10u) == 0u)
    {
      _rCmd.Remove<STagComponent>(hDef);
    }
  }
  else if (uMode == 1u)
  {
    // Mutate existing live entity by replacing STrackedPosition and removing STagComponent.
    _rCmd.Emplace<STrackedPosition>(
        hLive,
        static_cast<float>(_uItemIndex) * 2.0f,
        10.0f,
        -5.0f,
        _uItemIndex + 10000u);
    _rCmd.Remove<STagComponent>(hLive);
  }
  else if (uMode == 2u)
  {
    // Destroy live entity.
    _rCmd.DestroyEntity(hLive);
  }
  else if (uMode == 3u)
  {
    // Create a deferred entity, emplace a component, then destroy the deferred entity in same batch.
    const ecs::DeferredEntity hTemp = _rCmd.CreateEntity();
    _rCmd.Emplace<STrackedPosition>(hTemp, 1.0f, 2.0f, 3.0f, 999u);
    _rCmd.DestroyEntity(hTemp);
  }
  else
  {
    // Add aligned payload to live entity.
    _rCmd.Emplace<SAlignedPayload>(
        hLive,
        core::math::Mat4::Scale(core::math::Vec3(2.0f, 3.0f, 4.0f)),
        _uItemIndex + 50000u);
  }
}

void VerifyRegistriesBitIdentical(const ecs::CRegistry& _rSeq, const ecs::CRegistry& _rPar)
{
  REQUIRE(_rPar.AliveCount() == _rSeq.AliveCount());

  std::vector<ecs::Entity> vctSeqAlive;
  std::vector<ecs::Entity> vctParAlive;
  _rSeq.GetAliveEntities(vctSeqAlive);
  _rPar.GetAliveEntities(vctParAlive);
  REQUIRE(vctParAlive.size() == vctSeqAlive.size());
  for (size_t i = 0u; i < vctSeqAlive.size(); ++i)
  {
    REQUIRE(vctParAlive[i] == vctSeqAlive[i]);
  }

  auto CheckPool = [&](auto _oTag)
  {
    using TComp = decltype(_oTag);
    const auto* pSeqPool = _rSeq.TryGetPool<TComp>();
    const auto* pParPool = _rPar.TryGetPool<TComp>();
    REQUIRE((pSeqPool != nullptr) == (pParPool != nullptr));
    if (pSeqPool != nullptr)
    {
      REQUIRE(pParPool->Size() == pSeqPool->Size());
      for (uint32_t i = 0u; i < pSeqPool->Size(); ++i)
      {
        REQUIRE(pParPool->DenseEntities()[i] == pSeqPool->DenseEntities()[i]);
        REQUIRE(std::memcmp(
                    &pParPool->DenseData()[i],
                    &pSeqPool->DenseData()[i],
                    sizeof(TComp)) == 0);
      }
    }
  };

  CheckPool(STrackedPosition{});
  CheckPool(STagComponent{});
  CheckPool(SAlignedPayload{});
}

void BuildMultiLevelHierarchy(
    ecs::CRegistry& _rRegistry,
    std::vector<ecs::Entity>& _rvctAllEntities,
    std::vector<std::vector<ecs::Entity>>& _rvctByDepth)
{
  constexpr uint32_t kMaxDepthLevels = 6u;
  constexpr uint32_t kNodesPerLevel[kMaxDepthLevels] = { 160u, 320u, 480u, 520u, 520u, 480u };

  _rvctAllEntities.clear();
  _rvctByDepth.assign(kMaxDepthLevels, {});

  STestRng oRng;
  oRng.m_uState = 0xCAFEBABEu;

  for (uint32_t uDepth = 0u; uDepth < kMaxDepthLevels; ++uDepth)
  {
    const uint32_t uLevelCount = kNodesPerLevel[uDepth];
    _rvctByDepth[uDepth].reserve(uLevelCount);

    for (uint32_t i = 0u; i < uLevelCount; ++i)
    {
      const ecs::Entity hEnt = _rRegistry.CreateEntity();
      scene::Transform& rTr = _rRegistry.Emplace<scene::Transform>(hEnt);

      const core::math::Vec3 v3Pos(
          oRng.NextRange(-25.0f, 25.0f),
          oRng.NextRange(-15.0f, 15.0f),
          oRng.NextRange(-25.0f, 25.0f));
      const core::math::Vec3 v3Axis(
          oRng.NextRange(-1.0f, 1.0f),
          oRng.NextRange(-1.0f, 1.0f),
          oRng.NextRange(-1.0f, 1.0f));
      const core::math::Vec3 v3NormAxis =
          (v3Axis.LengthSquared() > 1e-4f) ? v3Axis.Normalize() : core::math::Vec3(0.0f, 1.0f, 0.0f);
      const float fAngle = oRng.NextRange(-3.14159f, 3.14159f);
      const core::math::Quat qRot = core::math::Quat::FromAxisAngle(v3NormAxis, fAngle);
      const core::math::Vec3 v3Scale(
          oRng.NextRange(0.5f, 2.0f),
          oRng.NextRange(0.5f, 2.0f),
          oRng.NextRange(0.5f, 2.0f));

      scene::CTransformHierarchy::SetLocalTRS(rTr, v3Pos, qRot, v3Scale);

      if (uDepth > 0u)
      {
        const auto& rvctParents = _rvctByDepth[uDepth - 1u];
        const ecs::Entity hParent = rvctParents[oRng.NextU32() % static_cast<uint32_t>(rvctParents.size())];
        REQUIRE(scene::CTransformHierarchy::SetParent(_rRegistry, hEnt, hParent, false));
      }

      _rvctByDepth[uDepth].push_back(hEnt);
      _rvctAllEntities.push_back(hEnt);
    }
  }
}

void VerifyTransformsBitIdentical(
    const ecs::CRegistry& _rSeq,
    const ecs::CRegistry& _rPar,
    const std::vector<ecs::Entity>& _rvctEntities)
{
  for (const ecs::Entity hEnt : _rvctEntities)
  {
    const scene::Transform* pSeq = _rSeq.TryGet<scene::Transform>(hEnt);
    const scene::Transform* pPar = _rPar.TryGet<scene::Transform>(hEnt);
    REQUIRE((pSeq != nullptr) == (pPar != nullptr));
    if (pSeq == nullptr)
    {
      continue;
    }

    REQUIRE(pPar->m_uDepth == pSeq->m_uDepth);
    REQUIRE(pPar->m_uDirtyFlags == pSeq->m_uDirtyFlags);
    REQUIRE(pPar->m_hParent == pSeq->m_hParent);
    REQUIRE(Mat4BitEqual(pPar->m_m4LocalMatrix, pSeq->m_m4LocalMatrix));
    REQUIRE(Mat4BitEqual(pPar->m_m4WorldMatrix, pSeq->m_m4WorldMatrix));
  }
}

physics::SConvexHull MakeUnitOctahedronHull()
{
  const core::math::Vec3 av3Verts[6] = {
      core::math::Vec3( 1.0f,  0.0f,  0.0f),
      core::math::Vec3(-1.0f,  0.0f,  0.0f),
      core::math::Vec3( 0.0f,  1.0f,  0.0f),
      core::math::Vec3( 0.0f, -1.0f,  0.0f),
      core::math::Vec3( 0.0f,  0.0f,  1.0f),
      core::math::Vec3( 0.0f,  0.0f, -1.0f)
  };
  return physics::SConvexHull::FromPoints(av3Verts, 6u);
}

} // namespace

// =============================================================================
// 1. Per-Worker CCommandBuffer in CRegistry + Deterministic Flush
// =============================================================================

TEST_CASE("CRegistry per-worker CCommandBuffer deterministic flush matches sequential", "[F5-00b][ecs][jobs]")
{
  const uint32_t auWorkerCounts[] = { 0u, 1u, 2u, 4u };
  constexpr uint32_t kItemCount = 600u;

  for (const uint32_t uWorkers : auWorkerCounts)
  {
    core::jobs::CJobSystem oJobs;
    REQUIRE(oJobs.Init(uWorkers));

    ecs::CRegistry oSeqReg;
    ecs::CRegistry oParReg;
    oSeqReg.ReserveEntities(2048u);
    oParReg.ReserveEntities(2048u);

    std::vector<ecs::Entity> vctSeqBase;
    std::vector<ecs::Entity> vctParBase;
    vctSeqBase.reserve(kItemCount);
    vctParBase.reserve(kItemCount);

    for (uint32_t i = 0u; i < kItemCount; ++i)
    {
      const ecs::Entity hSeq = oSeqReg.CreateEntity();
      const ecs::Entity hPar = oParReg.CreateEntity();
      REQUIRE(hSeq == hPar);
      oSeqReg.Emplace<STrackedPosition>(hSeq, static_cast<float>(i), 0.0f, 0.0f, i);
      oParReg.Emplace<STrackedPosition>(hPar, static_cast<float>(i), 0.0f, 0.0f, i);
      oSeqReg.Emplace<STagComponent>(hSeq, i);
      oParReg.Emplace<STagComponent>(hPar, i);
      vctSeqBase.push_back(hSeq);
      vctParBase.push_back(hPar);
    }

    // Sequential reference using a single CCommandBuffer.
    ecs::CCommandBuffer oSeqCmd;
    oSeqCmd.Reserve(kItemCount * 4u, kItemCount * 128u);
    for (uint32_t i = 0u; i < kItemCount; ++i)
    {
      RecordItemCommands(oSeqCmd, i, vctSeqBase);
    }
    oSeqCmd.Flush(oSeqReg);

    // Parallel execution using per-worker CCommandBuffers in CRegistry.
    const uint32_t uSlots = oJobs.ThreadSlotCount();
    oParReg.ConfigureCommandBuffers(uSlots, kItemCount * 4u, kItemCount * 128u);
    REQUIRE(oParReg.GetCommandBufferCount() == uSlots);

    // Verify 64-byte cache-line alignment and non-overlapping slot stride.
    for (uint32_t uSlot = 0u; uSlot < uSlots; ++uSlot)
    {
      const uintptr_t uAddr = reinterpret_cast<uintptr_t>(&oParReg.GetCommandBuffer(uSlot));
      REQUIRE((uAddr % 64u) == 0u);
      if (uSlot > 0u)
      {
        const uintptr_t uPrevAddr = reinterpret_cast<uintptr_t>(&oParReg.GetCommandBuffer(uSlot - 1u));
        REQUIRE((uAddr - uPrevAddr) >= 64u);
      }
    }

    // Small batch size (4) forces heavy work-stealing across workers.
    oJobs.ParallelFor(
        kItemCount,
        4u,
        [&](uint32_t _uBegin, uint32_t _uEnd, uint32_t _uThreadSlot)
        {
          ecs::CCommandBuffer& rCmd = oParReg.GetCommandBuffer(_uThreadSlot);
          for (uint32_t i = _uBegin; i < _uEnd; ++i)
          {
            RecordItemCommands(rCmd, i, vctParBase);
          }
        });

    REQUIRE(oParReg.PendingCommandCount() > 0u);
    oParReg.FlushCommandBuffers();
    REQUIRE(oParReg.PendingCommandCount() == 0u);

    // Verify GetOrderKey() reset to 0 after flush on all slots.
    for (uint32_t uSlot = 0u; uSlot < uSlots; ++uSlot)
    {
      REQUIRE(oParReg.GetCommandBuffer(uSlot).GetOrderKey() == 0ull);
      REQUIRE(oParReg.GetCommandBuffer(uSlot).IsEmpty());
    }

    VerifyRegistriesBitIdentical(oSeqReg, oParReg);

    // Second frame steady-state reuse: parallel workers stamp reverse order keys
    // (uSecondCount - i), so the deterministic flush order matches descending index order.
    std::vector<ecs::Entity> vctSeqAlive;
    oSeqReg.GetAliveEntities(vctSeqAlive);
    const uint32_t uSecondCount = static_cast<uint32_t>(vctSeqAlive.size());

    for (uint32_t uRev = uSecondCount; uRev > 0u; --uRev)
    {
      const uint32_t i = uRev - 1u;
      oSeqCmd.Emplace<STagComponent>(vctSeqAlive[i], i * 3u + 7u);
    }
    oSeqCmd.Flush(oSeqReg);

    oJobs.ParallelFor(
        uSecondCount,
        5u,
        [&](uint32_t _uBegin, uint32_t _uEnd, uint32_t _uThreadSlot)
        {
          ecs::CCommandBuffer& rCmd = oParReg.GetCommandBuffer(_uThreadSlot);
          for (uint32_t i = _uBegin; i < _uEnd; ++i)
          {
            // Reverse order keys to stress non-monotonic sorting.
            rCmd.SetOrderKey(static_cast<uint64_t>(uSecondCount - i));
            rCmd.Emplace<STagComponent>(vctSeqAlive[i], i * 3u + 7u);
          }
        });
    oParReg.FlushCommandBuffers();

    VerifyRegistriesBitIdentical(oSeqReg, oParReg);

    oJobs.Shutdown();
  }
}

TEST_CASE("CRegistry worker command buffers fast-path, GetResolvedEntity, Clear, and Move", "[F5-00b][ecs]")
{
  ecs::CRegistry oReg;
  const ecs::Entity hTarget = oReg.CreateEntity();
  oReg.Emplace<STagComponent>(hTarget, 0u);

  oReg.ConfigureCommandBuffers(4u, 32u, 4096u);
  REQUIRE(oReg.GetCommandBufferCount() == 4u);

  // Fast-path (all order keys == 0): ascending slot order 0 -> 1 -> 2 -> 3.
  ecs::DeferredEntity ahDef[4];
  for (uint32_t uSlot = 0u; uSlot < 4u; ++uSlot)
  {
    ecs::CCommandBuffer& rCmd = oReg.GetCommandBuffer(uSlot);
    REQUIRE(rCmd.GetOrderKey() == 0ull);
    ahDef[uSlot] = rCmd.CreateEntity();
    rCmd.Emplace<STagComponent>(ahDef[uSlot], 100u + uSlot);
    // Each slot overwrites hTarget's STagComponent; slot 3 must win deterministically.
    rCmd.Emplace<STagComponent>(hTarget, 10u + uSlot);
  }

  REQUIRE(oReg.PendingCommandCount() == 12u);
  oReg.FlushCommandBuffers();
  REQUIRE(oReg.PendingCommandCount() == 0u);

  REQUIRE(oReg.Get<STagComponent>(hTarget).m_uFlags == 13u);
  for (uint32_t uSlot = 0u; uSlot < 4u; ++uSlot)
  {
    const ecs::Entity hResolved = oReg.GetCommandBuffer(uSlot).GetResolvedEntity(ahDef[uSlot]);
    REQUIRE(oReg.IsAlive(hResolved));
    REQUIRE(oReg.Get<STagComponent>(hResolved).m_uFlags == 100u + uSlot);
  }

  // ClearCommandBuffers invokes destructors on queued non-trivial payloads and preserves capacities.
  std::atomic<uint32_t> oDtorCount{0u};
  for (uint32_t uSlot = 0u; uSlot < 4u; ++uSlot)
  {
    ecs::CCommandBuffer& rCmd = oReg.GetCommandBuffer(uSlot);
    rCmd.SetOrderKey(uSlot + 1u);
    rCmd.Emplace<SDtorCounterPayload>(hTarget, &oDtorCount, uSlot);
    rCmd.Emplace<SDtorCounterPayload>(hTarget, &oDtorCount, uSlot + 10u);
  }
  REQUIRE(oReg.PendingCommandCount() == 8u);
  oReg.ClearCommandBuffers();
  REQUIRE(oReg.PendingCommandCount() == 0u);
  REQUIRE(oDtorCount.load(std::memory_order_relaxed) == 8u);
  for (uint32_t uSlot = 0u; uSlot < 4u; ++uSlot)
  {
    REQUIRE(oReg.GetCommandBuffer(uSlot).ArenaCapacityBytes() >= 4096u);
    REQUIRE(oReg.GetCommandBuffer(uSlot).GetOrderKey() == 0ull);
  }

  // Move construction and move assignment preserve configured worker command buffers.
  oReg.GetCommandBuffer(2u).Emplace<STagComponent>(hTarget, 777u);
  ecs::CRegistry oMovedReg(std::move(oReg));
  REQUIRE(oMovedReg.GetCommandBufferCount() == 4u);
  REQUIRE(oMovedReg.PendingCommandCount() == 1u);
  oMovedReg.FlushCommandBuffers();
  REQUIRE(oMovedReg.Get<STagComponent>(hTarget).m_uFlags == 777u);
}

// =============================================================================
// 2. Parallel CTransformHierarchy::UpdateWorldTransforms by Depth Level
// =============================================================================

TEST_CASE("CTransformHierarchy parallel depth-level update is bit-identical to sequential", "[F5-00b][scene][jobs]")
{
  core::jobs::CJobSystem oJobs;
  REQUIRE(oJobs.Init(4u));

  ecs::CRegistry oSeqReg;
  ecs::CRegistry oParReg;
  std::vector<ecs::Entity> vctSeqAll;
  std::vector<ecs::Entity> vctParAll;
  std::vector<std::vector<ecs::Entity>> vctSeqByDepth;
  std::vector<std::vector<ecs::Entity>> vctParByDepth;

  BuildMultiLevelHierarchy(oSeqReg, vctSeqAll, vctSeqByDepth);
  BuildMultiLevelHierarchy(oParReg, vctParAll, vctParByDepth);
  REQUIRE(vctSeqAll == vctParAll);

  scene::CTransformHierarchy oSeqHier;
  scene::CTransformHierarchy oParHier;
  oSeqHier.Reserve(static_cast<uint32_t>(vctSeqAll.size()), 16u);
  oParHier.Reserve(static_cast<uint32_t>(vctParAll.size()), 16u);

  // Pass 1: Full initial update (all nodes dirty across 6 depth levels).
  oSeqHier.UpdateWorldTransforms(oSeqReg);
  oParHier.UpdateWorldTransforms(oParReg, oJobs, 16u);

  REQUIRE(oParHier.LastMaxDepth() == oSeqHier.LastMaxDepth());
  REQUIRE(oParHier.LastMaxDepth() == 5u);
  REQUIRE(oParHier.LastLocalRecomputeCount() == oSeqHier.LastLocalRecomputeCount());
  REQUIRE(oParHier.LastWorldRecomputeCount() == oSeqHier.LastWorldRecomputeCount());
  VerifyTransformsBitIdentical(oSeqReg, oParReg, vctSeqAll);

  // Pass 2: Static frame (nothing dirty) -> zero recomputations.
  oSeqHier.UpdateWorldTransforms(oSeqReg);
  oParHier.UpdateWorldTransforms(oParReg, oJobs, 16u);
  REQUIRE(oParHier.LastLocalRecomputeCount() == 0u);
  REQUIRE(oParHier.LastWorldRecomputeCount() == 0u);
  VerifyTransformsBitIdentical(oSeqReg, oParReg, vctSeqAll);

  // Pass 3: Partial dirty mutations (roots + mid-level nodes; other subtrees stay static).
  for (uint32_t i = 0u; i < vctSeqByDepth[0].size(); i += 3u)
  {
    const core::math::Vec3 v3Delta(1.25f, -0.5f, 0.75f);
    scene::CTransformHierarchy::TranslateLocal(oSeqReg, vctSeqByDepth[0][i], v3Delta);
    scene::CTransformHierarchy::TranslateLocal(oParReg, vctParByDepth[0][i], v3Delta);
  }
  for (uint32_t i = 0u; i < vctSeqByDepth[2].size(); i += 5u)
  {
    const core::math::Quat qDelta =
        core::math::Quat::FromAxisAngle(core::math::Vec3(0.0f, 1.0f, 0.0f), 0.35f);
    scene::CTransformHierarchy::RotateLocal(oSeqReg, vctSeqByDepth[2][i], qDelta);
    scene::CTransformHierarchy::RotateLocal(oParReg, vctParByDepth[2][i], qDelta);
  }

  oSeqHier.UpdateWorldTransforms(oSeqReg);
  oParHier.UpdateWorldTransforms(oParReg, oJobs, 16u);

  REQUIRE(oParHier.LastLocalRecomputeCount() == oSeqHier.LastLocalRecomputeCount());
  REQUIRE(oParHier.LastWorldRecomputeCount() == oSeqHier.LastWorldRecomputeCount());
  REQUIRE(oParHier.LastLocalRecomputeCount() > 0u);
  REQUIRE(oParHier.LastWorldRecomputeCount() < vctSeqAll.size());
  VerifyTransformsBitIdentical(oSeqReg, oParReg, vctSeqAll);

  // Pass 4: Re-parenting (with and without KeepWorldPosition) + direct DestroyEntity orphan repair.
  for (uint32_t i = 0u; i < 20u; ++i)
  {
    const ecs::Entity hChild = vctSeqByDepth[3][i];
    const ecs::Entity hNewParent = vctSeqByDepth[1][(i * 7u) % vctSeqByDepth[1].size()];
    const bool bKeepWorld = (i % 2u) == 0u;
    REQUIRE(scene::CTransformHierarchy::SetParent(oSeqReg, hChild, hNewParent, bKeepWorld));
    REQUIRE(scene::CTransformHierarchy::SetParent(oParReg, hChild, hNewParent, bKeepWorld));
  }
  for (uint32_t i = 0u; i < 10u; ++i)
  {
    const ecs::Entity hVictim = vctSeqByDepth[1][i * 4u];
    REQUIRE(oSeqReg.DestroyEntity(hVictim));
    REQUIRE(oParReg.DestroyEntity(hVictim));
  }

  oSeqHier.UpdateWorldTransforms(oSeqReg);
  oParHier.UpdateWorldTransforms(oParReg, oJobs, 16u);

  REQUIRE(oParHier.LastMaxDepth() == oSeqHier.LastMaxDepth());
  REQUIRE(oParHier.LastLocalRecomputeCount() == oSeqHier.LastLocalRecomputeCount());
  REQUIRE(oParHier.LastWorldRecomputeCount() == oSeqHier.LastWorldRecomputeCount());
  VerifyTransformsBitIdentical(oSeqReg, oParReg, vctSeqAll);

  // Uninitialized job system fallback must also work identically.
  core::jobs::CJobSystem oUninitializedJobs;
  scene::CTransformHierarchy::TranslateLocal(oSeqReg, vctSeqByDepth[0][0], core::math::Vec3(0.0f, 3.0f, 0.0f));
  scene::CTransformHierarchy::TranslateLocal(oParReg, vctParByDepth[0][0], core::math::Vec3(0.0f, 3.0f, 0.0f));
  oSeqHier.UpdateWorldTransforms(oSeqReg);
  oParHier.UpdateWorldTransforms(oParReg, oUninitializedJobs, 16u);
  VerifyTransformsBitIdentical(oSeqReg, oParReg, vctSeqAll);

  oJobs.Shutdown();
}

// =============================================================================
// 3. Parallel CDynamicBVH::QueryRayBatch & CPhysicsWorld::RaycastBatch
// =============================================================================

TEST_CASE("CDynamicBVH parallel QueryRayBatch is bit-identical to sequential", "[F5-00b][physics][jobs]")
{
  physics::BVHConfig oCfg;
  oCfg.m_fFatMargin = 0.05f;
  oCfg.m_uInitialProxyCapacity = 512u;
  physics::CDynamicBVH oBvh(oCfg);

  STestRng oRng;
  oRng.m_uState = 0x9E3779B9u;

  constexpr uint32_t kProxyCount = 400u;
  for (uint32_t i = 0u; i < kProxyCount; ++i)
  {
    const core::math::Vec3 v3Center(
        oRng.NextRange(-40.0f, 40.0f),
        oRng.NextRange(-20.0f, 20.0f),
        oRng.NextRange(-40.0f, 40.0f));
    const core::math::Vec3 v3Half(
        oRng.NextRange(0.4f, 2.5f),
        oRng.NextRange(0.4f, 2.5f),
        oRng.NextRange(0.4f, 2.5f));
    const core::math::AABB oBounds(v3Center - v3Half, v3Center + v3Half);

    physics::CollisionFilter oFilter = physics::CollisionFilter::Default();
    oFilter.m_uCategoryBits = static_cast<physics::CollisionMask>(1u << (i % 4u));
    oFilter.m_uMaskBits = physics::kCollisionMaskAll;

    const physics::ProxyId iProxy = oBvh.CreateProxy(oBounds, oFilter, 0x10000ull + i);
    REQUIRE(iProxy != physics::kNullProxy);
  }
  REQUIRE(oBvh.Validate());

  constexpr uint32_t kRayCount = 1500u;
  std::vector<physics::BVHRayInput> vctRays(kRayCount);
  for (uint32_t i = 0u; i < kRayCount; ++i)
  {
    physics::BVHRayInput oRay;
    oRay.m_v3Origin = core::math::Vec3(
        oRng.NextRange(-50.0f, 50.0f),
        oRng.NextRange(-25.0f, 25.0f),
        oRng.NextRange(-50.0f, 50.0f));

    core::math::Vec3 v3Dir(
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f));
    if (v3Dir.LengthSquared() < 1e-4f)
    {
      v3Dir = core::math::Vec3(0.0f, 0.0f, -1.0f);
    }
    oRay.m_v3Direction = v3Dir.Normalize();
    oRay.m_fMaxDistance = oRng.NextRange(5.0f, 120.0f);

    if ((i % 7u) == 0u)
    {
      oRay.m_uLayerMask = static_cast<physics::CollisionMask>(1u << (i % 4u));
    }
    else if ((i % 29u) == 0u)
    {
      // Edge case: negative max distance (must miss).
      oRay.m_fMaxDistance = -1.0f;
    }
    else if ((i % 31u) == 0u)
    {
      // Edge case: NaN origin (must miss cleanly without UB).
      oRay.m_v3Origin.m_fX = std::numeric_limits<float>::quiet_NaN();
    }
    else
    {
      oRay.m_uLayerMask = physics::kCollisionMaskAll;
    }

    vctRays[i] = oRay;
  }

  std::vector<physics::SBVHRayHit> vctSeqHits(kRayCount);
  std::vector<physics::SBVHRayHit> vctParHits(kRayCount);

  const uint32_t uSeqHitCount = oBvh.QueryRayBatch(vctRays.data(), vctSeqHits.data(), kRayCount);
  REQUIRE(uSeqHitCount > 0u);
  REQUIRE(uSeqHitCount < kRayCount);

  core::jobs::CJobSystem oJobs;
  REQUIRE(oJobs.Init(4u));

  const uint32_t uParHitCount = oBvh.QueryRayBatch(
      vctRays.data(),
      vctParHits.data(),
      kRayCount,
      oJobs,
      16u);

  REQUIRE(uParHitCount == uSeqHitCount);
  for (uint32_t i = 0u; i < kRayCount; ++i)
  {
    REQUIRE(BVHRayHitBitEqual(vctParHits[i], vctSeqHits[i]));
  }

#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
  std::vector<physics::SBVHRayHit> vctSpanHits(kRayCount);
  const uint32_t uSpanHitCount = oBvh.QueryRayBatch(
      std::span<const physics::BVHRayInput>(vctRays),
      std::span<physics::SBVHRayHit>(vctSpanHits),
      oJobs,
      16u);
  REQUIRE(uSpanHitCount == uSeqHitCount);
  for (uint32_t i = 0u; i < kRayCount; ++i)
  {
    REQUIRE(BVHRayHitBitEqual(vctSpanHits[i], vctSeqHits[i]));
  }
#endif

  oJobs.Shutdown();
}

TEST_CASE("CPhysicsWorld parallel RaycastBatch is bit-identical to sequential", "[F5-00b][physics][jobs]")
{
  physics::SPhysicsWorldConfig oConfig;
  oConfig.m_uInitialBodyCapacity = 300u;
  physics::CPhysicsWorld oWorld(oConfig);

  const uint16_t uHullIdx = oWorld.RegisterConvexHull(MakeUnitOctahedronHull());
  REQUIRE(uHullIdx != physics::kInvalidConvexHullIndex);

  STestRng oRng;
  oRng.m_uState = 0xDEADBEEFu;

  physics::PhysicsBodyHandle hIgnoredBody = physics::PhysicsBodyHandle::Invalid();
  constexpr uint32_t kBodyCount = 240u;

  for (uint32_t i = 0u; i < kBodyCount; ++i)
  {
    physics::SPhysicsBodyDesc oDesc;
    oDesc.m_eType = physics::EBodyType::Static;
    oDesc.m_v3Position = core::math::Vec3(
        oRng.NextRange(-35.0f, 35.0f),
        oRng.NextRange(-15.0f, 15.0f),
        oRng.NextRange(-35.0f, 35.0f));

    core::math::Vec3 v3Axis(
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f));
    if (v3Axis.LengthSquared() < 1e-4f)
    {
      v3Axis = core::math::Vec3(0.0f, 1.0f, 0.0f);
    }
    oDesc.m_qRotation = core::math::Quat::FromAxisAngle(
        v3Axis.Normalize(),
        oRng.NextRange(-3.14159f, 3.14159f));

    const uint32_t uShapeKind = i % 4u;
    if (uShapeKind == 0u)
    {
      oDesc.m_oShape = physics::SBodyShape::MakeSphere(oRng.NextRange(0.5f, 2.0f));
    }
    else if (uShapeKind == 1u)
    {
      oDesc.m_oShape = physics::SBodyShape::MakeBox(core::math::Vec3(
          oRng.NextRange(0.5f, 2.0f),
          oRng.NextRange(0.5f, 2.0f),
          oRng.NextRange(0.5f, 2.0f)));
    }
    else if (uShapeKind == 2u)
    {
      oDesc.m_oShape = physics::SBodyShape::MakeCapsule(
          oRng.NextRange(0.4f, 1.2f),
          oRng.NextRange(0.5f, 1.8f));
    }
    else
    {
      oDesc.m_oShape = physics::SBodyShape::MakeConvexHull(uHullIdx);
    }

    oDesc.m_oFilter.m_uCategoryBits = static_cast<physics::CollisionMask>(1u << (i % 4u));
    oDesc.m_oFilter.m_uMaskBits = physics::kCollisionMaskAll;
    if ((i % 11u) == 0u)
    {
      oDesc.m_uFlags |= physics::ToBodyFlags(physics::EBodyFlags::IsTrigger);
    }

    const physics::PhysicsBodyHandle hBody = oWorld.CreateBody(oDesc);
    REQUIRE(hBody.IsValid());
    if (i == 10u)
    {
      hIgnoredBody = hBody;
    }
  }

  constexpr uint32_t kRayCount = 1200u;
  std::vector<physics::SRay> vctRays(kRayCount);
  for (uint32_t i = 0u; i < kRayCount; ++i)
  {
    const core::math::Vec3 v3Origin(
        oRng.NextRange(-45.0f, 45.0f),
        oRng.NextRange(-20.0f, 20.0f),
        oRng.NextRange(-45.0f, 45.0f));
    core::math::Vec3 v3Dir(
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f));
    if (v3Dir.LengthSquared() < 1e-4f)
    {
      v3Dir = core::math::Vec3(0.0f, 0.0f, -1.0f);
    }
    vctRays[i] = physics::SRay(v3Origin, v3Dir.Normalize(), oRng.NextRange(10.0f, 100.0f));
  }

  physics::SQueryFilter oFilter;
  oFilter.m_uLayerMask = static_cast<physics::CollisionMask>((1u << 0u) | (1u << 1u) | (1u << 2u));
  oFilter.m_hIgnoreBody = hIgnoredBody;
  oFilter.m_bHitTriggers = false;

  std::vector<physics::SRaycastHit> vctSeqHits(kRayCount);
  std::vector<uint8_t> vctSeqFlags(kRayCount, 0xFFu);
  std::vector<physics::SRaycastHit> vctParHits(kRayCount);
  std::vector<uint8_t> vctParFlags(kRayCount, 0xFFu);

  const uint32_t uSeqHits = oWorld.RaycastBatch(
      vctRays.data(),
      vctSeqHits.data(),
      kRayCount,
      oFilter,
      vctSeqFlags.data());
  REQUIRE(uSeqHits > 0u);
  REQUIRE(uSeqHits < kRayCount);

  core::jobs::CJobSystem oJobs;
  REQUIRE(oJobs.Init(4u));

  const uint32_t uParHits = oWorld.RaycastBatch(
      vctRays.data(),
      vctParHits.data(),
      kRayCount,
      oJobs,
      oFilter,
      vctParFlags.data(),
      16u);

  REQUIRE(uParHits == uSeqHits);
  for (uint32_t i = 0u; i < kRayCount; ++i)
  {
    REQUIRE(vctParFlags[i] == vctSeqFlags[i]);
    REQUIRE(RaycastHitBitEqual(vctParHits[i], vctSeqHits[i]));
    if (vctParFlags[i] != 0u)
    {
      REQUIRE(vctParHits[i].m_hBody != hIgnoredBody);
      REQUIRE((vctParHits[i].m_uFlags & physics::kQueryHitFlagTrigger) == 0u);
    }
    else
    {
      REQUIRE(!vctParHits[i].m_hBody.IsValid());
    }
  }

#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
  std::vector<physics::SRaycastHit> vctSpanHits(kRayCount);
  std::vector<uint8_t> vctSpanFlags(kRayCount, 0xFFu);
  const uint32_t uSpanHits = oWorld.RaycastBatch(
      std::span<const physics::SRay>(vctRays),
      std::span<physics::SRaycastHit>(vctSpanHits),
      oJobs,
      oFilter,
      std::span<uint8_t>(vctSpanFlags),
      16u);
  REQUIRE(uSpanHits == uSeqHits);
  for (uint32_t i = 0u; i < kRayCount; ++i)
  {
    REQUIRE(vctSpanFlags[i] == vctSeqFlags[i]);
    REQUIRE(RaycastHitBitEqual(vctSpanHits[i], vctSeqHits[i]));
  }
#endif

  oJobs.Shutdown();
}
