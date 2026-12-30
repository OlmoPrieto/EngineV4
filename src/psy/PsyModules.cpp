#include "psy/PsyModules.h"

#include "psy/PsyEmitter.h"

#include <cmath>

namespace psy
{

namespace
{

[[nodiscard]] inline bool IsFiniteFloat(float _fVal) noexcept
{
  return std::isfinite(_fVal);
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

} // namespace

void EvaluateSamplerFloatChunk(
    const SSamplerFloatDesc& _roDesc,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const uint32_t uCount = _roChunk.m_uCount;

  if (_roDesc.m_eMode == ESamplerMode::Constant)
  {
    const float fVal = _roDesc.m_fMin;
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      _pfOutValues[uIdx] = fVal;
    }
    return;
  }

  if (_roDesc.m_eMode == ESamplerMode::Custom)
  {
    if (_roDesc.m_pfncCustomEval != nullptr)
    {
      _roDesc.m_pfncCustomEval(_roDesc.m_pCustomPayload, _roCtx, _roChunk, _pfOutValues);
    }
    else
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutValues[uIdx] = 0.0f;
      }
    }
    return;
  }

  // ESamplerMode::UniformRandom
  CPcg32& roRng = _roCtx.m_roStorage.GetRng();
  const uint32_t* pFlags = _roCtx.m_roStorage.GetStore().GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    if (!IsParticleVisibleAt(pFlags, uOffset + uIdx))
    {
      _pfOutValues[uIdx] = _roDesc.m_fMin;
      continue;
    }
    _pfOutValues[uIdx] = roRng.NextFloatRange(_roDesc.m_fMin, _roDesc.m_fMax);
  }
}

void EvaluateSamplerVec3Chunk(
    const SSamplerVec3Desc& _roDesc,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept
{
  if ((_roChunk.m_uCount == 0u) ||
      ((_pfOutX == nullptr) && (_pfOutY == nullptr) && (_pfOutZ == nullptr)))
  {
    return;
  }

  const uint32_t uCount = _roChunk.m_uCount;

  if (_roDesc.m_eMode == ESamplerMode::Constant)
  {
    if (_pfOutX != nullptr)
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutX[uIdx] = _roDesc.m_v3Min.m_fX;
      }
    }
    if (_pfOutY != nullptr)
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutY[uIdx] = _roDesc.m_v3Min.m_fY;
      }
    }
    if (_pfOutZ != nullptr)
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutZ[uIdx] = _roDesc.m_v3Min.m_fZ;
      }
    }
    return;
  }

  if (_roDesc.m_eMode == ESamplerMode::Custom)
  {
    if (_roDesc.m_pfncCustomEval != nullptr)
    {
      _roDesc.m_pfncCustomEval(_roDesc.m_pCustomPayload, _roCtx, _roChunk, _pfOutX, _pfOutY, _pfOutZ);
    }
    else
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        if (_pfOutX != nullptr)
        {
          _pfOutX[uIdx] = 0.0f;
        }
        if (_pfOutY != nullptr)
        {
          _pfOutY[uIdx] = 0.0f;
        }
        if (_pfOutZ != nullptr)
        {
          _pfOutZ[uIdx] = 0.0f;
        }
      }
    }
    return;
  }

  // ESamplerMode::UniformRandom
  CPcg32& roRng = _roCtx.m_roStorage.GetRng();
  const uint32_t* pFlags = _roCtx.m_roStorage.GetStore().GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;

  if (_roDesc.m_bUniformComponents)
  {
    const float fDx = _roDesc.m_v3Max.m_fX - _roDesc.m_v3Min.m_fX;
    const float fDy = _roDesc.m_v3Max.m_fY - _roDesc.m_v3Min.m_fY;
    const float fDz = _roDesc.m_v3Max.m_fZ - _roDesc.m_v3Min.m_fZ;

    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if (!IsParticleVisibleAt(pFlags, uOffset + uIdx))
      {
        if (_pfOutX != nullptr)
        {
          _pfOutX[uIdx] = _roDesc.m_v3Min.m_fX;
        }
        if (_pfOutY != nullptr)
        {
          _pfOutY[uIdx] = _roDesc.m_v3Min.m_fY;
        }
        if (_pfOutZ != nullptr)
        {
          _pfOutZ[uIdx] = _roDesc.m_v3Min.m_fZ;
        }
        continue;
      }

      const float fT = roRng.NextFloat01();
      if (_pfOutX != nullptr)
      {
        _pfOutX[uIdx] = _roDesc.m_v3Min.m_fX + (fDx * fT);
      }
      if (_pfOutY != nullptr)
      {
        _pfOutY[uIdx] = _roDesc.m_v3Min.m_fY + (fDy * fT);
      }
      if (_pfOutZ != nullptr)
      {
        _pfOutZ[uIdx] = _roDesc.m_v3Min.m_fZ + (fDz * fT);
      }
    }
  }
  else
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if (!IsParticleVisibleAt(pFlags, uOffset + uIdx))
      {
        if (_pfOutX != nullptr)
        {
          _pfOutX[uIdx] = _roDesc.m_v3Min.m_fX;
        }
        if (_pfOutY != nullptr)
        {
          _pfOutY[uIdx] = _roDesc.m_v3Min.m_fY;
        }
        if (_pfOutZ != nullptr)
        {
          _pfOutZ[uIdx] = _roDesc.m_v3Min.m_fZ;
        }
        continue;
      }

      const float fX = roRng.NextFloatRange(_roDesc.m_v3Min.m_fX, _roDesc.m_v3Max.m_fX);
      const float fY = roRng.NextFloatRange(_roDesc.m_v3Min.m_fY, _roDesc.m_v3Max.m_fY);
      const float fZ = roRng.NextFloatRange(_roDesc.m_v3Min.m_fZ, _roDesc.m_v3Max.m_fZ);
      if (_pfOutX != nullptr)
      {
        _pfOutX[uIdx] = fX;
      }
      if (_pfOutY != nullptr)
      {
        _pfOutY[uIdx] = fY;
      }
      if (_pfOutZ != nullptr)
      {
        _pfOutZ[uIdx] = fZ;
      }
    }
  }
}

