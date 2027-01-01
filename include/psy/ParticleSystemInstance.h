#pragma once

#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "psy/DataProvider.h"
#include "psy/EventRingBuffer.h"
#include "psy/ParticleStorage.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/PsyClock.h"
#include "psy/VfxBlackboard.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace core::jobs
{
class CJobSystem;
}

namespace psy
{

// Mutable per-ParticleSet runtime state owned inside a CParticleSystemInstance.
struct SParticleSetRuntimeState
{
  SParticleSetRuntimeState() noexcept = default;
  ~SParticleSetRuntimeState() noexcept = default;

  SParticleSetRuntimeState(const SParticleSetRuntimeState&) = delete;
  SParticleSetRuntimeState& operator=(const SParticleSetRuntimeState&) = delete;

  SParticleSetRuntimeState(SParticleSetRuntimeState&&) noexcept = default;
  SParticleSetRuntimeState& operator=(SParticleSetRuntimeState&&) noexcept = default;

  CParticleStorage m_oStorage{};
  CEventRingBuffer m_oEvents{};
  SPsyBurstRuntimeState m_oBurstState{};
  core::math::AABB m_oLocalBounds{};
  core::math::AABB m_oWorldBounds{};

  float m_fSetAge = 0.0f;
  float m_fDelayElapsed = 0.0f;
  float m_fSpawnAccumulator = 0.0f;
  float m_fLocationEventAccumulator = 0.0f;

  uint32_t m_uSetLoopCount = 0u;
  uint32_t m_uPendingManualBurstCount = 0u;
  uint32_t m_uLastPackedRenderCount = 0u;

  void* m_pRenderTargetBuffer = nullptr;
  size_t m_uRenderTargetBufferBytes = 0u;

  bool m_bEmitting = false;
  bool m_bDurationExpired = false;
  bool m_bInitialBurstFired = false;
  bool m_bHasActiveBounds = false;
};

static_assert(std::is_nothrow_move_constructible_v<SParticleSetRuntimeState>,
              "SParticleSetRuntimeState must be nothrow move-constructible.");
static_assert(std::is_nothrow_move_assignable_v<SParticleSetRuntimeState>,
              "SParticleSetRuntimeState must be nothrow move-assignable.");

// Flat POD telemetry returned by CParticleSystemInstance::Tick (zero heap allocations).
struct SParticleTickStats
{
  uint32_t m_uStepsExecuted = 0u;
  uint32_t m_uWarmupStepsExecuted = 0u;
  uint32_t m_uTotalSpawned = 0u;
  uint32_t m_uTotalExpired = 0u;
  uint32_t m_uBirthEventsWritten = 0u;
  uint32_t m_uDeathEventsWritten = 0u;
  uint32_t m_uLocationEventsWritten = 0u;
  uint32_t m_uEventsConsumed = 0u;
  uint32_t m_uEventSpawns = 0u;
  uint32_t m_uTotalAlive = 0u;
  uint32_t m_uTotalOccupied = 0u;
  uint32_t m_uDroppedFixedSteps = 0u;
  bool m_bDtClamped = false;
  bool m_bFixedStepsClamped = false;
  bool m_bSkippedByFrustumCull = false;
};

static_assert(std::is_trivially_copyable_v<SParticleTickStats>, "SParticleTickStats must be trivially copyable.");

// Mutable runtime instance of a CParticleSystemAsset (PLAN_PSY.md §2).
//
// Ownership, memory & deterministic 7-step tick invariants:
// 1. Zero per-frame allocations: Initialize() preallocates all per-set CParticleStorage (64B SoA slabs),
//    CEventRingBuffer (64B double buffers), and internal pointer tables. Play(), Pause(), Stop(), Restart(),
//    ResetForReuse(), ResetForPool(), and Tick() perform 0 heap allocations.
// 2. Deterministic seeding: each set i is seeded with (_uSeed, kDefaultPcg32Stream + i + setDesc.m_uStreamSalt).
//    Two instances initialized/restarted with the same _uSeed and ticked with identical inputs produce
//    bit-for-bit identical particle channels, IDs, bounds, and events.
// 3. Deterministic 7-step tick order per simulation step:
//    - Pre-step sync point: SwapEventBuffers() flips writeBuffer -> readBuffer across all sets so step S
//      consumes events emitted in step S - 1 with zero locks and zero data races.
//    - Step 1: Clock advance (system & set ages, loop wrap or Kill/Complete transition) + Warmup (once on start).
//    - Step 2: Emission (continuous spawn rate, initial/manual bursts, event-driven spawns from readBuffer,
//      and custom ParticleEmitterFn hooks), recording uFirstNewbornId = storage.GetNextParticleId() prior to spawns.
//    - Step 3: Initializers executed in chunked spans (SSpanChunkCursor + STransientScratchPad128) over newborns.
//    - Step 4: Aging & Death Pass:
//      * ONLY pre-existing live particles (modular ParticleID < uFirstNewbornId) receive Age += fStepDt,
//        preventing newborns from aging a full dt on their birth frame and keeping sub-stepping clean for F6-02a.
//      * Any active particle (pre-existing or newborn) with (Lifetime <= 0.0f) or (Age >= Lifetime) expires
//        safely without dividing by zero (ComputeNormalizedAge guard), writes an SParticleEvent(Death) into
//        the set's writeBuffer (when m_bEmitDeathEvents is enabled) BEFORE slot overwrite, and is reaped via
//        OverwriteAndPop or RingBufferFIFO.
//    - Step 5: Updaters executed in declared .psy order over active live chunks after zeroing AccX/AccY/AccZ.
//    - Step 6: Semi-implicit Euler integration on visible live particles:
//      (vel += acc * dt; pos += vel * dt; 3D quat rot += 0.5 * (omega * rot) * dt normalized, and/or 2D roll += angVelZ * dt).
//    - Step 7: Dynamic/Fixed AABB update (safe finite fallback at emitter origin when AliveCount == 0)
//      and optional RHI-decoupled ParticleRenderPackFn execution.
class alignas(16) CParticleSystemInstance
{
public:
  CParticleSystemInstance() noexcept = default;
  ~CParticleSystemInstance() noexcept = default;

