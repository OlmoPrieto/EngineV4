#include "scene/Transform.h"

#include "core/jobs/JobSystem.h"
#include "ecs/SparseSet.h"

#include <atomic>

namespace scene
{

namespace
{

// Unlinks any dead or transform-less direct children from _rParent's intrusive child list.
void SanitizeDirectChildren(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hParent,
    Transform& _rParent) noexcept
{
  ecs::Entity hPrevValid = ecs::Entity::Invalid();
  ecs::Entity hCursor = _rParent.m_hFirstChild;
  uint32_t uSteps = 0u;
  const uint32_t uMaxSteps = _rRegistry.EntitySlotCapacity() + 1u;

  while (hCursor.IsValid() && uSteps < uMaxSteps)
  {
    ++uSteps;
    Transform* pChild = _rRegistry.TryGet<Transform>(hCursor);
    if (pChild == nullptr || pChild->m_hParent != _hParent)
    {
      if (hPrevValid.IsValid())
      {
        Transform* pPrev = _rRegistry.TryGet<Transform>(hPrevValid);
        if (pPrev != nullptr)
        {
          pPrev->m_hNextSibling = ecs::Entity::Invalid();
        }
      }
      else
      {
        _rParent.m_hFirstChild = ecs::Entity::Invalid();
      }
      break;
    }

    const ecs::Entity hNext = pChild->m_hNextSibling;
    pChild->m_hPrevSibling = hPrevValid;
    if (!hPrevValid.IsValid())
    {
      _rParent.m_hFirstChild = hCursor;
    }

    hPrevValid = hCursor;
    hCursor = hNext;
  }
}

// Iteratively recalculates m_uDepth across a rebuilt subtree starting at _uRootDepth,
// marking ETransformDirtyFlags::World only on nodes whose depth actually changed.
void RecalculateSubtreeDepthOnRepair(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hSubtreeRoot,
    uint16_t _uRootDepth) noexcept
{
  Transform* pRoot = _rRegistry.TryGet<Transform>(_hSubtreeRoot);
  if (pRoot == nullptr)
  {
    return;
  }

  if (pRoot->m_uDepth != _uRootDepth)
  {
    pRoot->m_uDepth = _uRootDepth;
    pRoot->m_uDirtyFlags |= ETransformDirtyFlags::World;
  }

  if (!pRoot->m_hFirstChild.IsValid())
  {
    return;
  }

  ecs::Entity hCurrent = pRoot->m_hFirstChild;
  uint16_t uCurrentDepth = static_cast<uint16_t>(_uRootDepth + 1u);
  uint32_t uSteps = 0u;
  const uint32_t uMaxSteps = (_rRegistry.AliveCount() + 1u) * 2u;

  while (hCurrent.IsValid() && uSteps < uMaxSteps)
  {
    ++uSteps;
    Transform* pCurrent = _rRegistry.TryGet<Transform>(hCurrent);
    if (pCurrent == nullptr)
    {
      return;
    }

    if (pCurrent->m_uDepth != uCurrentDepth)
    {
      pCurrent->m_uDepth = uCurrentDepth;
      pCurrent->m_uDirtyFlags |= ETransformDirtyFlags::World;
    }

    if (pCurrent->m_hFirstChild.IsValid())
    {
      hCurrent = pCurrent->m_hFirstChild;
      uCurrentDepth = static_cast<uint16_t>(uCurrentDepth + 1u);
      continue;
    }

    for (;;)
    {
      if (pCurrent->m_hNextSibling.IsValid())
      {
        hCurrent = pCurrent->m_hNextSibling;
        break;
      }

      hCurrent = pCurrent->m_hParent;
      if (!hCurrent.IsValid() || hCurrent == _hSubtreeRoot)
      {
        return;
      }

      uCurrentDepth = static_cast<uint16_t>(uCurrentDepth - 1u);
      pCurrent = _rRegistry.TryGet<Transform>(hCurrent);
      if (pCurrent == nullptr)
      {
        return;
      }
    }
  }
}

[[nodiscard]] core::math::Mat4 ComputeEffectiveLocalMatrix(const Transform& _rTransform) noexcept
{
  if (_rTransform.IsLocalDirty())
  {
    return core::math::Mat4::TRS(
        _rTransform.m_v3LocalPosition,
        _rTransform.m_qLocalRotation,
        _rTransform.m_v3LocalScale);
  }
  return _rTransform.m_m4LocalMatrix;
}

// Evaluates the up-to-date world matrix of _hEntity on demand (even prior to UpdateWorldTransforms).
[[nodiscard]] core::math::Mat4 ComputeImmediateWorldMatrix(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity) noexcept
{
  const Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return core::math::Mat4::Identity();
  }

