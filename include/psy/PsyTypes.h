#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace psy
{

// Cache-line and SIMD/SSBO base alignment for all PSY SoA channels and L1 transient buffers.
inline constexpr size_t kPsyCacheLineBytes = 64u;
inline constexpr size_t kPsyChannelAlignment = 64u;

// Rounds _uBytes up to the next multiple of 64 bytes (returns 0 only when _uBytes == 0).
[[nodiscard]] constexpr size_t AlignUp64(size_t _uBytes) noexcept
{
  return (_uBytes + (kPsyChannelAlignment - 1u)) & ~(kPsyChannelAlignment - 1u);
}

// Compact numeric identifier used to address SoA channels in O(1) without hot-path strings.
using ChannelId = uint16_t;

inline constexpr ChannelId kInvalidChannelId = 0xFFFFu;
inline constexpr uint32_t kMaxChannelIds = 128u;
inline constexpr uint32_t kMaxActiveChannelsPerStore = 64u;
inline constexpr size_t kMaxChannelNameCapacity = 48u;

// Stable particle identity & ribbon segmentation sentinels.
inline constexpr uint32_t kInvalidParticleId = 0u;
inline constexpr uint32_t kFirstParticleId = 1u;
inline constexpr uint32_t kDefaultRibbonId = 0u;

// Attribute scope namespace prefix ("System.", "Set.", "Particle.").
enum class EAttributeNamespace : uint8_t
{
  System = 0u,   // Global effect scalar attribute (1 element per ParticleSystemInstance).
  Set = 1u,      // Emitter/set scalar attribute (1 element per ParticleSet).
  Particle = 2u  // Per-particle SoA scalar channel (maxParticles elements per ParticleSet).
};

// Scalar storage type of an individual SoA channel.
// Vector types (vec2/vec3/vec4) are strictly decomposed into separate contiguous scalar channels.
enum class EChannelScalarType : uint8_t
{
  Float32 = 0u,
  UInt32 = 1u,
  Int32 = 2u
};

[[nodiscard]] constexpr size_t GetScalarTypeByteSize(EChannelScalarType _eType) noexcept
{
  (void)_eType;
  return sizeof(uint32_t);
}

// Dual memory compaction strategy (no boolean "alive" channel).
enum class ECompactionMode : uint8_t
{
  // Live particles remain contiguous in [0 .. aliveCount - 1].
  // Killing index i overwrites it with aliveCount - 1 and decrements aliveCount.
  OverwriteAndPop = 0u,

  // Preserves chronological birth order for RenderModule:Ribbon.
  // Interior nodes that expire before head are hidden (Flags / ColorA = 0) until popped from head.
  RingBufferFIFO = 1u
};

// Behaviour when spawning would exceed maxParticles.
enum class EOverflowPolicy : uint8_t
{
  // Rejects excess spawns once occupied capacity reaches maxParticles (default).
  DropNew = 0u,

  // RingBufferFIFO: O(1) overwrite of head.
  // OverwriteAndPop: overwrites the live particle(s) with minimum ParticleID upon reaching maxParticles.
  RecycleOldest = 1u
};

// Bitmask values stored in the built-in "Particle.Flags" (UInt32) channel.
inline constexpr uint32_t kParticleFlagNone = 0u;
inline constexpr uint32_t kParticleFlagVisible = 1u << 0u;
inline constexpr uint32_t kParticleFlagHiddenDead = 1u << 1u;

// Canonical built-in scalar ChannelIds pre-registered in every CChannelRegistry.
// Custom user channels ("System.*", "Set.*", "Particle.*") receive IDs >= EBuiltInChannel::Count.
enum class EBuiltInChannel : ChannelId
{
  // Particle identity & visibility control ("Particle.*").
  ParticleId = 0u, // "Particle.ParticleID" (UInt32, monotonic)
  RibbonId = 1u,   // "Particle.RibbonId" / "Particle.ribbonId" (UInt32)
  Flags = 2u,      // "Particle.Flags" (UInt32, default kParticleFlagVisible)

  // Particle lifetime ("Particle.*").
  Age = 3u,        // "Particle.Age" (Float32, default 0.0f)
  Lifetime = 4u,   // "Particle.Lifetime" (Float32, default 1.0f)

  // Particle kinematics decomposed per scalar component ("Particle.*").
  PosX = 5u,
  PosY = 6u,
  PosZ = 7u,
  VelX = 8u,
  VelY = 9u,
  VelZ = 10u,
  AccX = 11u,
  AccY = 12u,
  AccZ = 13u,

  // Particle linear HDR RGBA color ("Particle.*").
  ColorR = 14u,
  ColorG = 15u,
  ColorB = 16u,
  ColorA = 17u,

  // Particle 3D size / scale ("Particle.*").
  SizeX = 18u,
  SizeY = 19u,
  SizeZ = 20u,

  // Particle 3D orientation quaternion, 2D billboard roll & angular velocity ("Particle.*").
  RotX = 21u,
  RotY = 22u,
  RotZ = 23u,
  RotW = 24u,
  Roll = 25u,
  AngVelX = 26u,
  AngVelY = 27u,
  AngVelZ = 28u,

  // Particle flipbook / sub-UV frame index ("Particle.*").
  SubUvFrame = 29u,

  // Emitter / Set scalar attributes ("Set.*").
  SetAge = 30u,
  SetDuration = 31u,
  SetSpawnRateScale = 32u,

  // Effect / System scalar attributes ("System.*").
  SystemAge = 33u,
  SystemDuration = 34u,
  SystemDeltaTime = 35u,

  Count = 36u
};

[[nodiscard]] constexpr ChannelId ToChannelId(EBuiltInChannel _eChannel) noexcept
{
  return static_cast<ChannelId>(_eChannel);
}

static_assert(static_cast<uint32_t>(EBuiltInChannel::Count) < kMaxChannelIds,
              "Built-in PSY channels must leave room for dynamic custom channels.");

// Half-open contiguous index interval [m_uOffset, m_uOffset + m_uCount) inside a CChannelStore.
struct SSpanRange
{
  uint32_t m_uOffset = 0u;
  uint32_t m_uCount = 0u;
};

using SpanRange = SSpanRange;

static_assert(sizeof(SSpanRange) == 8u, "SSpanRange must be 8 bytes.");
static_assert(std::is_trivially_copyable_v<SSpanRange>, "SSpanRange must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSpanRange>, "SSpanRange must have standard layout.");

// Flat POD compaction view exposing 0, 1, or 2 contiguous particle ranges without virtuals or callbacks:
// - OverwriteAndPop: 1 span [0, aliveCount) when non-empty.
// - RingBufferFIFO:  1 span [head, head + count) without wrap, or 2 spans [head, capacity) and [0, tail) on wrap.
struct SActiveSpans
{
  static constexpr uint32_t kMaxSpans = 2u;

  SSpanRange m_aoSpans[kMaxSpans]{};
  uint32_t m_uSpanCount = 0u;

  [[nodiscard]] constexpr uint32_t TotalCount() const noexcept
  {
    uint32_t uTotal = 0u;
    const uint32_t uLimit = (m_uSpanCount <= kMaxSpans) ? m_uSpanCount : kMaxSpans;
    for (uint32_t uIdx = 0u; uIdx < uLimit; ++uIdx)
    {
      uTotal += m_aoSpans[uIdx].m_uCount;
    }
    return uTotal;
  }

  [[nodiscard]] constexpr bool IsEmpty() const noexcept
  {
    return TotalCount() == 0u;
  }
};

using ActiveSpans = SActiveSpans;

static_assert(sizeof(SActiveSpans) == 20u, "SActiveSpans must remain a 20-byte flat POD.");
static_assert(std::is_trivially_copyable_v<SActiveSpans>, "SActiveSpans must be trivially copyable.");
static_assert(std::is_standard_layout_v<SActiveSpans>, "SActiveSpans must have standard layout.");

// Single L1-sized sub-slice yielded while iterating an SActiveSpans in fixed SIMD chunks.
struct SSpanChunk
{
  uint32_t m_uOffset = 0u;
  uint32_t m_uCount = 0u;
  uint32_t m_uSpanIndex = 0u;
  uint32_t m_uChunkIndex = 0u;
};

static_assert(sizeof(SSpanChunk) == 16u, "SSpanChunk must be 16 bytes.");
static_assert(std::is_trivially_copyable_v<SSpanChunk>, "SSpanChunk must be trivially copyable.");

// Zero-overhead POD cursor that partitions SActiveSpans into contiguous chunks of <= m_uChunkSize
// (typically 64 or 128 particles) with zero virtual dispatch and zero std::function.
struct SSpanChunkCursor
{
  SActiveSpans m_oSpans{};
  uint32_t m_uChunkSize = 128u;
  uint32_t m_uCurrentSpan = 0u;
  uint32_t m_uConsumedInSpan = 0u;
  uint32_t m_uEmittedChunks = 0u;

  constexpr SSpanChunkCursor() noexcept = default;

  constexpr SSpanChunkCursor(const SActiveSpans& _roSpans, uint32_t _uChunkSize = 128u) noexcept
    : m_oSpans(_roSpans),
      m_uChunkSize((_uChunkSize > 0u) ? _uChunkSize : 128u)
  {
  }

  [[nodiscard]] constexpr bool Next(SSpanChunk& _roOutChunk) noexcept
  {
    const uint32_t uSpanLimit =
        (m_oSpans.m_uSpanCount <= SActiveSpans::kMaxSpans) ? m_oSpans.m_uSpanCount : SActiveSpans::kMaxSpans;

    while (m_uCurrentSpan < uSpanLimit)
    {
      const SSpanRange& roSpan = m_oSpans.m_aoSpans[m_uCurrentSpan];
      if (m_uConsumedInSpan >= roSpan.m_uCount)
      {
        ++m_uCurrentSpan;
        m_uConsumedInSpan = 0u;
        continue;
      }

      const uint32_t uRemaining = roSpan.m_uCount - m_uConsumedInSpan;
      const uint32_t uTake = (uRemaining < m_uChunkSize) ? uRemaining : m_uChunkSize;

      _roOutChunk.m_uOffset = roSpan.m_uOffset + m_uConsumedInSpan;
      _roOutChunk.m_uCount = uTake;
      _roOutChunk.m_uSpanIndex = m_uCurrentSpan;
      _roOutChunk.m_uChunkIndex = m_uEmittedChunks++;

      m_uConsumedInSpan += uTake;
      if (m_uConsumedInSpan >= roSpan.m_uCount)
      {
        ++m_uCurrentSpan;
        m_uConsumedInSpan = 0u;
      }
      return true;
    }

    return false;
  }
};

static_assert(std::is_trivially_copyable_v<SSpanChunkCursor>, "SSpanChunkCursor must be trivially copyable.");

} // namespace psy
