#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/FbxMeshImporter.h"
#include "assets/GltfMeshImporter.h"
#include "assets/MeshAsset.h"
#include "assets/ObjMeshImporter.h"
#include "core/math/MathCommon.h"
#include "scene/SceneHandles.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{

class CTempDirGuard
{
public:
  explicit CTempDirGuard(std::string_view _sFolderName)
  {
    std::error_code oEc;
    m_oDirPath = std::filesystem::temp_directory_path(oEc) / std::filesystem::path(_sFolderName);
    if (!oEc)
    {
      std::filesystem::remove_all(m_oDirPath, oEc);
      oEc.clear();
      std::filesystem::create_directories(m_oDirPath, oEc);
    }
  }

  ~CTempDirGuard() noexcept
  {
    std::error_code oEc;
    if (!m_oDirPath.empty())
    {
      std::filesystem::remove_all(m_oDirPath, oEc);
    }
  }

  CTempDirGuard(const CTempDirGuard&) = delete;
  CTempDirGuard& operator=(const CTempDirGuard&) = delete;

  [[nodiscard]] const std::filesystem::path& Path() const noexcept
  {
    return m_oDirPath;
  }

  [[nodiscard]] std::string FilePath(std::string_view _sFileName) const
  {
    return (m_oDirPath / std::filesystem::path(_sFileName)).string();
  }

private:
  std::filesystem::path m_oDirPath;
};

[[nodiscard]] bool WriteTextFile(const std::string& _sPath, std::string_view _sContent)
{
  std::ofstream oOut(_sPath, std::ios::binary | std::ios::trunc);
  if (!oOut.is_open())
  {
    return false;
  }
  oOut.write(_sContent.data(), static_cast<std::streamsize>(_sContent.size()));
  return oOut.good();
}

[[nodiscard]] bool WriteBinaryFile(const std::string& _sPath, const std::vector<uint8_t>& _vctBytes)
{
  std::ofstream oOut(_sPath, std::ios::binary | std::ios::trunc);
  if (!oOut.is_open())
  {
    return false;
  }
  if (!_vctBytes.empty())
  {
    oOut.write(
        reinterpret_cast<const char*>(_vctBytes.data()),
        static_cast<std::streamsize>(_vctBytes.size()));
  }
  return oOut.good();
}

template <typename T>
void AppendBytes(std::vector<uint8_t>& _rDst, const T& _rValue)
{
  const size_t uOffset = _rDst.size();
  _rDst.resize(uOffset + sizeof(T));
  std::memcpy(_rDst.data() + uOffset, &_rValue, sizeof(T));
}

template <typename T>
void AppendArrayBytes(std::vector<uint8_t>& _rDst, const std::vector<T>& _vctValues)
{
  if (_vctValues.empty())
  {
    return;
  }
  const size_t uByteCount = _vctValues.size() * sizeof(T);
  const size_t uOffset = _rDst.size();
  _rDst.resize(uOffset + uByteCount);
  std::memcpy(_rDst.data() + uOffset, _vctValues.data(), uByteCount);
}

[[nodiscard]] std::string EncodeBase64(const std::vector<uint8_t>& _vctData)
{
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

  std::string sOut;
  sOut.reserve(((_vctData.size() + 2u) / 3u) * 4u);

  size_t uIdx = 0u;
  while (uIdx < _vctData.size())
  {
    const uint32_t uOctetA = _vctData[uIdx++];
    const bool bHasB = (uIdx < _vctData.size());
    const uint32_t uOctetB = bHasB ? _vctData[uIdx++] : 0u;
    const bool bHasC = (uIdx < _vctData.size());
    const uint32_t uOctetC = bHasC ? _vctData[uIdx++] : 0u;

    const uint32_t uTriple = (uOctetA << 16u) | (uOctetB << 8u) | uOctetC;

    sOut.push_back(kAlphabet[(uTriple >> 18u) & 0x3Fu]);
    sOut.push_back(kAlphabet[(uTriple >> 12u) & 0x3Fu]);
    sOut.push_back(bHasB ? kAlphabet[(uTriple >> 6u) & 0x3Fu] : '=');
    sOut.push_back(bHasC ? kAlphabet[uTriple & 0x3Fu] : '=');
  }

  return sOut;
}

[[nodiscard]] std::vector<uint8_t> BuildGlbBytes(
    std::string_view _sJson,
    const std::vector<uint8_t>& _vctBin)
{
  std::vector<uint8_t> vctJsonChunk(_sJson.begin(), _sJson.end());
  while ((vctJsonChunk.size() % 4u) != 0u)
  {
    vctJsonChunk.push_back(static_cast<uint8_t>(' '));
  }

  std::vector<uint8_t> vctBinChunk = _vctBin;
  while ((vctBinChunk.size() % 4u) != 0u)
  {
    vctBinChunk.push_back(0u);
  }

  const uint32_t uMagic = 0x46546C67u; // "glTF"
  const uint32_t uVersion = 2u;
  const uint32_t uJsonChunkLength = static_cast<uint32_t>(vctJsonChunk.size());
  const uint32_t uJsonChunkType = 0x4E4F534Au; // "JSON"
  const uint32_t uBinChunkLength = static_cast<uint32_t>(vctBinChunk.size());
  const uint32_t uBinChunkType = 0x004E4942u; // "BIN\0"

  const uint32_t uTotalLength =
      12u + 8u + uJsonChunkLength + (vctBinChunk.empty() ? 0u : (8u + uBinChunkLength));

  std::vector<uint8_t> vctGlb;
  vctGlb.reserve(uTotalLength);

  AppendBytes(vctGlb, uMagic);
  AppendBytes(vctGlb, uVersion);
  AppendBytes(vctGlb, uTotalLength);

  AppendBytes(vctGlb, uJsonChunkLength);
  AppendBytes(vctGlb, uJsonChunkType);
  vctGlb.insert(vctGlb.end(), vctJsonChunk.begin(), vctJsonChunk.end());

  if (!vctBinChunk.empty())
  {
    AppendBytes(vctGlb, uBinChunkLength);
    AppendBytes(vctGlb, uBinChunkType);
    vctGlb.insert(vctGlb.end(), vctBinChunk.begin(), vctBinChunk.end());
  }

  return vctGlb;
}

