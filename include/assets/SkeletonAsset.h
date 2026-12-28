#pragma once

#include "assets/AssetTypes.h"
#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "scene/SceneHandles.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace assets
{

// Sentinel parent/joint index indicating a root joint or unresolved joint reference.
inline constexpr int32_t kInvalidJointIndex = -1;

// Recommended GPU skinning palette joint budget per skinned mesh draw (F5-02 SSBO).
inline constexpr uint32_t kMaxSkinningJoints = 256u;

// Local TRS joint pose stored in Right-Handed Y-Up space.
// Tightly packed to 48 bytes (16-byte aligned) with explicit padding for SIMD/DOD loops:
// - m_qRotation    : offset  0, 16 bytes (unit quaternion, identity (0, 0, 0, 1))
// - m_v3Translation: offset 16, 12 bytes + 4-byte explicit pad
// - m_v3Scale      : offset 32, 12 bytes + 4-byte explicit pad
struct alignas(16) JointTransform
{
  core::math::Quat m_qRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3Translation = core::math::Vec3::Zero();
  float m_fPad0 = 0.0f;
  core::math::Vec3 m_v3Scale = core::math::Vec3::One();
  float m_fPad1 = 0.0f;

  [[nodiscard]] static constexpr JointTransform Identity() noexcept
  {
    return JointTransform{};
  }

  // Composes the local column-major affine transform T * R * S.
  [[nodiscard]] core::math::Mat4 ToMat4() const noexcept;

  // Returns true iff all components are finite (no NaNs or infinities).
  [[nodiscard]] bool IsValid() const noexcept;
};

static_assert(offsetof(JointTransform, m_qRotation) == 0u,
              "JointTransform rotation offset must be 0.");
static_assert(offsetof(JointTransform, m_v3Translation) == 16u,
              "JointTransform translation offset must be 16.");
static_assert(offsetof(JointTransform, m_v3Scale) == 32u,
              "JointTransform scale offset must be 32.");
static_assert(sizeof(JointTransform) == 48u,
              "JointTransform must be tightly packed to 48 bytes.");
static_assert(alignof(JointTransform) == 16u,
              "JointTransform alignment must be 16 bytes.");
static_assert(std::is_trivially_copyable_v<JointTransform> &&
                  std::is_standard_layout_v<JointTransform>,
              "JointTransform must be trivially copyable and standard-layout.");

// Normalized internal skeleton hierarchy produced by skeletal importers (.gltf/.glb, .fbx)
// in Right-Handed Y-Up space (meters).
//
// Design notes (DOD & F5-02 GPU skinning):
// - Joint indices [0 .. JointCount() - 1] preserve the source skin joint ordering 1:1 so
//   vertex JOINTS_0 attributes map directly without cross-asset remapping.
// - Parallel SoA arrays keep cold joint names separated from hot hierarchy/matrix data.
// - m_vctTopologicalOrder stores a precomputed parent-before-child traversal permutation
//   (computed in Finalize() / BuildTopologicalOrder()), enabling single-pass, non-recursive,
//   zero-allocation, thread-safe pose evaluation even when source skins are unsorted.
struct SkeletonAsset
{
  std::string m_sName;
  std::vector<std::string> m_vctJointNames;
  std::vector<int32_t> m_vctParentIndices;
  std::vector<JointTransform> m_vctBindLocalPoses;
  std::vector<core::math::Mat4> m_vctInverseBindMatrices;
  std::vector<uint32_t> m_vctTopologicalOrder;

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] uint32_t JointCount() const noexcept;

  // Validates matching SoA array sizes, valid acyclic parent indices, valid topological order,
  // and finite bind poses / inverse bind matrices.
  [[nodiscard]] bool IsValid() const noexcept;

  // Returns true iff m_vctTopologicalOrder is a valid parent-before-child permutation of [0 .. N-1].
  [[nodiscard]] bool HasValidTopologicalOrder() const noexcept;

  // Linear lookup by exact joint name. Returns kInvalidJointIndex if not found.
  [[nodiscard]] int32_t FindJointIndex(std::string_view _sJointName) const noexcept;

  void Clear() noexcept;
  void Reserve(uint32_t _uJointCount);

  // Computes m_vctTopologicalOrder (parent-before-child) deterministically via Kahn's algorithm.
  // Returns false if any parent index is out of range or if the hierarchy contains a cycle.
  [[nodiscard]] bool BuildTopologicalOrder();

  // Normalizes bind pose rotations, builds m_vctTopologicalOrder, and validates all data.
  [[nodiscard]] bool Finalize();

  // Evaluates model-space joint matrices (parentModel * localMat) in topological order.
  // Zero heap allocations, thread-safe. _pLocalPoses and _pOutModelMatrices must each have
  // at least _uJointCount elements (clamped to JointCount()).
  void ComputeModelMatrices(
      const JointTransform* _pLocalPoses,
      core::math::Mat4* _pOutModelMatrices,
      uint32_t _uJointCount) const noexcept;

  // Evaluates bind-pose model-space joint matrices from m_vctBindLocalPoses.
  void ComputeBindPoseModelMatrices(
      core::math::Mat4* _pOutModelMatrices,
      uint32_t _uJointCount) const noexcept;

  // Computes GPU-ready column-major skinning matrices:
  //   _pOutSkinningMatrices[i] = _pModelMatrices[i] * m_vctInverseBindMatrices[i].
  // Aliasing _pOutSkinningMatrices == _pModelMatrices is explicitly supported.
  void ComputeSkinningMatrices(
      const core::math::Mat4* _pModelMatrices,
      core::math::Mat4* _pOutSkinningMatrices,
      uint32_t _uJointCount) const noexcept;

  // Zero-scratch pipeline: computes model matrices into _pOutSkinningMatrices and multiplies
  // by m_vctInverseBindMatrices in-place. Output is directly uploadable to SSBO (GLSL mat4 / MSL float4x4).
  void ComputeSkinningPalette(
      const JointTransform* _pLocalPoses,
      core::math::Mat4* _pOutSkinningMatrices,
      uint32_t _uJointCount) const noexcept;
};

} // namespace assets

// Binds assets::SkeletonAsset directly to scene::SkeletonHandle (scene::SkeletonTag).
ASSETS_BIND_HANDLE_TAG(assets::SkeletonAsset, scene::SkeletonTag)
