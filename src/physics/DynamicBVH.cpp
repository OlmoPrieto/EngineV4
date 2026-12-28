#include "physics/DynamicBVH.h"

#include "core/jobs/JobSystem.h"

#include <atomic>
#include <cmath>
#include <limits>

namespace physics
{

namespace
{

constexpr int32_t kTraversalStackCapacity = 256;

[[nodiscard]] constexpr int32_t MaxInt32(int32_t _iLhs, int32_t _iRhs) noexcept
{
  return (_iLhs > _iRhs) ? _iLhs : _iRhs;
}

[[nodiscard]] bool IntersectRayAABB(
    const core::math::Vec3& _v3Origin,
    const core::math::Vec3& _v3Direction,
    const core::math::Vec3& _v3InvDirection,
    const core::math::AABB& _oBounds,
    const core::math::Vec3& _v3HalfExtents,
    float _fMaxDistance,
    float& _fOutEntryT) noexcept
{
  const core::math::Vec3 v3Min = _oBounds.m_v3Min - _v3HalfExtents;
  const core::math::Vec3 v3Max = _oBounds.m_v3Max + _v3HalfExtents;

  float fTMin = 0.0f;
  float fTMax = _fMaxDistance;

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fOrigin = _v3Origin[uAxis];
    const float fDir = _v3Direction[uAxis];
    const float fSlabMin = v3Min[uAxis];
    const float fSlabMax = v3Max[uAxis];

    if (std::fabs(fDir) < 1e-12f)
    {
      if (fOrigin < fSlabMin || fOrigin > fSlabMax)
      {
        return false;
      }
    }
    else
    {
      const float fInvDir = _v3InvDirection[uAxis];
      float fT1 = (fSlabMin - fOrigin) * fInvDir;
      float fT2 = (fSlabMax - fOrigin) * fInvDir;
      if (fT1 > fT2)
      {
        const float fTemp = fT1;
        fT1 = fT2;
        fT2 = fTemp;
      }

      if (fT1 > fTMin)
      {
        fTMin = fT1;
      }
      if (fT2 < fTMax)
      {
        fTMax = fT2;
      }
      if (fTMin > fTMax)
      {
        return false;
      }
    }
  }

  _fOutEntryT = fTMin;
  return true;
}

} // namespace

CDynamicBVH::CDynamicBVH(const BVHConfig& _oConfig)
  : m_oConfig(_oConfig)
{
  if (m_oConfig.m_uInitialProxyCapacity > 0u)
  {
    Reserve(m_oConfig.m_uInitialProxyCapacity);
  }
}

void CDynamicBVH::Reserve(uint32_t _uProxyCapacity)
{
  if (_uProxyCapacity == 0u)
  {
    return;
  }

  const uint64_t uRequestedNodes = static_cast<uint64_t>(_uProxyCapacity) * 2ull;
  const uint64_t uMaxNodes = static_cast<uint64_t>(std::numeric_limits<int32_t>::max());
  const uint32_t uTargetCapacity = static_cast<uint32_t>(
      (uRequestedNodes < uMaxNodes) ? uRequestedNodes : uMaxNodes);

  if (uTargetCapacity > static_cast<uint32_t>(m_vctNodes.size()))
  {
    GrowPool(uTargetCapacity);
  }
}

void CDynamicBVH::Clear() noexcept
{
  m_iRoot = kNullNode;
  m_uNodeCount = 0u;
  m_uProxyCount = 0u;

  const size_t uCapacity = m_vctNodes.size();
  if (uCapacity == 0u)
  {
    m_iFreeList = kNullNode;
    return;
  }

  for (size_t uIndex = 0u; uIndex < uCapacity; ++uIndex)
  {
    BVHNode& rNode = m_vctNodes[uIndex];
    rNode.m_oFatBounds = core::math::AABB();
    rNode.m_oFilter = CollisionFilter::None();
    rNode.m_iParent = (uIndex + 1u < uCapacity) ? static_cast<int32_t>(uIndex + 1u) : kNullNode;
    rNode.m_iChild1 = kNullNode;
    rNode.m_iChild2 = kNullNode;
    rNode.m_iHeight = -1;
    rNode.m_uUserData = 0ull;
    rNode.m_uFlags = kBVHNodeFlagNone;
    rNode.m_uReserved = 0u;
  }

  m_iFreeList = 0;
}

void CDynamicBVH::SetConfig(const BVHConfig& _oConfig) noexcept
{
  m_oConfig = _oConfig;
}

const BVHConfig& CDynamicBVH::GetConfig() const noexcept
{
  return m_oConfig;
}

ProxyId CDynamicBVH::CreateProxy(
    const core::math::AABB& _oTightBounds,
    const CollisionFilter& _oFilter,
    uint64_t _uUserData)
{
  if (!_oTightBounds.IsValid())
  {
    return kNullProxy;
  }

  const int32_t iProxyId = AllocateNode();
  BVHNode& rNode = m_vctNodes[static_cast<size_t>(iProxyId)];
  rNode.m_oFatBounds = MakeFatAABB(_oTightBounds, core::math::Vec3::Zero());
  rNode.m_oFilter = _oFilter;
  rNode.m_uUserData = _uUserData;
  rNode.m_iHeight = 0;
  rNode.m_uFlags = kBVHNodeFlagMoved;

  InsertLeaf(iProxyId);
  ++m_uProxyCount;
  return iProxyId;
}

void CDynamicBVH::DestroyProxy(ProxyId _iProxyId) noexcept
{
  if (!IsValidProxy(_iProxyId))
  {
    return;
  }

  RemoveLeaf(_iProxyId);
  FreeNode(_iProxyId);
  --m_uProxyCount;
}

bool CDynamicBVH::UpdateProxy(
    ProxyId _iProxyId,
    const core::math::AABB& _oTightBounds,
    const core::math::Vec3& _v3Displacement,
    bool _bForceReinsert)
{
  if (!IsValidProxy(_iProxyId) || !_oTightBounds.IsValid())
  {
    return false;
  }

  const core::math::AABB& rCurrentFatBounds = m_vctNodes[static_cast<size_t>(_iProxyId)].m_oFatBounds;
  if (!_bForceReinsert && rCurrentFatBounds.Contains(_oTightBounds))
  {
    return false;
  }

  RemoveLeaf(_iProxyId);

  BVHNode& rNode = m_vctNodes[static_cast<size_t>(_iProxyId)];
  rNode.m_oFatBounds = MakeFatAABB(_oTightBounds, _v3Displacement);
  rNode.m_uFlags |= kBVHNodeFlagMoved;

  InsertLeaf(_iProxyId);
  return true;
}