void VerifyOrthonormalTangentFrame(const assets::MeshVertex& _rVertex)
{
  const float fNormLen = _rVertex.m_v3Normal.Length();
  CHECK(core::math::NearlyEqual(fNormLen, 1.0f, 1.0e-4f));

  const core::math::Vec3 v3Tan = _rVertex.m_v4Tangent.XYZ();
  const float fTanLen = v3Tan.Length();
  CHECK(core::math::NearlyEqual(fTanLen, 1.0f, 1.0e-4f));
  CHECK(std::fabs(core::math::Dot(_rVertex.m_v3Normal, v3Tan)) < 1.0e-4f);
  CHECK((core::math::NearlyEqual(_rVertex.m_v4Tangent.m_fW, 1.0f, 1.0e-4f) ||
         core::math::NearlyEqual(_rVertex.m_v4Tangent.m_fW, -1.0f, 1.0e-4f)));
}

void VerifyTrianglesCcwConsistentWithNormals(const assets::MeshAsset& _rMesh)
{
  const uint32_t uTriCount = _rMesh.TriangleCount();
  for (uint32_t uTri = 0u; uTri < uTriCount; ++uTri)
  {
    const uint32_t uI0 = _rMesh.m_vctIndices[uTri * 3u + 0u];
    const uint32_t uI1 = _rMesh.m_vctIndices[uTri * 3u + 1u];
    const uint32_t uI2 = _rMesh.m_vctIndices[uTri * 3u + 2u];
    REQUIRE(uI0 < _rMesh.VertexCount());
    REQUIRE(uI1 < _rMesh.VertexCount());
    REQUIRE(uI2 < _rMesh.VertexCount());

    const core::math::Vec3& rP0 = _rMesh.m_vctVertices[uI0].m_v3Position;
    const core::math::Vec3& rP1 = _rMesh.m_vctVertices[uI1].m_v3Position;
    const core::math::Vec3& rP2 = _rMesh.m_vctVertices[uI2].m_v3Position;
    const core::math::Vec3 v3GeoNormal = core::math::Cross(rP1 - rP0, rP2 - rP0);
    REQUIRE(v3GeoNormal.LengthSquared() > 1.0e-8f);

    CHECK(core::math::Dot(v3GeoNormal, _rMesh.m_vctVertices[uI0].m_v3Normal) > 0.0f);
    CHECK(core::math::Dot(v3GeoNormal, _rMesh.m_vctVertices[uI1].m_v3Normal) > 0.0f);
    CHECK(core::math::Dot(v3GeoNormal, _rMesh.m_vctVertices[uI2].m_v3Normal) > 0.0f);
  }
}

} // namespace

TEST_CASE("CObjMeshImporter imports quads, triangles, deduplicates vertices, and splits material submeshes",
          "[assets][mesh][obj]")
{
  CTempDirGuard oTempDir("enginev4_test_obj_importer");

  const std::string sMtlPath = oTempDir.FilePath("two_mats.mtl");
  const std::string sObjPath = oTempDir.FilePath("quad_and_tri.obj");

  constexpr std::string_view kMtlContent =
      "newmtl mat_quad\n"
      "Kd 0.8 0.2 0.2\n"
      "newmtl mat_tri\n"
      "Kd 0.2 0.8 0.2\n";

  // Quad on XY plane (z = 0): (0,0,0), (2,0,0), (2,2,0), (0,2,0) -> CCW fan => 2 triangles, normal +Z.
  // Separate triangle on XZ plane (y = 3): (0,3,0), (0,3,2), (3,3,0) -> CCW => 1 triangle, normal +Y.
  // Vertices intentionally have no normals so Finalize() generates them.
  constexpr std::string_view kObjContent =
      "mtllib two_mats.mtl\n"
      "v 0.0 0.0 0.0\n"
      "v 2.0 0.0 0.0\n"
      "v 2.0 2.0 0.0\n"
      "v 0.0 2.0 0.0\n"
      "v 0.0 3.0 0.0\n"
      "v 0.0 3.0 2.0\n"
      "v 3.0 3.0 0.0\n"
      "vt 0.0 0.0\n"
      "vt 1.0 0.0\n"
      "vt 1.0 1.0\n"
      "vt 0.0 1.0\n"
      "usemtl mat_quad\n"
      "f 1/1 2/2 3/3 4/4\n"
      "usemtl mat_tri\n"
      "f 5/1 6/4 7/2\n";

  REQUIRE(WriteTextFile(sMtlPath, kMtlContent));
  REQUIRE(WriteTextFile(sObjPath, kObjContent));

  assets::CObjMeshImporter oImporter;
  assets::MeshAsset oMesh;
  REQUIRE(oImporter.ImportFile(sObjPath, oMesh));

  REQUIRE_FALSE(oMesh.IsEmpty());
  // 4 deduplicated vertices for the quad + 3 vertices for the triangle = 7 vertices.
  CHECK(oMesh.VertexCount() == 7u);
  // 2 triangles (6 indices) + 1 triangle (3 indices) = 9 indices.
  CHECK(oMesh.IndexCount() == 9u);
  CHECK(oMesh.TriangleCount() == 3u);
  REQUIRE(oMesh.SubmeshCount() == 2u);

  const assets::MeshSubmesh& rQuadSubmesh = oMesh.m_vctSubmeshes[0];
  CHECK(rQuadSubmesh.m_uMaterialSlot == 0u);
  CHECK(rQuadSubmesh.m_uFirstIndex == 0u);
  CHECK(rQuadSubmesh.m_uIndexCount == 6u);
  CHECK(rQuadSubmesh.m_uBaseVertex == 0u);
  REQUIRE(rQuadSubmesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(rQuadSubmesh.m_oLocalBounds.m_v3Min, core::math::Vec3(0.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(rQuadSubmesh.m_oLocalBounds.m_v3Max, core::math::Vec3(2.0f, 2.0f, 0.0f)));

  const assets::MeshSubmesh& rTriSubmesh = oMesh.m_vctSubmeshes[1];
  CHECK(rTriSubmesh.m_uMaterialSlot == 1u);
  CHECK(rTriSubmesh.m_uFirstIndex == 6u);
  CHECK(rTriSubmesh.m_uIndexCount == 3u);
  CHECK(rTriSubmesh.m_uBaseVertex == 0u);
  REQUIRE(rTriSubmesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(rTriSubmesh.m_oLocalBounds.m_v3Min, core::math::Vec3(0.0f, 3.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(rTriSubmesh.m_oLocalBounds.m_v3Max, core::math::Vec3(3.0f, 3.0f, 2.0f)));

  REQUIRE(oMesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Min, core::math::Vec3(0.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Max, core::math::Vec3(3.0f, 3.0f, 2.0f)));

  for (const assets::MeshVertex& rVertex : oMesh.m_vctVertices)
  {
    VerifyOrthonormalTangentFrame(rVertex);
  }
  VerifyTrianglesCcwConsistentWithNormals(oMesh);

  // Quad vertices (first 4) must have normal +Z and tangent +X (w = +1).
  for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
  {
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v3Normal, core::math::Vec3(0.0f, 0.0f, 1.0f)));
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.XYZ(), core::math::Vec3(1.0f, 0.0f, 0.0f)));
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.m_fW, 1.0f));
  }

  // Triangle vertices (last 3) must have normal +Y.
  for (uint32_t uIdx = 4u; uIdx < 7u; ++uIdx)
  {
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v3Normal, core::math::Vec3(0.0f, 1.0f, 0.0f)));
  }
}