  core::math::Mat4 m4World = ComputeEffectiveLocalMatrix(*pTransform);
  ecs::Entity hParent = pTransform->m_hParent;
  uint32_t uSteps = 0u;
  const uint32_t uMaxSteps = _rRegistry.AliveCount() + 1u;

  while (hParent.IsValid() && uSteps < uMaxSteps)
  {
    ++uSteps;
    const Transform* pParent = _rRegistry.TryGet<Transform>(hParent);
    if (pParent == nullptr)
    {
      break;
    }
    m4World = ComputeEffectiveLocalMatrix(*pParent) * m4World;
    hParent = pParent->m_hParent;
  }

  return m4World;
}

// Pass 1 (orphan/link/depth repair) + Pass 2 (O(N + D) counting sort by m_uDepth).
// Returns the number of depth buckets (maxDepth + 1).
[[nodiscard]] uint32_t PrepareDepthBuckets(
    ecs::CRegistry& _rRegistry,
    ecs::CSparseSet<Transform>& _rPool,
    std::vector<uint32_t>& _rvctDepthCounts,
    std::vector<uint32_t>& _rvctDepthOffsets,
    std::vector<uint32_t>& _rvctDepthWriteCursors,
    std::vector<uint32_t>& _rvctSortedDenseIndices,
    std::vector<uint8_t>& _rvctWorldUpdatedThisPass,
    uint16_t& _ruOutMaxDepth)
{
  const uint32_t uCount = _rPool.Size();
  const ecs::Entity* pEntities = _rPool.DenseEntities();
  Transform* pTransforms = _rPool.DenseData();

  // Pass 1: Detect orphaned transforms, broken intrusive sibling links (e.g. direct
  // CRegistry::DestroyEntity on a middle child), or stale depths, and repair in O(N) if needed.
  bool bNeedsHierarchyRepair = false;
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    Transform& rTr = pTransforms[uIdx];
    const uint32_t uParentDenseIdx =
        rTr.m_hParent.IsValid() ? _rPool.GetDenseIndex(rTr.m_hParent) : ecs::kInvalidDenseIndex;

    if (rTr.m_hParent.IsValid() && uParentDenseIdx == ecs::kInvalidDenseIndex)
    {
      rTr.m_hParent = ecs::Entity::Invalid();
      rTr.m_hPrevSibling = ecs::Entity::Invalid();
      rTr.m_hNextSibling = ecs::Entity::Invalid();
      rTr.m_uDirtyFlags |= ETransformDirtyFlags::World;
      bNeedsHierarchyRepair = true;
      continue;
    }

    const bool bDeadFirstChild =
        rTr.m_hFirstChild.IsValid() &&
        (_rPool.GetDenseIndex(rTr.m_hFirstChild) == ecs::kInvalidDenseIndex);
    const bool bDeadNextSibling =
        rTr.m_hNextSibling.IsValid() &&
        (_rPool.GetDenseIndex(rTr.m_hNextSibling) == ecs::kInvalidDenseIndex);
    const bool bDeadPrevSibling =
        rTr.m_hPrevSibling.IsValid() &&
        (_rPool.GetDenseIndex(rTr.m_hPrevSibling) == ecs::kInvalidDenseIndex);
    const bool bDepthMismatch =
        (uParentDenseIdx != ecs::kInvalidDenseIndex)
            ? (rTr.m_uDepth != static_cast<uint16_t>(pTransforms[uParentDenseIdx].m_uDepth + 1u))
            : (rTr.m_uDepth != 0u);

    if (bDeadFirstChild || bDeadNextSibling || bDeadPrevSibling || bDepthMismatch)
    {
      bNeedsHierarchyRepair = true;
    }
  }