void CDynamicBVH::SetProxyFilter(ProxyId _iProxyId, const CollisionFilter& _oFilter) noexcept
{
  if (!IsValidProxy(_iProxyId))
  {
    return;
  }

  BVHNode& rNode = m_vctNodes[static_cast<size_t>(_iProxyId)];
  if (rNode.m_oFilter == _oFilter)
  {
    return;
  }

  rNode.m_oFilter = _oFilter;
  RefitFiltersUpward(rNode.m_iParent);
}

void CDynamicBVH::SetProxyUserData(ProxyId _iProxyId, uint64_t _uUserData) noexcept
{
  if (!IsValidProxy(_iProxyId))
  {
    return;
  }

  m_vctNodes[static_cast<size_t>(_iProxyId)].m_uUserData = _uUserData;
}

bool CDynamicBVH::IsValidProxy(ProxyId _iProxyId) const noexcept
{
  if (_iProxyId < 0 || static_cast<size_t>(_iProxyId) >= m_vctNodes.size())
  {
    return false;
  }

  return m_vctNodes[static_cast<size_t>(_iProxyId)].IsLeaf();
}

const core::math::AABB& CDynamicBVH::GetFatAABB(ProxyId _iProxyId) const noexcept
{
  static const core::math::AABB s_oEmptyBounds = core::math::AABB::Empty();
  if (!IsValidProxy(_iProxyId))
  {
    return s_oEmptyBounds;
  }

  return m_vctNodes[static_cast<size_t>(_iProxyId)].m_oFatBounds;
}

CollisionFilter CDynamicBVH::GetProxyFilter(ProxyId _iProxyId) const noexcept
{
  if (!IsValidProxy(_iProxyId))
  {
    return CollisionFilter::None();
  }

  return m_vctNodes[static_cast<size_t>(_iProxyId)].m_oFilter;
}

uint64_t CDynamicBVH::GetProxyUserData(ProxyId _iProxyId) const noexcept
{
  if (!IsValidProxy(_iProxyId))
  {
    return 0ull;
  }

  return m_vctNodes[static_cast<size_t>(_iProxyId)].m_uUserData;
}

void CDynamicBVH::QueryAABBRaw(
    const core::math::AABB& _oQueryBounds,
    const CollisionFilter& _oFilter,
    BVHQueryCallbackFn _pfncCallback,
    void* _pUserContext) const noexcept
{
  if (m_iRoot == kNullNode || _pfncCallback == nullptr || !_oQueryBounds.IsValid())
  {
    return;
  }

  if (_oFilter.m_uCategoryBits == kCollisionMaskNone || _oFilter.m_uMaskBits == kCollisionMaskNone)
  {
    return;
  }

  int32_t aiStack[kTraversalStackCapacity];
  int32_t iStackCount = 0;
  aiStack[iStackCount++] = m_iRoot;

  while (iStackCount > 0)
  {
    const int32_t iNodeId = aiStack[--iStackCount];
    const BVHNode& rNode = m_vctNodes[static_cast<size_t>(iNodeId)];

    if (!ShouldCollide(rNode.m_oFilter, _oFilter))
    {
      continue;
    }

    if (!rNode.m_oFatBounds.Intersects(_oQueryBounds))
    {
      continue;
    }

    if (rNode.IsLeaf())
    {
      if (!_pfncCallback(iNodeId, _pUserContext))
      {
        return;
      }
    }
    else if (iStackCount + 2 <= kTraversalStackCapacity)
    {
      aiStack[iStackCount++] = rNode.m_iChild2;
      aiStack[iStackCount++] = rNode.m_iChild1;
    }
  }
}

void CDynamicBVH::QueryAABBRaw(
    const core::math::AABB& _oQueryBounds,
    CollisionMask _uLayerMask,
    BVHQueryCallbackFn _pfncCallback,
    void* _pUserContext) const noexcept
{
  if (m_iRoot == kNullNode || _pfncCallback == nullptr || !_oQueryBounds.IsValid() ||
      _uLayerMask == kCollisionMaskNone)
  {
    return;
  }

  int32_t aiStack[kTraversalStackCapacity];
  int32_t iStackCount = 0;
  aiStack[iStackCount++] = m_iRoot;

  while (iStackCount > 0)
  {
    const int32_t iNodeId = aiStack[--iStackCount];
    const BVHNode& rNode = m_vctNodes[static_cast<size_t>(iNodeId)];

    if (!rNode.m_oFilter.MatchesMask(_uLayerMask))
    {
      continue;
    }

    if (!rNode.m_oFatBounds.Intersects(_oQueryBounds))
    {
      continue;
    }

    if (rNode.IsLeaf())
    {
      if (!_pfncCallback(iNodeId, _pUserContext))
      {
        return;
      }
    }
    else if (iStackCount + 2 <= kTraversalStackCapacity)
    {
      aiStack[iStackCount++] = rNode.m_iChild2;
      aiStack[iStackCount++] = rNode.m_iChild1;
    }
  }
}

void CDynamicBVH::QueryAABB(
    const core::math::AABB& _oQueryBounds,
    const CollisionFilter& _oFilter,
    std::vector<ProxyId>& _vctOutProxies) const
{
  _vctOutProxies.clear();
  QueryAABBRaw(
      _oQueryBounds,
      _oFilter,
      [](ProxyId _iProxyId, void* _pContext) noexcept -> bool
      {
        auto* pOut = static_cast<std::vector<ProxyId>*>(_pContext);
        pOut->push_back(_iProxyId);
        return true;
      },
      &_vctOutProxies);
}

void CDynamicBVH::QueryAABB(
    const core::math::AABB& _oQueryBounds,
    CollisionMask _uLayerMask,
    std::vector<ProxyId>& _vctOutProxies) const
{
  _vctOutProxies.clear();
  QueryAABBRaw(
      _oQueryBounds,
      _uLayerMask,
      [](ProxyId _iProxyId, void* _pContext) noexcept -> bool
      {
        auto* pOut = static_cast<std::vector<ProxyId>*>(_pContext);
        pOut->push_back(_iProxyId);
        return true;
      },
      &_vctOutProxies);
}

