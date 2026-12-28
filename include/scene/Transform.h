#pragma once

#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"

#include <cstdint>
#include <type_traits>
#include <vector>

namespace core::jobs
{
class CJobSystem;
} // namespace core::jobs

namespace scene
{

// Bitmask flags tracking pending local TRS and world-space matrix recomputations.
enum class ETransformDirtyFlags : uint8_t
{
  None = 0u,
  Local = 1u << 0u,
  World = 1u << 1u,
  All = (1u << 0u) | (1u << 1u)
};

[[nodiscard]] constexpr uint8_t ToDirtyMask(ETransformDirtyFlags _eFlags) noexcept
{
  return static_cast<uint8_t>(_eFlags);
}

[[nodiscard]] constexpr ETransformDirtyFlags operator|(
    ETransformDirtyFlags _eLhs,
    ETransformDirtyFlags _eRhs) noexcept
{
  return static_cast<ETransformDirtyFlags>(ToDirtyMask(_eLhs) | ToDirtyMask(_eRhs));
}

[[nodiscard]] constexpr ETransformDirtyFlags operator&(
    ETransformDirtyFlags _eLhs,
    ETransformDirtyFlags _eRhs) noexcept
{
  return static_cast<ETransformDirtyFlags>(ToDirtyMask(_eLhs) & ToDirtyMask(_eRhs));
}

[[nodiscard]] constexpr ETransformDirtyFlags operator~(ETransformDirtyFlags _eFlags) noexcept
{
  return static_cast<ETransformDirtyFlags>(static_cast<uint8_t>(~ToDirtyMask(_eFlags)));
}

[[nodiscard]] constexpr uint8_t operator|(uint8_t _uMask, ETransformDirtyFlags _eFlag) noexcept
{
  return static_cast<uint8_t>(_uMask | ToDirtyMask(_eFlag));
}

[[nodiscard]] constexpr uint8_t operator&(uint8_t _uMask, ETransformDirtyFlags _eFlag) noexcept
{
  return static_cast<uint8_t>(_uMask & ToDirtyMask(_eFlag));
}

constexpr uint8_t& operator|=(uint8_t& _ruMask, ETransformDirtyFlags _eFlag) noexcept
{
  _ruMask = static_cast<uint8_t>(_ruMask | ToDirtyMask(_eFlag));
  return _ruMask;
}

constexpr uint8_t& operator&=(uint8_t& _ruMask, ETransformDirtyFlags _eFlag) noexcept
{
  _ruMask = static_cast<uint8_t>(_ruMask & ToDirtyMask(_eFlag));
  return _ruMask;
}

// Hierarchical 3D spatial transform component (Right-Handed, Y-Up: +X right, +Y up, -Z forward).
//
// Cache & SIMD/GPU layout (192 bytes = 3 exact 64-byte cache lines, alignas(16)):
// - Bytes [  0 ..  63]: Local TRS, hierarchy depth, dirty flags, and intrusive generational
//                       ecs::Entity tree links (zero raw pointers, zero std::vector per node).
// - Bytes [ 64 .. 127]: Cached column-major m_m4LocalMatrix (64 bytes, 16-byte aligned).
// - Bytes [128 .. 191]: Cached column-major m_m4WorldMatrix (64 bytes, 16-byte aligned),
//                       directly uploadable to GLSL mat4 / MSL float4x4 instance buffers.
struct alignas(16) Transform
{
  core::math::Quat m_qLocalRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3LocalPosition = core::math::Vec3::Zero();
  core::math::Vec3 m_v3LocalScale = core::math::Vec3::One();

  ecs::Entity m_hParent = ecs::Entity::Invalid();
  ecs::Entity m_hFirstChild = ecs::Entity::Invalid();
  ecs::Entity m_hNextSibling = ecs::Entity::Invalid();
  ecs::Entity m_hPrevSibling = ecs::Entity::Invalid();

  uint32_t m_uReserved0 = 0u;
  uint16_t m_uDepth = 0u;
  uint8_t m_uDirtyFlags = ToDirtyMask(ETransformDirtyFlags::All);
  uint8_t m_uReserved1 = 0u;

  core::math::Mat4 m_m4LocalMatrix = core::math::Mat4::Identity();
  core::math::Mat4 m_m4WorldMatrix = core::math::Mat4::Identity();

  // Dirty-state and hierarchy state queries.
  [[nodiscard]] constexpr bool IsLocalDirty() const noexcept
  {
    return (m_uDirtyFlags & ToDirtyMask(ETransformDirtyFlags::Local)) != 0u;
  }

