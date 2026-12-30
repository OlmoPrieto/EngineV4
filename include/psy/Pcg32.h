#pragma once

#include <cstdint>
#include <type_traits>

namespace psy
{

inline constexpr uint64_t kDefaultPcg32Seed = 0x853C49E6748FEA9BULL;
inline constexpr uint64_t kDefaultPcg32Stream = 0xDA3E39CB94B95BDBULL;

// Per-instance / per-set deterministic PCG-XSH-RR 64->32 PRNG (O'Neill 2014).
//
// Concurrency & determinism invariants:
// - 16-byte self-contained value type (zero global/static mutable state).
// - Safe for concurrent execution across CJobSystem workers when each ParticleSet owns its own CPcg32.
// - Identical (seed, stream) pairs produce bit-for-bit identical sequences across platforms and runs.
class alignas(16) CPcg32
{
public:
  CPcg32() noexcept;
  explicit CPcg32(uint64_t _uSeed, uint64_t _uStream = kDefaultPcg32Stream) noexcept;

  // Resets internal state deterministically from (_uSeed, _uStream).
  // _uStream selects one of 2^63 independent sequences (internally forced odd: (_uStream << 1) | 1).
  void Seed(uint64_t _uSeed, uint64_t _uStream = kDefaultPcg32Stream) noexcept;

  // Advances state and returns 32 uniformly distributed random bits.
  [[nodiscard]] uint32_t NextUInt32() noexcept;

  // Unbiased uniform integer in [0, _uBound). Returns 0 when _uBound <= 1.
  [[nodiscard]] uint32_t NextUInt32Bound(uint32_t _uBound) noexcept;

  // Uniform IEEE-754 float in [0.0f, 1.0f) with 24-bit mantissa precision ((NextUInt32() >> 8) * 2^-24).
  [[nodiscard]] float NextFloat01() noexcept;

  // Uniform float in [-1.0f, 1.0f).
  [[nodiscard]] float NextFloatBipolar() noexcept;

  // Uniform float in [_fMin, _fMax) (returns _fMin when _fMax == _fMin).
  [[nodiscard]] float NextFloatRange(float _fMin, float _fMax) noexcept;

  [[nodiscard]] uint64_t GetState() const noexcept
  {
    return m_uState;
  }

  [[nodiscard]] uint64_t GetIncrement() const noexcept
  {
    return m_uInc;
  }

  [[nodiscard]] bool operator==(const CPcg32& _roOther) const noexcept
  {
    return (m_uState == _roOther.m_uState) && (m_uInc == _roOther.m_uInc);
  }

  [[nodiscard]] bool operator!=(const CPcg32& _roOther) const noexcept
  {
    return !(*this == _roOther);
  }

private:
  uint64_t m_uState = kDefaultPcg32Seed;
  uint64_t m_uInc = (kDefaultPcg32Stream << 1u) | 1ULL;
};

using Pcg32 = CPcg32;

static_assert(sizeof(CPcg32) == 16u, "CPcg32 must be 16 bytes.");
static_assert(alignof(CPcg32) == 16u, "CPcg32 must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<CPcg32>, "CPcg32 must be trivially copyable.");
static_assert(std::is_standard_layout_v<CPcg32>, "CPcg32 must have standard layout.");

// Stateless deterministic hash from monotonic ParticleID + salt (for ParticleHash / RandomSubUV samplers,
// immune to OverwriteAndPop slot reordering).
[[nodiscard]] uint32_t HashParticleId(uint32_t _uParticleId, uint32_t _uSalt = 0u) noexcept;

// Stateless deterministic float in [0.0f, 1.0f) derived from monotonic ParticleID + salt.
[[nodiscard]] float HashParticleFloat01(uint32_t _uParticleId, uint32_t _uSalt = 0u) noexcept;

} // namespace psy
