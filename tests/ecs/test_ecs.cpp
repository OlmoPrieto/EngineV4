#include <catch2/catch_test_macros.hpp>

#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/Ecs.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{

struct SPositionComponent
{
  core::math::Vec3 m_v3Position{ 0.0f, 0.0f, 0.0f };
};

struct SVelocityComponent
{
  core::math::Vec3 m_v3Velocity{ 0.0f, 0.0f, 0.0f };
};

struct SHealthComponent
{
  int32_t m_iCurrent = 100;
  int32_t m_iMax = 100;
  bool m_bInvulnerable = false;
};

struct STagByteComponent
{
  uint8_t m_uMarker = 1u;
};

struct SUnregisteredComponent
{
  uint32_t m_uDummy = 0u;
};

struct SReflectTransformComponent
{
  core::math::Quat m_qRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3Translation{ 0.0f, 0.0f, 0.0f };
  float m_fUniformScale = 1.0f;
  uint32_t m_uLayerMask = 0x1u;
  ecs::Entity m_hParent = ecs::Entity::Invalid();
  uint32_t m_auReserved[2]{ 0u, 0u };
};

struct alignas(16) SAlignedWorldMatrix
{
  core::math::Mat4 m_m4World = core::math::Mat4::Identity();
  uint32_t m_uArenaWas16ByteAligned = 0u;
  uint32_t m_auPadding[3]{ 0u, 0u, 0u };

  SAlignedWorldMatrix() noexcept
    : m_m4World(core::math::Mat4::Identity())
    , m_uArenaWas16ByteAligned(((reinterpret_cast<uintptr_t>(this) % 16u) == 0u) ? 1u : 0u)
  {
  }

  explicit SAlignedWorldMatrix(const core::math::Mat4& _m4World) noexcept
    : m_m4World(_m4World)
    , m_uArenaWas16ByteAligned(((reinterpret_cast<uintptr_t>(this) % 16u) == 0u) ? 1u : 0u)
  {
  }

  SAlignedWorldMatrix(const SAlignedWorldMatrix&) noexcept = default;
  SAlignedWorldMatrix& operator=(const SAlignedWorldMatrix&) noexcept = default;

  SAlignedWorldMatrix(SAlignedWorldMatrix&& _oOther) noexcept
    : m_m4World(_oOther.m_m4World)
    , m_uArenaWas16ByteAligned(_oOther.m_uArenaWas16ByteAligned)
  {
  }

  SAlignedWorldMatrix& operator=(SAlignedWorldMatrix&& _oOther) noexcept
  {
    if (this != &_oOther)
    {
      m_m4World = _oOther.m_m4World;
      m_uArenaWas16ByteAligned = _oOther.m_uArenaWas16ByteAligned;
    }
    return *this;
  }
};

struct alignas(64) SCacheLineAlignedPayload
{
  core::math::Vec4 m_av4Lanes[3]{};
  uint32_t m_uArenaWas64ByteAligned = 0u;
  uint32_t m_auPadding[3]{ 0u, 0u, 0u };

  explicit SCacheLineAlignedPayload(float _fSeed) noexcept
    : m_av4Lanes{
        core::math::Vec4(_fSeed, 1.0f, 2.0f, 3.0f),
        core::math::Vec4(4.0f, _fSeed, 6.0f, 7.0f),
        core::math::Vec4(8.0f, 9.0f, _fSeed, 11.0f)}
    , m_uArenaWas64ByteAligned(((reinterpret_cast<uintptr_t>(this) % 64u) == 0u) ? 1u : 0u)
  {
  }

  SCacheLineAlignedPayload(SCacheLineAlignedPayload&& _oOther) noexcept = default;
  SCacheLineAlignedPayload& operator=(SCacheLineAlignedPayload&& _oOther) noexcept = default;
};

struct SLifecycleStats
{
  int32_t m_iLiveInstances = 0;
  uint32_t m_uConstructCount = 0u;
  uint32_t m_uMoveConstructCount = 0u;
  uint32_t m_uMoveAssignCount = 0u;
  uint32_t m_uDestructCount = 0u;
};

class CLifecycleTrackedComponent
{
public:
  CLifecycleTrackedComponent(uint32_t _uPayloadId, SLifecycleStats* _pStats) noexcept
    : m_uPayloadId(_uPayloadId)
    , m_pStats(_pStats)
    , m_bOwnsToken(true)
  {
    if (m_pStats != nullptr)
    {
      ++m_pStats->m_iLiveInstances;
      ++m_pStats->m_uConstructCount;
    }
  }

  ~CLifecycleTrackedComponent() noexcept
  {
    if (m_pStats != nullptr)
    {
      --m_pStats->m_iLiveInstances;
      ++m_pStats->m_uDestructCount;
      m_pStats = nullptr;
    }
    m_bOwnsToken = false;
  }

  CLifecycleTrackedComponent(const CLifecycleTrackedComponent&) = delete;
  CLifecycleTrackedComponent& operator=(const CLifecycleTrackedComponent&) = delete;

  CLifecycleTrackedComponent(CLifecycleTrackedComponent&& _oOther) noexcept
    : m_uPayloadId(_oOther.m_uPayloadId)
    , m_pStats(_oOther.m_pStats)
    , m_bOwnsToken(_oOther.m_bOwnsToken)
  {
    if (m_pStats != nullptr)
    {
      ++m_pStats->m_iLiveInstances;
      ++m_pStats->m_uMoveConstructCount;
    }
    _oOther.m_uPayloadId = 0u;
    _oOther.m_bOwnsToken = false;
  }

  CLifecycleTrackedComponent& operator=(CLifecycleTrackedComponent&& _oOther) noexcept
  {
    if (this != &_oOther)
    {
      if (m_pStats != nullptr)
      {
        ++m_pStats->m_uMoveAssignCount;
      }
      else if (_oOther.m_pStats != nullptr)
      {
        ++_oOther.m_pStats->m_uMoveAssignCount;
      }
      m_uPayloadId = _oOther.m_uPayloadId;
      m_bOwnsToken = _oOther.m_bOwnsToken;
      _oOther.m_uPayloadId = 0u;
      _oOther.m_bOwnsToken = false;
    }
    return *this;
  }

  [[nodiscard]] uint32_t GetPayloadId() const noexcept
  {
    return m_uPayloadId;
  }

  [[nodiscard]] bool OwnsToken() const noexcept
  {
    return m_bOwnsToken;
  }

private:
  uint32_t m_uPayloadId = 0u;
  SLifecycleStats* m_pStats = nullptr;
  bool m_bOwnsToken = false;
};

} // namespace

