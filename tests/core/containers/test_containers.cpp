#include <catch2/catch_test_macros.hpp>

#include "core/containers/Containers.h"

#include <cstdint>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace core::containers;

namespace
{

struct SMeshTag
{
};

struct SMaterialTag
{
};

struct SMockGpuBuffer
{
  uint32_t m_uByteSize = 0u;
  uint32_t m_uBindlessSlot = 0u;
  float m_fPriority = 0.0f;
};

class CMoveOnlyResource
{
public:
  CMoveOnlyResource() noexcept = default;

  CMoveOnlyResource(uint32_t _uId, uint32_t* _pAliveCounter) noexcept
    : m_uId(_uId)
    , m_pAliveCounter(_pAliveCounter)
  {
    if (m_pAliveCounter != nullptr)
    {
      ++(*m_pAliveCounter);
    }
  }

  ~CMoveOnlyResource() noexcept
  {
    if (m_pAliveCounter != nullptr)
    {
      --(*m_pAliveCounter);
      m_pAliveCounter = nullptr;
    }
  }

  CMoveOnlyResource(const CMoveOnlyResource&) = delete;
  CMoveOnlyResource& operator=(const CMoveOnlyResource&) = delete;

  CMoveOnlyResource(CMoveOnlyResource&& _oOther) noexcept
    : m_uId(_oOther.m_uId)
    , m_pAliveCounter(_oOther.m_pAliveCounter)
  {
    _oOther.m_uId = 0u;
    _oOther.m_pAliveCounter = nullptr;
  }

  CMoveOnlyResource& operator=(CMoveOnlyResource&& _oOther) noexcept
  {
    if (this != &_oOther)
    {
      if (m_pAliveCounter != nullptr)
      {
        --(*m_pAliveCounter);
      }
      m_uId = _oOther.m_uId;
      m_pAliveCounter = _oOther.m_pAliveCounter;
      _oOther.m_uId = 0u;
      _oOther.m_pAliveCounter = nullptr;
    }
    return *this;
  }

  [[nodiscard]] uint32_t GetId() const noexcept
  {
    return m_uId;
  }

private:
  uint32_t m_uId = 0u;
  uint32_t* m_pAliveCounter = nullptr;
};

struct SCollisionEvent
{
  Handle<SMeshTag> m_hBodyA;
  Handle<SMeshTag> m_hBodyB;
  float m_fNormalImpulse = 0.0f;
  uint32_t m_uFrameIndex = 0u;
};

struct SMoveOnlyEvent
{
  uint32_t m_uCode = 0u;

  SMoveOnlyEvent() noexcept = default;

  explicit SMoveOnlyEvent(uint32_t _uCode) noexcept
    : m_uCode(_uCode)
  {
  }

  SMoveOnlyEvent(const SMoveOnlyEvent&) = delete;
  SMoveOnlyEvent& operator=(const SMoveOnlyEvent&) = delete;

  SMoveOnlyEvent(SMoveOnlyEvent&& _oOther) noexcept = default;
  SMoveOnlyEvent& operator=(SMoveOnlyEvent&& _oOther) noexcept = default;
};

template <typename TLhs, typename TRhs, typename = void>
struct SComparableHandles : std::false_type {};

template <typename TLhs, typename TRhs>
struct SComparableHandles<
    TLhs, TRhs,
    std::void_t<
        decltype(std::declval<TLhs>() == std::declval<TRhs>()),
        decltype(std::declval<TLhs>() != std::declval<TRhs>())>>
    : std::true_type {};

template <typename TLhs, typename TRhs>
inline constexpr bool CComparableHandles = SComparableHandles<TLhs, TRhs>::value;

} // namespace

