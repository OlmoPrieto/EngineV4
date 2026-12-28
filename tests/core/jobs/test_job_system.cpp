#include <catch2/catch_test_macros.hpp>

#include "core/jobs/JobSystem.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <thread>
#include <utility>
#include <vector>

using namespace core::jobs;

namespace
{

uint64_t ComputeElementValue(uint32_t uIndex) noexcept
{
  const uint64_t uX = static_cast<uint64_t>(uIndex) + 1u;
  return (uX * 2654435761ull) ^ (uX >> 3u);
}

struct SOrderRecordContext
{
  std::vector<uint32_t>* m_pOrder = nullptr;
  std::vector<uint32_t>* m_pSlots = nullptr;
  uint32_t m_uId = 0u;
};

void RecordOrderJob(void* pData, uint32_t uThreadSlot)
{
  SOrderRecordContext* pCtx = static_cast<SOrderRecordContext*>(pData);
  pCtx->m_pOrder->push_back(pCtx->m_uId);
  pCtx->m_pSlots->push_back(uThreadSlot);
}

struct SNoCounterContext
{
  std::atomic<uint32_t>* m_pExecuted = nullptr;
  std::atomic<uint32_t>* m_pLastSlot = nullptr;
};

void IncrementNoCounterJob(void* pData, uint32_t uThreadSlot)
{
  SNoCounterContext* pCtx = static_cast<SNoCounterContext*>(pData);
  pCtx->m_pLastSlot->store(uThreadSlot, std::memory_order_relaxed);
  pCtx->m_pExecuted->fetch_add(1u, std::memory_order_release);
}

struct SChildJobContext
{
  uint32_t m_uIndex = 0u;
  uint32_t m_uMaxSlots = 0u;
  uint32_t* m_pTouchCounts = nullptr;
  std::atomic<uint64_t>* m_pSum = nullptr;
  std::atomic<bool>* m_pInvalidSlot = nullptr;
};

void ChildAccumulateJob(void* pData, uint32_t uThreadSlot)
{
  SChildJobContext* pCtx = static_cast<SChildJobContext*>(pData);
  if (uThreadSlot >= pCtx->m_uMaxSlots)
  {
    pCtx->m_pInvalidSlot->store(true, std::memory_order_relaxed);
  }
  ++pCtx->m_pTouchCounts[pCtx->m_uIndex];
  pCtx->m_pSum->fetch_add(static_cast<uint64_t>(pCtx->m_uIndex) + 1u, std::memory_order_relaxed);
}

struct SParentNestedContext
{
  CJobSystem* m_pJobSystem = nullptr;
  uint32_t m_uParentIndex = 0u;
  uint32_t m_uChildrenPerParent = 0u;
  uint32_t m_uMaxSlots = 0u;
  SChildJobContext* m_pChildren = nullptr;
  std::atomic<uint32_t>* m_pParentsCompleted = nullptr;
  std::atomic<bool>* m_pInvalidSlot = nullptr;
};

void ParentForkJoinJob(void* pData, uint32_t uThreadSlot)
{
  SParentNestedContext* pCtx = static_cast<SParentNestedContext*>(pData);
  if (uThreadSlot >= pCtx->m_uMaxSlots)
  {
    pCtx->m_pInvalidSlot->store(true, std::memory_order_relaxed);
  }

  SJobCounter oChildCounter;
  for (uint32_t i = 0u; i < pCtx->m_uChildrenPerParent; ++i)
  {
    pCtx->m_pJobSystem->Submit(&ChildAccumulateJob, &pCtx->m_pChildren[i], &oChildCounter);
  }
  pCtx->m_pJobSystem->Wait(oChildCounter);
  pCtx->m_pParentsCompleted->fetch_add(1u, std::memory_order_relaxed);
}

struct STreeForkJoinContext
{
  CJobSystem* m_pJobSystem = nullptr;
  uint32_t m_uBegin = 0u;
  uint32_t m_uEnd = 0u;
  uint32_t m_uLeafThreshold = 16u;
  uint64_t m_uResult = 0u;
};

void TreeSumJob(void* pData, uint32_t /*uThreadSlot*/)
{
  STreeForkJoinContext* pCtx = static_cast<STreeForkJoinContext*>(pData);
  const uint32_t uLen = pCtx->m_uEnd - pCtx->m_uBegin;
  if (uLen <= pCtx->m_uLeafThreshold)
  {
    uint64_t uSum = 0u;
    for (uint32_t i = pCtx->m_uBegin; i < pCtx->m_uEnd; ++i)
    {
      uSum += static_cast<uint64_t>(i) + 1u;
    }
    pCtx->m_uResult = uSum;
    return;
  }

  const uint32_t uMid = pCtx->m_uBegin + (uLen / 2u);
  STreeForkJoinContext oLeft{
    pCtx->m_pJobSystem,
    pCtx->m_uBegin,
    uMid,
    pCtx->m_uLeafThreshold,
    0u};
  STreeForkJoinContext oRight{
    pCtx->m_pJobSystem,
    uMid,
    pCtx->m_uEnd,
    pCtx->m_uLeafThreshold,
    0u};

  SJobCounter oCounter;
  pCtx->m_pJobSystem->Submit(&TreeSumJob, &oLeft, &oCounter);
  pCtx->m_pJobSystem->Submit(&TreeSumJob, &oRight, &oCounter);
  pCtx->m_pJobSystem->Wait(oCounter);

  pCtx->m_uResult = oLeft.m_uResult + oRight.m_uResult;
}

struct SRangeCallbackContext
{
  uint32_t* m_pCounts = nullptr;
  uint64_t* m_pOutput = nullptr;
  uint32_t m_uMaxSlots = 0u;
  std::atomic<bool>* m_pInvalidSlot = nullptr;
};

void RangeCallback(void* pUser, uint32_t uBegin, uint32_t uEnd, uint32_t uThreadSlot)
{
  SRangeCallbackContext* pCtx = static_cast<SRangeCallbackContext*>(pUser);
  if (uThreadSlot >= pCtx->m_uMaxSlots)
  {
    pCtx->m_pInvalidSlot->store(true, std::memory_order_relaxed);
  }
  for (uint32_t i = uBegin; i < uEnd; ++i)
  {
    ++pCtx->m_pCounts[i];
    pCtx->m_pOutput[i] = ComputeElementValue(i);
  }
}

struct SBackPressureItem
{
  uint32_t m_uIndex = 0u;
  uint32_t* m_pCounts = nullptr;
  std::atomic<uint32_t>* m_pTotal = nullptr;
};

void BackPressureJob(void* pData, uint32_t /*uThreadSlot*/)
{
  SBackPressureItem* pItem = static_cast<SBackPressureItem*>(pData);
  ++pItem->m_pCounts[pItem->m_uIndex];
  pItem->m_pTotal->fetch_add(1u, std::memory_order_relaxed);
}

struct SNestedBackPressureContext
{
  CJobSystem* m_pJobSystem = nullptr;
  SBackPressureItem* m_pItems = nullptr;
  uint32_t m_uCount = 0u;
};

void NestedBackPressureParentJob(void* pData, uint32_t /*uThreadSlot*/)
{
  SNestedBackPressureContext* pCtx = static_cast<SNestedBackPressureContext*>(pData);
  SJobCounter oCounter;
  for (uint32_t i = 0u; i < pCtx->m_uCount; ++i)
  {
    pCtx->m_pJobSystem->Submit(&BackPressureJob, &pCtx->m_pItems[i], &oCounter);
  }
  pCtx->m_pJobSystem->Wait(oCounter);
}

struct SNestedParallelForJobContext
{
  CJobSystem* m_pJobSystem = nullptr;
  uint32_t m_uCount = 0u;
  uint32_t m_uBatchSize = 1u;
  uint32_t* m_pCounts = nullptr;
  uint64_t* m_pOutput = nullptr;
};

void RunNestedParallelForJob(void* pData, uint32_t /*uThreadSlot*/)
{
  SNestedParallelForJobContext* pCtx = static_cast<SNestedParallelForJobContext*>(pData);
  pCtx->m_pJobSystem->ParallelFor(
    pCtx->m_uCount,
    pCtx->m_uBatchSize,
    [pCtx](uint32_t uBegin, uint32_t uEnd)
    {
      for (uint32_t i = uBegin; i < uEnd; ++i)
      {
        ++pCtx->m_pCounts[i];
        pCtx->m_pOutput[i] = ComputeElementValue(i);
      }
    });
}

struct SDrainJobContext
{
  std::atomic<uint32_t>* m_pCounter = nullptr;
};

void DrainJob(void* pData, uint32_t /*uThreadSlot*/)
{
  SDrainJobContext* pCtx = static_cast<SDrainJobContext*>(pData);
  pCtx->m_pCounter->fetch_add(1u, std::memory_order_relaxed);
}

void VerifyParallelForCase(CJobSystem& oJobSystem, uint32_t uCount, uint32_t uBatchSize)
{
  std::vector<uint32_t> vctCounts2(uCount, 0u);
  std::vector<uint64_t> vctOutput2(uCount, 0u);
  std::atomic<uint32_t> uCallbackCalls2{0u};

  oJobSystem.ParallelFor(
    uCount,
    uBatchSize,
    [&vctCounts2, &vctOutput2, &uCallbackCalls2](uint32_t uBegin, uint32_t uEnd)
    {
      uCallbackCalls2.fetch_add(1u, std::memory_order_relaxed);
      for (uint32_t i = uBegin; i < uEnd; ++i)
      {
        ++vctCounts2[i];
        vctOutput2[i] = ComputeElementValue(i);
      }
    });

  if (uCount == 0u)
  {
    REQUIRE(uCallbackCalls2.load(std::memory_order_acquire) == 0u);
  }
  else
  {
    REQUIRE(uCallbackCalls2.load(std::memory_order_acquire) > 0u);
    for (uint32_t i = 0u; i < uCount; ++i)
    {
      REQUIRE(vctCounts2[i] == 1u);
      REQUIRE(vctOutput2[i] == ComputeElementValue(i));
    }
  }

  std::vector<uint32_t> vctCounts3(uCount, 0u);
  std::vector<uint64_t> vctOutput3(uCount, 0u);
  std::atomic<bool> bInvalidSlot3{false};
  std::atomic<uint32_t> uCallbackCalls3{0u};
  const uint32_t uSlotCount = oJobSystem.ThreadSlotCount();

  oJobSystem.ParallelFor(
    uCount,
    uBatchSize,
    [&vctCounts3, &vctOutput3, &bInvalidSlot3, &uCallbackCalls3, uSlotCount](
      uint32_t uBegin,
      uint32_t uEnd,
      uint32_t uThreadSlot)
    {
      uCallbackCalls3.fetch_add(1u, std::memory_order_relaxed);
      if (uThreadSlot >= uSlotCount)
      {
        bInvalidSlot3.store(true, std::memory_order_relaxed);
      }
      for (uint32_t i = uBegin; i < uEnd; ++i)
      {
        ++vctCounts3[i];
        vctOutput3[i] = ComputeElementValue(i);
      }
    });

  REQUIRE_FALSE(bInvalidSlot3.load(std::memory_order_acquire));
  if (uCount == 0u)
  {
    REQUIRE(uCallbackCalls3.load(std::memory_order_acquire) == 0u);
  }
  else
  {
    REQUIRE(uCallbackCalls3.load(std::memory_order_acquire) > 0u);
    for (uint32_t i = 0u; i < uCount; ++i)
    {
      REQUIRE(vctCounts3[i] == 1u);
      REQUIRE(vctOutput3[i] == ComputeElementValue(i));
    }
  }

  std::vector<uint32_t> vctCountsRange(uCount, 0u);
  std::vector<uint64_t> vctOutputRange(uCount, 0u);
  std::atomic<bool> bInvalidSlotRange{false};
  SRangeCallbackContext oRangeCtx{
    vctCountsRange.data(),
    vctOutputRange.data(),
    uSlotCount,
    &bInvalidSlotRange};

  oJobSystem.ParallelForRange(uCount, uBatchSize, &RangeCallback, &oRangeCtx);

  REQUIRE_FALSE(bInvalidSlotRange.load(std::memory_order_acquire));
  for (uint32_t i = 0u; i < uCount; ++i)
  {
    REQUIRE(vctCountsRange[i] == 1u);
    REQUIRE(vctOutputRange[i] == ComputeElementValue(i));
  }
}

} // namespace