TEST_CASE("Entity and DeferredEntity layout, generational lifecycle, recycling, and wrap-around", "[ecs][entity][registry]")
{
  STATIC_REQUIRE(sizeof(ecs::Entity) == 4u);
  STATIC_REQUIRE(alignof(ecs::Entity) == 4u);
  STATIC_REQUIRE(std::is_trivially_copyable_v<ecs::Entity>);
  STATIC_REQUIRE(std::is_standard_layout_v<ecs::Entity>);

  STATIC_REQUIRE(sizeof(ecs::DeferredEntity) == 4u);
  STATIC_REQUIRE(alignof(ecs::DeferredEntity) == 4u);
  STATIC_REQUIRE(std::is_trivially_copyable_v<ecs::DeferredEntity>);
  STATIC_REQUIRE(std::is_standard_layout_v<ecs::DeferredEntity>);

  STATIC_REQUIRE(!std::is_copy_constructible_v<ecs::CRegistry>);
  STATIC_REQUIRE(std::is_nothrow_move_constructible_v<ecs::CRegistry>);
  STATIC_REQUIRE(!std::is_copy_constructible_v<ecs::CCommandBuffer>);
  STATIC_REQUIRE(std::is_nothrow_move_constructible_v<ecs::CCommandBuffer>);

  // DeferredEntity constexpr and hashing semantics.
  constexpr ecs::DeferredEntity hInvalidDef = ecs::DeferredEntity::Invalid();
  constexpr ecs::DeferredEntity hValidDef(7u);
  STATIC_REQUIRE(!hInvalidDef.IsValid());
  STATIC_REQUIRE(!static_cast<bool>(hInvalidDef));
  STATIC_REQUIRE(hValidDef.IsValid());
  STATIC_REQUIRE(static_cast<bool>(hValidDef));
  STATIC_REQUIRE(hValidDef.TempIndex() == 7u);
  STATIC_REQUIRE(hValidDef != hInvalidDef);

  std::unordered_map<ecs::DeferredEntity, uint32_t> dctDeferredLookup;
  dctDeferredLookup[ecs::DeferredEntity(0u)] = 100u;
  dctDeferredLookup[ecs::DeferredEntity(1u)] = 200u;
  CHECK(dctDeferredLookup.at(ecs::DeferredEntity(0u)) == 100u);
  CHECK(dctDeferredLookup.at(ecs::DeferredEntity(1u)) == 200u);

  ecs::CRegistry oRegistry;
  oRegistry.ReserveEntities(64u);
  CHECK(oRegistry.EntitySlotCapacity() >= 64u);
  CHECK(oRegistry.AliveCount() == 0u);
  CHECK_FALSE(oRegistry.IsAlive(ecs::Entity::Invalid()));
  CHECK_FALSE(oRegistry.DestroyEntity(ecs::Entity::Invalid()));

  const ecs::Entity hFirst = oRegistry.CreateEntity();
  const ecs::Entity hSecond = oRegistry.CreateEntity();
  REQUIRE(oRegistry.IsAlive(hFirst));
  REQUIRE(oRegistry.IsAlive(hSecond));
  CHECK(oRegistry.AliveCount() == 2u);
  CHECK(hFirst.Index() == 0u);
  CHECK(hFirst.Generation() == 1u);
  CHECK(hSecond.Index() == 1u);
  CHECK(hSecond.Generation() == 1u);

  oRegistry.Emplace<SHealthComponent>(hFirst, SHealthComponent{ 80, 100, false });
  oRegistry.Emplace<SPositionComponent>(hFirst, SPositionComponent{ core::math::Vec3(1.0f, 2.0f, 3.0f) });
  REQUIRE(oRegistry.HasAll<SHealthComponent, SPositionComponent>(hFirst));

  // Destroy hFirst: components must be removed and hFirst must become stale immediately.
  REQUIRE(oRegistry.DestroyEntity(hFirst));
  CHECK_FALSE(oRegistry.DestroyEntity(hFirst));
  CHECK(oRegistry.AliveCount() == 1u);
  CHECK_FALSE(oRegistry.IsAlive(hFirst));
  CHECK_FALSE(oRegistry.Has<SHealthComponent>(hFirst));
  CHECK_FALSE(oRegistry.Has<SPositionComponent>(hFirst));
  CHECK(oRegistry.TryGet<SHealthComponent>(hFirst) == nullptr);
  CHECK_FALSE(oRegistry.Remove<SHealthComponent>(hFirst));

  // Forged handle guessing the next generation before recreation must also be rejected.
  const ecs::Entity hForgedFuture = ecs::Entity::FromParts(0u, 2u);
  CHECK_FALSE(oRegistry.IsAlive(hForgedFuture));

  // Recycle slot 0 for a new entity and attach new components; stale hFirst must still fail all queries.
  const ecs::Entity hRecycled = oRegistry.CreateEntity();
  REQUIRE(oRegistry.IsAlive(hRecycled));
  CHECK(hRecycled.Index() == hFirst.Index());
  CHECK(hRecycled.Generation() == 2u);
  CHECK_FALSE(oRegistry.Has<SHealthComponent>(hRecycled));

  oRegistry.Emplace<SHealthComponent>(hRecycled, SHealthComponent{ 250, 250, true });
  CHECK_FALSE(oRegistry.IsAlive(hFirst));
  CHECK_FALSE(oRegistry.Has<SHealthComponent>(hFirst));
  CHECK(oRegistry.TryGet<SHealthComponent>(hFirst) == nullptr);
  CHECK_FALSE(oRegistry.Remove<SHealthComponent>(hFirst));
  CHECK_FALSE(oRegistry.DestroyEntity(hFirst));

  REQUIRE(oRegistry.TryGet<SHealthComponent>(hRecycled) != nullptr);
  CHECK(oRegistry.TryGet<SHealthComponent>(hRecycled)->m_iCurrent == 250);

  // Cycle a single entity slot 5,000 times to verify 12-bit wrap-around (4095 -> 1, skipping 0).
  REQUIRE(oRegistry.DestroyEntity(hRecycled));
  bool bObservedMaxGen = false;
  bool bObservedWrapToGen1 = false;
  uint32_t uPreviousGen = hRecycled.Generation();

  for (uint32_t uCycle = 0u; uCycle < 5000u; ++uCycle)
  {
    const ecs::Entity hCycled = oRegistry.CreateEntity();
    REQUIRE(hCycled.IsValid());
    REQUIRE(oRegistry.IsAlive(hCycled));
    CHECK(hCycled.Index() == 0u);
    CHECK(hCycled.Generation() != 0u);

    if (uPreviousGen == core::containers::kMaxHandleGeneration)
    {
      CHECK(hCycled.Generation() == core::containers::kMinValidHandleGeneration);
      bObservedWrapToGen1 = true;
    }
    if (hCycled.Generation() == core::containers::kMaxHandleGeneration)
    {
      bObservedMaxGen = true;
    }
    uPreviousGen = hCycled.Generation();

    REQUIRE(oRegistry.DestroyEntity(hCycled));
  }

  CHECK(bObservedMaxGen);
  CHECK(bObservedWrapToGen1);

  // Clear() invalidates remaining live entities while preserving reserved capacities.
  const uint32_t uSlotCapBeforeClear = oRegistry.EntitySlotCapacity();
  REQUIRE(oRegistry.IsAlive(hSecond));
  oRegistry.Clear();
  CHECK(oRegistry.AliveCount() == 0u);
  CHECK(oRegistry.EntitySlotCapacity() == uSlotCapBeforeClear);
  CHECK_FALSE(oRegistry.IsAlive(hSecond));

  // Move semantics on CRegistry preserve live entities and components.
  const ecs::Entity hPostClear = oRegistry.CreateEntity();
  oRegistry.Emplace<SHealthComponent>(hPostClear, SHealthComponent{ 42, 100, false });

  ecs::CRegistry oMovedRegistry(std::move(oRegistry));
  CHECK(oMovedRegistry.AliveCount() == 1u);
  REQUIRE(oMovedRegistry.IsAlive(hPostClear));
  REQUIRE(oMovedRegistry.TryGet<SHealthComponent>(hPostClear) != nullptr);
  CHECK(oMovedRegistry.TryGet<SHealthComponent>(hPostClear)->m_iCurrent == 42);
}

