#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AnimationClip.h"
#include "assets/AssetManager.h"
#include "assets/FbxAnimationImporter.h"
#include "assets/FbxMeshImporter.h"
#include "assets/GltfMeshImporter.h"
#include "assets/MeshAsset.h"
#include "assets/SkeletonAsset.h"
#include "core/jobs/JobSystem.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/Registry.h"
#include "render/AnimationDemo.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/ShadowPass.h"
#include "render/SkinningSystem.h"
#include "scene/SceneComponents.h"
#include "scene/SkinnedMeshRenderer.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace
{

class CTempFileGuard
{
public:
  explicit CTempFileGuard(std::filesystem::path _oPath)
    : m_oPath(std::move(_oPath))
  {
  }

  ~CTempFileGuard()
  {
    std::error_code oEc;
    std::filesystem::remove(m_oPath, oEc);
  }

  const std::filesystem::path& Path() const noexcept
  {
    return m_oPath;
  }

private:
  std::filesystem::path m_oPath;
};

[[nodiscard]] std::string Base64Encode(const std::vector<uint8_t>& _vctBytes)
{
  static constexpr char kTable[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string sOut;
  sOut.reserve(((_vctBytes.size() + 2u) / 3u) * 4u);

  for (size_t uIdx = 0u; uIdx < _vctBytes.size(); uIdx += 3u)
  {
    const uint32_t uB0 = _vctBytes[uIdx];
    const uint32_t uB1 = (uIdx + 1u < _vctBytes.size()) ? _vctBytes[uIdx + 1u] : 0u;
    const uint32_t uB2 = (uIdx + 2u < _vctBytes.size()) ? _vctBytes[uIdx + 2u] : 0u;
    const uint32_t uTriple = (uB0 << 16u) | (uB1 << 8u) | uB2;

    sOut.push_back(kTable[(uTriple >> 18u) & 0x3Fu]);
    sOut.push_back(kTable[(uTriple >> 12u) & 0x3Fu]);
    sOut.push_back((uIdx + 1u < _vctBytes.size()) ? kTable[(uTriple >> 6u) & 0x3Fu] : '=');
    sOut.push_back((uIdx + 2u < _vctBytes.size()) ? kTable[uTriple & 0x3Fu] : '=');
  }

  return sOut;
}

template <typename T>
void AppendBytes(std::vector<uint8_t>& _rBuf, const T* _pData, size_t _uCount)
{
  const size_t uOldSize = _rBuf.size();
  const size_t uByteCount = _uCount * sizeof(T);
  _rBuf.resize(uOldSize + uByteCount);
  std::memcpy(_rBuf.data() + uOldSize, _pData, uByteCount);
}

void AlignTo4(std::vector<uint8_t>& _rBuf)
{
  while ((_rBuf.size() & 3u) != 0u)
  {
    _rBuf.push_back(0u);
  }
}

[[nodiscard]] bool IsFiniteMat4(const core::math::Mat4& _m4Mat) noexcept
{
  const float* pData = _m4Mat.Data();
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    if (!std::isfinite(pData[uIdx]))
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] std::string BuildSkinnedTriangleGltfJson()
{
  std::vector<uint8_t> vctBin;

  // Positions (3 vertices in bind pose).
  const float afPos[9] = {
      0.0f, 0.0f, 0.0f,
      1.0f, 0.0f, 0.0f,
      0.0f, 2.0f, 0.0f};
  const size_t uPosOffset = vctBin.size();
  AppendBytes(vctBin, afPos, 9u);
  const size_t uPosLen = vctBin.size() - uPosOffset;

  // JOINTS_0 (UNSIGNED_SHORT VEC4)
  const uint16_t auJoints[12] = {
      0u, 0u, 0u, 0u,
      0u, 1u, 0u, 0u,
      1u, 2u, 0u, 0u};
  AlignTo4(vctBin);
  const size_t uJointsOffset = vctBin.size();
  AppendBytes(vctBin, auJoints, 12u);
  const size_t uJointsLen = vctBin.size() - uJointsOffset;

  // WEIGHTS_0 (FLOAT VEC4, intentionally unnormalized on vertex 1 to verify normalization)
  const float afWeights[12] = {
      1.0f, 0.0f, 0.0f, 0.0f,
      2.0f, 2.0f, 0.0f, 0.0f,
      0.25f, 0.75f, 0.0f, 0.0f};
  AlignTo4(vctBin);
  const size_t uWeightsOffset = vctBin.size();
  AppendBytes(vctBin, afWeights, 12u);
  const size_t uWeightsLen = vctBin.size() - uWeightsOffset;

  // Indices (UNSIGNED_SHORT SCALAR)
  const uint16_t auIndices[3] = {0u, 1u, 2u};
  AlignTo4(vctBin);
  const size_t uIdxOffset = vctBin.size();
  AppendBytes(vctBin, auIndices, 3u);
  const size_t uIdxLen = vctBin.size() - uIdxOffset;

  const std::string sBase64 = Base64Encode(vctBin);

  // Node 3 has both mesh=0 and skin=0 AND a non-zero translation [50, 0, 0].
  // Per glTF 2.0 Section 3.7.3.1, skinned mesh vertices must remain in bind pose (ignore [50,0,0]).
  std::ostringstream oJson;
  oJson << "{\n"
        << "  \"asset\": { \"version\": \"2.0\" },\n"
        << "  \"scene\": 0,\n"
        << "  \"scenes\": [{ \"nodes\": [0, 3] }],\n"
        << "  \"nodes\": [\n"
        << "    { \"name\": \"Root\", \"children\": [1] },\n"
        << "    { \"name\": \"Mid\", \"translation\": [0.0, 1.0, 0.0], \"children\": [2] },\n"
        << "    { \"name\": \"Tip\", \"translation\": [0.0, 1.0, 0.0] },\n"
        << "    { \"name\": \"SkinnedMeshNode\", \"mesh\": 0, \"skin\": 0, \"translation\": [50.0, 0.0, 0.0] }\n"
        << "  ],\n"
        << "  \"skins\": [\n"
        << "    { \"joints\": [0, 1, 2] }\n"
        << "  ],\n"
        << "  \"meshes\": [\n"
        << "    {\n"
        << "      \"primitives\": [{\n"
        << "        \"attributes\": { \"POSITION\": 0, \"JOINTS_0\": 1, \"WEIGHTS_0\": 2 },\n"
        << "        \"indices\": 3\n"
        << "      }]\n"
        << "    }\n"
        << "  ],\n"
        << "  \"buffers\": [{\n"
        << "    \"byteLength\": " << vctBin.size() << ",\n"
        << "    \"uri\": \"data:application/octet-stream;base64," << sBase64 << "\"\n"
        << "  }],\n"
        << "  \"bufferViews\": [\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uPosOffset << ", \"byteLength\": " << uPosLen << " },\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uJointsOffset << ", \"byteLength\": " << uJointsLen << " },\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uWeightsOffset << ", \"byteLength\": " << uWeightsLen << " },\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uIdxOffset << ", \"byteLength\": " << uIdxLen << " }\n"
        << "  ],\n"
        << "  \"accessors\": [\n"
        << "    { \"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC3\", \"min\": [0,0,0], \"max\": [1,2,0] },\n"
        << "    { \"bufferView\": 1, \"componentType\": 5123, \"count\": 3, \"type\": \"VEC4\" },\n"
        << "    { \"bufferView\": 2, \"componentType\": 5126, \"count\": 3, \"type\": \"VEC4\" },\n"
        << "    { \"bufferView\": 3, \"componentType\": 5123, \"count\": 3, \"type\": \"SCALAR\" }\n"
        << "  ]\n"
        << "}\n";
  return oJson.str();
}

// Synthetic ASCII FBX 7.4 with 5 bones influencing vertex 1 to verify top-4 truncation & normalization,
// plus a translated mesh node to verify skinned vertices stay in bind-pose geometry space.
[[nodiscard]] std::string BuildSkinnedFiveBoneFbxAscii()
{
  std::ostringstream oFbx;
  oFbx << "; FBX 7.4.0 project file\n"
       << "FBXHeaderExtension:  {\n"
       << "  FBXHeaderVersion: 1003\n"
       << "  FBXVersion: 7400\n"
       << "}\n"
       << "GlobalSettings:  {\n"
       << "  Version: 1000\n"
       << "  Properties70:  {\n"
       << "    P: \"UpAxis\", \"int\", \"Integer\", \"\",1\n"
       << "    P: \"UpAxisSign\", \"int\", \"Integer\", \"\",1\n"
       << "    P: \"FrontAxis\", \"int\", \"Integer\", \"\",2\n"
       << "    P: \"FrontAxisSign\", \"int\", \"Integer\", \"\",1\n"
       << "    P: \"CoordAxis\", \"int\", \"Integer\", \"\",0\n"
       << "    P: \"CoordAxisSign\", \"int\", \"Integer\", \"\",1\n"
       << "    P: \"UnitScaleFactor\", \"double\", \"Number\", \"\",1\n"
       << "  }\n"
       << "}\n"
       << "Objects:  {\n"
       << "  Model: 100, \"Model::Bone0\", \"LimbNode\" { Version: 232 }\n"
       << "  Model: 101, \"Model::Bone1\", \"LimbNode\" { Version: 232 }\n"
       << "  Model: 102, \"Model::Bone2\", \"LimbNode\" { Version: 232 }\n"
       << "  Model: 103, \"Model::Bone3\", \"LimbNode\" { Version: 232 }\n"
       << "  Model: 104, \"Model::Bone4\", \"LimbNode\" { Version: 232 }\n"
       << "  Geometry: 400, \"Geometry::TriMesh\", \"Mesh\" {\n"
       << "    Vertices: *9 {\n"
       << "      a: 0,0,0, 100,0,0, 0,100,0\n"
       << "    }\n"
       << "    PolygonVertexIndex: *3 {\n"
       << "      a: 0,1,-3\n"
       << "    }\n"
       << "    GeometryVersion: 124\n"
       << "  }\n"
       << "  Model: 401, \"Model::TriMesh\", \"Mesh\" {\n"
       << "    Version: 232\n"
       << "    Properties70:  {\n"
       << "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",9000,0,0\n"
       << "    }\n"
       << "  }\n"
       << "  Deformer: 500, \"Deformer::Rig\", \"Skin\" { Version: 101 }\n"
       << "  Deformer: 501, \"SubDeformer::C0\", \"Cluster\" {\n"
       << "    Version: 100\n"
       << "    Indexes: *2 { a: 0,1 }\n"
       << "    Weights: *2 { a: 1.0, 0.05 }\n"
       << "    Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "    TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "  }\n"
       << "  Deformer: 502, \"SubDeformer::C1\", \"Cluster\" {\n"
       << "    Version: 100\n"
       << "    Indexes: *1 { a: 1 }\n"
       << "    Weights: *1 { a: 0.40 }\n"
       << "    Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "    TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "  }\n"
       << "  Deformer: 503, \"SubDeformer::C2\", \"Cluster\" {\n"
       << "    Version: 100\n"
       << "    Indexes: *1 { a: 1 }\n"
       << "    Weights: *1 { a: 0.30 }\n"
       << "    Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "    TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "  }\n"
       << "  Deformer: 504, \"SubDeformer::C3\", \"Cluster\" {\n"
       << "    Version: 100\n"
       << "    Indexes: *1 { a: 1 }\n"
       << "    Weights: *1 { a: 0.20 }\n"
       << "    Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "    TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "  }\n"
       << "  Deformer: 505, \"SubDeformer::C4\", \"Cluster\" {\n"
       << "    Version: 100\n"
       << "    Indexes: *2 { a: 1,2 }\n"
       << "    Weights: *2 { a: 0.10, 1.0 }\n"
       << "    Transform: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "    TransformLink: *16 { a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 }\n"
       << "  }\n"
       << "}\n"
       << "Connections:  {\n"
       << "  C: \"OO\",100,0\n"
       << "  C: \"OO\",101,100\n"
       << "  C: \"OO\",102,101\n"
       << "  C: \"OO\",103,102\n"
       << "  C: \"OO\",104,103\n"
       << "  C: \"OO\",401,0\n"
       << "  C: \"OO\",400,401\n"
       << "  C: \"OO\",500,400\n"
       << "  C: \"OO\",501,500\n"
       << "  C: \"OO\",502,500\n"
       << "  C: \"OO\",503,500\n"
       << "  C: \"OO\",504,500\n"
       << "  C: \"OO\",505,500\n"
       << "  C: \"OO\",100,501\n"
       << "  C: \"OO\",101,502\n"
       << "  C: \"OO\",102,503\n"
       << "  C: \"OO\",103,504\n"
       << "  C: \"OO\",104,505\n"
       << "}\n";
  return oFbx.str();
}

// Builds a procedural 3-bone skeleton + walking clip for deterministic parallel skinning tests.
void BuildProceduralRig(assets::SkeletonAsset& _rSkeleton, assets::AnimationClip& _rClip)
{
  _rSkeleton.Clear();
  _rSkeleton.m_sName = "TestRig";
  _rSkeleton.m_vctJointNames = {"Root", "Spine", "Head"};
  _rSkeleton.m_vctParentIndices = {assets::kInvalidJointIndex, 0, 1};

  assets::JointTransform oRootBind = assets::JointTransform::Identity();
  assets::JointTransform oSpineBind = assets::JointTransform::Identity();
  oSpineBind.m_v3Translation = core::math::Vec3(0.0f, 1.0f, 0.0f);
  assets::JointTransform oHeadBind = assets::JointTransform::Identity();
  oHeadBind.m_v3Translation = core::math::Vec3(0.0f, 1.0f, 0.0f);

  _rSkeleton.m_vctBindLocalPoses = {oRootBind, oSpineBind, oHeadBind};
  _rSkeleton.m_vctInverseBindMatrices = {
      core::math::Mat4::Identity(),
      core::math::Mat4::Translate(core::math::Vec3(0.0f, -1.0f, 0.0f)),
      core::math::Mat4::Translate(core::math::Vec3(0.0f, -2.0f, 0.0f))};
  REQUIRE(_rSkeleton.Finalize());

  _rClip.Clear();
  _rClip.m_sName = "Walk";

  assets::AnimationChannel oRootChan;
  oRootChan.m_sJointName = "Root";
  oRootChan.m_oTranslation.m_vctTimes = {0.0f, 1.0f};
  oRootChan.m_oTranslation.m_vctValues = {
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3(2.0f, 0.0f, 0.0f)};

  assets::AnimationChannel oSpineChan;
  oSpineChan.m_sJointName = "Spine";
  oSpineChan.m_oRotation.m_vctTimes = {0.0f, 1.0f};
  oSpineChan.m_oRotation.m_vctValues = {
      core::math::Quat::Identity(),
      core::math::Quat::FromAxisAngle(core::math::Vec3::UnitZ(), core::math::kHalfPi)};

  _rClip.m_vctChannels = {oRootChan, oSpineChan};
  _rClip.RecalculateDuration();
  REQUIRE(_rClip.BindToSkeleton(_rSkeleton) == 2u);
  REQUIRE(_rClip.IsValid());
}

} // namespace

TEST_CASE("F5-02: MeshSkinData normalization and MeshAsset::BuildSkinnedVertices", "[assets][skinning]")
{
  SECTION("NormalizeWeights handles unnormalized, negative, zero, and NaN weights")
  {
    assets::MeshSkinData oSkin{};
    oSkin.m_auJoints[0] = 3u;
    oSkin.m_auJoints[1] = 5u;
    oSkin.m_v4Weights = core::math::Vec4(2.0f, 6.0f, -1.0f, std::numeric_limits<float>::quiet_NaN());
    oSkin.NormalizeWeights();

    REQUIRE(oSkin.m_v4Weights.m_fX == Catch::Approx(0.25f).margin(1e-5f));
    REQUIRE(oSkin.m_v4Weights.m_fY == Catch::Approx(0.75f).margin(1e-5f));
    REQUIRE(oSkin.m_v4Weights.m_fZ == Catch::Approx(0.0f).margin(1e-5f));
    REQUIRE(oSkin.m_v4Weights.m_fW == Catch::Approx(0.0f).margin(1e-5f));

    assets::MeshSkinData oZeroSkin{};
    oZeroSkin.m_auJoints[0] = 7u;
    oZeroSkin.m_v4Weights = core::math::Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    oZeroSkin.NormalizeWeights();

    REQUIRE(oZeroSkin.m_auJoints[0] == 0u);
    REQUIRE(oZeroSkin.m_v4Weights.m_fX == Catch::Approx(1.0f));
    REQUIRE(oZeroSkin.m_v4Weights.m_fY == Catch::Approx(0.0f));
  }

  SECTION("BuildSkinnedVertices interleaves skinned and static fallback meshes")
  {
    assets::MeshAsset oMesh;
    oMesh.m_vctVertices.resize(3u);
    oMesh.m_vctVertices[0].m_v3Position = core::math::Vec3(0.0f, 0.0f, 0.0f);
    oMesh.m_vctVertices[1].m_v3Position = core::math::Vec3(1.0f, 0.0f, 0.0f);
    oMesh.m_vctVertices[2].m_v3Position = core::math::Vec3(0.0f, 1.0f, 0.0f);
    oMesh.m_vctIndices = {0u, 1u, 2u};

    REQUIRE_FALSE(oMesh.HasSkinning());

    std::vector<assets::SkinnedMeshVertex> vctFallback;
    oMesh.BuildSkinnedVertices(vctFallback);
    REQUIRE(vctFallback.size() == 3u);
    for (const assets::SkinnedMeshVertex& rVtx : vctFallback)
    {
      REQUIRE(rVtx.m_auJoints[0] == 0u);
      REQUIRE(rVtx.m_v4Weights.m_fX == Catch::Approx(1.0f));
      REQUIRE(rVtx.m_v4Weights.m_fY == Catch::Approx(0.0f));
    }

    oMesh.m_vctSkinData.resize(3u);
    oMesh.m_vctSkinData[1].m_auJoints[0] = 2u;
    oMesh.m_vctSkinData[1].m_auJoints[1] = 4u;
    oMesh.m_vctSkinData[1].m_v4Weights = core::math::Vec4(3.0f, 1.0f, 0.0f, 0.0f);

    REQUIRE(oMesh.HasSkinning());
    oMesh.Finalize();

    std::vector<assets::SkinnedMeshVertex> vctSkinned;
    oMesh.BuildSkinnedVertices(vctSkinned);
    REQUIRE(vctSkinned.size() == 3u);
    REQUIRE(vctSkinned[1].m_auJoints[0] == 2u);
    REQUIRE(vctSkinned[1].m_auJoints[1] == 4u);
    REQUIRE(vctSkinned[1].m_v4Weights.m_fX == Catch::Approx(0.75f).margin(1e-5f));
    REQUIRE(vctSkinned[1].m_v4Weights.m_fY == Catch::Approx(0.25f).margin(1e-5f));
  }
}

TEST_CASE("F5-02: glTF and FBX skinned mesh importers extract JOINTS_0 and WEIGHTS_0", "[assets][skinning][importers]")
{
  SECTION("glTF skinned mesh preserves bind pose and extracts normalized JOINTS_0/WEIGHTS_0")
  {
    const std::filesystem::path oTmpPath =
        std::filesystem::temp_directory_path() / "enginev4_f502_skinned_test.gltf";
    CTempFileGuard oGuard(oTmpPath);
    {
      std::ofstream oOut(oTmpPath, std::ios::binary);
      const std::string sJson = BuildSkinnedTriangleGltfJson();
      oOut.write(sJson.data(), static_cast<std::streamsize>(sJson.size()));
    }

    assets::CGltfMeshImporter oImporter;
    assets::MeshAsset oMesh;
    REQUIRE(oImporter.ImportFile(oTmpPath.string(), oMesh));
    REQUIRE(oMesh.HasSkinning());
    REQUIRE(oMesh.VertexCount() == 3u);

    // Node translation [50,0,0] must be ignored for skinned meshes (bind pose preserved).
    REQUIRE(core::math::NearlyEqual(oMesh.m_vctVertices[0].m_v3Position, core::math::Vec3(0.0f, 0.0f, 0.0f), 1e-4f));
    REQUIRE(core::math::NearlyEqual(oMesh.m_vctVertices[1].m_v3Position, core::math::Vec3(1.0f, 0.0f, 0.0f), 1e-4f));
    REQUIRE(core::math::NearlyEqual(oMesh.m_vctVertices[2].m_v3Position, core::math::Vec3(0.0f, 2.0f, 0.0f), 1e-4f));

    // Vertex 1 had raw weights (2, 2, 0, 0) on joints (0, 1) -> normalized to (0.5, 0.5, 0, 0).
    REQUIRE(oMesh.m_vctSkinData[1].m_auJoints[0] == 0u);
    REQUIRE(oMesh.m_vctSkinData[1].m_auJoints[1] == 1u);
    REQUIRE(oMesh.m_vctSkinData[1].m_v4Weights.m_fX == Catch::Approx(0.5f).margin(1e-5f));
    REQUIRE(oMesh.m_vctSkinData[1].m_v4Weights.m_fY == Catch::Approx(0.5f).margin(1e-5f));

    // Vertex 2 had weights (0.25, 0.75) on joints (1, 2).
    REQUIRE(oMesh.m_vctSkinData[2].m_auJoints[0] == 1u);
    REQUIRE(oMesh.m_vctSkinData[2].m_auJoints[1] == 2u);
    REQUIRE(oMesh.m_vctSkinData[2].m_v4Weights.m_fX == Catch::Approx(0.25f).margin(1e-5f));
    REQUIRE(oMesh.m_vctSkinData[2].m_v4Weights.m_fY == Catch::Approx(0.75f).margin(1e-5f));
  }

  SECTION("FBX skinned mesh keeps top-4 influences matching CFbxAnimationImporter cluster order")
  {
    const std::filesystem::path oTmpPath =
        std::filesystem::temp_directory_path() / "enginev4_f502_skinned_test.fbx";
    CTempFileGuard oGuard(oTmpPath);
    const std::string sFbx = BuildSkinnedFiveBoneFbxAscii();
    {
      std::ofstream oOut(oTmpPath, std::ios::binary);
      oOut.write(sFbx.data(), static_cast<std::streamsize>(sFbx.size()));
    }

    // Verify CFbxAnimationImporter cluster ordering matches joint indices 0..4.
    assets::CFbxAnimationImporter oAnimImporter;
    assets::SkeletalImportResult oSkelResult;
    REQUIRE(oAnimImporter.ImportFile(oTmpPath.string(), oSkelResult));
    REQUIRE(oSkelResult.m_oSkeleton.JointCount() == 5u);
    REQUIRE(oSkelResult.m_oSkeleton.FindJointIndex("Bone0") == 0);
    REQUIRE(oSkelResult.m_oSkeleton.FindJointIndex("Bone1") == 1);
    REQUIRE(oSkelResult.m_oSkeleton.FindJointIndex("Bone2") == 2);
    REQUIRE(oSkelResult.m_oSkeleton.FindJointIndex("Bone3") == 3);
    REQUIRE(oSkelResult.m_oSkeleton.FindJointIndex("Bone4") == 4);

    assets::CFbxMeshImporter oMeshImporter;
    assets::MeshAsset oMesh;
    REQUIRE(oMeshImporter.ImportFile(oTmpPath.string(), oMesh));
    REQUIRE(oMesh.HasSkinning());
    REQUIRE(oMesh.VertexCount() == 3u);

    // Node Lcl Translation (9000 cm) must be ignored for skinned FBX mesh; geometry cm -> m.
    REQUIRE(core::math::NearlyEqual(oMesh.m_vctVertices[0].m_v3Position, core::math::Vec3(0.0f, 0.0f, 0.0f), 1e-4f));
    REQUIRE(core::math::NearlyEqual(oMesh.m_vctVertices[1].m_v3Position, core::math::Vec3(1.0f, 0.0f, 0.0f), 1e-4f));

    // Vertex 1 had 5 influences: Bone0=0.05 (dropped), Bone1=0.40, Bone2=0.30, Bone3=0.20, Bone4=0.10.
    // Top-4 sorted descending: joints [1, 2, 3, 4], weights [0.4, 0.3, 0.2, 0.1] (sum = 1.0).
    const assets::MeshSkinData& rV1Skin = oMesh.m_vctSkinData[1];
    REQUIRE(rV1Skin.m_auJoints[0] == 1u);
    REQUIRE(rV1Skin.m_auJoints[1] == 2u);
    REQUIRE(rV1Skin.m_auJoints[2] == 3u);
    REQUIRE(rV1Skin.m_auJoints[3] == 4u);
    REQUIRE(rV1Skin.m_v4Weights.m_fX == Catch::Approx(0.4f).margin(1e-5f));
    REQUIRE(rV1Skin.m_v4Weights.m_fY == Catch::Approx(0.3f).margin(1e-5f));
    REQUIRE(rV1Skin.m_v4Weights.m_fZ == Catch::Approx(0.2f).margin(1e-5f));
    REQUIRE(rV1Skin.m_v4Weights.m_fW == Catch::Approx(0.1f).margin(1e-5f));
  }
}

TEST_CASE("F5-02: CSkinningSystem parallel vs sequential bit-for-bit determinism and LBS parity", "[render][skinning]")
{
  assets::SkeletonAsset oSkeleton;
  assets::AnimationClip oClip;
  BuildProceduralRig(oSkeleton, oClip);

  SECTION("EvaluateBatch parallel matches sequential bit-for-bit with zero NaNs")
  {
    constexpr uint32_t kCharacterCount = 32u;
    const uint32_t uJointCount = oSkeleton.JointCount();
    const uint32_t uTotalJoints = kCharacterCount * uJointCount;

    std::vector<render::SSkinningEvalTask> vctTasks(kCharacterCount);
    for (uint32_t uIdx = 0u; uIdx < kCharacterCount; ++uIdx)
    {
      vctTasks[uIdx].m_pSkeleton = &oSkeleton;
      vctTasks[uIdx].m_pClip = (uIdx % 5u == 0u) ? nullptr : &oClip;
      vctTasks[uIdx].m_fPlaybackTime = static_cast<float>(uIdx) * 0.07f;
      vctTasks[uIdx].m_uPaletteOffset = uIdx * uJointCount;
      vctTasks[uIdx].m_uJointCount = uJointCount;
      vctTasks[uIdx].m_bLoop = true;
    }

    render::CSkinningSystem oSeqSystem;
    render::SSkinningConfig oSeqCfg{};
    oSeqCfg.m_uMaxTotalJointsPerFrame = uTotalJoints;
    oSeqCfg.m_uMaxJointsPerSkeleton = 16u;
    oSeqCfg.m_uWorkerSlotCount = 1u;
    oSeqSystem.Initialize(oSeqCfg);

    const render::SSkinningEvalStats oSeqStats =
        oSeqSystem.EvaluateBatch(vctTasks.data(), kCharacterCount, uTotalJoints, nullptr);
    REQUIRE(oSeqStats.m_uEvaluatedCount == kCharacterCount);
    REQUIRE(oSeqStats.m_uTotalJointsUploaded == uTotalJoints);
    REQUIRE_FALSE(oSeqStats.m_bUsedParallelFor);

    core::jobs::CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(4u));

    render::CSkinningSystem oParSystem;
    render::SSkinningConfig oParCfg = oSeqCfg;
    oParCfg.m_uParallelBatchSize = 2u;
    oParCfg.m_uWorkerSlotCount = oJobSystem.ThreadSlotCount();
    oParSystem.Initialize(oParCfg);

    const render::SSkinningEvalStats oParStats =
        oParSystem.EvaluateBatch(vctTasks.data(), kCharacterCount, uTotalJoints, &oJobSystem);
    REQUIRE(oParStats.m_uEvaluatedCount == kCharacterCount);
    REQUIRE(oParStats.m_uTotalJointsUploaded == uTotalJoints);
    REQUIRE(oParStats.m_bUsedParallelFor);

    REQUIRE(oSeqSystem.GetPaletteByteSize() == oParSystem.GetPaletteByteSize());
    REQUIRE(oSeqSystem.GetPaletteMatrixCount() == uTotalJoints);
    REQUIRE(std::memcmp(
                oSeqSystem.GetPaletteData(),
                oParSystem.GetPaletteData(),
                oSeqSystem.GetPaletteByteSize()) == 0);

    for (uint32_t uMat = 0u; uMat < uTotalJoints; ++uMat)
    {
      REQUIRE(IsFiniteMat4(oParSystem.GetPaletteData()[uMat]));
    }

    oJobSystem.Shutdown();
  }

  SECTION("EvaluateCpuLinearBlendSkinning matches bone matrix math and clamps out-of-range joints")
  {
    core::math::Mat4 am4Palette[2] = {
        core::math::Mat4::Translate(core::math::Vec3(2.0f, 0.0f, 0.0f)),
        core::math::Mat4::Translate(core::math::Vec3(0.0f, 4.0f, 0.0f))};

    assets::SkinnedMeshVertex oVtx{};
    oVtx.m_v3Position = core::math::Vec3(1.0f, 1.0f, 0.0f);
    oVtx.m_v3Normal = core::math::Vec3(0.0f, 1.0f, 0.0f);
    oVtx.m_v4Tangent = core::math::Vec4(1.0f, 0.0f, 0.0f, -1.0f);
    oVtx.m_auJoints[0] = 0u;
    oVtx.m_auJoints[1] = 1u;
    oVtx.m_v4Weights = core::math::Vec4(0.5f, 0.5f, 0.0f, 0.0f);

    const render::SCpuSkinnedVertexResult oBlended =
        render::EvaluateCpuLinearBlendSkinning(oVtx, am4Palette, 2u);
    REQUIRE(core::math::NearlyEqual(oBlended.m_v3Position, core::math::Vec3(2.0f, 3.0f, 0.0f), 1e-5f));
    REQUIRE(core::math::NearlyEqual(oBlended.m_v3Normal, core::math::Vec3(0.0f, 1.0f, 0.0f), 1e-5f));
    REQUIRE(oBlended.m_v4Tangent.m_fW == Catch::Approx(-1.0f));

    // Out-of-bounds joint index 999 must clamp defensively to joint 1 (no crash, valid output).
    oVtx.m_auJoints[0] = 999u;
    oVtx.m_v4Weights = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
    const render::SCpuSkinnedVertexResult oClamped =
        render::EvaluateCpuLinearBlendSkinning(oVtx, am4Palette, 2u);
    REQUIRE(core::math::NearlyEqual(oClamped.m_v3Position, core::math::Vec3(1.0f, 5.0f, 0.0f), 1e-5f));
  }

  SECTION("ECS SkinnedMeshRenderer registration and CSkinningSystem::Update")
  {
    ecs::CRegistry oRegistry;
    scene::RegisterSceneComponents(oRegistry);

    const ecs::ComponentDescriptor* pDesc = oRegistry.GetComponentDescriptor<scene::SkinnedMeshRenderer>();
    REQUIRE(pDesc != nullptr);
    REQUIRE(std::string_view(pDesc->m_szName) == "SkinnedMeshRenderer");
    REQUIRE(pDesc->m_vctFields.size() >= 10u);

    class CMemorySkeletonLoader final : public assets::IAssetLoader<assets::SkeletonAsset>
    {
    public:
      explicit CMemorySkeletonLoader(assets::SkeletonAsset _oAsset)
        : m_oAsset(std::move(_oAsset))
      {
      }

      bool Load(const assets::AssetLoadContext&, assets::SkeletonAsset& _rOutAsset) override
      {
        _rOutAsset = m_oAsset;
        return true;
      }

    private:
      assets::SkeletonAsset m_oAsset;
    };

    class CMemoryClipLoader final : public assets::IAssetLoader<assets::AnimationClip>
    {
    public:
      explicit CMemoryClipLoader(assets::AnimationClip _oAsset)
        : m_oAsset(std::move(_oAsset))
      {
      }

      bool Load(const assets::AssetLoadContext&, assets::AnimationClip& _rOutAsset) override
      {
        _rOutAsset = m_oAsset;
        return true;
      }

    private:
      assets::AnimationClip m_oAsset;
    };

    assets::CAssetManager oAssetManager;
    REQUIRE(oAssetManager.RegisterLoader<assets::SkeletonAsset>(
        ".skel", std::make_unique<CMemorySkeletonLoader>(oSkeleton)));
    REQUIRE(oAssetManager.RegisterLoader<assets::AnimationClip>(
        ".anim", std::make_unique<CMemoryClipLoader>(oClip)));

    const scene::SkeletonHandle hSkel = oAssetManager.Load<assets::SkeletonAsset>("rig.skel");
    const scene::AnimationClipHandle hClip = oAssetManager.Load<assets::AnimationClip>("walk.anim");
    REQUIRE(hSkel.IsValid());
    REQUIRE(hClip.IsValid());

    const ecs::Entity hChar0 = oRegistry.CreateEntity();
    scene::SkinnedMeshRenderer& rChar0 = oRegistry.Emplace<scene::SkinnedMeshRenderer>(hChar0);
    rChar0.m_hSkeleton = hSkel;
    rChar0.m_hClip = hClip;
    rChar0.m_fPlaybackTime = 0.0f;

    const ecs::Entity hHidden = oRegistry.CreateEntity();
    scene::SkinnedMeshRenderer& rHidden = oRegistry.Emplace<scene::SkinnedMeshRenderer>(hHidden);
    rHidden.m_hSkeleton = hSkel;
    rHidden.m_bVisible = false;

    const ecs::Entity hChar1 = oRegistry.CreateEntity();
    scene::SkinnedMeshRenderer& rChar1 = oRegistry.Emplace<scene::SkinnedMeshRenderer>(hChar1);
    rChar1.m_hSkeleton = hSkel;
    rChar1.m_hClip = hClip;

    render::CSkinningSystem oSystem;
    render::SSkinningConfig oCfg{};
    oCfg.m_uMaxTotalJointsPerFrame = 6u; // Exactly enough for 2 characters (3 joints each).
    oCfg.m_uMaxJointsPerSkeleton = 16u;
    oSystem.Initialize(oCfg);

    core::jobs::CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(2u));

    const render::SSkinningEvalStats oStats = oSystem.Update(oRegistry, oAssetManager, 0.5f, &oJobSystem);
    REQUIRE(oStats.m_uEvaluatedCount == 2u);
    REQUIRE(oStats.m_uSkippedInvalidCount == 1u);
    REQUIRE(oStats.m_uOverflowDroppedCount == 0u);
    REQUIRE(oStats.m_uTotalJointsUploaded == 6u);

    const auto& rUpdated0 = oRegistry.Get<scene::SkinnedMeshRenderer>(hChar0);
    const auto& rUpdatedHidden = oRegistry.Get<scene::SkinnedMeshRenderer>(hHidden);
    const auto& rUpdated1 = oRegistry.Get<scene::SkinnedMeshRenderer>(hChar1);
    REQUIRE(rUpdated0.HasValidPaletteSlice());
    REQUIRE(rUpdated0.m_uPaletteOffset == 0u);
    REQUIRE(rUpdated0.m_uJointCount == 3u);
    REQUIRE(rUpdated0.m_fPlaybackTime == Catch::Approx(0.5f));
    REQUIRE_FALSE(rUpdatedHidden.HasValidPaletteSlice());
    REQUIRE(rUpdated1.HasValidPaletteSlice());
    REQUIRE(rUpdated1.m_uPaletteOffset == 3u);
    REQUIRE(rUpdated1.m_uJointCount == 3u);

    // At t=0.5s, Root moved +1.0m on X, so joint 0 skinning translation must be (1, 0, 0).
    REQUIRE(core::math::NearlyEqual(
        oSystem.GetPaletteData()[0].Column(3u).XYZ(),
        core::math::Vec3(1.0f, 0.0f, 0.0f),
        1e-4f));

    oJobSystem.Shutdown();
  }
}

