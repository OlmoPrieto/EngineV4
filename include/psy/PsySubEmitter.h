#pragma once

#include "core/math/Vec3.h"
#include "psy/EventRingBuffer.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/PsyTypes.h"

#include <cstdint>
#include <type_traits>

namespace psy
{

// -----------------------------------------------------------------------------
// Event Handler / Sub-Emitter Flags & Compiled Runtime Payloads (F6-04a)
// -----------------------------------------------------------------------------

// Bitfield flags controlling inheritance & matching in SPsyEventHandlerDesc.
inline constexpr uint8_t kEventHandlerFlagInheritPosition = 1u << 0u;
inline constexpr uint8_t kEventHandlerFlagInheritColor = 1u << 1u;
inline constexpr uint8_t kEventHandlerFlagInheritRibbonId = 1u << 2u;
inline constexpr uint8_t kEventHandlerFlagAlignVelocityToNormal = 1u << 3u;
inline constexpr uint8_t kEventHandlerFlagMatchAnyCustomId = 1u << 4u;

// Compiled 48-byte, 16B-aligned POD payload for an Event Handler / Sub-Emitter (PLAN_PSY.md §6.1).
//
// Ownership & concurrency invariants:
// - Allocated inside CParticleSystemAsset::m_vctCompiledPayloads (pointer-stable, zero heap per frame).
// - Executed in Tick Step 2 via ExecutePsyEventHandler (ParticleEmitterFn) on the child ParticleSet's worker.
// - Reads EXCLUSIVELY from the parent set's frozen readBuffer (CEventRingBuffer::GetReadSpans) populated in
//   step N - 1, while the parent set concurrently writes ONLY to its writeBuffer — strictly zero locks,
//   zero per-particle mutexes, and zero data races under CJobSystem::ParallelFor.
// - Enforces m_uMaxEventsPerStep and m_uMaxSpawnsPerStep hard caps to prevent exponential spawn blowups.
struct alignas(16) SPsyEventHandlerDesc
{
  // Block 0 (16 B)
  core::math::Vec3 m_v3PositionOffset = core::math::Vec3::Zero();
  float m_fInheritVelocityFactor = 0.0f;

  // Block 1 (16 B)
  float m_fSpawnProbability = 1.0f;
  float m_fNormalSpeed = 0.0f;
  uint32_t m_uSpawnCountMin = 1u;
  uint32_t m_uSpawnCountMax = 1u;

  // Block 2 (16 B)
  uint32_t m_uMaxEventsPerStep = kDefaultMaxEventsPerStep;
  uint32_t m_uMaxSpawnsPerStep = kDefaultMaxEventSpawnsPerStep;
  uint16_t m_uSourceSetIndex = kInvalidSetIndex;
  EParticleEventType m_eEventType = EParticleEventType::Death;
  uint8_t m_uCustomEventId = 0u;
  uint8_t m_uFlags = kEventHandlerFlagInheritPosition;
  uint8_t m_auPad[3]{};

  [[nodiscard]] constexpr bool InheritsPosition() const noexcept
  {
    return (m_uFlags & kEventHandlerFlagInheritPosition) != 0u;
  }

  [[nodiscard]] constexpr bool InheritsColor() const noexcept
  {
    return (m_uFlags & kEventHandlerFlagInheritColor) != 0u;
  }

  [[nodiscard]] constexpr bool InheritsRibbonId() const noexcept
  {
    return (m_uFlags & kEventHandlerFlagInheritRibbonId) != 0u;
  }

  [[nodiscard]] constexpr bool AlignsVelocityToNormal() const noexcept
  {
    return (m_uFlags & kEventHandlerFlagAlignVelocityToNormal) != 0u;
  }

  [[nodiscard]] constexpr bool MatchesAnyCustomId() const noexcept
  {
    return (m_uFlags & kEventHandlerFlagMatchAnyCustomId) != 0u;
  }