TEST_CASE("Handle binary layout, packing, constexpr evaluation, and strong typing", "[core][containers][handle]")
{
  using MeshHandle = Handle<SMeshTag>;
  using MaterialHandle = Handle<SMaterialTag>;

  STATIC_REQUIRE(sizeof(RawHandle) == 4u);
  STATIC_REQUIRE(alignof(RawHandle) == 4u);
  STATIC_REQUIRE(std::is_trivially_copyable_v<RawHandle>);
  STATIC_REQUIRE(std::is_standard_layout_v<RawHandle>);

  STATIC_REQUIRE(sizeof(MeshHandle) == 4u);
  STATIC_REQUIRE(alignof(MeshHandle) == 4u);
  STATIC_REQUIRE(std::is_trivially_copyable_v<MeshHandle>);
  STATIC_REQUIRE(std::is_standard_layout_v<MeshHandle>);

  // Strong typing checks between distinct tag types.
  STATIC_REQUIRE(!std::is_same_v<MeshHandle, MaterialHandle>);
  STATIC_REQUIRE(!std::is_convertible_v<MeshHandle, MaterialHandle>);
  STATIC_REQUIRE(!std::is_constructible_v<MeshHandle, MaterialHandle>);
  STATIC_REQUIRE(!std::is_assignable_v<MeshHandle&, MaterialHandle>);
  STATIC_REQUIRE(!CComparableHandles<MeshHandle, MaterialHandle>);
  STATIC_REQUIRE(CComparableHandles<MeshHandle, MeshHandle>);

  // Default / Invalid handle guarantees (constexpr).
  constexpr MeshHandle hDefault{};
  constexpr MeshHandle hInvalid = MeshHandle::Invalid();
  STATIC_REQUIRE(!hDefault.IsValid());
  STATIC_REQUIRE(!static_cast<bool>(hDefault));
  STATIC_REQUIRE(hDefault == hInvalid);
  STATIC_REQUIRE(hDefault.Raw() == 0u);
  STATIC_REQUIRE(hDefault.Index() == 0u);
  STATIC_REQUIRE(hDefault.Generation() == 0u);

  // Valid handle at index 0 with minimum generation 1.
  constexpr MeshHandle hSlotZero = MeshHandle::FromParts(0u, kMinValidHandleGeneration);
  STATIC_REQUIRE(hSlotZero.IsValid());
  STATIC_REQUIRE(static_cast<bool>(hSlotZero));
  STATIC_REQUIRE(hSlotZero.Index() == 0u);
  STATIC_REQUIRE(hSlotZero.Generation() == 1u);
  STATIC_REQUIRE(hSlotZero != hInvalid);

  // Maximum 20-bit index (1,048,575) and maximum 12-bit generation (4,095).
  constexpr uint32_t uMaxIndex = kMaxHandleSlots - 1u;
  constexpr uint32_t uMaxGen = kMaxHandleGeneration;
  constexpr MeshHandle hMax = MeshHandle::FromParts(uMaxIndex, uMaxGen);
  STATIC_REQUIRE(hMax.IsValid());
  STATIC_REQUIRE(hMax.Index() == 0x000FFFFFu);
  STATIC_REQUIRE(hMax.Generation() == 0x00000FFFu);
  STATIC_REQUIRE(hMax.Raw() == 0xFFFFFFFFu);

  // Generation 0 is always invalid regardless of index bits.
  constexpr MeshHandle hZeroGen = MeshHandle::FromParts(54321u, kInvalidHandleGeneration);
  STATIC_REQUIRE(!hZeroGen.IsValid());
  STATIC_REQUIRE(hZeroGen.Index() == 54321u);
  STATIC_REQUIRE(hZeroGen.Generation() == 0u);

  // RawHandle conversion and ordering.
  const RawHandle hRaw = hMax.ToRawHandle();
  CHECK(hRaw.IsValid());
  CHECK(hRaw.Index() == uMaxIndex);
  CHECK(hRaw.Generation() == uMaxGen);
  CHECK(MeshHandle::FromRaw(hRaw.Raw()) == hMax);
  CHECK(RawHandle::FromRaw(hSlotZero.Raw()) == RawHandle::FromParts(0u, 1u));
  CHECK(hSlotZero < hMax);
  CHECK(hSlotZero.ToRawHandle() < hRaw);
}

