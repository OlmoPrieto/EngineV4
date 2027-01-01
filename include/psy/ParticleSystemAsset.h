#pragma once

#include "assets/AssetTypes.h"
#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ChannelStore.h"
#include "psy/DataProvider.h"
#include "psy/EventRingBuffer.h"
#include "psy/ParticleStorage.h"
#include "psy/Pcg32.h"
#include "psy/PsyClock.h"
#include "psy/PsyCutout.h"
#include "psy/PsyLut.h"
#include "psy/PsyTypes.h"
#include "psy/TransientBuffer.h"
#include "psy/VfxBlackboard.h"
#include "scene/SceneHandles.h"

#include <cstddef>
#include <cstdint>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace psy
{

// Generational 32-bit handles shared directly with scene::SceneHandles (F0-02 / F1-02 / F6-04b).
using ParticleSystemAssetHandle = scene::ParticleEffectHandle;
using ParticleSystemInstanceHandle = scene::ParticleEmitterHandle;

inline constexpr uint32_t kPsySchemaVersion = 1u;
inline constexpr uint32_t kMaxParticleSetsPerSystem = 32u;
inline constexpr uint32_t kMaxBurstsPerEmitter = 8u;
inline constexpr uint32_t kDefaultMaxSubEmitterDepth = 4u;
inline constexpr uint32_t kMaxSubEmitterDepth = 8u;
inline constexpr uint32_t kDefaultMaxEventsPerStep = 64u;
inline constexpr uint32_t kDefaultMaxEventSpawnsPerStep = 256u;
inline constexpr uint32_t kDefaultMaxLocationEventsPerStep = 64u;
inline constexpr uint16_t kInvalidSetIndex = 0xFFFFu;
inline constexpr uint16_t kInvalidModuleIndex = 0xFFFFu;

// 16-byte aligned POD storage block used by CParticleSystemAsset's compiled module payload arena.
// Guarantees 16-byte alignment for SIMD/Vec4 module descriptors and pointer stability on asset moves.
struct alignas(16) SPsyPayloadBlock16
{
  uint64_t m_auWords[2]{};
};

static_assert(sizeof(SPsyPayloadBlock16) == 16u, "SPsyPayloadBlock16 must be 16 bytes.");
static_assert(alignof(SPsyPayloadBlock16) == 16u, "SPsyPayloadBlock16 must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyPayloadBlock16>, "SPsyPayloadBlock16 must be trivially copyable.");

// Per-set runtime burst tracking state (inline POD, zero heap allocations per frame).
// Automatically reset on Restart(), Play() from Stopped, KillSetImmediate(), and set loop wrap.
struct SPsyBurstRuntimeState
{
  uint32_t m_auCyclesFired[kMaxBurstsPerEmitter]{};
  uint32_t m_uLastObservedLoopCount = 0u;

  constexpr void Reset() noexcept
  {
    for (uint32_t uIdx = 0u; uIdx < kMaxBurstsPerEmitter; ++uIdx)
    {
      m_auCyclesFired[uIdx] = 0u;
    }
    m_uLastObservedLoopCount = 0u;
  }
};

static_assert(std::is_trivially_copyable_v<SPsyBurstRuntimeState>,
              "SPsyBurstRuntimeState must be trivially copyable.");

// Declarative pipeline stage of a module authored in a .psy JSON document.
enum class EPsyModuleStage : uint8_t
{
  Emitter = 0u,
  Initializer = 1u,
  Updater = 2u,
  Render = 3u
};

// Named scalar curve LUT owned by a CParticleSystemAsset (pre-baked on load).
struct SNamedCurveLut
{
  std::string m_sName;
  CCurveLut m_oLut{};
};

// Named linear HDR RGBA color gradient LUT owned by a CParticleSystemAsset (pre-baked on load).
struct SNamedColorGradientLut
{
  std::string m_sName;
  CColorGradientLut m_oLut{};
};

// Generic scalar/vector/string parameter parsed from a declarative .psy module (zero nlohmann::json leakage).
struct SPsyModuleParam
{
  std::string m_sName;
  core::math::Vec4 m_v4Value = core::math::Vec4::Zero();
  float m_afExtraValues[4]{0.0f, 0.0f, 0.0f, 0.0f};
  uint8_t m_uComponentCount = 1u;
  bool m_bIsString = false;
  std::string m_sStringValue{};

  [[nodiscard]] float GetComponent(uint32_t _uIndex) const noexcept
  {
    switch (_uIndex)
    {
      case 0u: return m_v4Value.m_fX;
      case 1u: return m_v4Value.m_fY;
      case 2u: return m_v4Value.m_fZ;
      case 3u: return m_v4Value.m_fW;
      case 4u: return m_afExtraValues[0u];
      case 5u: return m_afExtraValues[1u];
      case 6u: return m_afExtraValues[2u];
      case 7u: return m_afExtraValues[3u];
      default: return 0.0f;
    }
  }
};

// Cold-path declarative module descriptor parsed from .psy JSON for F6-02a/b/c and F6-03 binding.
struct SPsyModuleDesc
{
  EPsyModuleStage m_eStage = EPsyModuleStage::Updater;
  std::string m_sType;
  std::string m_sTargetChannel;
  std::string m_sLutName;
  std::string m_sExpression;
  std::vector<SPsyModuleParam> m_vctParams{};
  SPsyCutoutPolygon m_oCutout{};
  bool m_bHasCutoutConfig = false;
};

// Expression declared in a .psy asset; source is preserved and m_vctBytecode is populated by the
// extensible F6-02c compiler hook during load/reload.
struct SPsyExpressionRecord
{
  std::string m_sName;
  std::string m_sSource;
  std::string m_sTargetChannel;
  uint16_t m_uSetIndex = kInvalidSetIndex;
  uint16_t m_uModuleIndex = kInvalidModuleIndex;
  EPsyModuleStage m_eStage = EPsyModuleStage::Updater;
  bool m_bCompiled = false;
  std::vector<uint8_t> m_vctBytecode{};
};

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

// Explicit frustum-culling behaviour when a system's world AABB lies outside the camera frustum (F6-04a).
enum class ECullPolicy : uint8_t
{
  // Skip render submission only; continue simulating normally every frame.
  SkipRenderOnly = 0u,

  // Skip render submission AND pause simulation ticks while culled; resumes automatically when visible.
  PauseSimulation = 1u,

  // Always simulate and render regardless of frustum visibility (e.g. global weather / UI VFX).
  AlwaysSimulateAndRender = 2u
};

// Cold-path declarative event handler / sub-emitter entry authored in .psy JSON ("eventHandlers" / "subEmitters").
// Compiled into 16B-aligned POD SPsyEventHandlerDesc inside CParticleSystemAsset::m_vctCompiledPayloads.
struct SPsyEventHandlerAuthoringDesc
{
  std::string m_sSourceSetName;
  uint16_t m_uSourceSetIndex = kInvalidSetIndex;
  EParticleEventType m_eEventType = EParticleEventType::Death;
  uint8_t m_uCustomEventId = 0u;
  bool m_bMatchAnyCustomId = false;

  uint32_t m_uSpawnCountMin = 1u;
  uint32_t m_uSpawnCountMax = 1u;
  float m_fSpawnProbability = 1.0f;

  bool m_bInheritPosition = true;
  float m_fInheritVelocityFactor = 0.0f;
  bool m_bInheritColor = false;
  bool m_bInheritRibbonId = false;
  bool m_bAlignVelocityToNormal = false;
  float m_fNormalSpeed = 0.0f;
  core::math::Vec3 m_v3PositionOffset = core::math::Vec3::Zero();

  // Safety caps bounding per-step work and preventing exponential sub-emitter explosions.
  uint32_t m_uMaxEventsPerStep = kDefaultMaxEventsPerStep;
  uint32_t m_uMaxSpawnsPerStep = kDefaultMaxEventSpawnsPerStep;
};

class CParticleSystemAsset;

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
  const CParticleSystemAsset* m_pAsset = nullptr;
  // Owning set's write-only event ring buffer (exclusive to this set's worker during ParallelFor).
  CEventRingBuffer* m_pWriteEventBuffer = nullptr;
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
  SPsyBurstRuntimeState* m_pBurstState = nullptr;
  uint32_t m_uSetLoopCount = 0u;
  const CParticleSystemAsset* m_pAsset = nullptr;
  uint32_t m_uEventsConsumed = 0u;
  uint32_t m_uEventSpawns = 0u;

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
  std::string m_sName;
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
  bool m_bEmitBirthEvents = false;
  bool m_bEmitDeathEvents = false;
  bool m_bEmitLocationEvents = false;
  float m_fLocationEventInterval = 0.0f;
  uint32_t m_uMaxLocationEventsPerStep = kDefaultMaxLocationEventsPerStep;

  // Baseline declarative emission controls (complemented by m_vctEmitters and m_vctEventHandlers).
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
  std::vector<SPsyEventHandlerAuthoringDesc> m_vctEventHandlers{};
  std::vector<SPsyModuleDesc> m_vctDeclarativeModules{};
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
  float m_fDynamicBoundsPadding = 0.0f;
  ECullPolicy m_eCullPolicy = ECullPolicy::SkipRenderOnly;
  uint32_t m_uMaxSubEmitterDepth = kDefaultMaxSubEmitterDepth;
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

  CParticleSystemAsset(const CParticleSystemAsset& _roOther);
  CParticleSystemAsset& operator=(const CParticleSystemAsset& _roOther);

  CParticleSystemAsset(CParticleSystemAsset&&) noexcept = default;
  CParticleSystemAsset& operator=(CParticleSystemAsset&&) noexcept = default;

  // Resets the asset back to a clean default empty state (m_uSchemaVersion = 1, m_uContentVersion = 1).
  void Reset() noexcept;

  void SetSchemaVersion(uint32_t _uSchemaVersion) noexcept
  {
    m_uSchemaVersion = _uSchemaVersion;
  }

  [[nodiscard]] uint32_t GetSchemaVersion() const noexcept
  {
    return m_uSchemaVersion;
  }

  // Monotonic content version incremented on every successful hot-reload swap so live
  // CParticleSystemInstances can detect layout/definition updates and safely re-bind.
  [[nodiscard]] uint32_t GetContentVersion() const noexcept
  {
    return m_uContentVersion;
  }

  void SetContentVersion(uint32_t _uContentVersion) noexcept
  {
    m_uContentVersion = (_uContentVersion != 0u) ? _uContentVersion : 1u;
  }

  uint32_t BumpContentVersion() noexcept
  {
    ++m_uContentVersion;
    if (m_uContentVersion == 0u)
    {
      m_uContentVersion = 1u;
    }
    return m_uContentVersion;
  }

  void SetName(std::string_view _svName)
  {
    m_sName.assign(_svName.begin(), _svName.end());
  }

  [[nodiscard]] std::string_view GetName() const noexcept
  {
    return m_sName;
  }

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

  // Pre-baked scalar curve LUT table owned by this asset.
  static constexpr uint32_t kInvalidLutIndex = 0xFFFFFFFFu;
  uint32_t AddCurveLut(std::string_view _svName, const CCurveLut& _roLut);
  [[nodiscard]] const CCurveLut* FindCurveLut(std::string_view _svName) const noexcept;
  [[nodiscard]] uint32_t FindCurveLutIndex(std::string_view _svName) const noexcept;
  [[nodiscard]] const std::vector<SNamedCurveLut>& GetCurveLuts() const noexcept
  {
    return m_vctCurves;
  }
  void ClearCurveLuts() noexcept
  {
    m_vctCurves.clear();
  }

  // Pre-baked linear HDR RGBA color gradient LUT table owned by this asset.
  uint32_t AddColorGradientLut(std::string_view _svName, const CColorGradientLut& _roLut);
  [[nodiscard]] const CColorGradientLut* FindColorGradientLut(std::string_view _svName) const noexcept;
  [[nodiscard]] uint32_t FindColorGradientLutIndex(std::string_view _svName) const noexcept;
  [[nodiscard]] const std::vector<SNamedColorGradientLut>& GetColorGradientLuts() const noexcept
  {
    return m_vctColorGradients;
  }
  void ClearColorGradientLuts() noexcept
  {
    m_vctColorGradients.clear();
  }

  // Expression declarations extracted from .psy (compiled via F6-02c hook when bound).
  uint32_t AddExpression(SPsyExpressionRecord _oRecord);
  [[nodiscard]] const std::vector<SPsyExpressionRecord>& GetExpressions() const noexcept
  {
    return m_vctExpressions;
  }
  [[nodiscard]] std::vector<SPsyExpressionRecord>& GetMutableExpressions() noexcept
  {
    return m_vctExpressions;
  }
  void ClearExpressions() noexcept
  {
    m_vctExpressions.clear();
  }

  // Compiled module/emitter payload arena owned by this asset (16B-aligned, zero virtuals).
  // Call ReserveCompiledPayloadBytes() with the exact total byte budget BEFORE calling
  // AllocateCompiledPayload<T>() so the backing vector never reallocates while taking pointers.
  void ClearCompiledPayloads() noexcept
  {
    m_vctCompiledPayloads.clear();
  }

  void ReserveCompiledPayloadBytes(size_t _uTotalBytes)
  {
    const size_t uBlocks = (_uTotalBytes + sizeof(SPsyPayloadBlock16) - 1u) / sizeof(SPsyPayloadBlock16);
    m_vctCompiledPayloads.reserve(uBlocks);
  }

  template <typename TPayload>
  [[nodiscard]] TPayload* AllocateCompiledPayload(const TPayload& _roValue) noexcept
  {
    static_assert(std::is_trivially_copyable_v<TPayload>,
                  "Compiled PSY module payloads must be trivially copyable PODs.");
    static_assert(std::is_trivially_destructible_v<TPayload>,
                  "Compiled PSY module payloads must be trivially destructible.");
    static_assert(alignof(TPayload) <= alignof(SPsyPayloadBlock16),
                  "Compiled PSY module payloads must have alignment <= 16 bytes.");

    const size_t uBlocksNeeded =
        (sizeof(TPayload) + sizeof(SPsyPayloadBlock16) - 1u) / sizeof(SPsyPayloadBlock16);
    if ((m_vctCompiledPayloads.size() + uBlocksNeeded) > m_vctCompiledPayloads.capacity())
    {
      return nullptr;
    }

    const size_t uStartBlock = m_vctCompiledPayloads.size();
    m_vctCompiledPayloads.resize(uStartBlock + uBlocksNeeded);
    return ::new (static_cast<void*>(m_vctCompiledPayloads.data() + uStartBlock)) TPayload(_roValue);
  }

  [[nodiscard]] size_t GetCompiledPayloadBytes() const noexcept
  {
    return m_vctCompiledPayloads.size() * sizeof(SPsyPayloadBlock16);
  }

  // Resolves effective simulation space for set _uSetIndex (respecting m_bOverrideSimulationSpace).
  [[nodiscard]] ESimulationSpace ResolveSetSimulationSpace(uint32_t _uSetIndex) const noexcept;

  // Validates durations, chunk sizes, channel IDs against m_oChannelRegistry, and event source set indices.
  [[nodiscard]] bool Validate() const noexcept;

private:
  uint32_t m_uSchemaVersion = kPsySchemaVersion;
  uint32_t m_uContentVersion = 1u;
  std::string m_sName;
  SParticleSystemConfig m_oConfig{};
  CChannelRegistry m_oChannelRegistry{};
  std::vector<SParticleSetAssetDesc> m_vctSets{};
  std::vector<SNamedCurveLut> m_vctCurves{};
  std::vector<SNamedColorGradientLut> m_vctColorGradients{};
  std::vector<SPsyExpressionRecord> m_vctExpressions{};
  std::vector<SPsyPayloadBlock16> m_vctCompiledPayloads{};
};

using ParticleSystemAsset = CParticleSystemAsset;

} // namespace psy

// Binds psy::CParticleSystemAsset directly to scene::ParticleEffectHandle (scene::ParticleEffectTag).
ASSETS_BIND_HANDLE_TAG(psy::CParticleSystemAsset, scene::ParticleEffectTag)