void CDynamicBVH::QueryPairsRaw(BVHPairCallbackFn _pfncCallback, void* _pUserContext) const noexcept
{
  if (m_iRoot == kNullNode || m_uProxyCount < 2u || _pfncCallback == nullptr)
  {
    return;
  }

  int32_t aiStack[kTraversalStackCapacity];
  const size_t uCapacity = m_vctNodes.size();

  for (size_t uIndex = 0u; uIndex < uCapacity; ++uIndex)
  {
    const BVHNode& rLeafA = m_vctNodes[uIndex];
    if (!rLeafA.IsLeaf())
    {
      continue;
    }

    const CollisionFilter oFilterA = rLeafA.m_oFilter;
    if (oFilterA.m_uCategoryBits == kCollisionMaskNone ||
        oFilterA.m_uMaskBits == kCollisionMaskNone)
    {
      continue;
    }

    const ProxyId iProxyA = static_cast<ProxyId>(uIndex);
    const core::math::AABB& rBoundsA = rLeafA.m_oFatBounds;

    int32_t iStackCount = 0;
    aiStack[iStackCount++] = m_iRoot;

    while (iStackCount > 0)
    {
      const int32_t iNodeId = aiStack[--iStackCount];
      const BVHNode& rNode = m_vctNodes[static_cast<size_t>(iNodeId)];

      if (!ShouldCollide(rNode.m_oFilter, oFilterA))
      {
        continue;
      }

      if (!rNode.m_oFatBounds.Intersects(rBoundsA))
      {
        continue;
      }

      if (rNode.IsLeaf())
      {
        if (iProxyA < iNodeId)
        {
          if (!_pfncCallback(iProxyA, iNodeId, _pUserContext))
          {
            return;
          }
        }
      }
      else if (iStackCount + 2 <= kTraversalStackCapacity)
      {
        aiStack[iStackCount++] = rNode.m_iChild2;
        aiStack[iStackCount++] = rNode.m_iChild1;
      }
    }
  }
}

void CDynamicBVH::ComputeOverlapPairs(std::vector<BVHOverlapPair>& _vctOutPairs) const
{
  _vctOutPairs.clear();
  QueryPairsRaw(
      [](ProxyId _iProxyA, ProxyId _iProxyB, void* _pContext) noexcept -> bool
      {
        auto* pOut = static_cast<std::vector<BVHOverlapPair>*>(_pContext);
        pOut->emplace_back(_iProxyA, _iProxyB);
        return true;
      },
      &_vctOutPairs);
}

void CDynamicBVH::QueryRayRaw(
    const BVHRayInput& _oRay,
    const core::math::Vec3& _v3HalfExtents,
    BVHRayCallbackFn _pfncCallback,
    void* _pUserContext) const noexcept
{
  if (m_iRoot == kNullNode || _pfncCallback == nullptr ||
      _oRay.m_uLayerMask == kCollisionMaskNone)
  {
    return;
  }

  if (_oRay.m_fMaxDistance < 0.0f || !std::isfinite(_oRay.m_fMaxDistance))
  {
    return;
  }

  const core::math::Vec3 v3Extents(
      (_v3HalfExtents.m_fX > 0.0f) ? _v3HalfExtents.m_fX : 0.0f,
      (_v3HalfExtents.m_fY > 0.0f) ? _v3HalfExtents.m_fY : 0.0f,
      (_v3HalfExtents.m_fZ > 0.0f) ? _v3HalfExtents.m_fZ : 0.0f);

  const core::math::Vec3 v3InvDir(
      (std::fabs(_oRay.m_v3Direction.m_fX) >= 1e-12f) ? (1.0f / _oRay.m_v3Direction.m_fX) : 0.0f,
      (std::fabs(_oRay.m_v3Direction.m_fY) >= 1e-12f) ? (1.0f / _oRay.m_v3Direction.m_fY) : 0.0f,
      (std::fabs(_oRay.m_v3Direction.m_fZ) >= 1e-12f) ? (1.0f / _oRay.m_v3Direction.m_fZ) : 0.0f);

  float fMaxDistance = _oRay.m_fMaxDistance;

  const BVHNode& rRoot = m_vctNodes[static_cast<size_t>(m_iRoot)];
  if (!rRoot.m_oFilter.MatchesMask(_oRay.m_uLayerMask))
  {
    return;
  }

  float fRootT = 0.0f;
  if (!IntersectRayAABB(
          _oRay.m_v3Origin,
          _oRay.m_v3Direction,
          v3InvDir,
          rRoot.m_oFatBounds,
          v3Extents,
          fMaxDistance,
          fRootT))
  {
    return;
  }

  struct SRayStackEntry
  {
    int32_t m_iNodeId;
    float m_fEntryT;
  };

  SRayStackEntry aoStack[kTraversalStackCapacity];
  int32_t iStackCount = 0;
  aoStack[iStackCount++] = { m_iRoot, fRootT };

  while (iStackCount > 0)
  {
    const SRayStackEntry oEntry = aoStack[--iStackCount];
    if (oEntry.m_fEntryT > fMaxDistance)
    {
      continue;
    }

    const BVHNode& rNode = m_vctNodes[static_cast<size_t>(oEntry.m_iNodeId)];
    if (rNode.IsLeaf())
    {
      const float fNewMax = _pfncCallback(oEntry.m_iNodeId, fMaxDistance, _pUserContext);
      if ((fNewMax < 0.0f) || ((fNewMax == 0.0f) && (fMaxDistance > 0.0f)))
      {
        return;
      }
      if (fNewMax < fMaxDistance)
      {
        fMaxDistance = fNewMax;
      }
      continue;
    }

    const int32_t iChild1 = rNode.m_iChild1;
    const int32_t iChild2 = rNode.m_iChild2;
    const BVHNode& rChild1 = m_vctNodes[static_cast<size_t>(iChild1)];
    const BVHNode& rChild2 = m_vctNodes[static_cast<size_t>(iChild2)];

    float fT1 = 0.0f;
    const bool bHit1 =
        rChild1.m_oFilter.MatchesMask(_oRay.m_uLayerMask) &&
        IntersectRayAABB(
            _oRay.m_v3Origin,
            _oRay.m_v3Direction,
            v3InvDir,
            rChild1.m_oFatBounds,
            v3Extents,
            fMaxDistance,
            fT1);

    float fT2 = 0.0f;
    const bool bHit2 =
        rChild2.m_oFilter.MatchesMask(_oRay.m_uLayerMask) &&
        IntersectRayAABB(
            _oRay.m_v3Origin,
            _oRay.m_v3Direction,
            v3InvDir,
            rChild2.m_oFatBounds,
            v3Extents,
            fMaxDistance,
            fT2);

    if (bHit1 && bHit2)
    {
      if (iStackCount + 2 <= kTraversalStackCapacity)
      {
        // Push farther child first so closer child is visited first.
        if (fT1 <= fT2)
        {
          aoStack[iStackCount++] = { iChild2, fT2 };
          aoStack[iStackCount++] = { iChild1, fT1 };
        }
        else
        {
          aoStack[iStackCount++] = { iChild1, fT1 };
          aoStack[iStackCount++] = { iChild2, fT2 };
        }
      }
    }
    else if (bHit1)
    {
      if (iStackCount < kTraversalStackCapacity)
      {
        aoStack[iStackCount++] = { iChild1, fT1 };
      }
    }
    else if (bHit2)
    {
      if (iStackCount < kTraversalStackCapacity)
      {
        aoStack[iStackCount++] = { iChild2, fT2 };
      }
    }
  }
}

