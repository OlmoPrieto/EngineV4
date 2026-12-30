#pragma once

#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "psy/ChannelStore.h"
#include "psy/DataProvider.h"
#include "psy/EventRingBuffer.h"
#include "psy/ParticleStorage.h"
#include "psy/Pcg32.h"
#include "psy/PsyClock.h"
#include "psy/PsyTypes.h"
#include "psy/TransientBuffer.h"
#include "psy/VfxBlackboard.h"
#include "scene/SceneHandles.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace psy
{

// Generational 32-bit handles shared directly with scene::SceneHandles (F0-02 / F1-02 / F6-04b).
using ParticleSystemAssetHandle = scene::ParticleEffectHandle;
using ParticleSystemInstanceHandle = scene::ParticleEmitterHandle;

inline constexpr uint32_t kMaxParticleSetsPerSystem = 32u;
inline constexpr uint16_t kInvalidSetIndex = 0xFFFFu;

// Coordinate space in which Particle.Pos and Particle.Vel live inside a ParticleSet's CChannelStore.
enum class ESimulationSpace : uint8_t
{
  Local = 0u, // Positions/velocities remain in emitter-local space; WorldBounds transforms by world matrix.
  World = 1u  // Positions/velocities are simulated directly in Right-Handed Y-Up world space.
};

// Completion / stop behaviour configurable at both ParticleSystem and ParticleSet levels.
enum class EStopPolicy : uint8_t
{
  // Stops emitting new particles and continues simulating existing ones until all expire naturally.
  Complete = 0u,

  // Stops emitting and immediately kills all live/occupied particles in the system or set.
  Kill = 1u
};

// Runtime playback state machine of a CParticleSystemInstance.
enum class EPlaybackState : uint8_t
{
  Stopped = 0u,
  Playing = 1u,
  Paused = 2u,
  Stopping = 3u // Draining remaining particles under EStopPolicy::Complete before reaching Stopped.
};

// AABB calculation mode for Tick Step 7 and Frustum Culling (F6-04a).
enum class EBoundsMode : uint8_t
{
  Dynamic = 0u, // Recomputed from visible particle positions + size/padding, with safe empty fallback.
  Fixed = 1u    // Uses pre-authored local AABB transformed to world space at O(1) cost.
};

// Unified chunk simulation context shared by Step 3 (Initializers on newborn spans)
// and Step 5 (Updaters on active spans), matching PLAN_PSY.md §2 & §4.1.
struct SParticleSimContext
{
  CParticleStorage& m_roStorage;
  STransientScratchPad128& m_roScratchPad;
  const CVfxBlackboard& m_roBlackboard;
  const IDataProvider& m_roDataProvider;
  const core::math::Mat4& m_rm4PrevWorldTransform;
  const core::math::Mat4& m_rm4CurrWorldTransform;
  const core::math::Vec3& m_rv3EmitterWorldVelocity;
  SActiveSpans m_oTargetSpans{};
  float m_fStepDt = 0.0f;
  float m_fSystemAge = 0.0f;
  float m_fSystemDuration = 0.0f;
  float m_fSetAge = 0.0f;
  float m_fSetDuration = 0.0f;
  uint32_t m_uSetIndex = 0u;
  uint32_t m_uChunkSize = kDefaultTransientChunkSize;
  ESimulationSpace m_eEffectiveSimSpace = ESimulationSpace::World;
};

// RTTI-free chunk execution signature shared by Initializers and Updaters (zero virtuals, zero std::function).
using ParticleModuleExecuteFn = void (*)(
    const void* _pModulePayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

struct SParticleModuleBinding
{
  ParticleModuleExecuteFn m_pfncExecute = nullptr;
  const void* m_pPayload = nullptr;
};

// Step 2 emission context enabling custom/sub-stepped emitters (F6-02a) and event handlers (F6-04a)
// to spawn batches and read frozen previous-frame EventRingBuffers without data races.
struct SEmissionContext
{
  using EmitBatchCallbackFn = SSpawnResult (*)(
      void* _pInternalTickState,
      uint32_t _uCount,
      uint32_t _uRibbonId) noexcept;

  CParticleStorage& m_roStorage;
  const CVfxBlackboard& m_roBlackboard;
  const IDataProvider& m_roDataProvider;
  const CEventRingBuffer* const* m_ppSetEventBuffers = nullptr;
  uint32_t m_uTotalSetCount = 0u;
  uint32_t m_uCurrentSetIndex = 0u;
  const core::math::Mat4& m_rm4PrevWorldTransform;
  const core::math::Mat4& m_rm4CurrWorldTransform;
  const core::math::Vec3& m_rv3EmitterWorldVelocity;
  float m_fStepDt = 0.0f;
  float m_fPrevSetAge = 0.0f;
  float m_fCurrSetAge = 0.0f;
  float& m_rfSpawnAccumulator;
  ESimulationSpace m_eEffectiveSimSpace = ESimulationSpace::World;
  uint32_t m_uCoalescedRequestCount = 0u;
  EmitBatchCallbackFn m_pfncEmitBatchNow = nullptr;
  void* m_pInternalTickState = nullptr;

  // Queues _uCount particles into the coalesced default-ribbon spawn executed at the end of Step 2.
  void RequestSpawn(uint32_t _uCount) noexcept
  {
    m_uCoalescedRequestCount += _uCount;
  }

  // Immediately spawns a batch tagged with _uRibbonId and runs the set's Step 3 Initializers on it
  // (used by event sub-emitters and sub-stepping emitters that stamp per-batch event/transform data).
  [[nodiscard]] SSpawnResult EmitBatchImmediate(uint32_t _uCount, uint32_t _uRibbonId) noexcept
  {
    if ((m_pfncEmitBatchNow == nullptr) || (_uCount == 0u))
    {
      return SSpawnResult{};
    }
    return m_pfncEmitBatchNow(m_pInternalTickState, _uCount, _uRibbonId);
  }

  // Safe access to any ParticleSet's frozen read EventRingBuffer from frame/step N - 1.
  [[nodiscard]] const CEventRingBuffer* GetSourceEventBuffer(uint32_t _uSourceSetIndex) const noexcept
  {
    if ((m_ppSetEventBuffers == nullptr) || (_uSourceSetIndex >= m_uTotalSetCount))
    {
      return nullptr;
    }
    return m_ppSetEventBuffers[_uSourceSetIndex];
  }
};

using ParticleEmitterFn = void (*)(
    const void* _pEmitterPayload,
    SEmissionContext& _roCtx) noexcept;

struct SParticleEmitterBinding
{
  ParticleEmitterFn m_pfncEmit = nullptr;
  const void* m_pPayload = nullptr;
};

// Step 7 backend-decoupled render packing context (zero Vulkan/Metal/RHI types).
// Allows headless tests to inspect final post-integration snapshots and F6-03a to gather into GpuParticleRenderData SSBOs.
struct SParticleRenderPackContext
{
  const CParticleStorage& m_roStorage;
  SActiveSpans m_oActiveSpans{};
  core::math::AABB m_oLocalBounds{};
  core::math::AABB m_oWorldBounds{};
  const core::math::Mat4& m_rm4WorldTransform;
  uint32_t m_uSetIndex = 0u;
  uint32_t m_uVisibleCount = 0u;
  ESimulationSpace m_eEffectiveSimSpace = ESimulationSpace::World;
  void* m_pTargetBuffer = nullptr;
  size_t m_uTargetBufferBytes = 0u;
};

// Returns number of visible particle elements packed into m_pTargetBuffer.
using ParticleRenderPackFn = uint32_t (*)(
    const void* _pRenderPayload,
    const SParticleRenderPackContext& _roCtx) noexcept;

struct SParticleRenderBinding
{
  ParticleRenderPackFn m_pfncPack = nullptr;
  const void* m_pPayload = nullptr;
};

// Immutable authoring descriptor for one ParticleSet inside a CParticleSystemAsset.
struct SParticleSetAssetDesc
{
  uint32_t m_uMaxParticles = 64u;
  uint32_t m_uEventBufferCapacity = 0u;
  ECompactionMode m_eCompactionMode = ECompactionMode::OverwriteAndPop;
  EOverflowPolicy m_eOverflowPolicy = EOverflowPolicy::DropNew;
  EEventOverflowPolicy m_eEventOverflowPolicy = EEventOverflowPolicy::OverwriteOldest;

  // Set lifecycle & coordinate space policies.
  float m_fDuration = 5.0f;
  float m_fStartDelay = 0.0f;
  bool m_bLoop = true;
  bool m_bOverrideSimulationSpace = false;
  ESimulationSpace m_eSimulationSpace = ESimulationSpace::World;
  EStopPolicy m_eStopPolicy = EStopPolicy::Complete;

  // Bounds & event generation configuration.
  EBoundsMode m_eBoundsMode = EBoundsMode::Dynamic;
  core::math::AABB m_oFixedLocalBounds =
      core::math::AABB(core::math::Vec3(-1.0f), core::math::Vec3(1.0f));
  float m_fBoundsPadding = 0.0f;
  bool m_bEmitDeathEvents = false;

  // Baseline declarative emission controls (complemented by m_vctEmitters in F6-02a / F6-04a).
  float m_fConstantSpawnRate = 0.0f;
  uint32_t m_uInitialBurstCount = 0u;
  uint16_t m_uEventSourceSetIndex = kInvalidSetIndex;
  uint16_t m_uSpawnPerReadEvent = 0u;
  EParticleEventType m_eTriggerEventType = EParticleEventType::Death;

  // Execution chunk size (64 or 128) and per-set deterministic PRNG stream salt.
  uint32_t m_uSimChunkSize = kDefaultTransientChunkSize;
  uint64_t m_uStreamSalt = 0ULL;

  // Pre-resolved active SoA scalar ChannelIds required by this set (fixed inline table, zero heap per set).
  ChannelId m_aoChannels[kMaxActiveChannelsPerStore]{};
  uint32_t m_uChannelCount = 0u;

  // Ordered module pipelines declared in the .psy asset (read-only during runtime simulation).
  std::vector<SParticleEmitterBinding> m_vctEmitters{};
  std::vector<SParticleModuleBinding> m_vctInitializers{};
  std::vector<SParticleModuleBinding> m_vctUpdaters{};
  std::vector<SParticleRenderBinding> m_vctRenderPackers{};

  // Cold-path helper appending a unique ChannelId to m_aoChannels (returns false if full or invalid).
  bool AddChannel(ChannelId _uId) noexcept;
  bool AddChannel(EBuiltInChannel _eBuiltIn) noexcept
  {
    return AddChannel(ToChannelId(_eBuiltIn));
  }
};

// System-level immutable configuration shared across all instances of a CParticleSystemAsset.
struct SParticleSystemConfig
{
  float m_fDuration = 5.0f;
  bool m_bLoop = true;
  ESimulationSpace m_eSimulationSpace = ESimulationSpace::World;
  EStopPolicy m_eStopPolicy = EStopPolicy::Complete;
  SPsyClockConfig m_oClockConfig{};
  uint64_t m_uBaseSeed = kDefaultPcg32Seed;
  bool m_bDeterministicSeed = false;
  EBoundsMode m_eBoundsMode = EBoundsMode::Dynamic;
  core::math::AABB m_oFixedLocalBounds =
      core::math::AABB(core::math::Vec3(-1.0f), core::math::Vec3(1.0f));
};

// Immutable, thread-safe shared definition of a .psy particle effect (PLAN_PSY.md §2).
//
// Ownership invariants:
// - Constructed/loaded on the cold asset path (programmatically in tests or via .psy loader in F6-01c).
// - Strictly read-only during runtime simulation: N CParticleSystemInstances across multiple worker
//   threads may reference the same CParticleSystemAsset concurrently without synchronization.
class CParticleSystemAsset
{
public:
  CParticleSystemAsset() noexcept = default;
  ~CParticleSystemAsset() noexcept = default;

  void SetConfig(const SParticleSystemConfig& _roConfig) noexcept
  {
    m_oConfig = _roConfig;
  }

  [[nodiscard]] const SParticleSystemConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  [[nodiscard]] SParticleSystemConfig& GetMutableConfig() noexcept
  {
    return m_oConfig;
  }

  [[nodiscard]] CChannelRegistry& GetMutableChannelRegistry() noexcept
  {
    return m_oChannelRegistry;
  }

  [[nodiscard]] const CChannelRegistry& GetChannelRegistry() const noexcept
  {
    return m_oChannelRegistry;
  }

  // Appends a ParticleSet definition (up to kMaxParticleSetsPerSystem). Returns the new set index or kInvalidSetIndex.
  uint16_t AddSet(const SParticleSetAssetDesc& _roSetDesc);
  uint16_t AddSet(SParticleSetAssetDesc&& _roSetDesc);

  void ClearSets() noexcept;

  [[nodiscard]] uint32_t GetSetCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctSets.size());
  }

  [[nodiscard]] const SParticleSetAssetDesc* GetSet(uint32_t _uSetIndex) const noexcept;
  [[nodiscard]] SParticleSetAssetDesc* GetMutableSet(uint32_t _uSetIndex) noexcept;

  [[nodiscard]] const SParticleSetAssetDesc* GetSetsData() const noexcept
  {
    return m_vctSets.data();
  }

  //Resolves effective simulation space for set _uSetIndex (respecting m_bOverrideSimulationSpace).
  [[nodiscard]] ESimulationSpace ResolveSetSimulationSpace(uint32_t _uSetIndex) const noexcept;

  // Validates durations, chunk sizes, channel IDs against m_oChannelRegistry, and event source set indices.
  [[nodiscard]] bool Validate() const noexcept;

private:
  SParticleSystemConfig m_oConfig{};
  CChannelRegistry m_oChannelRegistry{};
  std::vector<SParticleSetAssetDesc> m_vctSets{};
};

using ParticleSystemAsset = CParticleSystemAsset;

} // namespace psy