  CParticleSystemInstance(const CParticleSystemInstance&) = delete;
  CParticleSystemInstance& operator=(const CParticleSystemInstance&) = delete;

  // Move operations transfer set slabs and refresh internal m_vctEventBufferPtrs, leaving _roOther uninitialized.
  CParticleSystemInstance(CParticleSystemInstance&& _roOther) noexcept;
  CParticleSystemInstance& operator=(CParticleSystemInstance&& _roOther) noexcept;

  // Allocates per-set SoA slabs and double event buffers for _roAsset (or reuses existing slabs with 0 allocations
  // if already initialized for &_roAsset with matching contentVersion, set count, and capacities).
  // Leaves state in Stopped and records m_uBoundAssetVersion = _roAsset.GetContentVersion().
  [[nodiscard]] bool Initialize(
      const CParticleSystemAsset& _roAsset,
      uint64_t _uSeed = kDefaultPcg32Seed,
      ParticleSystemAssetHandle _hAsset = {}) noexcept;

  // Releases all owned SoA and event slabs and detaches from the asset (resets m_uBoundAssetVersion = 0).
  void Shutdown() noexcept;

  // Hot-reload synchronization: compares m_uBoundAssetVersion against _roAsset.GetContentVersion().
  // If unchanged and already bound to &_roAsset, returns true immediately with 0 allocations.
  // If the asset contentVersion changed (hot-reload swap), safely re-initializes per-set CChannelStore
  // and CEventRingBuffer slabs preserving m_uInstanceSeed, m_hAsset, transform, and m_bAutoDestroy.
  // When _bPreservePlaybackState is true and the instance was Playing/Stopping, restarts playback cleanly.
  [[nodiscard]] bool SyncWithAsset(
      const CParticleSystemAsset& _roAsset,
      bool _bPreservePlaybackState = true) noexcept;

  [[nodiscard]] uint32_t GetBoundAssetVersion() const noexcept
  {
    return m_uBoundAssetVersion;
  }