void CDynamicBVH::QueryRay(
    const BVHRayInput& _oRay,
    std::vector<ProxyId>& _vctOutProxies) const
{
  QuerySweptAABB(_oRay, core::math::Vec3::Zero(), _vctOutProxies);
}

void CDynamicBVH::QuerySweptAABB(
    const BVHRayInput& _oRay,
    const core::math::Vec3& _v3HalfExtents,
    std::vector<ProxyId>& _vctOutProxies) const
{
  _vctOutProxies.clear();
  QueryRayRaw(
      _oRay,
      _v3HalfExtents,
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto* pOut = static_cast<std::vector<ProxyId>*>(_pContext);
        pOut->push_back(_iProxyId);
        return _fMaxDistance;
      },
      &_vctOutProxies);
}

bool CDynamicBVH::QueryRayClosest(
    const BVHRayInput& _oRay,
    SBVHRayHit& _roOutHit) const noexcept
{
  _roOutHit.Reset();

  if (m_iRoot == kNullNode || _oRay.m_uLayerMask == kCollisionMaskNone)
  {
    return false;
  }

  if (_oRay.m_fMaxDistance < 0.0f || !std::isfinite(_oRay.m_fMaxDistance))
  {
    return false;
  }

  if (!std::isfinite(_oRay.m_v3Origin.m_fX) ||
      !std::isfinite(_oRay.m_v3Origin.m_fY) ||
      !std::isfinite(_oRay.m_v3Origin.m_fZ) ||
      !std::isfinite(_oRay.m_v3Direction.m_fX) ||
      !std::isfinite(_oRay.m_v3Direction.m_fY) ||
      !std::isfinite(_oRay.m_v3Direction.m_fZ))
  {
    return false;
  }

  const core::math::Vec3 v3InvDir(
      (std::fabs(_oRay.m_v3Direction.m_fX) >= 1e-12f) ? (1.0f / _oRay.m_v3Direction.m_fX) : 0.0f,
      (std::fabs(_oRay.m_v3Direction.m_fY) >= 1e-12f) ? (1.0f / _oRay.m_v3Direction.m_fY) : 0.0f,
      (std::fabs(_oRay.m_v3Direction.m_fZ) >= 1e-12f) ? (1.0f / _oRay.m_v3Direction.m_fZ) : 0.0f);

  struct SClosestRayContext
  {
    const CDynamicBVH* m_pBvh;
    core::math::Vec3 m_v3Origin;
    core::math::Vec3 m_v3Direction;
    core::math::Vec3 m_v3InvDirection;
    SBVHRayHit* m_pOutHit;
    float m_fBestDistance;
    bool m_bHasHit;
  };

  SClosestRayContext oCtx{
      this,
      _oRay.m_v3Origin,
      _oRay.m_v3Direction,
      v3InvDir,
      &_roOutHit,
      _oRay.m_fMaxDistance,
      false};

  QueryRayRaw(
      _oRay,
      core::math::Vec3::Zero(),
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rCtx = *static_cast<SClosestRayContext*>(_pContext);
        const BVHNode& rNode = rCtx.m_pBvh->m_vctNodes[static_cast<size_t>(_iProxyId)];

        float fEntryT = 0.0f;
        if (!IntersectRayAABB(
                rCtx.m_v3Origin,
                rCtx.m_v3Direction,
                rCtx.m_v3InvDirection,
                rNode.m_oFatBounds,
                core::math::Vec3::Zero(),
                _fMaxDistance,
                fEntryT))
        {
          return _fMaxDistance;
        }

        const bool bBetter =
            !rCtx.m_bHasHit ||
            (fEntryT < rCtx.m_fBestDistance) ||
            ((fEntryT == rCtx.m_fBestDistance) && (_iProxyId < rCtx.m_pOutHit->m_iProxyId));
        if (!bBetter)
        {
          return _fMaxDistance;
        }

        rCtx.m_pOutHit->m_v3Point = rCtx.m_v3Origin + (rCtx.m_v3Direction * fEntryT);
        rCtx.m_pOutHit->m_fDistance = fEntryT;
        rCtx.m_pOutHit->m_uUserData = rNode.m_uUserData;
        rCtx.m_pOutHit->m_iProxyId = _iProxyId;
        rCtx.m_pOutHit->m_bHit = 1u;
        rCtx.m_fBestDistance = fEntryT;
        rCtx.m_bHasHit = true;

        return (fEntryT <= 0.0f) ? -1.0f : fEntryT;
      },
      &oCtx);

  return oCtx.m_bHasHit;
}

uint32_t CDynamicBVH::QueryRayBatch(
    const BVHRayInput* _pRays,
    SBVHRayHit* _pOutHits,
    uint32_t _uCount) const noexcept
{
  if ((_pRays == nullptr) || (_pOutHits == nullptr) || (_uCount == 0u))
  {
    return 0u;
  }

  uint32_t uHitCount = 0u;
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    if (QueryRayClosest(_pRays[uIdx], _pOutHits[uIdx]))
    {
      ++uHitCount;
    }
  }
  return uHitCount;
}