  if (bNeedsHierarchyRepair)
  {
    // Rebuild intrusive child/sibling lists deterministically from authoritative m_hParent links.
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      pTransforms[uIdx].m_hFirstChild = ecs::Entity::Invalid();
      pTransforms[uIdx].m_hPrevSibling = ecs::Entity::Invalid();
      pTransforms[uIdx].m_hNextSibling = ecs::Entity::Invalid();
    }

    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      Transform& rTr = pTransforms[uIdx];
      if (!rTr.m_hParent.IsValid())
      {
        continue;
      }

      const uint32_t uParentDenseIdx = _rPool.GetDenseIndex(rTr.m_hParent);
      if (uParentDenseIdx == ecs::kInvalidDenseIndex)
      {
        continue;
      }

      Transform& rParent = pTransforms[uParentDenseIdx];
      const ecs::Entity hChild = pEntities[uIdx];
      const ecs::Entity hOldFirst = rParent.m_hFirstChild;

      rTr.m_hPrevSibling = ecs::Entity::Invalid();
      rTr.m_hNextSibling = hOldFirst;
      if (hOldFirst.IsValid())
      {
        const uint32_t uOldFirstDenseIdx = _rPool.GetDenseIndex(hOldFirst);
        if (uOldFirstDenseIdx != ecs::kInvalidDenseIndex)
        {
          pTransforms[uOldFirstDenseIdx].m_hPrevSibling = hChild;
        }
      }
      rParent.m_hFirstChild = hChild;
    }

    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      if (!pTransforms[uIdx].m_hParent.IsValid())
      {
        RecalculateSubtreeDepthOnRepair(_rRegistry, pEntities[uIdx], 0u);
      }
    }
  }

  uint16_t uMaxDepth = 0u;
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    if (pTransforms[uIdx].m_uDepth > uMaxDepth)
    {
      uMaxDepth = pTransforms[uIdx].m_uDepth;
    }
  }
  _ruOutMaxDepth = uMaxDepth;

  // Pass 2: O(N + D) counting sort by m_uDepth into preallocated scratch buffers.
  const uint32_t uBucketCount = static_cast<uint32_t>(uMaxDepth) + 1u;
  _rvctDepthCounts.assign(uBucketCount, 0u);
  _rvctDepthOffsets.resize(uBucketCount);
  _rvctDepthWriteCursors.resize(uBucketCount);
  _rvctSortedDenseIndices.resize(uCount);
  _rvctWorldUpdatedThisPass.assign(uCount, 0u);

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    ++_rvctDepthCounts[pTransforms[uIdx].m_uDepth];
  }

  uint32_t uRunningOffset = 0u;
  for (uint32_t uDepth = 0u; uDepth < uBucketCount; ++uDepth)
  {
    _rvctDepthOffsets[uDepth] = uRunningOffset;
    _rvctDepthWriteCursors[uDepth] = uRunningOffset;
    uRunningOffset += _rvctDepthCounts[uDepth];
  }

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    const uint16_t uDepth = pTransforms[uIdx].m_uDepth;
    const uint32_t uDst = _rvctDepthWriteCursors[uDepth]++;
    _rvctSortedDenseIndices[uDst] = uIdx;
  }

  return uBucketCount;
}