TEST_CASE("NextGeneration wraps 4095 -> 1 skipping 0 and std::hash supports unordered_map", "[core][containers][handle]")
{
  STATIC_REQUIRE(NextGeneration(0u) == 1u);
  STATIC_REQUIRE(NextGeneration(1u) == 2u);
  STATIC_REQUIRE(NextGeneration(4094u) == 4095u);
  STATIC_REQUIRE(NextGeneration(4095u) == 1u);

  uint16_t uGen = kMinValidHandleGeneration;
  for (uint32_t uStep = 0u; uStep < 5000u; ++uStep)
  {
    REQUIRE(uGen >= kMinValidHandleGeneration);
    REQUIRE(uGen <= kMaxHandleGeneration);
    uGen = NextGeneration(uGen);
  }

  using MeshHandle = Handle<SMeshTag>;
  std::unordered_map<MeshHandle, uint32_t> dctMeshValues;
  std::unordered_map<RawHandle, uint32_t> dctRawValues;

  const MeshHandle hA = MeshHandle::FromParts(0u, 1u);
  const MeshHandle hB = MeshHandle::FromParts(0u, 2u);
  const MeshHandle hC = MeshHandle::FromParts(1024u, 4095u);

  dctMeshValues[hA] = 10u;
  dctMeshValues[hB] = 20u;
  dctMeshValues[hC] = 30u;

  dctRawValues[hA.ToRawHandle()] = 100u;
  dctRawValues[hB.ToRawHandle()] = 200u;
  dctRawValues[hC.ToRawHandle()] = 300u;

  CHECK(dctMeshValues.size() == 3u);
  CHECK(dctMeshValues.at(hA) == 10u);
  CHECK(dctMeshValues.at(hB) == 20u);
  CHECK(dctMeshValues.at(hC) == 30u);

  CHECK(dctRawValues.size() == 3u);
  CHECK(dctRawValues.at(hA.ToRawHandle()) == 100u);
  CHECK(dctRawValues.at(hB.ToRawHandle()) == 200u);
  CHECK(dctRawValues.at(hC.ToRawHandle()) == 300u);
}