  [[nodiscard]] bool NeedsAssetSync(const CParticleSystemAsset& _roAsset) const noexcept
  {
    return (m_pAsset != &_roAsset) || (m_uBoundAssetVersion != _roAsset.GetContentVersion());
  }

  // Fast pool-recycle reset for an already-initialized instance of the same asset (zero heap allocations).
  void ResetForReuse(uint64_t _uNewSeed, bool _bAutoDestroy = false) noexcept;

  // Transitions instance to dormant Stopped state and clears particles/events/blackboard while retaining memory slabs.
  void ResetForPool() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_pAsset != nullptr;
  }

  // Playback state machine controls.
  void Play() noexcept;
  void Pause() noexcept;
  void Resume() noexcept;

  // Stops playback:
  // - If _bForceImmediateKill is true or system EStopPolicy == Kill: kills all particles immediately -> Stopped.
  // - If system EStopPolicy == Complete: enters Stopping (immediately killing any child set whose own policy is Kill,
  //   stopping emission on Complete sets, and transitioning to Stopped as soon as total occupied count reaches 0).
  void Stop(bool _bForceImmediateKill = false) noexcept;

  // Resets clocks, sets (including spawn accumulators & burst states), event buffers, snaps
  // m_m4PrevWorldTransform = m_m4CurrWorldTransform (zeroing velocity so sub-stepping / inheritVelocity
  // never streak across a restart), optionally resets PRNGs to m_uInstanceSeed, and starts Playing (0 allocations).
  void Restart(bool _bResetRngToInitialSeed = true) noexcept;

