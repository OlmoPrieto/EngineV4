#include "render/SkinningSystem.h"

#include <algorithm>
#include <cmath>

namespace render
{

namespace
{

constexpr float kMinWeightSum = 1.0e-6f;
constexpr float kMinVecLengthSq = 1.0e-10f;

[[nodiscard]] core::math::Mat4 BlendSkinningMatrix(
    const assets::SkinnedMeshVertex& _rVertex,
    const core::math::Mat4* _pPalette,
    std::uint32_t _uJointCount) noexcept
{
  const float afWeights[assets::kMaxVertexBoneInfluences] = {
      _rVertex.m_v4Weights.m_fX,
      _rVertex.m_v4Weights.m_fY,
      _rVertex.m_v4Weights.m_fZ,
      _rVertex.m_v4Weights.m_fW};

  const float fWeightSum = afWeights[0] + afWeights[1] + afWeights[2] + afWeights[3];
  if (!std::isfinite(fWeightSum) || fWeightSum <= kMinWeightSum)
  {
    return core::math::Mat4::Identity();
  }

  core::math::Vec4 av4Cols[4] = {
      core::math::Vec4::Zero(),
      core::math::Vec4::Zero(),
      core::math::Vec4::Zero(),
      core::math::Vec4::Zero()};

  const std::uint32_t uMaxJointIndex = _uJointCount - 1u;
  for (std::uint32_t uInfluence = 0u; uInfluence < assets::kMaxVertexBoneInfluences; ++uInfluence)
  {
    const float fW = afWeights[uInfluence];
    if (fW <= 0.0f)
    {
      continue;
    }

    const std::uint32_t uJointIdx =
        std::min<std::uint32_t>(static_cast<std::uint32_t>(_rVertex.m_auJoints[uInfluence]), uMaxJointIndex);
    const core::math::Mat4& rBone = _pPalette[uJointIdx];
    av4Cols[0] += rBone.m_av4Columns[0] * fW;
    av4Cols[1] += rBone.m_av4Columns[1] * fW;
    av4Cols[2] += rBone.m_av4Columns[2] * fW;
    av4Cols[3] += rBone.m_av4Columns[3] * fW;
  }

  return core::math::Mat4(av4Cols[0], av4Cols[1], av4Cols[2], av4Cols[3]);
}

[[nodiscard]] core::math::Vec3 SafeNormalize(
    const core::math::Vec3& _v3Value,
    const core::math::Vec3& _v3Fallback) noexcept
{
  const float fLenSq = _v3Value.LengthSquared();
  if (!std::isfinite(fLenSq) || fLenSq <= kMinVecLengthSq)
  {
    return _v3Fallback;
  }
  return _v3Value / std::sqrt(fLenSq);
}

void EvaluateSingleTask(
    const SSkinningEvalTask& _rTask,
    assets::JointTransform* _pScratchPoses,
    core::math::Mat4* _pPaletteBase,
    std::uint32_t _uMaxJointsPerSkeleton,
    std::uint32_t _uPaletteCapacity) noexcept
{
  if (_rTask.m_pSkeleton == nullptr || _rTask.m_uJointCount == 0u)
  {
    return;
  }
  if (_rTask.m_uPaletteOffset >= _uPaletteCapacity)
  {
    return;
  }

  const std::uint32_t uRemaining = _uPaletteCapacity - _rTask.m_uPaletteOffset;
  const std::uint32_t uCount = std::min(
      {_rTask.m_uJointCount, _rTask.m_pSkeleton->JointCount(), _uMaxJointsPerSkeleton, uRemaining});
  if (uCount == 0u)
  {
    return;
  }

  core::math::Mat4* pOutPalette = _pPaletteBase + _rTask.m_uPaletteOffset;
  if (_rTask.m_pClip != nullptr)
  {
    _rTask.m_pClip->EvaluateSkinningMatrices(
        *_rTask.m_pSkeleton,
        _rTask.m_fPlaybackTime,
        _pScratchPoses,
        pOutPalette,
        uCount,
        _rTask.m_bLoop);
  }
  else
  {
    _rTask.m_pSkeleton->ComputeSkinningPalette(
        _rTask.m_pSkeleton->m_vctBindLocalPoses.data(),
        pOutPalette,
        uCount);
  }
}

} // namespace

SCpuSkinnedVertexResult EvaluateCpuLinearBlendSkinning(
    const assets::SkinnedMeshVertex& _rVertex,
    const core::math::Mat4* _pPalette,
    std::uint32_t _uJointCount) noexcept
{
  SCpuSkinnedVertexResult oResult{};
  if (_pPalette == nullptr || _uJointCount == 0u)
  {
    oResult.m_v3Position = _rVertex.m_v3Position;
    oResult.m_v3Normal = SafeNormalize(_rVertex.m_v3Normal, core::math::Vec3::Up());
    oResult.m_v4Tangent = core::math::Vec4(
        SafeNormalize(_rVertex.m_v4Tangent.XYZ(), core::math::Vec3::Right()),
        (_rVertex.m_v4Tangent.m_fW < 0.0f) ? -1.0f : 1.0f);
    return oResult;
  }

  const core::math::Mat4 m4Skin = BlendSkinningMatrix(_rVertex, _pPalette, _uJointCount);
  oResult.m_v3Position = m4Skin.TransformPoint(_rVertex.m_v3Position);

  const core::math::Mat4 m4Linear(
      core::math::Vec4(m4Skin.m_av4Columns[0].XYZ(), 0.0f),
      core::math::Vec4(m4Skin.m_av4Columns[1].XYZ(), 0.0f),
      core::math::Vec4(m4Skin.m_av4Columns[2].XYZ(), 0.0f),
      core::math::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
  core::math::Mat4 m4InvLinear = core::math::Mat4::Identity();
  const core::math::Mat4 m4NormalMat =
      m4Linear.TryInverse(m4InvLinear) ? m4InvLinear.Transpose() : m4Linear;

  oResult.m_v3Normal = SafeNormalize(
      m4NormalMat.TransformDirection(_rVertex.m_v3Normal),
      core::math::Vec3::Up());

  const core::math::Vec3 v3SkinnedTan = SafeNormalize(
      m4Linear.TransformDirection(_rVertex.m_v4Tangent.XYZ()),
      core::math::Vec3::Right());
  oResult.m_v4Tangent = core::math::Vec4(
      v3SkinnedTan,
      (_rVertex.m_v4Tangent.m_fW < 0.0f) ? -1.0f : 1.0f);

  return oResult;
}

void CSkinningSystem::Initialize(const SSkinningConfig& _rConfig)
{
  m_oConfig.m_uMaxTotalJointsPerFrame = std::max(1u, _rConfig.m_uMaxTotalJointsPerFrame);
  m_oConfig.m_uMaxJointsPerSkeleton = std::max(1u, _rConfig.m_uMaxJointsPerSkeleton);
  m_oConfig.m_uParallelBatchSize = std::max(1u, _rConfig.m_uParallelBatchSize);
  m_oConfig.m_uWorkerSlotCount = std::max(1u, _rConfig.m_uWorkerSlotCount);

  m_vctPaletteBuffer.clear();
  m_vctPaletteBuffer.reserve(m_oConfig.m_uMaxTotalJointsPerFrame);

  m_vctEvalTasks.clear();
  m_vctEvalTasks.reserve(256u);

  m_vctThreadScratchPoses.resize(
      static_cast<std::size_t>(m_oConfig.m_uWorkerSlotCount) *
      static_cast<std::size_t>(m_oConfig.m_uMaxJointsPerSkeleton));

  m_oLastStats = {};
}

void CSkinningSystem::ClearFrame() noexcept
{
  m_vctPaletteBuffer.clear();
  m_vctEvalTasks.clear();
  m_oLastStats = {};
}

void CSkinningSystem::EnsureScratchCapacity(std::uint32_t _uWorkerSlotCount)
{
  const std::uint32_t uClampedSlots = std::max(1u, _uWorkerSlotCount);
  if (m_oConfig.m_uMaxJointsPerSkeleton == 0u)
  {
    m_oConfig.m_uMaxJointsPerSkeleton = assets::kMaxSkinningJoints;
  }
  if (m_oConfig.m_uMaxTotalJointsPerFrame == 0u)
  {
    m_oConfig.m_uMaxTotalJointsPerFrame = kSkinningDefaultMaxJointsPerFrame;
    m_vctPaletteBuffer.reserve(m_oConfig.m_uMaxTotalJointsPerFrame);
  }
  if (m_oConfig.m_uParallelBatchSize == 0u)
  {
    m_oConfig.m_uParallelBatchSize = 4u;
  }

  const std::size_t uRequired =
      static_cast<std::size_t>(uClampedSlots) * static_cast<std::size_t>(m_oConfig.m_uMaxJointsPerSkeleton);
  if (m_vctThreadScratchPoses.size() < uRequired)
  {
    m_vctThreadScratchPoses.resize(uRequired);
  }
  if (uClampedSlots > m_oConfig.m_uWorkerSlotCount)
  {
    m_oConfig.m_uWorkerSlotCount = uClampedSlots;
  }
}

SSkinningEvalStats CSkinningSystem::Update(
    ecs::CRegistry& _rRegistry,
    const assets::CAssetManager& _rAssetManager,
    float _fDeltaTimeSeconds,
    core::jobs::CJobSystem* _pJobSystem)
{
  if (m_oConfig.m_uMaxTotalJointsPerFrame == 0u)
  {
    Initialize({});
  }

  m_vctEvalTasks.clear();
  m_vctPaletteBuffer.clear();

  const float fSafeDt = std::isfinite(_fDeltaTimeSeconds) ? _fDeltaTimeSeconds : 0.0f;
  std::uint32_t uTotalJoints = 0u;
  std::uint32_t uSkippedInvalid = 0u;
  std::uint32_t uOverflowDropped = 0u;

  // Phase 1 (main thread): advance playback timers and assign deterministic contiguous palette
  // slices in dense ECS iteration order.
  auto oView = _rRegistry.View<scene::SkinnedMeshRenderer>();
  oView.Each(
      [&](ecs::Entity, scene::SkinnedMeshRenderer& _rComp)
      {
        _rComp.m_uPaletteOffset = scene::kInvalidSkinningPaletteOffset;
        _rComp.m_uJointCount = 0u;

        if (_rComp.m_bPlaying)
        {
          const float fSpeed = std::isfinite(_rComp.m_fPlaybackSpeed) ? _rComp.m_fPlaybackSpeed : 0.0f;
          const float fNextTime = _rComp.m_fPlaybackTime + fSafeDt * fSpeed;
          _rComp.m_fPlaybackTime = std::isfinite(fNextTime) ? fNextTime : 0.0f;
        }

        if (!_rComp.m_bVisible || !_rComp.m_hSkeleton.IsValid())
        {
          ++uSkippedInvalid;
          return;
        }

        const assets::SkeletonAsset* pSkeleton = _rAssetManager.Get(_rComp.m_hSkeleton);
        if (pSkeleton == nullptr || !pSkeleton->IsValid() || pSkeleton->JointCount() == 0u)
        {
          ++uSkippedInvalid;
          return;
        }

        const assets::AnimationClip* pClip = nullptr;
        if (_rComp.m_hClip.IsValid())
        {
          const assets::AnimationClip* pCandidate = _rAssetManager.Get(_rComp.m_hClip);
          if (pCandidate != nullptr && pCandidate->IsValid())
          {
            pClip = pCandidate;
          }
        }

        const std::uint32_t uJointCount =
            std::min(pSkeleton->JointCount(), m_oConfig.m_uMaxJointsPerSkeleton);
        if (uJointCount == 0u)
        {
          ++uSkippedInvalid;
          return;
        }

        if (uTotalJoints + uJointCount > m_oConfig.m_uMaxTotalJointsPerFrame)
        {
          ++uOverflowDropped;
          return;
        }

        _rComp.m_uPaletteOffset = uTotalJoints;
        _rComp.m_uJointCount = uJointCount;

        SSkinningEvalTask oTask{};
        oTask.m_pSkeleton = pSkeleton;
        oTask.m_pClip = pClip;
        oTask.m_fPlaybackTime = _rComp.m_fPlaybackTime;
        oTask.m_uPaletteOffset = uTotalJoints;
        oTask.m_uJointCount = uJointCount;
        oTask.m_bLoop = _rComp.m_bLoop;
        m_vctEvalTasks.push_back(oTask);

        uTotalJoints += uJointCount;
      });

  // Phase 2: evaluate all collected palettes (parallel when JobSystem has workers).
  SSkinningEvalStats oStats = EvaluateBatch(
      m_vctEvalTasks.empty() ? nullptr : m_vctEvalTasks.data(),
      static_cast<std::uint32_t>(m_vctEvalTasks.size()),
      uTotalJoints,
      _pJobSystem);

  oStats.m_uSkippedInvalidCount = uSkippedInvalid;
  oStats.m_uOverflowDroppedCount = uOverflowDropped;
  m_oLastStats = oStats;
  return oStats;
}

SSkinningEvalStats CSkinningSystem::EvaluateBatch(
    const SSkinningEvalTask* _pTasks,
    std::uint32_t _uTaskCount,
    std::uint32_t _uTotalJointCount,
    core::jobs::CJobSystem* _pJobSystem)
{
  m_oLastStats = {};

  if (m_oConfig.m_uMaxTotalJointsPerFrame == 0u)
  {
    Initialize({});
  }

  if (_pTasks == nullptr || _uTaskCount == 0u || _uTotalJointCount == 0u)
  {
    m_vctPaletteBuffer.clear();
    return m_oLastStats;
  }

  const std::uint32_t uClampedTotalJoints =
      std::min(_uTotalJointCount, m_oConfig.m_uMaxTotalJointsPerFrame);
  m_vctPaletteBuffer.resize(uClampedTotalJoints, core::math::Mat4::Identity());

  const bool bUseParallel =
      (_pJobSystem != nullptr) &&
      _pJobSystem->IsInitialized() &&
      (_pJobSystem->WorkerCount() > 0u) &&
      (_uTaskCount > 1u);

  const std::uint32_t uWorkerSlotCount = bUseParallel ? _pJobSystem->ThreadSlotCount() : 1u;
  EnsureScratchCapacity(uWorkerSlotCount);

  const std::uint32_t uMaxJointsPerSkeleton = m_oConfig.m_uMaxJointsPerSkeleton;
  assets::JointTransform* pScratchBase = m_vctThreadScratchPoses.data();
  core::math::Mat4* pPaletteBase = m_vctPaletteBuffer.data();

  if (bUseParallel)
  {
    const std::uint32_t uBatchSize = std::max(1u, m_oConfig.m_uParallelBatchSize);
    _pJobSystem->ParallelFor(
        _uTaskCount,
        uBatchSize,
        [_pTasks, pScratchBase, pPaletteBase, uMaxJointsPerSkeleton, uClampedTotalJoints, uWorkerSlotCount](
            std::uint32_t _uBegin,
            std::uint32_t _uEnd,
            std::uint32_t _uThreadSlot) noexcept
        {
          const std::uint32_t uSafeSlot = (_uThreadSlot < uWorkerSlotCount) ? _uThreadSlot : 0u;
          assets::JointTransform* pScratch =
              pScratchBase +
              static_cast<std::size_t>(uSafeSlot) * static_cast<std::size_t>(uMaxJointsPerSkeleton);

          for (std::uint32_t uIdx = _uBegin; uIdx < _uEnd; ++uIdx)
          {
            EvaluateSingleTask(
                _pTasks[uIdx],
                pScratch,
                pPaletteBase,
                uMaxJointsPerSkeleton,
                uClampedTotalJoints);
          }
        });
  }
  else
  {
    for (std::uint32_t uIdx = 0u; uIdx < _uTaskCount; ++uIdx)
    {
      EvaluateSingleTask(
          _pTasks[uIdx],
          pScratchBase,
          pPaletteBase,
          uMaxJointsPerSkeleton,
          uClampedTotalJoints);
    }
  }

  m_oLastStats.m_uEvaluatedCount = _uTaskCount;
  m_oLastStats.m_uTotalJointsUploaded = uClampedTotalJoints;
  m_oLastStats.m_bUsedParallelFor = bUseParallel;
  return m_oLastStats;
}

} // namespace render