TEST_CASE("CJobSystem single-threaded deterministic mode", "[jobs][F5-00a]")
{
  CJobSystem oJobSystem;
  REQUIRE_FALSE(oJobSystem.IsInitialized());
  REQUIRE(oJobSystem.IsSingleThreaded());
  REQUIRE(oJobSystem.WorkerCount() == 0u);
  REQUIRE(oJobSystem.ThreadSlotCount() == 1u);

  REQUIRE(oJobSystem.Init(0u));
  REQUIRE(oJobSystem.IsInitialized());
  REQUIRE(oJobSystem.IsSingleThreaded());
  REQUIRE(oJobSystem.WorkerCount() == 0u);
  REQUIRE(oJobSystem.ThreadSlotCount() == 1u);

  SECTION("Submit executes strictly FIFO inline on thread slot 0")
  {
    constexpr uint32_t kJobCount = 32u;
    std::vector<uint32_t> vctOrder;
    std::vector<uint32_t> vctSlots;
    vctOrder.reserve(kJobCount);
    vctSlots.reserve(kJobCount);

    std::vector<SOrderRecordContext> vctContexts(kJobCount);
    SJobCounter oCounter;

    for (uint32_t i = 0u; i < kJobCount; ++i)
    {
      vctContexts[i] = SOrderRecordContext{&vctOrder, &vctSlots, i};
      oJobSystem.Submit(&RecordOrderJob, &vctContexts[i], &oCounter);
      // Inline execution guarantees completion immediately after Submit().
      REQUIRE(oCounter.IsDone());
      REQUIRE(vctOrder.size() == i + 1u);
      REQUIRE(vctOrder[i] == i);
      REQUIRE(vctSlots[i] == 0u);
    }

    oJobSystem.Wait(oCounter);
    REQUIRE(oCounter.IsDone());
  }

  SECTION("Submit works with null counter")
  {
    std::atomic<uint32_t> uExecuted{0u};
    std::atomic<uint32_t> uLastSlot{99u};
    SNoCounterContext oCtx{&uExecuted, &uLastSlot};

    oJobSystem.Submit(&IncrementNoCounterJob, &oCtx, nullptr);
    REQUIRE(uExecuted.load(std::memory_order_acquire) == 1u);
    REQUIRE(uLastSlot.load(std::memory_order_acquire) == 0u);
  }

  SECTION("ParallelFor executes ascending batches sequentially on thread slot 0")
  {
    std::vector<std::pair<uint32_t, uint32_t>> vctBatches;
    std::vector<uint32_t> vctSlots;

    oJobSystem.ParallelFor(
      17u,
      5u,
      [&vctBatches, &vctSlots](uint32_t uBegin, uint32_t uEnd, uint32_t uThreadSlot)
      {
        vctBatches.emplace_back(uBegin, uEnd);
        vctSlots.push_back(uThreadSlot);
      });

    REQUIRE(vctBatches.size() == 4u);
    REQUIRE(vctBatches[0] == std::pair<uint32_t, uint32_t>{0u, 5u});
    REQUIRE(vctBatches[1] == std::pair<uint32_t, uint32_t>{5u, 10u});
    REQUIRE(vctBatches[2] == std::pair<uint32_t, uint32_t>{10u, 15u});
    REQUIRE(vctBatches[3] == std::pair<uint32_t, uint32_t>{15u, 17u});
    for (uint32_t uSlot : vctSlots)
    {
      REQUIRE(uSlot == 0u);
    }
  }

  oJobSystem.Shutdown();
  REQUIRE_FALSE(oJobSystem.IsInitialized());
}