void EvaluateSamplerVec4Chunk(
    const SSamplerVec4Desc& _roDesc,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ,
    float* _pfOutW) noexcept
{
  if ((_roChunk.m_uCount == 0u) ||
      ((_pfOutX == nullptr) && (_pfOutY == nullptr) && (_pfOutZ == nullptr) && (_pfOutW == nullptr)))
  {
    return;
  }

  const uint32_t uCount = _roChunk.m_uCount;

  if (_roDesc.m_eMode == ESamplerMode::Constant)
  {
    if (_pfOutX != nullptr)
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutX[uIdx] = _roDesc.m_v4Min.m_fX;
      }
    }
    if (_pfOutY != nullptr)
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutY[uIdx] = _roDesc.m_v4Min.m_fY;
      }
    }
    if (_pfOutZ != nullptr)
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutZ[uIdx] = _roDesc.m_v4Min.m_fZ;
      }
    }
    if (_pfOutW != nullptr)
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        _pfOutW[uIdx] = _roDesc.m_v4Min.m_fW;
      }
    }
    return;
  }

  if (_roDesc.m_eMode == ESamplerMode::Custom)
  {
    if (_roDesc.m_pfncCustomEval != nullptr)
    {
      _roDesc.m_pfncCustomEval(_roDesc.m_pCustomPayload, _roCtx, _roChunk, _pfOutX, _pfOutY, _pfOutZ, _pfOutW);
    }
    else
    {
      for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
      {
        if (_pfOutX != nullptr)
        {
          _pfOutX[uIdx] = 0.0f;
        }
        if (_pfOutY != nullptr)
        {
          _pfOutY[uIdx] = 0.0f;
        }
        if (_pfOutZ != nullptr)
        {
          _pfOutZ[uIdx] = 0.0f;
        }
        if (_pfOutW != nullptr)
        {
          _pfOutW[uIdx] = 0.0f;
        }
      }
    }
    return;
  }

  // ESamplerMode::UniformRandom
  CPcg32& roRng = _roCtx.m_roStorage.GetRng();
  const uint32_t* pFlags = _roCtx.m_roStorage.GetStore().GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;

  if (_roDesc.m_bUniformComponents)
  {
    const float fDx = _roDesc.m_v4Max.m_fX - _roDesc.m_v4Min.m_fX;
    const float fDy = _roDesc.m_v4Max.m_fY - _roDesc.m_v4Min.m_fY;
    const float fDz = _roDesc.m_v4Max.m_fZ - _roDesc.m_v4Min.m_fZ;
    const float fDw = _roDesc.m_v4Max.m_fW - _roDesc.m_v4Min.m_fW;

    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if (!IsParticleVisibleAt(pFlags, uOffset + uIdx))
      {
        if (_pfOutX != nullptr)
        {
          _pfOutX[uIdx] = _roDesc.m_v4Min.m_fX;
        }
        if (_pfOutY != nullptr)
        {
          _pfOutY[uIdx] = _roDesc.m_v4Min.m_fY;
        }
        if (_pfOutZ != nullptr)
        {
          _pfOutZ[uIdx] = _roDesc.m_v4Min.m_fZ;
        }
        if (_pfOutW != nullptr)
        {
          _pfOutW[uIdx] = _roDesc.m_v4Min.m_fW;
        }
        continue;
      }

      const float fT = roRng.NextFloat01();
      if (_pfOutX != nullptr)
      {
        _pfOutX[uIdx] = _roDesc.m_v4Min.m_fX + (fDx * fT);
      }
      if (_pfOutY != nullptr)
      {
        _pfOutY[uIdx] = _roDesc.m_v4Min.m_fY + (fDy * fT);
      }
      if (_pfOutZ != nullptr)
      {
        _pfOutZ[uIdx] = _roDesc.m_v4Min.m_fZ + (fDz * fT);
      }
      if (_pfOutW != nullptr)
      {
        _pfOutW[uIdx] = _roDesc.m_v4Min.m_fW + (fDw * fT);
      }
    }
  }
  else
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if (!IsParticleVisibleAt(pFlags, uOffset + uIdx))
      {
        if (_pfOutX != nullptr)
        {
          _pfOutX[uIdx] = _roDesc.m_v4Min.m_fX;
        }
        if (_pfOutY != nullptr)
        {
          _pfOutY[uIdx] = _roDesc.m_v4Min.m_fY;
        }
        if (_pfOutZ != nullptr)
        {
          _pfOutZ[uIdx] = _roDesc.m_v4Min.m_fZ;
        }
        if (_pfOutW != nullptr)
        {
          _pfOutW[uIdx] = _roDesc.m_v4Min.m_fW;
        }
        continue;
      }

      const float fX = roRng.NextFloatRange(_roDesc.m_v4Min.m_fX, _roDesc.m_v4Max.m_fX);
      const float fY = roRng.NextFloatRange(_roDesc.m_v4Min.m_fY, _roDesc.m_v4Max.m_fY);
      const float fZ = roRng.NextFloatRange(_roDesc.m_v4Min.m_fZ, _roDesc.m_v4Max.m_fZ);
      const float fW = roRng.NextFloatRange(_roDesc.m_v4Min.m_fW, _roDesc.m_v4Max.m_fW);
      if (_pfOutX != nullptr)
      {
        _pfOutX[uIdx] = fX;
      }
      if (_pfOutY != nullptr)
      {
        _pfOutY[uIdx] = fY;
      }
      if (_pfOutZ != nullptr)
      {
        _pfOutZ[uIdx] = fZ;
      }
      if (_pfOutW != nullptr)
      {
        _pfOutW[uIdx] = fW;
      }
    }
  }
}

