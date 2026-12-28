#include "assets/SkeletonAsset.h"

#include "core/math/MathCommon.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace assets
{

namespace
{

[[nodiscard]] bool IsFiniteMat4(const core::math::Mat4& _m4Matrix) noexcept
{
  const float* pData = _m4Matrix.Data();
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    if (!std::isfinite(pData[uIdx]))
    {
      return false;
    }
  }
  return true;
}

} // namespace

core::math::Mat4 JointTransform::ToMat4() const noexcept
{
  return core::math::Mat4::TRS(m_v3Translation, m_qRotation, m_v3Scale);
}

bool JointTransform::IsValid() const noexcept
{
  return std::isfinite(m_qRotation.m_fX) &&
         std::isfinite(m_qRotation.m_fY) &&
         std::isfinite(m_qRotation.m_fZ) &&
         std::isfinite(m_qRotation.m_fW) &&
         std::isfinite(m_v3Translation.m_fX) &&
         std::isfinite(m_v3Translation.m_fY) &&
         std::isfinite(m_v3Translation.m_fZ) &&
         std::isfinite(m_v3Scale.m_fX) &&
         std::isfinite(m_v3Scale.m_fY) &&
         std::isfinite(m_v3Scale.m_fZ);
}

bool SkeletonAsset::IsEmpty() const noexcept
{
  return m_vctParentIndices.empty();
}

uint32_t SkeletonAsset::JointCount() const noexcept
{
  return static_cast<uint32_t>(m_vctParentIndices.size());
}

bool SkeletonAsset::HasValidTopologicalOrder() const noexcept
{
  const size_t uCount = m_vctParentIndices.size();
  if (uCount == 0u)
  {
    return m_vctTopologicalOrder.empty();
  }

  if (m_vctTopologicalOrder.size() != uCount)
  {
    return false;
  }

  constexpr uint32_t kUnvisited = std::numeric_limits<uint32_t>::max();
  if (uCount <= static_cast<size_t>(kMaxSkinningJoints))
  {
    uint32_t auOrderPos[kMaxSkinningJoints];
    for (size_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      auOrderPos[uIdx] = kUnvisited;
    }

    for (size_t uPos = 0u; uPos < uCount; ++uPos)
    {
      const uint32_t uJoint = m_vctTopologicalOrder[uPos];
      if (static_cast<size_t>(uJoint) >= uCount || auOrderPos[uJoint] != kUnvisited)
      {
        return false;
      }
      auOrderPos[uJoint] = static_cast<uint32_t>(uPos);
    }

    for (size_t uJoint = 0u; uJoint < uCount; ++uJoint)
    {
      const int32_t iParent = m_vctParentIndices[uJoint];
      if (iParent == kInvalidJointIndex)
      {
        continue;
      }
      if (iParent < 0 || static_cast<size_t>(iParent) >= uCount)
      {
        return false;
      }
      if (auOrderPos[static_cast<size_t>(iParent)] >= auOrderPos[uJoint])
      {
        return false;
      }
    }

    return true;
  }

  // Fallback for skeletons exceeding kMaxSkinningJoints without heap allocation (noexcept).
  for (size_t uPos = 0u; uPos < uCount; ++uPos)
  {
    const uint32_t uJoint = m_vctTopologicalOrder[uPos];
    if (static_cast<size_t>(uJoint) >= uCount)
    {
      return false;
    }

    for (size_t uPrev = 0u; uPrev < uPos; ++uPrev)
    {
      if (m_vctTopologicalOrder[uPrev] == uJoint)
      {
        return false;
      }
    }

    const int32_t iParent = m_vctParentIndices[uJoint];
    if (iParent == kInvalidJointIndex)
    {
      continue;
    }
    if (iParent < 0 || static_cast<size_t>(iParent) >= uCount)
    {
      return false;
    }

    bool bParentSeenBefore = false;
    for (size_t uPrev = 0u; uPrev < uPos; ++uPrev)
    {
      if (m_vctTopologicalOrder[uPrev] == static_cast<uint32_t>(iParent))
      {
        bParentSeenBefore = true;
        break;
      }
    }
    if (!bParentSeenBefore)
    {
      return false;
    }
  }

  return true;
}