TEST_CASE("CSparseSet and CRegistry O(1) Emplace, in-place replace, swap-and-pop Remove, and Clear", "[ecs][sparseset][registry]")
{
  ecs::CSparseSet<SHealthComponent> oSet;
  oSet.Reserve(128u, 64u);

  CHECK(oSet.IsEmpty());
  CHECK(oSet.Size() == 0u);
  CHECK(oSet.Capacity() >= 64u);
  CHECK(oSet.SparseCapacity() >= 128u);
  CHECK(oSet.begin() == oSet.end());
  CHECK(oSet.cbegin() == oSet.cend());

  const ecs::Entity hE0 = ecs::Entity::FromParts(3u, 1u);
  const ecs::Entity hE1 = ecs::Entity::FromParts(15u, 1u);
  const ecs::Entity hE2 = ecs::Entity::FromParts(42u, 2u);
  const ecs::Entity hE3 = ecs::Entity::FromParts(99u, 5u);

  oSet.Emplace(hE0, SHealthComponent{ 10, 100, false });
  oSet.Emplace(hE1, SHealthComponent{ 20, 100, false });
  oSet.Emplace(hE2, SHealthComponent{ 30, 100, true });
  oSet.Emplace(hE3, SHealthComponent{ 40, 100, false });

  REQUIRE(oSet.Size() == 4u);
  CHECK(oSet.GetDenseIndex(hE0) == 0u);
  CHECK(oSet.GetDenseIndex(hE1) == 1u);
  CHECK(oSet.GetDenseIndex(hE2) == 2u);
  CHECK(oSet.GetDenseIndex(hE3) == 3u);

  // Stale generation on an occupied slot must fail Contains, GetDenseIndex, TryGet, and Remove.
  const ecs::Entity hStaleE2 = ecs::Entity::FromParts(42u, 1u);
  CHECK_FALSE(oSet.Contains(hStaleE2));
  CHECK(oSet.GetDenseIndex(hStaleE2) == ecs::kInvalidDenseIndex);
  CHECK(oSet.TryGet(hStaleE2) == nullptr);
  CHECK_FALSE(oSet.Remove(hStaleE2));

  // In-place replacement must keep the same dense index and overwrite payload without growing Size().
  SHealthComponent& rReplaced = oSet.Emplace(hE1, SHealthComponent{ 77, 150, true });
  CHECK(oSet.Size() == 4u);
  CHECK(oSet.GetDenseIndex(hE1) == 1u);
  CHECK(rReplaced.m_iCurrent == 77);
  CHECK(oSet.Get(hE1).m_iMax == 150);

  // Swap-and-pop removal of hE1 (dense index 1) moves hE3 (dense index 3) into dense index 1.
  REQUIRE(oSet.Remove(hE1));
  CHECK_FALSE(oSet.Remove(hE1));
  CHECK_FALSE(oSet.Contains(hE1));
  CHECK(oSet.Size() == 3u);
  CHECK(oSet.GetDenseIndex(hE3) == 1u);
  CHECK(oSet.Get(hE3).m_iCurrent == 40);

  // Verify dense array contiguity and 1-to-1 correspondence between DenseEntities() and DenseData().
  for (uint32_t uDenseIdx = 0u; uDenseIdx < oSet.Size(); ++uDenseIdx)
  {
    const ecs::Entity hOwner = oSet.DenseEntities()[uDenseIdx];
    CHECK(oSet.Contains(hOwner));
    CHECK(oSet.TryGet(hOwner) == (oSet.DenseData() + uDenseIdx));
  }

  // Clear retains dense and sparse capacities.
  const uint32_t uDenseCap = oSet.Capacity();
  const uint32_t uSparseCap = oSet.SparseCapacity();
  oSet.Clear();
  CHECK(oSet.IsEmpty());
  CHECK(oSet.Size() == 0u);
  CHECK(oSet.Capacity() == uDenseCap);
  CHECK(oSet.SparseCapacity() == uSparseCap);
  CHECK_FALSE(oSet.Contains(hE0));
  CHECK_FALSE(oSet.Contains(hE2));
  CHECK_FALSE(oSet.Contains(hE3));
}