inline void EvaluateTransformRange(
    const ecs::CSparseSet<Transform>& _rPool,
    Transform* _pTransforms,
    const uint32_t* _pSortedDenseIndices,
    uint8_t* _pWorldUpdatedThisPass,
    uint32_t _uSortedBegin,
    uint32_t _uSortedEnd,
    uint32_t& _ruOutLocalCount,
    uint32_t& _ruOutWorldCount) noexcept
{
  uint32_t uLocalCount = 0u;
  uint32_t uWorldCount = 0u;

  for (uint32_t uSortedIdx = _uSortedBegin; uSortedIdx < _uSortedEnd; ++uSortedIdx)
  {
    const uint32_t uDenseIdx = _pSortedDenseIndices[uSortedIdx];
    Transform& rTr = _pTransforms[uDenseIdx];

    const bool bLocalDirty = rTr.IsLocalDirty();
    if (bLocalDirty)
    {
      rTr.m_m4LocalMatrix = core::math::Mat4::TRS(
          rTr.m_v3LocalPosition,
          rTr.m_qLocalRotation,
          rTr.m_v3LocalScale);
      ++uLocalCount;
    }

    const uint32_t uParentDenseIdx =
        rTr.m_hParent.IsValid() ? _rPool.GetDenseIndex(rTr.m_hParent) : ecs::kInvalidDenseIndex;
    const bool bParentUpdated =
        (uParentDenseIdx != ecs::kInvalidDenseIndex) &&
        (_pWorldUpdatedThisPass[uParentDenseIdx] != 0u);

    if (bLocalDirty || rTr.IsWorldDirty() || bParentUpdated)
    {
      if (uParentDenseIdx != ecs::kInvalidDenseIndex)
      {
        rTr.m_m4WorldMatrix = _pTransforms[uParentDenseIdx].m_m4WorldMatrix * rTr.m_m4LocalMatrix;
      }
      else
      {
        rTr.m_m4WorldMatrix = rTr.m_m4LocalMatrix;
      }

      _pWorldUpdatedThisPass[uDenseIdx] = 1u;
      ++uWorldCount;
    }

    rTr.m_uDirtyFlags = ToDirtyMask(ETransformDirtyFlags::None);
  }

  _ruOutLocalCount = uLocalCount;
  _ruOutWorldCount = uWorldCount;
}

} // namespace

core::math::Vec3 Transform::WorldPosition() const noexcept
{
  return m_m4WorldMatrix.Column(3u).XYZ();
}

core::math::Vec3 Transform::WorldRight() const noexcept
{
  return m_m4WorldMatrix.Column(0u).XYZ().Normalize();
}

core::math::Vec3 Transform::WorldUp() const noexcept
{
  return m_m4WorldMatrix.Column(1u).XYZ().Normalize();
}

core::math::Vec3 Transform::WorldForward() const noexcept
{
  return (-m_m4WorldMatrix.Column(2u).XYZ()).Normalize();
}

void CTransformHierarchy::SetLocalPosition(
    Transform& _rTransform,
    const core::math::Vec3& _v3Position) noexcept
{
  _rTransform.m_v3LocalPosition = _v3Position;
  _rTransform.m_uDirtyFlags |= ETransformDirtyFlags::All;
}

bool CTransformHierarchy::SetLocalPosition(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Vec3& _v3Position) noexcept
{
  Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }
  SetLocalPosition(*pTransform, _v3Position);
  return true;
}

void CTransformHierarchy::SetLocalRotation(
    Transform& _rTransform,
    const core::math::Quat& _qRotation) noexcept
{
  _rTransform.m_qLocalRotation = _qRotation.Normalize();
  _rTransform.m_uDirtyFlags |= ETransformDirtyFlags::All;
}

bool CTransformHierarchy::SetLocalRotation(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Quat& _qRotation) noexcept
{
  Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }
  SetLocalRotation(*pTransform, _qRotation);
  return true;
}

void CTransformHierarchy::SetLocalScale(
    Transform& _rTransform,
    const core::math::Vec3& _v3Scale) noexcept
{
  _rTransform.m_v3LocalScale = _v3Scale;
  _rTransform.m_uDirtyFlags |= ETransformDirtyFlags::All;
}

bool CTransformHierarchy::SetLocalScale(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Vec3& _v3Scale) noexcept
{
  Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }
  SetLocalScale(*pTransform, _v3Scale);
  return true;
}

void CTransformHierarchy::SetLocalTRS(
    Transform& _rTransform,
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation,
    const core::math::Vec3& _v3Scale) noexcept
{
  _rTransform.m_v3LocalPosition = _v3Position;
  _rTransform.m_qLocalRotation = _qRotation.Normalize();
  _rTransform.m_v3LocalScale = _v3Scale;
  _rTransform.m_uDirtyFlags |= ETransformDirtyFlags::All;
}