TEST_CASE("CJobSystem ParallelFor and ParallelForRange edge cases and 100k array", "[jobs][F5-00a]")
{
  const uint32_t auWorkerConfigs[] = {0u, 1u, 4u};

  for (uint32_t uWorkers : auWorkerConfigs)
  {
    CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(uWorkers));
    REQUIRE(oJobSystem.WorkerCount() == uWorkers);
    REQUIRE(oJobSystem.ThreadSlotCount() == uWorkers + 1u);

    // Edge cases: empty, single, small, batchSize == 0 (clamped to 1),
    // batchSize > count, non-divisible sizes.
    VerifyParallelForCase(oJobSystem, 0u, 1u);
    VerifyParallelForCase(oJobSystem, 0u, 0u);
    VerifyParallelForCase(oJobSystem, 1u, 1u);
    VerifyParallelForCase(oJobSystem, 1u, 64u);
    VerifyParallelForCase(oJobSystem, 7u, 2u);
    VerifyParallelForCase(oJobSystem, 13u, 0u);
    VerifyParallelForCase(oJobSystem, 13u, 100u);
    VerifyParallelForCase(oJobSystem, 1003u, 17u);

    // F5-00a DoD: 100,000 elements with deterministic verification.
    VerifyParallelForCase(oJobSystem, 100000u, 256u);

    oJobSystem.Shutdown();
  }
}