TEST_CASE("Multi-component CView traversal, const views, empty pools, and smallest lead-set selection", "[ecs][view]")
{
  ecs::CRegistry oRegistry;

  // Querying views before any component pools are registered must yield a safe empty view.
  auto oEmptyUnregisteredView = oRegistry.View<SPositionComponent, SUnregisteredComponent>();
  CHECK(oEmptyUnregisteredView.SizeHint() == 0u);
  CHECK(oEmptyUnregisteredView.IsEmptyHint());
  CHECK(oEmptyUnregisteredView.begin() == oEmptyUnregisteredView.end());

  uint32_t uEmptyCallbackCount = 0u;
  oEmptyUnregisteredView.Each([&](ecs::Entity, SPositionComponent&, SUnregisteredComponent&)
  {
    ++uEmptyCallbackCount;
  });
  CHECK(uEmptyCallbackCount == 0u);

  // Populate 5,000 entities in SPositionComponent pool, 250 in SVelocityComponent, and only 3 in SHealthComponent.
  constexpr uint32_t kLargePoolCount = 5000u;
  oRegistry.ReserveEntities(kLargePoolCount);
  oRegistry.ReserveComponent<SPositionComponent>(kLargePoolCount, kLargePoolCount);
  oRegistry.ReserveComponent<SVelocityComponent>(kLargePoolCount, 256u);
  oRegistry.ReserveComponent<SHealthComponent>(kLargePoolCount, 8u);

  std::vector<ecs::Entity> vctEntities;
  vctEntities.reserve(kLargePoolCount);

  for (uint32_t uIdx = 0u; uIdx < kLargePoolCount; ++uIdx)
  {
    const ecs::Entity hEnt = oRegistry.CreateEntity();
    vctEntities.push_back(hEnt);

    oRegistry.Emplace<SPositionComponent>(
      hEnt,
      SPositionComponent{ core::math::Vec3(static_cast<float>(uIdx), 0.0f, 0.0f) });

    if ((uIdx % 20u) == 0u)
    {
      oRegistry.Emplace<SVelocityComponent>(
        hEnt,
        SVelocityComponent{ core::math::Vec3(1.0f, 2.0f, 3.0f) });
    }
  }

  // Attach SHealthComponent to 3 entities: only 2 of them (indices 40 and 2000) also have SVelocityComponent!
  oRegistry.Emplace<SHealthComponent>(vctEntities[40u], SHealthComponent{ 90, 100, false });
  oRegistry.Emplace<SHealthComponent>(vctEntities[777u], SHealthComponent{ 50, 100, false });
  oRegistry.Emplace<SHealthComponent>(vctEntities[2000u], SHealthComponent{ 95, 100, true });

  // Verify lead sparse set optimization regardless of template argument order (5000 vs 3 -> lead count 3).
  auto oViewAB = oRegistry.View<SPositionComponent, SHealthComponent>();
  auto oViewBA = oRegistry.View<SHealthComponent, SPositionComponent>();
  CHECK(oViewAB.SizeHint() == 3u);
  CHECK(oViewBA.SizeHint() == 3u);
  CHECK_FALSE(oViewAB.IsEmptyHint());

  // 3-component lowercase compatibility view<A, B, C>() via C++20 structured bindings.
  uint32_t uTripleMatchCount = 0u;
  for (auto [hEntity, rPos, rVel, rHealth] :
       oRegistry.view<SPositionComponent, const SVelocityComponent, SHealthComponent>())
  {
    STATIC_REQUIRE(std::is_const_v<std::remove_reference_t<decltype(rVel)>>);
    STATIC_REQUIRE(!std::is_const_v<std::remove_reference_t<decltype(rPos)>>);

    rPos.m_v3Position += rVel.m_v3Velocity;
    rHealth.m_iCurrent += 5;
    CHECK((hEntity == vctEntities[40u] || hEntity == vctEntities[2000u]));
    ++uTripleMatchCount;
  }
  CHECK(uTripleMatchCount == 2u);

  // Verify mutations took effect on the exact matching entities in dense storage.
  CHECK(core::math::NearlyEqual(
    oRegistry.Get<SPositionComponent>(vctEntities[40u]).m_v3Position,
    core::math::Vec3(41.0f, 2.0f, 3.0f)));
  CHECK(oRegistry.Get<SHealthComponent>(vctEntities[40u]).m_iCurrent == 95);
  CHECK(oRegistry.Get<SHealthComponent>(vctEntities[777u]).m_iCurrent == 50);
  CHECK(oRegistry.Get<SHealthComponent>(vctEntities[2000u]).m_iCurrent == 100);

  // Const registry view() and Each() traversal.
  const ecs::CRegistry& rConstRegistry = oRegistry;
  uint32_t uConstEachCount = 0u;
  int32_t iHealthSum = 0;

  rConstRegistry.view<SPositionComponent, SHealthComponent>().Each(
    [&](ecs::Entity _hEntity, const SPositionComponent& _rPos, const SHealthComponent& _rHealth)
    {
      CHECK(rConstRegistry.IsAlive(_hEntity));
      CHECK(_rPos.m_v3Position.m_fX >= 0.0f);
      iHealthSum += _rHealth.m_iCurrent;
      ++uConstEachCount;
    });

  CHECK(uConstEachCount == 3u);
  CHECK(iHealthSum == (95 + 50 + 100));
}

