#include "psy/PsyCulling.h"

#include <cmath>

namespace psy
{

namespace
{

[[nodiscard]] inline bool IsFiniteFloat(float _fVal) noexcept
{
  return std::isfinite(_fVal);
}

[[nodiscard]] inline bool IsFiniteVec3(const core::math::Vec3& _rv3) noexcept
{
  return IsFiniteFloat(_rv3.m_fX) && IsFiniteFloat(_rv3.m_fY) && IsFiniteFloat(_rv3.m_fZ);
}

[[nodiscard]] inline bool IsFiniteValidBounds(const core::math::AABB& _roBounds) noexcept
{
  return _roBounds.IsValid() &&
         IsFiniteVec3(_roBounds.m_v3Min) &&
         IsFiniteVec3(_roBounds.m_v3Max);
}

[[nodiscard]] inline core::math::AABB MakeFiniteOriginFallback(
    const core::math::Vec3& _rv3Origin,
    float _fPadding) noexcept
{
  const float fSafePad = (IsFiniteFloat(_fPadding) && (_fPadding > 0.0f)) ? _fPadding : 0.0f;
  const core::math::Vec3 v3SafeOrigin =
      IsFiniteVec3(_rv3Origin) ? _rv3Origin : core::math::Vec3::Zero();
  const core::math::Vec3 v3Pad(fSafePad, fSafePad, fSafePad);
  return core::math::AABB(v3SafeOrigin - v3Pad, v3SafeOrigin + v3Pad);
}

} // namespace

SPsyBoundsResult ComputeParticleSetBounds(
    const CParticleStorage& _roStorage,
    EBoundsMode _eBoundsMode,
    ESimulationSpace _eSimSpace,
    const core::math::AABB& _roFixedLocalBounds,
    float _fExtraPadding,
    const core::math::Mat4& _rm4WorldTransform) noexcept
{
  SPsyBoundsResult oResult{};

  const float fSafePad = (IsFiniteFloat(_fExtraPadding) && (_fExtraPadding > 0.0f)) ? _fExtraPadding : 0.0f;
  const core::math::Vec3 v3RawOrigin = _rm4WorldTransform.TransformPoint(core::math::Vec3::Zero());
  const core::math::Vec3 v3WorldOrigin =
      IsFiniteVec3(v3RawOrigin) ? v3RawOrigin : core::math::Vec3::Zero();

  if (_eBoundsMode == EBoundsMode::Fixed)
  {
    const core::math::AABB oLocal =
        IsFiniteValidBounds(_roFixedLocalBounds)
            ? _roFixedLocalBounds
            : MakeFiniteOriginFallback(core::math::Vec3::Zero(), fSafePad);
    const core::math::AABB oWorld = oLocal.Transform(_rm4WorldTransform);

    oResult.m_oLocalBounds = oLocal;
    oResult.m_oWorldBounds =
        IsFiniteValidBounds(oWorld) ? oWorld : MakeFiniteOriginFallback(v3WorldOrigin, fSafePad);
    oResult.m_bHasActiveParticles = true;
    return oResult;
  }

  // EBoundsMode::Dynamic
  const CChannelStore& roStore = _roStorage.GetStore();
  const float* pPosX = roStore.GetFloat(EBuiltInChannel::PosX);
  const float* pPosY = roStore.GetFloat(EBuiltInChannel::PosY);
  const float* pPosZ = roStore.GetFloat(EBuiltInChannel::PosZ);
  const float* pSizeX = roStore.GetFloat(EBuiltInChannel::SizeX);
  const float* pSizeY = roStore.GetFloat(EBuiltInChannel::SizeY);
  const float* pSizeZ = roStore.GetFloat(EBuiltInChannel::SizeZ);
  const uint32_t* pFlags = roStore.GetUInt(EBuiltInChannel::Flags);

  core::math::AABB oBounds = core::math::AABB::Empty();
  bool bHasAnyFinitePoint = false;

  if ((_roStorage.AliveCount() > 0u) &&
      ((pPosX != nullptr) || (pPosY != nullptr) || (pPosZ != nullptr)))
  {
    const SActiveSpans oSpans = _roStorage.GetActiveSpans();
    for (uint32_t uSpan = 0u; uSpan < oSpans.m_uSpanCount; ++uSpan)
    {
      const SSpanRange& roSpan = oSpans.m_aoSpans[uSpan];
      for (uint32_t uLocal = 0u; uLocal < roSpan.m_uCount; ++uLocal)
      {
        const uint32_t uSlot = roSpan.m_uOffset + uLocal;
        if ((pFlags != nullptr) && ((pFlags[uSlot] & kParticleFlagHiddenDead) != 0u))
        {
          continue;
        }

        const core::math::Vec3 v3Pos(
            (pPosX != nullptr) ? pPosX[uSlot] : 0.0f,
            (pPosY != nullptr) ? pPosY[uSlot] : 0.0f,
            (pPosZ != nullptr) ? pPosZ[uSlot] : 0.0f);
        if (!IsFiniteVec3(v3Pos))
        {
          continue;
        }

        float fMaxSize = 0.0f;
        if (pSizeX != nullptr)
        {
          const float fAbsX = std::fabs(pSizeX[uSlot]);
          if (IsFiniteFloat(fAbsX) && (fAbsX > fMaxSize))
          {
            fMaxSize = fAbsX;
          }
        }
        if (pSizeY != nullptr)
        {
          const float fAbsY = std::fabs(pSizeY[uSlot]);
          if (IsFiniteFloat(fAbsY) && (fAbsY > fMaxSize))
          {
            fMaxSize = fAbsY;
          }
        }
        if (pSizeZ != nullptr)
        {
          const float fAbsZ = std::fabs(pSizeZ[uSlot]);
          if (IsFiniteFloat(fAbsZ) && (fAbsZ > fMaxSize))
          {
            fMaxSize = fAbsZ;
          }
        }

        const float fHalfExtent = 0.5f * fMaxSize;
        const core::math::Vec3 v3Half(fHalfExtent, fHalfExtent, fHalfExtent);
        oBounds.Expand(v3Pos - v3Half);
        oBounds.Expand(v3Pos + v3Half);
        bHasAnyFinitePoint = true;
      }
    }
  }

  if (!bHasAnyFinitePoint)
  {
    oResult.m_oLocalBounds = MakeFiniteOriginFallback(core::math::Vec3::Zero(), fSafePad);
    oResult.m_oWorldBounds = MakeFiniteOriginFallback(v3WorldOrigin, fSafePad);
    oResult.m_bHasActiveParticles = false;
    return oResult;
  }

  if (fSafePad > 0.0f)
  {
    const core::math::Vec3 v3Pad(fSafePad, fSafePad, fSafePad);
    oBounds.m_v3Min = oBounds.m_v3Min - v3Pad;
    oBounds.m_v3Max = oBounds.m_v3Max + v3Pad;
  }

  if (_eSimSpace == ESimulationSpace::Local)
  {
    oResult.m_oLocalBounds = oBounds;
    const core::math::AABB oWorld = oBounds.Transform(_rm4WorldTransform);
    oResult.m_oWorldBounds =
        IsFiniteValidBounds(oWorld) ? oWorld : MakeFiniteOriginFallback(v3WorldOrigin, fSafePad);
  }
  else
  {
    oResult.m_oWorldBounds = oBounds;
    core::math::Mat4 m4InvWorld{};
    if (_rm4WorldTransform.TryInverse(m4InvWorld))
    {
      const core::math::AABB oLocal = oBounds.Transform(m4InvWorld);
      oResult.m_oLocalBounds =
          IsFiniteValidBounds(oLocal) ? oLocal : MakeFiniteOriginFallback(core::math::Vec3::Zero(), fSafePad);
    }
    else
    {
      oResult.m_oLocalBounds = oBounds;
    }
  }

  oResult.m_bHasActiveParticles = true;
  return oResult;
}

void CPsyFrustumCuller::Reserve(uint32_t _uMaxSystems)
{
  m_oBoundsSoA.Reserve(_uMaxSystems);
  m_oFrustumCuller.Reserve(_uMaxSystems);
  m_vctEffectiveVisibility.reserve(_uMaxSystems);
  m_vctVisibleIndices.reserve(_uMaxSystems);
}

SPsyCullStats CPsyFrustumCuller::CullInstances(
    const render::SCullFrustum& _roFrustum,
    CParticleSystemInstance* const* _ppInstances,
    uint32_t _uCount,
    core::jobs::CJobSystem* _pJobSystem,
    bool _bApplyCullFlags)
{
  m_oLastStats = SPsyCullStats{};
  m_oBoundsSoA.Clear();
  m_vctEffectiveVisibility.clear();
  m_vctVisibleIndices.clear();

  if ((_ppInstances == nullptr) || (_uCount == 0u))
  {
    return m_oLastStats;
  }

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const CParticleSystemInstance* pInst = _ppInstances[uIdx];
    const core::math::AABB oBox =
        (pInst != nullptr)
            ? pInst->GetWorldBounds()
            : core::math::AABB(core::math::Vec3::Zero(), core::math::Vec3::Zero());
    m_oBoundsSoA.Add(oBox);
  }