uint32_t ExecuteModulePipeline(
    const SParticleModuleBinding* _pModules,
    uint32_t _uModuleCount,
    SParticleSimContext& _roCtx) noexcept
{
  if ((_pModules == nullptr) || (_uModuleCount == 0u) || _roCtx.m_oTargetSpans.IsEmpty())
  {
    return 0u;
  }

  uint32_t uChunkSize = _roCtx.m_uChunkSize;
  if ((uChunkSize == 0u) || (uChunkSize > STransientScratchPad128::kChunkCapacity))
  {
    uChunkSize = STransientScratchPad128::kChunkCapacity;
  }

  uint32_t uChunksExecuted = 0u;

  for (uint32_t uModIdx = 0u; uModIdx < _uModuleCount; ++uModIdx)
  {
    const SParticleModuleBinding& roMod = _pModules[uModIdx];
    if (roMod.m_pfncExecute == nullptr)
    {
      continue;
    }

    SSpanChunkCursor oCursor(_roCtx.m_oTargetSpans, uChunkSize);
    SSpanChunk oChunk{};
    uint32_t uModChunks = 0u;
    while (oCursor.Next(oChunk))
    {
      _roCtx.m_roScratchPad.ResetLanes();
      roMod.m_pfncExecute(roMod.m_pPayload, _roCtx, oChunk);
      ++uModChunks;
    }

    if (uChunksExecuted == 0u)
    {
      uChunksExecuted = uModChunks;
    }
  }

  return uChunksExecuted;
}