uint32_t CDynamicBVH::QueryRayBatch(
    const BVHRayInput* _pRays,
    SBVHRayHit* _pOutHits,
    uint32_t _uCount,
    core::jobs::CJobSystem& _rJobSystem,
    uint32_t _uBatchSize) const noexcept
{
  if ((_pRays == nullptr) || (_pOutHits == nullptr) || (_uCount == 0u))
  {
    return 0u;
  }

  const uint32_t uEffectiveBatch = (_uBatchSize == 0u) ? 1u : _uBatchSize;
  if (!_rJobSystem.IsInitialized() ||
      _rJobSystem.IsSingleThreaded() ||
      (_uCount <= uEffectiveBatch))
  {
    return QueryRayBatch(_pRays, _pOutHits, _uCount);
  }

  std::atomic<uint32_t> oTotalHits{0u};
  _rJobSystem.ParallelFor(
      _uCount,
      uEffectiveBatch,
      [this, _pRays, _pOutHits, &oTotalHits](uint32_t _uBegin, uint32_t _uEnd) noexcept
      {
        uint32_t uLocalHits = 0u;
        for (uint32_t uIdx = _uBegin; uIdx < _uEnd; ++uIdx)
        {
          if (QueryRayClosest(_pRays[uIdx], _pOutHits[uIdx]))
          {
            ++uLocalHits;
          }
        }
        if (uLocalHits > 0u)
        {
          oTotalHits.fetch_add(uLocalHits, std::memory_order_relaxed);
        }
      });

  return oTotalHits.load(std::memory_order_relaxed);
}

uint32_t CDynamicBVH::GetProxyCount() const noexcept
{
  return m_uProxyCount;
}

uint32_t CDynamicBVH::GetNodeCount() const noexcept
{
  return m_uNodeCount;
}

uint32_t CDynamicBVH::GetNodeCapacity() const noexcept
{
  return static_cast<uint32_t>(m_vctNodes.size());
}

int32_t CDynamicBVH::GetRootIndex() const noexcept
{
  return m_iRoot;
}

int32_t CDynamicBVH::GetTreeHeight() const noexcept
{
  if (m_iRoot == kNullNode)
  {
    return 0;
  }

  return m_vctNodes[static_cast<size_t>(m_iRoot)].m_iHeight;
}

float CDynamicBVH::ComputeSurfaceAreaRatio() const noexcept
{
  if (m_iRoot == kNullNode)
  {
    return 0.0f;
  }

  const float fRootArea = m_vctNodes[static_cast<size_t>(m_iRoot)].m_oFatBounds.SurfaceArea();
  if (fRootArea <= 0.0f)
  {
    return 0.0f;
  }

  float fTotalArea = 0.0f;
  const size_t uCapacity = m_vctNodes.size();
  for (size_t uIndex = 0u; uIndex < uCapacity; ++uIndex)
  {
    const BVHNode& rNode = m_vctNodes[uIndex];
    if (rNode.IsFree() || static_cast<int32_t>(uIndex) == m_iRoot)
    {
      continue;
    }

    fTotalArea += rNode.m_oFatBounds.SurfaceArea();
  }

  return fTotalArea / fRootArea;
}

const std::vector<BVHNode>& CDynamicBVH::GetNodes() const noexcept
{
  return m_vctNodes;
}

bool CDynamicBVH::Validate() const noexcept
{
  const size_t uCapacity = m_vctNodes.size();

  // 1. Verify free-list integrity and absence of cycles.
  uint32_t uFreeCount = 0u;
  int32_t iFreeIndex = m_iFreeList;
  while (iFreeIndex != kNullNode)
  {
    if (iFreeIndex < 0 || static_cast<size_t>(iFreeIndex) >= uCapacity)
    {
      return false;
    }

    if (uFreeCount >= uCapacity)
    {
      return false;
    }

    const BVHNode& rFreeNode = m_vctNodes[static_cast<size_t>(iFreeIndex)];
    if (rFreeNode.m_iHeight != -1 || rFreeNode.m_iChild1 != kNullNode ||
        rFreeNode.m_iChild2 != kNullNode)
    {
      return false;
    }

    ++uFreeCount;
    iFreeIndex = rFreeNode.m_iParent;
  }

  if (static_cast<size_t>(uFreeCount) + static_cast<size_t>(m_uNodeCount) != uCapacity)
  {
    return false;
  }

  // 2. Verify empty-tree state.
  if (m_iRoot == kNullNode)
  {
    return (m_uNodeCount == 0u) && (m_uProxyCount == 0u);
  }

  if (m_iRoot < 0 || static_cast<size_t>(m_iRoot) >= uCapacity)
  {
    return false;
  }

  const BVHNode& rRoot = m_vctNodes[static_cast<size_t>(m_iRoot)];
  if (rRoot.IsFree() || rRoot.m_iParent != kNullNode)
  {
    return false;
  }

  // 3. Iterative DFS verifying parent/child symmetry, heights, AABBs, and filter unions.
  int32_t aiStack[kTraversalStackCapacity];
  int32_t iStackCount = 0;
  aiStack[iStackCount++] = m_iRoot;

  uint32_t uVisitedNodes = 0u;
  uint32_t uVisitedLeaves = 0u;

  while (iStackCount > 0)
  {
    const int32_t iNodeId = aiStack[--iStackCount];
    if (iNodeId < 0 || static_cast<size_t>(iNodeId) >= uCapacity)
    {
      return false;
    }

    ++uVisitedNodes;
    if (uVisitedNodes > m_uNodeCount)
    {
      return false;
    }

    const BVHNode& rNode = m_vctNodes[static_cast<size_t>(iNodeId)];
    if (rNode.IsFree() || !rNode.m_oFatBounds.IsValid())
    {
      return false;
    }

    if (rNode.IsLeaf())
    {
      if (rNode.m_iChild1 != kNullNode || rNode.m_iChild2 != kNullNode || rNode.m_iHeight != 0)
      {
        return false;
      }
      ++uVisitedLeaves;
    }
    else
    {
      const int32_t iChild1 = rNode.m_iChild1;
      const int32_t iChild2 = rNode.m_iChild2;
      if (iChild1 < 0 || static_cast<size_t>(iChild1) >= uCapacity ||
          iChild2 < 0 || static_cast<size_t>(iChild2) >= uCapacity ||
          iChild1 == iChild2)
      {
        return false;
      }

      const BVHNode& rChild1 = m_vctNodes[static_cast<size_t>(iChild1)];
      const BVHNode& rChild2 = m_vctNodes[static_cast<size_t>(iChild2)];
      if (rChild1.IsFree() || rChild2.IsFree())
      {
        return false;
      }

      if (rChild1.m_iParent != iNodeId || rChild2.m_iParent != iNodeId)
      {
        return false;
      }

      const int32_t iExpectedHeight = 1 + MaxInt32(rChild1.m_iHeight, rChild2.m_iHeight);
      if (rNode.m_iHeight != iExpectedHeight)
      {
        return false;
      }

      const core::math::AABB oExpectedBounds =
          core::math::AABB::Merge(rChild1.m_oFatBounds, rChild2.m_oFatBounds);
      if (rNode.m_oFatBounds != oExpectedBounds)
      {
        return false;
      }

      const CollisionFilter oExpectedFilter =
          CollisionFilter::Union(rChild1.m_oFilter, rChild2.m_oFilter);
      if (rNode.m_oFilter != oExpectedFilter)
      {
        return false;
      }

      if (iStackCount + 2 > kTraversalStackCapacity)
      {
        return false;
      }

      aiStack[iStackCount++] = iChild2;
      aiStack[iStackCount++] = iChild1;
    }
  }

  return (uVisitedNodes == m_uNodeCount) && (uVisitedLeaves == m_uProxyCount);
}