  [[nodiscard]] constexpr bool IsWorldDirty() const noexcept
  {
    return (m_uDirtyFlags & ToDirtyMask(ETransformDirtyFlags::World)) != 0u;
  }

  [[nodiscard]] constexpr bool IsDirty() const noexcept
  {
    return m_uDirtyFlags != 0u;
  }

  [[nodiscard]] constexpr bool HasParent() const noexcept
  {
    return m_hParent.IsValid();
  }

  [[nodiscard]] constexpr bool HasChildren() const noexcept
  {
    return m_hFirstChild.IsValid();
  }

  // World-space spatial basis accessors derived from m_m4WorldMatrix
  // following Right-Handed Y-Up convention (+X right, +Y up, -Z forward).
  [[nodiscard]] core::math::Vec3 WorldPosition() const noexcept;
  [[nodiscard]] core::math::Vec3 WorldRight() const noexcept;
  [[nodiscard]] core::math::Vec3 WorldUp() const noexcept;
  [[nodiscard]] core::math::Vec3 WorldForward() const noexcept;
};

static_assert(sizeof(Transform) == 192,
              "scene::Transform must occupy 192 bytes (3 x 64-byte cache lines).");
static_assert(alignof(Transform) == 16,
              "scene::Transform must be 16-byte aligned for SIMD/GPU Mat4 & Quat members.");
static_assert(std::is_trivially_copyable_v<Transform>,
              "scene::Transform must be trivially copyable for fast dense pool swap-and-pop.");
static_assert(std::is_standard_layout_v<Transform>,
              "scene::Transform must have standard layout for offsetof reflection.");

// DOD Transform Hierarchy manager and top-down depth-sorted world-matrix propagation system.
//
// Execution & memory guarantees:
// - Hierarchy links use intrusive generational ecs::Entity handles (no heap allocations per node).
// - SetParent / DetachFromParent validate entity liveness, reject self-parenting and ancestor
//   cycles, tolerate stale/destroyed parent handles, and recalculate subtree m_uDepth iteratively
//   in O(N_subtree) time and O(1) auxiliary space without recursion or dynamic allocation.
// - UpdateWorldTransforms buckets transforms by m_uDepth (0, 1, 2, ...) via preallocated flat
//   counting-sort scratch buffers so parent world matrices are always up-to-date before children,
//   achieving zero dynamic allocations per frame once Reserve() has warmed the scratch buffers.
class CTransformHierarchy
{
public:
  static constexpr uint32_t kDefaultMaxDepth = 64u;
  static constexpr uint32_t kDefaultParallelBatchSize = 64u;

  CTransformHierarchy() noexcept = default;
  ~CTransformHierarchy() noexcept = default;

  CTransformHierarchy(const CTransformHierarchy&) = delete;
  CTransformHierarchy& operator=(const CTransformHierarchy&) = delete;

  CTransformHierarchy(CTransformHierarchy&& _oOther) noexcept = default;
  CTransformHierarchy& operator=(CTransformHierarchy&& _oOther) noexcept = default;

  // ---------------------------------------------------------------------------
  // Local Mutation Helpers (Dirty-Flag Activating)
  // ---------------------------------------------------------------------------

  static void SetLocalPosition(Transform& _rTransform, const core::math::Vec3& _v3Position) noexcept;
  static bool SetLocalPosition(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      const core::math::Vec3& _v3Position) noexcept;

  static void SetLocalRotation(Transform& _rTransform, const core::math::Quat& _qRotation) noexcept;
  static bool SetLocalRotation(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      const core::math::Quat& _qRotation) noexcept;

  static void SetLocalScale(Transform& _rTransform, const core::math::Vec3& _v3Scale) noexcept;
  static bool SetLocalScale(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      const core::math::Vec3& _v3Scale) noexcept;

  static void SetLocalTRS(
      Transform& _rTransform,
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation,
      const core::math::Vec3& _v3Scale) noexcept;
  static bool SetLocalTRS(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation,
      const core::math::Vec3& _v3Scale) noexcept;

  static void TranslateLocal(Transform& _rTransform, const core::math::Vec3& _v3Delta) noexcept;
  static bool TranslateLocal(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      const core::math::Vec3& _v3Delta) noexcept;

  static void RotateLocal(Transform& _rTransform, const core::math::Quat& _qDeltaRotation) noexcept;
  static bool RotateLocal(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      const core::math::Quat& _qDeltaRotation) noexcept;

  static void MarkDirty(
      Transform& _rTransform,
      ETransformDirtyFlags _eFlags = ETransformDirtyFlags::All) noexcept;
  static bool MarkDirty(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      ETransformDirtyFlags _eFlags = ETransformDirtyFlags::All) noexcept;