void ExecuteInitLifetime(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfLifetime = roStore.GetFloat(EBuiltInChannel::Lifetime);
  if (pfLifetime == nullptr)
  {
    return;
  }

  const auto& roDesc = *static_cast<const SInitLifetimeModuleDesc*>(_pPayload);
  const uint32_t uLane = _roCtx.m_roScratchPad.AcquireLane();
  if (uLane == STransientScratchPad128::kInvalidLane)
  {
    return;
  }

  float* pfTmp = _roCtx.m_roScratchPad.GetFloatLane(uLane);
  EvaluateSamplerFloatChunk(roDesc.m_oLifetime, _roCtx, _roChunk, pfTmp);

  const float fMinLife = (IsFiniteFloat(roDesc.m_fMinLifetime) && (roDesc.m_fMinLifetime > kMinSafeParticleLifetime))
                             ? roDesc.m_fMinLifetime
                             : kMinSafeParticleLifetime;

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

    const float fSample = pfTmp[uIdx];
    pfLifetime[uSlot] = (IsFiniteFloat(fSample) && (fSample >= fMinLife)) ? fSample : fMinLife;
  }
}

void ExecuteInitColor(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfR = roStore.GetFloat(EBuiltInChannel::ColorR);
  float* pfG = roStore.GetFloat(EBuiltInChannel::ColorG);
  float* pfB = roStore.GetFloat(EBuiltInChannel::ColorB);
  float* pfA = roStore.GetFloat(EBuiltInChannel::ColorA);
  if ((pfR == nullptr) && (pfG == nullptr) && (pfB == nullptr) && (pfA == nullptr))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SInitColorModuleDesc*>(_pPayload);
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

  float* pfTmpR = _roCtx.m_roScratchPad.GetFloatLane(uLaneR);
  float* pfTmpG = _roCtx.m_roScratchPad.GetFloatLane(uLaneG);
  float* pfTmpB = _roCtx.m_roScratchPad.GetFloatLane(uLaneB);
  float* pfTmpA = _roCtx.m_roScratchPad.GetFloatLane(uLaneA);

  EvaluateSamplerVec4Chunk(roDesc.m_oColor, _roCtx, _roChunk, pfTmpR, pfTmpG, pfTmpB, pfTmpA);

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

    if (pfR != nullptr)
    {
      pfR[uSlot] = IsFiniteFloat(pfTmpR[uIdx]) ? pfTmpR[uIdx] : 1.0f;
    }
    if (pfG != nullptr)
    {
      pfG[uSlot] = IsFiniteFloat(pfTmpG[uIdx]) ? pfTmpG[uIdx] : 1.0f;
    }
    if (pfB != nullptr)
    {
      pfB[uSlot] = IsFiniteFloat(pfTmpB[uIdx]) ? pfTmpB[uIdx] : 1.0f;
    }
    if (pfA != nullptr)
    {
      pfA[uSlot] = IsFiniteFloat(pfTmpA[uIdx]) ? pfTmpA[uIdx] : 1.0f;
    }
  }
}

