#pragma once

#include "assets/AssetManager.h"
#include "core/math/Mat4.h"
#include "ecs/CommandBuffer.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "psy/DataProvider.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/ParticleSystemPool.h"
#include "psy/PsyClock.h"
#include "psy/VfxBlackboard.h"

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace core::jobs
{
class CJobSystem;
} // namespace core::jobs

namespace psy
{

class CPsyHotReloader;

// Default maximum fixed steps permitted for a single interactive scrubbing operation
// so dragging the editor timeline slider never stalls the frame.
inline constexpr uint32_t kDefaultMaxScrubWarmupSteps = 256u;

// Default upper time limit (seconds) for interactive scrubbing.
inline constexpr float kDefaultMaxScrubTimeSeconds = 10.0f;

// ECS component attaching a PSY particle effect instance to an entity (F6-04b, PLAN_PSY.md §6.2).
//
// Design & memory invariants:
// - Zero heap allocations: stores handles, scalar controls, and inline CVfxBlackboard overrides.
// - Synchronized automatically with scene::Transform (when present on the same entity) by
//   CParticleSystemEcsSystem::Tick().
// - Compatible with CRegistry sparse-set storage and RTTI-free ECS_FIELD reflection.
struct alignas(16) ParticleSystemComponent
{
  CVfxBlackboard m_oBlackboardOverrides{};

  const CParticleSystemAsset* m_pDirectAsset = nullptr;
  uint64_t m_uSeed = kDefaultPcg32Seed;

  ParticleSystemAssetHandle m_hAsset = ParticleSystemAssetHandle::Invalid();
  ParticleSystemInstanceHandle m_hInstance = ParticleSystemInstanceHandle::Invalid();

  float m_fTimeScale = 1.0f;

  bool m_bUseCustomSeed = false;
  bool m_bPlayOnAwake = true;
  bool m_bAutoDestroy = false;
  bool m_bDebugDrawBounds = false;
  bool m_bDebugDrawEmitters = false;
  bool m_bTeleportNextSync = true;
  bool m_bHasStartedPlayback = false;
  bool m_bPendingPlay = false;
};

static_assert(std::is_trivially_copyable_v<ParticleSystemComponent>,
              "psy::ParticleSystemComponent must be trivially copyable.");
static_assert(std::is_standard_layout_v<ParticleSystemComponent>,
              "psy::ParticleSystemComponent must have standard layout for offsetof reflection.");

// Registers psy::ParticleSystemComponent with RTTI-free ECS_FIELD metadata into _rRegistry.
void RegisterPsyComponents(ecs::CRegistry& _rRegistry);

// Per-ParticleSet live telemetry snapshot (zero heap allocations).
struct SPsyEcsSetMetric
{
  static constexpr uint32_t kMaxNameLength = 48u;

  char m_acName[kMaxNameLength]{};
  uint32_t m_uAliveParticles = 0u;
  uint32_t m_uOccupiedParticles = 0u;
  uint32_t m_uCapacity = 0u;
};

// Aggregate CPU simulation telemetry captured per CParticleSystemEcsSystem::Tick() call.
struct SPsyEcsTickMetrics
{
  uint32_t m_uActiveComponents = 0u;
  uint32_t m_uTickedInstances = 0u;
  uint32_t m_uAutoDestroyedEntities = 0u;
  uint32_t m_uHotReloadedInstances = 0u;
  uint32_t m_uTotalAliveParticles = 0u;
  uint32_t m_uTotalOccupiedParticles = 0u;
  uint32_t m_uTotalCapacity = 0u;
  float m_fCpuSimulationTimeMs = 0.0f;
  std::vector<SPsyEcsSetMetric> m_vctSetMetrics{};
};

// ECS system driving all entities with psy::ParticleSystemComponent (F6-04b).
//
// Responsibilities:
// - Spawns, manages, and recycles runtime CParticleSystemInstances in an internal CParticleSystemPool.
// - Synchronizes scene::Transform::m_m4WorldMatrix -> CParticleSystemInstance::SetWorldTransform().
// - Applies per-component CVfxBlackboard overrides and per-component m_fTimeScale before ticking.
// - Detects hot-reloaded CParticleSystemAsset contentVersion changes and resyncs live instances.
// - Enforces autoDestroy safely: destroys/marks the entity (via ecs::CCommandBuffer when provided)
//   ONLY when playback has finished (Stopped) AND GetTotalOccupiedParticles() == 0 across ALL
//   ParticleSets (including child sub-emitter sets) AND no pending unconsumed events remain.
// - Exposes Play, Pause, Stop, Restart, TriggerBurst, and deterministic ScrubToTime controls.
class CParticleSystemEcsSystem
{
public:
  static constexpr uint32_t kDefaultMaxInstances = 256u;

  CParticleSystemEcsSystem() noexcept = default;
  ~CParticleSystemEcsSystem() noexcept = default;

  CParticleSystemEcsSystem(const CParticleSystemEcsSystem&) = delete;
  CParticleSystemEcsSystem& operator=(const CParticleSystemEcsSystem&) = delete;

  CParticleSystemEcsSystem(CParticleSystemEcsSystem&&) noexcept = default;
  CParticleSystemEcsSystem& operator=(CParticleSystemEcsSystem&&) noexcept = default;