TEST_CASE("CGltfMeshImporter imports embedded .gltf with non-indexed primitive and negative-determinant reflection",
          "[assets][mesh][gltf]")
{
  CTempDirGuard oTempDir("enginev4_test_gltf_importer");
  const std::string sGltfPath = oTempDir.FilePath("embedded_mirrored.gltf");

  // Single non-indexed CCW triangle in local space:
  // v0 = (0, 0, 0), v1 = (2, 0, 0), v2 = (0, 3, 0), normal = (0, 0, 1), uv = (0,0),(1,0),(0,1).
  // Node has scale = [-1, 1, 1] and translation = [5, 0, 0] (det = -1 -> reflection).
  // Expected world positions: (5,0,0), (3,0,0), (5,3,0).
  // Winding must be flipped so CCW normal still points +Z.
  std::vector<uint8_t> vctBin;
  const std::vector<float> vctPos = {
      0.0f, 0.0f, 0.0f,
      2.0f, 0.0f, 0.0f,
      0.0f, 3.0f, 0.0f};
  const std::vector<float> vctUv = {
      0.0f, 0.0f,
      1.0f, 0.0f,
      0.0f, 1.0f};

  const size_t uPosOffset = vctBin.size();
  AppendArrayBytes(vctBin, vctPos);
  const size_t uPosBytes = vctBin.size() - uPosOffset;

  const size_t uUvOffset = vctBin.size();
  AppendArrayBytes(vctBin, vctUv);
  const size_t uUvBytes = vctBin.size() - uUvOffset;

  const std::string sBase64 = EncodeBase64(vctBin);
  const std::string sJson =
      "{"
      "\"asset\":{\"version\":\"2.0\"},"
      "\"scene\":0,"
      "\"scenes\":[{\"nodes\":[0]}],"
      "\"nodes\":[{\"mesh\":0,\"translation\":[5.0,0.0,0.0],\"scale\":[-1.0,1.0,1.0]}],"
      "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"TEXCOORD_0\":1}}]}],"
      "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64," +
      sBase64 + "\",\"byteLength\":" + std::to_string(vctBin.size()) +
      "}],"
      "\"bufferViews\":["
      "{\"buffer\":0,\"byteOffset\":" +
      std::to_string(uPosOffset) + ",\"byteLength\":" + std::to_string(uPosBytes) +
      "},"
      "{\"buffer\":0,\"byteOffset\":" +
      std::to_string(uUvOffset) + ",\"byteLength\":" + std::to_string(uUvBytes) +
      "}"
      "],"
      "\"accessors\":["
      "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[2,3,0]},"
      "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"}"
      "]"
      "}";

  REQUIRE(WriteTextFile(sGltfPath, sJson));

  assets::CGltfMeshImporter oImporter;
  assets::MeshAsset oMesh;
  REQUIRE(oImporter.ImportFile(sGltfPath, oMesh));

  REQUIRE_FALSE(oMesh.IsEmpty());
  CHECK(oMesh.VertexCount() == 3u);
  CHECK(oMesh.IndexCount() == 3u);
  CHECK(oMesh.TriangleCount() == 1u);
  REQUIRE(oMesh.SubmeshCount() == 1u);

  // Winding was flipped from (0, 1, 2) to (0, 2, 1) due to negative determinant.
  CHECK(oMesh.m_vctIndices[0] == 0u);
  CHECK(oMesh.m_vctIndices[1] == 2u);
  CHECK(oMesh.m_vctIndices[2] == 1u);

  CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[0].m_v3Position, core::math::Vec3(5.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[1].m_v3Position, core::math::Vec3(3.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[2].m_v3Position, core::math::Vec3(5.0f, 3.0f, 0.0f)));

  REQUIRE(oMesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Min, core::math::Vec3(3.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Max, core::math::Vec3(5.0f, 3.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_vctSubmeshes[0].m_oLocalBounds, oMesh.m_oLocalBounds));

  for (const assets::MeshVertex& rVertex : oMesh.m_vctVertices)
  {
    CHECK(core::math::NearlyEqual(rVertex.m_v3Normal, core::math::Vec3(0.0f, 0.0f, 1.0f)));
    VerifyOrthonormalTangentFrame(rVertex);
  }
  VerifyTrianglesCcwConsistentWithNormals(oMesh);
}