TEST_CASE("CJobSystem nested fork-join with 10,000 jobs without deadlock", "[jobs][F5-00a]")
{
  const uint32_t auWorkerConfigs[] = {1u, 2u, 4u};
  constexpr uint32_t kParentCount = 100u;
  constexpr uint32_t kChildrenPerParent = 100u;
  constexpr uint32_t kTotalChildren = kParentCount * kChildrenPerParent; // 10,000 nested jobs
  constexpr uint64_t kExpectedSum =
    (static_cast<uint64_t>(kTotalChildren) * (static_cast<uint64_t>(kTotalChildren) + 1u)) / 2u;

  for (uint32_t uWorkers : auWorkerConfigs)
  {
    CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(uWorkers));

    std::vector<uint32_t> vctTouchCounts(kTotalChildren, 0u);
    std::vector<SChildJobContext> vctChildren(kTotalChildren);
    std::vector<SParentNestedContext> vctParents(kParentCount);
    std::atomic<uint64_t> uSum{0u};
    std::atomic<uint32_t> uParentsCompleted{0u};
    std::atomic<bool> bInvalidSlot{false};
    const uint32_t uMaxSlots = oJobSystem.ThreadSlotCount();

    for (uint32_t i = 0u; i < kTotalChildren; ++i)
    {
      vctChildren[i] = SChildJobContext{
        i,
        uMaxSlots,
        vctTouchCounts.data(),
        &uSum,
        &bInvalidSlot};
    }

    SJobCounter oRootCounter;
    for (uint32_t p = 0u; p < kParentCount; ++p)
    {
      vctParents[p] = SParentNestedContext{
        &oJobSystem,
        p,
        kChildrenPerParent,
        uMaxSlots,
        &vctChildren[p * kChildrenPerParent],
        &uParentsCompleted,
        &bInvalidSlot};
      oJobSystem.Submit(&ParentForkJoinJob, &vctParents[p], &oRootCounter);
    }

    oJobSystem.Wait(oRootCounter);

    REQUIRE(oRootCounter.IsDone());
    REQUIRE_FALSE(bInvalidSlot.load(std::memory_order_acquire));
    REQUIRE(uParentsCompleted.load(std::memory_order_acquire) == kParentCount);
    REQUIRE(uSum.load(std::memory_order_acquire) == kExpectedSum);
    for (uint32_t i = 0u; i < kTotalChildren; ++i)
    {
      REQUIRE(vctTouchCounts[i] == 1u);
    }

    oJobSystem.Shutdown();
  }
}