int32_t CDynamicBVH::AllocateNode()
{
  if (m_iFreeList == kNullNode)
  {
    const uint32_t uOldCapacity = static_cast<uint32_t>(m_vctNodes.size());
    const uint32_t uNewCapacity = (uOldCapacity == 0u) ? 64u : (uOldCapacity * 2u);
    GrowPool(uNewCapacity);
  }

  const int32_t iNodeId = m_iFreeList;
  BVHNode& rNode = m_vctNodes[static_cast<size_t>(iNodeId)];
  m_iFreeList = rNode.m_iParent;

  rNode.m_iParent = kNullNode;
  rNode.m_iChild1 = kNullNode;
  rNode.m_iChild2 = kNullNode;
  rNode.m_iHeight = 0;
  rNode.m_oFilter = CollisionFilter::None();
  rNode.m_uUserData = 0ull;
  rNode.m_uFlags = kBVHNodeFlagNone;
  rNode.m_uReserved = 0u;

  ++m_uNodeCount;
  return iNodeId;
}

void CDynamicBVH::FreeNode(int32_t _iNodeId) noexcept
{
  if (_iNodeId < 0 || static_cast<size_t>(_iNodeId) >= m_vctNodes.size())
  {
    return;
  }

  BVHNode& rNode = m_vctNodes[static_cast<size_t>(_iNodeId)];
  rNode.m_oFatBounds = core::math::AABB();
  rNode.m_oFilter = CollisionFilter::None();
  rNode.m_iParent = m_iFreeList;
  rNode.m_iChild1 = kNullNode;
  rNode.m_iChild2 = kNullNode;
  rNode.m_iHeight = -1;
  rNode.m_uUserData = 0ull;
  rNode.m_uFlags = kBVHNodeFlagNone;
  rNode.m_uReserved = 0u;

  m_iFreeList = _iNodeId;
  --m_uNodeCount;
}

void CDynamicBVH::GrowPool(uint32_t _uNewNodeCapacity)
{
  const uint32_t uOldCapacity = static_cast<uint32_t>(m_vctNodes.size());
  if (_uNewNodeCapacity <= uOldCapacity)
  {
    return;
  }

  m_vctNodes.resize(_uNewNodeCapacity);

  for (uint32_t uIndex = uOldCapacity; uIndex < _uNewNodeCapacity; ++uIndex)
  {
    BVHNode& rNode = m_vctNodes[static_cast<size_t>(uIndex)];
    rNode.m_oFatBounds = core::math::AABB();
    rNode.m_oFilter = CollisionFilter::None();
    rNode.m_iParent = (uIndex + 1u < _uNewNodeCapacity)
                          ? static_cast<int32_t>(uIndex + 1u)
                          : m_iFreeList;
    rNode.m_iChild1 = kNullNode;
    rNode.m_iChild2 = kNullNode;
    rNode.m_iHeight = -1;
    rNode.m_uUserData = 0ull;
    rNode.m_uFlags = kBVHNodeFlagNone;
    rNode.m_uReserved = 0u;
  }

  m_iFreeList = static_cast<int32_t>(uOldCapacity);
}

void CDynamicBVH::InsertLeaf(int32_t _iLeafId)
{
  if (m_iRoot == kNullNode)
  {
    m_iRoot = _iLeafId;
    m_vctNodes[static_cast<size_t>(m_iRoot)].m_iParent = kNullNode;
    return;
  }

  const core::math::AABB oLeafBounds = m_vctNodes[static_cast<size_t>(_iLeafId)].m_oFatBounds;
  const int32_t iSibling = FindBestSibling(oLeafBounds);

  // AllocateNode may grow m_vctNodes; avoid holding references across this call.
  const int32_t iNewParent = AllocateNode();
  const int32_t iOldParent = m_vctNodes[static_cast<size_t>(iSibling)].m_iParent;

  BVHNode& rNewParent = m_vctNodes[static_cast<size_t>(iNewParent)];
  BVHNode& rSibling = m_vctNodes[static_cast<size_t>(iSibling)];
  BVHNode& rLeaf = m_vctNodes[static_cast<size_t>(_iLeafId)];

  rNewParent.m_iParent = iOldParent;
  rNewParent.m_oFatBounds = core::math::AABB::Merge(oLeafBounds, rSibling.m_oFatBounds);
  rNewParent.m_oFilter = CollisionFilter::Union(rLeaf.m_oFilter, rSibling.m_oFilter);
  rNewParent.m_iHeight = rSibling.m_iHeight + 1;
  rNewParent.m_iChild1 = iSibling;
  rNewParent.m_iChild2 = _iLeafId;

  rSibling.m_iParent = iNewParent;
  rLeaf.m_iParent = iNewParent;

  if (iOldParent != kNullNode)
  {
    BVHNode& rOldParent = m_vctNodes[static_cast<size_t>(iOldParent)];
    if (rOldParent.m_iChild1 == iSibling)
    {
      rOldParent.m_iChild1 = iNewParent;
    }
    else
    {
      rOldParent.m_iChild2 = iNewParent;
    }
  }
  else
  {
    m_iRoot = iNewParent;
  }

  RefitUpward(rLeaf.m_iParent);
}