bool CTransformHierarchy::SetLocalTRS(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation,
    const core::math::Vec3& _v3Scale) noexcept
{
  Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }
  SetLocalTRS(*pTransform, _v3Position, _qRotation, _v3Scale);
  return true;
}

void CTransformHierarchy::TranslateLocal(
    Transform& _rTransform,
    const core::math::Vec3& _v3Delta) noexcept
{
  _rTransform.m_v3LocalPosition += _v3Delta;
  _rTransform.m_uDirtyFlags |= ETransformDirtyFlags::All;
}

bool CTransformHierarchy::TranslateLocal(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Vec3& _v3Delta) noexcept
{
  Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }
  TranslateLocal(*pTransform, _v3Delta);
  return true;
}

void CTransformHierarchy::RotateLocal(
    Transform& _rTransform,
    const core::math::Quat& _qDeltaRotation) noexcept
{
  _rTransform.m_qLocalRotation = (_qDeltaRotation * _rTransform.m_qLocalRotation).Normalize();
  _rTransform.m_uDirtyFlags |= ETransformDirtyFlags::All;
}

bool CTransformHierarchy::RotateLocal(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Quat& _qDeltaRotation) noexcept
{
  Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }
  RotateLocal(*pTransform, _qDeltaRotation);
  return true;
}

void CTransformHierarchy::MarkDirty(
    Transform& _rTransform,
    ETransformDirtyFlags _eFlags) noexcept
{
  _rTransform.m_uDirtyFlags |= _eFlags;
}

bool CTransformHierarchy::MarkDirty(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    ETransformDirtyFlags _eFlags) noexcept
{
  Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }
  MarkDirty(*pTransform, _eFlags);
  return true;
}

void CTransformHierarchy::UnlinkFromParentInternal(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hChild,
    Transform& _rChildTransform) noexcept
{
  const ecs::Entity hOldParent = _rChildTransform.m_hParent;
  const ecs::Entity hPrev = _rChildTransform.m_hPrevSibling;
  const ecs::Entity hNext = _rChildTransform.m_hNextSibling;

  if (hPrev.IsValid())
  {
    Transform* pPrev = _rRegistry.TryGet<Transform>(hPrev);
    if (pPrev != nullptr)
    {
      pPrev->m_hNextSibling = hNext;
    }
  }
  else if (hOldParent.IsValid())
  {
    Transform* pOldParent = _rRegistry.TryGet<Transform>(hOldParent);
    if (pOldParent != nullptr && pOldParent->m_hFirstChild == _hChild)
    {
      pOldParent->m_hFirstChild = hNext;
    }
  }

  if (hNext.IsValid())
  {
    Transform* pNext = _rRegistry.TryGet<Transform>(hNext);
    if (pNext != nullptr)
    {
      pNext->m_hPrevSibling = hPrev;
    }
  }

  _rChildTransform.m_hParent = ecs::Entity::Invalid();
  _rChildTransform.m_hPrevSibling = ecs::Entity::Invalid();
  _rChildTransform.m_hNextSibling = ecs::Entity::Invalid();
}

bool CTransformHierarchy::IsAncestorOf(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hCandidateAncestor,
    ecs::Entity _hEntity) noexcept
{
  if (!_hCandidateAncestor.IsValid() || !_hEntity.IsValid() || _hCandidateAncestor == _hEntity)
  {
    return false;
  }

  const Transform* pStart = _rRegistry.TryGet<Transform>(_hEntity);
  if (pStart == nullptr || !_rRegistry.Has<Transform>(_hCandidateAncestor))
  {
    return false;
  }

  ecs::Entity hCursor = pStart->m_hParent;
  uint32_t uSteps = 0u;
  const uint32_t uMaxSteps = _rRegistry.AliveCount() + 1u;

  while (hCursor.IsValid() && uSteps < uMaxSteps)
  {
    ++uSteps;
    if (hCursor == _hCandidateAncestor)
    {
      return true;
    }

    const Transform* pCursor = _rRegistry.TryGet<Transform>(hCursor);
    if (pCursor == nullptr)
    {
      return false;
    }
    hCursor = pCursor->m_hParent;
  }

  return false;
}

