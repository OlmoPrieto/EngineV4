#include "assets/FbxMeshImporter.h"

#include "core/math/Mat4.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4100 4127 4201 4244 4267 4324 4458)
#endif
#include <ufbx.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace assets
{

namespace
{

constexpr float kMinDirectionLengthSq = 1.0e-10f;

class CFbxSceneGuard
{
public:
  explicit CFbxSceneGuard(ufbx_scene* _pScene) noexcept
    : m_pScene(_pScene)
  {
  }

  ~CFbxSceneGuard() noexcept
  {
    if (m_pScene != nullptr)
    {
      ufbx_free_scene(m_pScene);
    }
  }

  CFbxSceneGuard(const CFbxSceneGuard&) = delete;
  CFbxSceneGuard& operator=(const CFbxSceneGuard&) = delete;

private:
  ufbx_scene* m_pScene = nullptr;
};

struct FbxVertexKey
{
  uint32_t m_uPosIndex = UFBX_NO_INDEX;
  uint32_t m_uNormalIndex = UFBX_NO_INDEX;
  uint32_t m_uUvIndex = UFBX_NO_INDEX;
  uint32_t m_uTangentIndex = UFBX_NO_INDEX;
  uint32_t m_uBitangentIndex = UFBX_NO_INDEX;

  [[nodiscard]] bool operator==(const FbxVertexKey& _rOther) const noexcept
  {
    return m_uPosIndex == _rOther.m_uPosIndex &&
           m_uNormalIndex == _rOther.m_uNormalIndex &&
           m_uUvIndex == _rOther.m_uUvIndex &&
           m_uTangentIndex == _rOther.m_uTangentIndex &&
           m_uBitangentIndex == _rOther.m_uBitangentIndex;
  }
};

struct FbxVertexKeyHash
{
  [[nodiscard]] size_t operator()(const FbxVertexKey& _rKey) const noexcept
  {
    uint64_t uHash = static_cast<uint64_t>(_rKey.m_uPosIndex);
    uHash ^= static_cast<uint64_t>(_rKey.m_uNormalIndex) + 0x9e3779b97f4a7c15ull + (uHash << 6u) + (uHash >> 2u);
    uHash ^= static_cast<uint64_t>(_rKey.m_uUvIndex) + 0x9e3779b97f4a7c15ull + (uHash << 6u) + (uHash >> 2u);
    uHash ^= static_cast<uint64_t>(_rKey.m_uTangentIndex) + 0x9e3779b97f4a7c15ull + (uHash << 6u) + (uHash >> 2u);
    uHash ^= static_cast<uint64_t>(_rKey.m_uBitangentIndex) + 0x9e3779b97f4a7c15ull + (uHash << 6u) + (uHash >> 2u);
    return static_cast<size_t>(uHash);
  }
};

[[nodiscard]] core::math::Mat4 ToEngineMat4(const ufbx_matrix& _mSrc) noexcept
{
  return core::math::Mat4(
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[0].x),
          static_cast<float>(_mSrc.cols[0].y),
          static_cast<float>(_mSrc.cols[0].z),
          0.0f),
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[1].x),
          static_cast<float>(_mSrc.cols[1].y),
          static_cast<float>(_mSrc.cols[1].z),
          0.0f),
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[2].x),
          static_cast<float>(_mSrc.cols[2].y),
          static_cast<float>(_mSrc.cols[2].z),
          0.0f),
      core::math::Vec4(
          static_cast<float>(_mSrc.cols[3].x),
          static_cast<float>(_mSrc.cols[3].y),
          static_cast<float>(_mSrc.cols[3].z),
          1.0f));
}

[[nodiscard]] uint32_t SafeAttribValueIndex(const ufbx_vertex_vec3& _rAttrib, uint32_t _uCornerIndex) noexcept
{
  if (!_rAttrib.exists || _uCornerIndex >= _rAttrib.indices.count)
  {
    return UFBX_NO_INDEX;
  }
  const uint32_t uValueIdx = _rAttrib.indices.data[_uCornerIndex];
  return (uValueIdx < _rAttrib.values.count) ? uValueIdx : UFBX_NO_INDEX;
}

[[nodiscard]] uint32_t SafeAttribValueIndex(const ufbx_vertex_vec2& _rAttrib, uint32_t _uCornerIndex) noexcept
{
  if (!_rAttrib.exists || _uCornerIndex >= _rAttrib.indices.count)
  {
    return UFBX_NO_INDEX;
  }
  const uint32_t uValueIdx = _rAttrib.indices.data[_uCornerIndex];
  return (uValueIdx < _rAttrib.values.count) ? uValueIdx : UFBX_NO_INDEX;
}