void ExecuteInitSize(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  float* pfSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);
  float* pfSizeZ = roStore.GetFloat(EBuiltInChannel::SizeZ);
  if ((pfSizeX == nullptr) && (pfSizeY == nullptr) && (pfSizeZ == nullptr))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SInitSizeModuleDesc*>(_pPayload);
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

  EvaluateSamplerVec3Chunk(roDesc.m_oSize, _roCtx, _roChunk, pfTmpX, pfTmpY, pfTmpZ);

  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t uOffset = _roChunk.m_uOffset;
  const uint32_t uCount = _roChunk.m_uCount;

  if (roDesc.m_bMultiplyExisting)
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      const uint32_t uSlot = uOffset + uIdx;
      if (!IsParticleVisibleAt(pFlags, uSlot))
      {
        continue;
      }

      if (pfSizeX != nullptr)
      {
        pfSizeX[uSlot] *= IsFiniteFloat(pfTmpX[uIdx]) ? pfTmpX[uIdx] : 1.0f;
      }
      if (pfSizeY != nullptr)
      {
        pfSizeY[uSlot] *= IsFiniteFloat(pfTmpY[uIdx]) ? pfTmpY[uIdx] : 1.0f;
      }
      if (pfSizeZ != nullptr)
      {
        pfSizeZ[uSlot] *= IsFiniteFloat(pfTmpZ[uIdx]) ? pfTmpZ[uIdx] : 1.0f;
      }
    }
  }
  else
  {
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      const uint32_t uSlot = uOffset + uIdx;
      if (!IsParticleVisibleAt(pFlags, uSlot))
      {
        continue;
      }

      if (pfSizeX != nullptr)
      {
        pfSizeX[uSlot] = IsFiniteFloat(pfTmpX[uIdx]) ? pfTmpX[uIdx] : 1.0f;
      }
      if (pfSizeY != nullptr)
      {
        pfSizeY[uSlot] = IsFiniteFloat(pfTmpY[uIdx]) ? pfTmpY[uIdx] : 1.0f;
      }
      if (pfSizeZ != nullptr)
      {
        pfSizeZ[uSlot] = IsFiniteFloat(pfTmpZ[uIdx]) ? pfTmpZ[uIdx] : 1.0f;
      }
    }
  }
}

void ExecuteInitVelocity(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  if ((pfVelX == nullptr) && (pfVelY == nullptr) && (pfVelZ == nullptr))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SInitVelocityModuleDesc*>(_pPayload);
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

  EvaluateSamplerVec3Chunk(roDesc.m_oVelocity, _roCtx, _roChunk, pfTmpX, pfTmpY, pfTmpZ);

  const bool bRotateLocalToWorld =
      (roDesc.m_eVelocitySpace == ESimulationSpace::Local) &&
      (_roCtx.m_eEffectiveSimSpace == ESimulationSpace::World);
  const bool bRotateWorldToLocal =
      (roDesc.m_eVelocitySpace == ESimulationSpace::World) &&
      (_roCtx.m_eEffectiveSimSpace == ESimulationSpace::Local);

  core::math::Mat4 m4NoScale = core::math::Mat4::Identity();
  if (bRotateLocalToWorld || bRotateWorldToLocal)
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
      continue;
    }

    core::math::Vec3 v3Vel(
        IsFiniteFloat(pfTmpX[uIdx]) ? pfTmpX[uIdx] : 0.0f,
        IsFiniteFloat(pfTmpY[uIdx]) ? pfTmpY[uIdx] : 0.0f,
        IsFiniteFloat(pfTmpZ[uIdx]) ? pfTmpZ[uIdx] : 0.0f);

    if (bRotateLocalToWorld)
    {
      v3Vel = RotateByOrthonormal(m4NoScale, v3Vel);
    }
    else if (bRotateWorldToLocal)
    {
      v3Vel = RotateByOrthonormalInverse(m4NoScale, v3Vel);
    }

    if (roDesc.m_bAdditive)
    {
      if (pfVelX != nullptr)
      {
        pfVelX[uSlot] += v3Vel.m_fX;
      }
      if (pfVelY != nullptr)
      {
        pfVelY[uSlot] += v3Vel.m_fY;
      }
      if (pfVelZ != nullptr)
      {
        pfVelZ[uSlot] += v3Vel.m_fZ;
      }
    }
    else
    {
      if (pfVelX != nullptr)
      {
        pfVelX[uSlot] = v3Vel.m_fX;
      }
      if (pfVelY != nullptr)
      {
        pfVelY[uSlot] = v3Vel.m_fY;
      }
      if (pfVelZ != nullptr)
      {
        pfVelZ[uSlot] = v3Vel.m_fZ;
      }
    }
  }
}