TEST_CASE("ResourcePool creation, contiguous dense iteration, and swap-and-pop removal", "[core][containers][pool]")
{
  ResourcePool<SMockGpuBuffer, SMeshTag> oPool;
  using BufferHandle = Handle<SMeshTag>;

  CHECK(oPool.IsEmpty());
  CHECK(oPool.Size() == 0u);
  CHECK(oPool.FreeSlotCount() == 0u);
  CHECK(oPool.begin() == oPool.end());
  CHECK(oPool.cbegin() == oPool.cend());
  CHECK_FALSE(oPool.IsValid(BufferHandle::Invalid()));
  CHECK(oPool.TryGet(BufferHandle::Invalid()) == nullptr);
  CHECK_FALSE(oPool.Destroy(BufferHandle::Invalid()));

  const SMockGpuBuffer oFirstTemplate{ 1024u, 10u, 1.0f };
  const BufferHandle h0 = oPool.Create(oFirstTemplate);
  const BufferHandle h1 = oPool.Create(SMockGpuBuffer{ 2048u, 20u, 2.0f });
  const BufferHandle h2 = oPool.Emplace(SMockGpuBuffer{ 4096u, 30u, 3.0f });
  const BufferHandle h3 = oPool.Emplace(SMockGpuBuffer{ 8192u, 40u, 4.0f });
  const BufferHandle h4 = oPool.Emplace(SMockGpuBuffer{ 16384u, 50u, 5.0f });

  REQUIRE(oPool.Size() == 5u);
  CHECK_FALSE(oPool.IsEmpty());
  CHECK(oPool.FreeSlotCount() == 0u);

  // Verify initial handles and const/mutable TryGet access.
  SMockGpuBuffer* pBuf2 = oPool.TryGet(h2);
  REQUIRE(pBuf2 != nullptr);
  CHECK(pBuf2->m_uByteSize == 4096u);
  pBuf2->m_fPriority = 3.5f;

  const auto& oConstPool = oPool;
  const SMockGpuBuffer* pConstBuf2 = oConstPool.TryGet(h2);
  REQUIRE(pConstBuf2 != nullptr);
  CHECK(pConstBuf2->m_fPriority == 3.5f);

  // Verify dense contiguity and handle-to-dense consistency.
  uint32_t uSumBindless = 0u;
  for (const SMockGpuBuffer& oItem : oPool)
  {
    uSumBindless += oItem.m_uBindlessSlot;
  }
  CHECK(uSumBindless == (10u + 20u + 30u + 40u + 50u));

  for (uint32_t uDenseIdx = 0u; uDenseIdx < oPool.Size(); ++uDenseIdx)
  {
    const BufferHandle hDense = oPool.DenseHandles()[uDenseIdx];
    CHECK(oPool.TryGet(hDense) == &oPool.DenseData()[uDenseIdx]);
  }

  // Destroy an intermediate element (h1 at dense index 1); h4 (dense index 4) must swap into 1.
  REQUIRE(oPool.Destroy(h1));
  CHECK_FALSE(oPool.Destroy(h1));
  CHECK_FALSE(oPool.IsValid(h1));
  CHECK(oPool.TryGet(h1) == nullptr);
  CHECK(oPool.Size() == 4u);
  CHECK(oPool.FreeSlotCount() == 1u);

  // Destroy the first dense element (h0 at dense index 0); last dense element swaps into 0.
  REQUIRE(oPool.Destroy(h0));
  CHECK_FALSE(oPool.IsValid(h0));
  CHECK(oPool.TryGet(h0) == nullptr);
  CHECK(oPool.Size() == 3u);
  CHECK(oPool.FreeSlotCount() == 2u);

  // All surviving handles must still resolve to their exact original payloads.
  REQUIRE(oPool.TryGet(h2) != nullptr);
  REQUIRE(oPool.TryGet(h3) != nullptr);
  REQUIRE(oPool.TryGet(h4) != nullptr);
  CHECK(oPool.TryGet(h2)->m_uByteSize == 4096u);
  CHECK(oPool.TryGet(h3)->m_uByteSize == 8192u);
  CHECK(oPool.TryGet(h4)->m_uByteSize == 16384u);

  // Dense arrays must remain contiguous with exact dense<->handle correspondence.
  for (uint32_t uDenseIdx = 0u; uDenseIdx < oPool.Size(); ++uDenseIdx)
  {
    const BufferHandle hDense = oPool.DenseHandles()[uDenseIdx];
    CHECK(oPool.IsValid(hDense));
    CHECK(oPool.TryGet(hDense) == (oPool.DenseData() + uDenseIdx));
  }
}

