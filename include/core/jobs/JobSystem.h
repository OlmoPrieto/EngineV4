#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <type_traits>
#include <vector>

namespace core::jobs
{

constexpr size_t kCacheLineSize = 64u;

// Job entry point. pData is owned by the submitter and must outlive the job (typically
// guaranteed by waiting on the SJobCounter). uThreadSlot: 0 = non-worker (external) thread,
// 1..workerCount = worker thread index + 1. Useful for per-thread scratch / command buffers.
using JobFunc = void (*)(void* pData, uint32_t uThreadSlot);

// Range callback used by ParallelFor: processes [uBegin, uEnd).
using RangeFunc = void (*)(void* pUser, uint32_t uBegin, uint32_t uEnd, uint32_t uThreadSlot);

// Fork-join counter. Number of jobs submitted against it that have not finished yet.
// Lives on the caller's stack (or anywhere that outlives Wait()). Own cache line to avoid
// false sharing with neighbouring data.
struct alignas(kCacheLineSize) SJobCounter
{
  std::atomic<int32_t> m_iPending{0};

  bool IsDone() const noexcept
  {
    return m_iPending.load(std::memory_order_acquire) == 0;
  }
};

struct SJob
{
  JobFunc m_pfnFunc = nullptr;
  void* m_pData = nullptr;
  SJobCounter* m_pCounter = nullptr;
};

// Per-worker execution & occupancy snapshot sampled over a frame/window (F5-03c).
struct SWorkerMetrics
{
  uint32_t m_uWorkerIndex = 0u;
  uint64_t m_uJobsExecuted = 0u;
  float m_fBusyTimeMs = 0.0f;
  float m_fOccupancyPercent = 0.0f;
  bool m_bCurrentlyBusy = false;
};

// Aggregated CJobSystem telemetry snapshot sampled over a frame/window (F5-03c).
struct SJobSystemMetrics
{
  uint32_t m_uWorkerCount = 0u;
  uint32_t m_uActiveWorkerCount = 0u;
  uint64_t m_uTotalJobsExecuted = 0u;
  uint64_t m_uMainThreadJobsExecuted = 0u;
  float m_fSampleWindowMs = 0.0f;
  float m_fAverageOccupancyPercent = 0.0f;
  std::vector<SWorkerMetrics> m_vctWorkers;
};

// Fixed-capacity bounded MPMC ring (Vyukov). Every slot carries its own sequence number:
// producers publish with release, consumers read with acquire. Head/tail on separate cache
// lines; slots are cache-line sized. Storage is allocated once in Init (no hot-path allocs).
class CJobQueue
{
public:
  CJobQueue() = default;
  CJobQueue(const CJobQueue&) = delete;
  CJobQueue& operator=(const CJobQueue&) = delete;

  // uCapacity must be a power of two (>= 2). Not thread-safe; call before sharing.
  void Init(uint32_t uCapacity);

  // Returns false when the queue is full.
  bool TryPush(const SJob& oJob) noexcept;
  // Returns false when the queue is empty.
  bool TryPop(SJob& oJob) noexcept;

private:
  struct alignas(kCacheLineSize) SCell
  {
    std::atomic<size_t> m_uSequence;
    SJob m_oJob;
  };

  std::unique_ptr<SCell[]> m_apCells;
  size_t m_uMask = 0u;
  alignas(kCacheLineSize) std::atomic<size_t> m_uEnqueuePos{0u};
  alignas(kCacheLineSize) std::atomic<size_t> m_uDequeuePos{0u};
};

// Fork-join job system with a pool of worker threads.
//
// - workerCount == 0 => deterministic single-thread mode: Submit() runs the job inline,
//   ParallelFor() iterates batches in ascending order on the calling thread.
// - Otherwise one queue per thread slot (slot 0 = external threads, slot i = worker i-1);
//   a thread pushes to its own queue and everybody may pop from every queue (stealing).
// - Wait() helps draining jobs while the counter is pending, so nested fork-join never
//   deadlocks regardless of worker count. A full queue degrades to inline execution.
// - Submit/ParallelFor/Wait may be called from any thread (including jobs).
//   Init/Shutdown must be called from a single controlling thread with no jobs in flight.
class CJobSystem
{
public:
  static constexpr uint32_t kQueueCapacity = 4096u; // per thread slot, power of two