[[nodiscard]] core::math::Vec3 ToEngineVec3(const ufbx_vec3& _vSrc) noexcept
{
  return core::math::Vec3(
      static_cast<float>(_vSrc.x),
      static_cast<float>(_vSrc.y),
      static_cast<float>(_vSrc.z));
}

[[nodiscard]] core::math::Vec2 ToEngineVec2(const ufbx_vec2& _vSrc) noexcept
{
  return core::math::Vec2(
      static_cast<float>(_vSrc.x),
      static_cast<float>(_vSrc.y));
}

[[nodiscard]] bool AppendFaceRangeAsSubmesh(
    const ufbx_mesh& _rFbxMesh,
    const uint32_t* _pFaceIndices,
    size_t _uFaceCount,
    bool _bSequentialFaces,
    uint32_t _uMaterialSlot,
    const core::math::Mat4& _m4World,
    const core::math::Mat4& _m4NormalMatrix,
    bool _bFlipWinding,
    std::vector<uint32_t>& _rTriCornerScratch,
    MeshAsset& _rOutMesh)
{
  if (_uFaceCount == 0u || !_rFbxMesh.vertex_position.exists)
  {
    return true;
  }

  std::unordered_map<FbxVertexKey, uint32_t, FbxVertexKeyHash> dctVertexCache;
  std::vector<uint32_t> vctSubmeshIndices;

  const auto ResolveCornerVertex = [&](uint32_t _uCornerIndex, uint32_t& _rOutVertexIndex) -> bool
  {
    const uint32_t uPosIdx = SafeAttribValueIndex(_rFbxMesh.vertex_position, _uCornerIndex);
    if (uPosIdx == UFBX_NO_INDEX)
    {
      return false;
    }

    const FbxVertexKey oKey{
        uPosIdx,
        SafeAttribValueIndex(_rFbxMesh.vertex_normal, _uCornerIndex),
        SafeAttribValueIndex(_rFbxMesh.vertex_uv, _uCornerIndex),
        SafeAttribValueIndex(_rFbxMesh.vertex_tangent, _uCornerIndex),
        SafeAttribValueIndex(_rFbxMesh.vertex_bitangent, _uCornerIndex)};

    const auto itFound = dctVertexCache.find(oKey);
    if (itFound != dctVertexCache.end())
    {
      _rOutVertexIndex = itFound->second;
      return true;
    }

    MeshVertex oVertex{};
    const core::math::Vec3 v3LocalPos = ToEngineVec3(_rFbxMesh.vertex_position.values.data[oKey.m_uPosIndex]);
    oVertex.m_v3Position = _m4World.TransformPoint(v3LocalPos);
    oVertex.m_v3Normal = core::math::Vec3::Zero();
    oVertex.m_v2Uv = core::math::Vec2::Zero();
    oVertex.m_v4Tangent = core::math::Vec4::Zero();

    if (oKey.m_uNormalIndex != UFBX_NO_INDEX)
    {
      const core::math::Vec3 v3LocalNorm =
          ToEngineVec3(_rFbxMesh.vertex_normal.values.data[oKey.m_uNormalIndex]);
      const core::math::Vec3 v3WorldNorm = _m4NormalMatrix.TransformDirection(v3LocalNorm);
      if (v3WorldNorm.LengthSquared() > kMinDirectionLengthSq)
      {
        oVertex.m_v3Normal = v3WorldNorm.Normalize();
      }
    }

    if (oKey.m_uUvIndex != UFBX_NO_INDEX)
    {
      oVertex.m_v2Uv = ToEngineVec2(_rFbxMesh.vertex_uv.values.data[oKey.m_uUvIndex]);
    }

    if (oKey.m_uTangentIndex != UFBX_NO_INDEX)
    {
      const core::math::Vec3 v3LocalTan =
          ToEngineVec3(_rFbxMesh.vertex_tangent.values.data[oKey.m_uTangentIndex]);
      const core::math::Vec3 v3WorldTan = _m4World.TransformDirection(v3LocalTan);
      if (v3WorldTan.LengthSquared() > kMinDirectionLengthSq)
      {
        const core::math::Vec3 v3UnitTan = v3WorldTan.Normalize();
        float fHandedness = _bFlipWinding ? -1.0f : 1.0f;

        if (oKey.m_uBitangentIndex != UFBX_NO_INDEX &&
            oVertex.m_v3Normal.LengthSquared() > kMinDirectionLengthSq)
        {
          const core::math::Vec3 v3LocalBitan =
              ToEngineVec3(_rFbxMesh.vertex_bitangent.values.data[oKey.m_uBitangentIndex]);
          const core::math::Vec3 v3WorldBitan = _m4World.TransformDirection(v3LocalBitan);
          if (v3WorldBitan.LengthSquared() > kMinDirectionLengthSq)
          {
            const float fDot = core::math::Dot(
                core::math::Cross(oVertex.m_v3Normal, v3UnitTan),
                v3WorldBitan);
            fHandedness = (fDot < 0.0f) ? -1.0f : 1.0f;
          }
        }

        oVertex.m_v4Tangent = core::math::Vec4(v3UnitTan, fHandedness);
      }
    }

    const uint32_t uNewIndex = static_cast<uint32_t>(_rOutMesh.m_vctVertices.size());
    _rOutMesh.m_vctVertices.push_back(oVertex);
    dctVertexCache.emplace(oKey, uNewIndex);
    _rOutVertexIndex = uNewIndex;
    return true;
  };

  for (size_t uIdx = 0u; uIdx < _uFaceCount; ++uIdx)
  {
    const uint32_t uFaceIndex = _bSequentialFaces ? static_cast<uint32_t>(uIdx) : _pFaceIndices[uIdx];
    if (uFaceIndex >= _rFbxMesh.faces.count)
    {
      return false;
    }

    const ufbx_face oFace = _rFbxMesh.faces.data[uFaceIndex];
    if (oFace.num_indices < 3u)
    {
      continue;
    }

    const size_t uRequiredCornerSlots = static_cast<size_t>(oFace.num_indices - 2u) * 3u;
    if (_rTriCornerScratch.size() < uRequiredCornerSlots)
    {
      _rTriCornerScratch.resize(uRequiredCornerSlots);
    }

    const uint32_t uTriCount = ufbx_triangulate_face(
        _rTriCornerScratch.data(),
        _rTriCornerScratch.size(),
        &_rFbxMesh,
        oFace);

    for (uint32_t uTri = 0u; uTri < uTriCount; ++uTri)
    {
      uint32_t uI0 = 0u;
      uint32_t uI1 = 0u;
      uint32_t uI2 = 0u;
      if (!ResolveCornerVertex(_rTriCornerScratch[uTri * 3u + 0u], uI0) ||
          !ResolveCornerVertex(_rTriCornerScratch[uTri * 3u + 1u], uI1) ||
          !ResolveCornerVertex(_rTriCornerScratch[uTri * 3u + 2u], uI2))
      {
        return false;
      }

      if (_bFlipWinding)
      {
        vctSubmeshIndices.push_back(uI0);
        vctSubmeshIndices.push_back(uI2);
        vctSubmeshIndices.push_back(uI1);
      }
      else
      {
        vctSubmeshIndices.push_back(uI0);
        vctSubmeshIndices.push_back(uI1);
        vctSubmeshIndices.push_back(uI2);
      }
    }
  }

  if (vctSubmeshIndices.empty())
  {
    return true;
  }

  MeshSubmesh oSubmesh{};
  oSubmesh.m_uFirstIndex = static_cast<uint32_t>(_rOutMesh.m_vctIndices.size());
  oSubmesh.m_uIndexCount = static_cast<uint32_t>(vctSubmeshIndices.size());
  oSubmesh.m_uBaseVertex = 0u;
  oSubmesh.m_uMaterialSlot = _uMaterialSlot;

  _rOutMesh.m_vctIndices.insert(
      _rOutMesh.m_vctIndices.end(),
      vctSubmeshIndices.begin(),
      vctSubmeshIndices.end());
  _rOutMesh.m_vctSubmeshes.push_back(oSubmesh);

  return true;
}