TEST_CASE("ResourcePool slot recycling, use-after-free detection, and 4096+ generation wrap-around", "[core][containers][pool]")
{
  ResourcePool<uint32_t, SMeshTag> oPool;
  using MeshHandle = Handle<SMeshTag>;

  const MeshHandle hOld = oPool.Create(111u);
  REQUIRE(oPool.IsValid(hOld));
  CHECK(hOld.Index() == 0u);
  CHECK(hOld.Generation() == 1u);

  // Destroy resource; stale handle and forged future-generation handle must both be invalid.
  REQUIRE(oPool.Destroy(hOld));
  CHECK_FALSE(oPool.IsValid(hOld));
  CHECK(oPool.TryGet(hOld) == nullptr);

  const MeshHandle hForgedNextGen = MeshHandle::FromParts(hOld.Index(), 2u);
  CHECK_FALSE(oPool.IsValid(hForgedNextGen));
  CHECK(oPool.TryGet(hForgedNextGen) == nullptr);

  // Creating a new resource recycles slot 0 with generation 2; hOld stays invalid (use-after-free caught).
  const MeshHandle hNew = oPool.Create(222u);
  CHECK(hNew.Index() == hOld.Index());
  CHECK(hNew.Generation() == 2u);
  CHECK(hNew.Generation() != hOld.Generation());

  CHECK_FALSE(oPool.IsValid(hOld));
  CHECK(oPool.TryGet(hOld) == nullptr);
  CHECK_FALSE(oPool.Destroy(hOld));

  REQUIRE(oPool.IsValid(hNew));
  REQUIRE(oPool.TryGet(hNew) != nullptr);
  CHECK(*oPool.TryGet(hNew) == 222u);

  REQUIRE(oPool.Destroy(hNew));

  // Cycle the exact same slot 5000 times to cross the 12-bit boundary (4095 -> 1) without hitting 0.
  bool bSawMaxGen4095 = false;
  bool bSawWrappedGen1 = false;
  uint32_t uPrevGeneration = 2u;

  for (uint32_t uCycle = 0u; uCycle < 5000u; ++uCycle)
  {
    const MeshHandle hCurrent = oPool.Create(uCycle + 1000u);
    REQUIRE(hCurrent.IsValid());
    REQUIRE(oPool.IsValid(hCurrent));
    CHECK(hCurrent.Index() == 0u);
    CHECK(hCurrent.Generation() != 0u);

    if (uPrevGeneration == kMaxHandleGeneration)
    {
      CHECK(hCurrent.Generation() == kMinValidHandleGeneration);
      bSawWrappedGen1 = true;
    }
    if (hCurrent.Generation() == kMaxHandleGeneration)
    {
      bSawMaxGen4095 = true;
    }

    uPrevGeneration = hCurrent.Generation();

    REQUIRE(oPool.TryGet(hCurrent) != nullptr);
    CHECK(*oPool.TryGet(hCurrent) == (uCycle + 1000u));

    REQUIRE(oPool.Destroy(hCurrent));
    CHECK_FALSE(oPool.IsValid(hCurrent));
    CHECK(oPool.TryGet(hCurrent) == nullptr);
  }

  CHECK(bSawMaxGen4095);
  CHECK(bSawWrappedGen1);
}