TEST_CASE("CGltfMeshImporter imports binary .glb with hierarchical transforms, tangents, and multiple primitives",
          "[assets][mesh][glb]")
{
  CTempDirGuard oTempDir("enginev4_test_glb_importer");
  const std::string sGlbPath = oTempDir.FilePath("hierarchical_cube_face.glb");

  // Two primitives on one mesh under a parent->child transform hierarchy:
  // Parent node: translation = (10, 0, 0)
  // Child node:  translation = (0, 1, 0), scale = (2, 2, 2)
  // World transform: p' = 2 * p + (10, 1, 0).
  //
  // Primitive 0 (material 0): unit quad on XY plane (z = 0), 4 vertices, 6 uint16 indices.
  //   Local bounds: [0,0,0] -> [1,1,0] => World bounds: [10,1,0] -> [12,3,0].
  // Primitive 1 (material 1): single triangle at z = 1: (0,0,1), (1,0,1), (0,1,1), 3 vertices, 3 uint16 indices.
  //   Local bounds: [0,0,1] -> [1,1,1] => World bounds: [10,1,2] -> [12,3,2].
  std::vector<uint8_t> vctBin;

  const std::vector<float> vctPos0 = {
      0.0f, 0.0f, 0.0f,
      1.0f, 0.0f, 0.0f,
      1.0f, 1.0f, 0.0f,
      0.0f, 1.0f, 0.0f};
  const std::vector<float> vctNorm0 = {
      0.0f, 0.0f, 1.0f,
      0.0f, 0.0f, 1.0f,
      0.0f, 0.0f, 1.0f,
      0.0f, 0.0f, 1.0f};
  const std::vector<float> vctUv0 = {
      0.0f, 0.0f,
      1.0f, 0.0f,
      1.0f, 1.0f,
      0.0f, 1.0f};
  const std::vector<float> vctTan0 = {
      1.0f, 0.0f, 0.0f, 1.0f,
      1.0f, 0.0f, 0.0f, 1.0f,
      1.0f, 0.0f, 0.0f, 1.0f,
      1.0f, 0.0f, 0.0f, 1.0f};
  const std::vector<uint16_t> vctIdx0 = {0u, 1u, 2u, 0u, 2u, 3u};

  const std::vector<float> vctPos1 = {
      0.0f, 0.0f, 1.0f,
      1.0f, 0.0f, 1.0f,
      0.0f, 1.0f, 1.0f};
  const std::vector<float> vctNorm1 = {
      0.0f, 0.0f, 1.0f,
      0.0f, 0.0f, 1.0f,
      0.0f, 0.0f, 1.0f};
  const std::vector<float> vctUv1 = {
      0.0f, 0.0f,
      1.0f, 0.0f,
      0.0f, 1.0f};
  const std::vector<float> vctTan1 = {
      1.0f, 0.0f, 0.0f, -1.0f,
      1.0f, 0.0f, 0.0f, -1.0f,
      1.0f, 0.0f, 0.0f, -1.0f};
  const std::vector<uint16_t> vctIdx1 = {0u, 1u, 2u};

  auto Align4 = [&]()
  {
    while ((vctBin.size() % 4u) != 0u)
    {
      vctBin.push_back(0u);
    }
  };

  const size_t uOffPos0 = vctBin.size();
  AppendArrayBytes(vctBin, vctPos0);
  const size_t uLenPos0 = vctBin.size() - uOffPos0;

  const size_t uOffNorm0 = vctBin.size();
  AppendArrayBytes(vctBin, vctNorm0);
  const size_t uLenNorm0 = vctBin.size() - uOffNorm0;

  const size_t uOffUv0 = vctBin.size();
  AppendArrayBytes(vctBin, vctUv0);
  const size_t uLenUv0 = vctBin.size() - uOffUv0;

  const size_t uOffTan0 = vctBin.size();
  AppendArrayBytes(vctBin, vctTan0);
  const size_t uLenTan0 = vctBin.size() - uOffTan0;

  const size_t uOffIdx0 = vctBin.size();
  AppendArrayBytes(vctBin, vctIdx0);
  const size_t uLenIdx0 = vctBin.size() - uOffIdx0;
  Align4();

  const size_t uOffPos1 = vctBin.size();
  AppendArrayBytes(vctBin, vctPos1);
  const size_t uLenPos1 = vctBin.size() - uOffPos1;

  const size_t uOffNorm1 = vctBin.size();
  AppendArrayBytes(vctBin, vctNorm1);
  const size_t uLenNorm1 = vctBin.size() - uOffNorm1;

  const size_t uOffUv1 = vctBin.size();
  AppendArrayBytes(vctBin, vctUv1);
  const size_t uLenUv1 = vctBin.size() - uOffUv1;

  const size_t uOffTan1 = vctBin.size();
  AppendArrayBytes(vctBin, vctTan1);
  const size_t uLenTan1 = vctBin.size() - uOffTan1;

  const size_t uOffIdx1 = vctBin.size();
  AppendArrayBytes(vctBin, vctIdx1);
  const size_t uLenIdx1 = vctBin.size() - uOffIdx1;
  Align4();

  const std::string sJson =
      "{"
      "\"asset\":{\"version\":\"2.0\"},"
      "\"scene\":0,"
      "\"scenes\":[{\"nodes\":[0]}],"
      "\"nodes\":["
      "{\"translation\":[10.0,0.0,0.0],\"children\":[1]},"
      "{\"mesh\":0,\"translation\":[0.0,1.0,0.0],\"scale\":[2.0,2.0,2.0]}"
      "],"
      "\"materials\":[{\"name\":\"MatA\"},{\"name\":\"MatB\"}],"
      "\"meshes\":[{\"primitives\":["
      "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2,\"TANGENT\":3},\"indices\":4,\"material\":0},"
      "{\"attributes\":{\"POSITION\":5,\"NORMAL\":6,\"TEXCOORD_0\":7,\"TANGENT\":8},\"indices\":9,\"material\":1}"
      "]}],"
      "\"buffers\":[{\"byteLength\":" +
      std::to_string(vctBin.size()) +
      "}],"
      "\"bufferViews\":["
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffPos0) + ",\"byteLength\":" + std::to_string(uLenPos0) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffNorm0) + ",\"byteLength\":" + std::to_string(uLenNorm0) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffUv0) + ",\"byteLength\":" + std::to_string(uLenUv0) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffTan0) + ",\"byteLength\":" + std::to_string(uLenTan0) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffIdx0) + ",\"byteLength\":" + std::to_string(uLenIdx0) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffPos1) + ",\"byteLength\":" + std::to_string(uLenPos1) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffNorm1) + ",\"byteLength\":" + std::to_string(uLenNorm1) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffUv1) + ",\"byteLength\":" + std::to_string(uLenUv1) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffTan1) + ",\"byteLength\":" + std::to_string(uLenTan1) + "},"
      "{\"buffer\":0,\"byteOffset\":" + std::to_string(uOffIdx1) + ",\"byteLength\":" + std::to_string(uLenIdx1) + "}"
      "],"
      "\"accessors\":["
      "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
      "{\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
      "{\"bufferView\":2,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},"
      "{\"bufferView\":3,\"componentType\":5126,\"count\":4,\"type\":\"VEC4\"},"
      "{\"bufferView\":4,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},"
      "{\"bufferView\":5,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,1],\"max\":[1,1,1]},"
      "{\"bufferView\":6,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
      "{\"bufferView\":7,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"},"
      "{\"bufferView\":8,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
      "{\"bufferView\":9,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}"
      "]"
      "}";

  const std::vector<uint8_t> vctGlb = BuildGlbBytes(sJson, vctBin);
  REQUIRE(WriteBinaryFile(sGlbPath, vctGlb));

  assets::CGltfMeshImporter oImporter;
  assets::MeshAsset oMesh;
  REQUIRE(oImporter.ImportFile(sGlbPath, oMesh));

  REQUIRE_FALSE(oMesh.IsEmpty());
  CHECK(oMesh.VertexCount() == 7u);
  CHECK(oMesh.IndexCount() == 9u);
  CHECK(oMesh.TriangleCount() == 3u);
  REQUIRE(oMesh.SubmeshCount() == 2u);

  // Submesh 0 checks.
  const assets::MeshSubmesh& rSub0 = oMesh.m_vctSubmeshes[0];
  CHECK(rSub0.m_uFirstIndex == 0u);
  CHECK(rSub0.m_uIndexCount == 6u);
  CHECK(rSub0.m_uBaseVertex == 0u);
  CHECK(rSub0.m_uMaterialSlot == 0u);
  REQUIRE(rSub0.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(rSub0.m_oLocalBounds.m_v3Min, core::math::Vec3(10.0f, 1.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(rSub0.m_oLocalBounds.m_v3Max, core::math::Vec3(12.0f, 3.0f, 0.0f)));

  // Submesh 1 checks.
  const assets::MeshSubmesh& rSub1 = oMesh.m_vctSubmeshes[1];
  CHECK(rSub1.m_uFirstIndex == 6u);
  CHECK(rSub1.m_uIndexCount == 3u);
  CHECK(rSub1.m_uBaseVertex == 0u);
  CHECK(rSub1.m_uMaterialSlot == 1u);
  REQUIRE(rSub1.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(rSub1.m_oLocalBounds.m_v3Min, core::math::Vec3(10.0f, 1.0f, 2.0f)));
  CHECK(core::math::NearlyEqual(rSub1.m_oLocalBounds.m_v3Max, core::math::Vec3(12.0f, 3.0f, 2.0f)));

  // Overall mesh bounds.
  REQUIRE(oMesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Min, core::math::Vec3(10.0f, 1.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Max, core::math::Vec3(12.0f, 3.0f, 2.0f)));

  // Verify explicit tangents and handedness preserved.
  for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
  {
    VerifyOrthonormalTangentFrame(oMesh.m_vctVertices[uIdx]);
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.XYZ(), core::math::Vec3(1.0f, 0.0f, 0.0f)));
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.m_fW, 1.0f));
  }
  for (uint32_t uIdx = 4u; uIdx < 7u; ++uIdx)
  {
    VerifyOrthonormalTangentFrame(oMesh.m_vctVertices[uIdx]);
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.XYZ(), core::math::Vec3(1.0f, 0.0f, 0.0f)));
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.m_fW, -1.0f));
  }
  VerifyTrianglesCcwConsistentWithNormals(oMesh);
}

