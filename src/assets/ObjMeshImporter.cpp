#include "assets/ObjMeshImporter.h"

#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

#include <tiny_obj_c.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace assets
{

namespace
{

struct ObjVertexKey
{
  int32_t m_iVertexIndex = -1;
  int32_t m_iNormalIndex = -1;
  int32_t m_iTexcoordIndex = -1;

  [[nodiscard]] bool operator==(const ObjVertexKey& _rOther) const noexcept
  {
    return m_iVertexIndex == _rOther.m_iVertexIndex &&
           m_iNormalIndex == _rOther.m_iNormalIndex &&
           m_iTexcoordIndex == _rOther.m_iTexcoordIndex;
  }
};

struct ObjVertexKeyHash
{
  [[nodiscard]] size_t operator()(const ObjVertexKey& _rKey) const noexcept
  {
    uint64_t uHash = static_cast<uint64_t>(static_cast<uint32_t>(_rKey.m_iVertexIndex));
    uHash ^= static_cast<uint64_t>(static_cast<uint32_t>(_rKey.m_iNormalIndex)) +
             0x9e3779b97f4a7c15ull + (uHash << 6u) + (uHash >> 2u);
    uHash ^= static_cast<uint64_t>(static_cast<uint32_t>(_rKey.m_iTexcoordIndex)) +
             0x9e3779b97f4a7c15ull + (uHash << 6u) + (uHash >> 2u);
    return static_cast<size_t>(uHash);
  }
};

class CObjSceneGuard
{
public:
  explicit CObjSceneGuard(tobj_scene_f& _rScene) noexcept
    : m_rScene(_rScene)
  {
  }

  ~CObjSceneGuard() noexcept
  {
    tobj_scene_free_f(&m_rScene);
  }

  CObjSceneGuard(const CObjSceneGuard&) = delete;
  CObjSceneGuard& operator=(const CObjSceneGuard&) = delete;

private:
  tobj_scene_f& m_rScene;
};

} // namespace

bool CObjMeshImporter::ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh)
{
  _rOutMesh.Clear();

  if (_sFilePath.empty())
  {
    return false;
  }

  const std::string sPath(_sFilePath);

  tobj_load_config oConfig = tobj_default_config();
  oConfig.triangulate = false;
  oConfig.store_vertex_colors = false;
  oConfig.vertex_color_fallback = false;

  tobj_scene_f oScene{};
  const tobj_result eResult = tobj_load_obj_from_file_f(&oScene, sPath.c_str(), &oConfig, nullptr);
  CObjSceneGuard oSceneGuard(oScene);

  if (eResult != TOBJ_OK)
  {
    return false;
  }

  const size_t uPositionCount = oScene.attrib.vertices.count / 3u;
  const size_t uNormalCount = oScene.attrib.normals.count / 3u;
  const size_t uTexcoordCount = oScene.attrib.texcoords.count / 2u;

  if (uPositionCount == 0u || oScene.num_shapes == 0u || oScene.shapes == nullptr)
  {
    return false;
  }

  std::unordered_map<ObjVertexKey, uint32_t, ObjVertexKeyHash> dctVertexCache;
  std::map<uint32_t, std::vector<uint32_t>> dctMaterialIndices;
  std::vector<uint32_t> vctFaceCornerIndices;

  const auto ResolveVertex = [&](const tobj_index& _rCorner, uint32_t& _rOutVertexIndex) -> bool
  {
    if (_rCorner.vertex_index < 0 || static_cast<size_t>(_rCorner.vertex_index) >= uPositionCount)
    {
      return false;
    }

    const int32_t iNormalIndex =
        (_rCorner.normal_index >= 0 && static_cast<size_t>(_rCorner.normal_index) < uNormalCount)
            ? static_cast<int32_t>(_rCorner.normal_index)
            : -1;
    const int32_t iTexcoordIndex =
        (_rCorner.texcoord_index >= 0 && static_cast<size_t>(_rCorner.texcoord_index) < uTexcoordCount)
            ? static_cast<int32_t>(_rCorner.texcoord_index)
            : -1;

    const ObjVertexKey oKey{
        static_cast<int32_t>(_rCorner.vertex_index),
        iNormalIndex,
        iTexcoordIndex};

    const auto itFound = dctVertexCache.find(oKey);
    if (itFound != dctVertexCache.end())
    {
      _rOutVertexIndex = itFound->second;
      return true;
    }

    const size_t uPosOffset = static_cast<size_t>(oKey.m_iVertexIndex) * 3u;
    MeshVertex oVertex{};
    oVertex.m_v3Position = core::math::Vec3(
        oScene.attrib.vertices.ptr[uPosOffset + 0u],
        oScene.attrib.vertices.ptr[uPosOffset + 1u],
        oScene.attrib.vertices.ptr[uPosOffset + 2u]);

    if (oKey.m_iNormalIndex >= 0)
    {
      const size_t uNormOffset = static_cast<size_t>(oKey.m_iNormalIndex) * 3u;
      oVertex.m_v3Normal = core::math::Vec3(
          oScene.attrib.normals.ptr[uNormOffset + 0u],
          oScene.attrib.normals.ptr[uNormOffset + 1u],
          oScene.attrib.normals.ptr[uNormOffset + 2u]);
    }
    else
    {
      oVertex.m_v3Normal = core::math::Vec3::Zero();
    }

    if (oKey.m_iTexcoordIndex >= 0)
    {
      const size_t uUvOffset = static_cast<size_t>(oKey.m_iTexcoordIndex) * 2u;
      oVertex.m_v2Uv = core::math::Vec2(
          oScene.attrib.texcoords.ptr[uUvOffset + 0u],
          oScene.attrib.texcoords.ptr[uUvOffset + 1u]);
    }
    else
    {
      oVertex.m_v2Uv = core::math::Vec2::Zero();
    }

    oVertex.m_v4Tangent = core::math::Vec4::Zero();

    const uint32_t uNewIndex = static_cast<uint32_t>(_rOutMesh.m_vctVertices.size());
    _rOutMesh.m_vctVertices.push_back(oVertex);
    dctVertexCache.emplace(oKey, uNewIndex);
    _rOutVertexIndex = uNewIndex;
    return true;
  };

  for (size_t uShapeIdx = 0u; uShapeIdx < oScene.num_shapes; ++uShapeIdx)
  {
    const tobj_mesh_f& rMesh = oScene.shapes[uShapeIdx].mesh;
    if (rMesh.num_faces == 0u || rMesh.num_face_vertices == nullptr || rMesh.indices == nullptr)
    {
      continue;
    }

    size_t uIndexOffset = 0u;
    for (size_t uFaceIdx = 0u; uFaceIdx < rMesh.num_faces; ++uFaceIdx)
    {
      const uint32_t uFaceVerts = static_cast<uint32_t>(rMesh.num_face_vertices[uFaceIdx]);
      if (uIndexOffset + uFaceVerts > rMesh.num_indices)
      {
        _rOutMesh.Clear();
        return false;
      }

      if (uFaceVerts < 3u)
      {
        uIndexOffset += uFaceVerts;
        continue;
      }

      vctFaceCornerIndices.clear();
      vctFaceCornerIndices.reserve(uFaceVerts);

      bool bFaceValid = true;
      for (uint32_t uCorner = 0u; uCorner < uFaceVerts; ++uCorner)
      {
        uint32_t uResolvedIdx = 0u;
        if (!ResolveVertex(rMesh.indices[uIndexOffset + uCorner], uResolvedIdx))
        {
          bFaceValid = false;
          break;
        }
        vctFaceCornerIndices.push_back(uResolvedIdx);
      }

      uIndexOffset += uFaceVerts;
      if (!bFaceValid)
      {
        continue;
      }

      const int32_t iRawMaterialId = (rMesh.material_ids != nullptr) ? rMesh.material_ids[uFaceIdx] : -1;
      const uint32_t uMaterialSlot = (iRawMaterialId >= 0) ? static_cast<uint32_t>(iRawMaterialId) : 0u;
      std::vector<uint32_t>& rBucketIndices = dctMaterialIndices[uMaterialSlot];

      // CCW fan triangulation: (v0, v[i], v[i + 1]) for i in [1, arity - 2].
      const uint32_t uRootVertex = vctFaceCornerIndices[0u];
      for (uint32_t uCorner = 1u; uCorner + 1u < uFaceVerts; ++uCorner)
      {
        rBucketIndices.push_back(uRootVertex);
        rBucketIndices.push_back(vctFaceCornerIndices[uCorner]);
        rBucketIndices.push_back(vctFaceCornerIndices[uCorner + 1u]);
      }
    }
  }

  size_t uTotalIndices = 0u;
  for (const auto& rPair : dctMaterialIndices)
  {
    uTotalIndices += rPair.second.size();
  }

  if (uTotalIndices == 0u || _rOutMesh.m_vctVertices.empty())
  {
    _rOutMesh.Clear();
    return false;
  }

  _rOutMesh.m_vctIndices.reserve(uTotalIndices);
  _rOutMesh.m_vctSubmeshes.reserve(dctMaterialIndices.size());

  for (const auto& rPair : dctMaterialIndices)
  {
    const std::vector<uint32_t>& rBucketIndices = rPair.second;
    if (rBucketIndices.empty())
    {
      continue;
    }

    MeshSubmesh oSubmesh{};
    oSubmesh.m_uFirstIndex = static_cast<uint32_t>(_rOutMesh.m_vctIndices.size());
    oSubmesh.m_uIndexCount = static_cast<uint32_t>(rBucketIndices.size());
    oSubmesh.m_uBaseVertex = 0u;
    oSubmesh.m_uMaterialSlot = rPair.first;

    _rOutMesh.m_vctIndices.insert(_rOutMesh.m_vctIndices.end(), rBucketIndices.begin(), rBucketIndices.end());
    _rOutMesh.m_vctSubmeshes.push_back(oSubmesh);
  }

  _rOutMesh.Finalize();
  return !_rOutMesh.IsEmpty();
}

} // namespace assets
