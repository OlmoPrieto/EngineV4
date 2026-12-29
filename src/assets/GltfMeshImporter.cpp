#include "assets/GltfMeshImporter.h"

#include "core/math/Mat4.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4100 4127 4244 4267 4324 4458)
#endif
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace assets
{

namespace
{

constexpr float kMinDirectionLengthSq = 1.0e-10f;

[[nodiscard]] bool IsAccessorBoundsValid(
    const fastgltf::Asset& _rAsset,
    const fastgltf::Accessor& _rAccessor) noexcept
{
#ifdef ENGINE_FASTGLTF_LEGACY_V08
  (void)_rAsset;
  (void)_rAccessor;
  return true;
#else
  return fastgltf::validateAccessorBounds(_rAsset, _rAccessor) == fastgltf::Error::None;
#endif
}

[[nodiscard]] core::math::Mat4 ToEngineMat4(const fastgltf::math::fmat4x4& _m4Src) noexcept
{
  return core::math::Mat4(
      core::math::Vec4(_m4Src.col(0)[0], _m4Src.col(0)[1], _m4Src.col(0)[2], _m4Src.col(0)[3]),
      core::math::Vec4(_m4Src.col(1)[0], _m4Src.col(1)[1], _m4Src.col(1)[2], _m4Src.col(1)[3]),
      core::math::Vec4(_m4Src.col(2)[0], _m4Src.col(2)[1], _m4Src.col(2)[2], _m4Src.col(2)[3]),
      core::math::Vec4(_m4Src.col(3)[0], _m4Src.col(3)[1], _m4Src.col(3)[2], _m4Src.col(3)[3]));
}

[[nodiscard]] bool AppendMeshPrimitives(
    const fastgltf::Asset& _rAsset,
    const fastgltf::Mesh& _rGltfMesh,
    const core::math::Mat4& _m4NodeWorld,
    bool _bNodeHasSkin,
    MeshAsset& _rOutMesh)
{
  // Per glTF 2.0 Section 3.7.3.1, a skinned mesh's vertices are transformed directly by the skin
  // inverse bind matrices and joint hierarchy; the mesh node's own world transform is ignored.
  const core::math::Mat4 m4World = _bNodeHasSkin ? core::math::Mat4::Identity() : _m4NodeWorld;

  const core::math::Vec3 v3C0 = m4World.Column(0u).XYZ();
  const core::math::Vec3 v3C1 = m4World.Column(1u).XYZ();
  const core::math::Vec3 v3C2 = m4World.Column(2u).XYZ();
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

  for (const fastgltf::Primitive& rPrimitive : _rGltfMesh.primitives)
  {
    if (rPrimitive.type != fastgltf::PrimitiveType::Triangles)
    {
      continue;
    }

    const auto itPos = rPrimitive.findAttribute("POSITION");
    if (itPos == rPrimitive.attributes.end() || itPos->accessorIndex >= _rAsset.accessors.size())
    {
      return false;
    }

    const fastgltf::Accessor& rPosAccessor = _rAsset.accessors[itPos->accessorIndex];
    if (rPosAccessor.type != fastgltf::AccessorType::Vec3 ||
        rPosAccessor.count == 0u ||
        !IsAccessorBoundsValid(_rAsset, rPosAccessor))
    {
      return false;
    }

    const size_t uVertexCount = rPosAccessor.count;
    std::vector<MeshVertex> vctPrimVertices(uVertexCount);
    for (MeshVertex& rVertex : vctPrimVertices)
    {
      rVertex.m_v3Position = core::math::Vec3::Zero();
      rVertex.m_v3Normal = core::math::Vec3::Zero();
      rVertex.m_v2Uv = core::math::Vec2::Zero();
      rVertex.m_v4Tangent = core::math::Vec4::Zero();
    }

    fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(
        _rAsset,
        rPosAccessor,
        [&](const fastgltf::math::fvec3& _v3Pos, size_t _uIndex)
        {
          const core::math::Vec3 v3Local(_v3Pos.x(), _v3Pos.y(), _v3Pos.z());
          vctPrimVertices[_uIndex].m_v3Position = m4World.TransformPoint(v3Local);
        });

    const auto itNormal = rPrimitive.findAttribute("NORMAL");
    if (itNormal != rPrimitive.attributes.end() && itNormal->accessorIndex < _rAsset.accessors.size())
    {
      const fastgltf::Accessor& rNormalAccessor = _rAsset.accessors[itNormal->accessorIndex];
      if (rNormalAccessor.type == fastgltf::AccessorType::Vec3 &&
          rNormalAccessor.count == uVertexCount &&
          IsAccessorBoundsValid(_rAsset, rNormalAccessor))
      {
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(
            _rAsset,
            rNormalAccessor,
            [&](const fastgltf::math::fvec3& _v3Norm, size_t _uIndex)
            {
              const core::math::Vec3 v3Local(_v3Norm.x(), _v3Norm.y(), _v3Norm.z());
              const core::math::Vec3 v3WorldNorm = m4NormalMatrix.TransformDirection(v3Local);
              if (v3WorldNorm.LengthSquared() > kMinDirectionLengthSq)
              {
                vctPrimVertices[_uIndex].m_v3Normal = v3WorldNorm.Normalize();
              }
            });
      }
    }

    const auto itUv = rPrimitive.findAttribute("TEXCOORD_0");
    if (itUv != rPrimitive.attributes.end() && itUv->accessorIndex < _rAsset.accessors.size())
    {
      const fastgltf::Accessor& rUvAccessor = _rAsset.accessors[itUv->accessorIndex];
      if (rUvAccessor.type == fastgltf::AccessorType::Vec2 &&
          rUvAccessor.count == uVertexCount &&
          IsAccessorBoundsValid(_rAsset, rUvAccessor))
      {
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec2>(
            _rAsset,
            rUvAccessor,
            [&](const fastgltf::math::fvec2& _v2Uv, size_t _uIndex)
            {
              vctPrimVertices[_uIndex].m_v2Uv = core::math::Vec2(_v2Uv.x(), _v2Uv.y());
            });
      }
    }

    const auto itTangent = rPrimitive.findAttribute("TANGENT");
    if (itTangent != rPrimitive.attributes.end() && itTangent->accessorIndex < _rAsset.accessors.size())
    {
      const fastgltf::Accessor& rTangentAccessor = _rAsset.accessors[itTangent->accessorIndex];
      if (rTangentAccessor.type == fastgltf::AccessorType::Vec4 &&
          rTangentAccessor.count == uVertexCount &&
          IsAccessorBoundsValid(_rAsset, rTangentAccessor))
      {
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec4>(
            _rAsset,
            rTangentAccessor,
            [&](const fastgltf::math::fvec4& _v4Tan, size_t _uIndex)
            {
              const core::math::Vec3 v3Local(_v4Tan.x(), _v4Tan.y(), _v4Tan.z());
              const core::math::Vec3 v3WorldTan = m4World.TransformDirection(v3Local);
              if (v3WorldTan.LengthSquared() > kMinDirectionLengthSq)
              {
                const float fSign = (_v4Tan.w() < 0.0f) ? -1.0f : 1.0f;
                const float fHandedness = bFlipWinding ? -fSign : fSign;
                vctPrimVertices[_uIndex].m_v4Tangent = core::math::Vec4(v3WorldTan.Normalize(), fHandedness);
              }
            });
      }
    }

    // Optional skeletal skinning attributes (JOINTS_0 / WEIGHTS_0).
    std::vector<MeshSkinData> vctPrimSkinData;
    const auto itJoints = rPrimitive.findAttribute("JOINTS_0");
    const auto itWeights = rPrimitive.findAttribute("WEIGHTS_0");
    if (itJoints != rPrimitive.attributes.end() && itJoints->accessorIndex < _rAsset.accessors.size() &&
        itWeights != rPrimitive.attributes.end() && itWeights->accessorIndex < _rAsset.accessors.size())
    {
      const fastgltf::Accessor& rJointsAccessor = _rAsset.accessors[itJoints->accessorIndex];
      const fastgltf::Accessor& rWeightsAccessor = _rAsset.accessors[itWeights->accessorIndex];
      if (rJointsAccessor.type == fastgltf::AccessorType::Vec4 &&
          rJointsAccessor.count == uVertexCount &&
          IsAccessorBoundsValid(_rAsset, rJointsAccessor) &&
          rWeightsAccessor.type == fastgltf::AccessorType::Vec4 &&
          rWeightsAccessor.count == uVertexCount &&
          IsAccessorBoundsValid(_rAsset, rWeightsAccessor))
      {
        vctPrimSkinData.resize(uVertexCount);

        fastgltf::iterateAccessorWithIndex<fastgltf::math::u16vec4>(
            _rAsset,
            rJointsAccessor,
            [&](const fastgltf::math::u16vec4& _v4Joints, size_t _uIndex)
            {
              vctPrimSkinData[_uIndex].m_auJoints[0] = _v4Joints.x();
              vctPrimSkinData[_uIndex].m_auJoints[1] = _v4Joints.y();
              vctPrimSkinData[_uIndex].m_auJoints[2] = _v4Joints.z();
              vctPrimSkinData[_uIndex].m_auJoints[3] = _v4Joints.w();
            });

        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec4>(
            _rAsset,
            rWeightsAccessor,
            [&](const fastgltf::math::fvec4& _v4Weights, size_t _uIndex)
            {
              vctPrimSkinData[_uIndex].m_v4Weights =
                  core::math::Vec4(_v4Weights.x(), _v4Weights.y(), _v4Weights.z(), _v4Weights.w());
              vctPrimSkinData[_uIndex].NormalizeWeights();
            });
      }
    }

    std::vector<uint32_t> vctPrimIndices;
    if (rPrimitive.indicesAccessor.has_value())
    {
      const size_t uIdxAccessorIndex = *rPrimitive.indicesAccessor;
      if (uIdxAccessorIndex >= _rAsset.accessors.size())
      {
        return false;
      }

      const fastgltf::Accessor& rIdxAccessor = _rAsset.accessors[uIdxAccessorIndex];
      if (rIdxAccessor.type != fastgltf::AccessorType::Scalar ||
          !IsAccessorBoundsValid(_rAsset, rIdxAccessor))
      {
        return false;
      }

      vctPrimIndices.reserve(rIdxAccessor.count);
      bool bIndicesValid = true;
      fastgltf::iterateAccessor<uint32_t>(
          _rAsset,
          rIdxAccessor,
          [&](uint32_t _uIndex)
          {
            if (static_cast<size_t>(_uIndex) >= uVertexCount)
            {
              bIndicesValid = false;
              return;
            }
            vctPrimIndices.push_back(_uIndex);
          });

      if (!bIndicesValid)
      {
        return false;
      }
    }
    else
    {
      vctPrimIndices.resize(uVertexCount);
      for (size_t uIdx = 0u; uIdx < uVertexCount; ++uIdx)
      {
        vctPrimIndices[uIdx] = static_cast<uint32_t>(uIdx);
      }
    }

    const uint32_t uTriIndexCount = static_cast<uint32_t>((vctPrimIndices.size() / 3u) * 3u);
    if (uTriIndexCount == 0u)
    {
      continue;
    }

    const uint32_t uBaseVertex = static_cast<uint32_t>(_rOutMesh.m_vctVertices.size());
    const uint32_t uFirstIndex = static_cast<uint32_t>(_rOutMesh.m_vctIndices.size());

    _rOutMesh.m_vctVertices.insert(
        _rOutMesh.m_vctVertices.end(),
        vctPrimVertices.begin(),
        vctPrimVertices.end());

    if (!vctPrimSkinData.empty())
    {
      if (_rOutMesh.m_vctSkinData.size() < uBaseVertex)
      {
        _rOutMesh.m_vctSkinData.resize(uBaseVertex);
      }
      _rOutMesh.m_vctSkinData.insert(
          _rOutMesh.m_vctSkinData.end(),
          vctPrimSkinData.begin(),
          vctPrimSkinData.end());
    }
    else if (!_rOutMesh.m_vctSkinData.empty())
    {
      _rOutMesh.m_vctSkinData.resize(_rOutMesh.m_vctVertices.size());
    }

    _rOutMesh.m_vctIndices.reserve(_rOutMesh.m_vctIndices.size() + uTriIndexCount);
    for (uint32_t uTri = 0u; uTri < uTriIndexCount; uTri += 3u)
    {
      const uint32_t uI0 = uBaseVertex + vctPrimIndices[uTri + 0u];
      const uint32_t uI1 = uBaseVertex + vctPrimIndices[uTri + 1u];
      const uint32_t uI2 = uBaseVertex + vctPrimIndices[uTri + 2u];
      if (bFlipWinding)
      {
        _rOutMesh.m_vctIndices.push_back(uI0);
        _rOutMesh.m_vctIndices.push_back(uI2);
        _rOutMesh.m_vctIndices.push_back(uI1);
      }
      else
      {
        _rOutMesh.m_vctIndices.push_back(uI0);
        _rOutMesh.m_vctIndices.push_back(uI1);
        _rOutMesh.m_vctIndices.push_back(uI2);
      }
    }

    MeshSubmesh oSubmesh{};
    oSubmesh.m_uFirstIndex = uFirstIndex;
    oSubmesh.m_uIndexCount = uTriIndexCount;
    oSubmesh.m_uBaseVertex = 0u;
    oSubmesh.m_uMaterialSlot =
        rPrimitive.materialIndex.has_value() ? static_cast<uint32_t>(*rPrimitive.materialIndex) : 0u;
    _rOutMesh.m_vctSubmeshes.push_back(oSubmesh);
  }

  return true;
}

} // namespace

bool CGltfMeshImporter::ImportFile(std::string_view _sFilePath, MeshAsset& _rOutMesh)
{
  _rOutMesh.Clear();

  if (_sFilePath.empty())
  {
    return false;
  }

  const std::filesystem::path oFilePath(_sFilePath);
  auto oDataResult = fastgltf::GltfDataBuffer::FromPath(oFilePath);
  if (oDataResult.error() != fastgltf::Error::None)
  {
    return false;
  }

  fastgltf::Parser oParser;
  constexpr fastgltf::Options eOptions = fastgltf::Options::LoadExternalBuffers;
  auto oAssetResult = oParser.loadGltf(oDataResult.get(), oFilePath.parent_path(), eOptions);
  if (oAssetResult.error() != fastgltf::Error::None)
  {
    return false;
  }

  fastgltf::Asset& rAsset = oAssetResult.get();
  bool bImportOk = true;

  if (!rAsset.scenes.empty())
  {
    size_t uSceneIndex = rAsset.defaultScene.value_or(0u);
    if (uSceneIndex >= rAsset.scenes.size())
    {
      uSceneIndex = 0u;
    }

    fastgltf::iterateSceneNodes(
        rAsset,
        uSceneIndex,
        fastgltf::math::fmat4x4(),
        [&](const fastgltf::Node& _rNode, const fastgltf::math::fmat4x4& _m4World)
        {
          if (!bImportOk || !_rNode.meshIndex.has_value())
          {
            return;
          }

          const size_t uMeshIdx = *_rNode.meshIndex;
          if (uMeshIdx >= rAsset.meshes.size())
          {
            bImportOk = false;
            return;
          }

          const bool bNodeHasSkin = _rNode.skinIndex.has_value();
          if (!AppendMeshPrimitives(rAsset, rAsset.meshes[uMeshIdx], ToEngineMat4(_m4World), bNodeHasSkin, _rOutMesh))
          {
            bImportOk = false;
          }
        });
  }
  else if (!rAsset.meshes.empty())
  {
    for (const fastgltf::Mesh& rGltfMesh : rAsset.meshes)
    {
      if (!AppendMeshPrimitives(rAsset, rGltfMesh, core::math::Mat4::Identity(), false, _rOutMesh))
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