TEST_CASE("F5-02: CPbrPass and CShadowDepthPass execute skinned draws cleanly on HeadlessDevice",
          "[render][skinning][headless]")
{
  std::unique_ptr<render::IRenderDevice> pDevice = render::CreateHeadlessDevice();
  REQUIRE(pDevice != nullptr);
  REQUIRE(pDevice->Initialize({640, 360, "SkinningHeadlessTest"}));

  render::CShadowDepthPass oShadowPass;
  render::CPbrPass oPbrPass;
  std::string sError;
  REQUIRE(oShadowPass.Initialize(*pDevice, render::Backend::Headless, {}, &sError));
  REQUIRE(oPbrPass.Initialize(*pDevice, render::Backend::Headless, &sError));

  // Build a minimal skinned vertex buffer and index buffer.
  assets::SkinnedMeshVertex aVerts[3]{};
  aVerts[0].m_v3Position = core::math::Vec3(0.0f, 0.0f, 0.0f);
  aVerts[1].m_v3Position = core::math::Vec3(1.0f, 0.0f, 0.0f);
  aVerts[2].m_v3Position = core::math::Vec3(0.0f, 1.0f, 0.0f);
  const uint32_t aIndices[3] = {0u, 1u, 2u};

  render::BufferDesc oVbDesc{};
  oVbDesc.size = sizeof(aVerts);
  oVbDesc.usage = render::BufferUsage::Vertex;
  oVbDesc.initialData = aVerts;
  const render::Buffer oVb = pDevice->CreateBuffer(oVbDesc);
  REQUIRE(static_cast<bool>(oVb));

  render::BufferDesc oIbDesc{};
  oIbDesc.size = sizeof(aIndices);
  oIbDesc.usage = render::BufferUsage::Index;
  oIbDesc.initialData = aIndices;
  const render::Buffer oIb = pDevice->CreateBuffer(oIbDesc);
  REQUIRE(static_cast<bool>(oIb));

  const core::math::Mat4 aPalette[2] = {
      core::math::Mat4::Identity(),
      core::math::Mat4::Translate(core::math::Vec3(0.0f, 1.0f, 0.0f))};

  render::CRenderGraph oGraph;
  REQUIRE(pDevice->BeginFrame({0, 0, 0, 255}));

  const render::SGpuLightSceneData oLights = render::MakeDefaultPbrLightScene();
  oShadowPass.BeginPass(core::math::Mat4::Identity(), true);
  oShadowPass.SetSkinningPalette(aPalette, 2u);

  render::SShadowDrawItem oShadowDraw{};
  oShadowDraw.m_oVertices = {oVb, 0u, sizeof(aVerts)};
  oShadowDraw.m_oIndices = {oIb, 0u, sizeof(aIndices)};
  oShadowDraw.m_uIndexCount = 3u;
  oShadowDraw.m_bSkinned = true;
  oShadowDraw.m_uSkinningOffset = 0u;
  oShadowDraw.m_uSkinningJointCount = 2u;
  REQUIRE(oShadowPass.SubmitDraw(oShadowDraw));

  oPbrPass.BeginPass(oLights, core::math::Mat4::Identity(), core::math::Vec3(0.0f, 0.0f, 3.0f));
  oPbrPass.SetDirectionalShadowData(oShadowPass.GetGpuShadowData(), oShadowPass.GetShadowDepthTexture());
  oPbrPass.SetSkinningPalette(aPalette, 2u);

  const uint32_t uMatIdx = oPbrPass.AddMaterial(render::SGpuMaterialData{});
  REQUIRE(uMatIdx == 0u);

  render::SPbrDrawItem oPbrDraw{};
  oPbrDraw.m_oVertices = {oVb, 0u, sizeof(aVerts)};
  oPbrDraw.m_oIndices = {oIb, 0u, sizeof(aIndices)};
  oPbrDraw.m_uIndexCount = 3u;
  oPbrDraw.m_uMaterialIndex = uMatIdx;
  oPbrDraw.m_bSkinned = true;
  oPbrDraw.m_uSkinningOffset = 0u;
  oPbrDraw.m_uSkinningJointCount = 2u;
  REQUIRE(oPbrPass.SubmitDraw(oPbrDraw));

  oGraph.Reset();
  const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");
  const render::RGResourceHandle hDepth = oGraph.ImportDepthTexture("MainDepth");
  const render::RGResourceHandle hShadowMap = oShadowPass.AddToRenderGraph(oGraph);
  oPbrPass.AddToRenderGraph(oGraph, hBackbuffer, hDepth, render::ELoadOp::Clear,
                            render::Color{10, 12, 16, 255}, render::ELoadOp::Clear, "PbrPass", hShadowMap);
  REQUIRE(oGraph.Compile());
  oGraph.Execute(*pDevice);

  pDevice->EndFrame();

  REQUIRE(oShadowPass.GetLastFrameDrawCount() == 1u);
  REQUIRE(oPbrPass.GetLastFrameDrawCount() == 1u);

  pDevice->DestroyBuffer(oIb);
  pDevice->DestroyBuffer(oVb);
  oPbrPass.Shutdown(*pDevice);
  oShadowPass.Shutdown(*pDevice);
  pDevice->Shutdown();
}