  constexpr void SetFlag(uint8_t _uBit, bool _bEnabled) noexcept
  {
    if (_bEnabled)
    {
      m_uFlags = static_cast<uint8_t>(m_uFlags | _uBit);
    }
    else
    {
      m_uFlags = static_cast<uint8_t>(m_uFlags & static_cast<uint8_t>(~_uBit));
    }
  }
};

static_assert(sizeof(SPsyEventHandlerDesc) == 48u, "SPsyEventHandlerDesc must be 48 bytes.");
static_assert(alignof(SPsyEventHandlerDesc) == 16u, "SPsyEventHandlerDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyEventHandlerDesc>,
              "SPsyEventHandlerDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SPsyEventHandlerDesc>,
              "SPsyEventHandlerDesc must be trivially destructible.");
static_assert(std::is_standard_layout_v<SPsyEventHandlerDesc>,
              "SPsyEventHandlerDesc must have standard layout.");

// Compiled 16-byte, 16B-aligned POD payload for an Updater module that emits Location or Custom events
// from live particles into the owning ParticleSet's writeBuffer (SParticleSimContext::m_pWriteEventBuffer).
struct alignas(16) SPsyLocationEventGeneratorDesc
{
  float m_fIntervalSeconds = 0.0f;
  float m_fMinSpeed = 0.0f;
  uint32_t m_uMaxEventsPerStep = kDefaultMaxLocationEventsPerStep;
  EParticleEventType m_eEventType = EParticleEventType::Location;
  uint8_t m_uCustomEventId = 0u;
  uint8_t m_auPad[2]{};
};

static_assert(sizeof(SPsyLocationEventGeneratorDesc) == 16u,
              "SPsyLocationEventGeneratorDesc must be 16 bytes.");
static_assert(alignof(SPsyLocationEventGeneratorDesc) == 16u,
              "SPsyLocationEventGeneratorDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyLocationEventGeneratorDesc>,
              "SPsyLocationEventGeneratorDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SPsyLocationEventGeneratorDesc>,
              "SPsyLocationEventGeneratorDesc must be trivially destructible.");
static_assert(std::is_standard_layout_v<SPsyLocationEventGeneratorDesc>,
              "SPsyLocationEventGeneratorDesc must have standard layout.");

// -----------------------------------------------------------------------------
// Static Sub-Emitter Dependency Graph Validation (Cycle & Max-Depth Guard)
// -----------------------------------------------------------------------------

// Result of validating the directed set-to-set event graph of a CParticleSystemAsset.
// Computed with zero heap allocations using fixed stack arrays over <= kMaxParticleSetsPerSystem nodes.
struct SSubEmitterGraphValidation
{
  bool m_bValid = true;
  bool m_bHasCycle = false;
  bool m_bDepthExceeded = false;
  bool m_bInvalidSourceSet = false;
  uint16_t m_uOffendingSetIndex = kInvalidSetIndex;
  uint16_t m_uOffendingSourceIndex = kInvalidSetIndex;
  uint32_t m_uMaxObservedDepth = 0u;
};

static_assert(std::is_trivially_copyable_v<SSubEmitterGraphValidation>,
              "SSubEmitterGraphValidation must be trivially copyable.");

// Validates that all event handlers (both m_vctEventHandlers and legacy m_uEventSourceSetIndex) in
// _roAsset reference valid parent sets, contain no cycles (including self-loops), and do not exceed
// _uMaxAllowedDepth (clamped to [1, kMaxSubEmitterDepth]). Zero heap allocations.
[[nodiscard]] SSubEmitterGraphValidation ValidateSubEmitterGraph(
    const CParticleSystemAsset& _roAsset,
    uint32_t _uMaxAllowedDepth = kDefaultMaxSubEmitterDepth) noexcept;

// Converts a cold-path SPsyEventHandlerAuthoringDesc into a runtime SPsyEventHandlerDesc POD.
[[nodiscard]] SPsyEventHandlerDesc CompileEventHandlerDesc(
    const SPsyEventHandlerAuthoringDesc& _roAuthoring) noexcept;

// -----------------------------------------------------------------------------
// Runtime Entry Points & Asset Binding (Zero Virtuals, Zero Heap Per Frame)
// -----------------------------------------------------------------------------

// ParticleEmitterFn compatible with SParticleEmitterBinding.
// Expects _pEmitterPayload to point to a valid SPsyEventHandlerDesc.
// Reads events strictly from the parent set's frozen readBuffer, spawns batches via
// _roCtx.EmitBatchImmediate (which runs Step 3 Initializers on newborns), and applies
// position/velocity/color/ribbonId inheritance respecting parent & child ESimulationSpace.
void ExecutePsyEventHandler(
    const void* _pEmitterPayload,
    SEmissionContext& _roCtx) noexcept;

[[nodiscard]] inline SParticleEmitterBinding MakePsyEventHandlerBinding(
    const SPsyEventHandlerDesc* _pDesc) noexcept
{
  return SParticleEmitterBinding{&ExecutePsyEventHandler, _pDesc};
}

// ParticleModuleExecuteFn compatible with SParticleModuleBinding (Updater stage).
// Expects _pModulePayload to point to a valid SPsyLocationEventGeneratorDesc.
// Writes events exclusively to _roCtx.m_pWriteEventBuffer (zero data races).
void ExecutePsyLocationEventGenerator(
    const void* _pModulePayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

[[nodiscard]] inline SParticleModuleBinding MakePsyLocationEventGeneratorBinding(
    const SPsyLocationEventGeneratorDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecutePsyLocationEventGenerator, _pDesc};
}

// Compiles all m_vctEventHandlers across _roAsset's sets into _roAsset's 16B-aligned compiled
// payload arena and appends their SParticleEmitterBindings to each child set's m_vctEmitters.
// Returns false if ValidateSubEmitterGraph() fails or payload allocation fails.
[[nodiscard]] bool BindSubEmitterHandlers(CParticleSystemAsset& _roAsset) noexcept;

} // namespace psy
