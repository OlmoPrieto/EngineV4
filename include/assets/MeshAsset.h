#pragma once

#include "assets/AssetTypes.h"
#include "core/math/AABB.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "scene/SceneHandles.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace assets
{

// Interleaved GPU-ready static mesh vertex normalized to Right-Handed Y-Up coordinates.
// Tightly packed to 48 bytes (16-byte aligned) with zero implicit padding:
// - m_v3Position : offset  0, 12 bytes
// - m_v3Normal   : offset 12, 12 bytes
// - m_v2Uv       : offset 24,  8 bytes
// - m_v4Tangent  : offset 32, 16 bytes (xyz = unit tangent, w = bitangent handedness +1/-1)
struct MeshVertex
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  core::math::Vec3 m_v3Normal = core::math::Vec3::Up();
  core::math::Vec2 m_v2Uv = core::math::Vec2::Zero();
  core::math::Vec4 m_v4Tangent = core::math::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
};

static_assert(offsetof(MeshVertex, m_v3Position) == 0u, "MeshVertex position offset must be 0.");
static_assert(offsetof(MeshVertex, m_v3Normal) == 12u, "MeshVertex normal offset must be 12.");
static_assert(offsetof(MeshVertex, m_v2Uv) == 24u, "MeshVertex uv offset must be 24.");
static_assert(offsetof(MeshVertex, m_v4Tangent) == 32u, "MeshVertex tangent offset must be 32.");
static_assert(sizeof(MeshVertex) == 48u, "MeshVertex must be tightly packed to 48 bytes.");
static_assert(alignof(MeshVertex) == 16u, "MeshVertex alignment must be 16 bytes.");

// Contiguous index range within MeshAsset corresponding to a single draw primitive / material slot.
struct MeshSubmesh
{
  uint32_t m_uFirstIndex = 0u;
  uint32_t m_uIndexCount = 0u;
  uint32_t m_uBaseVertex = 0u;
  uint32_t m_uMaterialSlot = 0u;
  core::math::AABB m_oLocalBounds = core::math::AABB::Empty();
};

static_assert(sizeof(MeshSubmesh) == 40u, "MeshSubmesh must be tightly packed to 40 bytes.");
static_assert(alignof(MeshSubmesh) == 4u, "MeshSubmesh alignment must be 4 bytes.");

// Normalized internal mesh representation produced by all geometry importers
// (.gltf/.glb, .fbx, .obj) in Right-Handed Y-Up space with CCW front-face winding.
struct MeshAsset
{
  std::vector<MeshVertex> m_vctVertices;
  std::vector<uint32_t> m_vctIndices;
  std::vector<MeshSubmesh> m_vctSubmeshes;
  core::math::AABB m_oLocalBounds = core::math::AABB::Empty();

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] uint32_t VertexCount() const noexcept;
  [[nodiscard]] uint32_t IndexCount() const noexcept;
  [[nodiscard]] uint32_t TriangleCount() const noexcept;
  [[nodiscard]] uint32_t SubmeshCount() const noexcept;

  void Clear() noexcept;

  // Recomputes m_oLocalBounds from m_vctVertices and each submesh's local bounds from its index range.
  void RecalculateBounds() noexcept;

  // Computes area-weighted smooth normals (Right-Handed CCW) for vertices with near-zero normals.
  void GenerateMissingNormals() noexcept;

  // Computes orthonormal Gram-Schmidt tangents and bitangent handedness (w = +1/-1) for vertices
  // with near-zero tangents, using UV derivatives with a deterministic fallback basis.
  void GenerateMissingTangents() noexcept;

  // Runs normal generation (if missing), tangent generation (if missing), and local AABB calculation.
  void Finalize() noexcept;
};

} // namespace assets

// Binds assets::MeshAsset directly to scene::MeshHandle (scene::MeshTag).
ASSETS_BIND_HANDLE_TAG(assets::MeshAsset, scene::MeshTag)