TEST_CASE("CAnimationDemo initializes procedurally and renders multiple frames headlessly", "[render][skinning][demo]")
{
  std::unique_ptr<render::IRenderDevice> pDevice = render::CreateHeadlessDevice();
  REQUIRE(pDevice != nullptr);

  render::WindowDesc oWindow{};
  oWindow.width = 640;
  oWindow.height = 360;
  oWindow.title = "AnimationDemoHeadlessTest";
  REQUIRE(pDevice->Initialize(oWindow));

  render::CAnimationDemo oDemo;
  std::string sError;
  REQUIRE(oDemo.Initialize(*pDevice, render::Backend::Headless, &sError));
  REQUIRE(oDemo.IsInitialized());

  for (int iFrame = 0; iFrame < 3; ++iFrame)
  {
    pDevice->PollEvents();
    REQUIRE(pDevice->BeginFrame(render::Color{16, 20, 28, 255}));
    REQUIRE(oDemo.RenderFrame(*pDevice, 0.016f, nullptr));
    pDevice->EndFrame();

    const render::SSkinningEvalStats& rStats = oDemo.GetLastSkinningStats();
    REQUIRE(rStats.m_uEvaluatedCount == 5u);
    REQUIRE(rStats.m_uTotalJointsUploaded == 35u);
    REQUIRE(rStats.m_uSkippedInvalidCount == 0u);
    REQUIRE(rStats.m_uOverflowDroppedCount == 0u);
  }

  oDemo.Shutdown(*pDevice);
  REQUIRE_FALSE(oDemo.IsInitialized());
  pDevice->Shutdown();
}