  // Initializes the underlying CParticleSystemPool and binds optional non-owning AssetManager / HotReloader.
  [[nodiscard]] bool Initialize(
      uint32_t _uMaxInstances = kDefaultMaxInstances,
      assets::CAssetManager* _pAssetManager = nullptr,
      CPsyHotReloader* _pHotReloader = nullptr);

  // Releases all pooled instances and clears cached metrics.
  void Shutdown() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_oPool.IsInitialized();
  }

  void SetAssetManager(assets::CAssetManager* _pAssetManager) noexcept
  {
    m_pAssetManager = _pAssetManager;
  }

  void SetHotReloader(CPsyHotReloader* _pHotReloader) noexcept
  {
    m_pHotReloader = _pHotReloader;
  }

  [[nodiscard]] assets::CAssetManager* GetAssetManager() const noexcept
  {
    return m_pAssetManager;
  }

  [[nodiscard]] CPsyHotReloader* GetHotReloader() const noexcept
  {
    return m_pHotReloader;
  }

  [[nodiscard]] CParticleSystemPool& GetPool() noexcept
  {
    return m_oPool;
  }

  [[nodiscard]] const CParticleSystemPool& GetPool() const noexcept
  {
    return m_oPool;
  }

  // Resolves the CParticleSystemAsset bound to _roComp (m_pDirectAsset takes precedence over m_hAsset).
  [[nodiscard]] const CParticleSystemAsset* ResolveAsset(const ParticleSystemComponent& _roComp) const noexcept;

  // Ensures _hEntity's ParticleSystemComponent has a valid runtime instance in m_oPool, syncing transform
  // and blackboard overrides. Returns nullptr if entity/component/asset is invalid or pool is full.
  [[nodiscard]] CParticleSystemInstance* EnsureInstance(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity) noexcept;

  // Looks up the active runtime instance for _hEntity without spawning one.
  [[nodiscard]] CParticleSystemInstance* TryGetInstance(
      const ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity) noexcept;
  [[nodiscard]] const CParticleSystemInstance* TryGetInstance(
      const ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity) const noexcept;

  // Lifecycle controls operating on an entity's ParticleSystemComponent.
  bool Play(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept;
  bool Pause(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept;
  bool Stop(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, bool _bForceImmediateKill = false) noexcept;
  bool Restart(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, bool _bResetRngToSeed = true) noexcept;
  bool TriggerBurst(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, uint32_t _uSetIndex, uint32_t _uCount) noexcept;

  // Deterministic scrubbing via Reset + fixed-step Warmup (F6-04a/F6-04b):
  // Resets the instance to its deterministic seed, applies Transform & Blackboard overrides,
  // and advances from t = 0 to _fTargetTimeSeconds in fixed steps capped by _uMaxWarmupSteps.
  SParticleTickStats ScrubToTime(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      float _fTargetTimeSeconds,
      float _fStepDt = 0.0f,
      uint32_t _uMaxWarmupSteps = kDefaultMaxScrubWarmupSteps,
      const IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;

  // Releases the runtime instance associated with _hEntity (safe to call before destroying an entity).
  bool ReleaseInstance(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept;

  // Rebinds _hEntity's ParticleSystemComponent to a new asset handle or direct asset pointer,
  // cleanly recycling any previous runtime instance.
  bool SetAsset(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      ParticleSystemAssetHandle _hAsset,
      bool _bAutoPlay = true) noexcept;
  bool SetDirectAsset(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      const CParticleSystemAsset* _pAsset,
      bool _bAutoPlay = true) noexcept;

  // Triggers an immediate asynchronous hot-reload for _hEntity's asset via m_pHotReloader.
  bool TriggerHotReload(const ecs::CRegistry& _rRegistry, ecs::Entity _hEntity);

  // Advances all active ParticleSystemComponent entities by one frame:
  // - Syncs Transform, Blackboard overrides, hot-reloaded assets, and per-component timeScale.
  // - Ticks active instances (optionally dispatching ParticleSets on _pJobSystem).
  // - Queues autoDestroy entities into _pCmdBuffer (or destroys them immediately after the loop
  //   if _pCmdBuffer is null) ONLY once emission has ended and all sets (parents + children) have
  //   0 occupied particles and 0 pending events.
  void Tick(
      ecs::CRegistry& _rRegistry,
      const SPsyFrameTime& _roFrameTime,
      ecs::CCommandBuffer* _pCmdBuffer = nullptr,
      const IDataProvider* _pDataProvider = nullptr,
      core::jobs::CJobSystem* _pJobSystem = nullptr) noexcept;

  [[nodiscard]] const SPsyEcsTickMetrics& GetLastMetrics() const noexcept
  {
    return m_oLastMetrics;
  }

private:
  void SyncTransformToInstance(
      const ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      ParticleSystemComponent& _rComp,
      CParticleSystemInstance& _rInstance,
      float _fReferenceDt) noexcept;

  static void SyncBlackboardOverrides(
      const ParticleSystemComponent& _roComp,
      CParticleSystemInstance& _rInstance) noexcept;

  [[nodiscard]] static bool HasPendingEvents(const CParticleSystemInstance& _roInstance) noexcept;

  CParticleSystemPool m_oPool{};
  assets::CAssetManager* m_pAssetManager = nullptr;
  CPsyHotReloader* m_pHotReloader = nullptr;
  SPsyEcsTickMetrics m_oLastMetrics{};
  std::vector<ecs::Entity> m_vctPendingImmediateDestroy{};
};

} // namespace psy