TEST_CASE("CCommandBuffer deferred mutations during view iteration, alignment, and destructor safety", "[ecs][commandbuffer]")
{
  SECTION("Structural mutations queued during View traversal do not mutate pools until Flush()")
  {
    ecs::CRegistry oRegistry;
    ecs::CCommandBuffer oCmdBuffer;
    oCmdBuffer.Reserve(64u, 4096u);

    const ecs::Entity hDestroyMe = oRegistry.CreateEntity();
    const ecs::Entity hStripVel = oRegistry.CreateEntity();
    const ecs::Entity hUpgradeHealth = oRegistry.CreateEntity();

    oRegistry.Emplace<SPositionComponent>(hDestroyMe, SPositionComponent{ core::math::Vec3(1.0f, 0.0f, 0.0f) });
    oRegistry.Emplace<SVelocityComponent>(hDestroyMe, SVelocityComponent{ core::math::Vec3(10.0f, 0.0f, 0.0f) });

    oRegistry.Emplace<SPositionComponent>(hStripVel, SPositionComponent{ core::math::Vec3(2.0f, 0.0f, 0.0f) });
    oRegistry.Emplace<SVelocityComponent>(hStripVel, SVelocityComponent{ core::math::Vec3(20.0f, 0.0f, 0.0f) });

    oRegistry.Emplace<SPositionComponent>(hUpgradeHealth, SPositionComponent{ core::math::Vec3(3.0f, 0.0f, 0.0f) });
    oRegistry.Emplace<SVelocityComponent>(hUpgradeHealth, SVelocityComponent{ core::math::Vec3(30.0f, 0.0f, 0.0f) });

    ecs::DeferredEntity hSpawnedDeferred = ecs::DeferredEntity::Invalid();
    uint32_t uVisitedDuringLoop = 0u;

    for (auto [hEntity, rPos, rVel] : oRegistry.View<SPositionComponent, SVelocityComponent>())
    {
      rPos.m_v3Position += rVel.m_v3Velocity;
      ++uVisitedDuringLoop;

      if (hEntity == hDestroyMe)
      {
        oCmdBuffer.DestroyEntity(hEntity);
      }
      else if (hEntity == hStripVel)
      {
        oCmdBuffer.Remove<SVelocityComponent>(hEntity);
      }
      else if (hEntity == hUpgradeHealth)
      {
        oCmdBuffer.Emplace<SHealthComponent>(hEntity, SHealthComponent{ 500, 500, true });
        hSpawnedDeferred = oCmdBuffer.CreateEntity();
        oCmdBuffer.Emplace<SPositionComponent>(
          hSpawnedDeferred,
          SPositionComponent{ core::math::Vec3(99.0f, 88.0f, 77.0f) });
        oCmdBuffer.Emplace<SVelocityComponent>(
          hSpawnedDeferred,
          SVelocityComponent{ core::math::Vec3(1.0f, 1.0f, 1.0f) });
      }

      // During iteration, structural state must remain 100% unchanged.
      CHECK(oRegistry.AliveCount() == 3u);
      CHECK(oRegistry.Has<SVelocityComponent>(hStripVel));
      CHECK_FALSE(oRegistry.Has<SHealthComponent>(hUpgradeHealth));
    }

    CHECK(uVisitedDuringLoop == 3u);
    CHECK(hSpawnedDeferred.IsValid());
    CHECK_FALSE(oCmdBuffer.GetResolvedEntity(hSpawnedDeferred).IsValid());
    CHECK(oCmdBuffer.PendingEntityCount() == 1u);
    CHECK(oCmdBuffer.CommandCount() == 6u);

    const size_t uReservedArenaCap = oCmdBuffer.ArenaCapacityBytes();
    oCmdBuffer.Flush(oRegistry);

    CHECK(oCmdBuffer.IsEmpty());
    CHECK(oCmdBuffer.CommandCount() == 0u);
    CHECK(oCmdBuffer.PendingEntityCount() == 0u);
    CHECK(oCmdBuffer.ArenaUsedBytes() == 0u);
    CHECK(oCmdBuffer.ArenaCapacityBytes() == uReservedArenaCap);

    // Verify post-Flush structural state.
    CHECK(oRegistry.AliveCount() == 3u);
    CHECK_FALSE(oRegistry.IsAlive(hDestroyMe));

    CHECK(oRegistry.IsAlive(hStripVel));
    CHECK(oRegistry.Has<SPositionComponent>(hStripVel));
    CHECK_FALSE(oRegistry.Has<SVelocityComponent>(hStripVel));

    CHECK(oRegistry.IsAlive(hUpgradeHealth));
    REQUIRE(oRegistry.Has<SHealthComponent>(hUpgradeHealth));
    CHECK(oRegistry.Get<SHealthComponent>(hUpgradeHealth).m_iCurrent == 500);

    const ecs::Entity hResolvedSpawned = oCmdBuffer.GetResolvedEntity(hSpawnedDeferred);
    REQUIRE(hResolvedSpawned.IsValid());
    REQUIRE(oRegistry.IsAlive(hResolvedSpawned));
    REQUIRE(oRegistry.HasAll<SPositionComponent, SVelocityComponent>(hResolvedSpawned));
    CHECK(core::math::NearlyEqual(
      oRegistry.Get<SPositionComponent>(hResolvedSpawned).m_v3Position,
      core::math::Vec3(99.0f, 88.0f, 77.0f)));
  }

  SECTION("Dead entity resilience and intra-batch FIFO ordering (Create -> Emplace -> Destroy)")
  {
    ecs::CRegistry oRegistry;
    ecs::CCommandBuffer oCmdBuffer;

    const ecs::Entity hKilledBeforeFlush = oRegistry.CreateEntity();
    const ecs::Entity hKilledMidBatch = oRegistry.CreateEntity();
    oRegistry.Emplace<SHealthComponent>(hKilledMidBatch, SHealthComponent{ 10, 10, false });

    // Queue commands on hKilledBeforeFlush, then destroy it directly on registry prior to Flush().
    oCmdBuffer.Emplace<SPositionComponent>(
      hKilledBeforeFlush,
      SPositionComponent{ core::math::Vec3(5.0f, 5.0f, 5.0f) });
    oCmdBuffer.Remove<SHealthComponent>(hKilledBeforeFlush);
    REQUIRE(oRegistry.DestroyEntity(hKilledBeforeFlush));

    // Queue DestroyEntity followed by Emplace and Remove on hKilledMidBatch within the same buffer.
    oCmdBuffer.DestroyEntity(hKilledMidBatch);
    oCmdBuffer.Emplace<SPositionComponent>(
      hKilledMidBatch,
      SPositionComponent{ core::math::Vec3(7.0f, 7.0f, 7.0f) });
    oCmdBuffer.Remove<SHealthComponent>(hKilledMidBatch);

    // Queue CreateEntity -> Emplace -> DestroyEntity(deferred) -> Emplace(after destroy) in FIFO order.
    const ecs::DeferredEntity hEphemeral = oCmdBuffer.CreateEntity();
    oCmdBuffer.Emplace<SPositionComponent>(
      hEphemeral,
      SPositionComponent{ core::math::Vec3(1.0f, 2.0f, 3.0f) });
    oCmdBuffer.DestroyEntity(hEphemeral);
    oCmdBuffer.Emplace<SHealthComponent>(hEphemeral, SHealthComponent{ 99, 99, false });

    // Also create a surviving deferred entity whose component is added, removed, and re-added.
    const ecs::DeferredEntity hSurvivor = oCmdBuffer.CreateEntity();
    oCmdBuffer.Emplace<SHealthComponent>(hSurvivor, SHealthComponent{ 11, 100, false });
    oCmdBuffer.Remove<SHealthComponent>(hSurvivor);
    oCmdBuffer.Emplace<SPositionComponent>(
      hSurvivor,
      SPositionComponent{ core::math::Vec3(42.0f, 0.0f, -42.0f) });

    oCmdBuffer.Flush(oRegistry);

    CHECK(oRegistry.AliveCount() == 1u);
    CHECK_FALSE(oRegistry.IsAlive(hKilledBeforeFlush));
    CHECK_FALSE(oRegistry.IsAlive(hKilledMidBatch));

    const ecs::Entity hResolvedEphemeral = oCmdBuffer.GetResolvedEntity(hEphemeral);
    CHECK_FALSE(oRegistry.IsAlive(hResolvedEphemeral));

    const ecs::Entity hResolvedSurvivor = oCmdBuffer.GetResolvedEntity(hSurvivor);
    REQUIRE(oRegistry.IsAlive(hResolvedSurvivor));
    CHECK_FALSE(oRegistry.Has<SHealthComponent>(hResolvedSurvivor));
    REQUIRE(oRegistry.Has<SPositionComponent>(hResolvedSurvivor));
    CHECK(core::math::NearlyEqual(
      oRegistry.Get<SPositionComponent>(hResolvedSurvivor).m_v3Position,
      core::math::Vec3(42.0f, 0.0f, -42.0f)));
  }

  SECTION("16-byte (Mat4) and 64-byte aligned arena payloads interleaved with 1-byte tags")
  {
    ecs::CRegistry oRegistry;
    ecs::CCommandBuffer oCmdBuffer;

    for (uint32_t uIdx = 0u; uIdx < 32u; ++uIdx)
    {
      const ecs::DeferredEntity hDef = oCmdBuffer.CreateEntity();
      // Interleave 1-byte payload to deliberately misalign raw arena offsets before aligned types.
      oCmdBuffer.Emplace<STagByteComponent>(hDef, STagByteComponent{ static_cast<uint8_t>(uIdx) });

      const core::math::Mat4 m4Expected = core::math::Mat4::Translate(
        core::math::Vec3(static_cast<float>(uIdx), -2.0f, 10.0f));
      oCmdBuffer.Emplace<SAlignedWorldMatrix>(hDef, m4Expected);
      oCmdBuffer.Emplace<SCacheLineAlignedPayload>(hDef, static_cast<float>(uIdx) * 3.0f);
    }

    oCmdBuffer.Flush(oRegistry);
    REQUIRE(oRegistry.AliveCount() == 32u);

    uint32_t uVerifiedCount = 0u;
    oRegistry.View<const STagByteComponent, const SAlignedWorldMatrix, const SCacheLineAlignedPayload>().Each(
      [&](ecs::Entity,
          const STagByteComponent& _rTag,
          const SAlignedWorldMatrix& _rWorld,
          const SCacheLineAlignedPayload& _rCachePayload)
      {
        CHECK(_rWorld.m_uArenaWas16ByteAligned == 1u);
        CHECK(_rCachePayload.m_uArenaWas64ByteAligned == 1u);
        CHECK((reinterpret_cast<uintptr_t>(&_rWorld) % 16u) == 0u);
        CHECK((reinterpret_cast<uintptr_t>(&_rCachePayload) % 64u) == 0u);

        const float fIdx = static_cast<float>(_rTag.m_uMarker);
        const core::math::Mat4 m4Expected = core::math::Mat4::Translate(
          core::math::Vec3(fIdx, -2.0f, 10.0f));
        CHECK(core::math::NearlyEqual(_rWorld.m_m4World, m4Expected));
        CHECK(_rCachePayload.m_av4Lanes[0].m_fX == (fIdx * 3.0f));
        ++uVerifiedCount;
      });

    CHECK(uVerifiedCount == 32u);
  }

  SECTION("Exact constructor/destructor lifecycle accounting across Flush, Clear, destructor, and multi-block growth")
  {
    SLifecycleStats oStats{};

    {
      ecs::CRegistry oRegistry;
      const ecs::Entity hLive = oRegistry.CreateEntity();
      const ecs::Entity hDead = oRegistry.CreateEntity();
      REQUIRE(oRegistry.DestroyEntity(hDead));

      // 1) Multi-block unreserved growth + Flush (including dead-target payload discard).
      {
        ecs::CCommandBuffer oCmdFlush;
        for (uint32_t uIdx = 0u; uIdx < 300u; ++uIdx)
        {
          const ecs::DeferredEntity hDef = oCmdFlush.CreateEntity();
          oCmdFlush.Emplace<CLifecycleTrackedComponent>(hDef, uIdx + 1u, &oStats);
        }
        // Also emplace onto a dead entity (must construct in arena, skip registry, and destroy once).
        oCmdFlush.Emplace<CLifecycleTrackedComponent>(hDead, 9999u, &oStats);
        // Also replace twice on the same live entity.
        oCmdFlush.Emplace<CLifecycleTrackedComponent>(hLive, 1111u, &oStats);
        oCmdFlush.Emplace<CLifecycleTrackedComponent>(hLive, 2222u, &oStats);

        CHECK(oStats.m_iLiveInstances == 303);

        oCmdFlush.Flush(oRegistry);

        // 300 deferred entities + 1 live entity hold live components in oRegistry; arena copies destroyed.
        CHECK(oStats.m_iLiveInstances == 301);
        REQUIRE(oRegistry.Has<CLifecycleTrackedComponent>(hLive));
        CHECK(oRegistry.Get<CLifecycleTrackedComponent>(hLive).GetPayloadId() == 2222u);
      }

      // 2) Clear() without Flush() must invoke destructors once per queued payload.
      {
        ecs::CCommandBuffer oCmdClear;
        for (uint32_t uIdx = 0u; uIdx < 25u; ++uIdx)
        {
          oCmdClear.Emplace<CLifecycleTrackedComponent>(hLive, uIdx + 500u, &oStats);
        }
        CHECK(oStats.m_iLiveInstances == (301 + 25));

        oCmdClear.Clear();
        CHECK(oStats.m_iLiveInstances == 301);
        CHECK(oRegistry.Get<CLifecycleTrackedComponent>(hLive).GetPayloadId() == 2222u);
      }

      // 3) Scope exit (~CCommandBuffer) with pending un-flushed commands + move constructor transfer.
      {
        ecs::CCommandBuffer oCmdSource;
        for (uint32_t uIdx = 0u; uIdx < 12u; ++uIdx)
        {
          oCmdSource.Emplace<CLifecycleTrackedComponent>(hLive, uIdx + 800u, &oStats);
        }
        CHECK(oStats.m_iLiveInstances == (301 + 12));

        ecs::CCommandBuffer oCmdMoved(std::move(oCmdSource));
        CHECK(oStats.m_iLiveInstances == (301 + 12));
        CHECK(oCmdMoved.CommandCount() == 12u);
      }

      CHECK(oStats.m_iLiveInstances == 301);
    }

    // All CRegistry and CCommandBuffer instances are now destroyed: 0 leaks and 0 double-destructions.
    CHECK(oStats.m_iLiveInstances == 0);
    CHECK((oStats.m_uConstructCount + oStats.m_uMoveConstructCount) == oStats.m_uDestructCount);
  }
}

