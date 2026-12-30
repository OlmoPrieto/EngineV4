#include "core/jobs/JobSystem.h"

#include <algorithm>
#include <chrono>

namespace core::jobs
{

namespace
{
// Thread identity: which system/slot the current thread belongs to. Workers set it once.
thread_local const CJobSystem* t_pOwner = nullptr;
thread_local uint32_t t_uSlot = 0u;

constexpr uint32_t kSpinsBeforeSleep = 64u;

uint64_t SteadyNowNs() noexcept
{
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
}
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
  m_aSlotStats = std::make_unique<SSlotStats[]>(uWorkerCount + 1u);
  m_uLastSampleTimeNs = SteadyNowNs();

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
  m_aSlotStats.reset();
  m_uWorkerCount = 0u;
  m_uLastSampleTimeNs = 0u;
  m_bInitialized = false;
}

uint32_t CJobSystem::CurrentThreadSlot() const noexcept
{
  return t_pOwner == this ? t_uSlot : 0u;
}

void CJobSystem::RunJob(const SJob& oJob, uint32_t uThreadSlot) noexcept
{
  SSlotStats* pStats = (m_aSlotStats && uThreadSlot <= m_uWorkerCount) ? &m_aSlotStats[uThreadSlot] : nullptr;
  uint64_t uStartNs = 0u;
  if (pStats != nullptr)
  {
    pStats->m_uIsBusy.store(1u, std::memory_order_relaxed);
    uStartNs = SteadyNowNs();
  }

  oJob.m_pfnFunc(oJob.m_pData, uThreadSlot);

  if (pStats != nullptr)
  {
    const uint64_t uEndNs = SteadyNowNs();
    const uint64_t uElapsedNs = (uEndNs >= uStartNs) ? (uEndNs - uStartNs) : 0u;
    pStats->m_uBusyTimeNs.fetch_add(uElapsedNs, std::memory_order_relaxed);
    pStats->m_uJobsExecuted.fetch_add(1u, std::memory_order_relaxed);
    pStats->m_uIsBusy.store(0u, std::memory_order_relaxed);
  }

  if (oJob.m_pCounter != nullptr)
  {
    // acq_rel: releases the job's writes (and stats updates) to the waiter's acquire load in Wait()/IsDone().
    // Must be the last access to the job's memory and to the counter.
    oJob.m_pCounter->m_iPending.fetch_sub(1, std::memory_order_acq_rel);
  }
}

void CJobSystem::SampleAndResetMetrics(SJobSystemMetrics& _rOutMetrics) noexcept
{
  const uint64_t uNowNs = SteadyNowNs();
  const uint64_t uWindowNs = (uNowNs > m_uLastSampleTimeNs) ? (uNowNs - m_uLastSampleTimeNs) : 0u;
  m_uLastSampleTimeNs = uNowNs;

  _rOutMetrics.m_uWorkerCount = m_uWorkerCount;
  _rOutMetrics.m_uActiveWorkerCount = 0u;
  _rOutMetrics.m_uTotalJobsExecuted = 0u;
  _rOutMetrics.m_uMainThreadJobsExecuted = 0u;
  _rOutMetrics.m_fSampleWindowMs = static_cast<float>(static_cast<double>(uWindowNs) * 1e-6);
  _rOutMetrics.m_fAverageOccupancyPercent = 0.0f;

  if (!m_bInitialized || !m_aSlotStats)
  {
    _rOutMetrics.m_vctWorkers.clear();
    return;
  }

  // Slot 0: external/main thread.
  const uint64_t uMainJobs = m_aSlotStats[0].m_uJobsExecuted.exchange(0u, std::memory_order_relaxed);
  (void)m_aSlotStats[0].m_uBusyTimeNs.exchange(0u, std::memory_order_relaxed);
  _rOutMetrics.m_uMainThreadJobsExecuted = uMainJobs;
  _rOutMetrics.m_uTotalJobsExecuted = uMainJobs;

  _rOutMetrics.m_vctWorkers.resize(m_uWorkerCount);
  double dOccupancySum = 0.0;
  for (uint32_t uWorker = 0u; uWorker < m_uWorkerCount; ++uWorker)
  {
    SSlotStats& oStats = m_aSlotStats[uWorker + 1u];
    const uint64_t uBusyNs = oStats.m_uBusyTimeNs.exchange(0u, std::memory_order_relaxed);
    const uint64_t uJobs = oStats.m_uJobsExecuted.exchange(0u, std::memory_order_relaxed);
    const bool bBusy = (oStats.m_uIsBusy.load(std::memory_order_relaxed) != 0u);

    float fOccupancy = 0.0f;
    if (uWindowNs > 0u)
    {
      const double dPct = (static_cast<double>(uBusyNs) / static_cast<double>(uWindowNs)) * 100.0;
      fOccupancy = static_cast<float>(std::clamp(dPct, 0.0, 100.0));
    }

    SWorkerMetrics& oOut = _rOutMetrics.m_vctWorkers[uWorker];
    oOut.m_uWorkerIndex = uWorker;
    oOut.m_uJobsExecuted = uJobs;
    oOut.m_fBusyTimeMs = static_cast<float>(static_cast<double>(uBusyNs) * 1e-6);
    oOut.m_fOccupancyPercent = fOccupancy;
    oOut.m_bCurrentlyBusy = bBusy;

    _rOutMetrics.m_uTotalJobsExecuted += uJobs;
    if (uJobs > 0u || bBusy)
    {
      ++_rOutMetrics.m_uActiveWorkerCount;
    }
    dOccupancySum += static_cast<double>(fOccupancy);
  }

  if (m_uWorkerCount > 0u)
  {
    _rOutMetrics.m_fAverageOccupancyPercent =
        static_cast<float>(dOccupancySum / static_cast<double>(m_uWorkerCount));
  }
}

SJobSystemMetrics CJobSystem::SampleAndResetMetrics() noexcept
{
  SJobSystemMetrics oMetrics;
  SampleAndResetMetrics(oMetrics);
  return oMetrics;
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
    SSlotStats* pStats = (m_aSlotStats && uSlot <= m_uWorkerCount) ? &m_aSlotStats[uSlot] : nullptr;
    uint64_t uStartNs = 0u;
    if (pStats != nullptr)
    {
      pStats->m_uIsBusy.store(1u, std::memory_order_relaxed);
      uStartNs = SteadyNowNs();
    }
    for (uint32_t uBegin = 0u; uBegin < uCount;)
    {
      const uint32_t uEnd = static_cast<uint32_t>(std::min<uint64_t>(static_cast<uint64_t>(uBegin) + uBatch, uCount));
      pfnRange(pUser, uBegin, uEnd, uSlot);
      uBegin = uEnd;
    }
    if (pStats != nullptr)
    {
      const uint64_t uEndNs = SteadyNowNs();
      const uint64_t uElapsedNs = (uEndNs >= uStartNs) ? (uEndNs - uStartNs) : 0u;
      pStats->m_uBusyTimeNs.fetch_add(uElapsedNs, std::memory_order_relaxed);
      pStats->m_uJobsExecuted.fetch_add(uBatches, std::memory_order_relaxed);
      pStats->m_uIsBusy.store(0u, std::memory_order_relaxed);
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
