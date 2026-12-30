#include "psy/Pcg32.h"

namespace psy
{

namespace
{

inline constexpr uint64_t kPcg32Multiplier = 6364136223846793005ULL;
inline constexpr float kInvTwoPow24 = 1.0f / 16777216.0f;

} // namespace

CPcg32::CPcg32() noexcept
{
  Seed(kDefaultPcg32Seed, kDefaultPcg32Stream);
}

CPcg32::CPcg32(uint64_t _uSeed, uint64_t _uStream) noexcept
{
  Seed(_uSeed, _uStream);
}

void CPcg32::Seed(uint64_t _uSeed, uint64_t _uStream) noexcept
{
  m_uState = 0ULL;
  m_uInc = (_uStream << 1u) | 1ULL;
  (void)NextUInt32();
  m_uState += _uSeed;
  (void)NextUInt32();
}

uint32_t CPcg32::NextUInt32() noexcept
{
  const uint64_t uOldState = m_uState;
  m_uState = uOldState * kPcg32Multiplier + m_uInc;

  const uint32_t uXorShifted = static_cast<uint32_t>(((uOldState >> 18u) ^ uOldState) >> 27u);
  const uint32_t uRot = static_cast<uint32_t>(uOldState >> 59u);
  return (uXorShifted >> uRot) | (uXorShifted << ((0u - uRot) & 31u));
}

uint32_t CPcg32::NextUInt32Bound(uint32_t _uBound) noexcept
{
  if (_uBound <= 1u)
  {
    return 0u;
  }

  const uint32_t uThreshold = (0u - _uBound) % _uBound;
  for (;;)
  {
    const uint32_t uValue = NextUInt32();
    if (uValue >= uThreshold)
    {
      return uValue % _uBound;
    }
  }
}

float CPcg32::NextFloat01() noexcept
{
  return static_cast<float>(NextUInt32() >> 8u) * kInvTwoPow24;
}

float CPcg32::NextFloatBipolar() noexcept
{
  return NextFloat01() * 2.0f - 1.0f;
}

float CPcg32::NextFloatRange(float _fMin, float _fMax) noexcept
{
  if (_fMax == _fMin)
  {
    return _fMin;
  }
  return _fMin + NextFloat01() * (_fMax - _fMin);
}

uint32_t HashParticleId(uint32_t _uParticleId, uint32_t _uSalt) noexcept
{
  uint32_t uHash = _uParticleId ^ (_uSalt * 0x9E3779B9u + 0x85EBCA6Bu);
  uHash ^= (uHash >> 16u);
  uHash *= 0x7FEB352Du;
  uHash ^= (uHash >> 15u);
  uHash *= 0x846CA68Bu;
  uHash ^= (uHash >> 16u);
  return uHash;
}

float HashParticleFloat01(uint32_t _uParticleId, uint32_t _uSalt) noexcept
{
  return static_cast<float>(HashParticleId(_uParticleId, _uSalt) >> 8u) * kInvTwoPow24;
}

} // namespace psy