TEST_CASE("ResourcePool Clear, Reserve zero-reallocation, move-only types, and max-slot limit", "[core][containers][pool]")
{
  SECTION("Reserve prevents reallocations and Clear invalidates stale handles while keeping capacity")
  {
    ResourcePool<SMockGpuBuffer, SMaterialTag> oPool;
    using MatHandle = Handle<SMaterialTag>;

    constexpr uint32_t kReservedCount = 128u;
    oPool.Reserve(kReservedCount);
    REQUIRE(oPool.Capacity() >= kReservedCount);

    const SMockGpuBuffer* pInitialDensePtr = oPool.DenseData();
    const uint32_t uReservedCapacity = oPool.Capacity();

    std::vector<MatHandle> vctOldHandles;
    vctOldHandles.reserve(kReservedCount);

    for (uint32_t uIdx = 0u; uIdx < kReservedCount; ++uIdx)
    {
      const MatHandle hCreated = oPool.Emplace(SMockGpuBuffer{ uIdx * 64u, uIdx, 1.0f });
      REQUIRE(oPool.IsValid(hCreated));
      CHECK(oPool.DenseData() == pInitialDensePtr);
      vctOldHandles.push_back(hCreated);
    }

    // Destroy one before Clear() to ensure mixed free + live slots are handled consistently.
    REQUIRE(oPool.Destroy(vctOldHandles[17u]));

    oPool.Clear();
    CHECK(oPool.IsEmpty());
    CHECK(oPool.Size() == 0u);
    CHECK(oPool.Capacity() == uReservedCapacity);
    CHECK(oPool.FreeSlotCount() == kReservedCount);

    for (const MatHandle hOld : vctOldHandles)
    {
      CHECK_FALSE(oPool.IsValid(hOld));
      CHECK(oPool.TryGet(hOld) == nullptr);
    }

    // Re-populate all 128 slots after Clear(): zero reallocations and old handles remain invalid.
    for (uint32_t uIdx = 0u; uIdx < kReservedCount; ++uIdx)
    {
      const MatHandle hRecycled = oPool.Emplace(SMockGpuBuffer{ 999u, uIdx, 2.0f });
      REQUIRE(oPool.IsValid(hRecycled));
      CHECK(hRecycled.Index() < kReservedCount);
      CHECK(oPool.DenseData() == pInitialDensePtr);
    }

    CHECK(oPool.FreeSlotCount() == 0u);
    for (const MatHandle hOld : vctOldHandles)
    {
      CHECK_FALSE(oPool.IsValid(hOld));
      CHECK(oPool.TryGet(hOld) == nullptr);
    }
  }

  SECTION("Move-only resource lifetime and pool move semantics")
  {
    uint32_t uAliveCount = 0u;
    {
      ResourcePool<CMoveOnlyResource> oPool;
      const auto hA = oPool.Create(CMoveOnlyResource(10u, &uAliveCount));
      const auto hB = oPool.Emplace(20u, &uAliveCount);
      const auto hC = oPool.Emplace(30u, &uAliveCount);

      CHECK(uAliveCount == 3u);
      REQUIRE(oPool.Destroy(hA));
      CHECK(uAliveCount == 2u);

      // Move-construct pool into a new owner and verify handle resolution persists.
      ResourcePool<CMoveOnlyResource> oMovedPool(std::move(oPool));
      CHECK(oMovedPool.Size() == 2u);
      REQUIRE(oMovedPool.TryGet(hB) != nullptr);
      REQUIRE(oMovedPool.TryGet(hC) != nullptr);
      CHECK(oMovedPool.TryGet(hB)->GetId() == 20u);
      CHECK(oMovedPool.TryGet(hC)->GetId() == 30u);

      oMovedPool.Clear();
      CHECK(uAliveCount == 0u);
    }
    CHECK(uAliveCount == 0u);
  }

  SECTION("Exhausting kMaxHandleSlots (1,048,576) returns Invalid handle safely")
  {
    ResourcePool<uint32_t> oMaxPool;
    oMaxPool.Reserve(kMaxHandleSlots);

    Handle<uint32_t> hFirst{};
    Handle<uint32_t> hLast{};

    for (uint32_t uSlot = 0u; uSlot < kMaxHandleSlots; ++uSlot)
    {
      const Handle<uint32_t> hItem = oMaxPool.Create(uSlot);
      if (uSlot == 0u)
      {
        hFirst = hItem;
      }
      if (uSlot == (kMaxHandleSlots - 1u))
      {
        hLast = hItem;
      }
    }

    REQUIRE(oMaxPool.Size() == kMaxHandleSlots);
    REQUIRE(oMaxPool.IsValid(hFirst));
    REQUIRE(oMaxPool.IsValid(hLast));
    CHECK(hLast.Index() == (kMaxHandleSlots - 1u));

    const Handle<uint32_t> hOverflow = oMaxPool.Create(777u);
    CHECK_FALSE(hOverflow.IsValid());
    CHECK(oMaxPool.Size() == kMaxHandleSlots);

    // Freeing one slot immediately allows creating another resource at that recycled slot.
    REQUIRE(oMaxPool.Destroy(hFirst));
    const Handle<uint32_t> hRecycled = oMaxPool.Create(888u);
    CHECK(oMaxPool.IsValid(hRecycled));
    CHECK(hRecycled.Index() == hFirst.Index());
    CHECK(*oMaxPool.TryGet(hRecycled) == 888u);
  }
}