void CDynamicBVH::RemoveLeaf(int32_t _iLeafId) noexcept
{
  if (_iLeafId == m_iRoot)
  {
    m_iRoot = kNullNode;
    return;
  }

  const int32_t iParent = m_vctNodes[static_cast<size_t>(_iLeafId)].m_iParent;
  const int32_t iGrandParent = m_vctNodes[static_cast<size_t>(iParent)].m_iParent;
  const int32_t iSibling = (m_vctNodes[static_cast<size_t>(iParent)].m_iChild1 == _iLeafId)
                               ? m_vctNodes[static_cast<size_t>(iParent)].m_iChild2
                               : m_vctNodes[static_cast<size_t>(iParent)].m_iChild1;

  if (iGrandParent != kNullNode)
  {
    BVHNode& rGrandParent = m_vctNodes[static_cast<size_t>(iGrandParent)];
    if (rGrandParent.m_iChild1 == iParent)
    {
      rGrandParent.m_iChild1 = iSibling;
    }
    else
    {
      rGrandParent.m_iChild2 = iSibling;
    }

    m_vctNodes[static_cast<size_t>(iSibling)].m_iParent = iGrandParent;
    FreeNode(iParent);
    RefitUpward(iGrandParent);
  }
  else
  {
    m_iRoot = iSibling;
    m_vctNodes[static_cast<size_t>(iSibling)].m_iParent = kNullNode;
    FreeNode(iParent);
  }

  m_vctNodes[static_cast<size_t>(_iLeafId)].m_iParent = kNullNode;
}

int32_t CDynamicBVH::FindBestSibling(const core::math::AABB& _oLeafBounds) const noexcept
{
  const float fLeafArea = _oLeafBounds.SurfaceArea();
  int32_t iBestSibling = m_iRoot;
  float fBestCost = core::math::AABB::Merge(
      m_vctNodes[static_cast<size_t>(m_iRoot)].m_oFatBounds, _oLeafBounds).SurfaceArea();

  struct SBranchEntry
  {
    int32_t m_iNodeId;
    float m_fInheritedCost;
  };

  SBranchEntry aoStack[kTraversalStackCapacity];
  int32_t iStackCount = 0;
  aoStack[iStackCount++] = { m_iRoot, 0.0f };

  while (iStackCount > 0)
  {
    const SBranchEntry oEntry = aoStack[--iStackCount];
    const BVHNode& rNode = m_vctNodes[static_cast<size_t>(oEntry.m_iNodeId)];

    const core::math::AABB oCombined = core::math::AABB::Merge(rNode.m_oFatBounds, _oLeafBounds);
    const float fDirectCost = oCombined.SurfaceArea();
    const float fTotalCost = fDirectCost + oEntry.m_fInheritedCost;

    if (fTotalCost < fBestCost)
    {
      fBestCost = fTotalCost;
      iBestSibling = oEntry.m_iNodeId;
    }

    if (rNode.IsLeaf())
    {
      continue;
    }

    const float fInheritedCost =
        oEntry.m_fInheritedCost + (fDirectCost - rNode.m_oFatBounds.SurfaceArea());
    const float fLowerBound = fLeafArea + fInheritedCost;

    if (fLowerBound < fBestCost)
    {
      const int32_t iChild1 = rNode.m_iChild1;
      const int32_t iChild2 = rNode.m_iChild2;
      const float fArea1 = core::math::AABB::Merge(
          m_vctNodes[static_cast<size_t>(iChild1)].m_oFatBounds, _oLeafBounds).SurfaceArea();
      const float fArea2 = core::math::AABB::Merge(
          m_vctNodes[static_cast<size_t>(iChild2)].m_oFatBounds, _oLeafBounds).SurfaceArea();

      if (iStackCount + 2 <= kTraversalStackCapacity)
      {
        if (fArea1 <= fArea2)
        {
          aoStack[iStackCount++] = { iChild2, fInheritedCost };
          aoStack[iStackCount++] = { iChild1, fInheritedCost };
        }
        else
        {
          aoStack[iStackCount++] = { iChild1, fInheritedCost };
          aoStack[iStackCount++] = { iChild2, fInheritedCost };
        }
      }
      else if (iStackCount < kTraversalStackCapacity)
      {
        aoStack[iStackCount++] = { (fArea1 <= fArea2) ? iChild1 : iChild2, fInheritedCost };
      }
    }
  }

  return iBestSibling;
}

