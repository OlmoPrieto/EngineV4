#include "psy/PsySamplers.h"

#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "psy/Pcg32.h"
#include "psy/PsyClock.h"
#include "psy/PsyEmitter.h"

#include <cmath>
#include <cstring>

namespace psy
{

namespace
{

inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kMinBoxMullerU1 = 1.0e-7f;
inline constexpr float kMinForceEpsilon = 1.0e-4f;
inline constexpr float kMinCurlEpsilon = 1.0e-4f;

[[nodiscard]] inline bool IsFiniteFloat(float _fVal) noexcept
{
  return std::isfinite(_fVal);
}

[[nodiscard]] inline float SanitizeFinite(float _fVal, float _fFallback = 0.0f) noexcept
{
  return std::isfinite(_fVal) ? _fVal : _fFallback;
}

[[nodiscard]] inline float Clamp01Safe(float _fVal) noexcept
{
  if (_fVal > 0.0f)
  {
    return (_fVal < 1.0f) ? _fVal : 1.0f;
  }
  return 0.0f;
}

[[nodiscard]] inline core::math::Vec3 RotateByOrthonormal(
    const core::math::Mat4& _rm4NoScale,
    const core::math::Vec3& _rv3Dir) noexcept
{
  return _rm4NoScale.TransformDirection(_rv3Dir);
}

[[nodiscard]] inline core::math::Vec3 RotateByOrthonormalInverse(
    const core::math::Mat4& _rm4NoScale,
    const core::math::Vec3& _rv3Dir) noexcept
{
  const core::math::Vec4& rv4Col0 = _rm4NoScale[0u];
  const core::math::Vec4& rv4Col1 = _rm4NoScale[1u];
  const core::math::Vec4& rv4Col2 = _rm4NoScale[2u];
  return core::math::Vec3(
      (rv4Col0.m_fX * _rv3Dir.m_fX) + (rv4Col0.m_fY * _rv3Dir.m_fY) + (rv4Col0.m_fZ * _rv3Dir.m_fZ),
      (rv4Col1.m_fX * _rv3Dir.m_fX) + (rv4Col1.m_fY * _rv3Dir.m_fY) + (rv4Col1.m_fZ * _rv3Dir.m_fZ),
      (rv4Col2.m_fX * _rv3Dir.m_fX) + (rv4Col2.m_fY * _rv3Dir.m_fY) + (rv4Col2.m_fZ * _rv3Dir.m_fZ));
}

[[nodiscard]] inline core::math::Vec3 TransformPointLocalToWorld(
    const core::math::Mat4& _rm4World,
    const core::math::Vec3& _rv3LocalPos) noexcept
{
  return _rm4World.TransformPoint(_rv3LocalPos);
}

[[nodiscard]] inline core::math::Vec3 TransformPointWorldToLocal(
    const core::math::Mat4& _rm4World,
    const core::math::Vec3& _rv3WorldPos) noexcept
{
  const core::math::Mat4 m4NoScale = RemoveTransformScale(_rm4World);
  const core::math::Vec3 v3Origin(
      _rm4World[3u].m_fX,
      _rm4World[3u].m_fY,
      _rm4World[3u].m_fZ);
  return RotateByOrthonormalInverse(m4NoScale, _rv3WorldPos - v3Origin);
}

// Stateless 32-bit integer finalizer for Simplex Noise hashing.
[[nodiscard]] inline uint32_t HashMix32(uint32_t _uX) noexcept
{
  _uX ^= _uX >> 16u;
  _uX *= 0x7FEB352Du;
  _uX ^= _uX >> 15u;
  _uX *= 0x846CA68Bu;
  _uX ^= _uX >> 16u;
  return _uX;
}

[[nodiscard]] inline uint32_t Hash1D(int32_t _iX, uint32_t _uSeed) noexcept
{
  return HashMix32(static_cast<uint32_t>(_iX) ^ (_uSeed * 0x9E3779B9u));
}

[[nodiscard]] inline uint32_t Hash3D(int32_t _iX, int32_t _iY, int32_t _iZ, uint32_t _uSeed) noexcept
{
  uint32_t uH = static_cast<uint32_t>(_iX) * 374761393u;
  uH += static_cast<uint32_t>(_iY) * 668265263u;
  uH += static_cast<uint32_t>(_iZ) * 2147483647u;
  uH ^= _uSeed * 0x9E3779B9u;
  return HashMix32(uH);
}

[[nodiscard]] inline float Grad1D(uint32_t _uHash, float _fX) noexcept
{
  const uint32_t uH = _uHash & 15u;
  float fGrad = 1.0f + static_cast<float>(uH & 7u);
  if ((uH & 8u) != 0u)
  {
    fGrad = -fGrad;
  }
  return fGrad * _fX;
}

[[nodiscard]] inline float Grad3D(uint32_t _uHash, float _fX, float _fY, float _fZ) noexcept
{
  // 12 classic 3D Simplex gradients (Gustavson).
  switch (_uHash % 12u)
  {
    case 0u:  return  _fX + _fY;
    case 1u:  return -_fX + _fY;
    case 2u:  return  _fX - _fY;
    case 3u:  return -_fX - _fY;
    case 4u:  return  _fX + _fZ;
    case 5u:  return -_fX + _fZ;
    case 6u:  return  _fX - _fZ;
    case 7u:  return -_fX - _fZ;
    case 8u:  return  _fY + _fZ;
    case 9u:  return -_fY + _fZ;
    case 10u: return  _fY - _fZ;
    default:  return -_fY - _fZ;
  }
}

void ApplyScalarChunkToChannel(
    CChannelStore& _roStore,
    ChannelId _uChannelId,
    EChannelWriteOp _eOp,
    const SSpanChunk& _roChunk,
    const float* _pfValues) noexcept
{
  if ((_uChannelId == kInvalidChannelId) || (_pfValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  float* pfDst = _roStore.GetFloat(_uChannelId);
  if (pfDst == nullptr)
  {
    return;
  }

  const uint32_t* pFlags = _roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  switch (_eOp)
  {
    case EChannelWriteOp::Set:
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        const uint32_t uSlot = uOffset + uIdx;
        if (IsParticleVisibleAt(pFlags, uSlot) && IsFiniteFloat(_pfValues[uIdx]))
        {
          pfDst[uSlot] = _pfValues[uIdx];
        }
      }
      break;

    case EChannelWriteOp::Add:
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        const uint32_t uSlot = uOffset + uIdx;
        if (IsParticleVisibleAt(pFlags, uSlot) && IsFiniteFloat(_pfValues[uIdx]))
        {
          pfDst[uSlot] += _pfValues[uIdx];
        }
      }
      break;

    case EChannelWriteOp::Multiply:
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        const uint32_t uSlot = uOffset + uIdx;
        if (IsParticleVisibleAt(pFlags, uSlot) && IsFiniteFloat(_pfValues[uIdx]))
        {
          pfDst[uSlot] *= _pfValues[uIdx];
        }
      }
      break;
  }
}

void ApplyScalarChunkToBinding(
    CChannelStore& _roStore,
    const STargetChannelBinding& _roTarget,
    const SSpanChunk& _roChunk,
    const float* _pfValues) noexcept
{
  const uint8_t uLimit = (_roTarget.m_uComponentCount <= 4u) ? _roTarget.m_uComponentCount : 4u;
  for (uint8_t uComp = 0u; uComp < uLimit; ++uComp)
  {
    ApplyScalarChunkToChannel(_roStore, _roTarget.m_auChannels[uComp], _roTarget.m_eWriteOp, _roChunk, _pfValues);
  }
}

} // namespace

// -----------------------------------------------------------------------------
// Interpolation Input Evaluation (All 5 Modes)
// -----------------------------------------------------------------------------

void EvaluateInterpolationInputChunk(
    const SInterpolationInput& _roInput,
    const SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutT) noexcept
{
  if ((_pfOutT == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const uint32_t uCount = _roChunk.m_uCount;

  switch (_roInput.m_eMode)
  {
    case EInterpolationMode::DeltaTime:
    {
      float fVal = (IsFiniteFloat(_roCtx.m_fStepDt) && (_roCtx.m_fStepDt > 0.0f)) ? _roCtx.m_fStepDt : 0.0f;
      if (_roInput.m_bClampOutput)
      {
        fVal = Clamp01Safe(fVal);
      }
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutT[uIdx] = fVal;
      }
      return;
    }

    case EInterpolationMode::SystemLifetime:
    {
      const float fT = ComputeNormalizedAge(_roCtx.m_fSystemAge, _roCtx.m_fSystemDuration);
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutT[uIdx] = fT;
      }
      return;
    }

    case EInterpolationMode::SetLifetime:
    {
      const float fT = ComputeNormalizedAge(_roCtx.m_fSetAge, _roCtx.m_fSetDuration);
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutT[uIdx] = fT;
      }
      return;
    }

    case EInterpolationMode::ParticleLifetime:
    {
      const CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
      const float* pfAge = roStore.GetFloat(EBuiltInChannel::Age);
      const float* pfLife = roStore.GetFloat(EBuiltInChannel::Lifetime);
      if ((pfAge == nullptr) || (pfLife == nullptr))
      {
        for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
        {
          _pfOutT[uIdx] = 0.0f;
        }
        return;
      }

      const uint32_t uOffset = _roChunk.m_uOffset;
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        const uint32_t uSlot = uOffset + uIdx;
        _pfOutT[uIdx] = ComputeNormalizedAge(pfAge[uSlot], pfLife[uSlot]);
      }
      return;
    }

    case EInterpolationMode::NormalizedAttribute:
    {
      const CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
      const ChannelId uCh = _roInput.m_uAttributeChannel;
      const float fMin = SanitizeFinite(_roInput.m_fAttributeMin, 0.0f);
      const float fMax = SanitizeFinite(_roInput.m_fAttributeMax, 1.0f);
      const float fSpan = fMax - fMin;

      if ((uCh == kInvalidChannelId) || !roStore.HasChannel(uCh) || (std::fabs(fSpan) <= 1.0e-7f))
      {
        for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
        {
          _pfOutT[uIdx] = 0.0f;
        }
        return;
      }

      const float fInvSpan = 1.0f / fSpan;
      const uint32_t uOffset = _roChunk.m_uOffset;

      // Determine whether this channel is a per-particle array or a 1-element Set/System uniform.
      bool bIsUniform = false;
      const uint32_t uActiveCount = roStore.GetActiveChannelCount();
      const SActiveChannelSlot* pSlots = roStore.GetActiveSlots();
      for (uint32_t uSlotIdx = 0u; uSlotIdx < uActiveCount; ++uSlotIdx)
      {
        if (pSlots[uSlotIdx].m_uId == uCh)
        {
          bIsUniform = (pSlots[uSlotIdx].m_eNamespace != EAttributeNamespace::Particle);
          break;
        }
      }

      if (const float* pfAttr = roStore.GetFloat(uCh))
      {
        if (bIsUniform)
        {
          const float fRaw = SanitizeFinite(pfAttr[0u], fMin);
          float fNorm = (fRaw - fMin) * fInvSpan;
          if (_roInput.m_bClampOutput)
          {
            fNorm = Clamp01Safe(fNorm);
          }
          for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
          {
            _pfOutT[uIdx] = fNorm;
          }
        }
        else
        {
          for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
          {
            const float fRaw = SanitizeFinite(pfAttr[uOffset + uIdx], fMin);
            float fNorm = (fRaw - fMin) * fInvSpan;
            if (_roInput.m_bClampOutput)
            {
              fNorm = Clamp01Safe(fNorm);
            }
            _pfOutT[uIdx] = fNorm;
          }
        }
        return;
      }

      if (const uint32_t* puAttr = roStore.GetUInt(uCh))
      {
        for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
        {
          const float fRaw = static_cast<float>(bIsUniform ? puAttr[0u] : puAttr[uOffset + uIdx]);
          float fNorm = (fRaw - fMin) * fInvSpan;
          if (_roInput.m_bClampOutput)
          {
            fNorm = Clamp01Safe(fNorm);
          }
          _pfOutT[uIdx] = fNorm;
        }
        return;
      }

      if (const int32_t* piAttr = roStore.GetInt(uCh))
      {
        for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
        {
          const float fRaw = static_cast<float>(bIsUniform ? piAttr[0u] : piAttr[uOffset + uIdx]);
          float fNorm = (fRaw - fMin) * fInvSpan;
          if (_roInput.m_bClampOutput)
          {
            fNorm = Clamp01Safe(fNorm);
          }
          _pfOutT[uIdx] = fNorm;
        }
        return;
      }

      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutT[uIdx] = 0.0f;
      }
      return;
    }
  }
}

// -----------------------------------------------------------------------------
// Stateless Math, Easing, Noise & Flipbook Helpers
// -----------------------------------------------------------------------------

float EvaluateEasing(float _fT, EEasingMode _eEasing) noexcept
{
  const float fT = Clamp01Safe(_fT);
  switch (_eEasing)
  {
    case EEasingMode::Linear:
      return fT;
    case EEasingMode::SmoothStep:
      return fT * fT * (3.0f - (2.0f * fT));
    case EEasingMode::EaseIn:
      return fT * fT;
    case EEasingMode::EaseOut:
    {
      const float fInv = 1.0f - fT;
      return 1.0f - (fInv * fInv);
    }
  }
  return fT;
}

float SimplexNoise1D(float _fX, uint32_t _uSeed) noexcept
{
  if (!IsFiniteFloat(_fX))
  {
    return 0.0f;
  }

  const float fFloor = std::floor(_fX);
  const int32_t i0 = static_cast<int32_t>(fFloor);
  const int32_t i1 = i0 + 1;

  const float fX0 = _fX - fFloor;
  const float fX1 = fX0 - 1.0f;

  float fT0 = 1.0f - (fX0 * fX0);
  fT0 *= fT0;
  const float fN0 = fT0 * fT0 * Grad1D(Hash1D(i0, _uSeed), fX0);

  float fT1 = 1.0f - (fX1 * fX1);
  fT1 *= fT1;
  const float fN1 = fT1 * fT1 * Grad1D(Hash1D(i1, _uSeed), fX1);

  // Max magnitude of (fN0 + fN1) is ~2.53; scale to [-1, 1].
  const float fVal = 0.395f * (fN0 + fN1);
  return core::math::Clamp(fVal, -1.0f, 1.0f);
}