TEST_CASE("CJobSystem multi-level recursive fork-join tree", "[jobs][F5-00a]")
{
  const uint32_t auWorkerConfigs[] = {1u, 2u, 4u};
  constexpr uint32_t kElementCount = 8192u;
  constexpr uint64_t kExpectedSum =
    (static_cast<uint64_t>(kElementCount) * (static_cast<uint64_t>(kElementCount) + 1u)) / 2u;

  for (uint32_t uWorkers : auWorkerConfigs)
  {
    CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(uWorkers));

    STreeForkJoinContext oRoot{&oJobSystem, 0u, kElementCount, 16u, 0u};
    SJobCounter oCounter;
    oJobSystem.Submit(&TreeSumJob, &oRoot, &oCounter);
    oJobSystem.Wait(oCounter);

    REQUIRE(oCounter.IsDone());
    REQUIRE(oRoot.m_uResult == kExpectedSum);

    oJobSystem.Shutdown();
  }
}

TEST_CASE("CJobSystem nested ParallelFor inside jobs and inside ParallelFor", "[jobs][F5-00a]")
{
  const uint32_t auWorkerConfigs[] = {1u, 4u};

  for (uint32_t uWorkers : auWorkerConfigs)
  {
    CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(uWorkers));

    SECTION("ParallelFor called from inside submitted jobs")
    {
      constexpr uint32_t kJobCount = 8u;
      constexpr uint32_t kItemsPerJob = 1024u;
      std::vector<uint32_t> vctCounts(kJobCount * kItemsPerJob, 0u);
      std::vector<uint64_t> vctOutput(kJobCount * kItemsPerJob, 0u);
      std::vector<SNestedParallelForJobContext> vctContexts(kJobCount);

      SJobCounter oCounter;
      for (uint32_t j = 0u; j < kJobCount; ++j)
      {
        vctContexts[j] = SNestedParallelForJobContext{
          &oJobSystem,
          kItemsPerJob,
          32u,
          &vctCounts[j * kItemsPerJob],
          &vctOutput[j * kItemsPerJob]};
        oJobSystem.Submit(&RunNestedParallelForJob, &vctContexts[j], &oCounter);
      }
      oJobSystem.Wait(oCounter);

      for (uint32_t j = 0u; j < kJobCount; ++j)
      {
        for (uint32_t i = 0u; i < kItemsPerJob; ++i)
        {
          const uint32_t uIdx = j * kItemsPerJob + i;
          REQUIRE(vctCounts[uIdx] == 1u);
          REQUIRE(vctOutput[uIdx] == ComputeElementValue(i));
        }
      }
    }

    SECTION("ParallelFor nested inside another ParallelFor")
    {
      constexpr uint32_t kRows = 64u;
      constexpr uint32_t kCols = 128u;
      std::vector<uint32_t> vctCounts(kRows * kCols, 0u);
      std::vector<uint64_t> vctOutput(kRows * kCols, 0u);

      oJobSystem.ParallelFor(
        kRows,
        4u,
        [&oJobSystem, &vctCounts, &vctOutput](uint32_t uRowBegin, uint32_t uRowEnd)
        {
          for (uint32_t uRow = uRowBegin; uRow < uRowEnd; ++uRow)
          {
            oJobSystem.ParallelFor(
              kCols,
              16u,
              [uRow, &vctCounts, &vctOutput](uint32_t uColBegin, uint32_t uColEnd)
              {
                for (uint32_t uCol = uColBegin; uCol < uColEnd; ++uCol)
                {
                  const uint32_t uFlat = uRow * kCols + uCol;
                  ++vctCounts[uFlat];
                  vctOutput[uFlat] = ComputeElementValue(uFlat);
                }
              });
          }
        });

      for (uint32_t i = 0u; i < kRows * kCols; ++i)
      {
        REQUIRE(vctCounts[i] == 1u);
        REQUIRE(vctOutput[i] == ComputeElementValue(i));
      }
    }

    oJobSystem.Shutdown();
  }
}