  CJobSystem() = default;
  ~CJobSystem();
  CJobSystem(const CJobSystem&) = delete;
  CJobSystem& operator=(const CJobSystem&) = delete;

  // Suggested worker count: hardware_concurrency() - 1 (main thread participates via Wait).
  static uint32_t DefaultWorkerCount() noexcept;

  // Returns false if already initialised. Spawns uWorkerCount threads.
  bool Init(uint32_t uWorkerCount);
  // Stops and joins workers; jobs still queued are executed by the calling thread so
  // every counter resolves. Idempotent.
  void Shutdown();

  bool IsInitialized() const noexcept { return m_bInitialized; }
  bool IsSingleThreaded() const noexcept { return m_uWorkerCount == 0u; }
  uint32_t WorkerCount() const noexcept { return m_uWorkerCount; }
  // Number of distinct thread slots a job may observe (workers + external).
  uint32_t ThreadSlotCount() const noexcept { return m_uWorkerCount + 1u; }

  // Samples per-worker busy time, job counts, and occupancy percentage since the previous sample
  // (or Init()), resetting the accumulated counters for the next window. Reuses _rOutMetrics.m_vctWorkers
  // capacity to avoid per-frame allocations in steady state.
  void SampleAndResetMetrics(SJobSystemMetrics& _rOutMetrics) noexcept;
  [[nodiscard]] SJobSystemMetrics SampleAndResetMetrics() noexcept;

  // Enqueue a job. pCounter (optional) is incremented now and decremented after the job ran.
  void Submit(JobFunc pfnFunc, void* pData, SJobCounter* pCounter) noexcept;

  // Block until pCounter reaches zero, executing queued jobs meanwhile.
  void Wait(SJobCounter& oCounter) noexcept;

  // Splits [0, uCount) into batches of uBatchSize and runs pfnRange on them concurrently.
  // Returns when all batches are done. Batches are handed out dynamically.
  void ParallelForRange(uint32_t uCount, uint32_t uBatchSize, RangeFunc pfnRange, void* pUser) noexcept;

  // Convenience: fn(uint32_t uBegin, uint32_t uEnd) (or with trailing uint32_t thread slot).
  template <typename TFunc>
  void ParallelFor(uint32_t uCount, uint32_t uBatchSize, const TFunc& oFunc) noexcept
  {
    auto pfnTrampoline = [](void* pUser, uint32_t uBegin, uint32_t uEnd, uint32_t uSlot)
    {
      const TFunc& oRef = *static_cast<const TFunc*>(pUser);
      if constexpr (std::is_invocable_v<const TFunc&, uint32_t, uint32_t, uint32_t>)
      {
        oRef(uBegin, uEnd, uSlot);
      }
      else
      {
        (void)uSlot;
        oRef(uBegin, uEnd);
      }
    };
    ParallelForRange(uCount, uBatchSize, pfnTrampoline, const_cast<TFunc*>(&oFunc));
  }

private:
  struct SParallelForContext;

  struct alignas(kCacheLineSize) SSlotStats
  {
    std::atomic<uint64_t> m_uBusyTimeNs{0u};
    std::atomic<uint64_t> m_uJobsExecuted{0u};
    std::atomic<uint8_t> m_uIsBusy{0u};
  };

  static void ParallelForPull(void* pData, uint32_t uThreadSlot);
  void RunJob(const SJob& oJob, uint32_t uThreadSlot) noexcept;

  void WorkerMain(uint32_t uWorkerIndex);
  // Pops one job (own queue first, then steal) and runs it. Returns false if none found.
  bool TryRunOne(uint32_t uThreadSlot) noexcept;
  uint32_t CurrentThreadSlot() const noexcept;
  void WakeWorkers(bool bAll) noexcept;

  std::unique_ptr<CJobQueue[]> m_aQueues;
  std::unique_ptr<std::thread[]> m_aWorkers;
  std::unique_ptr<SSlotStats[]> m_aSlotStats;
  uint32_t m_uWorkerCount = 0u;
  bool m_bInitialized = false;
  uint64_t m_uLastSampleTimeNs = 0u;

  alignas(kCacheLineSize) std::atomic<uint32_t> m_uWakeEpoch{0u};
  alignas(kCacheLineSize) std::atomic<uint32_t> m_uSleepers{0u};
  alignas(kCacheLineSize) std::atomic<bool> m_bStop{false};
};

} // namespace core::jobs