float SimplexNoise3D(float _fX, float _fY, float _fZ, uint32_t _uSeed) noexcept
{
  if (!IsFiniteFloat(_fX) || !IsFiniteFloat(_fY) || !IsFiniteFloat(_fZ))
  {
    return 0.0f;
  }

  constexpr float kF3 = 1.0f / 3.0f;
  constexpr float kG3 = 1.0f / 6.0f;

  const float fSkew = (_fX + _fY + _fZ) * kF3;
  const float fFloorX = std::floor(_fX + fSkew);
  const float fFloorY = std::floor(_fY + fSkew);
  const float fFloorZ = std::floor(_fZ + fSkew);

  const int32_t iI = static_cast<int32_t>(fFloorX);
  const int32_t iJ = static_cast<int32_t>(fFloorY);
  const int32_t iK = static_cast<int32_t>(fFloorZ);

  const float fUnskew = (fFloorX + fFloorY + fFloorZ) * kG3;
  const float fX0 = _fX - (fFloorX - fUnskew);
  const float fY0 = _fY - (fFloorY - fUnskew);
  const float fZ0 = _fZ - (fFloorZ - fUnskew);

  int32_t iI1 = 0;
  int32_t iJ1 = 0;
  int32_t iK1 = 0;
  int32_t iI2 = 0;
  int32_t iJ2 = 0;
  int32_t iK2 = 0;

  if (fX0 >= fY0)
  {
    if (fY0 >= fZ0)
    {
      iI1 = 1; iJ1 = 0; iK1 = 0; iI2 = 1; iJ2 = 1; iK2 = 0;
    }
    else if (fX0 >= fZ0)
    {
      iI1 = 1; iJ1 = 0; iK1 = 0; iI2 = 1; iJ2 = 0; iK2 = 1;
    }
    else
    {
      iI1 = 0; iJ1 = 0; iK1 = 1; iI2 = 1; iJ2 = 0; iK2 = 1;
    }
  }
  else
  {
    if (fY0 < fZ0)
    {
      iI1 = 0; iJ1 = 0; iK1 = 1; iI2 = 0; iJ2 = 1; iK2 = 1;
    }
    else if (fX0 < fZ0)
    {
      iI1 = 0; iJ1 = 1; iK1 = 0; iI2 = 0; iJ2 = 1; iK2 = 1;
    }
    else
    {
      iI1 = 0; iJ1 = 1; iK1 = 0; iI2 = 1; iJ2 = 1; iK2 = 0;
    }
  }

  const float fX1 = fX0 - static_cast<float>(iI1) + kG3;
  const float fY1 = fY0 - static_cast<float>(iJ1) + kG3;
  const float fZ1 = fZ0 - static_cast<float>(iK1) + kG3;

  const float fX2 = fX0 - static_cast<float>(iI2) + (2.0f * kG3);
  const float fY2 = fY0 - static_cast<float>(iJ2) + (2.0f * kG3);
  const float fZ2 = fZ0 - static_cast<float>(iK2) + (2.0f * kG3);

  const float fX3 = fX0 - 1.0f + (3.0f * kG3);
  const float fY3 = fY0 - 1.0f + (3.0f * kG3);
  const float fZ3 = fZ0 - 1.0f + (3.0f * kG3);

  float fN0 = 0.0f;
  float fT0 = 0.6f - (fX0 * fX0) - (fY0 * fY0) - (fZ0 * fZ0);
  if (fT0 > 0.0f)
  {
    fT0 *= fT0;
    fN0 = fT0 * fT0 * Grad3D(Hash3D(iI, iJ, iK, _uSeed), fX0, fY0, fZ0);
  }

  float fN1 = 0.0f;
  float fT1 = 0.6f - (fX1 * fX1) - (fY1 * fY1) - (fZ1 * fZ1);
  if (fT1 > 0.0f)
  {
    fT1 *= fT1;
    fN1 = fT1 * fT1 * Grad3D(Hash3D(iI + iI1, iJ + iJ1, iK + iK1, _uSeed), fX1, fY1, fZ1);
  }

  float fN2 = 0.0f;
  float fT2 = 0.6f - (fX2 * fX2) - (fY2 * fY2) - (fZ2 * fZ2);
  if (fT2 > 0.0f)
  {
    fT2 *= fT2;
    fN2 = fT2 * fT2 * Grad3D(Hash3D(iI + iI2, iJ + iJ2, iK + iK2, _uSeed), fX2, fY2, fZ2);
  }

  float fN3 = 0.0f;
  float fT3 = 0.6f - (fX3 * fX3) - (fY3 * fY3) - (fZ3 * fZ3);
  if (fT3 > 0.0f)
  {
    fT3 *= fT3;
    fN3 = fT3 * fT3 * Grad3D(Hash3D(iI + 1, iJ + 1, iK + 1, _uSeed), fX3, fY3, fZ3);
  }

  return core::math::Clamp(32.0f * (fN0 + fN1 + fN2 + fN3), -1.0f, 1.0f);
}

core::math::Vec3 CurlNoise3D(
    const core::math::Vec3& _rv3Pos,
    float _fEpsilon,
    uint32_t _uSeed) noexcept
{
  if (!IsFiniteFloat(_rv3Pos.m_fX) || !IsFiniteFloat(_rv3Pos.m_fY) || !IsFiniteFloat(_rv3Pos.m_fZ))
  {
    return core::math::Vec3::Zero();
  }

  const float fEps = (IsFiniteFloat(_fEpsilon) && (_fEpsilon >= kMinCurlEpsilon))
                         ? _fEpsilon
                         : kMinCurlEpsilon;
  const float fInv2Eps = 0.5f / fEps;

  const uint32_t uSeedX = _uSeed;
  const uint32_t uSeedY = _uSeed ^ 0x9E3779B9u;
  const uint32_t uSeedZ = _uSeed ^ 0x85EBCA6Bu;

  auto EvalPsiX = [uSeedX](float _fX, float _fY, float _fZ) noexcept -> float
  {
    return SimplexNoise3D(_fX, _fY, _fZ, uSeedX);
  };
  auto EvalPsiY = [uSeedY](float _fX, float _fY, float _fZ) noexcept -> float
  {
    return SimplexNoise3D(_fX + 31.416f, _fY - 47.853f, _fZ + 12.793f, uSeedY);
  };
  auto EvalPsiZ = [uSeedZ](float _fX, float _fY, float _fZ) noexcept -> float
  {
    return SimplexNoise3D(_fX - 93.127f, _fY + 19.341f, _fZ - 67.219f, uSeedZ);
  };

  const float fX = _rv3Pos.m_fX;
  const float fY = _rv3Pos.m_fY;
  const float fZ = _rv3Pos.m_fZ;

  const float fDPsiZ_dY = (EvalPsiZ(fX, fY + fEps, fZ) - EvalPsiZ(fX, fY - fEps, fZ)) * fInv2Eps;
  const float fDPsiY_dZ = (EvalPsiY(fX, fY, fZ + fEps) - EvalPsiY(fX, fY, fZ - fEps)) * fInv2Eps;

  const float fDPsiX_dZ = (EvalPsiX(fX, fY, fZ + fEps) - EvalPsiX(fX, fY, fZ - fEps)) * fInv2Eps;
  const float fDPsiZ_dX = (EvalPsiZ(fX + fEps, fY, fZ) - EvalPsiZ(fX - fEps, fY, fZ)) * fInv2Eps;

  const float fDPsiY_dX = (EvalPsiY(fX + fEps, fY, fZ) - EvalPsiY(fX - fEps, fY, fZ)) * fInv2Eps;
  const float fDPsiX_dY = (EvalPsiX(fX, fY + fEps, fZ) - EvalPsiX(fX, fY - fEps, fZ)) * fInv2Eps;

  return core::math::Vec3(
      fDPsiZ_dY - fDPsiY_dZ,
      fDPsiX_dZ - fDPsiZ_dX,
      fDPsiY_dX - fDPsiX_dY);
}

SFlipbookCellUv ComputeFlipbookCellUv(
    uint32_t _uFrameIndex,
    uint32_t _uColumns,
    uint32_t _uRows,
    float _fHalfTexelInsetU,
    float _fHalfTexelInsetV) noexcept
{
  const uint32_t uCols = (_uColumns > 0u) ? _uColumns : 1u;
  const uint32_t uRows = (_uRows > 0u) ? _uRows : 1u;
  const uint32_t uTotalCells = uCols * uRows;
  const uint32_t uClampedFrame = (_uFrameIndex < uTotalCells) ? _uFrameIndex : (uTotalCells - 1u);

  const uint32_t uCol = uClampedFrame % uCols;
  const uint32_t uRow = uClampedFrame / uCols;

  const float fCellW = 1.0f / static_cast<float>(uCols);
  const float fCellH = 1.0f / static_cast<float>(uRows);

  const float fRawU0 = static_cast<float>(uCol) * fCellW;
  const float fRawU1 = fRawU0 + fCellW;
  const float fRawV0 = static_cast<float>(uRow) * fCellH;
  const float fRawV1 = fRawV0 + fCellH;

  const float fInsetU = core::math::Clamp(SanitizeFinite(_fHalfTexelInsetU, 0.0f), 0.0f, 0.499f * fCellW);
  const float fInsetV = core::math::Clamp(SanitizeFinite(_fHalfTexelInsetV, 0.0f), 0.0f, 0.499f * fCellH);

  SFlipbookCellUv oUv{};
  oUv.m_fU0 = core::math::Clamp(fRawU0 + fInsetU, fRawU0, fRawU1);
  oUv.m_fU1 = core::math::Clamp(fRawU1 - fInsetU, oUv.m_fU0, fRawU1);
  oUv.m_fV0 = core::math::Clamp(fRawV0 + fInsetV, fRawV0, fRawV1);
  oUv.m_fV1 = core::math::Clamp(fRawV1 - fInsetV, oUv.m_fV0, fRawV1);
  return oUv;
}

SFlipbookSample EvaluateFlipbookSample(
    float _fNormalizedT,
    uint32_t _uColumns,
    uint32_t _uRows,
    uint32_t _uFrameCount,
    uint32_t _uStartFrame,
    float _fCycles,
    bool _bLoop,
    bool _bFrameBlending,
    float _fHalfTexelInsetU,
    float _fHalfTexelInsetV) noexcept
{
  const uint32_t uCols = (_uColumns > 0u) ? _uColumns : 1u;
  const uint32_t uRows = (_uRows > 0u) ? _uRows : 1u;
  const uint32_t uMaxCells = uCols * uRows;

  const uint32_t uStart = (_uStartFrame < uMaxCells) ? _uStartFrame : (uMaxCells - 1u);
  const uint32_t uAvail = uMaxCells - uStart;
  uint32_t uCount = (_uFrameCount > 0u) ? _uFrameCount : uAvail;
  if (uCount > uAvail)
  {
    uCount = uAvail;
  }

  const float fCycles = (IsFiniteFloat(_fCycles) && (_fCycles > 0.0f)) ? _fCycles : 1.0f;
  float fPhase = SanitizeFinite(_fNormalizedT, 0.0f) * fCycles;
  if (_bLoop)
  {
    fPhase = fPhase - std::floor(fPhase);
  }
  else
  {
    fPhase = Clamp01Safe(fPhase);
  }

  SFlipbookSample oSample{};
  if (uCount <= 1u)
  {
    oSample.m_uFrame0 = uStart;
    oSample.m_uFrame1 = uStart;
    oSample.m_fBlend = 0.0f;
  }
  else
  {
    const float fScaled = _bLoop
                              ? (fPhase * static_cast<float>(uCount))
                              : (fPhase * static_cast<float>(uCount - 1u));
    const uint32_t uLocal0 = static_cast<uint32_t>(std::floor(fScaled)) % uCount;
    const uint32_t uLocal1 = _bLoop
                                 ? ((uLocal0 + 1u) % uCount)
                                 : ((uLocal0 + 1u < uCount) ? (uLocal0 + 1u) : uLocal0);
    const float fFrac = Clamp01Safe(fScaled - std::floor(fScaled));

    oSample.m_uFrame0 = uStart + uLocal0;
    oSample.m_uFrame1 = uStart + uLocal1;
    oSample.m_fBlend = _bFrameBlending ? fFrac : 0.0f;
  }

  oSample.m_oUv0 = ComputeFlipbookCellUv(oSample.m_uFrame0, uCols, uRows, _fHalfTexelInsetU, _fHalfTexelInsetV);
  oSample.m_oUv1 = ComputeFlipbookCellUv(oSample.m_uFrame1, uCols, uRows, _fHalfTexelInsetU, _fHalfTexelInsetV);
  return oSample;
}

// -----------------------------------------------------------------------------
// Chunked DataSampler Implementations
// -----------------------------------------------------------------------------

void SampleGaussianRandomFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SGaussianRandomSamplerDesc*>(_pPayload);
  const float fMean = SanitizeFinite(roDesc.m_fMean, 0.0f);
  const float fStdDev = (IsFiniteFloat(roDesc.m_fStdDev) && (roDesc.m_fStdDev >= 0.0f)) ? roDesc.m_fStdDev : 0.0f;
  const float fMinClamp = SanitizeFinite(roDesc.m_fMinClamp, -1.0e6f);
  const float fMaxClamp = SanitizeFinite(roDesc.m_fMaxClamp, 1.0e6f);

  CPcg32& roRng = _roCtx.m_roStorage.GetRng();
  const uint32_t* pFlags = _roCtx.m_roStorage.GetStore().GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  bool bHasSpare = false;
  float fSpareZ = 0.0f;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    if (!IsParticleVisibleAt(pFlags, uOffset + uIdx))
    {
      _pfOutValues[uIdx] = fMean;
      continue;
    }

    float fZ = 0.0f;
    if (bHasSpare)
    {
      fZ = fSpareZ;
      bHasSpare = false;
    }
    else
    {
      // Strict guard u1 >= 1e-7f prevents log(0) -> -inf / NaN.
      float fU1 = roRng.NextFloat01();
      if (fU1 < kMinBoxMullerU1)
      {
        fU1 = kMinBoxMullerU1;
      }
      const float fU2 = roRng.NextFloat01();

      const float fRadius = std::sqrt(-2.0f * std::log(fU1));
      const float fTheta = kTwoPi * fU2;
      fZ = fRadius * std::cos(fTheta);
      fSpareZ = fRadius * std::sin(fTheta);
      bHasSpare = true;
    }

    float fVal = fMean + (fStdDev * fZ);
    if (roDesc.m_bClamp)
    {
      fVal = core::math::Clamp(fVal, fMinClamp, fMaxClamp);
    }
    _pfOutValues[uIdx] = fVal;
  }
}

void SampleWeightedChoiceFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SWeightedChoiceSamplerDesc*>(_pPayload);
  const uint32_t uChoiceCount =
      (roDesc.m_uCount <= SWeightedChoiceSamplerDesc::kMaxChoices)
          ? roDesc.m_uCount
          : SWeightedChoiceSamplerDesc::kMaxChoices;
  const uint32_t uCount = _roChunk.m_uCount;

  if (uChoiceCount == 0u)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      _pfOutValues[uIdx] = 0.0f;
    }
    return;
  }

  float afCdf[SWeightedChoiceSamplerDesc::kMaxChoices]{};
  float fTotalWeight = 0.0f;
  for (uint32_t uChoice = 0u; uChoice < uChoiceCount; ++uChoice)
  {
    const float fW = (IsFiniteFloat(roDesc.m_afWeights[uChoice]) && (roDesc.m_afWeights[uChoice] > 0.0f))
                         ? roDesc.m_afWeights[uChoice]
                         : 0.0f;
    fTotalWeight += fW;
    afCdf[uChoice] = fTotalWeight;
  }

  if (!(fTotalWeight > 0.0f))
  {
    const float fFallback = SanitizeFinite(roDesc.m_afValues[0u], 0.0f);
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      _pfOutValues[uIdx] = fFallback;
    }
    return;
  }

  CPcg32& roRng = _roCtx.m_roStorage.GetRng();
  const CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t* pIds = roStore.GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t uOffset = _roChunk.m_uOffset;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      _pfOutValues[uIdx] = SanitizeFinite(roDesc.m_afValues[0u], 0.0f);
      continue;
    }

    float fU = 0.0f;
    if (roDesc.m_bUseParticleHash && (pIds != nullptr))
    {
      fU = HashParticleFloat01(pIds[uSlot], roDesc.m_uSalt);
    }
    else
    {
      fU = roRng.NextFloat01();
    }

    const float fTarget = fU * fTotalWeight;
    uint32_t uPicked = uChoiceCount - 1u;
    for (uint32_t uChoice = 0u; uChoice < uChoiceCount; ++uChoice)
    {
      if (fTarget < afCdf[uChoice])
      {
        uPicked = uChoice;
        break;
      }
    }

    _pfOutValues[uIdx] = SanitizeFinite(roDesc.m_afValues[uPicked], 0.0f);
  }
}

void SampleParticleHashFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SParticleHashSamplerDesc*>(_pPayload);
  const float fMin = SanitizeFinite(roDesc.m_fMin, 0.0f);
  const float fMax = SanitizeFinite(roDesc.m_fMax, 1.0f);
  const float fSpan = fMax - fMin;

  const uint32_t* pIds = _roCtx.m_roStorage.GetStore().GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  if (pIds == nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      const float fH = HashParticleFloat01(uOffset + uIdx + 1u, roDesc.m_uSalt);
      _pfOutValues[uIdx] = fMin + (fSpan * fH);
    }
    return;
  }

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const float fH = HashParticleFloat01(pIds[uOffset + uIdx], roDesc.m_uSalt);
    _pfOutValues[uIdx] = fMin + (fSpan * fH);
  }
}

void SampleLinearFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SLinearSamplerDesc*>(_pPayload);
  alignas(kPsyChannelAlignment) float afLocalT[kTransientChunkSize128]{};
  EvaluateInterpolationInputChunk(roDesc.m_oInput, _roCtx, _roChunk, afLocalT);

  const float fStart = SanitizeFinite(roDesc.m_fStart, 0.0f);
  const float fEnd = SanitizeFinite(roDesc.m_fEnd, 1.0f);
  const float fDelta = fEnd - fStart;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const float fEased = EvaluateEasing(afLocalT[uIdx], roDesc.m_eEasing);
    _pfOutValues[uIdx] = fStart + (fDelta * fEased);
  }
}

void SampleCurveLutFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SCurveLutSamplerDesc*>(_pPayload);
  const CCurveLut* pLut = roDesc.m_pLut;
  if ((pLut == nullptr) &&
      (_roCtx.m_pAsset != nullptr) &&
      (roDesc.m_uLutIndex < static_cast<uint32_t>(_roCtx.m_pAsset->GetCurveLuts().size())))
  {
    pLut = &_roCtx.m_pAsset->GetCurveLuts()[roDesc.m_uLutIndex].m_oLut;
  }

  const uint32_t uCount = _roChunk.m_uCount;
  if (pLut == nullptr)
  {
    const float fBias = SanitizeFinite(roDesc.m_fBias, 0.0f);
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      _pfOutValues[uIdx] = fBias;
    }
    return;
  }

  alignas(kPsyChannelAlignment) float afLocalT[kTransientChunkSize128]{};
  EvaluateInterpolationInputChunk(roDesc.m_oInput, _roCtx, _roChunk, afLocalT);
  pLut->EvaluateChunk(afLocalT, _pfOutValues, uCount);

  const float fScale = SanitizeFinite(roDesc.m_fScale, 1.0f);
  const float fBias = SanitizeFinite(roDesc.m_fBias, 0.0f);
  if ((fScale != 1.0f) || (fBias != 0.0f))
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      _pfOutValues[uIdx] = (_pfOutValues[uIdx] * fScale) + fBias;
    }
  }
}

void SampleColorGradientLutVec4Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutR,
    float* _pfOutG,
    float* _pfOutB,
    float* _pfOutA) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SColorGradientLutSamplerDesc*>(_pPayload);
  const CColorGradientLut* pLut = roDesc.m_pLut;
  if ((pLut == nullptr) &&
      (_roCtx.m_pAsset != nullptr) &&
      (roDesc.m_uLutIndex < static_cast<uint32_t>(_roCtx.m_pAsset->GetColorGradientLuts().size())))
  {
    pLut = &_roCtx.m_pAsset->GetColorGradientLuts()[roDesc.m_uLutIndex].m_oLut;
  }

  const uint32_t uCount = _roChunk.m_uCount;
  if (pLut == nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if (_pfOutR != nullptr) { _pfOutR[uIdx] = 1.0f; }
      if (_pfOutG != nullptr) { _pfOutG[uIdx] = 1.0f; }
      if (_pfOutB != nullptr) { _pfOutB[uIdx] = 1.0f; }
      if (_pfOutA != nullptr) { _pfOutA[uIdx] = 1.0f; }
    }
    return;
  }

  alignas(kPsyChannelAlignment) float afLocalT[kTransientChunkSize128]{};
  EvaluateInterpolationInputChunk(roDesc.m_oInput, _roCtx, _roChunk, afLocalT);
  pLut->EvaluateChunkSoA(afLocalT, _pfOutR, _pfOutG, _pfOutB, _pfOutA, uCount);

  const float fScale = SanitizeFinite(roDesc.m_fIntensityScale, 1.0f);
  if (fScale != 1.0f)
  {
    // Scale linear HDR RGB while preserving alpha.
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if (_pfOutR != nullptr) { _pfOutR[uIdx] *= fScale; }
      if (_pfOutG != nullptr) { _pfOutG[uIdx] *= fScale; }
      if (_pfOutB != nullptr) { _pfOutB[uIdx] *= fScale; }
    }
  }
}

void SampleRemapFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SRemapSamplerDesc*>(_pPayload);
  alignas(kPsyChannelAlignment) float afLocalT[kTransientChunkSize128]{};
  EvaluateInterpolationInputChunk(roDesc.m_oInput, _roCtx, _roChunk, afLocalT);

  const float fInMin = SanitizeFinite(roDesc.m_fInMin, 0.0f);
  const float fInMax = SanitizeFinite(roDesc.m_fInMax, 1.0f);
  const float fOutMin = SanitizeFinite(roDesc.m_fOutMin, 0.0f);
  const float fOutMax = SanitizeFinite(roDesc.m_fOutMax, 1.0f);
  const float fInSpan = fInMax - fInMin;
  const uint32_t uCount = _roChunk.m_uCount;

  if (std::fabs(fInSpan) <= 1.0e-7f)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      _pfOutValues[uIdx] = fOutMin;
    }
    return;
  }

  const float fInvSpan = 1.0f / fInSpan;
  const float fOutSpan = fOutMax - fOutMin;
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    float fNorm = (afLocalT[uIdx] - fInMin) * fInvSpan;
    if (roDesc.m_bClamp)
    {
      fNorm = Clamp01Safe(fNorm);
    }
    _pfOutValues[uIdx] = fOutMin + (fOutSpan * fNorm);
  }
}

void SampleSimplexNoise1DFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SSimplexNoise1DSamplerDesc*>(_pPayload);
  alignas(kPsyChannelAlignment) float afLocalT[kTransientChunkSize128]{};
  EvaluateInterpolationInputChunk(roDesc.m_oInput, _roCtx, _roChunk, afLocalT);

  const float fFreq = SanitizeFinite(roDesc.m_fFrequency, 1.0f);
  const float fAmp = SanitizeFinite(roDesc.m_fAmplitude, 1.0f);
  const float fPhase = SanitizeFinite(roDesc.m_fPhase, 0.0f);
  const float fBias = SanitizeFinite(roDesc.m_fBias, 0.0f);
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const float fNoise = SimplexNoise1D((afLocalT[uIdx] * fFreq) + fPhase, roDesc.m_uSeed);
    _pfOutValues[uIdx] = (fNoise * fAmp) + fBias;
  }
}

void SampleSimplexNoise3DFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SSimplexNoise3DSamplerDesc*>(_pPayload);
  const CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  const float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);

  const float fTime = roDesc.m_bUseSystemAge ? _roCtx.m_fSystemAge : _roCtx.m_fSetAge;
  const float fFreq = SanitizeFinite(roDesc.m_fFrequency, 1.0f);
  const float fAmp = SanitizeFinite(roDesc.m_fAmplitude, 1.0f);
  const float fBias = SanitizeFinite(roDesc.m_fBias, 0.0f);

  const float fOffX = SanitizeFinite(roDesc.m_v3Offset.m_fX) + (SanitizeFinite(roDesc.m_v3ScrollVelocity.m_fX) * fTime);
  const float fOffY = SanitizeFinite(roDesc.m_v3Offset.m_fY) + (SanitizeFinite(roDesc.m_v3ScrollVelocity.m_fY) * fTime);
  const float fOffZ = SanitizeFinite(roDesc.m_v3Offset.m_fZ) + (SanitizeFinite(roDesc.m_v3ScrollVelocity.m_fZ) * fTime);

  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    const float fPx = (pfPosX != nullptr) ? pfPosX[uSlot] : 0.0f;
    const float fPy = (pfPosY != nullptr) ? pfPosY[uSlot] : 0.0f;
    const float fPz = (pfPosZ != nullptr) ? pfPosZ[uSlot] : 0.0f;
    const float fNoise = SimplexNoise3D(
        (fPx * fFreq) + fOffX,
        (fPy * fFreq) + fOffY,
        (fPz * fFreq) + fOffZ,
        roDesc.m_uSeed);
    _pfOutValues[uIdx] = (fNoise * fAmp) + fBias;
  }
}

void SampleCurlNoise3DVec3Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u) ||
      ((_pfOutX == nullptr) && (_pfOutY == nullptr) && (_pfOutZ == nullptr)))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SCurlNoise3DSamplerDesc*>(_pPayload);
  const CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  const float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);

  const float fTime = roDesc.m_bUseSystemAge ? _roCtx.m_fSystemAge : _roCtx.m_fSetAge;
  const float fFreq = SanitizeFinite(roDesc.m_fFrequency, 1.0f);
  const float fStrength = SanitizeFinite(roDesc.m_fStrength, 1.0f);
  const float fEps = (IsFiniteFloat(roDesc.m_fEpsilon) && (roDesc.m_fEpsilon >= kMinCurlEpsilon))
                         ? roDesc.m_fEpsilon
                         : kMinCurlEpsilon;

  const core::math::Vec3 v3Offset(
      SanitizeFinite(roDesc.m_v3Offset.m_fX) + (SanitizeFinite(roDesc.m_v3ScrollVelocity.m_fX) * fTime),
      SanitizeFinite(roDesc.m_v3Offset.m_fY) + (SanitizeFinite(roDesc.m_v3ScrollVelocity.m_fY) * fTime),
      SanitizeFinite(roDesc.m_v3Offset.m_fZ) + (SanitizeFinite(roDesc.m_v3ScrollVelocity.m_fZ) * fTime));

  const bool bConvertSpace = (roDesc.m_eForceSpace != _roCtx.m_eEffectiveSimSpace);
  core::math::Mat4 m4NoScale = core::math::Mat4::Identity();
  if (bConvertSpace)
  {
    m4NoScale = RemoveTransformScale(_roCtx.m_rm4CurrWorldTransform);
  }

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      if (_pfOutX != nullptr) { _pfOutX[uIdx] = 0.0f; }
      if (_pfOutY != nullptr) { _pfOutY[uIdx] = 0.0f; }
      if (_pfOutZ != nullptr) { _pfOutZ[uIdx] = 0.0f; }
      continue;
    }

    const core::math::Vec3 v3Pos(
        (pfPosX != nullptr) ? pfPosX[uSlot] : 0.0f,
        (pfPosY != nullptr) ? pfPosY[uSlot] : 0.0f,
        (pfPosZ != nullptr) ? pfPosZ[uSlot] : 0.0f);

    const core::math::Vec3 v3SamplePos = (v3Pos * fFreq) + v3Offset;
    core::math::Vec3 v3Curl = CurlNoise3D(v3SamplePos, fEps, roDesc.m_uSeed) * fStrength;

    if (bConvertSpace)
    {
      if (roDesc.m_eForceSpace == ESimulationSpace::Local)
      {
        v3Curl = RotateByOrthonormal(m4NoScale, v3Curl);
      }
      else
      {
        v3Curl = RotateByOrthonormalInverse(m4NoScale, v3Curl);
      }
    }

    if (_pfOutX != nullptr) { _pfOutX[uIdx] = v3Curl.m_fX; }
    if (_pfOutY != nullptr) { _pfOutY[uIdx] = v3Curl.m_fY; }
    if (_pfOutZ != nullptr) { _pfOutZ[uIdx] = v3Curl.m_fZ; }
  }
}

void SampleOscillatorFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SOscillatorSamplerDesc*>(_pPayload);
  alignas(kPsyChannelAlignment) float afLocalT[kTransientChunkSize128]{};
  EvaluateInterpolationInputChunk(roDesc.m_oInput, _roCtx, _roChunk, afLocalT);

  const float fFreq = SanitizeFinite(roDesc.m_fFrequency, 1.0f);
  const float fAmp = SanitizeFinite(roDesc.m_fAmplitude, 1.0f);
  const float fPhase = SanitizeFinite(roDesc.m_fPhase, 0.0f);
  const float fBias = SanitizeFinite(roDesc.m_fBias, 0.0f);
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const float fP = (afLocalT[uIdx] * fFreq) + fPhase;
    float fWave = 0.0f;

    switch (roDesc.m_eWaveform)
    {
      case EOscillatorWaveform::Sin:
        fWave = std::sin(kTwoPi * fP);
        break;

      case EOscillatorWaveform::Triangle:
      {
        const float fFrac = fP - std::floor(fP);
        fWave = 1.0f - (4.0f * std::fabs(fFrac - 0.5f));
        break;
      }

      case EOscillatorWaveform::Sawtooth:
      {
        const float fFrac = fP - std::floor(fP);
        fWave = (2.0f * fFrac) - 1.0f;
        break;
      }
    }

    _pfOutValues[uIdx] = (fWave * fAmp) + fBias;
  }
}

void SampleFlipbookFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SFlipbookSamplerDesc*>(_pPayload);
  alignas(kPsyChannelAlignment) float afLocalT[kTransientChunkSize128]{};
  EvaluateInterpolationInputChunk(roDesc.m_oInput, _roCtx, _roChunk, afLocalT);

  const uint32_t uCount = _roChunk.m_uCount;
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const SFlipbookSample oSample = EvaluateFlipbookSample(
        afLocalT[uIdx],
        roDesc.m_uColumns,
        roDesc.m_uRows,
        roDesc.m_uFrameCount,
        roDesc.m_uStartFrame,
        roDesc.m_fCycles,
        roDesc.m_bLoop,
        roDesc.m_bFrameBlending,
        roDesc.m_fHalfTexelInsetU,
        roDesc.m_fHalfTexelInsetV);

    _pfOutValues[uIdx] = static_cast<float>(oSample.m_uFrame0) + oSample.m_fBlend;
  }
}

void SampleRandomSubUvFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SRandomSubUvSamplerDesc*>(_pPayload);
  const uint32_t uCols = (roDesc.m_uColumns > 0u) ? roDesc.m_uColumns : 1u;
  const uint32_t uRows = (roDesc.m_uRows > 0u) ? roDesc.m_uRows : 1u;
  const uint32_t uMaxCells = uCols * uRows;
  const uint32_t uStart = (roDesc.m_uStartFrame < uMaxCells) ? roDesc.m_uStartFrame : (uMaxCells - 1u);
  const uint32_t uAvail = uMaxCells - uStart;
  uint32_t uFrameCount = (roDesc.m_uFrameCount > 0u) ? roDesc.m_uFrameCount : uAvail;
  if (uFrameCount > uAvail)
  {
    uFrameCount = uAvail;
  }
  if (uFrameCount == 0u)
  {
    uFrameCount = 1u;
  }

  const uint32_t* pIds = _roCtx.m_roStorage.GetStore().GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uId = (pIds != nullptr) ? pIds[uOffset + uIdx] : (uOffset + uIdx + 1u);
    const uint32_t uHash = HashParticleId(uId, roDesc.m_uSalt);
    _pfOutValues[uIdx] = static_cast<float>(uStart + (uHash % uFrameCount));
  }
}

void SampleBlackboardFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SBlackboardParamSamplerDesc*>(_pPayload);
  float fVal = SanitizeFinite(roDesc.m_v4Fallback.m_fX, 0.0f);
  if (roDesc.m_uParamId != kInvalidParamId)
  {
    float fBbVal = 0.0f;
    if (_roCtx.m_roBlackboard.TryGetFloat(roDesc.m_uParamId, fBbVal) && IsFiniteFloat(fBbVal))
    {
      fVal = fBbVal;
    }
    else
    {
      uint32_t uBbVal = 0u;
      if (_roCtx.m_roBlackboard.TryGetUInt(roDesc.m_uParamId, uBbVal))
      {
        fVal = static_cast<float>(uBbVal);
      }
    }
  }

  const uint32_t uCount = _roChunk.m_uCount;
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    _pfOutValues[uIdx] = fVal;
  }
}

void SampleBlackboardVec3Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SBlackboardParamSamplerDesc*>(_pPayload);
  core::math::Vec3 v3Val(
      SanitizeFinite(roDesc.m_v4Fallback.m_fX),
      SanitizeFinite(roDesc.m_v4Fallback.m_fY),
      SanitizeFinite(roDesc.m_v4Fallback.m_fZ));

  if (roDesc.m_uParamId != kInvalidParamId)
  {
    core::math::Vec3 v3Bb{};
    if (_roCtx.m_roBlackboard.TryGetVec3(roDesc.m_uParamId, v3Bb))
    {
      v3Val = core::math::Vec3(
          SanitizeFinite(v3Bb.m_fX, v3Val.m_fX),
          SanitizeFinite(v3Bb.m_fY, v3Val.m_fY),
          SanitizeFinite(v3Bb.m_fZ, v3Val.m_fZ));
    }
    else
    {
      float fBb = 0.0f;
      if (_roCtx.m_roBlackboard.TryGetFloat(roDesc.m_uParamId, fBb) && IsFiniteFloat(fBb))
      {
        v3Val = core::math::Vec3(fBb, fBb, fBb);
      }
    }
  }

  const uint32_t uCount = _roChunk.m_uCount;
  if (_pfOutX != nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx) { _pfOutX[uIdx] = v3Val.m_fX; }
  }
  if (_pfOutY != nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx) { _pfOutY[uIdx] = v3Val.m_fY; }
  }
  if (_pfOutZ != nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx) { _pfOutZ[uIdx] = v3Val.m_fZ; }
  }
}

void SampleBlackboardVec4Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ,
    float* _pfOutW) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SBlackboardParamSamplerDesc*>(_pPayload);
  core::math::Vec4 v4Val(
      SanitizeFinite(roDesc.m_v4Fallback.m_fX),
      SanitizeFinite(roDesc.m_v4Fallback.m_fY),
      SanitizeFinite(roDesc.m_v4Fallback.m_fZ),
      SanitizeFinite(roDesc.m_v4Fallback.m_fW));

  if (roDesc.m_uParamId != kInvalidParamId)
  {
    core::math::Vec4 v4Bb{};
    if (_roCtx.m_roBlackboard.TryGetVec4(roDesc.m_uParamId, v4Bb))
    {
      v4Val = core::math::Vec4(
          SanitizeFinite(v4Bb.m_fX, v4Val.m_fX),
          SanitizeFinite(v4Bb.m_fY, v4Val.m_fY),
          SanitizeFinite(v4Bb.m_fZ, v4Val.m_fZ),
          SanitizeFinite(v4Bb.m_fW, v4Val.m_fW));
    }
    else
    {
      float fBb = 0.0f;
      if (_roCtx.m_roBlackboard.TryGetFloat(roDesc.m_uParamId, fBb) && IsFiniteFloat(fBb))
      {
        v4Val = core::math::Vec4(fBb, fBb, fBb, fBb);
      }
    }
  }

  const uint32_t uCount = _roChunk.m_uCount;
  if (_pfOutX != nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx) { _pfOutX[uIdx] = v4Val.m_fX; }
  }
  if (_pfOutY != nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx) { _pfOutY[uIdx] = v4Val.m_fY; }
  }
  if (_pfOutZ != nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx) { _pfOutZ[uIdx] = v4Val.m_fZ; }
  }
  if (_pfOutW != nullptr)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx) { _pfOutW[uIdx] = v4Val.m_fW; }
  }
}

// -----------------------------------------------------------------------------
// Kinematics, Forces & Orientation Module Implementations
// -----------------------------------------------------------------------------

void ExecuteAngularVelocity(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfWx = roStore.GetFloat(EBuiltInChannel::AngVelX);
  float* pfWy = roStore.GetFloat(EBuiltInChannel::AngVelY);
  float* pfWz = roStore.GetFloat(EBuiltInChannel::AngVelZ);
  if ((pfWx == nullptr) && (pfWy == nullptr) && (pfWz == nullptr))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SAngularVelocityModuleDesc*>(_pPayload);
  const uint32_t uLaneX = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneY = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneZ = _roCtx.m_roScratchPad.AcquireLane();
  if ((uLaneX == STransientScratchPad128::kInvalidLane) ||
      (uLaneY == STransientScratchPad128::kInvalidLane) ||
      (uLaneZ == STransientScratchPad128::kInvalidLane))
  {
    return;
  }

  float* pfTmpX = _roCtx.m_roScratchPad.GetFloatLane(uLaneX);
  float* pfTmpY = _roCtx.m_roScratchPad.GetFloatLane(uLaneY);
  float* pfTmpZ = _roCtx.m_roScratchPad.GetFloatLane(uLaneZ);

  EvaluateSamplerVec3Chunk(roDesc.m_oAngularVelocity, _roCtx, _roChunk, pfTmpX, pfTmpY, pfTmpZ);

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      continue;
    }

    const float fX = SanitizeFinite(pfTmpX[uIdx], 0.0f);
    const float fY = SanitizeFinite(pfTmpY[uIdx], 0.0f);
    const float fZ = SanitizeFinite(pfTmpZ[uIdx], 0.0f);

    if (roDesc.m_bAdditive)
    {
      if (pfWx != nullptr) { pfWx[uSlot] += fX; }
      if (pfWy != nullptr) { pfWy[uSlot] += fY; }
      if (pfWz != nullptr) { pfWz[uSlot] += fZ; }
    }
    else
    {
      if (pfWx != nullptr) { pfWx[uSlot] = fX; }
      if (pfWy != nullptr) { pfWy[uSlot] = fY; }
      if (pfWz != nullptr) { pfWz[uSlot] = fZ; }
    }
  }
}

void ExecuteUpdateAngularDrag(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdateAngularDragModuleDesc*>(_pPayload);
  if (!IsFiniteFloat(roDesc.m_fDrag) || !(roDesc.m_fDrag > 0.0f) ||
      !IsFiniteFloat(_roCtx.m_fStepDt) || !(_roCtx.m_fStepDt > 0.0f))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfWx = roStore.GetFloat(EBuiltInChannel::AngVelX);
  float* pfWy = roStore.GetFloat(EBuiltInChannel::AngVelY);
  float* pfWz = roStore.GetFloat(EBuiltInChannel::AngVelZ);
  if ((pfWx == nullptr) && (pfWy == nullptr) && (pfWz == nullptr))
  {
    return;
  }

  // Exact exponential damping in (0, 1]: never reverses angular velocity for any dt > 0.
  const float fDampFactor = std::exp(-roDesc.m_fDrag * _roCtx.m_fStepDt);
  const float fMinSpeed =
      (IsFiniteFloat(roDesc.m_fMinAngularSpeed) && (roDesc.m_fMinAngularSpeed > 0.0f))
          ? roDesc.m_fMinAngularSpeed
          : 0.0f;
  const float fMinSpeedSq = fMinSpeed * fMinSpeed;

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      continue;
    }

    if (fMinSpeedSq > 0.0f)
    {
      const float fWx = (pfWx != nullptr) ? pfWx[uSlot] : 0.0f;
      const float fWy = (pfWy != nullptr) ? pfWy[uSlot] : 0.0f;
      const float fWz = (pfWz != nullptr) ? pfWz[uSlot] : 0.0f;
      if (((fWx * fWx) + (fWy * fWy) + (fWz * fWz)) <= fMinSpeedSq)
      {
        continue;
      }
    }

    if (pfWx != nullptr) { pfWx[uSlot] *= fDampFactor; }
    if (pfWy != nullptr) { pfWy[uSlot] *= fDampFactor; }
    if (pfWz != nullptr) { pfWz[uSlot] *= fDampFactor; }
  }
}

void ExecuteUpdatePointForce(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdatePointForceModuleDesc*>(_pPayload);
  if (!IsFiniteFloat(roDesc.m_fStrength) || (roDesc.m_fStrength == 0.0f))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  const float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  float* pfAccX = roStore.GetFloat(EBuiltInChannel::AccX);
  float* pfAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  float* pfAccZ = roStore.GetFloat(EBuiltInChannel::AccZ);
  if (((pfPosX == nullptr) && (pfPosY == nullptr) && (pfPosZ == nullptr)) ||
      ((pfAccX == nullptr) && (pfAccY == nullptr) && (pfAccZ == nullptr)))
  {
    return;
  }

  core::math::Vec3 v3Center(
      SanitizeFinite(roDesc.m_v3Position.m_fX),
      SanitizeFinite(roDesc.m_v3Position.m_fY),
      SanitizeFinite(roDesc.m_v3Position.m_fZ));

  if (roDesc.m_eForceSpace != _roCtx.m_eEffectiveSimSpace)
  {
    if (roDesc.m_eForceSpace == ESimulationSpace::Local)
    {
      v3Center = TransformPointLocalToWorld(_roCtx.m_rm4CurrWorldTransform, v3Center);
    }
    else
    {
      v3Center = TransformPointWorldToLocal(_roCtx.m_rm4CurrWorldTransform, v3Center);
    }
  }

  const float fRadius = (IsFiniteFloat(roDesc.m_fRadius) && (roDesc.m_fRadius > 0.0f)) ? roDesc.m_fRadius : 0.0f;
  const float fRadiusSq = fRadius * fRadius;
  const float fFalloff = (IsFiniteFloat(roDesc.m_fFalloffExponent) && (roDesc.m_fFalloffExponent >= 0.0f))
                             ? roDesc.m_fFalloffExponent
                             : 0.0f;
  const float fEps = (IsFiniteFloat(roDesc.m_fEpsilon) && (roDesc.m_fEpsilon >= kMinForceEpsilon))
                         ? roDesc.m_fEpsilon
                         : kMinForceEpsilon;
  const float fEpsSq = fEps * fEps;

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      continue;
    }

    const float fDx = v3Center.m_fX - ((pfPosX != nullptr) ? pfPosX[uSlot] : 0.0f);
    const float fDy = v3Center.m_fY - ((pfPosY != nullptr) ? pfPosY[uSlot] : 0.0f);
    const float fDz = v3Center.m_fZ - ((pfPosZ != nullptr) ? pfPosZ[uSlot] : 0.0f);
    const float fDistSq = (fDx * fDx) + (fDy * fDy) + (fDz * fDz);

    // Zero-distance guard: no force and no 0/0 singularity at the exact point center.
    if (!IsFiniteFloat(fDistSq) || (fDistSq <= 1.0e-12f))
    {
      continue;
    }
    if ((fRadius > 0.0f) && (fDistSq >= fRadiusSq))
    {
      continue;
    }

    const float fDist = std::sqrt(fDistSq);
    const float fInvDist = 1.0f / fDist;

    float fAtten = 1.0f;
    if (fFalloff > 0.0f)
    {
      if (fFalloff == 2.0f)
      {
        fAtten = 1.0f / (fDistSq + fEpsSq);
      }
      else if (fFalloff == 1.0f)
      {
        fAtten = 1.0f / (fDist + fEps);
      }
      else
      {
        fAtten = 1.0f / std::pow(fDist + fEps, fFalloff);
      }
    }

    if (fRadius > 0.0f)
    {
      fAtten *= Clamp01Safe(1.0f - (fDist / fRadius));
    }

    const float fAccelMag = roDesc.m_fStrength * fAtten;
    if (pfAccX != nullptr) { pfAccX[uSlot] += (fDx * fInvDist) * fAccelMag; }
    if (pfAccY != nullptr) { pfAccY[uSlot] += (fDy * fInvDist) * fAccelMag; }
    if (pfAccZ != nullptr) { pfAccZ[uSlot] += (fDz * fInvDist) * fAccelMag; }
  }
}

