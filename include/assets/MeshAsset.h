#pragma once

#include "assets/AssetTypes.h"
#include "core/math/AABB.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "scene/SceneHandles.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace assets
{

// Maximum bone influences per vertex (glTF 2.0 JOINTS_0 / WEIGHTS_0 contract).
inline constexpr uint32_t kMaxVertexBoneInfluences = 4u;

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

// Per-vertex skeletal skinning weights and joint indices (JOINTS_0 / WEIGHTS_0, glTF 2.0 / FBX).
// Stored in an optional parallel channel on MeshAsset so static meshes pay zero extra vertex memory.
// Tightly packed to 32 bytes (16-byte aligned) with explicit padding:
// - m_v4Weights : offset  0, 16 bytes (normalized non-negative weights summing to 1.0f)
// - m_auJoints  : offset 16,  8 bytes (4 joint indices matching SkeletonAsset joint order 1:1)
// - m_auPad     : offset 24,  8 bytes (explicit zero padding)
struct alignas(16) MeshSkinData
{
  core::math::Vec4 m_v4Weights = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
  uint16_t m_auJoints[kMaxVertexBoneInfluences] = {0u, 0u, 0u, 0u};
  uint32_t m_auPad[2] = {0u, 0u};

  // Clamps weights to >= 0 (treating non-finite values as 0) and normalizes so sum == 1.0f.
  // Falls back to weight (1, 0, 0, 0) on joint 0 when all weights are zero or non-finite.
  void NormalizeWeights() noexcept;
};

static_assert(offsetof(MeshSkinData, m_v4Weights) == 0u, "MeshSkinData weights offset must be 0.");
static_assert(offsetof(MeshSkinData, m_auJoints) == 16u, "MeshSkinData joints offset must be 16.");
static_assert(offsetof(MeshSkinData, m_auPad) == 24u, "MeshSkinData pad offset must be 24.");
static_assert(sizeof(MeshSkinData) == 32u, "MeshSkinData must be tightly packed to 32 bytes.");
static_assert(alignof(MeshSkinData) == 16u, "MeshSkinData alignment must be 16 bytes.");
static_assert(std::is_trivially_copyable_v<MeshSkinData> && std::is_standard_layout_v<MeshSkinData>,
              "MeshSkinData must be trivially copyable and standard-layout.");

// Interleaved GPU-ready skinned mesh vertex (single vertex stream for Vulkan & Metal pipelines).
// Shares the exact 48-byte MeshVertex prefix (locations 0..3) and appends JOINTS_0 / WEIGHTS_0:
// - location 0 : m_v3Position (Float3,  offset  0, 12 bytes)
// - location 1 : m_v3Normal   (Float3,  offset 12, 12 bytes)
// - location 2 : m_v2Uv       (Float2,  offset 24,  8 bytes)
// - location 3 : m_v4Tangent  (Float4,  offset 32, 16 bytes)
// - location 4 : m_auJoints   (UShort4, offset 48,  8 bytes) -> GLSL uvec4 / MSL ushort4
// - explicit pad              (         offset 56,  8 bytes)
// - location 5 : m_v4Weights  (Float4,  offset 64, 16 bytes) -> GLSL vec4  / MSL float4
struct alignas(16) SkinnedMeshVertex
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  core::math::Vec3 m_v3Normal = core::math::Vec3::Up();
  core::math::Vec2 m_v2Uv = core::math::Vec2::Zero();
  core::math::Vec4 m_v4Tangent = core::math::Vec4(1.0f, 0.0f, 0.0f, 1.0f);
  uint16_t m_auJoints[kMaxVertexBoneInfluences] = {0u, 0u, 0u, 0u};
  uint32_t m_auPad[2] = {0u, 0u};
  core::math::Vec4 m_v4Weights = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
};

static_assert(offsetof(SkinnedMeshVertex, m_v3Position) == 0u, "SkinnedMeshVertex position offset must be 0.");
static_assert(offsetof(SkinnedMeshVertex, m_v3Normal) == 12u, "SkinnedMeshVertex normal offset must be 12.");
static_assert(offsetof(SkinnedMeshVertex, m_v2Uv) == 24u, "SkinnedMeshVertex uv offset must be 24.");
static_assert(offsetof(SkinnedMeshVertex, m_v4Tangent) == 32u, "SkinnedMeshVertex tangent offset must be 32.");
static_assert(offsetof(SkinnedMeshVertex, m_auJoints) == 48u, "SkinnedMeshVertex joints offset must be 48.");
static_assert(offsetof(SkinnedMeshVertex, m_auPad) == 56u, "SkinnedMeshVertex pad offset must be 56.");
static_assert(offsetof(SkinnedMeshVertex, m_v4Weights) == 64u, "SkinnedMeshVertex weights offset must be 64.");
static_assert(sizeof(SkinnedMeshVertex) == 80u, "SkinnedMeshVertex must be tightly packed to 80 bytes.");
static_assert(alignof(SkinnedMeshVertex) == 16u, "SkinnedMeshVertex alignment must be 16 bytes.");
static_assert(std::is_trivially_copyable_v<SkinnedMeshVertex> && std::is_standard_layout_v<SkinnedMeshVertex>,
              "SkinnedMeshVertex must be trivially copyable and standard-layout.");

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
  // Optional per-vertex skinning attributes (empty for static meshes; size() == m_vctVertices.size() when skinned).
  std::vector<MeshSkinData> m_vctSkinData;
  std::vector<uint32_t> m_vctIndices;
  std::vector<MeshSubmesh> m_vctSubmeshes;
  core::math::AABB m_oLocalBounds = core::math::AABB::Empty();

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] bool HasSkinning() const noexcept;
  [[nodiscard]] uint32_t VertexCount() const noexcept;
  [[nodiscard]] uint32_t IndexCount() const noexcept;
  [[nodiscard]] uint32_t TriangleCount() const noexcept;
  [[nodiscard]] uint32_t SubmeshCount() const noexcept;

  void Clear() noexcept;

  // Normalizes every entry in m_vctSkinData so its 4 bone weights are finite, non-negative, and sum to 1.0f.
  void NormalizeSkinWeights() noexcept;

  // Interleaves m_vctVertices and m_vctSkinData into a contiguous SkinnedMeshVertex stream
  // ready for GPU vertex buffer upload. If HasSkinning() is false, fills default (joint 0, weight 1).
  void BuildSkinnedVertices(std::vector<SkinnedMeshVertex>& _rOutVertices) const;

  // Recomputes m_oLocalBounds from m_vctVertices and each submesh's local bounds from its index range.
  void RecalculateBounds() noexcept;

  // Computes area-weighted smooth normals (Right-Handed CCW) for vertices with near-zero normals.
  void GenerateMissingNormals() noexcept;

  // Computes orthonormal Gram-Schmidt tangents and bitangent handedness (w = +1/-1) for vertices
  // with near-zero tangents, using UV derivatives with a deterministic fallback basis.
  void GenerateMissingTangents() noexcept;

  // Runs normal generation (if missing), tangent generation (if missing), skin weight normalization
  // (if skinned), and local AABB calculation.
  void Finalize() noexcept;
};

} // namespace assets

// Binds assets::MeshAsset directly to scene::MeshHandle (scene::MeshTag).
ASSETS_BIND_HANDLE_TAG(assets::MeshAsset, scene::MeshTag)