void CTransformHierarchy::RecalculateSubtreeDepth(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hSubtreeRoot,
    uint16_t _uRootDepth) noexcept
{
  Transform* pRoot = _rRegistry.TryGet<Transform>(_hSubtreeRoot);
  if (pRoot == nullptr)
  {
    return;
  }

  pRoot->m_uDepth = _uRootDepth;
  pRoot->m_uDirtyFlags |= ETransformDirtyFlags::World;
  SanitizeDirectChildren(_rRegistry, _hSubtreeRoot, *pRoot);

  if (!pRoot->m_hFirstChild.IsValid())
  {
    return;
  }

  ecs::Entity hCurrent = pRoot->m_hFirstChild;
  uint16_t uCurrentDepth = static_cast<uint16_t>(_uRootDepth + 1u);
  uint32_t uSteps = 0u;
  const uint32_t uMaxSteps = (_rRegistry.AliveCount() + 1u) * 2u;

  while (hCurrent.IsValid() && uSteps < uMaxSteps)
  {
    ++uSteps;
    Transform* pCurrent = _rRegistry.TryGet<Transform>(hCurrent);
    if (pCurrent == nullptr)
    {
      return;
    }

    pCurrent->m_uDepth = uCurrentDepth;
    pCurrent->m_uDirtyFlags |= ETransformDirtyFlags::World;
    SanitizeDirectChildren(_rRegistry, hCurrent, *pCurrent);

    if (pCurrent->m_hFirstChild.IsValid())
    {
      hCurrent = pCurrent->m_hFirstChild;
      uCurrentDepth = static_cast<uint16_t>(uCurrentDepth + 1u);
      continue;
    }

    for (;;)
    {
      if (pCurrent->m_hNextSibling.IsValid())
      {
        hCurrent = pCurrent->m_hNextSibling;
        break;
      }

      hCurrent = pCurrent->m_hParent;
      if (!hCurrent.IsValid() || hCurrent == _hSubtreeRoot)
      {
        return;
      }

      uCurrentDepth = static_cast<uint16_t>(uCurrentDepth - 1u);
      pCurrent = _rRegistry.TryGet<Transform>(hCurrent);
      if (pCurrent == nullptr)
      {
        return;
      }
    }
  }
}

bool CTransformHierarchy::DetachFromParent(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hChild,
    bool _bKeepWorldPosition) noexcept
{
  Transform* pChild = _rRegistry.TryGet<Transform>(_hChild);
  if (pChild == nullptr)
  {
    return false;
  }

  core::math::Vec3 v3PreservedWorldPos = core::math::Vec3::Zero();
  if (_bKeepWorldPosition)
  {
    v3PreservedWorldPos = ComputeImmediateWorldMatrix(_rRegistry, _hChild).Column(3u).XYZ();
  }

  UnlinkFromParentInternal(_rRegistry, _hChild, *pChild);

  if (_bKeepWorldPosition)
  {
    pChild->m_v3LocalPosition = v3PreservedWorldPos;
    pChild->m_uDirtyFlags |= ETransformDirtyFlags::Local;
  }

  RecalculateSubtreeDepth(_rRegistry, _hChild, 0u);
  return true;
}