void ExecuteUpdateVortex(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdateVortexModuleDesc*>(_pPayload);
  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  const float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  float* pfAccX = roStore.GetFloat(EBuiltInChannel::AccX);
  float* pfAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  float* pfAccZ = roStore.GetFloat(EBuiltInChannel::AccZ);
  if (((pfPosX == nullptr) && (pfPosY == nullptr) && (pfPosZ == nullptr)) ||
      ((pfAccX == nullptr) && (pfAccY == nullptr) && (pfAccZ == nullptr)))
  {
    return;
  }

  core::math::Vec3 v3Center(
      SanitizeFinite(roDesc.m_v3Center.m_fX),
      SanitizeFinite(roDesc.m_v3Center.m_fY),
      SanitizeFinite(roDesc.m_v3Center.m_fZ));
  core::math::Vec3 v3Axis(
      SanitizeFinite(roDesc.m_v3Axis.m_fX),
      SanitizeFinite(roDesc.m_v3Axis.m_fY, 1.0f),
      SanitizeFinite(roDesc.m_v3Axis.m_fZ));

  const float fAxisLenSq = v3Axis.LengthSquared();
  v3Axis = (IsFiniteFloat(fAxisLenSq) && (fAxisLenSq > 1.0e-12f))
               ? (v3Axis * (1.0f / std::sqrt(fAxisLenSq)))
               : core::math::Vec3::Up();

  if (roDesc.m_eForceSpace != _roCtx.m_eEffectiveSimSpace)
  {
    const core::math::Mat4 m4NoScale = RemoveTransformScale(_roCtx.m_rm4CurrWorldTransform);
    if (roDesc.m_eForceSpace == ESimulationSpace::Local)
    {
      v3Center = TransformPointLocalToWorld(_roCtx.m_rm4CurrWorldTransform, v3Center);
      v3Axis = RotateByOrthonormal(m4NoScale, v3Axis);
    }
    else
    {
      v3Center = TransformPointWorldToLocal(_roCtx.m_rm4CurrWorldTransform, v3Center);
      v3Axis = RotateByOrthonormalInverse(m4NoScale, v3Axis);
    }
  }

  const float fTangential = SanitizeFinite(roDesc.m_fTangentialStrength, 0.0f);
  const float fRadialPull = SanitizeFinite(roDesc.m_fRadialPull, 0.0f);
  const float fAxial = SanitizeFinite(roDesc.m_fAxialForce, 0.0f);
  const float fRadius = (IsFiniteFloat(roDesc.m_fRadius) && (roDesc.m_fRadius > 0.0f)) ? roDesc.m_fRadius : 0.0f;
  const float fEps = (IsFiniteFloat(roDesc.m_fEpsilon) && (roDesc.m_fEpsilon >= kMinForceEpsilon))
                         ? roDesc.m_fEpsilon
                         : kMinForceEpsilon;

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      continue;
    }

    const core::math::Vec3 v3Pos(
        (pfPosX != nullptr) ? pfPosX[uSlot] : 0.0f,
        (pfPosY != nullptr) ? pfPosY[uSlot] : 0.0f,
        (pfPosZ != nullptr) ? pfPosZ[uSlot] : 0.0f);

    const core::math::Vec3 v3Rel = v3Pos - v3Center;
    const float fAlongAxis = core::math::Dot(v3Rel, v3Axis);
    const core::math::Vec3 v3Radial = v3Rel - (v3Axis * fAlongAxis);
    const float fRadDistSq = v3Radial.LengthSquared();

    if ((fRadius > 0.0f) && (fRadDistSq >= (fRadius * fRadius)))
    {
      continue;
    }

    core::math::Vec3 v3Accel = v3Axis * fAxial;

    // Epsilon guard: skip tangential/radial division when particle lies on the vortex axis.
    if (IsFiniteFloat(fRadDistSq) && (fRadDistSq > 1.0e-12f))
    {
      const float fRadDist = std::sqrt(fRadDistSq);
      const core::math::Vec3 v3RadDir = v3Radial * (1.0f / fRadDist);
      const core::math::Vec3 v3Tangent = core::math::Cross(v3Axis, v3RadDir);

      float fAtten = 1.0f / (fRadDist + fEps);
      if (fRadius > 0.0f)
      {
        fAtten *= Clamp01Safe(1.0f - (fRadDist / fRadius));
      }

      v3Accel += v3Tangent * (fTangential * fAtten);
      v3Accel -= v3RadDir * (fRadialPull * fAtten);
    }

    if (pfAccX != nullptr) { pfAccX[uSlot] += v3Accel.m_fX; }
    if (pfAccY != nullptr) { pfAccY[uSlot] += v3Accel.m_fY; }
    if (pfAccZ != nullptr) { pfAccZ[uSlot] += v3Accel.m_fZ; }
  }
}

void ExecuteUpdateRotationFacingVelocity(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdateRotationFacingVelocityModuleDesc*>(_pPayload);
  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();

  const float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  if ((pfVelX == nullptr) && (pfVelY == nullptr) && (pfVelZ == nullptr))
  {
    return;
  }

  float* pfRotX = roStore.GetFloat(EBuiltInChannel::RotX);
  float* pfRotY = roStore.GetFloat(EBuiltInChannel::RotY);
  float* pfRotZ = roStore.GetFloat(EBuiltInChannel::RotZ);
  float* pfRotW = roStore.GetFloat(EBuiltInChannel::RotW);
  float* pfRoll = roStore.GetFloat(EBuiltInChannel::Roll);

  const bool bWriteQuat =
      (pfRotX != nullptr) && (pfRotY != nullptr) && (pfRotZ != nullptr) && (pfRotW != nullptr);
  const bool bWriteRoll = roDesc.m_bAlignRoll2D && (pfRoll != nullptr);
  if (!bWriteQuat && !bWriteRoll)
  {
    return;
  }

  core::math::Vec3 v3RefUp(
      SanitizeFinite(roDesc.m_v3ReferenceUp.m_fX),
      SanitizeFinite(roDesc.m_v3ReferenceUp.m_fY, 1.0f),
      SanitizeFinite(roDesc.m_v3ReferenceUp.m_fZ));
  const float fUpLenSq = v3RefUp.LengthSquared();
  v3RefUp = (IsFiniteFloat(fUpLenSq) && (fUpLenSq > 1.0e-12f))
                ? (v3RefUp * (1.0f / std::sqrt(fUpLenSq)))
                : core::math::Vec3::Up();

  const float fMinSpeed =
      (IsFiniteFloat(roDesc.m_fMinSpeed) && (roDesc.m_fMinSpeed >= 1.0e-6f))
          ? roDesc.m_fMinSpeed
          : 1.0e-4f;
  const float fMinSpeedSq = fMinSpeed * fMinSpeed;

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      continue;
    }

    const float fVx = (pfVelX != nullptr) ? pfVelX[uSlot] : 0.0f;
    const float fVy = (pfVelY != nullptr) ? pfVelY[uSlot] : 0.0f;
    const float fVz = (pfVelZ != nullptr) ? pfVelZ[uSlot] : 0.0f;
    const float fSpeedSq = (fVx * fVx) + (fVy * fVy) + (fVz * fVz);

    // Zero-velocity / NaN guard: preserve existing orientation cleanly.
    if (!IsFiniteFloat(fSpeedSq) || (fSpeedSq <= fMinSpeedSq))
    {
      continue;
    }

    if (bWriteQuat)
    {
      const float fInvSpeed = 1.0f / std::sqrt(fSpeedSq);
      const core::math::Vec3 v3Forward(fVx * fInvSpeed, fVy * fInvSpeed, fVz * fInvSpeed);

      // Collinear-up guard: switch to a guaranteed orthogonal fallback up vector.
      core::math::Vec3 v3Up = v3RefUp;
      if (std::fabs(core::math::Dot(v3Forward, v3Up)) > 0.999f)
      {
        v3Up = (std::fabs(v3Forward.m_fX) < 0.9f)
                   ? core::math::Vec3::UnitX()
                   : core::math::Vec3::UnitZ();
      }

      // Right-Handed Y-Up basis where local Forward (-Z) aligns with v3Forward.
      const core::math::Vec3 v3ZAxis = -v3Forward;
      const core::math::Vec3 v3XAxis = core::math::Cross(v3Up, v3ZAxis).Normalize();
      const core::math::Vec3 v3YAxis = core::math::Cross(v3ZAxis, v3XAxis);

      core::math::Mat4 m4Basis = core::math::Mat4::Identity();
      m4Basis[0u] = core::math::Vec4(v3XAxis.m_fX, v3XAxis.m_fY, v3XAxis.m_fZ, 0.0f);
      m4Basis[1u] = core::math::Vec4(v3YAxis.m_fX, v3YAxis.m_fY, v3YAxis.m_fZ, 0.0f);
      m4Basis[2u] = core::math::Vec4(v3ZAxis.m_fX, v3ZAxis.m_fY, v3ZAxis.m_fZ, 0.0f);

      const core::math::Quat qRot = core::math::Quat::FromMat4(m4Basis).Normalize();
      pfRotX[uSlot] = qRot.m_fX;
      pfRotY[uSlot] = qRot.m_fY;
      pfRotZ[uSlot] = qRot.m_fZ;
      pfRotW[uSlot] = qRot.m_fW;
    }

    if (bWriteRoll)
    {
      if ((fVx * fVx + fVy * fVy) > fMinSpeedSq)
      {
        pfRoll[uSlot] = std::atan2(fVy, fVx);
      }
    }
  }
}

void ExecuteUpdateStretchByVelocity(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdateStretchByVelocityModuleDesc*>(_pPayload);
  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();

  const float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  float* pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  float* pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);
  float* pfSizeZ = roStore.GetFloat(EBuiltInChannel::SizeZ);
  if ((pfSizeX == nullptr) && (pfSizeY == nullptr) && (pfSizeZ == nullptr))
  {
    return;
  }

  const float fScale = SanitizeFinite(roDesc.m_fVelocityScale, 0.0f);
  const float fMinStretch = SanitizeFinite(roDesc.m_fMinStretch, 1.0f);
  const float fMaxStretch =
      (IsFiniteFloat(roDesc.m_fMaxStretch) && (roDesc.m_fMaxStretch >= fMinStretch))
          ? roDesc.m_fMaxStretch
          : fMinStretch;

  const float fBaseX = SanitizeFinite(roDesc.m_v3BaseSize.m_fX, 1.0f);
  const float fBaseY = SanitizeFinite(roDesc.m_v3BaseSize.m_fY, 1.0f);
  const float fBaseZ = SanitizeFinite(roDesc.m_v3BaseSize.m_fZ, 1.0f);
  const uint8_t uAxis = (roDesc.m_uStretchAxis <= 2u) ? roDesc.m_uStretchAxis : 1u;

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint32_t uSlot = uOffset + uIdx;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      continue;
    }

    const float fVx = (pfVelX != nullptr) ? pfVelX[uSlot] : 0.0f;
    const float fVy = (pfVelY != nullptr) ? pfVelY[uSlot] : 0.0f;
    const float fVz = (pfVelZ != nullptr) ? pfVelZ[uSlot] : 0.0f;
    const float fSpeedSq = (fVx * fVx) + (fVy * fVy) + (fVz * fVz);
    const float fSpeed = (IsFiniteFloat(fSpeedSq) && (fSpeedSq > 0.0f)) ? std::sqrt(fSpeedSq) : 0.0f;
    const float fStretch = core::math::Clamp(1.0f + (fSpeed * fScale), fMinStretch, fMaxStretch);

    if (pfSizeX != nullptr)
    {
      pfSizeX[uSlot] = (uAxis == 0u) ? (fBaseX * fStretch) : fBaseX;
    }
    if (pfSizeY != nullptr)
    {
      pfSizeY[uSlot] = (uAxis == 1u) ? (fBaseY * fStretch) : fBaseY;
    }
    if (pfSizeZ != nullptr)
    {
      pfSizeZ[uSlot] = (uAxis == 2u) ? (fBaseZ * fStretch) : fBaseZ;
    }
  }
}