TEST_CASE("RTTI-free ComponentReflection, ECS_FIELD byte offsets, and type-erased ID queries", "[ecs][reflection]")
{
  // cv-qualified types must resolve to the exact same ComponentTypeId without RTTI.
  const ecs::ComponentTypeId uTransformId = ecs::ComponentType<SReflectTransformComponent>::Id();
  CHECK(uTransformId == ecs::ComponentType<const SReflectTransformComponent>::Id());
  CHECK(uTransformId == ecs::ComponentType<volatile SReflectTransformComponent>::Id());
  CHECK(uTransformId != ecs::ComponentType<SPositionComponent>::Id());
  CHECK(uTransformId != ecs::kInvalidComponentTypeId);

  ecs::CRegistry oRegistry;
  const ecs::Entity hChild = oRegistry.CreateEntity();
  const ecs::Entity hParent = oRegistry.CreateEntity();

  // Implicit auto-registration fallback when Emplace is called before RegisterComponent.
  oRegistry.Emplace<SPositionComponent>(
    hChild,
    SPositionComponent{ core::math::Vec3(4.0f, 5.0f, 6.0f) });

  const ecs::ComponentDescriptor* pAutoDesc = oRegistry.GetComponentDescriptor<SPositionComponent>();
  REQUIRE(pAutoDesc != nullptr);
  CHECK(pAutoDesc->m_uTypeId == ecs::ComponentType<SPositionComponent>::Id());
  CHECK(pAutoDesc->m_uSize == sizeof(SPositionComponent));
  CHECK(pAutoDesc->m_uAlignment == alignof(SPositionComponent));
  CHECK(pAutoDesc->m_bIsTriviallyCopyable);
  CHECK(std::strcmp(pAutoDesc->m_szName, "UnnamedComponent") == 0);
  CHECK(pAutoDesc->m_vctFields.empty());

  // Upgrading metadata via RegisterComponent preserves existing pool data and updates fields.
  const ecs::ComponentDescriptor& rUpgradedPosDesc = oRegistry.RegisterComponent<SPositionComponent>(
    "PositionComponent",
    {
      ECS_FIELD(SPositionComponent, m_v3Position, ecs::EFieldType::Vec3)
    });
  CHECK(std::strcmp(rUpgradedPosDesc.m_szName, "PositionComponent") == 0);
  CHECK(rUpgradedPosDesc.m_vctFields.size() == 1u);
  CHECK(core::math::NearlyEqual(
    oRegistry.Get<SPositionComponent>(hChild).m_v3Position,
    core::math::Vec3(4.0f, 5.0f, 6.0f)));

  // Explicit multi-field reflection registration for Inspector (F3-03) and JSON Serializer (F3-04).
  const ecs::ComponentDescriptor& rTransformDesc = oRegistry.RegisterComponent<SReflectTransformComponent>(
    "TransformComponent",
    {
      ECS_FIELD(SReflectTransformComponent, m_v3Translation, ecs::EFieldType::Vec3),
      ECS_FIELD(SReflectTransformComponent, m_qRotation, ecs::EFieldType::Quat),
      ECS_FIELD(SReflectTransformComponent, m_fUniformScale, ecs::EFieldType::Float),
      ECS_FIELD(SReflectTransformComponent, m_uLayerMask, ecs::EFieldType::UInt32),
      ECS_FIELD(SReflectTransformComponent, m_hParent, ecs::EFieldType::Entity)
    });

  CHECK(rTransformDesc.m_uTypeId == uTransformId);
  CHECK(rTransformDesc.m_uSize == sizeof(SReflectTransformComponent));
  CHECK(rTransformDesc.m_uAlignment == alignof(SReflectTransformComponent));
  CHECK(rTransformDesc.m_bIsTriviallyCopyable);
  CHECK(rTransformDesc.m_vctFields.size() == 5u);
  CHECK(rTransformDesc.FindField(nullptr) == nullptr);
  CHECK(rTransformDesc.FindField("NonExistentField") == nullptr);

  oRegistry.Emplace<SReflectTransformComponent>(
    hChild,
    SReflectTransformComponent{
      core::math::Quat::Identity(),
      core::math::Vec3(10.0f, 20.0f, 30.0f),
      2.5f,
      0x8u,
      hParent,
      { 0u, 0u }
    });

  // Read and mutate component fields purely by ComponentTypeId + FieldDescriptor::m_uOffset.
  REQUIRE(oRegistry.HasById(hChild, uTransformId));
  CHECK_FALSE(oRegistry.HasById(hParent, uTransformId));

  void* pRawComponent = oRegistry.TryGetRawById(hChild, uTransformId);
  REQUIRE(pRawComponent != nullptr);
  auto* pRawBytes = static_cast<std::byte*>(pRawComponent);

  const ecs::FieldDescriptor* pScaleField = rTransformDesc.FindField("m_fUniformScale");
  const ecs::FieldDescriptor* pParentField = rTransformDesc.FindField("m_hParent");
  const ecs::FieldDescriptor* pTransField = rTransformDesc.FindField("m_v3Translation");
  REQUIRE(pScaleField != nullptr);
  REQUIRE(pParentField != nullptr);
  REQUIRE(pTransField != nullptr);

  CHECK(pScaleField->m_eType == ecs::EFieldType::Float);
  CHECK(pScaleField->m_uSize == sizeof(float));
  CHECK(pParentField->m_eType == ecs::EFieldType::Entity);
  CHECK(pParentField->m_uSize == sizeof(ecs::Entity));
  CHECK(pTransField->m_eType == ecs::EFieldType::Vec3);
  CHECK(pTransField->m_uSize == sizeof(core::math::Vec3));

  float fReflectedScale = 0.0f;
  std::memcpy(&fReflectedScale, pRawBytes + pScaleField->m_uOffset, sizeof(float));
  CHECK(fReflectedScale == 2.5f);

  // Modify scale and translation via reflected byte offsets (simulating ImGui Inspector edit).
  const float fEditedScale = 4.25f;
  const core::math::Vec3 v3EditedTrans(-15.0f, 64.0f, -128.0f);
  std::memcpy(pRawBytes + pScaleField->m_uOffset, &fEditedScale, sizeof(float));
  std::memcpy(pRawBytes + pTransField->m_uOffset, &v3EditedTrans, sizeof(core::math::Vec3));

  const ecs::CRegistry& rConstReg = oRegistry;
  const void* pConstRaw = rConstReg.TryGetRawById(hChild, uTransformId);
  REQUIRE(pConstRaw != nullptr);

  ecs::Entity hReflectedParent = ecs::Entity::Invalid();
  std::memcpy(
    &hReflectedParent,
    static_cast<const std::byte*>(pConstRaw) + pParentField->m_uOffset,
    sizeof(ecs::Entity));
  CHECK(hReflectedParent == hParent);

  const SReflectTransformComponent& rTypedTransform = oRegistry.Get<SReflectTransformComponent>(hChild);
  CHECK(rTypedTransform.m_fUniformScale == 4.25f);
  CHECK(core::math::NearlyEqual(rTypedTransform.m_v3Translation, v3EditedTrans));

  // Type-erased removal by ComponentTypeId.
  REQUIRE(oRegistry.RemoveById(hChild, uTransformId));
  CHECK_FALSE(oRegistry.HasById(hChild, uTransformId));
  CHECK(oRegistry.TryGetRawById(hChild, uTransformId) == nullptr);
  CHECK(oRegistry.GetRegisteredComponents().size() == 2u);
}