bool CTransformHierarchy::SetParent(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hChild,
    ecs::Entity _hNewParent,
    bool _bKeepWorldPosition) noexcept
{
  if (!_hNewParent.IsValid())
  {
    return DetachFromParent(_rRegistry, _hChild, _bKeepWorldPosition);
  }

  if (_hChild == _hNewParent)
  {
    return false;
  }

  Transform* pChild = _rRegistry.TryGet<Transform>(_hChild);
  Transform* pNewParent = _rRegistry.TryGet<Transform>(_hNewParent);
  if (pChild == nullptr || pNewParent == nullptr)
  {
    return false;
  }

  if (IsAncestorOf(_rRegistry, _hChild, _hNewParent))
  {
    return false;
  }

  if (pChild->m_hParent == _hNewParent)
  {
    return true;
  }

  core::math::Vec3 v3PreservedLocalPos = pChild->m_v3LocalPosition;
  if (_bKeepWorldPosition)
  {
    const core::math::Vec3 v3ChildWorldPos =
        ComputeImmediateWorldMatrix(_rRegistry, _hChild).Column(3u).XYZ();
    const core::math::Mat4 m4ParentWorld = ComputeImmediateWorldMatrix(_rRegistry, _hNewParent);
    core::math::Mat4 m4ParentInv = core::math::Mat4::Identity();
    if (m4ParentWorld.TryInverse(m4ParentInv))
    {
      v3PreservedLocalPos = m4ParentInv.TransformPoint(v3ChildWorldPos);
    }
    else
    {
      v3PreservedLocalPos = v3ChildWorldPos - m4ParentWorld.Column(3u).XYZ();
    }
  }

  UnlinkFromParentInternal(_rRegistry, _hChild, *pChild);

  // Re-fetch pointers cleanly (dense pool was not structurally modified, only fields mutated).
  pChild = _rRegistry.TryGet<Transform>(_hChild);
  pNewParent = _rRegistry.TryGet<Transform>(_hNewParent);
  SanitizeDirectChildren(_rRegistry, _hNewParent, *pNewParent);

  const ecs::Entity hOldFirstChild = pNewParent->m_hFirstChild;
  pChild->m_hParent = _hNewParent;
  pChild->m_hPrevSibling = ecs::Entity::Invalid();
  pChild->m_hNextSibling = hOldFirstChild;

  if (hOldFirstChild.IsValid())
  {
    Transform* pOldFirst = _rRegistry.TryGet<Transform>(hOldFirstChild);
    if (pOldFirst != nullptr)
    {
      pOldFirst->m_hPrevSibling = _hChild;
    }
  }

  pNewParent->m_hFirstChild = _hChild;

  if (_bKeepWorldPosition)
  {
    pChild->m_v3LocalPosition = v3PreservedLocalPos;
    pChild->m_uDirtyFlags |= ETransformDirtyFlags::Local;
  }

  const uint16_t uNewChildDepth = static_cast<uint16_t>(pNewParent->m_uDepth + 1u);
  RecalculateSubtreeDepth(_rRegistry, _hChild, uNewChildDepth);
  return true;
}

void CTransformHierarchy::Reserve(uint32_t _uCapacity, uint32_t _uMaxDepth)
{
  const uint32_t uBucketCapacity = _uMaxDepth + 1u;
  m_vctDepthCounts.reserve(uBucketCapacity);
  m_vctDepthOffsets.reserve(uBucketCapacity);
  m_vctDepthWriteCursors.reserve(uBucketCapacity);
  m_vctSortedDenseIndices.reserve(_uCapacity);
  m_vctWorldUpdatedThisPass.reserve(_uCapacity);
}

void CTransformHierarchy::UpdateWorldTransforms(ecs::CRegistry& _rRegistry)
{
  m_uLastLocalRecomputeCount = 0u;
  m_uLastWorldRecomputeCount = 0u;
  m_uLastMaxDepth = 0u;

  ecs::CSparseSet<Transform>* pPool = _rRegistry.TryGetPool<Transform>();
  if (pPool == nullptr || pPool->IsEmpty())
  {
    return;
  }

  (void)PrepareDepthBuckets(
      _rRegistry,
      *pPool,
      m_vctDepthCounts,
      m_vctDepthOffsets,
      m_vctDepthWriteCursors,
      m_vctSortedDenseIndices,
      m_vctWorldUpdatedThisPass,
      m_uLastMaxDepth);

  // Pass 3: Top-down matrix evaluation and dirty-flag propagation from depth 0 .. uMaxDepth.
  EvaluateTransformRange(
      *pPool,
      pPool->DenseData(),
      m_vctSortedDenseIndices.data(),
      m_vctWorldUpdatedThisPass.data(),
      0u,
      pPool->Size(),
      m_uLastLocalRecomputeCount,
      m_uLastWorldRecomputeCount);
}