int32_t CDynamicBVH::BalanceNode(int32_t _iNodeId) noexcept
{
  const int32_t iA = _iNodeId;
  BVHNode& rA = m_vctNodes[static_cast<size_t>(iA)];
  if (rA.IsLeaf() || rA.m_iHeight < 2)
  {
    return iA;
  }

  const int32_t iB = rA.m_iChild1;
  const int32_t iC = rA.m_iChild2;
  BVHNode& rB = m_vctNodes[static_cast<size_t>(iB)];
  BVHNode& rC = m_vctNodes[static_cast<size_t>(iC)];

  const int32_t iBalance = rC.m_iHeight - rB.m_iHeight;

  // Rotate C up.
  if (iBalance > 1)
  {
    const int32_t iF = rC.m_iChild1;
    const int32_t iG = rC.m_iChild2;
    BVHNode& rF = m_vctNodes[static_cast<size_t>(iF)];
    BVHNode& rG = m_vctNodes[static_cast<size_t>(iG)];

    rC.m_iChild1 = iA;
    rC.m_iParent = rA.m_iParent;
    rA.m_iParent = iC;

    if (rC.m_iParent != kNullNode)
    {
      BVHNode& rParent = m_vctNodes[static_cast<size_t>(rC.m_iParent)];
      if (rParent.m_iChild1 == iA)
      {
        rParent.m_iChild1 = iC;
      }
      else
      {
        rParent.m_iChild2 = iC;
      }
    }
    else
    {
      m_iRoot = iC;
    }

    if (rF.m_iHeight > rG.m_iHeight)
    {
      rC.m_iChild2 = iF;
      rA.m_iChild2 = iG;
      rG.m_iParent = iA;

      rA.m_oFatBounds = core::math::AABB::Merge(rB.m_oFatBounds, rG.m_oFatBounds);
      rA.m_oFilter = CollisionFilter::Union(rB.m_oFilter, rG.m_oFilter);
      rA.m_iHeight = 1 + MaxInt32(rB.m_iHeight, rG.m_iHeight);

      rC.m_oFatBounds = core::math::AABB::Merge(rA.m_oFatBounds, rF.m_oFatBounds);
      rC.m_oFilter = CollisionFilter::Union(rA.m_oFilter, rF.m_oFilter);
      rC.m_iHeight = 1 + MaxInt32(rA.m_iHeight, rF.m_iHeight);
    }
    else
    {
      rC.m_iChild2 = iG;
      rA.m_iChild2 = iF;
      rF.m_iParent = iA;

      rA.m_oFatBounds = core::math::AABB::Merge(rB.m_oFatBounds, rF.m_oFatBounds);
      rA.m_oFilter = CollisionFilter::Union(rB.m_oFilter, rF.m_oFilter);
      rA.m_iHeight = 1 + MaxInt32(rB.m_iHeight, rF.m_iHeight);

      rC.m_oFatBounds = core::math::AABB::Merge(rA.m_oFatBounds, rG.m_oFatBounds);
      rC.m_oFilter = CollisionFilter::Union(rA.m_oFilter, rG.m_oFilter);
      rC.m_iHeight = 1 + MaxInt32(rA.m_iHeight, rG.m_iHeight);
    }

    return iC;
  }

  // Rotate B up.
  if (iBalance < -1)
  {
    const int32_t iD = rB.m_iChild1;
    const int32_t iE = rB.m_iChild2;
    BVHNode& rD = m_vctNodes[static_cast<size_t>(iD)];
    BVHNode& rE = m_vctNodes[static_cast<size_t>(iE)];

    rB.m_iChild1 = iA;
    rB.m_iParent = rA.m_iParent;
    rA.m_iParent = iB;

    if (rB.m_iParent != kNullNode)
    {
      BVHNode& rParent = m_vctNodes[static_cast<size_t>(rB.m_iParent)];
      if (rParent.m_iChild1 == iA)
      {
        rParent.m_iChild1 = iB;
      }
      else
      {
        rParent.m_iChild2 = iB;
      }
    }
    else
    {
      m_iRoot = iB;
    }

    if (rD.m_iHeight > rE.m_iHeight)
    {
      rB.m_iChild2 = iD;
      rA.m_iChild1 = iE;
      rE.m_iParent = iA;

      rA.m_oFatBounds = core::math::AABB::Merge(rC.m_oFatBounds, rE.m_oFatBounds);
      rA.m_oFilter = CollisionFilter::Union(rC.m_oFilter, rE.m_oFilter);
      rA.m_iHeight = 1 + MaxInt32(rC.m_iHeight, rE.m_iHeight);

      rB.m_oFatBounds = core::math::AABB::Merge(rA.m_oFatBounds, rD.m_oFatBounds);
      rB.m_oFilter = CollisionFilter::Union(rA.m_oFilter, rD.m_oFilter);
      rB.m_iHeight = 1 + MaxInt32(rA.m_iHeight, rD.m_iHeight);
    }
    else
    {
      rB.m_iChild2 = iE;
      rA.m_iChild1 = iD;
      rD.m_iParent = iA;

      rA.m_oFatBounds = core::math::AABB::Merge(rC.m_oFatBounds, rD.m_oFatBounds);
      rA.m_oFilter = CollisionFilter::Union(rC.m_oFilter, rD.m_oFilter);
      rA.m_iHeight = 1 + MaxInt32(rC.m_iHeight, rD.m_iHeight);

      rB.m_oFatBounds = core::math::AABB::Merge(rA.m_oFatBounds, rE.m_oFatBounds);
      rB.m_oFilter = CollisionFilter::Union(rA.m_oFilter, rE.m_oFilter);
      rB.m_iHeight = 1 + MaxInt32(rA.m_iHeight, rE.m_iHeight);
    }

    return iB;
  }

  return iA;
}

void CDynamicBVH::RefitUpward(int32_t _iStartNodeId) noexcept
{
  int32_t iIndex = _iStartNodeId;
  while (iIndex != kNullNode)
  {
    iIndex = BalanceNode(iIndex);

    BVHNode& rNode = m_vctNodes[static_cast<size_t>(iIndex)];
    const BVHNode& rChild1 = m_vctNodes[static_cast<size_t>(rNode.m_iChild1)];
    const BVHNode& rChild2 = m_vctNodes[static_cast<size_t>(rNode.m_iChild2)];

    rNode.m_iHeight = 1 + MaxInt32(rChild1.m_iHeight, rChild2.m_iHeight);
    rNode.m_oFatBounds = core::math::AABB::Merge(rChild1.m_oFatBounds, rChild2.m_oFatBounds);
    rNode.m_oFilter = CollisionFilter::Union(rChild1.m_oFilter, rChild2.m_oFilter);

    iIndex = rNode.m_iParent;
  }
}

void CDynamicBVH::RefitFiltersUpward(int32_t _iStartNodeId) noexcept
{
  int32_t iIndex = _iStartNodeId;
  while (iIndex != kNullNode)
  {
    BVHNode& rNode = m_vctNodes[static_cast<size_t>(iIndex)];
    const BVHNode& rChild1 = m_vctNodes[static_cast<size_t>(rNode.m_iChild1)];
    const BVHNode& rChild2 = m_vctNodes[static_cast<size_t>(rNode.m_iChild2)];

    const CollisionFilter oNewFilter = CollisionFilter::Union(rChild1.m_oFilter, rChild2.m_oFilter);
    if (rNode.m_oFilter == oNewFilter)
    {
      break;
    }

    rNode.m_oFilter = oNewFilter;
    iIndex = rNode.m_iParent;
  }
}

core::math::AABB CDynamicBVH::MakeFatAABB(
    const core::math::AABB& _oTightBounds,
    const core::math::Vec3& _v3Displacement) const noexcept
{
  const float fMargin = (m_oConfig.m_fFatMargin > 0.0f) ? m_oConfig.m_fFatMargin : 0.0f;
  const core::math::Vec3 v3Margin(fMargin, fMargin, fMargin);

  core::math::AABB oFatBounds(_oTightBounds.m_v3Min - v3Margin, _oTightBounds.m_v3Max + v3Margin);

  const float fMult =
      (m_oConfig.m_fDisplacementMultiplier > 0.0f) ? m_oConfig.m_fDisplacementMultiplier : 0.0f;
  const core::math::Vec3 v3Predict = _v3Displacement * fMult;

  if (v3Predict.m_fX < 0.0f)
  {
    oFatBounds.m_v3Min.m_fX += v3Predict.m_fX;
  }
  else
  {
    oFatBounds.m_v3Max.m_fX += v3Predict.m_fX;
  }

  if (v3Predict.m_fY < 0.0f)
  {
    oFatBounds.m_v3Min.m_fY += v3Predict.m_fY;
  }
  else
  {
    oFatBounds.m_v3Max.m_fY += v3Predict.m_fY;
  }

  if (v3Predict.m_fZ < 0.0f)
  {
    oFatBounds.m_v3Min.m_fZ += v3Predict.m_fZ;
  }
  else
  {
    oFatBounds.m_v3Max.m_fZ += v3Predict.m_fZ;
  }

  return oFatBounds;
}

} // namespace physics