bool SkeletonAsset::IsValid() const noexcept
{
  const size_t uCount = m_vctParentIndices.size();
  if (uCount == 0u)
  {
    return false;
  }

  if (m_vctJointNames.size() != uCount ||
      m_vctBindLocalPoses.size() != uCount ||
      m_vctInverseBindMatrices.size() != uCount)
  {
    return false;
  }

  if (!HasValidTopologicalOrder())
  {
    return false;
  }

  for (size_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    if (!m_vctBindLocalPoses[uIdx].IsValid())
    {
      return false;
    }
    if (!IsFiniteMat4(m_vctInverseBindMatrices[uIdx]))
    {
      return false;
    }
  }

  return true;
}

int32_t SkeletonAsset::FindJointIndex(std::string_view _sJointName) const noexcept
{
  for (size_t uIdx = 0u; uIdx < m_vctJointNames.size(); ++uIdx)
  {
    if (m_vctJointNames[uIdx] == _sJointName)
    {
      return static_cast<int32_t>(uIdx);
    }
  }
  return kInvalidJointIndex;
}

void SkeletonAsset::Clear() noexcept
{
  m_sName.clear();
  m_vctJointNames.clear();
  m_vctParentIndices.clear();
  m_vctBindLocalPoses.clear();
  m_vctInverseBindMatrices.clear();
  m_vctTopologicalOrder.clear();
}

void SkeletonAsset::Reserve(uint32_t _uJointCount)
{
  m_vctJointNames.reserve(_uJointCount);
  m_vctParentIndices.reserve(_uJointCount);
  m_vctBindLocalPoses.reserve(_uJointCount);
  m_vctInverseBindMatrices.reserve(_uJointCount);
  m_vctTopologicalOrder.reserve(_uJointCount);
}

bool SkeletonAsset::BuildTopologicalOrder()
{
  m_vctTopologicalOrder.clear();
  const size_t uCount = m_vctParentIndices.size();
  if (uCount == 0u)
  {
    return true;
  }

  std::vector<std::vector<uint32_t>> vctChildren(uCount);
  std::vector<uint32_t> vctInDegree(uCount, 0u);

  for (size_t uJoint = 0u; uJoint < uCount; ++uJoint)
  {
    const int32_t iParent = m_vctParentIndices[uJoint];
    if (iParent == kInvalidJointIndex)
    {
      continue;
    }

    if (iParent < 0 ||
        static_cast<size_t>(iParent) >= uCount ||
        static_cast<size_t>(iParent) == uJoint)
    {
      return false;
    }

    vctChildren[static_cast<size_t>(iParent)].push_back(static_cast<uint32_t>(uJoint));
    vctInDegree[uJoint] = 1u;
  }

  std::vector<uint32_t> vctQueue;
  vctQueue.reserve(uCount);
  for (size_t uJoint = 0u; uJoint < uCount; ++uJoint)
  {
    if (vctInDegree[uJoint] == 0u)
    {
      vctQueue.push_back(static_cast<uint32_t>(uJoint));
    }
  }

  m_vctTopologicalOrder.reserve(uCount);
  size_t uHead = 0u;
  while (uHead < vctQueue.size())
  {
    const uint32_t uCurrent = vctQueue[uHead++];
    m_vctTopologicalOrder.push_back(uCurrent);

    for (const uint32_t uChild : vctChildren[uCurrent])
    {
      if (vctInDegree[uChild] > 0u)
      {
        --vctInDegree[uChild];
        if (vctInDegree[uChild] == 0u)
        {
          vctQueue.push_back(uChild);
        }
      }
    }
  }

  if (m_vctTopologicalOrder.size() != uCount)
  {
    m_vctTopologicalOrder.clear();
    return false;
  }

  return true;
}