void CTransformHierarchy::UpdateWorldTransforms(
    ecs::CRegistry& _rRegistry,
    core::jobs::CJobSystem& _rJobSystem,
    uint32_t _uBatchSize)
{
  if (!_rJobSystem.IsInitialized() || _rJobSystem.IsSingleThreaded())
  {
    UpdateWorldTransforms(_rRegistry);
    return;
  }

  m_uLastLocalRecomputeCount = 0u;
  m_uLastWorldRecomputeCount = 0u;
  m_uLastMaxDepth = 0u;

  ecs::CSparseSet<Transform>* pPool = _rRegistry.TryGetPool<Transform>();
  if (pPool == nullptr || pPool->IsEmpty())
  {
    return;
  }

  const uint32_t uBucketCount = PrepareDepthBuckets(
      _rRegistry,
      *pPool,
      m_vctDepthCounts,
      m_vctDepthOffsets,
      m_vctDepthWriteCursors,
      m_vctSortedDenseIndices,
      m_vctWorldUpdatedThisPass,
      m_uLastMaxDepth);

  const uint32_t uEffectiveBatch = (_uBatchSize == 0u) ? 1u : _uBatchSize;
  Transform* pTransforms = pPool->DenseData();
  const uint32_t* pSortedIndices = m_vctSortedDenseIndices.data();
  uint8_t* pWorldUpdated = m_vctWorldUpdatedThisPass.data();

  // Pass 3: Dispatch one ParallelFor barrier per depth level (0 .. maxDepth).
  // Every node at depth D reads only finalized parent matrices from depth D - 1 and writes
  // exclusively to its own Transform and m_vctWorldUpdatedThisPass entry.
  for (uint32_t uDepth = 0u; uDepth < uBucketCount; ++uDepth)
  {
    const uint32_t uLevelOffset = m_vctDepthOffsets[uDepth];
    const uint32_t uLevelCount = m_vctDepthCounts[uDepth];
    if (uLevelCount == 0u)
    {
      continue;
    }

    if (uLevelCount <= uEffectiveBatch)
    {
      uint32_t uLocalCount = 0u;
      uint32_t uWorldCount = 0u;
      EvaluateTransformRange(
          *pPool,
          pTransforms,
          pSortedIndices,
          pWorldUpdated,
          uLevelOffset,
          uLevelOffset + uLevelCount,
          uLocalCount,
          uWorldCount);
      m_uLastLocalRecomputeCount += uLocalCount;
      m_uLastWorldRecomputeCount += uWorldCount;
      continue;
    }

    std::atomic<uint32_t> oLevelLocalCount{0u};
    std::atomic<uint32_t> oLevelWorldCount{0u};

    _rJobSystem.ParallelFor(
        uLevelCount,
        uEffectiveBatch,
        [pPool,
         pTransforms,
         pSortedIndices,
         pWorldUpdated,
         uLevelOffset,
         &oLevelLocalCount,
         &oLevelWorldCount](uint32_t _uBegin, uint32_t _uEnd) noexcept
        {
          uint32_t uLocalCount = 0u;
          uint32_t uWorldCount = 0u;
          EvaluateTransformRange(
              *pPool,
              pTransforms,
              pSortedIndices,
              pWorldUpdated,
              uLevelOffset + _uBegin,
              uLevelOffset + _uEnd,
              uLocalCount,
              uWorldCount);

          if (uLocalCount > 0u)
          {
            oLevelLocalCount.fetch_add(uLocalCount, std::memory_order_relaxed);
          }
          if (uWorldCount > 0u)
          {
            oLevelWorldCount.fetch_add(uWorldCount, std::memory_order_relaxed);
          }
        });

    m_uLastLocalRecomputeCount += oLevelLocalCount.load(std::memory_order_relaxed);
    m_uLastWorldRecomputeCount += oLevelWorldCount.load(std::memory_order_relaxed);
  }
}

uint32_t CTransformHierarchy::LastLocalRecomputeCount() const noexcept
{
  return m_uLastLocalRecomputeCount;
}

uint32_t CTransformHierarchy::LastWorldRecomputeCount() const noexcept
{
  return m_uLastWorldRecomputeCount;
}

uint16_t CTransformHierarchy::LastMaxDepth() const noexcept
{
  return m_uLastMaxDepth;
}

} // namespace scene