  const render::SFrustumCullStats oRawStats =
      m_oFrustumCuller.CullSoA(_roFrustum, m_oBoundsSoA, _pJobSystem, false);
  const std::vector<uint8_t>& rvctRawVis = m_oFrustumCuller.GetVisibilityFlags();

  m_vctEffectiveVisibility.resize(_uCount, 0u);
  m_oLastStats.m_uTotalSystems = _uCount;
  m_oLastStats.m_bUsedParallelFor = oRawStats.m_bUsedParallelFor;

  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    CParticleSystemInstance* pInst = _ppInstances[uIdx];
    if (pInst == nullptr)
    {
      m_vctEffectiveVisibility[uIdx] = 0u;
      ++m_oLastStats.m_uCulledSystems;
      continue;
    }

    const bool bInFrustum = (uIdx < rvctRawVis.size()) && (rvctRawVis[uIdx] != 0u);
    const ECullPolicy ePolicy = pInst->GetEffectiveCullPolicy();

    if (ePolicy == ECullPolicy::AlwaysSimulateAndRender)
    {
      if (_bApplyCullFlags)
      {
        pInst->SetFrustumCulled(false);
      }
      m_vctEffectiveVisibility[uIdx] = 1u;
      m_vctVisibleIndices.push_back(uIdx);
      ++m_oLastStats.m_uVisibleSystems;
      ++m_oLastStats.m_uAlwaysVisibleSystems;
      continue;
    }

