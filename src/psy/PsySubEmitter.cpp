#include "psy/PsySubEmitter.h"

#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Vec4.h"
#include "psy/PsyModules.h"

#include <cmath>

namespace psy
{

namespace
{

[[nodiscard]] inline bool IsFiniteFloat(float _fVal) noexcept
{
  return std::isfinite(_fVal);
}

[[nodiscard]] inline core::math::Vec3 SanitizeVec3(const core::math::Vec3& _rv3) noexcept
{
  return core::math::Vec3(
      IsFiniteFloat(_rv3.m_fX) ? _rv3.m_fX : 0.0f,
      IsFiniteFloat(_rv3.m_fY) ? _rv3.m_fY : 0.0f,
      IsFiniteFloat(_rv3.m_fZ) ? _rv3.m_fZ : 0.0f);
}

[[nodiscard]] inline core::math::Vec3 SanitizeNormal(const core::math::Vec3& _rv3) noexcept
{
  const core::math::Vec3 v3Clean = SanitizeVec3(_rv3);
  const float fLenSq = v3Clean.LengthSquared();
  if (!IsFiniteFloat(fLenSq) || !(fLenSq > 1.0e-12f))
  {
    return core::math::Vec3::Up();
  }
  return v3Clean * (1.0f / std::sqrt(fLenSq));
}

[[nodiscard]] inline core::math::Vec4 SanitizeColor(const core::math::Vec4& _rv4) noexcept
{
  return core::math::Vec4(
      IsFiniteFloat(_rv4.m_fX) ? _rv4.m_fX : 1.0f,
      IsFiniteFloat(_rv4.m_fY) ? _rv4.m_fY : 1.0f,
      IsFiniteFloat(_rv4.m_fZ) ? _rv4.m_fZ : 1.0f,
      IsFiniteFloat(_rv4.m_fW) ? _rv4.m_fW : 1.0f);
}

// Iterative DFS helper computing max ancestor chain depth from _uStartNode without heap or recursion.
[[nodiscard]] bool ComputeNodeDepthDfs(
    uint32_t _uStartNode,
    uint32_t _uSetCount,
    const uint32_t (&_rauParentsMask)[kMaxParticleSetsPerSystem],
    uint8_t (&_rauState)[kMaxParticleSetsPerSystem],
    uint32_t (&_rauDepth)[kMaxParticleSetsPerSystem],
    SSubEmitterGraphValidation& _roOutResult) noexcept
{
  struct SDfsFrame
  {
    uint16_t m_uNode = 0u;
    uint16_t m_uNextParent = 0u;
    uint32_t m_uBestDepth = 0u;
  };

  SDfsFrame aoStack[kMaxParticleSetsPerSystem]{};
  uint32_t uStackSize = 0u;

  _rauState[_uStartNode] = 1u;
  aoStack[uStackSize++] = SDfsFrame{static_cast<uint16_t>(_uStartNode), 0u, 0u};

  while (uStackSize > 0u)
  {
    SDfsFrame& roTop = aoStack[uStackSize - 1u];
    const uint32_t uMask = _rauParentsMask[roTop.m_uNode];

    bool bDescended = false;
    while (roTop.m_uNextParent < _uSetCount)
    {
      const uint16_t uParent = roTop.m_uNextParent++;
      if ((uMask & (1u << uParent)) == 0u)
      {
        continue;
      }

      if (_rauState[uParent] == 1u)
      {
        _roOutResult.m_bValid = false;
        _roOutResult.m_bHasCycle = true;
        _roOutResult.m_uOffendingSetIndex = roTop.m_uNode;
        _roOutResult.m_uOffendingSourceIndex = uParent;
        return false;
      }

      if (_rauState[uParent] == 0u)
      {
        _rauState[uParent] = 1u;
        aoStack[uStackSize++] = SDfsFrame{uParent, 0u, 0u};
        bDescended = true;
        break;
      }

      // Already fully visited: fold parent's depth + 1 into current node.
      const uint32_t uCandidateDepth = _rauDepth[uParent] + 1u;
      if (uCandidateDepth > roTop.m_uBestDepth)
      {
        roTop.m_uBestDepth = uCandidateDepth;
      }
    }

    if (!bDescended)
    {
      const uint16_t uFinishedNode = roTop.m_uNode;
      const uint32_t uFinishedDepth = roTop.m_uBestDepth;
      _rauState[uFinishedNode] = 2u;
      _rauDepth[uFinishedNode] = uFinishedDepth;
      --uStackSize;

      if (uStackSize > 0u)
      {
        SDfsFrame& roCaller = aoStack[uStackSize - 1u];
        const uint32_t uCandidateDepth = uFinishedDepth + 1u;
        if (uCandidateDepth > roCaller.m_uBestDepth)
        {
          roCaller.m_uBestDepth = uCandidateDepth;
        }
      }
    }
  }

  return true;
}

} // namespace

SSubEmitterGraphValidation ValidateSubEmitterGraph(
    const CParticleSystemAsset& _roAsset,
    uint32_t _uMaxAllowedDepth) noexcept
{
  SSubEmitterGraphValidation oResult{};

  uint32_t uMaxAllowedDepth = _uMaxAllowedDepth;
  if (uMaxAllowedDepth == 0u)
  {
    uMaxAllowedDepth = 1u;
  }
  else if (uMaxAllowedDepth > kMaxSubEmitterDepth)
  {
    uMaxAllowedDepth = kMaxSubEmitterDepth;
  }

  const uint32_t uSetCount = _roAsset.GetSetCount();
  if (uSetCount == 0u)
  {
    return oResult;
  }

  if (uSetCount > kMaxParticleSetsPerSystem)
  {
    oResult.m_bValid = false;
    oResult.m_bInvalidSourceSet = true;
    return oResult;
  }

  uint32_t auParentsMask[kMaxParticleSetsPerSystem]{};

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }

    auto AddDependency = [&](uint16_t _uSourceIdx) noexcept -> bool
    {
      if ((_uSourceIdx == kInvalidSetIndex) || (_uSourceIdx >= uSetCount))
      {
        oResult.m_bValid = false;
        oResult.m_bInvalidSourceSet = true;
        oResult.m_uOffendingSetIndex = static_cast<uint16_t>(uSetIdx);
        oResult.m_uOffendingSourceIndex = _uSourceIdx;
        return false;
      }

      if (_uSourceIdx == uSetIdx)
      {
        oResult.m_bValid = false;
        oResult.m_bHasCycle = true;
        oResult.m_uOffendingSetIndex = static_cast<uint16_t>(uSetIdx);
        oResult.m_uOffendingSourceIndex = _uSourceIdx;
        return false;
      }

      auParentsMask[uSetIdx] |= (1u << _uSourceIdx);
      return true;
    };

    if (pSet->m_uEventSourceSetIndex != kInvalidSetIndex)
    {
      if (!AddDependency(pSet->m_uEventSourceSetIndex))
      {
        return oResult;
      }
    }

    for (const SPsyEventHandlerAuthoringDesc& roHandler : pSet->m_vctEventHandlers)
    {
      if (!AddDependency(roHandler.m_uSourceSetIndex))
      {
        return oResult;
      }
    }
  }

  uint8_t auState[kMaxParticleSetsPerSystem]{};
  uint32_t auDepth[kMaxParticleSetsPerSystem]{};

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    if (auState[uSetIdx] == 0u)
    {
      if (!ComputeNodeDepthDfs(uSetIdx, uSetCount, auParentsMask, auState, auDepth, oResult))
      {
        return oResult;
      }
    }

    if (auDepth[uSetIdx] > oResult.m_uMaxObservedDepth)
    {
      oResult.m_uMaxObservedDepth = auDepth[uSetIdx];
    }

    if (auDepth[uSetIdx] > uMaxAllowedDepth)
    {
      oResult.m_bValid = false;
      oResult.m_bDepthExceeded = true;
      oResult.m_uOffendingSetIndex = static_cast<uint16_t>(uSetIdx);
      return oResult;
    }
  }

  return oResult;
}