TEST_CASE("EventQueue FIFO ordering, contiguous buffer retention across Clear, and move-only events", "[core][containers][events]")
{
  EventQueue<SCollisionEvent> oQueue;

  CHECK(oQueue.IsEmpty());
  CHECK(oQueue.Size() == 0u);
  CHECK(oQueue.begin() == oQueue.end());
  CHECK(oQueue.cbegin() == oQueue.cend());

  constexpr uint32_t kFrameEventCapacity = 64u;
  oQueue.Reserve(kFrameEventCapacity);
  REQUIRE(oQueue.Capacity() >= kFrameEventCapacity);

  const SCollisionEvent* pReservedBuffer = oQueue.Data();
  const uint32_t uReservedCapacity = oQueue.Capacity();

  const SCollisionEvent oFirstEvent{
    Handle<SMeshTag>::FromParts(1u, 1u),
    Handle<SMeshTag>::FromParts(2u, 1u),
    12.5f,
    0u
  };
  oQueue.Push(oFirstEvent);
  oQueue.Push(SCollisionEvent{
    Handle<SMeshTag>::FromParts(3u, 1u),
    Handle<SMeshTag>::FromParts(4u, 1u),
    25.0f,
    1u
  });

  for (uint32_t uIdx = 2u; uIdx < kFrameEventCapacity; ++uIdx)
  {
    const SCollisionEvent& oEmplaced = oQueue.Emplace(SCollisionEvent{
      Handle<SMeshTag>::FromParts(uIdx, 1u),
      Handle<SMeshTag>::FromParts(uIdx + 1u, 1u),
      static_cast<float>(uIdx),
      uIdx
    });
    CHECK(oEmplaced.m_uFrameIndex == uIdx);
  }

  REQUIRE(oQueue.Size() == kFrameEventCapacity);
  CHECK_FALSE(oQueue.IsEmpty());
  CHECK(oQueue.Data() == pReservedBuffer);

  // Verify FIFO contiguous order via iterators and operator[].
  uint32_t uExpectedSeq = 0u;
  for (const SCollisionEvent& oEv : oQueue)
  {
    CHECK(oEv.m_uFrameIndex == uExpectedSeq);
    CHECK(&oEv == (oQueue.Data() + uExpectedSeq));
    ++uExpectedSeq;
  }
  CHECK(uExpectedSeq == kFrameEventCapacity);

  const auto& oConstQueue = oQueue;
  CHECK(oConstQueue[0u].m_fNormalImpulse == 12.5f);
  CHECK(oConstQueue[1u].m_fNormalImpulse == 25.0f);

  // Clear preserves capacity and underlying buffer for the next frame (0 heap allocations).
  oQueue.Clear();
  CHECK(oQueue.IsEmpty());
  CHECK(oQueue.Size() == 0u);
  CHECK(oQueue.Capacity() == uReservedCapacity);
  CHECK(oQueue.Data() == pReservedBuffer);

  for (uint32_t uIdx = 0u; uIdx < kFrameEventCapacity; ++uIdx)
  {
    oQueue.Emplace(SCollisionEvent{
      Handle<SMeshTag>::FromParts(10u, 2u),
      Handle<SMeshTag>::FromParts(11u, 2u),
      1.0f,
      uIdx + 100u
    });
  }
  CHECK(oQueue.Size() == kFrameEventCapacity);
  CHECK(oQueue.Data() == pReservedBuffer);
  CHECK(oQueue[0u].m_uFrameIndex == 100u);

  // Move-only flat events and queue move semantics.
  EventQueue<SMoveOnlyEvent> oMoveQueue;
  oMoveQueue.Push(SMoveOnlyEvent(42u));
  oMoveQueue.Emplace(99u);

  EventQueue<SMoveOnlyEvent> oTransferredQueue(std::move(oMoveQueue));
  REQUIRE(oTransferredQueue.Size() == 2u);
  CHECK(oTransferredQueue[0u].m_uCode == 42u);
  CHECK(oTransferredQueue[1u].m_uCode == 99u);
}