TEST_CASE("CJobSystem queue full back-pressure executes inline without loss", "[jobs][F5-00a]")
{
  constexpr uint32_t kOverCapacityCount = CJobSystem::kQueueCapacity + 1536u;

  SECTION("Over-capacity burst from main thread")
  {
    CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(2u));

    std::vector<uint32_t> vctCounts(kOverCapacityCount, 0u);
    std::vector<SBackPressureItem> vctItems(kOverCapacityCount);
    std::atomic<uint32_t> uTotal{0u};

    SJobCounter oCounter;
    for (uint32_t i = 0u; i < kOverCapacityCount; ++i)
    {
      vctItems[i] = SBackPressureItem{i, vctCounts.data(), &uTotal};
      oJobSystem.Submit(&BackPressureJob, &vctItems[i], &oCounter);
    }
    oJobSystem.Wait(oCounter);

    REQUIRE(oCounter.IsDone());
    REQUIRE(uTotal.load(std::memory_order_acquire) == kOverCapacityCount);
    for (uint32_t i = 0u; i < kOverCapacityCount; ++i)
    {
      REQUIRE(vctCounts[i] == 1u);
    }

    oJobSystem.Shutdown();
  }

  SECTION("Over-capacity burst from worker jobs")
  {
    CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(1u));

    std::vector<uint32_t> vctCounts(kOverCapacityCount, 0u);
    std::vector<SBackPressureItem> vctItems(kOverCapacityCount);
    std::atomic<uint32_t> uTotal{0u};
    for (uint32_t i = 0u; i < kOverCapacityCount; ++i)
    {
      vctItems[i] = SBackPressureItem{i, vctCounts.data(), &uTotal};
    }

    SNestedBackPressureContext oParentCtx{&oJobSystem, vctItems.data(), kOverCapacityCount};
    SJobCounter oParentCounter;
    oJobSystem.Submit(&NestedBackPressureParentJob, &oParentCtx, &oParentCounter);
    oJobSystem.Wait(oParentCounter);

    REQUIRE(oParentCounter.IsDone());
    REQUIRE(uTotal.load(std::memory_order_acquire) == kOverCapacityCount);
    for (uint32_t i = 0u; i < kOverCapacityCount; ++i)
    {
      REQUIRE(vctCounts[i] == 1u);
    }

    oJobSystem.Shutdown();
  }
}