SPsyEventHandlerDesc CompileEventHandlerDesc(
    const SPsyEventHandlerAuthoringDesc& _roAuthoring) noexcept
{
  SPsyEventHandlerDesc oDesc{};
  oDesc.m_v3PositionOffset = SanitizeVec3(_roAuthoring.m_v3PositionOffset);
  oDesc.m_fInheritVelocityFactor =
      IsFiniteFloat(_roAuthoring.m_fInheritVelocityFactor) ? _roAuthoring.m_fInheritVelocityFactor : 0.0f;

  if (IsFiniteFloat(_roAuthoring.m_fSpawnProbability))
  {
    oDesc.m_fSpawnProbability = core::math::Clamp(_roAuthoring.m_fSpawnProbability, 0.0f, 1.0f);
  }
  else
  {
    oDesc.m_fSpawnProbability = 0.0f;
  }

  oDesc.m_fNormalSpeed =
      IsFiniteFloat(_roAuthoring.m_fNormalSpeed) ? _roAuthoring.m_fNormalSpeed : 0.0f;

  oDesc.m_uSpawnCountMin = _roAuthoring.m_uSpawnCountMin;
  oDesc.m_uSpawnCountMax =
      (_roAuthoring.m_uSpawnCountMax >= _roAuthoring.m_uSpawnCountMin)
          ? _roAuthoring.m_uSpawnCountMax
          : _roAuthoring.m_uSpawnCountMin;

  oDesc.m_uMaxEventsPerStep = _roAuthoring.m_uMaxEventsPerStep;
  oDesc.m_uMaxSpawnsPerStep = _roAuthoring.m_uMaxSpawnsPerStep;
  oDesc.m_uSourceSetIndex = _roAuthoring.m_uSourceSetIndex;
  oDesc.m_eEventType = _roAuthoring.m_eEventType;
  oDesc.m_uCustomEventId = _roAuthoring.m_uCustomEventId;

  oDesc.m_uFlags = 0u;
  oDesc.SetFlag(kEventHandlerFlagInheritPosition, _roAuthoring.m_bInheritPosition);
  oDesc.SetFlag(kEventHandlerFlagInheritColor, _roAuthoring.m_bInheritColor);
  oDesc.SetFlag(kEventHandlerFlagInheritRibbonId, _roAuthoring.m_bInheritRibbonId);
  oDesc.SetFlag(kEventHandlerFlagAlignVelocityToNormal, _roAuthoring.m_bAlignVelocityToNormal);
  oDesc.SetFlag(kEventHandlerFlagMatchAnyCustomId, _roAuthoring.m_bMatchAnyCustomId);
  return oDesc;
}