TEST_CASE("DOD scale and performance benchmark with 10,000 entities and deferred batch deletion", "[ecs][performance]")
{
  constexpr uint32_t kEntityCount = 10000u;
  constexpr float kFixedDt = 1.0f / 60.0f;

  ecs::CRegistry oRegistry;
  oRegistry.ReserveEntities(kEntityCount + 512u);
  oRegistry.ReserveComponent<SPositionComponent>(kEntityCount + 512u, kEntityCount + 512u);
  oRegistry.ReserveComponent<SVelocityComponent>(kEntityCount + 512u, kEntityCount + 512u);
  oRegistry.ReserveComponent<SAlignedWorldMatrix>(kEntityCount + 512u, (kEntityCount / 2u) + 256u);
  oRegistry.ReserveComponent<STagByteComponent>(kEntityCount + 512u, kEntityCount / 5u);

  ecs::CCommandBuffer oCmdBuffer;
  oCmdBuffer.Reserve(4096u, 128u * 1024u);

  std::vector<ecs::Entity> vctInitialEntities;
  vctInitialEntities.reserve(kEntityCount);

  for (uint32_t uIdx = 0u; uIdx < kEntityCount; ++uIdx)
  {
    const ecs::Entity hEntity = oRegistry.CreateEntity();
    vctInitialEntities.push_back(hEntity);

    const float fSeed = static_cast<float>(uIdx);
    oRegistry.Emplace<SPositionComponent>(
      hEntity,
      SPositionComponent{ core::math::Vec3(fSeed, fSeed * 0.5f, -fSeed) });
    oRegistry.Emplace<SVelocityComponent>(
      hEntity,
      SVelocityComponent{ core::math::Vec3(60.0f, -30.0f, 120.0f) });

    if ((uIdx & 1u) == 0u)
    {
      oRegistry.Emplace<SAlignedWorldMatrix>(hEntity, core::math::Mat4::Identity());
    }
    if ((uIdx % 5u) == 0u)
    {
      oRegistry.Emplace<STagByteComponent>(hEntity, STagByteComponent{ 1u });
    }
  }

  REQUIRE(oRegistry.AliveCount() == kEntityCount);

  // Measure contiguous O(N) integration step over all 10,000 entities.
  const auto oStartIntegration = std::chrono::steady_clock::now();

  uint32_t uIntegratedCount = 0u;
  oRegistry.View<SPositionComponent, const SVelocityComponent>().Each(
    [&](ecs::Entity, SPositionComponent& _rPos, const SVelocityComponent& _rVel) noexcept
    {
      _rPos.m_v3Position += _rVel.m_v3Velocity * kFixedDt;
      ++uIntegratedCount;
    });

  // Update world matrices on the 5,000 subset entities.
  uint32_t uMatrixUpdateCount = 0u;
  oRegistry.View<const SPositionComponent, SAlignedWorldMatrix>().Each(
    [&](ecs::Entity, const SPositionComponent& _rPos, SAlignedWorldMatrix& _rMatrix) noexcept
    {
      _rMatrix.m_m4World = core::math::Mat4::Translate(_rPos.m_v3Position);
      ++uMatrixUpdateCount;
    });

  const auto oEndIntegration = std::chrono::steady_clock::now();
  const double dIntegrationMs =
    std::chrono::duration<double, std::milli>(oEndIntegration - oStartIntegration).count();

  CHECK(uIntegratedCount == kEntityCount);
  CHECK(uMatrixUpdateCount == (kEntityCount / 2u));
  // Even in unoptimized Debug/ASan builds, contiguous SparseSet iteration of 10k entities completes in a few ms.
  CHECK(dIntegrationMs < 250.0);

  // Queue batch deferred destruction of all 2,000 tagged entities and spawn 500 replacement entities.
  const auto oStartDeferred = std::chrono::steady_clock::now();

  oRegistry.View<const STagByteComponent>().Each(
    [&](ecs::Entity _hEntity, const STagByteComponent&)
    {
      oCmdBuffer.DestroyEntity(_hEntity);
    });

  for (uint32_t uSpawnIdx = 0u; uSpawnIdx < 500u; ++uSpawnIdx)
  {
    const ecs::DeferredEntity hDef = oCmdBuffer.CreateEntity();
    oCmdBuffer.Emplace<SPositionComponent>(
      hDef,
      SPositionComponent{ core::math::Vec3(100.0f, 200.0f, 300.0f) });
    oCmdBuffer.Emplace<SVelocityComponent>(
      hDef,
      SVelocityComponent{ core::math::Vec3(0.0f, 1.0f, 0.0f) });
  }

  oCmdBuffer.Flush(oRegistry);

  const auto oEndDeferred = std::chrono::steady_clock::now();
  const double dDeferredMs =
    std::chrono::duration<double, std::milli>(oEndDeferred - oStartDeferred).count();

  CHECK(dDeferredMs < 250.0);
  CHECK(oRegistry.AliveCount() == (kEntityCount - 2000u + 500u));

  // Verify exact numerical accuracy across all 10,000 original handles (dead every 5th, integrated on survivors).
  for (uint32_t uIdx = 0u; uIdx < kEntityCount; ++uIdx)
  {
    const ecs::Entity hOriginal = vctInitialEntities[uIdx];
    if ((uIdx % 5u) == 0u)
    {
      CHECK_FALSE(oRegistry.IsAlive(hOriginal));
    }
    else
    {
      REQUIRE(oRegistry.IsAlive(hOriginal));
      const float fSeed = static_cast<float>(uIdx);
      const core::math::Vec3 v3Expected(fSeed + 1.0f, (fSeed * 0.5f) - 0.5f, -fSeed + 2.0f);
      CHECK(core::math::NearlyEqual(
        oRegistry.Get<SPositionComponent>(hOriginal).m_v3Position,
        v3Expected));
    }
  }
}