TEST_CASE("CFbxMeshImporter imports ASCII .fbx with quads, triangles, centimeter-to-meter scaling, and material submeshes",
          "[assets][mesh][fbx]")
{
  CTempDirGuard oTempDir("enginev4_test_fbx_importer");
  const std::string sFbxPath = oTempDir.FilePath("quad_and_tri.fbx");

  // FBX 7.4 ASCII in centimeters (UnitScaleFactor = 1.0 -> 1 unit = 0.01 m).
  // Quad on XY plane (z = 0): (0,0,0), (200,0,0), (200,200,0), (0,200,0) cm -> [0..2, 0..2, 0] m, normal +Z.
  // Triangle on XZ plane (y = 300): (0,300,0), (0,300,200), (300,300,0) cm -> [0..3, 3, 0..2] m, normal +Y.
  // Two materials mapped ByPolygon: face 0 -> material 0, face 1 -> material 1.
  constexpr std::string_view kFbxContent =
      "; FBX 7.4.0 project file\n"
      "FBXHeaderExtension:  {\n"
      "  FBXHeaderVersion: 1003\n"
      "  FBXVersion: 7400\n"
      "}\n"
      "GlobalSettings:  {\n"
      "  Version: 1000\n"
      "  Properties70:  {\n"
      "    P: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"FrontAxis\", \"int\", \"Integer\", \"\",2\n"
      "    P: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
      "    P: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UnitScaleFactor\", \"double\", \"Number\", \"\",1.0\n"
      "  }\n"
      "}\n"
      "Objects:  {\n"
      "  Geometry: 1000, \"Geometry::QuadAndTri\", \"Mesh\" {\n"
      "    Vertices: *21 {\n"
      "      a: 0,0,0, 200,0,0, 200,200,0, 0,200,0, 0,300,0, 0,300,200, 300,300,0\n"
      "    }\n"
      "    PolygonVertexIndex: *7 {\n"
      "      a: 0,1,2,-4, 4,5,-7\n"
      "    }\n"
      "    GeometryVersion: 124\n"
      "    LayerElementUV: 0 {\n"
      "      Version: 101\n"
      "      Name: \"UVMap\"\n"
      "      MappingInformationType: \"ByPolygonVertex\"\n"
      "      ReferenceInformationType: \"IndexToDirect\"\n"
      "      UV: *8 {\n"
      "        a: 0,0, 1,0, 1,1, 0,1\n"
      "      }\n"
      "      UVIndex: *7 {\n"
      "        a: 0,1,2,3, 0,3,1\n"
      "      }\n"
      "    }\n"
      "    LayerElementMaterial: 0 {\n"
      "      Version: 101\n"
      "      Name: \"\"\n"
      "      MappingInformationType: \"ByPolygon\"\n"
      "      ReferenceInformationType: \"IndexToDirect\"\n"
      "      Materials: *2 {\n"
      "        a: 0,1\n"
      "      }\n"
      "    }\n"
      "    Layer: 0 {\n"
      "      Version: 100\n"
      "      LayerElement:  {\n"
      "        Type: \"LayerElementUV\"\n"
      "        TypedIndex: 0\n"
      "      }\n"
      "      LayerElement:  {\n"
      "        Type: \"LayerElementMaterial\"\n"
      "        TypedIndex: 0\n"
      "      }\n"
      "    }\n"
      "  }\n"
      "  Model: 2000, \"Model::QuadAndTriNode\", \"Mesh\" {\n"
      "    Version: 232\n"
      "    Properties70:  {\n"
      "    }\n"
      "  }\n"
      "  Material: 3000, \"Material::MatQuad\", \"\" {\n"
      "    Version: 102\n"
      "  }\n"
      "  Material: 3001, \"Material::MatTri\", \"\" {\n"
      "    Version: 102\n"
      "  }\n"
      "}\n"
      "Connections:  {\n"
      "  C: \"OO\",1000,2000\n"
      "  C: \"OO\",2000,0\n"
      "  C: \"OO\",3000,2000\n"
      "  C: \"OO\",3001,2000\n"
      "}\n";

  REQUIRE(WriteTextFile(sFbxPath, kFbxContent));

  assets::CFbxMeshImporter oImporter;
  assets::MeshAsset oMesh;
  REQUIRE(oImporter.ImportFile(sFbxPath, oMesh));

  REQUIRE_FALSE(oMesh.IsEmpty());
  CHECK(oMesh.VertexCount() == 7u);
  CHECK(oMesh.IndexCount() == 9u);
  CHECK(oMesh.TriangleCount() == 3u);
  REQUIRE(oMesh.SubmeshCount() == 2u);

  const assets::MeshSubmesh& rQuadSubmesh = oMesh.m_vctSubmeshes[0];
  CHECK(rQuadSubmesh.m_uMaterialSlot == 0u);
  CHECK(rQuadSubmesh.m_uFirstIndex == 0u);
  CHECK(rQuadSubmesh.m_uIndexCount == 6u);
  CHECK(rQuadSubmesh.m_uBaseVertex == 0u);
  REQUIRE(rQuadSubmesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(rQuadSubmesh.m_oLocalBounds.m_v3Min, core::math::Vec3(0.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(rQuadSubmesh.m_oLocalBounds.m_v3Max, core::math::Vec3(2.0f, 2.0f, 0.0f)));

  const assets::MeshSubmesh& rTriSubmesh = oMesh.m_vctSubmeshes[1];
  CHECK(rTriSubmesh.m_uMaterialSlot == 1u);
  CHECK(rTriSubmesh.m_uFirstIndex == 6u);
  CHECK(rTriSubmesh.m_uIndexCount == 3u);
  CHECK(rTriSubmesh.m_uBaseVertex == 0u);
  REQUIRE(rTriSubmesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(rTriSubmesh.m_oLocalBounds.m_v3Min, core::math::Vec3(0.0f, 3.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(rTriSubmesh.m_oLocalBounds.m_v3Max, core::math::Vec3(3.0f, 3.0f, 2.0f)));

  REQUIRE(oMesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Min, core::math::Vec3(0.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Max, core::math::Vec3(3.0f, 3.0f, 2.0f)));

  for (const assets::MeshVertex& rVertex : oMesh.m_vctVertices)
  {
    VerifyOrthonormalTangentFrame(rVertex);
  }
  VerifyTrianglesCcwConsistentWithNormals(oMesh);

  for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
  {
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v3Normal, core::math::Vec3(0.0f, 0.0f, 1.0f)));
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.XYZ(), core::math::Vec3(1.0f, 0.0f, 0.0f)));
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v4Tangent.m_fW, 1.0f));
  }
  for (uint32_t uIdx = 4u; uIdx < 7u; ++uIdx)
  {
    CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[uIdx].m_v3Normal, core::math::Vec3(0.0f, 1.0f, 0.0f)));
  }
}