void ExecutePsyEventHandler(
    const void* _pEmitterPayload,
    SEmissionContext& _roCtx) noexcept
{
  if (_pEmitterPayload == nullptr)
  {
    return;
  }

  const auto& roDesc = *static_cast<const SPsyEventHandlerDesc*>(_pEmitterPayload);
  if ((roDesc.m_uMaxEventsPerStep == 0u) ||
      (roDesc.m_uMaxSpawnsPerStep == 0u) ||
      (roDesc.m_uSpawnCountMax == 0u) ||
      (roDesc.m_uSourceSetIndex == kInvalidSetIndex) ||
      (roDesc.m_uSourceSetIndex == _roCtx.m_uCurrentSetIndex))
  {
    return;
  }

  const CEventRingBuffer* pSrcBuffer = _roCtx.GetSourceEventBuffer(roDesc.m_uSourceSetIndex);
  if (pSrcBuffer == nullptr)
  {
    return;
  }

  const SReadEventSpans oSpans = pSrcBuffer->GetReadSpans();
  if (oSpans.TotalCount() == 0u)
  {
    return;
  }

  const ESimulationSpace eSrcSpace =
      (_roCtx.m_pAsset != nullptr)
          ? _roCtx.m_pAsset->ResolveSetSimulationSpace(roDesc.m_uSourceSetIndex)
          : _roCtx.m_eEffectiveSimSpace;
  const ESimulationSpace eDstSpace = _roCtx.m_eEffectiveSimSpace;

  const bool bLocalToWorld =
      (eSrcSpace == ESimulationSpace::Local) && (eDstSpace == ESimulationSpace::World);
  const bool bWorldToLocal =
      (eSrcSpace == ESimulationSpace::World) && (eDstSpace == ESimulationSpace::Local);

  core::math::Mat4 m4InvWorld = core::math::Mat4::Identity();
  bool bHasInvWorld = false;
  if (bWorldToLocal)
  {
    bHasInvWorld = _roCtx.m_rm4CurrWorldTransform.TryInverse(m4InvWorld);
  }

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  float* pfPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  float* pfPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  float* pfPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  float* pfVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  float* pfVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  float* pfVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  float* pfColR = roStore.GetFloat(EBuiltInChannel::ColorR);
  float* pfColG = roStore.GetFloat(EBuiltInChannel::ColorG);
  float* pfColB = roStore.GetFloat(EBuiltInChannel::ColorB);
  float* pfColA = roStore.GetFloat(EBuiltInChannel::ColorA);
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);

  CPcg32& roRng = _roCtx.m_roStorage.GetRng();

  const bool bInheritPos = roDesc.InheritsPosition();
  const bool bInheritVel = (roDesc.m_fInheritVelocityFactor != 0.0f);
  const bool bInheritColor = roDesc.InheritsColor();
  const bool bInheritRibbon = roDesc.InheritsRibbonId();
  const bool bAlignNormal = roDesc.AlignsVelocityToNormal();
  const bool bApplyNormalSpeed = (roDesc.m_fNormalSpeed != 0.0f);
  const core::math::Vec3 v3PosOffset = SanitizeVec3(roDesc.m_v3PositionOffset);

  uint32_t uEventsProcessed = 0u;
  uint32_t uTotalSpawned = 0u;

  for (uint32_t uSpanIdx = 0u; uSpanIdx < oSpans.m_uSpanCount; ++uSpanIdx)
  {
    const SReadEventSpan& roSpan = oSpans.m_aoSpans[uSpanIdx];
    for (uint32_t uEvIdx = 0u; uEvIdx < roSpan.m_uCount; ++uEvIdx)
    {
      if ((uEventsProcessed >= roDesc.m_uMaxEventsPerStep) ||
          (uTotalSpawned >= roDesc.m_uMaxSpawnsPerStep))
      {
        return;
      }

      const SParticleEvent& roEv = roSpan.m_pEvents[uEvIdx];
      if (roEv.m_eType != roDesc.m_eEventType)
      {
        continue;
      }
      if ((roDesc.m_eEventType == EParticleEventType::Custom) &&
          !roDesc.MatchesAnyCustomId() &&
          (roEv.m_uCustomEventId != roDesc.m_uCustomEventId))
      {
        continue;
      }

      ++uEventsProcessed;
      ++_roCtx.m_uEventsConsumed;

      if (roDesc.m_fSpawnProbability < 1.0f)
      {
        if (!(roDesc.m_fSpawnProbability > 0.0f) || (roRng.NextFloat01() >= roDesc.m_fSpawnProbability))
        {
          continue;
        }
      }

      uint32_t uRequestCount = roDesc.m_uSpawnCountMin;
      if (roDesc.m_uSpawnCountMax > roDesc.m_uSpawnCountMin)
      {
        const uint32_t uRange = roDesc.m_uSpawnCountMax - roDesc.m_uSpawnCountMin + 1u;
        uRequestCount = roDesc.m_uSpawnCountMin + roRng.NextUInt32Bound(uRange);
      }

      const uint32_t uRemainingBudget = roDesc.m_uMaxSpawnsPerStep - uTotalSpawned;
      if (uRequestCount > uRemainingBudget)
      {
        uRequestCount = uRemainingBudget;
      }
      if (uRequestCount == 0u)
      {
        continue;
      }

      const uint32_t uRibbonId =
          bInheritRibbon
              ? ((roEv.m_uParticleId != kInvalidParticleId) ? roEv.m_uParticleId : roEv.m_uRibbonId)
              : kDefaultRibbonId;

      const SSpawnResult oSpawnRes = _roCtx.EmitBatchImmediate(uRequestCount, uRibbonId);
      if (oSpawnRes.m_uSpawnedCount == 0u)
      {
        continue;
      }

      uTotalSpawned += oSpawnRes.m_uSpawnedCount;
      _roCtx.m_uEventSpawns += oSpawnRes.m_uSpawnedCount;

      core::math::Vec3 v3EvPos = SanitizeVec3(roEv.m_v3Position);
      core::math::Vec3 v3EvVel = SanitizeVec3(roEv.m_v3Velocity);
      core::math::Vec3 v3EvNormal = SanitizeNormal(roEv.m_v3Normal);
      const core::math::Vec4 v4EvColor = SanitizeColor(roEv.m_v4Color);

      if (bLocalToWorld)
      {
        v3EvPos = SanitizeVec3(_roCtx.m_rm4CurrWorldTransform.TransformPoint(v3EvPos));
        v3EvVel = SanitizeVec3(_roCtx.m_rm4CurrWorldTransform.TransformDirection(v3EvVel));
        v3EvNormal = SanitizeNormal(_roCtx.m_rm4CurrWorldTransform.TransformDirection(v3EvNormal));
      }
      else if (bWorldToLocal && bHasInvWorld)
      {
        v3EvPos = SanitizeVec3(m4InvWorld.TransformPoint(v3EvPos));
        v3EvVel = SanitizeVec3(m4InvWorld.TransformDirection(v3EvVel));
        v3EvNormal = SanitizeNormal(m4InvWorld.TransformDirection(v3EvNormal));
      }

      const core::math::Vec3 v3TargetPos = v3EvPos + v3PosOffset;
      const core::math::Vec3 v3InheritedVel =
          (bInheritVel ? (v3EvVel * roDesc.m_fInheritVelocityFactor) : core::math::Vec3::Zero()) +
          (bApplyNormalSpeed ? (v3EvNormal * roDesc.m_fNormalSpeed) : core::math::Vec3::Zero());

      for (uint32_t uOutSpan = 0u; uOutSpan < oSpawnRes.m_oSpawnedSpans.m_uSpanCount; ++uOutSpan)
      {
        const SSpanRange& roOutSpan = oSpawnRes.m_oSpawnedSpans.m_aoSpans[uOutSpan];
        for (uint32_t uLocal = 0u; uLocal < roOutSpan.m_uCount; ++uLocal)
        {
          const uint32_t uSlot = roOutSpan.m_uOffset + uLocal;
          if (!IsParticleVisibleAt(pFlags, uSlot))
          {
            continue;
          }

          if (bInheritPos)
          {
            if (pfPosX != nullptr)
            {
              pfPosX[uSlot] += v3TargetPos.m_fX;
            }
            if (pfPosY != nullptr)
            {
              pfPosY[uSlot] += v3TargetPos.m_fY;
            }
            if (pfPosZ != nullptr)
            {
              pfPosZ[uSlot] += v3TargetPos.m_fZ;
            }
          }

          if (bAlignNormal && !bApplyNormalSpeed &&
              (pfVelX != nullptr) && (pfVelY != nullptr) && (pfVelZ != nullptr))
          {
            const core::math::Vec3 v3CurrVel(pfVelX[uSlot], pfVelY[uSlot], pfVelZ[uSlot]);
            const float fSpeed = std::sqrt(v3CurrVel.LengthSquared());
            if (IsFiniteFloat(fSpeed) && (fSpeed > 0.0f))
            {
              const core::math::Vec3 v3Aligned = v3EvNormal * fSpeed;
              pfVelX[uSlot] = v3Aligned.m_fX;
              pfVelY[uSlot] = v3Aligned.m_fY;
              pfVelZ[uSlot] = v3Aligned.m_fZ;
            }
          }

          if (bInheritVel || bApplyNormalSpeed)
          {
            if (pfVelX != nullptr)
            {
              pfVelX[uSlot] += v3InheritedVel.m_fX;
            }
            if (pfVelY != nullptr)
            {
              pfVelY[uSlot] += v3InheritedVel.m_fY;
            }
            if (pfVelZ != nullptr)
            {
              pfVelZ[uSlot] += v3InheritedVel.m_fZ;
            }
          }

          if (bInheritColor)
          {
            if (pfColR != nullptr)
            {
              pfColR[uSlot] = v4EvColor.m_fX;
            }
            if (pfColG != nullptr)
            {
              pfColG[uSlot] = v4EvColor.m_fY;
            }
            if (pfColB != nullptr)
            {
              pfColB[uSlot] = v4EvColor.m_fZ;
            }
            if (pfColA != nullptr)
            {
              pfColA[uSlot] = v4EvColor.m_fW;
            }
          }
        }
      }
    }
  }
}

