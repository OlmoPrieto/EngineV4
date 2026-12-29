#pragma once

#include "scene/SceneHandles.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace scene
{

// Sentinel palette offset indicating that no GPU skinning palette slice has been assigned
// for this component in the current frame (e.g. missing skeleton, invisible, or budget overflow).
inline constexpr uint32_t kInvalidSkinningPaletteOffset = 0xFFFFFFFFu;

// Renderable skeletal-animated mesh component referencing subsystem-owned mesh, material,
// skeleton, and animation clip pools via 32-bit generational handles (zero GPU pointers or heap data).
//
// Layout (44 bytes, 4-byte aligned, standard-layout, trivially copyable for ECS_FIELD reflection):
// - Separate from scene::MeshRenderer so static render passes iterate View<Transform, MeshRenderer>
//   with zero branching while CSkinningSystem evaluates CSparseSet<SkinnedMeshRenderer> densely
//   via CJobSystem::ParallelFor (F5-02).
// - m_uPaletteOffset and m_uJointCount are transient per-frame fields populated by CSkinningSystem
//   pointing into the frame's flat GPU skinning matrix SSBO (in mat4 units).
struct SkinnedMeshRenderer
{
  MeshHandle m_hMesh = MeshHandle::Invalid();
  MaterialHandle m_hMaterial = MaterialHandle::Invalid();
  SkeletonHandle m_hSkeleton = SkeletonHandle::Invalid();
  AnimationClipHandle m_hClip = AnimationClipHandle::Invalid();

  float m_fPlaybackTime = 0.0f;
  float m_fPlaybackSpeed = 1.0f;
  uint32_t m_uLayerMask = 0xFFFFFFFFu;

  // Per-frame slice into the global skinning SSBO (offset in mat4 elements, populated by CSkinningSystem).
  uint32_t m_uPaletteOffset = kInvalidSkinningPaletteOffset;
  uint32_t m_uJointCount = 0u;

  bool m_bPlaying = true;
  bool m_bLoop = true;
  bool m_bVisible = true;
  bool m_bCastShadows = true;
  bool m_bReceiveShadows = true;
  uint8_t m_auPad[3] = {0u, 0u, 0u};

  [[nodiscard]] constexpr bool HasValidPaletteSlice() const noexcept
  {
    return m_uPaletteOffset != kInvalidSkinningPaletteOffset && m_uJointCount > 0u;
  }
};

static_assert(sizeof(SkinnedMeshRenderer) == 44u,
              "scene::SkinnedMeshRenderer must remain compact (44 bytes).");
static_assert(alignof(SkinnedMeshRenderer) == 4u,
              "scene::SkinnedMeshRenderer alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<SkinnedMeshRenderer>,
              "scene::SkinnedMeshRenderer must be trivially copyable.");
static_assert(std::is_standard_layout_v<SkinnedMeshRenderer>,
              "scene::SkinnedMeshRenderer must have standard layout for offsetof reflection.");

} // namespace scene