  // Advances the simulation for one frame according to CPsyClock and executes 0..N deterministic 7-step ticks.
  // When _pJobSystem is non-null and initialized, dispatches 1 active ParticleSet per job via ParallelFor
  // with bit-for-bit deterministic parity against single-threaded execution (workerCount == 0).
  SParticleTickStats Tick(
      const SPsyFrameTime& _roFrameTime,
      const IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;

  // Explicit single-threaded sync point flipping writeBuffer -> readBuffer across all sets.
  void SwapEventBuffers() noexcept;

  // Executes a single deterministic simulation step of _fStepDt seconds (exposed for Warmup / Scrubbing / CJobSystem).
  // When _bRunRenderPack is false, Step 7 updates bounds but skips ParticleRenderPackFn (used by Warmup / Scrubbing).
  void ExecuteSingleStep(
      float _fStepDt,
      const IDataProvider& _roDataProvider,
      SParticleTickStats* _pOutAccumStats = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr,
      bool _bRunRenderPack = true) noexcept;

  // Deterministic fixed-step warmup (F6-04a): advances the simulation by _fDurationSeconds using
  // fixed steps (_fStepDt, or the asset's configured warmupStepDeltaTime when <= 0.0f) without
  // generating intermediate render packets, leaving particles active and bounds updated for frame 0.
  SParticleTickStats ExecuteWarmup(
      float _fDurationSeconds,
      float _fStepDt = 0.0f,
      const IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;

  // Deterministic scrubbing entry point (prepared for F6-04b): resets playback & PRNGs to
  // m_uInstanceSeed via Restart(true) and deterministically advances from t = 0 to
  // _fTargetTimeSeconds in fixed steps without generating intermediate render packets.
  SParticleTickStats ScrubToTime(
      float _fTargetTimeSeconds,
      float _fStepDt = 0.0f,
      const IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;

  // Enqueues an extra manual burst of _uCount particles on _uSetIndex to fire on the next Step 2 emission pass.
  bool TriggerBurst(uint32_t _uSetIndex, uint32_t _uCount) noexcept;

  // Binds an optional caller-owned output buffer for Step 7's ParticleRenderPackFn on _uSetIndex (headless / SSBO staging).
  bool SetSetRenderTargetBuffer(uint32_t _uSetIndex, void* _pBuffer, size_t _uBufferBytes) noexcept;

  // Spatial transform updates (Right-Handed Y-Up, column-major Mat4).
  // When _bTeleport is true (or on first assignment), snaps PrevWorldTransform = _rm4WorldTransform and zeroes velocity.
  void SetWorldTransform(
      const core::math::Mat4& _rm4WorldTransform,
      float _fReferenceDt = 0.0f,
      bool _bTeleport = false) noexcept;

  [[nodiscard]] const core::math::Mat4& GetWorldTransform() const noexcept
  {
    return m_m4CurrWorldTransform;
  }

  [[nodiscard]] const core::math::Mat4& GetPrevWorldTransform() const noexcept
  {
    return m_m4PrevWorldTransform;
  }

  [[nodiscard]] const core::math::Vec3& GetWorldVelocity() const noexcept
  {
    return m_v3WorldVelocity;
  }

  [[nodiscard]] const core::math::AABB& GetWorldBounds() const noexcept
  {
    return m_oWorldBounds;
  }

  // True when bounds represent FixedBounds or DynamicBounds with >= 1 active visible particle.
  // Even when false (activeCount == 0 in DynamicBounds), GetWorldBounds() remains finite (no FLT_MAX/NaN).
  [[nodiscard]] bool HasActiveBounds() const noexcept
  {
    return m_bHasActiveBounds;
  }

  // Frustum culling state & policy queries (updated by CPsyFrustumCuller in PsyCulling.h).
  [[nodiscard]] bool IsFrustumCulled() const noexcept
  {
    return m_bFrustumCulled;
  }

  void SetFrustumCulled(bool _bCulled) noexcept
  {
    m_bFrustumCulled = _bCulled;
  }

  [[nodiscard]] ECullPolicy GetEffectiveCullPolicy() const noexcept
  {
    return (m_pAsset != nullptr) ? m_pAsset->GetConfig().m_eCullPolicy : ECullPolicy::SkipRenderOnly;
  }

  [[nodiscard]] bool ShouldSimulate() const noexcept
  {
    return !(m_bFrustumCulled && (GetEffectiveCullPolicy() == ECullPolicy::PauseSimulation));
  }

  [[nodiscard]] bool ShouldRender() const noexcept
  {
    return !(m_bFrustumCulled && (GetEffectiveCullPolicy() != ECullPolicy::AlwaysSimulateAndRender));
  }

  // Lifecycle & state queries.
  [[nodiscard]] EPlaybackState GetState() const noexcept
  {
    return m_eState;
  }

  [[nodiscard]] bool IsPlaying() const noexcept
  {
    return m_eState == EPlaybackState::Playing;
  }

  [[nodiscard]] bool IsPaused() const noexcept
  {
    return m_eState == EPlaybackState::Paused;
  }

  [[nodiscard]] bool IsStopping() const noexcept
  {
    return m_eState == EPlaybackState::Stopping;
  }

  [[nodiscard]] bool IsStopped() const noexcept
  {
    return m_eState == EPlaybackState::Stopped;
  }

  void SetAutoDestroy(bool _bAutoDestroy) noexcept
  {
    m_bAutoDestroy = _bAutoDestroy;
  }

  [[nodiscard]] bool IsAutoDestroy() const noexcept
  {
    return m_bAutoDestroy;
  }

  [[nodiscard]] bool ShouldAutoDestroy() const noexcept
  {
    return m_bAutoDestroy && (m_eState == EPlaybackState::Stopped);
  }

  [[nodiscard]] float GetSystemAge() const noexcept
  {
    return m_fSystemAge;
  }

  [[nodiscard]] uint32_t GetSystemLoopCount() const noexcept
  {
    return m_uSystemLoopCount;
  }

  [[nodiscard]] uint64_t GetInstanceSeed() const noexcept
  {
    return m_uInstanceSeed;
  }

  [[nodiscard]] uint64_t GetCompletedSteps() const noexcept
  {
    return m_uCompletedSteps;
  }

  [[nodiscard]] const CPsyClock& GetClock() const noexcept
  {
    return m_oClock;
  }

  [[nodiscard]] const CParticleSystemAsset* GetAsset() const noexcept
  {
    return m_pAsset;
  }

  [[nodiscard]] ParticleSystemAssetHandle GetAssetHandle() const noexcept
  {
    return m_hAsset;
  }

  [[nodiscard]] CVfxBlackboard& GetBlackboard() noexcept
  {
    return m_oBlackboard;
  }

  [[nodiscard]] const CVfxBlackboard& GetBlackboard() const noexcept
  {
    return m_oBlackboard;
  }

  [[nodiscard]] uint32_t GetSetCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctSets.size());
  }

  [[nodiscard]] SParticleSetRuntimeState* GetSetState(uint32_t _uSetIndex) noexcept;
  [[nodiscard]] const SParticleSetRuntimeState* GetSetState(uint32_t _uSetIndex) const noexcept;

  [[nodiscard]] uint32_t GetTotalAliveParticles() const noexcept;
  [[nodiscard]] uint32_t GetTotalOccupiedParticles() const noexcept;

private:
  [[nodiscard]] bool CanReuseAllocatedSets(const CParticleSystemAsset& _roAsset) const noexcept;
  void ResetRuntimeState(bool _bResetRngToInitialSeed) noexcept;
  void EnterStoppingOrStopped() noexcept;
  void KillAllSetsImmediate() noexcept;
  void KillSetImmediate(SParticleSetRuntimeState& _roSetState) noexcept;
  void ExecuteWarmupIfPending(
      const IDataProvider& _roDataProvider,
      SParticleTickStats& _roStats,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;
  void TickSetSingleStep(
      uint32_t _uSetIndex,
      float _fStepDt,
      const IDataProvider& _roDataProvider,
      SParticleTickStats& _roStats,
      bool _bRunRenderPack = true) noexcept;
  void RunSetInitializers(
      uint32_t _uSetIndex,
      const SActiveSpans& _roNewbornSpans,
      float _fStepDt,
      const IDataProvider& _roDataProvider) noexcept;
  void EmitSetBirthEvents(
      uint32_t _uSetIndex,
      const SActiveSpans& _roNewbornSpans,
      SParticleTickStats& _roStats) noexcept;
  void EmitSetLocationEvents(
      uint32_t _uSetIndex,
      float _fStepDt,
      SParticleTickStats& _roStats) noexcept;
  void RunSetAgingAndDeathPass(
      uint32_t _uSetIndex,
      uint32_t _uFirstNewbornParticleId,
      float _fStepDt,
      SParticleTickStats& _roStats) noexcept;
  void RunSetUpdaters(
      uint32_t _uSetIndex,
      float _fStepDt,
      const IDataProvider& _roDataProvider) noexcept;
  void RunSetSemiImplicitEuler(uint32_t _uSetIndex, float _fStepDt) noexcept;
  void RunSetBoundsAndRenderPack(uint32_t _uSetIndex, bool _bRunRenderPack = true) noexcept;
  void RecomputeSystemWorldBounds() noexcept;
  void SyncBuiltInUniformChannels(uint32_t _uSetIndex, float _fStepDt) noexcept;

  alignas(16) core::math::Mat4 m_m4PrevWorldTransform = core::math::Mat4::Identity();
  alignas(16) core::math::Mat4 m_m4CurrWorldTransform = core::math::Mat4::Identity();
  core::math::Vec3 m_v3WorldVelocity = core::math::Vec3::Zero();
  core::math::AABB m_oWorldBounds{};

  const CParticleSystemAsset* m_pAsset = nullptr;
  ParticleSystemAssetHandle m_hAsset{};
  uint32_t m_uBoundAssetVersion = 0u;

  CPsyClock m_oClock{};
  CVfxBlackboard m_oBlackboard{};

  std::vector<SParticleSetRuntimeState> m_vctSets{};
  std::vector<const CEventRingBuffer*> m_vctEventBufferPtrs{};

  uint64_t m_uInstanceSeed = kDefaultPcg32Seed;
  uint64_t m_uCompletedSteps = 0ULL;
  float m_fSystemAge = 0.0f;
  uint32_t m_uSystemLoopCount = 0u;

  EPlaybackState m_eState = EPlaybackState::Stopped;
  bool m_bWasStoppingBeforePause = false;
  bool m_bAutoDestroy = false;
  bool m_bWarmupPending = false;
  bool m_bHasPrevTransform = false;
  bool m_bHasActiveBounds = false;
  bool m_bFrustumCulled = false;
};

using ParticleSystemInstance = CParticleSystemInstance;

} // namespace psy