bool SkeletonAsset::Finalize()
{
  const size_t uCount = m_vctParentIndices.size();
  if (uCount == 0u ||
      m_vctJointNames.size() != uCount ||
      m_vctBindLocalPoses.size() != uCount ||
      m_vctInverseBindMatrices.size() != uCount)
  {
    m_vctTopologicalOrder.clear();
    return false;
  }

  for (JointTransform& rPose : m_vctBindLocalPoses)
  {
    if (!rPose.IsValid())
    {
      m_vctTopologicalOrder.clear();
      return false;
    }
    rPose.m_qRotation = rPose.m_qRotation.Normalize();
  }

  if (!BuildTopologicalOrder())
  {
    return false;
  }

  return IsValid();
}

void SkeletonAsset::ComputeModelMatrices(
    const JointTransform* _pLocalPoses,
    core::math::Mat4* _pOutModelMatrices,
    uint32_t _uJointCount) const noexcept
{
  if (_pLocalPoses == nullptr || _pOutModelMatrices == nullptr || _uJointCount == 0u || IsEmpty())
  {
    return;
  }

  const uint32_t uTotalJoints = JointCount();
  const uint32_t uCount = std::min(_uJointCount, uTotalJoints);

  if (m_vctTopologicalOrder.size() == static_cast<size_t>(uTotalJoints))
  {
    for (uint32_t uOrderIdx = 0u; uOrderIdx < uTotalJoints; ++uOrderIdx)
    {
      const uint32_t uJoint = m_vctTopologicalOrder[uOrderIdx];
      if (uJoint >= uCount)
      {
        continue;
      }

      const core::math::Mat4 m4Local = _pLocalPoses[uJoint].ToMat4();
      const int32_t iParent = m_vctParentIndices[uJoint];
      if (iParent != kInvalidJointIndex &&
          iParent >= 0 &&
          static_cast<uint32_t>(iParent) < uCount)
      {
        _pOutModelMatrices[uJoint] = _pOutModelMatrices[static_cast<uint32_t>(iParent)] * m4Local;
      }
      else
      {
        _pOutModelMatrices[uJoint] = m4Local;
      }
    }
  }
  else
  {
    for (uint32_t uJoint = 0u; uJoint < uCount; ++uJoint)
    {
      const core::math::Mat4 m4Local = _pLocalPoses[uJoint].ToMat4();
      const int32_t iParent = m_vctParentIndices[uJoint];
      if (iParent != kInvalidJointIndex &&
          iParent >= 0 &&
          static_cast<uint32_t>(iParent) < uJoint)
      {
        _pOutModelMatrices[uJoint] = _pOutModelMatrices[static_cast<uint32_t>(iParent)] * m4Local;
      }
      else
      {
        _pOutModelMatrices[uJoint] = m4Local;
      }
    }
  }
}

void SkeletonAsset::ComputeBindPoseModelMatrices(
    core::math::Mat4* _pOutModelMatrices,
    uint32_t _uJointCount) const noexcept
{
  if (m_vctBindLocalPoses.size() < static_cast<size_t>(JointCount()))
  {
    return;
  }

  ComputeModelMatrices(m_vctBindLocalPoses.data(), _pOutModelMatrices, _uJointCount);
}

void SkeletonAsset::ComputeSkinningMatrices(
    const core::math::Mat4* _pModelMatrices,
    core::math::Mat4* _pOutSkinningMatrices,
    uint32_t _uJointCount) const noexcept
{
  if (_pModelMatrices == nullptr || _pOutSkinningMatrices == nullptr || _uJointCount == 0u)
  {
    return;
  }

  const uint32_t uCount = std::min(
      {_uJointCount, JointCount(), static_cast<uint32_t>(m_vctInverseBindMatrices.size())});

  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    _pOutSkinningMatrices[uIdx] = _pModelMatrices[uIdx] * m_vctInverseBindMatrices[uIdx];
  }
}

void SkeletonAsset::ComputeSkinningPalette(
    const JointTransform* _pLocalPoses,
    core::math::Mat4* _pOutSkinningMatrices,
    uint32_t _uJointCount) const noexcept
{
  ComputeModelMatrices(_pLocalPoses, _pOutSkinningMatrices, _uJointCount);
  ComputeSkinningMatrices(_pOutSkinningMatrices, _pOutSkinningMatrices, _uJointCount);
}

} // namespace assets