void ExecutePsyLocationEventGenerator(
    const void* _pModulePayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pModulePayload == nullptr) ||
      (_roCtx.m_pWriteEventBuffer == nullptr) ||
      (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const auto& roDesc = *static_cast<const SPsyLocationEventGeneratorDesc*>(_pModulePayload);
  if (roDesc.m_uMaxEventsPerStep == 0u)
  {
    return;
  }

  CEventRingBuffer& roOutEvents = *_roCtx.m_pWriteEventBuffer;
  if (roOutEvents.GetCapacity() == 0u)
  {
    return;
  }

  const CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);
  const uint32_t* pParticleId = roStore.GetUInt(EBuiltInChannel::ParticleId);
  const uint32_t* pRibbonId = roStore.GetUInt(EBuiltInChannel::RibbonId);
  const float* pAge = roStore.GetFloat(EBuiltInChannel::Age);
  const float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pVelX = roStore.GetFloat(EBuiltInChannel::VelX);
  const float* pVelY = roStore.GetFloat(EBuiltInChannel::VelY);
  const float* pVelZ = roStore.GetFloat(EBuiltInChannel::VelZ);
  const float* pColR = roStore.GetFloat(EBuiltInChannel::ColorR);
  const float* pColG = roStore.GetFloat(EBuiltInChannel::ColorG);
  const float* pColB = roStore.GetFloat(EBuiltInChannel::ColorB);
  const float* pColA = roStore.GetFloat(EBuiltInChannel::ColorA);

  const bool bUseInterval =
      IsFiniteFloat(roDesc.m_fIntervalSeconds) &&
      (roDesc.m_fIntervalSeconds > 0.0f) &&
      IsFiniteFloat(_roCtx.m_fStepDt) &&
      (_roCtx.m_fStepDt > 0.0f) &&
      (pAge != nullptr);
  const float fMinSpeedSq =
      (IsFiniteFloat(roDesc.m_fMinSpeed) && (roDesc.m_fMinSpeed > 0.0f))
          ? (roDesc.m_fMinSpeed * roDesc.m_fMinSpeed)
          : 0.0f;

  for (uint32_t uLocal = 0u; uLocal < _roChunk.m_uCount; ++uLocal)
  {
    if (roOutEvents.GetWriteCount() >= roDesc.m_uMaxEventsPerStep)
    {
      return;
    }

    const uint32_t uSlot = _roChunk.m_uOffset + uLocal;
    if (!IsParticleVisibleAt(pFlags, uSlot))
    {
      continue;
    }

    if (bUseInterval)
    {
      const float fCurrAge = pAge[uSlot];
      const float fPrevAge = fCurrAge - _roCtx.m_fStepDt;
      const int64_t iCurrTick = static_cast<int64_t>(std::floor(fCurrAge / roDesc.m_fIntervalSeconds));
      const int64_t iPrevTick =
          (fPrevAge > 0.0f)
              ? static_cast<int64_t>(std::floor(fPrevAge / roDesc.m_fIntervalSeconds))
              : -1;
      if (iCurrTick <= iPrevTick)
      {
        continue;
      }
    }

    const core::math::Vec3 v3Vel(
        (pVelX != nullptr) ? pVelX[uSlot] : 0.0f,
        (pVelY != nullptr) ? pVelY[uSlot] : 0.0f,
        (pVelZ != nullptr) ? pVelZ[uSlot] : 0.0f);

    if ((fMinSpeedSq > 0.0f) && (v3Vel.LengthSquared() < fMinSpeedSq))
    {
      continue;
    }

    SParticleEvent oEv{};
    oEv.m_uParticleId = (pParticleId != nullptr) ? pParticleId[uSlot] : kInvalidParticleId;
    oEv.m_uRibbonId = (pRibbonId != nullptr) ? pRibbonId[uSlot] : kDefaultRibbonId;
    oEv.m_uSourceSetIndex = static_cast<uint16_t>(_roCtx.m_uSetIndex);
    oEv.m_eType = roDesc.m_eEventType;
    oEv.m_uCustomEventId = roDesc.m_uCustomEventId;
    oEv.m_v3Position = core::math::Vec3(
        (pPosX != nullptr) ? pPosX[uSlot] : 0.0f,
        (pPosY != nullptr) ? pPosY[uSlot] : 0.0f,
        (pPosZ != nullptr) ? pPosZ[uSlot] : 0.0f);
    oEv.m_v3Velocity = v3Vel;
    oEv.m_v3Normal = core::math::Vec3::Up();
    oEv.m_v4Color = core::math::Vec4(
        (pColR != nullptr) ? pColR[uSlot] : 1.0f,
        (pColG != nullptr) ? pColG[uSlot] : 1.0f,
        (pColB != nullptr) ? pColB[uSlot] : 1.0f,
        (pColA != nullptr) ? pColA[uSlot] : 1.0f);

    (void)roOutEvents.Push(oEv);
  }
}