    if (_bApplyCullFlags)
    {
      pInst->SetFrustumCulled(!bInFrustum);
    }

    if (bInFrustum)
    {
      m_vctEffectiveVisibility[uIdx] = 1u;
      m_vctVisibleIndices.push_back(uIdx);
      ++m_oLastStats.m_uVisibleSystems;
    }
    else
    {
      m_vctEffectiveVisibility[uIdx] = 0u;
      ++m_oLastStats.m_uCulledSystems;
      if (ePolicy == ECullPolicy::PauseSimulation)
      {
        ++m_oLastStats.m_uPausedByCullSystems;
      }
    }
  }

  return m_oLastStats;
}

SPsyCullStats CPsyFrustumCuller::CullInstances(
    const core::math::Frustum& _roFrustum,
    CParticleSystemInstance* const* _ppInstances,
    uint32_t _uCount,
    core::jobs::CJobSystem* _pJobSystem,
    bool _bApplyCullFlags)
{
  return CullInstances(
      render::SCullFrustum::FromFrustum(_roFrustum),
      _ppInstances,
      _uCount,
      _pJobSystem,
      _bApplyCullFlags);
}

SPsyCullStats CPsyFrustumCuller::CullInstances(
    const core::math::Mat4& _rm4ViewProj,
    CParticleSystemInstance* const* _ppInstances,
    uint32_t _uCount,
    core::jobs::CJobSystem* _pJobSystem,
    bool _bApplyCullFlags)
{
  return CullInstances(
      render::SCullFrustum::FromViewProj(_rm4ViewProj),
      _ppInstances,
      _uCount,
      _pJobSystem,
      _bApplyCullFlags);
}