TEST_CASE("CFbxMeshImporter preserves CCW winding and normals under negative-determinant reflection",
          "[assets][mesh][fbx]")
{
  CTempDirGuard oTempDir("enginev4_test_fbx_reflection");
  const std::string sFbxPath = oTempDir.FilePath("reflected_tri.fbx");

  // UnitScaleFactor = 100.0 (1 FBX unit = 1 meter).
  // Local triangle: (0,0,0), (2,0,0), (0,3,0), explicit normal (0,0,1), UV (0,0),(1,0),(0,1).
  // Node transform: Lcl Translation = (5, 0, 0), Lcl Scaling = (-1, 1, 1) -> det = -1 (reflection).
  // World positions: (5,0,0), (3,0,0), (5,3,0). Winding must be flipped so CCW normal stays +Z.
  constexpr std::string_view kFbxContent =
      "; FBX 7.4.0 project file\n"
      "FBXHeaderExtension:  {\n"
      "  FBXHeaderVersion: 1003\n"
      "  FBXVersion: 7400\n"
      "}\n"
      "GlobalSettings:  {\n"
      "  Version: 1000\n"
      "  Properties70:  {\n"
      "    P: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"FrontAxis\", \"int\", \"Integer\", \"\",2\n"
      "    P: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
      "    P: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UnitScaleFactor\", \"double\", \"Number\", \"\",100.0\n"
      "  }\n"
      "}\n"
      "Objects:  {\n"
      "  Geometry: 1000, \"Geometry::ReflectedTri\", \"Mesh\" {\n"
      "    Vertices: *9 {\n"
      "      a: 0,0,0, 2,0,0, 0,3,0\n"
      "    }\n"
      "    PolygonVertexIndex: *3 {\n"
      "      a: 0,1,-3\n"
      "    }\n"
      "    GeometryVersion: 124\n"
      "    LayerElementNormal: 0 {\n"
      "      Version: 101\n"
      "      Name: \"\"\n"
      "      MappingInformationType: \"ByPolygonVertex\"\n"
      "      ReferenceInformationType: \"Direct\"\n"
      "      Normals: *9 {\n"
      "        a: 0,0,1, 0,0,1, 0,0,1\n"
      "      }\n"
      "    }\n"
      "    LayerElementUV: 0 {\n"
      "      Version: 101\n"
      "      Name: \"UVMap\"\n"
      "      MappingInformationType: \"ByPolygonVertex\"\n"
      "      ReferenceInformationType: \"Direct\"\n"
      "      UV: *6 {\n"
      "        a: 0,0, 1,0, 0,1\n"
      "      }\n"
      "    }\n"
      "    Layer: 0 {\n"
      "      Version: 100\n"
      "      LayerElement:  {\n"
      "        Type: \"LayerElementNormal\"\n"
      "        TypedIndex: 0\n"
      "      }\n"
      "      LayerElement:  {\n"
      "        Type: \"LayerElementUV\"\n"
      "        TypedIndex: 0\n"
      "      }\n"
      "    }\n"
      "  }\n"
      "  Model: 2000, \"Model::MirroredNode\", \"Mesh\" {\n"
      "    Version: 232\n"
      "    Properties70:  {\n"
      "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",5,0,0\n"
      "      P: \"Lcl Scaling\", \"Lcl Scaling\", \"\", \"A\",-1,1,1\n"
      "    }\n"
      "  }\n"
      "}\n"
      "Connections:  {\n"
      "  C: \"OO\",1000,2000\n"
      "  C: \"OO\",2000,0\n"
      "}\n";

  REQUIRE(WriteTextFile(sFbxPath, kFbxContent));

  assets::CFbxMeshImporter oImporter;
  assets::MeshAsset oMesh;
  REQUIRE(oImporter.ImportFile(sFbxPath, oMesh));

  REQUIRE_FALSE(oMesh.IsEmpty());
  CHECK(oMesh.VertexCount() == 3u);
  CHECK(oMesh.IndexCount() == 3u);
  CHECK(oMesh.TriangleCount() == 1u);
  REQUIRE(oMesh.SubmeshCount() == 1u);

  CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[0].m_v3Position, core::math::Vec3(5.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[1].m_v3Position, core::math::Vec3(3.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_vctVertices[2].m_v3Position, core::math::Vec3(5.0f, 3.0f, 0.0f)));

  CHECK(oMesh.m_vctIndices[0] == 0u);
  CHECK(oMesh.m_vctIndices[1] == 2u);
  CHECK(oMesh.m_vctIndices[2] == 1u);

  REQUIRE(oMesh.m_oLocalBounds.IsValid());
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Min, core::math::Vec3(3.0f, 0.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_oLocalBounds.m_v3Max, core::math::Vec3(5.0f, 3.0f, 0.0f)));
  CHECK(core::math::NearlyEqual(oMesh.m_vctSubmeshes[0].m_oLocalBounds, oMesh.m_oLocalBounds));

  for (const assets::MeshVertex& rVertex : oMesh.m_vctVertices)
  {
    CHECK(core::math::NearlyEqual(rVertex.m_v3Normal, core::math::Vec3(0.0f, 0.0f, 1.0f)));
    VerifyOrthonormalTangentFrame(rVertex);
  }
  VerifyTrianglesCcwConsistentWithNormals(oMesh);
}

