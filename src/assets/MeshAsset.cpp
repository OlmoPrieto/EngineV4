#include "assets/MeshAsset.h"

#include "core/math/MathCommon.h"

#include <cmath>

namespace assets
{

namespace
{

constexpr float kMinVectorLengthSq = 1.0e-10f;
constexpr float kMinUvDet = 1.0e-10f;
constexpr float kMinSkinWeightSum = 1.0e-8f;

[[nodiscard]] float SanitizeSkinWeight(float _fWeight) noexcept
{
  return (std::isfinite(_fWeight) && _fWeight > 0.0f) ? _fWeight : 0.0f;
}

[[nodiscard]] core::math::Vec3 BuildFallbackTangent(const core::math::Vec3& _v3Normal) noexcept
{
  const core::math::Vec3 v3Ref =
      (std::fabs(_v3Normal.m_fY) < 0.999f) ? core::math::Vec3::Up() : core::math::Vec3::Right();
  const core::math::Vec3 v3Tangent = core::math::Cross(v3Ref, _v3Normal);
  if (v3Tangent.LengthSquared() > kMinVectorLengthSq)
  {
    return v3Tangent.Normalize();
  }
  return core::math::Vec3::Right();
}

} // namespace

void MeshSkinData::NormalizeWeights() noexcept
{
  const float fW0 = SanitizeSkinWeight(m_v4Weights.m_fX);
  const float fW1 = SanitizeSkinWeight(m_v4Weights.m_fY);
  const float fW2 = SanitizeSkinWeight(m_v4Weights.m_fZ);
  const float fW3 = SanitizeSkinWeight(m_v4Weights.m_fW);
  const float fSum = fW0 + fW1 + fW2 + fW3;

  if (!std::isfinite(fSum) || fSum <= kMinSkinWeightSum)
  {
    m_v4Weights = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
    m_auJoints[0] = 0u;
    m_auJoints[1] = 0u;
    m_auJoints[2] = 0u;
    m_auJoints[3] = 0u;
    return;
  }

  const float fInvSum = 1.0f / fSum;
  m_v4Weights = core::math::Vec4(fW0 * fInvSum, fW1 * fInvSum, fW2 * fInvSum, fW3 * fInvSum);
}

bool MeshAsset::IsEmpty() const noexcept
{
  return m_vctVertices.empty() || m_vctIndices.empty();
}

bool MeshAsset::HasSkinning() const noexcept
{
  return !m_vctVertices.empty() && m_vctSkinData.size() == m_vctVertices.size();
}

uint32_t MeshAsset::VertexCount() const noexcept
{
  return static_cast<uint32_t>(m_vctVertices.size());
}

uint32_t MeshAsset::IndexCount() const noexcept
{
  return static_cast<uint32_t>(m_vctIndices.size());
}

uint32_t MeshAsset::TriangleCount() const noexcept
{
  return static_cast<uint32_t>(m_vctIndices.size() / 3u);
}

uint32_t MeshAsset::SubmeshCount() const noexcept
{
  return static_cast<uint32_t>(m_vctSubmeshes.size());
}

void MeshAsset::Clear() noexcept
{
  m_vctVertices.clear();
  m_vctSkinData.clear();
  m_vctIndices.clear();
  m_vctSubmeshes.clear();
  m_oLocalBounds = core::math::AABB::Empty();
}

void MeshAsset::NormalizeSkinWeights() noexcept
{
  for (MeshSkinData& rSkin : m_vctSkinData)
  {
    rSkin.NormalizeWeights();
  }
}

void MeshAsset::BuildSkinnedVertices(std::vector<SkinnedMeshVertex>& _rOutVertices) const
{
  const size_t uVertexCount = m_vctVertices.size();
  _rOutVertices.resize(uVertexCount);

  const bool bHasSkin = HasSkinning();
  for (size_t uIdx = 0u; uIdx < uVertexCount; ++uIdx)
  {
    const MeshVertex& rSrc = m_vctVertices[uIdx];
    SkinnedMeshVertex& rDst = _rOutVertices[uIdx];
    rDst.m_v3Position = rSrc.m_v3Position;
    rDst.m_v3Normal = rSrc.m_v3Normal;
    rDst.m_v2Uv = rSrc.m_v2Uv;
    rDst.m_v4Tangent = rSrc.m_v4Tangent;
    rDst.m_auPad[0] = 0u;
    rDst.m_auPad[1] = 0u;

    if (bHasSkin)
    {
      const MeshSkinData& rSkin = m_vctSkinData[uIdx];
      rDst.m_auJoints[0] = rSkin.m_auJoints[0];
      rDst.m_auJoints[1] = rSkin.m_auJoints[1];
      rDst.m_auJoints[2] = rSkin.m_auJoints[2];
      rDst.m_auJoints[3] = rSkin.m_auJoints[3];
      rDst.m_v4Weights = rSkin.m_v4Weights;
    }
    else
    {
      rDst.m_auJoints[0] = 0u;
      rDst.m_auJoints[1] = 0u;
      rDst.m_auJoints[2] = 0u;
      rDst.m_auJoints[3] = 0u;
      rDst.m_v4Weights = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
    }
  }
}

void MeshAsset::RecalculateBounds() noexcept
{
  m_oLocalBounds = core::math::AABB::Empty();
  for (const MeshVertex& rVertex : m_vctVertices)
  {
    m_oLocalBounds.Expand(rVertex.m_v3Position);
  }

  const uint32_t uVertexCount = VertexCount();
  const uint32_t uIndexCount = IndexCount();
  for (MeshSubmesh& rSubmesh : m_vctSubmeshes)
  {
    rSubmesh.m_oLocalBounds = core::math::AABB::Empty();
    if (rSubmesh.m_uFirstIndex >= uIndexCount)
    {
      continue;
    }

    const uint32_t uRemaining = uIndexCount - rSubmesh.m_uFirstIndex;
    const uint32_t uCount = (rSubmesh.m_uIndexCount <= uRemaining) ? rSubmesh.m_uIndexCount : uRemaining;
    const uint32_t uEndIndex = rSubmesh.m_uFirstIndex + uCount;

    for (uint32_t uIdx = rSubmesh.m_uFirstIndex; uIdx < uEndIndex; ++uIdx)
    {
      const uint32_t uVertexIndex = rSubmesh.m_uBaseVertex + m_vctIndices[uIdx];
      if (uVertexIndex < uVertexCount)
      {
        rSubmesh.m_oLocalBounds.Expand(m_vctVertices[uVertexIndex].m_v3Position);
      }
    }
  }
}

void MeshAsset::GenerateMissingNormals() noexcept
{
  if (m_vctVertices.empty())
  {
    return;
  }

  bool bNeedsGeneration = false;
  for (const MeshVertex& rVertex : m_vctVertices)
  {
    if (rVertex.m_v3Normal.LengthSquared() <= kMinVectorLengthSq)
    {
      bNeedsGeneration = true;
      break;
    }
  }

  if (!bNeedsGeneration)
  {
    for (MeshVertex& rVertex : m_vctVertices)
    {
      rVertex.m_v3Normal = rVertex.m_v3Normal.Normalize();
    }
    return;
  }

  const uint32_t uVertexCount = VertexCount();
  std::vector<core::math::Vec3> vctAccumNormals(uVertexCount, core::math::Vec3::Zero());

  const uint32_t uTriangleCount = TriangleCount();
  for (uint32_t uTri = 0u; uTri < uTriangleCount; ++uTri)
  {
    const uint32_t uI0 = m_vctIndices[uTri * 3u + 0u];
    const uint32_t uI1 = m_vctIndices[uTri * 3u + 1u];
    const uint32_t uI2 = m_vctIndices[uTri * 3u + 2u];
    if (uI0 >= uVertexCount || uI1 >= uVertexCount || uI2 >= uVertexCount)
    {
      continue;
    }

    const core::math::Vec3& rP0 = m_vctVertices[uI0].m_v3Position;
    const core::math::Vec3& rP1 = m_vctVertices[uI1].m_v3Position;
    const core::math::Vec3& rP2 = m_vctVertices[uI2].m_v3Position;

    const core::math::Vec3 v3FaceNormal = core::math::Cross(rP1 - rP0, rP2 - rP0);
    vctAccumNormals[uI0] += v3FaceNormal;
    vctAccumNormals[uI1] += v3FaceNormal;
    vctAccumNormals[uI2] += v3FaceNormal;
  }

  for (uint32_t uV = 0u; uV < uVertexCount; ++uV)
  {
    MeshVertex& rVertex = m_vctVertices[uV];
    if (rVertex.m_v3Normal.LengthSquared() > kMinVectorLengthSq)
    {
      rVertex.m_v3Normal = rVertex.m_v3Normal.Normalize();
    }
    else if (vctAccumNormals[uV].LengthSquared() > kMinVectorLengthSq)
    {
      rVertex.m_v3Normal = vctAccumNormals[uV].Normalize();
    }
    else
    {
      rVertex.m_v3Normal = core::math::Vec3::Up();
    }
  }
}

void MeshAsset::GenerateMissingTangents() noexcept
{
  if (m_vctVertices.empty())
  {
    return;
  }

  bool bNeedsGeneration = false;
  for (const MeshVertex& rVertex : m_vctVertices)
  {
    const core::math::Vec3 v3T = rVertex.m_v4Tangent.XYZ();
    if (v3T.LengthSquared() <= kMinVectorLengthSq)
    {
      bNeedsGeneration = true;
      break;
    }
  }

  if (!bNeedsGeneration)
  {
    for (MeshVertex& rVertex : m_vctVertices)
    {
      const core::math::Vec3 v3N = (rVertex.m_v3Normal.LengthSquared() > kMinVectorLengthSq)
                                       ? rVertex.m_v3Normal.Normalize()
                                       : core::math::Vec3::Up();
      const core::math::Vec3 v3RawT = rVertex.m_v4Tangent.XYZ();
      const core::math::Vec3 v3OrthoT = v3RawT - v3N * core::math::Dot(v3N, v3RawT);
      const core::math::Vec3 v3UnitT = (v3OrthoT.LengthSquared() > kMinVectorLengthSq)
                                           ? v3OrthoT.Normalize()
                                           : BuildFallbackTangent(v3N);
      const float fSign = (rVertex.m_v4Tangent.m_fW < 0.0f) ? -1.0f : 1.0f;
      rVertex.m_v4Tangent = core::math::Vec4(v3UnitT, fSign);
    }
    return;
  }

  const uint32_t uVertexCount = VertexCount();
  std::vector<core::math::Vec3> vctAccumT(uVertexCount, core::math::Vec3::Zero());
  std::vector<core::math::Vec3> vctAccumB(uVertexCount, core::math::Vec3::Zero());

  const uint32_t uTriangleCount = TriangleCount();
  for (uint32_t uTri = 0u; uTri < uTriangleCount; ++uTri)
  {
    const uint32_t uI0 = m_vctIndices[uTri * 3u + 0u];
    const uint32_t uI1 = m_vctIndices[uTri * 3u + 1u];
    const uint32_t uI2 = m_vctIndices[uTri * 3u + 2u];
    if (uI0 >= uVertexCount || uI1 >= uVertexCount || uI2 >= uVertexCount)
    {
      continue;
    }

    const MeshVertex& rV0 = m_vctVertices[uI0];
    const MeshVertex& rV1 = m_vctVertices[uI1];
    const MeshVertex& rV2 = m_vctVertices[uI2];

    const core::math::Vec3 v3Edge1 = rV1.m_v3Position - rV0.m_v3Position;
    const core::math::Vec3 v3Edge2 = rV2.m_v3Position - rV0.m_v3Position;

    const float fDeltaU1 = rV1.m_v2Uv.m_fX - rV0.m_v2Uv.m_fX;
    const float fDeltaV1 = rV1.m_v2Uv.m_fY - rV0.m_v2Uv.m_fY;
    const float fDeltaU2 = rV2.m_v2Uv.m_fX - rV0.m_v2Uv.m_fX;
    const float fDeltaV2 = rV2.m_v2Uv.m_fY - rV0.m_v2Uv.m_fY;

    const float fDet = fDeltaU1 * fDeltaV2 - fDeltaU2 * fDeltaV1;
    if (std::fabs(fDet) <= kMinUvDet)
    {
      continue;
    }

    const float fInvDet = 1.0f / fDet;
    const core::math::Vec3 v3Tangent = (v3Edge1 * fDeltaV2 - v3Edge2 * fDeltaV1) * fInvDet;
    const core::math::Vec3 v3Bitangent = (v3Edge2 * fDeltaU1 - v3Edge1 * fDeltaU2) * fInvDet;

    vctAccumT[uI0] += v3Tangent;
    vctAccumT[uI1] += v3Tangent;
    vctAccumT[uI2] += v3Tangent;

    vctAccumB[uI0] += v3Bitangent;
    vctAccumB[uI1] += v3Bitangent;
    vctAccumB[uI2] += v3Bitangent;
  }

  for (uint32_t uV = 0u; uV < uVertexCount; ++uV)
  {
    MeshVertex& rVertex = m_vctVertices[uV];
    const core::math::Vec3 v3N = (rVertex.m_v3Normal.LengthSquared() > kMinVectorLengthSq)
                                     ? rVertex.m_v3Normal.Normalize()
                                     : core::math::Vec3::Up();

    const core::math::Vec3 v3ExistingT = rVertex.m_v4Tangent.XYZ();
    if (v3ExistingT.LengthSquared() > kMinVectorLengthSq)
    {
      const core::math::Vec3 v3OrthoT = v3ExistingT - v3N * core::math::Dot(v3N, v3ExistingT);
      const core::math::Vec3 v3UnitT = (v3OrthoT.LengthSquared() > kMinVectorLengthSq)
                                           ? v3OrthoT.Normalize()
                                           : BuildFallbackTangent(v3N);
      const float fSign = (rVertex.m_v4Tangent.m_fW < 0.0f) ? -1.0f : 1.0f;
      rVertex.m_v4Tangent = core::math::Vec4(v3UnitT, fSign);
      continue;
    }

    const core::math::Vec3 v3T = vctAccumT[uV];
    const core::math::Vec3 v3OrthoT = v3T - v3N * core::math::Dot(v3N, v3T);
    if (v3OrthoT.LengthSquared() > kMinVectorLengthSq)
    {
      const core::math::Vec3 v3UnitT = v3OrthoT.Normalize();
      const float fHandedness =
          (core::math::Dot(core::math::Cross(v3N, v3UnitT), vctAccumB[uV]) < 0.0f) ? -1.0f : 1.0f;
      rVertex.m_v4Tangent = core::math::Vec4(v3UnitT, fHandedness);
    }
    else
    {
      rVertex.m_v4Tangent = core::math::Vec4(BuildFallbackTangent(v3N), 1.0f);
    }
  }
}

void MeshAsset::Finalize() noexcept
{
  GenerateMissingNormals();
  GenerateMissingTangents();
  if (HasSkinning())
  {
    NormalizeSkinWeights();
  }
  RecalculateBounds();
}

} // namespace assets