[[nodiscard]] bool AppendFbxMesh(
    const ufbx_mesh& _rFbxMesh,
    const core::math::Mat4& _m4World,
    MeshAsset& _rOutMesh)
{
  if (!_rFbxMesh.vertex_position.exists || _rFbxMesh.num_faces == 0u || _rFbxMesh.num_triangles == 0u)
  {
    return true;
  }

  const core::math::Vec3 v3C0 = _m4World.Column(0u).XYZ();
  const core::math::Vec3 v3C1 = _m4World.Column(1u).XYZ();
  const core::math::Vec3 v3C2 = _m4World.Column(2u).XYZ();
  const float fDet3 = core::math::Dot(v3C0, core::math::Cross(v3C1, v3C2));
  const bool bFlipWinding = (fDet3 < 0.0f);

  const core::math::Mat4 m4Linear(
      core::math::Vec4(v3C0, 0.0f),
      core::math::Vec4(v3C1, 0.0f),
      core::math::Vec4(v3C2, 0.0f),
      core::math::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
  core::math::Mat4 m4InvLinear = core::math::Mat4::Identity();
  const core::math::Mat4 m4NormalMatrix =
      m4Linear.TryInverse(m4InvLinear) ? m4InvLinear.Transpose() : m4Linear;

  std::vector<uint32_t> vctTriCornerScratch(_rFbxMesh.max_face_triangles * 3u);

  if (_rFbxMesh.material_parts.count > 0u)
  {
    for (size_t uPartIdx = 0u; uPartIdx < _rFbxMesh.material_parts.count; ++uPartIdx)
    {
      const ufbx_mesh_part& rPart = _rFbxMesh.material_parts.data[uPartIdx];
      if (rPart.num_triangles == 0u || rPart.face_indices.count == 0u)
      {
        continue;
      }

      if (!AppendFaceRangeAsSubmesh(
              _rFbxMesh,
              rPart.face_indices.data,
              rPart.face_indices.count,
              false,
              rPart.index,
              _m4World,
              m4NormalMatrix,
              bFlipWinding,
              vctTriCornerScratch,
              _rOutMesh))
      {
        return false;
      }
    }
  }
  else
  {
    if (!AppendFaceRangeAsSubmesh(
            _rFbxMesh,
            nullptr,
            _rFbxMesh.faces.count,
            true,
            0u,
            _m4World,
            m4NormalMatrix,
            bFlipWinding,
            vctTriCornerScratch,
            _rOutMesh))
    {
      return false;
    }
  }

  return true;
}

} // namespace