TEST_CASE("CJobSystem Init/Shutdown lifecycle, idempotency, and queue drain", "[jobs][F5-00a]")
{
  const uint32_t uHw = std::thread::hardware_concurrency();
  const uint32_t uExpectedDefault = uHw > 1u ? uHw - 1u : 0u;
  REQUIRE(CJobSystem::DefaultWorkerCount() == uExpectedDefault);

  SECTION("Multiple Init/Shutdown cycles and double Init rejection")
  {
    CJobSystem oJobSystem;
    // Shutdown before Init is a safe no-op.
    oJobSystem.Shutdown();
    REQUIRE_FALSE(oJobSystem.IsInitialized());

    const uint32_t auCycles[] = {0u, 1u, 2u, 4u, 0u, 2u};
    for (uint32_t uWorkers : auCycles)
    {
      REQUIRE(oJobSystem.Init(uWorkers));
      REQUIRE(oJobSystem.IsInitialized());
      REQUIRE(oJobSystem.WorkerCount() == uWorkers);
      REQUIRE(oJobSystem.IsSingleThreaded() == (uWorkers == 0u));
      REQUIRE(oJobSystem.ThreadSlotCount() == uWorkers + 1u);

      // Double Init must fail and preserve current configuration.
      REQUIRE_FALSE(oJobSystem.Init(uWorkers + 1u));
      REQUIRE(oJobSystem.IsInitialized());
      REQUIRE(oJobSystem.WorkerCount() == uWorkers);

      VerifyParallelForCase(oJobSystem, 512u, 32u);

      oJobSystem.Shutdown();
      REQUIRE_FALSE(oJobSystem.IsInitialized());
      REQUIRE(oJobSystem.WorkerCount() == 0u);

      // Idempotent second Shutdown.
      oJobSystem.Shutdown();
      REQUIRE_FALSE(oJobSystem.IsInitialized());
    }
  }

  SECTION("Shutdown drains pending queued jobs so counters resolve")
  {
    constexpr uint32_t kPendingJobs = 1024u;
    std::atomic<uint32_t> uExecuted{0u};
    SDrainJobContext oCtx{&uExecuted};
    SJobCounter oCounter;

    CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(2u));

    for (uint32_t i = 0u; i < kPendingJobs; ++i)
    {
      oJobSystem.Submit(&DrainJob, &oCtx, &oCounter);
    }

    // Do not call Wait(); Shutdown() must drain all remaining queued jobs.
    oJobSystem.Shutdown();

    REQUIRE(oCounter.IsDone());
    REQUIRE(uExecuted.load(std::memory_order_acquire) == kPendingJobs);
  }
}