void ExecuteUpdateGravity(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfAccX = roStore.GetFloat(EBuiltInChannel::AccX);
  float* pfAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  float* pfAccZ = roStore.GetFloat(EBuiltInChannel::AccZ);
  if ((pfAccX == nullptr) && (pfAccY == nullptr) && (pfAccZ == nullptr))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdateGravityModuleDesc*>(_pPayload);
  core::math::Vec3 v3Gravity(
      IsFiniteFloat(roDesc.m_v3Gravity.m_fX) ? roDesc.m_v3Gravity.m_fX : 0.0f,
      IsFiniteFloat(roDesc.m_v3Gravity.m_fY) ? roDesc.m_v3Gravity.m_fY : 0.0f,
      IsFiniteFloat(roDesc.m_v3Gravity.m_fZ) ? roDesc.m_v3Gravity.m_fZ : 0.0f);

  if (roDesc.m_eForceSpace != _roCtx.m_eEffectiveSimSpace)
  {
    const core::math::Mat4 m4NoScale = RemoveTransformScale(_roCtx.m_rm4CurrWorldTransform);
    if (roDesc.m_eForceSpace == ESimulationSpace::Local)
    {
      v3Gravity = RotateByOrthonormal(m4NoScale, v3Gravity);
    }
    else
    {
      v3Gravity = RotateByOrthonormalInverse(m4NoScale, v3Gravity);
    }
  }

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

    if (pfAccX != nullptr)
    {
      pfAccX[uSlot] += v3Gravity.m_fX;
    }
    if (pfAccY != nullptr)
    {
      pfAccY[uSlot] += v3Gravity.m_fY;
    }
    if (pfAccZ != nullptr)
    {
      pfAccZ[uSlot] += v3Gravity.m_fZ;
    }
  }
}

void ExecuteUpdateDrag(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SUpdateDragModuleDesc*>(_pPayload);
  if (!IsFiniteFloat(roDesc.m_fDrag) || !(roDesc.m_fDrag > 0.0f))
  {
    return;
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfAccX = roStore.GetFloat(EBuiltInChannel::AccX);
  float* pfAccY = roStore.GetFloat(EBuiltInChannel::AccY);
  float* pfAccZ = roStore.GetFloat(EBuiltInChannel::AccZ);
  const float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);

  if (((pfAccX == nullptr) && (pfAccY == nullptr) && (pfAccZ == nullptr)) ||
      ((pfVelX == nullptr) && (pfVelY == nullptr) && (pfVelZ == nullptr)))
  {
    return;
  }

  const float fSafeDt =
      (IsFiniteFloat(_roCtx.m_fStepDt) && (_roCtx.m_fStepDt > kMinSafeParticleLifetime))
          ? _roCtx.m_fStepDt
          : kMinSafeParticleLifetime;
  const float fMaxDrag = 1.0f / fSafeDt;
  const float fEffectiveDrag = (roDesc.m_fDrag < fMaxDrag) ? roDesc.m_fDrag : fMaxDrag;

  const float fMinSpeed =
      (IsFiniteFloat(roDesc.m_fMinSpeed) && (roDesc.m_fMinSpeed > 0.0f)) ? roDesc.m_fMinSpeed : 0.0f;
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

    if (fMinSpeedSq > 0.0f)
    {
      const float fSpeedSq = (fVx * fVx) + (fVy * fVy) + (fVz * fVz);
      if (fSpeedSq <= fMinSpeedSq)
      {
        continue;
      }
    }

    if ((pfAccX != nullptr) && (pfVelX != nullptr))
    {
      pfAccX[uSlot] -= fVx * fEffectiveDrag;
    }
    if ((pfAccY != nullptr) && (pfVelY != nullptr))
    {
      pfAccY[uSlot] -= fVy * fEffectiveDrag;
    }
    if ((pfAccZ != nullptr) && (pfVelZ != nullptr))
    {
      pfAccZ[uSlot] -= fVz * fEffectiveDrag;
    }
  }
}

} // namespace psy