SPsyCullStats CPsyFrustumCuller::CullPool(
    const render::SCullFrustum& _roFrustum,
    CParticleSystemPool& _roPool,
    core::jobs::CJobSystem* _pJobSystem,
    bool _bApplyCullFlags)
{
  m_oLastStats = SPsyCullStats{};
  m_oBoundsSoA.Clear();
  m_vctEffectiveVisibility.clear();
  m_vctVisibleIndices.clear();

  const uint32_t uCount = _roPool.ActiveCount();
  if (uCount == 0u)
  {
    return m_oLastStats;
  }

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const CParticleSystemInstance* pInst = _roPool.GetActiveInstanceAt(uIdx);
    const core::math::AABB oBox =
        (pInst != nullptr)
            ? pInst->GetWorldBounds()
            : core::math::AABB(core::math::Vec3::Zero(), core::math::Vec3::Zero());
    m_oBoundsSoA.Add(oBox);
  }

  const render::SFrustumCullStats oRawStats =
      m_oFrustumCuller.CullSoA(_roFrustum, m_oBoundsSoA, _pJobSystem, false);
  const std::vector<uint8_t>& rvctRawVis = m_oFrustumCuller.GetVisibilityFlags();

  m_vctEffectiveVisibility.resize(uCount, 0u);
  m_oLastStats.m_uTotalSystems = uCount;
  m_oLastStats.m_bUsedParallelFor = oRawStats.m_bUsedParallelFor;

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    CParticleSystemInstance* pInst = _roPool.GetActiveInstanceAt(uIdx);
    if (pInst == nullptr)
    {
      m_vctEffectiveVisibility[uIdx] = 0u;
      ++m_oLastStats.m_uCulledSystems;
      continue;
    }

    const bool bInFrustum = (uIdx < rvctRawVis.size()) && (rvctRawVis[uIdx] != 0u);
    const ECullPolicy ePolicy = pInst->GetEffectiveCullPolicy();

    if (ePolicy == ECullPolicy::AlwaysSimulateAndRender)
    {
      if (_bApplyCullFlags)
      {
        pInst->SetFrustumCulled(false);
      }
      m_vctEffectiveVisibility[uIdx] = 1u;
      m_vctVisibleIndices.push_back(uIdx);
      ++m_oLastStats.m_uVisibleSystems;
      ++m_oLastStats.m_uAlwaysVisibleSystems;
      continue;
    }

    if (_bApplyCullFlags)
    {
      pInst->SetFrustumCulled(!bInFrustum);
    }

    if (bInFrustum)
    {
      m_vctEffectiveVisibility[uIdx] = 1u;
      m_vctVisibleIndices.push_back(uIdx);
      ++m_oLastStats.m_uVisibleSystems;
    }
    else
    {
      m_vctEffectiveVisibility[uIdx] = 0u;
      ++m_oLastStats.m_uCulledSystems;
      if (ePolicy == ECullPolicy::PauseSimulation)
      {
        ++m_oLastStats.m_uPausedByCullSystems;
      }
    }
  }

  return m_oLastStats;
}

SPsyCullStats CPsyFrustumCuller::CullPool(
    const core::math::Frustum& _roFrustum,
    CParticleSystemPool& _roPool,
    core::jobs::CJobSystem* _pJobSystem,
    bool _bApplyCullFlags)
{
  return CullPool(
      render::SCullFrustum::FromFrustum(_roFrustum),
      _roPool,
      _pJobSystem,
      _bApplyCullFlags);
}

SPsyCullStats CPsyFrustumCuller::CullPool(
    const core::math::Mat4& _rm4ViewProj,
    CParticleSystemPool& _roPool,
    core::jobs::CJobSystem* _pJobSystem,
    bool _bApplyCullFlags)
{
  return CullPool(
      render::SCullFrustum::FromViewProj(_rm4ViewProj),
      _roPool,
      _pJobSystem,
      _bApplyCullFlags);
}

} // namespace psy
