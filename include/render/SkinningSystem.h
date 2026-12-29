#pragma once

#include "assets/AnimationClip.h"
#include "assets/AssetManager.h"
#include "assets/MeshAsset.h"
#include "assets/SkeletonAsset.h"
#include "core/jobs/JobSystem.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/Registry.h"
#include "scene/SkinnedMeshRenderer.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace render
{

// ---- GPU Skinning SSBO Contract (F5-02, shared by GLSL std430 & Metal MSL) ----------------------
// Storage buffer slot 4 (shared across PBR skinned pass and Shadow Depth skinned pass):
//   Vulkan (GLSL): layout(std430, set = 0, binding = 4) readonly buffer SkinningMatrices { mat4 bones[]; };
//   Metal  (MSL) : const device float4x4 *pSkinningMatrices [[buffer(5)]]  (kStorageBufferBaseIndex = 1)
//
// Each entry is a column-major core::math::Mat4 (64 bytes, alignas(16)), binary-compatible with
// GLSL mat4 and MSL float4x4 with zero transposition.
// Per-draw push constants pass (m_uSkinningOffset, m_uSkinningJointCount) so a single per-frame
// ring SSBO upload serves every animated character in both PBR and Shadow passes.
inline constexpr std::uint32_t kSkinningStorageSlot = 4u;

// Default per-frame joint matrix budget in the flat skinning SSBO (8192 * 64B = 512 KiB / frame slot).
inline constexpr std::uint32_t kSkinningDefaultMaxJointsPerFrame = 8192u;

static_assert(sizeof(core::math::Mat4) == 64u && alignof(core::math::Mat4) == 16u,
              "Skinning SSBO matrix element (core::math::Mat4) must be 64 bytes and 16-byte aligned.");

// Configuration for CSkinningSystem pre-allocation and parallel evaluation granularity.
struct SSkinningConfig
{
  std::uint32_t m_uMaxTotalJointsPerFrame = kSkinningDefaultMaxJointsPerFrame;
  std::uint32_t m_uMaxJointsPerSkeleton = assets::kMaxSkinningJoints;
  std::uint32_t m_uParallelBatchSize = 4u; // Skinned instances per ParallelFor batch.
  std::uint32_t m_uWorkerSlotCount = 1u;   // Match CJobSystem::ThreadSlotCount() for zero-alloc evaluation.
};

// Diagnostic telemetry emitted by CSkinningSystem::Update / EvaluateBatch.
struct SSkinningEvalStats
{
  std::uint32_t m_uEvaluatedCount = 0u;       // Skinned instances whose palettes were computed this frame.
  std::uint32_t m_uTotalJointsUploaded = 0u;  // Total mat4 entries written into the flat palette buffer.
  std::uint32_t m_uSkippedInvalidCount = 0u;  // Instances skipped (invisible or invalid/unloaded skeleton).
  std::uint32_t m_uOverflowDroppedCount = 0u; // Instances dropped because m_uMaxTotalJointsPerFrame was exceeded.
  bool m_bUsedParallelFor = false;
};

// Self-contained evaluation task describing one character's pose evaluation slice.
// Read-only during the ParallelFor phase; each task writes exclusively to its disjoint slice
// [m_uPaletteOffset .. m_uPaletteOffset + m_uJointCount - 1] in the flat palette buffer.
struct SSkinningEvalTask
{
  const assets::SkeletonAsset *m_pSkeleton = nullptr;
  const assets::AnimationClip *m_pClip = nullptr; // nullptr => bind pose (identity skinning matrices).
  float m_fPlaybackTime = 0.0f;
  std::uint32_t m_uPaletteOffset = 0u;
  std::uint32_t m_uJointCount = 0u;
  bool m_bLoop = true;
};

// CPU reference output for 4-bone Linear Blend Skinning (1:1 mathematical parity with
// pbr_skinned.vert / pbr_skinned.metal and shadow_depth_skinned.vert / shadow_depth_skinned.metal).
struct alignas(16) SCpuSkinnedVertexResult
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  float m_fPad0 = 0.0f;
  core::math::Vec3 m_v3Normal = core::math::Vec3::Up();
  float m_fPad1 = 0.0f;
  core::math::Vec4 m_v4Tangent = core::math::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
};

static_assert(sizeof(SCpuSkinnedVertexResult) == 48u && alignof(SCpuSkinnedVertexResult) == 16u,
              "SCpuSkinnedVertexResult must be 48 bytes and 16-byte aligned.");