TEST_CASE("CAssetManager loads, caches, and unloads .obj, .gltf/.glb, and .fbx meshes via scene::MeshHandle",
          "[assets][mesh][manager]")
{
  CTempDirGuard oTempDir("enginev4_test_asset_manager_meshes");

  // Create a minimal valid .obj.
  const std::string sObjPath = oTempDir.FilePath("tri.obj");
  constexpr std::string_view kObj =
      "v 0 0 0\n"
      "v 1 0 0\n"
      "v 0 1 0\n"
      "vt 0 0\n"
      "vt 1 0\n"
      "vt 0 1\n"
      "f 1/1 2/2 3/3\n";
  REQUIRE(WriteTextFile(sObjPath, kObj));

  // Create a minimal valid .glb.
  const std::string sGlbPath = oTempDir.FilePath("tri.glb");
  std::vector<uint8_t> vctBin;
  const std::vector<float> vctPos = {
      0.0f, 0.0f, 0.0f,
      0.0f, 0.0f, 2.0f,
      2.0f, 0.0f, 0.0f};
  AppendArrayBytes(vctBin, vctPos);

  const std::string sGlbJson =
      "{"
      "\"asset\":{\"version\":\"2.0\"},"
      "\"scene\":0,"
      "\"scenes\":[{\"nodes\":[0]}],"
      "\"nodes\":[{\"mesh\":0}],"
      "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
      "\"buffers\":[{\"byteLength\":" +
      std::to_string(vctBin.size()) +
      "}],"
      "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" +
      std::to_string(vctBin.size()) +
      "}],"
      "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[2,0,2]}]"
      "}";
  REQUIRE(WriteBinaryFile(sGlbPath, BuildGlbBytes(sGlbJson, vctBin)));

  // Create a minimal valid ASCII .fbx (UnitScaleFactor = 100.0 -> meters).
  const std::string sFbxPath = oTempDir.FilePath("tri.fbx");
  constexpr std::string_view kFbx =
      "; FBX 7.4.0 project file\n"
      "FBXHeaderExtension:  {\n"
      "  FBXHeaderVersion: 1003\n"
      "  FBXVersion: 7400\n"
      "}\n"
      "GlobalSettings:  {\n"
      "  Version: 1000\n"
      "  Properties70:  {\n"
      "    P: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"FrontAxis\", \"int\", \"Integer\", \"\",2\n"
      "    P: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
      "    P: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
      "    P: \"UnitScaleFactor\", \"double\", \"Number\", \"\",100.0\n"
      "  }\n"
      "}\n"
      "Objects:  {\n"
      "  Geometry: 1000, \"Geometry::Tri\", \"Mesh\" {\n"
      "    Vertices: *9 {\n"
      "      a: 0,0,0, 3,0,0, 0,4,0\n"
      "    }\n"
      "    PolygonVertexIndex: *3 {\n"
      "      a: 0,1,-3\n"
      "    }\n"
      "    GeometryVersion: 124\n"
      "  }\n"
      "  Model: 2000, \"Model::TriNode\", \"Mesh\" {\n"
      "    Version: 232\n"
      "  }\n"
      "}\n"
      "Connections:  {\n"
      "  C: \"OO\",1000,2000\n"
      "  C: \"OO\",2000,0\n"
      "}\n";
  REQUIRE(WriteTextFile(sFbxPath, kFbx));

  assets::CAssetManager oManager;
  oManager.SetAssetRoot(oTempDir.Path().string());

  REQUIRE(oManager.RegisterLoader<assets::MeshAsset>(
      assets::kExtObj,
      std::make_unique<assets::CObjMeshImporter>()));
  REQUIRE(oManager.RegisterLoader<assets::MeshAsset>(
      {assets::kExtGltf, assets::kExtGlb},
      std::make_unique<assets::CGltfMeshImporter>()));
  REQUIRE(oManager.RegisterLoader<assets::MeshAsset>(
      assets::kExtFbx,
      std::make_unique<assets::CFbxMeshImporter>()));

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;

  const scene::MeshHandle hObj1 = oManager.Load<assets::MeshAsset>("tri.obj", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hObj1.IsValid());

  // Cache hit returns the exact same generational handle.
  const scene::MeshHandle hObj2 = oManager.Load<assets::MeshAsset>("tri.obj", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  CHECK(hObj2 == hObj1);

  const assets::MeshAsset* pObjMesh = oManager.Get(hObj1);
  REQUIRE(pObjMesh != nullptr);
  CHECK(pObjMesh->TriangleCount() == 1u);
  CHECK(core::math::NearlyEqual(pObjMesh->m_oLocalBounds.m_v3Max, core::math::Vec3(1.0f, 1.0f, 0.0f)));

  const scene::MeshHandle hGlb = oManager.Load<assets::MeshAsset>("tri.glb", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hGlb.IsValid());
  CHECK(oManager.LoadedCount<assets::MeshAsset>() == 2u);

  const assets::MeshAsset* pGlbMesh = oManager.Get(hGlb);
  REQUIRE(pGlbMesh != nullptr);
  CHECK(pGlbMesh->TriangleCount() == 1u);
  CHECK(core::math::NearlyEqual(pGlbMesh->m_oLocalBounds.m_v3Max, core::math::Vec3(2.0f, 0.0f, 2.0f)));

  const scene::MeshHandle hFbx = oManager.Load<assets::MeshAsset>("tri.fbx", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hFbx.IsValid());
  CHECK(oManager.LoadedCount<assets::MeshAsset>() == 3u);

  const assets::MeshAsset* pFbxMesh = oManager.Get(hFbx);
  REQUIRE(pFbxMesh != nullptr);
  CHECK(pFbxMesh->TriangleCount() == 1u);
  CHECK(core::math::NearlyEqual(pFbxMesh->m_oLocalBounds.m_v3Max, core::math::Vec3(3.0f, 4.0f, 0.0f)));

  // Unload invalidates handles cleanly.
  REQUIRE(oManager.Unload(hObj1));
  CHECK_FALSE(oManager.IsLoaded(hObj1));
  CHECK(oManager.Get(hObj1) == nullptr);
  CHECK(oManager.LoadedCount<assets::MeshAsset>() == 2u);

  REQUIRE(oManager.Unload(hGlb));
  CHECK_FALSE(oManager.IsLoaded(hGlb));
  CHECK(oManager.LoadedCount<assets::MeshAsset>() == 1u);

  REQUIRE(oManager.Unload(hFbx));
  CHECK_FALSE(oManager.IsLoaded(hFbx));
  CHECK(oManager.Get(hFbx) == nullptr);
  CHECK(oManager.LoadedCount<assets::MeshAsset>() == 0u);
}

TEST_CASE("Mesh importers fail safely on nonexistent or corrupt files", "[assets][mesh][errors]")
{
  CTempDirGuard oTempDir("enginev4_test_importer_errors");

  const std::string sCorruptObj = oTempDir.FilePath("corrupt.obj");
  const std::string sCorruptGltf = oTempDir.FilePath("corrupt.gltf");
  const std::string sCorruptGlb = oTempDir.FilePath("corrupt.glb");
  const std::string sCorruptFbx = oTempDir.FilePath("corrupt.fbx");

  REQUIRE(WriteTextFile(sCorruptObj, "this is not valid obj geometry\nv 1 2 3\n"));
  REQUIRE(WriteTextFile(sCorruptGltf, "{ invalid json !!!"));
  REQUIRE(WriteBinaryFile(sCorruptGlb, {0x67u, 0x6Cu, 0x54u, 0x46u, 0x02u, 0x00u}));
  REQUIRE(WriteTextFile(sCorruptFbx, "not a valid fbx file {{{"));

  assets::CObjMeshImporter oObjImporter;
  assets::CGltfMeshImporter oGltfImporter;
  assets::CFbxMeshImporter oFbxImporter;
  assets::MeshAsset oMesh;

  CHECK_FALSE(oObjImporter.ImportFile("", oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oObjImporter.ImportFile(oTempDir.FilePath("does_not_exist.obj"), oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oObjImporter.ImportFile(sCorruptObj, oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oGltfImporter.ImportFile("", oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oGltfImporter.ImportFile(oTempDir.FilePath("does_not_exist.glb"), oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oGltfImporter.ImportFile(sCorruptGltf, oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oGltfImporter.ImportFile(sCorruptGlb, oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oFbxImporter.ImportFile("", oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oFbxImporter.ImportFile(oTempDir.FilePath("does_not_exist.fbx"), oMesh));
  CHECK(oMesh.IsEmpty());

  CHECK_FALSE(oFbxImporter.ImportFile(sCorruptFbx, oMesh));
  CHECK(oMesh.IsEmpty());
}