bool BindSubEmitterHandlers(CParticleSystemAsset& _roAsset) noexcept
{
  const SSubEmitterGraphValidation oValidation =
      ValidateSubEmitterGraph(_roAsset, _roAsset.GetConfig().m_uMaxSubEmitterDepth);
  if (!oValidation.m_bValid)
  {
    return false;
  }

  const uint32_t uSetCount = _roAsset.GetSetCount();
  size_t uNeededBytes = 0u;
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet != nullptr)
    {
      uNeededBytes += pSet->m_vctEventHandlers.size() * sizeof(SPsyEventHandlerDesc);
    }
  }

  if (uNeededBytes == 0u)
  {
    return true;
  }

  // Standalone invocation: reserve the payload arena if nothing has been compiled yet.
  // When invoked from BindDeclarativeModules(), capacity is already reserved for all modules.
  if (_roAsset.GetCompiledPayloadBytes() == 0u)
  {
    _roAsset.ReserveCompiledPayloadBytes(uNeededBytes);
  }

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    SParticleSetAssetDesc* pSet = _roAsset.GetMutableSet(uSetIdx);
    if ((pSet == nullptr) || pSet->m_vctEventHandlers.empty())
    {
      continue;
    }

    for (const SPsyEventHandlerAuthoringDesc& roAuth : pSet->m_vctEventHandlers)
    {
      const SPsyEventHandlerDesc oCompiledDesc = CompileEventHandlerDesc(roAuth);
      const SPsyEventHandlerDesc* pCompiled = _roAsset.AllocateCompiledPayload(oCompiledDesc);
      if (pCompiled == nullptr)
      {
        return false;
      }
      pSet->m_vctEmitters.push_back(MakePsyEventHandlerBinding(pCompiled));
    }
  }

  return true;
}

} // namespace psy
