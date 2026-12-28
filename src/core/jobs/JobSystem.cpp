#include "core/jobs/JobSystem.h"

#include <algorithm>

namespace core::jobs
{

namespace
{
// Thread identity: which system/slot the current thread belongs to. Workers set it once.
thread_local const CJobSystem* t_pOwner = nullptr;
thread_local uint32_t t_uSlot = 0u;

constexpr uint32_t kSpinsBeforeSleep = 64u;
} // namespace

// ---------------------------------------------------------------------------------------
// CJobQueue
// ---------------------------------------------------------------------------------------

void CJobQueue::Init(uint32_t uCapacity)
{
  m_apCells = std::make_unique<SCell[]>(uCapacity);
  m_uMask = static_cast<size_t>(uCapacity) - 1u;
  for (size_t i = 0u; i < uCapacity; ++i)
  {
    m_apCells[i].m_uSequence.store(i, std::memory_order_relaxed);
  }
  m_uEnqueuePos.store(0u, std::memory_order_relaxed);
  m_uDequeuePos.store(0u, std::memory_order_relaxed);
}

bool CJobQueue::TryPush(const SJob& oJob) noexcept
{
  size_t uPos = m_uEnqueuePos.load(std::memory_order_relaxed);
  SCell* pCell = nullptr;
  for (;;)
  {
    pCell = &m_apCells[uPos & m_uMask];
    const size_t uSeq = pCell->m_uSequence.load(std::memory_order_acquire);
    const intptr_t iDiff = static_cast<intptr_t>(uSeq) - static_cast<intptr_t>(uPos);
    if (iDiff == 0)
    {
      if (m_uEnqueuePos.compare_exchange_weak(uPos, uPos + 1u, std::memory_order_relaxed))
      {
        break;
      }
    }
    else if (iDiff < 0)
    {
      return false; // full
    }
    else
    {
      uPos = m_uEnqueuePos.load(std::memory_order_relaxed);
    }
  }
  pCell->m_oJob = oJob;
  // Release: publishes m_oJob to the consumer that acquires this sequence value.
  pCell->m_uSequence.store(uPos + 1u, std::memory_order_release);
  return true;
}

bool CJobQueue::TryPop(SJob& oJob) noexcept
{
  size_t uPos = m_uDequeuePos.load(std::memory_order_relaxed);
  SCell* pCell = nullptr;
  for (;;)
  {
    pCell = &m_apCells[uPos & m_uMask];
    const size_t uSeq = pCell->m_uSequence.load(std::memory_order_acquire);
    const intptr_t iDiff = static_cast<intptr_t>(uSeq) - static_cast<intptr_t>(uPos + 1u);
    if (iDiff == 0)
    {
      if (m_uDequeuePos.compare_exchange_weak(uPos, uPos + 1u, std::memory_order_relaxed))
      {
        break;
      }
    }
    else if (iDiff < 0)
    {
      return false; // empty
    }
    else
    {
      uPos = m_uDequeuePos.load(std::memory_order_relaxed);
    }
  }
  oJob = pCell->m_oJob;
  // Release: hands the slot back to producers of the next lap (after our read of m_oJob).
  pCell->m_uSequence.store(uPos + m_uMask + 1u, std::memory_order_release);
  return true;
}

// ---------------------------------------------------------------------------------------
// CJobSystem
// ---------------------------------------------------------------------------------------

CJobSystem::~CJobSystem()
{
  Shutdown();
}

uint32_t CJobSystem::DefaultWorkerCount() noexcept
{
  const uint32_t uHw = std::thread::hardware_concurrency();
  return uHw > 1u ? uHw - 1u : 0u;
}

bool CJobSystem::Init(uint32_t uWorkerCount)
{
  if (m_bInitialized)
  {
    return false;
  }
  m_uWorkerCount = uWorkerCount;
  m_bStop.store(false, std::memory_order_relaxed);
  m_uWakeEpoch.store(0u, std::memory_order_relaxed);
  m_uSleepers.store(0u, std::memory_order_relaxed);

  if (uWorkerCount > 0u)
  {
    m_aQueues = std::make_unique<CJobQueue[]>(uWorkerCount + 1u);
    for (uint32_t i = 0u; i <= uWorkerCount; ++i)
    {
      m_aQueues[i].Init(kQueueCapacity);
    }
    m_aWorkers = std::make_unique<std::thread[]>(uWorkerCount);
    m_bInitialized = true;
    for (uint32_t i = 0u; i < uWorkerCount; ++i)
    {
      m_aWorkers[i] = std::thread(&CJobSystem::WorkerMain, this, i);
    }
  }
  else
  {
    m_bInitialized = true;
  }
  return true;
}

void CJobSystem::Shutdown()
{
  if (!m_bInitialized)
  {
    return;
  }
  if (m_uWorkerCount > 0u)
  {
    // seq_cst pairs with the sleeper protocol in WorkerMain: no worker can miss the stop.
    m_bStop.store(true, std::memory_order_seq_cst);
    WakeWorkers(true);
    for (uint32_t i = 0u; i < m_uWorkerCount; ++i)
    {
      if (m_aWorkers[i].joinable())
      {
        m_aWorkers[i].join();
      }
    }
    // Workers are gone: resolve whatever is still queued so no counter is left pending.
    while (TryRunOne(0u))
    {
    }
    m_aWorkers.reset();
    m_aQueues.reset();
  }
  m_uWorkerCount = 0u;
  m_bInitialized = false;
}

uint32_t CJobSystem::CurrentThreadSlot() const noexcept
{
  return t_pOwner == this ? t_uSlot : 0u;
}

void CJobSystem::RunJob(const SJob& oJob, uint32_t uThreadSlot) noexcept
{
  oJob.m_pfnFunc(oJob.m_pData, uThreadSlot);
  if (oJob.m_pCounter != nullptr)
  {
    // acq_rel: releases the job's writes to the waiter's acquire load in Wait()/IsDone().
    // Must be the last access to the job's memory and to the counter.
    oJob.m_pCounter->m_iPending.fetch_sub(1, std::memory_order_acq_rel);
  }
}

void CJobSystem::Submit(JobFunc pfnFunc, void* pData, SJobCounter* pCounter) noexcept
{
  if (pCounter != nullptr)
  {
    // Relaxed is enough: the submitter itself (or its parent job, still pending) keeps the
    // counter above zero until this job is visible; Wait() is ordered after Submit().
    pCounter->m_iPending.fetch_add(1, std::memory_order_relaxed);
  }
  const SJob oJob{pfnFunc, pData, pCounter};
  const uint32_t uSlot = CurrentThreadSlot();

  if (m_uWorkerCount == 0u)
  {
    RunJob(oJob, uSlot); // deterministic inline mode
    return;
  }
  if (!m_aQueues[uSlot].TryPush(oJob))
  {
    RunJob(oJob, uSlot); // queue full: run inline (back-pressure, never blocks or allocates)
    return;
  }
  WakeWorkers(false);
}

void CJobSystem::WakeWorkers(bool bAll) noexcept
{
  // seq_cst RMW + seq_cst load form a Dekker pair with the sleeper side: either we see the
  // sleeper (and notify) or the sleeper sees the new epoch/job and does not block.
  m_uWakeEpoch.fetch_add(1u, std::memory_order_seq_cst);
  if (m_uSleepers.load(std::memory_order_seq_cst) > 0u)
  {
    if (bAll)
    {
      m_uWakeEpoch.notify_all();
    }
    else
    {
      m_uWakeEpoch.notify_one();
    }
  }
}

bool CJobSystem::TryRunOne(uint32_t uThreadSlot) noexcept
{
  const uint32_t uQueues = m_uWorkerCount + 1u;
  SJob oJob;
  // Own queue first (cache locality), then steal round-robin.
  for (uint32_t i = 0u; i < uQueues; ++i)
  {
    const uint32_t uIdx = (uThreadSlot + i) % uQueues;
    if (m_aQueues[uIdx].TryPop(oJob))
    {
      RunJob(oJob, uThreadSlot);
      return true;
    }
  }
  return false;
}

void CJobSystem::Wait(SJobCounter& oCounter) noexcept
{
  if (m_uWorkerCount == 0u)
  {
    return; // inline mode: everything already ran
  }
  const uint32_t uSlot = CurrentThreadSlot();
  while (oCounter.m_iPending.load(std::memory_order_acquire) > 0)
  {
    if (!TryRunOne(uSlot))
    {
      // Nothing to steal: pending jobs are running on other threads. Yield, never block,
      // so the waiter can pick up work spawned by those jobs.
      std::this_thread::yield();
    }
  }
}

void CJobSystem::WorkerMain(uint32_t uWorkerIndex)
{
  const uint32_t uSlot = uWorkerIndex + 1u;
  t_pOwner = this;
  t_uSlot = uSlot;

  uint32_t uSpins = 0u;
  for (;;)
  {
    if (TryRunOne(uSlot))
    {
      uSpins = 0u;
      continue;
    }
    if (m_bStop.load(std::memory_order_seq_cst))
    {
      break;
    }
    if (++uSpins < kSpinsBeforeSleep)
    {
      std::this_thread::yield();
      continue;
    }

    // Sleep protocol: announce, re-check for work, then wait on the epoch we observed.
    const uint32_t uEpoch = m_uWakeEpoch.load(std::memory_order_seq_cst);
    m_uSleepers.fetch_add(1u, std::memory_order_seq_cst);
    if (TryRunOne(uSlot))
    {
      m_uSleepers.fetch_sub(1u, std::memory_order_seq_cst);
      uSpins = 0u;
      continue;
    }
    if (!m_bStop.load(std::memory_order_seq_cst))
    {
      m_uWakeEpoch.wait(uEpoch, std::memory_order_seq_cst); // returns at once if epoch moved
    }
    m_uSleepers.fetch_sub(1u, std::memory_order_seq_cst);
    uSpins = 0u;
  }
  t_pOwner = nullptr;
  t_uSlot = 0u;
}

// ---------------------------------------------------------------------------------------
// ParallelFor
// ---------------------------------------------------------------------------------------

struct CJobSystem::SParallelForContext
{
  RangeFunc m_pfnRange = nullptr;
  void* m_pUser = nullptr;
  uint64_t m_uCount = 0u;
  uint64_t m_uBatchSize = 1u;
  alignas(kCacheLineSize) std::atomic<uint64_t> m_uNext{0u};
};

void CJobSystem::ParallelForPull(void* pData, uint32_t uThreadSlot)
{
  SParallelForContext& oCtx = *static_cast<SParallelForContext*>(pData);
  for (;;)
  {
    // Relaxed: only hands out disjoint ranges; data visibility comes from the counter.
    const uint64_t uBegin = oCtx.m_uNext.fetch_add(oCtx.m_uBatchSize, std::memory_order_relaxed);
    if (uBegin >= oCtx.m_uCount)
    {
      break;
    }
    const uint64_t uEnd = std::min(uBegin + oCtx.m_uBatchSize, oCtx.m_uCount);
    oCtx.m_pfnRange(oCtx.m_pUser, static_cast<uint32_t>(uBegin), static_cast<uint32_t>(uEnd), uThreadSlot);
  }
}

void CJobSystem::ParallelForRange(uint32_t uCount, uint32_t uBatchSize, RangeFunc pfnRange, void* pUser) noexcept
{
  if (uCount == 0u)
  {
    return;
  }
  const uint32_t uBatch = std::max(uBatchSize, 1u);
  const uint32_t uBatches = static_cast<uint32_t>((static_cast<uint64_t>(uCount) + uBatch - 1u) / uBatch);
  const uint32_t uSlot = CurrentThreadSlot();

  if (m_uWorkerCount == 0u || uBatches == 1u)
  {
    // Deterministic sequential path: ascending batches.
    for (uint32_t uBegin = 0u; uBegin < uCount;)
    {
      const uint32_t uEnd = static_cast<uint32_t>(std::min<uint64_t>(static_cast<uint64_t>(uBegin) + uBatch, uCount));
      pfnRange(pUser, uBegin, uEnd, uSlot);
      uBegin = uEnd;
    }
    return;
  }

  SParallelForContext oCtx;
  oCtx.m_pfnRange = pfnRange;
  oCtx.m_pUser = pUser;
  oCtx.m_uCount = uCount;
  oCtx.m_uBatchSize = uBatch;

  // Context and counter live on this stack frame; Wait() below keeps them alive until every
  // puller has finished (the counter decrement is the pullers' last access).
  SJobCounter oCounter;
  const uint32_t uHelpers = std::min(uBatches - 1u, m_uWorkerCount);
  for (uint32_t i = 0u; i < uHelpers; ++i)
  {
    Submit(&CJobSystem::ParallelForPull, &oCtx, &oCounter);
  }
  ParallelForPull(&oCtx, uSlot); // the caller participates
  Wait(oCounter);
}

} // namespace core::jobs