bool CFbxMeshImporter::ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh)
{
  _rOutMesh.Clear();

  if (_sFilePath.empty())
  {
    return false;
  }

  ufbx_load_opts oLoadOpts{};
  oLoadOpts.target_axes = ufbx_axes_right_handed_y_up;
  oLoadOpts.target_unit_meters = static_cast<ufbx_real>(1.0);
  oLoadOpts.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;
  oLoadOpts.load_external_files = false;
  oLoadOpts.ignore_animation = true;
  oLoadOpts.ignore_embedded = true;
  oLoadOpts.skip_mesh_parts = false;

  ufbx_error oError{};
  ufbx_scene* pScene = ufbx_load_file_len(_sFilePath.data(), _sFilePath.size(), &oLoadOpts, &oError);
  CFbxSceneGuard oSceneGuard(pScene);

  if (pScene == nullptr)
  {
    return false;
  }

  bool bImportOk = true;
  bool bFoundNodeWithMesh = false;

  for (size_t uNodeIdx = 0u; uNodeIdx < pScene->nodes.count; ++uNodeIdx)
  {
    const ufbx_node* pNode = pScene->nodes.data[uNodeIdx];
    if (pNode == nullptr || pNode->mesh == nullptr)
    {
      continue;
    }

    bFoundNodeWithMesh = true;
    if (!AppendFbxMesh(*pNode->mesh, ToEngineMat4(pNode->geometry_to_world), _rOutMesh))
    {
      bImportOk = false;
      break;
    }
  }

  if (bImportOk && !bFoundNodeWithMesh)
  {
    for (size_t uMeshIdx = 0u; uMeshIdx < pScene->meshes.count; ++uMeshIdx)
    {
      const ufbx_mesh* pMesh = pScene->meshes.data[uMeshIdx];
      if (pMesh == nullptr)
      {
        continue;
      }

      if (!AppendFbxMesh(*pMesh, core::math::Mat4::Identity(), _rOutMesh))
      {
        bImportOk = false;
        break;
      }
    }
  }

  if (!bImportOk || _rOutMesh.IsEmpty())
  {
    _rOutMesh.Clear();
    return false;
  }

  _rOutMesh.Finalize();
  return !_rOutMesh.IsEmpty();
}

} // namespace assets