void ExecuteUpdateCurlNoise3D(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdateCurlNoise3DModuleDesc*>(_pPayload);
  const uint32_t uLaneX = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneY = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneZ = _roCtx.m_roScratchPad.AcquireLane();
  if ((uLaneX == STransientScratchPad128::kInvalidLane) ||
      (uLaneY == STransientScratchPad128::kInvalidLane) ||
      (uLaneZ == STransientScratchPad128::kInvalidLane))
  {
    return;
  }

  float* pfTmpX = _roCtx.m_roScratchPad.GetFloatLane(uLaneX);
  float* pfTmpY = _roCtx.m_roScratchPad.GetFloatLane(uLaneY);
  float* pfTmpZ = _roCtx.m_roScratchPad.GetFloatLane(uLaneZ);

  SampleCurlNoise3DVec3Chunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmpX, pfTmpY, pfTmpZ);

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  if (roDesc.m_oTarget.m_uComponentCount >= 1u)
  {
    ApplyScalarChunkToChannel(roStore, roDesc.m_oTarget.m_auChannels[0u], roDesc.m_oTarget.m_eWriteOp, _roChunk, pfTmpX);
  }
  if (roDesc.m_oTarget.m_uComponentCount >= 2u)
  {
    ApplyScalarChunkToChannel(roStore, roDesc.m_oTarget.m_auChannels[1u], roDesc.m_oTarget.m_eWriteOp, _roChunk, pfTmpY);
  }
  if (roDesc.m_oTarget.m_uComponentCount >= 3u)
  {
    ApplyScalarChunkToChannel(roStore, roDesc.m_oTarget.m_auChannels[2u], roDesc.m_oTarget.m_eWriteOp, _roChunk, pfTmpZ);
  }
}

// -----------------------------------------------------------------------------
// Channel-Writing Sampler Module Implementations
// -----------------------------------------------------------------------------

void ExecuteConstantChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SConstantChannelModuleDesc*>(_pPayload);
  const float afVals[4]{
      SanitizeFinite(roDesc.m_v4Value.m_fX),
      SanitizeFinite(roDesc.m_v4Value.m_fY),
      SanitizeFinite(roDesc.m_v4Value.m_fZ),
      SanitizeFinite(roDesc.m_v4Value.m_fW)};

  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane)
  {
    return;
  }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();

  const uint8_t uComps = (roDesc.m_oTarget.m_uComponentCount <= 4u) ? roDesc.m_oTarget.m_uComponentCount : 4u;
  for (uint8_t uComp = 0u; uComp < uComps; ++uComp)
  {
    for (uint32_t uIdx = 0u; uIdx < _roChunk.m_uCount; ++uIdx)
    {
      pfTmp[uIdx] = afVals[uComp];
    }
    ApplyScalarChunkToChannel(roStore, roDesc.m_oTarget.m_auChannels[uComp], roDesc.m_oTarget.m_eWriteOp, _roChunk, pfTmp);
  }
}

void ExecuteUniformRandomChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUniformRandomChannelModuleDesc*>(_pPayload);
  const uint8_t uComps = (roDesc.m_oTarget.m_uComponentCount <= 4u) ? roDesc.m_oTarget.m_uComponentCount : 4u;
  if (uComps == 0u)
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  if (uComps == 1u)
  {
    const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
    if (uLane == STransientScratchPad128::kInvalidLane) { return; }
    float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
    const SSamplerFloatDesc oSampler = SSamplerFloatDesc::MakeUniformRandom(roDesc.m_v4Min.m_fX, roDesc.m_v4Max.m_fX);
    EvaluateSamplerFloatChunk(oSampler, _roCtx, _roChunk, pfTmp);
    ApplyScalarChunkToChannel(roStore, roDesc.m_oTarget.m_auChannels[0u], roDesc.m_oTarget.m_eWriteOp, _roChunk, pfTmp);
    return;
  }

  const uint32_t uLaneX = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneY = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneZ = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneW = _roCtx.m_roScratchPad.AcquireLane();
  if ((uLaneX == STransientScratchPad128::kInvalidLane) ||
      (uLaneY == STransientScratchPad128::kInvalidLane) ||
      (uLaneZ == STransientScratchPad128::kInvalidLane) ||
      (uLaneW == STransientScratchPad128::kInvalidLane))
  {
    return;
  }

  float* apLanes[4]{
      _roCtx.m_roScratchPad.GetFloatLane(uLaneX),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneY),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneZ),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneW)};

  const SSamplerVec4Desc oSampler =
      SSamplerVec4Desc::MakeUniformRandom(roDesc.m_v4Min, roDesc.m_v4Max, roDesc.m_bUniformComponents);
  EvaluateSamplerVec4Chunk(oSampler, _roCtx, _roChunk, apLanes[0], apLanes[1], apLanes[2], apLanes[3]);

  for (uint8_t uComp = 0u; uComp < uComps; ++uComp)
  {
    ApplyScalarChunkToChannel(
        roStore,
        roDesc.m_oTarget.m_auChannels[uComp],
        roDesc.m_oTarget.m_eWriteOp,
        _roChunk,
        apLanes[uComp]);
  }
}

void ExecuteGaussianRandomChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SGaussianRandomChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleGaussianRandomFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteWeightedChoiceChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SWeightedChoiceChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleWeightedChoiceFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteParticleHashChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SParticleHashChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleParticleHashFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteLinearChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SLinearChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleLinearFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteCurveLutChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SCurveLutChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleCurveLutFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteColorGradientLutChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SColorGradientLutChannelModuleDesc*>(_pPayload);

  const uint32_t uLaneR = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneG = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneB = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneA = _roCtx.m_roScratchPad.AcquireLane();
  if ((uLaneR == STransientScratchPad128::kInvalidLane) ||
      (uLaneG == STransientScratchPad128::kInvalidLane) ||
      (uLaneB == STransientScratchPad128::kInvalidLane) ||
      (uLaneA == STransientScratchPad128::kInvalidLane))
  {
    return;
  }

  float* apLanes[4]{
      _roCtx.m_roScratchPad.GetFloatLane(uLaneR),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneG),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneB),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneA)};

  SampleColorGradientLutVec4Chunk(
      &roDesc.m_oSampler,
      _roCtx,
      _roChunk,
      apLanes[0],
      apLanes[1],
      apLanes[2],
      apLanes[3]);

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  const uint8_t uComps = (roDesc.m_oTarget.m_uComponentCount <= 4u) ? roDesc.m_oTarget.m_uComponentCount : 4u;
  for (uint8_t uComp = 0u; uComp < uComps; ++uComp)
  {
    ApplyScalarChunkToChannel(
        roStore,
        roDesc.m_oTarget.m_auChannels[uComp],
        roDesc.m_oTarget.m_eWriteOp,
        _roChunk,
        apLanes[uComp]);
  }
}

void ExecuteRemapChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SRemapChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleRemapFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteSimplexNoise1DChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SSimplexNoise1DChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleSimplexNoise1DFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteSimplexNoise3DChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SSimplexNoise3DChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleSimplexNoise3DFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteOscillatorChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SOscillatorChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleOscillatorFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteFlipbookChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SFlipbookChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleFlipbookFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteRandomSubUvChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SRandomSubUvChannelModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane) { return; }
  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  SampleRandomSubUvFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
  ApplyScalarChunkToBinding(_roCtx.m_roStorage.GetStore(), roDesc.m_oTarget, _roChunk, pfTmp);
}

void ExecuteBlackboardParamChannel(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u)) { return; }
  const auto& roDesc = *static_cast<const SBlackboardParamChannelModuleDesc*>(_pPayload);
  const uint8_t uComps = (roDesc.m_oTarget.m_uComponentCount <= 4u) ? roDesc.m_oTarget.m_uComponentCount : 4u;
  if (uComps == 0u) { return; }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  if (uComps == 1u)
  {
    const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
    if (uLane == STransientScratchPad128::kInvalidLane) { return; }
    float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
    SampleBlackboardFloatChunk(&roDesc.m_oSampler, _roCtx, _roChunk, pfTmp);
    ApplyScalarChunkToChannel(roStore, roDesc.m_oTarget.m_auChannels[0u], roDesc.m_oTarget.m_eWriteOp, _roChunk, pfTmp);
    return;
  }

  if (uComps <= 3u)
  {
    const uint32_t uLaneX = _roCtx.m_roScratchPad.AcquireLane();
    const uint32_t uLaneY = _roCtx.m_roScratchPad.AcquireLane();
    const uint32_t uLaneZ = _roCtx.m_roScratchPad.AcquireLane();
    if ((uLaneX == STransientScratchPad128::kInvalidLane) ||
        (uLaneY == STransientScratchPad128::kInvalidLane) ||
        (uLaneZ == STransientScratchPad128::kInvalidLane))
    {
      return;
    }
    float* apLanes[3]{
        _roCtx.m_roScratchPad.GetFloatLane(uLaneX),
        _roCtx.m_roScratchPad.GetFloatLane(uLaneY),
        _roCtx.m_roScratchPad.GetFloatLane(uLaneZ)};
    SampleBlackboardVec3Chunk(&roDesc.m_oSampler, _roCtx, _roChunk, apLanes[0], apLanes[1], apLanes[2]);
    for (uint8_t uComp = 0u; uComp < uComps; ++uComp)
    {
      ApplyScalarChunkToChannel(
          roStore,
          roDesc.m_oTarget.m_auChannels[uComp],
          roDesc.m_oTarget.m_eWriteOp,
          _roChunk,
          apLanes[uComp]);
    }
    return;
  }

  const uint32_t uLaneX = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneY = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneZ = _roCtx.m_roScratchPad.AcquireLane();
  const uint32_t uLaneW = _roCtx.m_roScratchPad.AcquireLane();
  if ((uLaneX == STransientScratchPad128::kInvalidLane) ||
      (uLaneY == STransientScratchPad128::kInvalidLane) ||
      (uLaneZ == STransientScratchPad128::kInvalidLane) ||
      (uLaneW == STransientScratchPad128::kInvalidLane))
  {
    return;
  }

  float* apLanes[4]{
      _roCtx.m_roScratchPad.GetFloatLane(uLaneX),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneY),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneZ),
      _roCtx.m_roScratchPad.GetFloatLane(uLaneW)};
  SampleBlackboardVec4Chunk(&roDesc.m_oSampler, _roCtx, _roChunk, apLanes[0], apLanes[1], apLanes[2], apLanes[3]);
  for (uint8_t uComp = 0u; uComp < 4u; ++uComp)
  {
    ApplyScalarChunkToChannel(
        roStore,
        roDesc.m_oTarget.m_auChannels[uComp],
        roDesc.m_oTarget.m_eWriteOp,
        _roChunk,
        apLanes[uComp]);
  }
}

// -----------------------------------------------------------------------------
// Cold-Path Declarative Module Binding Helpers (PsyLoader -> BindDeclarativeModules)
// -----------------------------------------------------------------------------