  // ---------------------------------------------------------------------------
  // Safe Intrusive Hierarchy Operations
  // ---------------------------------------------------------------------------

  // Links _hChild under _hNewParent. Passing Entity::Invalid() as _hNewParent detaches _hChild.
  // Rejects dead/missing transforms, self-parenting (_hChild == _hNewParent), and cycles
  // (IsAncestorOf(_rRegistry, _hChild, _hNewParent)).
  // When _bKeepWorldPosition is true, adjusts _hChild's local TRS so its world transform is preserved.
  static bool SetParent(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hChild,
      ecs::Entity _hNewParent,
      bool _bKeepWorldPosition = false) noexcept;

  // Unlinks _hChild from its current parent (safely handling an already-destroyed parent),
  // resets _hChild's subtree depth starting from 0, and marks world transforms dirty.
  static bool DetachFromParent(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hChild,
      bool _bKeepWorldPosition = false) noexcept;

  // Returns true iff _hCandidateAncestor is a strict ancestor of _hEntity in _rRegistry.
  // Bounded against malformed cycles and tolerant of invalid or destroyed handles.
  [[nodiscard]] static bool IsAncestorOf(
      const ecs::CRegistry& _rRegistry,
      ecs::Entity _hCandidateAncestor,
      ecs::Entity _hEntity) noexcept;

  // Iteratively updates m_uDepth across _hSubtreeRoot and all of its live descendants
  // starting at _uRootDepth, pruning dead child links and marking ETransformDirtyFlags::World.
  static void RecalculateSubtreeDepth(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hSubtreeRoot,
      uint16_t _uRootDepth) noexcept;

  // ---------------------------------------------------------------------------
  // Top-Down Depth-Sorted DOD Propagation
  // ---------------------------------------------------------------------------

  // Preallocates counting-sort and dirty-propagation scratch buffers for _uCapacity transforms
  // and hierarchy depths up to _uMaxDepth so UpdateWorldTransforms allocates zero heap memory.
  void Reserve(uint32_t _uCapacity, uint32_t _uMaxDepth = kDefaultMaxDepth);

  // Propagates dirty transforms top-down by depth (0, 1, 2, ...):
  // 1. Repairs any orphaned transforms whose parent entity/component was destroyed in _rRegistry.
  // 2. Buckets dense Transform indices by m_uDepth in O(N + D).
  // 3. Recomputes m_m4LocalMatrix only when ETransformDirtyFlags::Local is set.
  // 4. Recomputes m_m4WorldMatrix only when Local/World is dirty or the parent updated this pass.
  // 5. Clears m_uDirtyFlags on all processed transforms.
  void UpdateWorldTransforms(ecs::CRegistry& _rRegistry);

  // Parallel top-down depth-sorted propagation dispatched over _rJobSystem (one ParallelFor
  // barrier per hierarchy depth level 0 .. maxDepth). Every node at depth D reads only finalized
  // parent matrices from depth D - 1 and writes exclusively to its own Transform slot, avoiding
  // data races and producing results 100% bit-identical to the sequential overload.
  // Levels with count <= _uBatchSize (or single-threaded / uninitialized _rJobSystem) run inline.
  void UpdateWorldTransforms(
      ecs::CRegistry& _rRegistry,
      core::jobs::CJobSystem& _rJobSystem,
      uint32_t _uBatchSize = kDefaultParallelBatchSize);

  // Telemetry from the most recent UpdateWorldTransforms() pass (useful for profiling and tests).
  [[nodiscard]] uint32_t LastLocalRecomputeCount() const noexcept;
  [[nodiscard]] uint32_t LastWorldRecomputeCount() const noexcept;
  [[nodiscard]] uint16_t LastMaxDepth() const noexcept;

private:
  static void UnlinkFromParentInternal(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hChild,
      Transform& _rChildTransform) noexcept;

  std::vector<uint32_t> m_vctDepthCounts;
  std::vector<uint32_t> m_vctDepthOffsets;
  std::vector<uint32_t> m_vctDepthWriteCursors;
  std::vector<uint32_t> m_vctSortedDenseIndices;
  std::vector<uint8_t> m_vctWorldUpdatedThisPass;

  uint32_t m_uLastLocalRecomputeCount = 0u;
  uint32_t m_uLastWorldRecomputeCount = 0u;
  uint16_t m_uLastMaxDepth = 0u;
};

using TransformHierarchy = CTransformHierarchy;

} // namespace scene
