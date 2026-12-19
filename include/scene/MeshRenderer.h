#pragma once

#include "scene/SceneHandles.h"

#include <cstdint>
#include <type_traits>

namespace scene
{

// Renderable static/rigid mesh component referencing subsystem-owned geometry and material pools.
// Contains strictly generational handles and flat render visibility/shadow flags (zero GPU pointers).
struct MeshRenderer
{
  MeshHandle m_hMesh = MeshHandle::Invalid();
  MaterialHandle m_hMaterial = MaterialHandle::Invalid();
  uint32_t m_uLayerMask = 0xFFFFFFFFu;
  bool m_bVisible = true;
  bool m_bCastShadows = true;
  bool m_bReceiveShadows = true;
};

static_assert(sizeof(MeshRenderer) == 16,
              "scene::MeshRenderer must remain compact (16 bytes).");
static_assert(alignof(MeshRenderer) == 4,
              "scene::MeshRenderer alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<MeshRenderer>,
              "scene::MeshRenderer must be trivially copyable.");
static_assert(std::is_standard_layout_v<MeshRenderer>,
              "scene::MeshRenderer must have standard layout for offsetof reflection.");

} // namespace scene