// Evaluates 4-bone Linear Blend Skinning on a single vertex using the exact same formula and
// defensive joint-index clamping as the GPU vertex shaders (headless unit-test reference).
// - _pPalette points to the start of the character's joint palette slice (length _uJointCount).
// - If _pPalette == nullptr or _uJointCount == 0, returns the unskinned vertex unchanged.
[[nodiscard]] SCpuSkinnedVertexResult EvaluateCpuLinearBlendSkinning(
    const assets::SkinnedMeshVertex &_rVertex,
    const core::math::Mat4 *_pPalette,
    std::uint32_t _uJointCount) noexcept;

// Parallel skeletal pose & GPU skinning palette evaluator (F5-02).
//
// Ownership & Zero-Allocation Contract:
// - Owns the contiguous flat palette buffer (m_vctPaletteBuffer, alignas(16) Mat4 elements),
//   the per-worker-slot scratch pose buffer (m_vctThreadScratchPoses, alignas(16) JointTransform),
//   and the frame task list (m_vctEvalTasks).
// - After Reserve() / Initialize(), steady-state Update() and EvaluateBatch() perform ZERO
//   dynamic heap allocations.
// - Completely backend-agnostic (zero Vulkan/Metal/raylib dependencies). The resulting flat
//   palette pointer (GetPaletteData() / GetPaletteMatrixCount()) is passed to CPbrPass and
//   CShadowDepthPass via SetSkinningPalette() for a single ring-SSBO upload per pass.
// - Deterministic & data-race free:
//   * Phase 1 (main thread) advances playback times and assigns deterministic contiguous palette
//     offsets in dense ECS order.
//   * Phase 2 (CJobSystem::ParallelFor) evaluates each character independently using its own
//     worker-slot scratch slice and writing only to its disjoint palette slice, producing output
//     bit-for-bit identical to single-threaded execution.
class CSkinningSystem
{
public:
  CSkinningSystem() = default;
  ~CSkinningSystem() = default;

  CSkinningSystem(const CSkinningSystem &) = delete;
  CSkinningSystem &operator=(const CSkinningSystem &) = delete;
  CSkinningSystem(CSkinningSystem &&) noexcept = default;
  CSkinningSystem &operator=(CSkinningSystem &&) noexcept = default;

  // Configures budgets and pre-allocates palette, task, and per-worker scratch buffers.
  void Initialize(const SSkinningConfig &_rConfig = {});

  // Resets per-frame palette and task views while retaining all reserved memory capacity.
  void ClearFrame() noexcept;

  // Advances playback timers on active scene::SkinnedMeshRenderer components in _rRegistry,
  // assigns each valid component's (m_uPaletteOffset, m_uJointCount), and evaluates all bone
  // skinning palettes in parallel using _pJobSystem (or inline when _pJobSystem is null/single-threaded).
  SSkinningEvalStats Update(ecs::CRegistry &_rRegistry,
                            const assets::CAssetManager &_rAssetManager,
                            float _fDeltaTimeSeconds,
                            core::jobs::CJobSystem *_pJobSystem = nullptr);

  // Direct ECS-free batch evaluation entry point for headless stress tests and standalone demos.
  // Evaluates _uTaskCount tasks into m_vctPaletteBuffer using _pJobSystem (or inline if null).
  // Each task's m_uPaletteOffset and m_uJointCount must define a valid non-overlapping slice
  // within _uTotalJointCount <= m_oConfig.m_uMaxTotalJointsPerFrame.
  SSkinningEvalStats EvaluateBatch(const SSkinningEvalTask *_pTasks,
                                   std::uint32_t _uTaskCount,
                                   std::uint32_t _uTotalJointCount,
                                   core::jobs::CJobSystem *_pJobSystem = nullptr);

  [[nodiscard]] const core::math::Mat4 *GetPaletteData() const noexcept
  {
    return m_vctPaletteBuffer.empty() ? nullptr : m_vctPaletteBuffer.data();
  }

  [[nodiscard]] std::uint32_t GetPaletteMatrixCount() const noexcept
  {
    return static_cast<std::uint32_t>(m_vctPaletteBuffer.size());
  }

  [[nodiscard]] std::uint32_t GetPaletteByteSize() const noexcept
  {
    return static_cast<std::uint32_t>(m_vctPaletteBuffer.size() * sizeof(core::math::Mat4));
  }

  [[nodiscard]] const SSkinningConfig &GetConfig() const noexcept
  {
    return m_oConfig;
  }

  [[nodiscard]] const SSkinningEvalStats &GetLastStats() const noexcept
  {
    return m_oLastStats;
  }

private:
  void EnsureScratchCapacity(std::uint32_t _uWorkerSlotCount);

  SSkinningConfig m_oConfig{};
  SSkinningEvalStats m_oLastStats{};
  std::vector<core::math::Mat4> m_vctPaletteBuffer;
  std::vector<assets::JointTransform> m_vctThreadScratchPoses;
  std::vector<SSkinningEvalTask> m_vctEvalTasks;
};

} // namespace render