namespace detail
{

namespace
{

enum class ESamplerModuleKind : uint8_t
{
  Unknown = 0u,
  Constant,
  UniformRandom,
  GaussianRandom,
  WeightedChoice,
  ParticleHash,
  Linear,
  CurveLut,
  ColorGradientLut,
  Remap,
  SimplexNoise1D,
  SimplexNoise3D,
  CurlNoise3D,
  Oscillator,
  AngularVelocity,
  AngularDrag,
  PointForce,
  Vortex,
  RotationFacingVelocity,
  StretchByVelocity,
  Flipbook,
  RandomSubUv,
  BlackboardParam
};

[[nodiscard]] const SPsyModuleParam* FindParam(
    const SPsyModuleDesc& _roMod,
    std::string_view _svName) noexcept
{
  for (const SPsyModuleParam& roParam : _roMod.m_vctParams)
  {
    if (roParam.m_sName == _svName)
    {
      return &roParam;
    }
  }
  return nullptr;
}

[[nodiscard]] core::math::Vec3 ToVec3(const SPsyModuleParam& _roParam) noexcept
{
  if (_roParam.m_uComponentCount == 1u)
  {
    return core::math::Vec3(_roParam.m_v4Value.m_fX);
  }
  return core::math::Vec3(_roParam.m_v4Value.m_fX, _roParam.m_v4Value.m_fY, _roParam.m_v4Value.m_fZ);
}

[[nodiscard]] ESimulationSpace ParseSpaceParam(
    const SPsyModuleDesc& _roMod,
    ESimulationSpace _eDefault) noexcept
{
  const SPsyModuleParam* pSpace = FindParam(_roMod, "space");
  if (pSpace == nullptr)
  {
    return _eDefault;
  }
  if (pSpace->m_bIsString)
  {
    if (pSpace->m_sStringValue == "Local") { return ESimulationSpace::Local; }
    if (pSpace->m_sStringValue == "World") { return ESimulationSpace::World; }
    return _eDefault;
  }
  return (pSpace->m_v4Value.m_fX != 0.0f) ? ESimulationSpace::World : ESimulationSpace::Local;
}

[[nodiscard]] EChannelWriteOp ParseWriteOp(
    const SPsyModuleDesc& _roMod,
    EChannelWriteOp _eDefault = EChannelWriteOp::Set) noexcept
{
  const SPsyModuleParam* pOp = FindParam(_roMod, "operation");
  if (pOp == nullptr)
  {
    return _eDefault;
  }
  if (pOp->m_bIsString)
  {
    if (pOp->m_sStringValue == "Add") { return EChannelWriteOp::Add; }
    if (pOp->m_sStringValue == "Multiply") { return EChannelWriteOp::Multiply; }
    return EChannelWriteOp::Set;
  }
  const uint32_t uVal = static_cast<uint32_t>(pOp->m_v4Value.m_fX);
  if (uVal == 1u) { return EChannelWriteOp::Add; }
  if (uVal == 2u) { return EChannelWriteOp::Multiply; }
  return EChannelWriteOp::Set;
}

[[nodiscard]] STargetChannelBinding ResolveTargetChannel(
    const CChannelRegistry& _roRegistry,
    const SPsyModuleDesc& _roMod,
    const STargetChannelBinding& _roFallback,
    EChannelWriteOp _eDefaultOp = EChannelWriteOp::Set) noexcept
{
  STargetChannelBinding oBinding = _roFallback;
  if (!_roMod.m_sTargetChannel.empty())
  {
    const ChannelId uScalar = _roRegistry.FindChannel(_roMod.m_sTargetChannel);
    if (uScalar != kInvalidChannelId)
    {
      oBinding = STargetChannelBinding::MakeScalar(uScalar, _eDefaultOp);
    }
    else
    {
      SVectorChannelGroup oGroup{};
      if (_roRegistry.ResolveVectorGroup(_roMod.m_sTargetChannel, oGroup) && (oGroup.m_uComponentCount > 0u))
      {
        oBinding = STargetChannelBinding{};
        oBinding.m_uComponentCount = oGroup.m_uComponentCount;
        for (uint8_t uIdx = 0u; uIdx < oGroup.m_uComponentCount && uIdx < 4u; ++uIdx)
        {
          oBinding.m_auChannels[uIdx] = oGroup.m_auChannels[uIdx];
        }
      }
    }
  }
  oBinding.m_eWriteOp = ParseWriteOp(_roMod, _eDefaultOp);
  return oBinding;
}

[[nodiscard]] SInterpolationInput ParseInterpolationInput(
    const CChannelRegistry& _roRegistry,
    const SPsyModuleDesc& _roMod) noexcept
{
  SInterpolationInput oIn = SInterpolationInput::MakeParticleLifetime();

  if (const SPsyModuleParam* pMode = FindParam(_roMod, "interpolationMode"))
  {
    if (pMode->m_bIsString)
    {
      if (pMode->m_sStringValue == "DeltaTime")
      {
        oIn = SInterpolationInput::MakeDeltaTime();
      }
      else if (pMode->m_sStringValue == "SystemLifetime")
      {
        oIn = SInterpolationInput::MakeSystemLifetime();
      }
      else if (pMode->m_sStringValue == "SetLifetime")
      {
        oIn = SInterpolationInput::MakeSetLifetime();
      }
      else if (pMode->m_sStringValue == "ParticleLifetime")
      {
        oIn = SInterpolationInput::MakeParticleLifetime();
      }
      else if ((pMode->m_sStringValue == "NormalizedAttribute") || (pMode->m_sStringValue == "Attribute"))
      {
        oIn.m_eMode = EInterpolationMode::NormalizedAttribute;
      }
    }
    else
    {
      const uint32_t uMode = static_cast<uint32_t>(pMode->m_v4Value.m_fX);
      if (uMode <= static_cast<uint32_t>(EInterpolationMode::NormalizedAttribute))
      {
        oIn.m_eMode = static_cast<EInterpolationMode>(uMode);
        if (oIn.m_eMode == EInterpolationMode::DeltaTime)
        {
          oIn.m_bClampOutput = false;
        }
      }
    }
  }

  if (const SPsyModuleParam* pSrc = FindParam(_roMod, "sourceChannel"))
  {
    if (pSrc->m_bIsString && !pSrc->m_sStringValue.empty())
    {
      oIn.m_uAttributeChannel = _roRegistry.FindChannel(pSrc->m_sStringValue);
      if (oIn.m_uAttributeChannel != kInvalidChannelId)
      {
        oIn.m_eMode = EInterpolationMode::NormalizedAttribute;
      }
    }
  }

  if (const SPsyModuleParam* pMin = FindParam(_roMod, "attrMin"))
  {
    oIn.m_fAttributeMin = pMin->m_v4Value.m_fX;
  }
  if (const SPsyModuleParam* pMax = FindParam(_roMod, "attrMax"))
  {
    oIn.m_fAttributeMax = pMax->m_v4Value.m_fX;
  }
  if (const SPsyModuleParam* pClamp = FindParam(_roMod, "clampInput"))
  {
    oIn.m_bClampOutput = (pClamp->m_v4Value.m_fX != 0.0f);
  }

  return oIn;
}

[[nodiscard]] ESamplerModuleKind ClassifySamplerModule(const SPsyModuleDesc& _roMod) noexcept
{
  if ((_roMod.m_eStage != EPsyModuleStage::Initializer) && (_roMod.m_eStage != EPsyModuleStage::Updater))
  {
    return ESamplerModuleKind::Unknown;
  }

  const std::string_view svType = _roMod.m_sType;
  if (svType == "Constant") { return ESamplerModuleKind::Constant; }
  if (svType == "UniformRandom") { return ESamplerModuleKind::UniformRandom; }
  if (svType == "GaussianRandom") { return ESamplerModuleKind::GaussianRandom; }
  if (svType == "WeightedChoice") { return ESamplerModuleKind::WeightedChoice; }
  if (svType == "ParticleHash") { return ESamplerModuleKind::ParticleHash; }
  if (svType == "Linear") { return ESamplerModuleKind::Linear; }
  if ((svType == "CurveLUT") || (svType == "CurveLut") || (svType == "SizeOverLife"))
  {
    return ESamplerModuleKind::CurveLut;
  }
  if ((svType == "ColorGradientLUT") || (svType == "ColorGradientLut") || (svType == "ColorOverLife"))
  {
    return ESamplerModuleKind::ColorGradientLut;
  }
  if (svType == "Remap") { return ESamplerModuleKind::Remap; }
  if (svType == "SimplexNoise1D") { return ESamplerModuleKind::SimplexNoise1D; }
  if (svType == "SimplexNoise3D") { return ESamplerModuleKind::SimplexNoise3D; }
  if (svType == "SimplexNoise")
  {
    if (const SPsyModuleParam* pDim = FindParam(_roMod, "dimensions"))
    {
      return (pDim->m_v4Value.m_fX <= 1.5f) ? ESamplerModuleKind::SimplexNoise1D : ESamplerModuleKind::SimplexNoise3D;
    }
    return (FindParam(_roMod, "interpolationMode") != nullptr)
               ? ESamplerModuleKind::SimplexNoise1D
               : ESamplerModuleKind::SimplexNoise3D;
  }
  if (svType == "CurlNoise3D") { return ESamplerModuleKind::CurlNoise3D; }
  if (svType == "Oscillator") { return ESamplerModuleKind::Oscillator; }
  if ((svType == "AngularVelocity") || (svType == "InitAngularVelocity"))
  {
    return ESamplerModuleKind::AngularVelocity;
  }
  if ((svType == "AngularDrag") || (svType == "UpdateAngularDrag"))
  {
    return ESamplerModuleKind::AngularDrag;
  }
  if ((svType == "PointForce") || (svType == "UpdatePointForce"))
  {
    return ESamplerModuleKind::PointForce;
  }
  if ((svType == "Vortex") || (svType == "UpdateVortex"))
  {
    return ESamplerModuleKind::Vortex;
  }
  if ((svType == "RotationFacingVelocity") || (svType == "UpdateRotationFacingVelocity"))
  {
    return ESamplerModuleKind::RotationFacingVelocity;
  }
  if ((svType == "StretchByVelocity") || (svType == "UpdateStretchByVelocity"))
  {
    return ESamplerModuleKind::StretchByVelocity;
  }
  if ((svType == "Flipbook") || (svType == "UpdateFlipbook"))
  {
    return ESamplerModuleKind::Flipbook;
  }
  if ((svType == "RandomSubUV") || (svType == "InitRandomSubUV"))
  {
    return ESamplerModuleKind::RandomSubUv;
  }
  if (svType == "BlackboardParam") { return ESamplerModuleKind::BlackboardParam; }

  return ESamplerModuleKind::Unknown;
}

[[nodiscard]] size_t Align16(size_t _uBytes) noexcept
{
  return (_uBytes + 15u) & ~static_cast<size_t>(15u);
}

void AppendModuleBinding(
    SParticleSetAssetDesc& _roSet,
    EPsyModuleStage _eStage,
    const SParticleModuleBinding& _roBinding)
{
  if (_eStage == EPsyModuleStage::Initializer)
  {
    _roSet.m_vctInitializers.push_back(_roBinding);
  }
  else if (_eStage == EPsyModuleStage::Updater)
  {
    _roSet.m_vctUpdaters.push_back(_roBinding);
  }
}

} // namespace

size_t EstimateSamplerModulePayloadBytes(const SPsyModuleDesc& _roMod) noexcept
{
  switch (ClassifySamplerModule(_roMod))
  {
    case ESamplerModuleKind::Constant:               return Align16(sizeof(SConstantChannelModuleDesc));
    case ESamplerModuleKind::UniformRandom:          return Align16(sizeof(SUniformRandomChannelModuleDesc));
    case ESamplerModuleKind::GaussianRandom:         return Align16(sizeof(SGaussianRandomChannelModuleDesc));
    case ESamplerModuleKind::WeightedChoice:         return Align16(sizeof(SWeightedChoiceChannelModuleDesc));
    case ESamplerModuleKind::ParticleHash:           return Align16(sizeof(SParticleHashChannelModuleDesc));
    case ESamplerModuleKind::Linear:                 return Align16(sizeof(SLinearChannelModuleDesc));
    case ESamplerModuleKind::CurveLut:               return Align16(sizeof(SCurveLutChannelModuleDesc));
    case ESamplerModuleKind::ColorGradientLut:       return Align16(sizeof(SColorGradientLutChannelModuleDesc));
    case ESamplerModuleKind::Remap:                  return Align16(sizeof(SRemapChannelModuleDesc));
    case ESamplerModuleKind::SimplexNoise1D:         return Align16(sizeof(SSimplexNoise1DChannelModuleDesc));
    case ESamplerModuleKind::SimplexNoise3D:         return Align16(sizeof(SSimplexNoise3DChannelModuleDesc));
    case ESamplerModuleKind::CurlNoise3D:            return Align16(sizeof(SUpdateCurlNoise3DModuleDesc));
    case ESamplerModuleKind::Oscillator:             return Align16(sizeof(SOscillatorChannelModuleDesc));
    case ESamplerModuleKind::AngularVelocity:        return Align16(sizeof(SAngularVelocityModuleDesc));
    case ESamplerModuleKind::AngularDrag:            return Align16(sizeof(SUpdateAngularDragModuleDesc));
    case ESamplerModuleKind::PointForce:             return Align16(sizeof(SUpdatePointForceModuleDesc));
    case ESamplerModuleKind::Vortex:                 return Align16(sizeof(SUpdateVortexModuleDesc));
    case ESamplerModuleKind::RotationFacingVelocity: return Align16(sizeof(SUpdateRotationFacingVelocityModuleDesc));
    case ESamplerModuleKind::StretchByVelocity:      return Align16(sizeof(SUpdateStretchByVelocityModuleDesc));
    case ESamplerModuleKind::Flipbook:               return Align16(sizeof(SFlipbookChannelModuleDesc));
    case ESamplerModuleKind::RandomSubUv:            return Align16(sizeof(SRandomSubUvChannelModuleDesc));
    case ESamplerModuleKind::BlackboardParam:        return Align16(sizeof(SBlackboardParamChannelModuleDesc));
    case ESamplerModuleKind::Unknown:
    default:
      return 0u;
  }
}

bool BindSamplerModule(
    CParticleSystemAsset& _roAsset,
    SParticleSetAssetDesc& _roSet,
    const SPsyModuleDesc& _roMod,
    bool& _rbOutRecognized) noexcept
{
  const ESamplerModuleKind eKind = ClassifySamplerModule(_roMod);
  if (eKind == ESamplerModuleKind::Unknown)
  {
    _rbOutRecognized = false;
    return true;
  }

  _rbOutRecognized = true;
  const CChannelRegistry& roReg = _roAsset.GetChannelRegistry();

  switch (eKind)
  {
    case ESamplerModuleKind::Constant:
    {
      SConstantChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      if (const SPsyModuleParam* pVal = FindParam(_roMod, "value"))
      {
        oDesc.m_v4Value = pVal->m_v4Value;
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeConstantChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::UniformRandom:
    {
      SUniformRandomChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      if (const SPsyModuleParam* pMin = FindParam(_roMod, "min")) { oDesc.m_v4Min = pMin->m_v4Value; }
      if (const SPsyModuleParam* pMax = FindParam(_roMod, "max")) { oDesc.m_v4Max = pMax->m_v4Value; }
      if (const SPsyModuleParam* pUni = FindParam(_roMod, "uniform"))
      {
        oDesc.m_bUniformComponents = (pUni->m_v4Value.m_fX != 0.0f);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeUniformRandomChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::GaussianRandom:
    {
      SGaussianRandomChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      if (const SPsyModuleParam* p = FindParam(_roMod, "mean")) { oDesc.m_oSampler.m_fMean = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "stdDev")) { oDesc.m_oSampler.m_fStdDev = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "min"))
      {
        oDesc.m_oSampler.m_fMinClamp = p->m_v4Value.m_fX;
        oDesc.m_oSampler.m_bClamp = true;
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "max"))
      {
        oDesc.m_oSampler.m_fMaxClamp = p->m_v4Value.m_fX;
        oDesc.m_oSampler.m_bClamp = true;
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeGaussianRandomChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::WeightedChoice:
    {
      SWeightedChoiceChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      const SPsyModuleParam* pVals = FindParam(_roMod, "values");
      const SPsyModuleParam* pWeights = FindParam(_roMod, "weights");
      if (pVals != nullptr)
      {
        const uint32_t uCount = (pVals->m_uComponentCount <= SWeightedChoiceSamplerDesc::kMaxChoices)
                                    ? static_cast<uint32_t>(pVals->m_uComponentCount)
                                    : SWeightedChoiceSamplerDesc::kMaxChoices;
        oDesc.m_oSampler.m_uCount = uCount;
        for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
        {
          oDesc.m_oSampler.m_afValues[uIdx] = pVals->GetComponent(uIdx);
          oDesc.m_oSampler.m_afWeights[uIdx] =
              ((pWeights != nullptr) && (uIdx < pWeights->m_uComponentCount))
                  ? pWeights->GetComponent(uIdx)
                  : 1.0f;
        }
      }
      if (const SPsyModuleParam* pSalt = FindParam(_roMod, "salt"))
      {
        oDesc.m_oSampler.m_uSalt = static_cast<uint32_t>(pSalt->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* pHash = FindParam(_roMod, "useParticleHash"))
      {
        oDesc.m_oSampler.m_bUseParticleHash = (pHash->m_v4Value.m_fX != 0.0f);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeWeightedChoiceChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::ParticleHash:
    {
      SParticleHashChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      if (const SPsyModuleParam* p = FindParam(_roMod, "min")) { oDesc.m_oSampler.m_fMin = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "max")) { oDesc.m_oSampler.m_fMax = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "salt"))
      {
        oDesc.m_oSampler.m_uSalt = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeParticleHashChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::Linear:
    {
      SLinearChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      oDesc.m_oSampler.m_oInput = ParseInterpolationInput(roReg, _roMod);
      if (const SPsyModuleParam* p = FindParam(_roMod, "start")) { oDesc.m_oSampler.m_fStart = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "end")) { oDesc.m_oSampler.m_fEnd = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "easing"))
      {
        if (p->m_bIsString)
        {
          if (p->m_sStringValue == "SmoothStep") { oDesc.m_oSampler.m_eEasing = EEasingMode::SmoothStep; }
          else if (p->m_sStringValue == "EaseIn") { oDesc.m_oSampler.m_eEasing = EEasingMode::EaseIn; }
          else if (p->m_sStringValue == "EaseOut") { oDesc.m_oSampler.m_eEasing = EEasingMode::EaseOut; }
          else { oDesc.m_oSampler.m_eEasing = EEasingMode::Linear; }
        }
        else
        {
          const uint32_t uVal = static_cast<uint32_t>(p->m_v4Value.m_fX);
          if (uVal <= static_cast<uint32_t>(EEasingMode::EaseOut))
          {
            oDesc.m_oSampler.m_eEasing = static_cast<EEasingMode>(uVal);
          }
        }
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeLinearChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::CurveLut:
    {
      SCurveLutChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      oDesc.m_oSampler.m_oInput = ParseInterpolationInput(roReg, _roMod);
      oDesc.m_oSampler.m_uLutIndex = _roAsset.FindCurveLutIndex(_roMod.m_sLutName);
      if (const SPsyModuleParam* p = FindParam(_roMod, "scale")) { oDesc.m_oSampler.m_fScale = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "bias")) { oDesc.m_oSampler.m_fBias = p->m_v4Value.m_fX; }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeCurveLutChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::ColorGradientLut:
    {
      SColorGradientLutChannelModuleDesc oDesc{};
      const STargetChannelBinding oDefaultColor = STargetChannelBinding::MakeVec4(
          ToChannelId(EBuiltInChannel::ColorR),
          ToChannelId(EBuiltInChannel::ColorG),
          ToChannelId(EBuiltInChannel::ColorB),
          ToChannelId(EBuiltInChannel::ColorA));
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, oDefaultColor);
      oDesc.m_oSampler.m_oInput = ParseInterpolationInput(roReg, _roMod);
      oDesc.m_oSampler.m_uLutIndex = _roAsset.FindColorGradientLutIndex(_roMod.m_sLutName);
      if (const SPsyModuleParam* p = FindParam(_roMod, "intensityScale"))
      {
        oDesc.m_oSampler.m_fIntensityScale = p->m_v4Value.m_fX;
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeColorGradientLutChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::Remap:
    {
      SRemapChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      oDesc.m_oSampler.m_oInput = ParseInterpolationInput(roReg, _roMod);
      if (const SPsyModuleParam* p = FindParam(_roMod, "inMin")) { oDesc.m_oSampler.m_fInMin = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "inMax")) { oDesc.m_oSampler.m_fInMax = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "outMin")) { oDesc.m_oSampler.m_fOutMin = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "outMax")) { oDesc.m_oSampler.m_fOutMax = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "clamp"))
      {
        oDesc.m_oSampler.m_bClamp = (p->m_v4Value.m_fX != 0.0f);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeRemapChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::SimplexNoise1D:
    {
      SSimplexNoise1DChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      oDesc.m_oSampler.m_oInput = ParseInterpolationInput(roReg, _roMod);
      if (const SPsyModuleParam* p = FindParam(_roMod, "frequency")) { oDesc.m_oSampler.m_fFrequency = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "amplitude")) { oDesc.m_oSampler.m_fAmplitude = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "phase")) { oDesc.m_oSampler.m_fPhase = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "bias")) { oDesc.m_oSampler.m_fBias = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "seed"))
      {
        oDesc.m_oSampler.m_uSeed = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeSimplexNoise1DChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::SimplexNoise3D:
    {
      SSimplexNoise3DChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      if (const SPsyModuleParam* p = FindParam(_roMod, "frequency")) { oDesc.m_oSampler.m_fFrequency = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "amplitude")) { oDesc.m_oSampler.m_fAmplitude = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "bias")) { oDesc.m_oSampler.m_fBias = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "offset")) { oDesc.m_oSampler.m_v3Offset = ToVec3(*p); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "scrollVelocity"))
      {
        oDesc.m_oSampler.m_v3ScrollVelocity = ToVec3(*p);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "seed"))
      {
        oDesc.m_oSampler.m_uSeed = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeSimplexNoise3DChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::CurlNoise3D:
    {
      SUpdateCurlNoise3DModuleDesc oDesc{};
      const STargetChannelBinding oDefaultAcc = STargetChannelBinding::MakeVec3(
          ToChannelId(EBuiltInChannel::AccX),
          ToChannelId(EBuiltInChannel::AccY),
          ToChannelId(EBuiltInChannel::AccZ),
          EChannelWriteOp::Add);
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, oDefaultAcc, EChannelWriteOp::Add);
      if (const SPsyModuleParam* p = FindParam(_roMod, "frequency")) { oDesc.m_oSampler.m_fFrequency = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "strength")) { oDesc.m_oSampler.m_fStrength = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "epsilon")) { oDesc.m_oSampler.m_fEpsilon = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "offset")) { oDesc.m_oSampler.m_v3Offset = ToVec3(*p); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "scrollVelocity"))
      {
        oDesc.m_oSampler.m_v3ScrollVelocity = ToVec3(*p);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "seed"))
      {
        oDesc.m_oSampler.m_uSeed = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      oDesc.m_oSampler.m_eForceSpace = ParseSpaceParam(_roMod, ESimulationSpace::World);
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeUpdateCurlNoise3DBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::Oscillator:
    {
      SOscillatorChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      oDesc.m_oSampler.m_oInput = ParseInterpolationInput(roReg, _roMod);
      if (const SPsyModuleParam* p = FindParam(_roMod, "frequency")) { oDesc.m_oSampler.m_fFrequency = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "amplitude")) { oDesc.m_oSampler.m_fAmplitude = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "phase")) { oDesc.m_oSampler.m_fPhase = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "bias")) { oDesc.m_oSampler.m_fBias = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "waveform"))
      {
        if (p->m_bIsString)
        {
          if (p->m_sStringValue == "Triangle") { oDesc.m_oSampler.m_eWaveform = EOscillatorWaveform::Triangle; }
          else if (p->m_sStringValue == "Sawtooth") { oDesc.m_oSampler.m_eWaveform = EOscillatorWaveform::Sawtooth; }
          else { oDesc.m_oSampler.m_eWaveform = EOscillatorWaveform::Sin; }
        }
        else
        {
          const uint32_t uVal = static_cast<uint32_t>(p->m_v4Value.m_fX);
          if (uVal <= static_cast<uint32_t>(EOscillatorWaveform::Sawtooth))
          {
            oDesc.m_oSampler.m_eWaveform = static_cast<EOscillatorWaveform>(uVal);
          }
        }
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeOscillatorChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::AngularVelocity:
    {
      SAngularVelocityModuleDesc oDesc{};
      bool bUniform = false;
      if (const SPsyModuleParam* p = FindParam(_roMod, "uniform")) { bUniform = (p->m_v4Value.m_fX != 0.0f); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "additive")) { oDesc.m_bAdditive = (p->m_v4Value.m_fX != 0.0f); }
      const SPsyModuleParam* pMin = FindParam(_roMod, "min");
      const SPsyModuleParam* pMax = FindParam(_roMod, "max");
      if ((pMin != nullptr) && (pMax != nullptr))
      {
        oDesc.m_oAngularVelocity = SSamplerVec3Desc::MakeUniformRandom(ToVec3(*pMin), ToVec3(*pMax), bUniform);
      }
      else if (const SPsyModuleParam* pVal = FindParam(_roMod, "value"))
      {
        oDesc.m_oAngularVelocity = SSamplerVec3Desc::MakeConstant(ToVec3(*pVal));
      }
      else if (const SPsyModuleParam* pAng = FindParam(_roMod, "angularVelocity"))
      {
        oDesc.m_oAngularVelocity = SSamplerVec3Desc::MakeConstant(ToVec3(*pAng));
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeAngularVelocityBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::AngularDrag:
    {
      SUpdateAngularDragModuleDesc oDesc{};
      if (const SPsyModuleParam* p = FindParam(_roMod, "drag")) { oDesc.m_fDrag = p->m_v4Value.m_fX; }
      else if (const SPsyModuleParam* pVal = FindParam(_roMod, "value")) { oDesc.m_fDrag = pVal->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "minAngularSpeed"))
      {
        oDesc.m_fMinAngularSpeed = p->m_v4Value.m_fX;
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeUpdateAngularDragBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::PointForce:
    {
      SUpdatePointForceModuleDesc oDesc{};
      if (const SPsyModuleParam* p = FindParam(_roMod, "position")) { oDesc.m_v3Position = ToVec3(*p); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "strength")) { oDesc.m_fStrength = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "radius")) { oDesc.m_fRadius = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "falloffExponent"))
      {
        oDesc.m_fFalloffExponent = p->m_v4Value.m_fX;
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "epsilon")) { oDesc.m_fEpsilon = p->m_v4Value.m_fX; }
      oDesc.m_eForceSpace = ParseSpaceParam(_roMod, ESimulationSpace::World);
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeUpdatePointForceBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::Vortex:
    {
      SUpdateVortexModuleDesc oDesc{};
      if (const SPsyModuleParam* p = FindParam(_roMod, "center")) { oDesc.m_v3Center = ToVec3(*p); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "axis")) { oDesc.m_v3Axis = ToVec3(*p); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "tangentialStrength"))
      {
        oDesc.m_fTangentialStrength = p->m_v4Value.m_fX;
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "radialPull")) { oDesc.m_fRadialPull = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "axialForce")) { oDesc.m_fAxialForce = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "radius")) { oDesc.m_fRadius = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "epsilon")) { oDesc.m_fEpsilon = p->m_v4Value.m_fX; }
      oDesc.m_eForceSpace = ParseSpaceParam(_roMod, ESimulationSpace::World);
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeUpdateVortexBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::RotationFacingVelocity:
    {
      SUpdateRotationFacingVelocityModuleDesc oDesc{};
      if (const SPsyModuleParam* p = FindParam(_roMod, "up")) { oDesc.m_v3ReferenceUp = ToVec3(*p); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "minSpeed")) { oDesc.m_fMinSpeed = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "alignRoll2D"))
      {
        oDesc.m_bAlignRoll2D = (p->m_v4Value.m_fX != 0.0f);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeUpdateRotationFacingVelocityBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::StretchByVelocity:
    {
      SUpdateStretchByVelocityModuleDesc oDesc{};
      if (const SPsyModuleParam* p = FindParam(_roMod, "baseSize")) { oDesc.m_v3BaseSize = ToVec3(*p); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "velocityScale"))
      {
        oDesc.m_fVelocityScale = p->m_v4Value.m_fX;
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "minStretch")) { oDesc.m_fMinStretch = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "maxStretch")) { oDesc.m_fMaxStretch = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "stretchAxis"))
      {
        oDesc.m_uStretchAxis = static_cast<uint8_t>(p->m_v4Value.m_fX);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeUpdateStretchByVelocityBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::Flipbook:
    {
      SFlipbookChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SubUvFrame));
      oDesc.m_oSampler.m_oInput = ParseInterpolationInput(roReg, _roMod);
      if (const SPsyModuleParam* p = FindParam(_roMod, "columns"))
      {
        oDesc.m_oSampler.m_uColumns = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "rows"))
      {
        oDesc.m_oSampler.m_uRows = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "frameCount"))
      {
        oDesc.m_oSampler.m_uFrameCount = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "startFrame"))
      {
        oDesc.m_oSampler.m_uStartFrame = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "cycles")) { oDesc.m_oSampler.m_fCycles = p->m_v4Value.m_fX; }
      if (const SPsyModuleParam* p = FindParam(_roMod, "loop")) { oDesc.m_oSampler.m_bLoop = (p->m_v4Value.m_fX != 0.0f); }
      if (const SPsyModuleParam* p = FindParam(_roMod, "frameBlending"))
      {
        oDesc.m_oSampler.m_bFrameBlending = (p->m_v4Value.m_fX != 0.0f);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "halfTexelInsetU"))
      {
        oDesc.m_oSampler.m_fHalfTexelInsetU = p->m_v4Value.m_fX;
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "halfTexelInsetV"))
      {
        oDesc.m_oSampler.m_fHalfTexelInsetV = p->m_v4Value.m_fX;
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeFlipbookChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::RandomSubUv:
    {
      SRandomSubUvChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SubUvFrame));
      if (const SPsyModuleParam* p = FindParam(_roMod, "columns"))
      {
        oDesc.m_oSampler.m_uColumns = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "rows"))
      {
        oDesc.m_oSampler.m_uRows = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "frameCount"))
      {
        oDesc.m_oSampler.m_uFrameCount = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "startFrame"))
      {
        oDesc.m_oSampler.m_uStartFrame = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "salt"))
      {
        oDesc.m_oSampler.m_uSalt = static_cast<uint32_t>(p->m_v4Value.m_fX);
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeRandomSubUvChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::BlackboardParam:
    {
      SBlackboardParamChannelModuleDesc oDesc{};
      oDesc.m_oTarget = ResolveTargetChannel(roReg, _roMod, STargetChannelBinding::MakeScalar(EBuiltInChannel::SizeX));
      if (const SPsyModuleParam* p = FindParam(_roMod, "paramName"))
      {
        if (p->m_bIsString)
        {
          oDesc.m_oSampler.m_uParamId = HashParamName(p->m_sStringValue);
        }
      }
      else if (const SPsyModuleParam* pId = FindParam(_roMod, "paramId"))
      {
        oDesc.m_oSampler.m_uParamId = static_cast<ParamId>(pId->m_v4Value.m_fX);
      }
      if (const SPsyModuleParam* p = FindParam(_roMod, "fallback"))
      {
        oDesc.m_oSampler.m_v4Fallback = p->m_v4Value;
      }
      const auto* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
      if (pCompiled == nullptr) { return false; }
      AppendModuleBinding(_roSet, _roMod.m_eStage, MakeBlackboardParamChannelBinding(pCompiled));
      return true;
    }

    case ESamplerModuleKind::Unknown:
    default:
      return true;
  }
}

} // namespace detail

} // namespace psy