TEST_CASE("CJobSystem high-concurrency mixed stress across rounds", "[jobs][F5-00a]")
{
  CJobSystem oJobSystem;
  REQUIRE(oJobSystem.Init(4u));

  constexpr uint32_t kRounds = 16u;
  constexpr uint32_t kParallelCount = 16384u;
  constexpr uint32_t kTreeCount = 1024u;
  constexpr uint64_t kExpectedTreeSum =
    (static_cast<uint64_t>(kTreeCount) * (static_cast<uint64_t>(kTreeCount) + 1u)) / 2u;

  std::vector<uint32_t> vctCounts(kParallelCount, 0u);
  std::vector<uint64_t> vctOutput(kParallelCount, 0u);

  for (uint32_t uRound = 0u; uRound < kRounds; ++uRound)
  {
    std::fill(vctCounts.begin(), vctCounts.end(), 0u);
    std::fill(vctOutput.begin(), vctOutput.end(), 0u);

    // 1. Concurrent tree fork-join jobs launched alongside ParallelFor.
    STreeForkJoinContext oTreeA{&oJobSystem, 0u, kTreeCount, 8u, 0u};
    STreeForkJoinContext oTreeB{&oJobSystem, 0u, kTreeCount, 16u, 0u};
    SJobCounter oTreeCounter;
    oJobSystem.Submit(&TreeSumJob, &oTreeA, &oTreeCounter);
    oJobSystem.Submit(&TreeSumJob, &oTreeB, &oTreeCounter);

    // 2. ParallelFor running concurrently with the tree jobs.
    std::atomic<bool> bInvalidSlot{false};
    const uint32_t uSlotCount = oJobSystem.ThreadSlotCount();
    oJobSystem.ParallelFor(
      kParallelCount,
      64u,
      [&vctCounts, &vctOutput, &bInvalidSlot, uSlotCount](
        uint32_t uBegin,
        uint32_t uEnd,
        uint32_t uThreadSlot)
      {
        if (uThreadSlot >= uSlotCount)
        {
          bInvalidSlot.store(true, std::memory_order_relaxed);
        }
        for (uint32_t i = uBegin; i < uEnd; ++i)
        {
          ++vctCounts[i];
          vctOutput[i] = ComputeElementValue(i);
        }
      });

    oJobSystem.Wait(oTreeCounter);

    REQUIRE(oTreeCounter.IsDone());
    REQUIRE_FALSE(bInvalidSlot.load(std::memory_order_acquire));
    REQUIRE(oTreeA.m_uResult == kExpectedTreeSum);
    REQUIRE(oTreeB.m_uResult == kExpectedTreeSum);
    for (uint32_t i = 0u; i < kParallelCount; ++i)
    {
      REQUIRE(vctCounts[i] == 1u);
      REQUIRE(vctOutput[i] == ComputeElementValue(i));
    }
  }

  oJobSystem.Shutdown();
}
