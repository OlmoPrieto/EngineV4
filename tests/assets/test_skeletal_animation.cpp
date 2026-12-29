#include <catch2/catch_test_macros.hpp>

#include "assets/AnimationClip.h"
#include "assets/FbxAnimationImporter.h"
#include "assets/GltfAnimationImporter.h"
#include "assets/SkeletonAsset.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace
{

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
    const uint32_t uB0 = _vctData[uIdx++];
    const bool bHas1 = (uIdx < _vctData.size());
    const uint32_t uB1 = bHas1 ? _vctData[uIdx++] : 0u;
    const bool bHas2 = (uIdx < _vctData.size());
    const uint32_t uB2 = bHas2 ? _vctData[uIdx++] : 0u;

    const uint32_t uTriple = (uB0 << 16u) | (uB1 << 8u) | uB2;
    sOut.push_back(kAlphabet[(uTriple >> 18u) & 0x3Fu]);
    sOut.push_back(kAlphabet[(uTriple >> 12u) & 0x3Fu]);
    sOut.push_back(bHas1 ? kAlphabet[(uTriple >> 6u) & 0x3Fu] : '=');
    sOut.push_back(bHas2 ? kAlphabet[uTriple & 0x3Fu] : '=');
  }

  return sOut;
}

[[nodiscard]] bool IsFiniteMat4(const core::math::Mat4& _m4Matrix) noexcept
{
  const float* pData = _m4Matrix.Data();
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    if (!std::isfinite(pData[uIdx]))
    {
      return false;
    }
  }
  return true;
}

// Builds a self-contained glTF 2.0 JSON document (with base64 buffer) containing:
// - 3-bone hierarchy: Root (0,0,0) -> Spine (0,1,0) -> Hand (0,1,0)
// - Inverse bind matrices for all 3 joints
// - 1 animation clip "Walk" covering t in [0.0, 1.0]:
//     * Root translation (LINEAR): (0,0,0) -> (2,0,0)
//     * Spine rotation   (LINEAR): Identity -> +90 deg around Z
//     * Hand scale       (STEP):   (1,1,1) -> (2,2,2)
[[nodiscard]] std::string BuildSkinnedRigGltfJson()
{
  std::vector<uint8_t> vctBin;

  // Accessor 0: 3 inverse bind matrices (Mat4, 16 floats each, column-major).
  const core::math::Mat4 m4IbmRoot = core::math::Mat4::Identity();
  const core::math::Mat4 m4IbmSpine = core::math::Mat4::Translate(core::math::Vec3(0.0f, -1.0f, 0.0f));
  const core::math::Mat4 m4IbmHand = core::math::Mat4::Translate(core::math::Vec3(0.0f, -2.0f, 0.0f));

  const size_t uIbmOffset = vctBin.size();
  std::vector<float> vctIbmFloats;
  vctIbmFloats.reserve(48u);
  for (const core::math::Mat4* pMat : {&m4IbmRoot, &m4IbmSpine, &m4IbmHand})
  {
    const float* pData = pMat->Data();
    vctIbmFloats.insert(vctIbmFloats.end(), pData, pData + 16u);
  }
  AppendArrayBytes(vctBin, vctIbmFloats);
  const size_t uIbmLength = vctBin.size() - uIbmOffset;

  // Accessor 1: Timestamps [0.0f, 1.0f]
  const size_t uTimesOffset = vctBin.size();
  const std::vector<float> vctTimes = {0.0f, 1.0f};
  AppendArrayBytes(vctBin, vctTimes);
  const size_t uTimesLength = vctBin.size() - uTimesOffset;

  // Accessor 2: Root translation [(0,0,0), (2,0,0)]
  const size_t uTransOffset = vctBin.size();
  const std::vector<float> vctTrans = {
      0.0f, 0.0f, 0.0f,
      2.0f, 0.0f, 0.0f};
  AppendArrayBytes(vctBin, vctTrans);
  const size_t uTransLength = vctBin.size() - uTransOffset;

  // Accessor 3: Spine rotation [Identity, RotZ(+90 deg)]
  const core::math::Quat qIdentity = core::math::Quat::Identity();
  const core::math::Quat qRotZ90 =
      core::math::Quat::FromAxisAngle(core::math::Vec3::UnitZ(), core::math::kHalfPi);
  const size_t uRotOffset = vctBin.size();
  const std::vector<float> vctRot = {
      qIdentity.m_fX, qIdentity.m_fY, qIdentity.m_fZ, qIdentity.m_fW,
      qRotZ90.m_fX, qRotZ90.m_fY, qRotZ90.m_fZ, qRotZ90.m_fW};
  AppendArrayBytes(vctBin, vctRot);
  const size_t uRotLength = vctBin.size() - uRotOffset;

  // Accessor 4: Hand scale [(1,1,1), (2,2,2)]
  const size_t uScaleOffset = vctBin.size();
  const std::vector<float> vctScale = {
      1.0f, 1.0f, 1.0f,
      2.0f, 2.0f, 2.0f};
  AppendArrayBytes(vctBin, vctScale);
  const size_t uScaleLength = vctBin.size() - uScaleOffset;

  const std::string sBase64 = EncodeBase64(vctBin);

  std::ostringstream oJson;
  oJson << "{\n"
        << "  \"asset\": { \"version\": \"2.0\" },\n"
        << "  \"scene\": 0,\n"
        << "  \"scenes\": [ { \"nodes\": [0] } ],\n"
        << "  \"nodes\": [\n"
        << "    { \"name\": \"Root\", \"children\": [1], \"translation\": [0.0, 0.0, 0.0] },\n"
        << "    { \"name\": \"Spine\", \"children\": [2], \"translation\": [0.0, 1.0, 0.0] },\n"
        << "    { \"name\": \"Hand\", \"translation\": [0.0, 1.0, 0.0] }\n"
        << "  ],\n"
        << "  \"skins\": [\n"
        << "    {\n"
        << "      \"name\": \"Rig\",\n"
        << "      \"inverseBindMatrices\": 0,\n"
        << "      \"skeleton\": 0,\n"
        << "      \"joints\": [0, 1, 2]\n"
        << "    }\n"
        << "  ],\n"
        << "  \"animations\": [\n"
        << "    {\n"
        << "      \"name\": \"Walk\",\n"
        << "      \"samplers\": [\n"
        << "        { \"input\": 1, \"output\": 2, \"interpolation\": \"LINEAR\" },\n"
        << "        { \"input\": 1, \"output\": 3, \"interpolation\": \"LINEAR\" },\n"
        << "        { \"input\": 1, \"output\": 4, \"interpolation\": \"STEP\" }\n"
        << "      ],\n"
        << "      \"channels\": [\n"
        << "        { \"sampler\": 0, \"target\": { \"node\": 0, \"path\": \"translation\" } },\n"
        << "        { \"sampler\": 1, \"target\": { \"node\": 1, \"path\": \"rotation\" } },\n"
        << "        { \"sampler\": 2, \"target\": { \"node\": 2, \"path\": \"scale\" } }\n"
        << "      ]\n"
        << "    }\n"
        << "  ],\n"
        << "  \"buffers\": [\n"
        << "    {\n"
        << "      \"byteLength\": " << vctBin.size() << ",\n"
        << "      \"uri\": \"data:application/octet-stream;base64," << sBase64 << "\"\n"
        << "    }\n"
        << "  ],\n"
        << "  \"bufferViews\": [\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uIbmOffset << ", \"byteLength\": " << uIbmLength << " },\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uTimesOffset << ", \"byteLength\": " << uTimesLength << " },\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uTransOffset << ", \"byteLength\": " << uTransLength << " },\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uRotOffset << ", \"byteLength\": " << uRotLength << " },\n"
        << "    { \"buffer\": 0, \"byteOffset\": " << uScaleOffset << ", \"byteLength\": " << uScaleLength << " }\n"
        << "  ],\n"
        << "  \"accessors\": [\n"
        << "    { \"bufferView\": 0, \"componentType\": 5126, \"count\": 3, \"type\": \"MAT4\" },\n"
        << "    { \"bufferView\": 1, \"componentType\": 5126, \"count\": 2, \"type\": \"SCALAR\", \"min\": [0.0], \"max\": [1.0] },\n"
        << "    { \"bufferView\": 2, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC3\" },\n"
        << "    { \"bufferView\": 3, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC4\" },\n"
        << "    { \"bufferView\": 4, \"componentType\": 5126, \"count\": 2, \"type\": \"VEC3\" }\n"
        << "  ]\n"
        << "}\n";

  return oJson.str();
}

// Builds a self-contained ASCII FBX 7.4 document (in centimeters, Right-Handed Y-Up) containing:
// - 3-bone hierarchy: Root (0,0,0) -> Spine (0,100,0 cm = 0,1,0 m) -> Hand (0,100,0 cm = 0,1,0 m)
// - Optional Skin deformer "Rig" with 3 clusters and bind TransformLink matrices
// - 1 AnimationStack "Walk" covering t in [0.0, 1.0] seconds (46186158000 FBX ticks/sec):
//     * Root Lcl Translation: (0,0,0) -> (200,0,0) cm  [= (0,0,0) -> (2,0,0) m]
//     * Spine Lcl Rotation:   (0,0,0) -> (0,0,90) deg
//     * Hand Lcl Scaling:     (1,1,1) -> (2,2,2)
[[nodiscard]] std::string BuildSkinnedRigFbxAscii(bool _bIncludeSkinDeformer)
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
       << "  NodeAttribute: 101, \"NodeAttribute::Root\", \"LimbNode\" {\n"
       << "    TypeFlags: \"Skeleton\"\n"
       << "  }\n"
       << "  Model: 100, \"Model::Root\", \"LimbNode\" {\n"
       << "    Version: 232\n"
       << "    Properties70:  {\n"
       << "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,0,0\n"
       << "    }\n"
       << "  }\n"
       << "  NodeAttribute: 201, \"NodeAttribute::Spine\", \"LimbNode\" {\n"
       << "    TypeFlags: \"Skeleton\"\n"
       << "  }\n"
       << "  Model: 200, \"Model::Spine\", \"LimbNode\" {\n"
       << "    Version: 232\n"
       << "    Properties70:  {\n"
       << "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,100,0\n"
       << "    }\n"
       << "  }\n"
       << "  NodeAttribute: 301, \"NodeAttribute::Hand\", \"LimbNode\" {\n"
       << "    TypeFlags: \"Skeleton\"\n"
       << "  }\n"
       << "  Model: 300, \"Model::Hand\", \"LimbNode\" {\n"
       << "    Version: 232\n"
       << "    Properties70:  {\n"
       << "      P: \"Lcl Translation\", \"Lcl Translation\", \"\", \"A\",0,100,0\n"
       << "    }\n"
       << "  }\n";

  if (_bIncludeSkinDeformer)
  {
    oFbx << "  Geometry: 400, \"Geometry::TriMesh\", \"Mesh\" {\n"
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
         << "  }\n"
         << "  Deformer: 500, \"Deformer::Rig\", \"Skin\" {\n"
         << "    Version: 101\n"
         << "    Link_DeformAcuracy: 50\n"
         << "  }\n"
         << "  Deformer: 501, \"SubDeformer::RootCluster\", \"Cluster\" {\n"
         << "    Version: 100\n"
         << "    Indexes: *1 {\n"
         << "      a: 0\n"
         << "    }\n"
         << "    Weights: *1 {\n"
         << "      a: 1.0\n"
         << "    }\n"
         << "    Transform: *16 {\n"
         << "      a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1\n"
         << "    }\n"
         << "    TransformLink: *16 {\n"
         << "      a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1\n"
         << "    }\n"
         << "  }\n"
         << "  Deformer: 502, \"SubDeformer::SpineCluster\", \"Cluster\" {\n"
         << "    Version: 100\n"
         << "    Indexes: *1 {\n"
         << "      a: 1\n"
         << "    }\n"
         << "    Weights: *1 {\n"
         << "      a: 1.0\n"
         << "    }\n"
         << "    Transform: *16 {\n"
         << "      a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,-100,0,1\n"
         << "    }\n"
         << "    TransformLink: *16 {\n"
         << "      a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,100,0,1\n"
         << "    }\n"
         << "  }\n"
         << "  Deformer: 503, \"SubDeformer::HandCluster\", \"Cluster\" {\n"
         << "    Version: 100\n"
         << "    Indexes: *1 {\n"
         << "      a: 2\n"
         << "    }\n"
         << "    Weights: *1 {\n"
         << "      a: 1.0\n"
         << "    }\n"
         << "    Transform: *16 {\n"
         << "      a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,-200,0,1\n"
         << "    }\n"
         << "    TransformLink: *16 {\n"
         << "      a: 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,200,0,1\n"
         << "    }\n"
         << "  }\n";
  }

  oFbx << "  AnimationStack: 600, \"AnimStack::Walk\", \"\" {\n"
       << "    Properties70:  {\n"
       << "      P: \"LocalStart\", \"KTime\", \"Time\", \"\",0\n"
       << "      P: \"LocalStop\", \"KTime\", \"Time\", \"\",46186158000\n"
       << "      P: \"ReferenceStart\", \"KTime\", \"Time\", \"\",0\n"
       << "      P: \"ReferenceStop\", \"KTime\", \"Time\", \"\",46186158000\n"
       << "    }\n"
       << "  }\n"
       << "  AnimationLayer: 601, \"AnimLayer::BaseLayer\", \"\" {\n"
       << "  }\n"
       << "  AnimationCurveNode: 700, \"AnimCurveNode::T\", \"\" {\n"
       << "    Properties70:  {\n"
       << "      P: \"d|X\", \"Number\", \"\", \"A\",0\n"
       << "      P: \"d|Y\", \"Number\", \"\", \"A\",0\n"
       << "      P: \"d|Z\", \"Number\", \"\", \"A\",0\n"
       << "    }\n"
       << "  }\n"
       << "  AnimationCurve: 701, \"AnimCurve::\", \"\" {\n"
       << "    Default: 0\n"
       << "    KeyVer: 4008\n"
       << "    KeyTime: *2 {\n"
       << "      a: 0,46186158000\n"
       << "    }\n"
       << "    KeyValueFloat: *2 {\n"
       << "      a: 0,200\n"
       << "    }\n"
       << "    KeyAttrFlags: *1 {\n"
       << "      a: 4\n"
       << "    }\n"
       << "    KeyAttrDataFloat: *4 {\n"
       << "      a: 0,0,0,0\n"
       << "    }\n"
       << "    KeyAttrRefCount: *1 {\n"
       << "      a: 2\n"
       << "    }\n"
       << "  }\n"
       << "  AnimationCurveNode: 710, \"AnimCurveNode::R\", \"\" {\n"
       << "    Properties70:  {\n"
       << "      P: \"d|X\", \"Number\", \"\", \"A\",0\n"
       << "      P: \"d|Y\", \"Number\", \"\", \"A\",0\n"
       << "      P: \"d|Z\", \"Number\", \"\", \"A\",0\n"
       << "    }\n"
       << "  }\n"
       << "  AnimationCurve: 711, \"AnimCurve::\", \"\" {\n"
       << "    Default: 0\n"
       << "    KeyVer: 4008\n"
       << "    KeyTime: *2 {\n"
       << "      a: 0,46186158000\n"
       << "    }\n"
       << "    KeyValueFloat: *2 {\n"
       << "      a: 0,90\n"
       << "    }\n"
       << "    KeyAttrFlags: *1 {\n"
       << "      a: 4\n"
       << "    }\n"
       << "    KeyAttrDataFloat: *4 {\n"
       << "      a: 0,0,0,0\n"
       << "    }\n"
       << "    KeyAttrRefCount: *1 {\n"
       << "      a: 2\n"
       << "    }\n"
       << "  }\n"
       << "  AnimationCurveNode: 720, \"AnimCurveNode::S\", \"\" {\n"
       << "    Properties70:  {\n"
       << "      P: \"d|X\", \"Number\", \"\", \"A\",1\n"
       << "      P: \"d|Y\", \"Number\", \"\", \"A\",1\n"
       << "      P: \"d|Z\", \"Number\", \"\", \"A\",1\n"
       << "    }\n"
       << "  }\n"
       << "  AnimationCurve: 721, \"AnimCurve::\", \"\" {\n"
       << "    Default: 1\n"
       << "    KeyVer: 4008\n"
       << "    KeyTime: *2 {\n"
       << "      a: 0,46186158000\n"
       << "    }\n"
       << "    KeyValueFloat: *2 {\n"
       << "      a: 1,2\n"
       << "    }\n"
       << "    KeyAttrFlags: *1 {\n"
       << "      a: 4\n"
       << "    }\n"
       << "    KeyAttrDataFloat: *4 {\n"
       << "      a: 0,0,0,0\n"
       << "    }\n"
       << "    KeyAttrRefCount: *1 {\n"
       << "      a: 2\n"
       << "    }\n"
       << "  }\n"
       << "}\n"
       << "Connections:  {\n"
       << "  C: \"OO\",100,0\n"
       << "  C: \"OO\",101,100\n"
       << "  C: \"OO\",200,100\n"
       << "  C: \"OO\",201,200\n"
       << "  C: \"OO\",300,200\n"
       << "  C: \"OO\",301,300\n";

  if (_bIncludeSkinDeformer)
  {
    oFbx << "  C: \"OO\",401,0\n"
         << "  C: \"OO\",400,401\n"
         << "  C: \"OO\",500,400\n"
         << "  C: \"OO\",501,500\n"
         << "  C: \"OO\",100,501\n"
         << "  C: \"OO\",502,500\n"
         << "  C: \"OO\",200,502\n"
         << "  C: \"OO\",503,500\n"
         << "  C: \"OO\",300,503\n";
  }

  oFbx << "  C: \"OO\",601,600\n"
       << "  C: \"OO\",700,601\n"
       << "  C: \"OP\",700,100, \"Lcl Translation\"\n"
       << "  C: \"OP\",701,700, \"d|X\"\n"
       << "  C: \"OO\",710,601\n"
       << "  C: \"OP\",710,200, \"Lcl Rotation\"\n"
       << "  C: \"OP\",711,710, \"d|Z\"\n"
       << "  C: \"OO\",720,601\n"
       << "  C: \"OP\",720,300, \"Lcl Scaling\"\n"
       << "  C: \"OP\",721,720, \"d|X\"\n"
       << "  C: \"OP\",721,720, \"d|Y\"\n"
       << "  C: \"OP\",721,720, \"d|Z\"\n"
       << "}\n";

  return oFbx.str();
}

} // namespace

TEST_CASE("F5-01a: glTF in-memory skeletal import and pose evaluation at t=0.5s", "[assets][skeletal][gltf]")
{
  const std::string sGltfJson = BuildSkinnedRigGltfJson();
  assets::CGltfAnimationImporter oImporter;
  assets::SkeletalImportResult oResult;

  REQUIRE(oImporter.ImportFromMemory(
      reinterpret_cast<const uint8_t*>(sGltfJson.data()),
      sGltfJson.size(),
      oResult));

  REQUIRE(oResult.HasSkeleton());
  REQUIRE(oResult.HasClips());

  const assets::SkeletonAsset& rSkeleton = oResult.m_oSkeleton;
  REQUIRE(rSkeleton.IsValid());
  REQUIRE(rSkeleton.JointCount() == 3u);
  REQUIRE(rSkeleton.m_sName == "Rig");
  REQUIRE(rSkeleton.FindJointIndex("Root") == 0);
  REQUIRE(rSkeleton.FindJointIndex("Spine") == 1);
  REQUIRE(rSkeleton.FindJointIndex("Hand") == 2);
  REQUIRE(rSkeleton.m_vctParentIndices[0] == assets::kInvalidJointIndex);
  REQUIRE(rSkeleton.m_vctParentIndices[1] == 0);
  REQUIRE(rSkeleton.m_vctParentIndices[2] == 1);
  REQUIRE(rSkeleton.HasValidTopologicalOrder());

  REQUIRE(oResult.m_vctClips.size() == 1u);
  const assets::AnimationClip& rClip = oResult.m_vctClips[0];
  REQUIRE(rClip.IsValid());
  REQUIRE(rClip.m_sName == "Walk");
  REQUIRE(core::math::NearlyEqual(rClip.m_fDurationSeconds, 1.0f, 1.0e-5f));
  REQUIRE(rClip.ChannelCount() == 3u);

  // Bind pose skinning palette must yield identity matrices (model * invBind == I).
  core::math::Mat4 am4BindSkinning[3];
  rSkeleton.ComputeSkinningPalette(rSkeleton.m_vctBindLocalPoses.data(), am4BindSkinning, 3u);
  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    REQUIRE(IsFiniteMat4(am4BindSkinning[uIdx]));
    REQUIRE(core::math::NearlyEqual(am4BindSkinning[uIdx], core::math::Mat4::Identity(), 1.0e-4f));
  }

  // Evaluate animation at t = 0.5s.
  assets::JointTransform aoLocalPoses[3];
  core::math::Mat4 am4ModelMatrices[3];
  core::math::Mat4 am4SkinningMatrices[3];

  rClip.EvaluateModelMatrices(rSkeleton, 0.5f, aoLocalPoses, am4ModelMatrices, 3u, true);
  rClip.EvaluateSkinningMatrices(rSkeleton, 0.5f, aoLocalPoses, am4SkinningMatrices, 3u, true);

  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    REQUIRE(aoLocalPoses[uIdx].IsValid());
    REQUIRE(core::math::NearlyEqual(aoLocalPoses[uIdx].m_qRotation.Length(), 1.0f, 1.0e-4f));
    REQUIRE(IsFiniteMat4(am4ModelMatrices[uIdx]));
    REQUIRE(IsFiniteMat4(am4SkinningMatrices[uIdx]));
  }

  // Root at t=0.5s: translated to (1, 0, 0).
  REQUIRE(core::math::NearlyEqual(
      aoLocalPoses[0].m_v3Translation,
      core::math::Vec3(1.0f, 0.0f, 0.0f),
      1.0e-4f));
  REQUIRE(core::math::NearlyEqual(
      am4ModelMatrices[0].Column(3u).XYZ(),
      core::math::Vec3(1.0f, 0.0f, 0.0f),
      1.0e-4f));

  // Spine at t=0.5s: bind translation (0,1,0) + Root (1,0,0) => model pos (1,1,0), rotated +45 deg Z.
  const core::math::Quat qExpectedSpine =
      core::math::Quat::FromAxisAngle(core::math::Vec3::UnitZ(), core::math::kHalfPi * 0.5f);
  REQUIRE(core::math::NearlyEqual(
      std::fabs(core::math::Dot(aoLocalPoses[1].m_qRotation, qExpectedSpine)),
      1.0f,
      1.0e-4f));
  REQUIRE(core::math::NearlyEqual(
      am4ModelMatrices[1].Column(3u).XYZ(),
      core::math::Vec3(1.0f, 1.0f, 0.0f),
      1.0e-4f));

  // Hand at t=0.5s: Step scale holds (1,1,1); model pos = (1,1,0) + RotZ(45 deg) * (0,1,0).
  REQUIRE(core::math::NearlyEqual(
      aoLocalPoses[2].m_v3Scale,
      core::math::Vec3::One(),
      1.0e-4f));
  const float fSin45 = std::sin(core::math::kHalfPi * 0.5f);
  const float fCos45 = std::cos(core::math::kHalfPi * 0.5f);
  const core::math::Vec3 v3ExpectedHandPos(1.0f - fSin45, 1.0f + fCos45, 0.0f);
  REQUIRE(core::math::NearlyEqual(
      am4ModelMatrices[2].Column(3u).XYZ(),
      v3ExpectedHandPos,
      1.0e-4f));

  // Verify skinning matrices match modelMatrix * inverseBindMatrix.
  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    const core::math::Mat4 m4ExpectedSkin =
        am4ModelMatrices[uIdx] * rSkeleton.m_vctInverseBindMatrices[uIdx];
    REQUIRE(core::math::NearlyEqual(am4SkinningMatrices[uIdx], m4ExpectedSkin, 1.0e-4f));
  }
}

TEST_CASE("F5-01a: Track interpolation modes and edge cases", "[assets][skeletal][tracks]")
{
  SECTION("VectorTrack Step, Linear, and CubicSpline")
  {
    assets::VectorTrack oStepTrack;
    oStepTrack.m_eInterpolation = assets::EAnimationInterpolation::Step;
    oStepTrack.m_vctTimes = {0.0f, 1.0f};
    oStepTrack.m_vctValues = {core::math::Vec3(1.0f, 2.0f, 3.0f), core::math::Vec3(4.0f, 5.0f, 6.0f)};
    REQUIRE(oStepTrack.IsValid());
    REQUIRE(core::math::NearlyEqual(
        oStepTrack.Sample(0.5f, core::math::Vec3::Zero()),
        core::math::Vec3(1.0f, 2.0f, 3.0f),
        1.0e-5f));
    REQUIRE(core::math::NearlyEqual(
        oStepTrack.Sample(1.0f, core::math::Vec3::Zero()),
        core::math::Vec3(4.0f, 5.0f, 6.0f),
        1.0e-5f));

    // CubicSpline with zero tangents: p(0.5) = 0.5 * v0 + 0.5 * v1
    // With outTangent0 = (4, 0, 0) and dt = 1.0:
    // h10(0.5) = 0.125 - 0.5 + 0.5 = 0.125 -> adds (0.5, 0, 0)
    assets::VectorTrack oSplineTrack;
    oSplineTrack.m_eInterpolation = assets::EAnimationInterpolation::CubicSpline;
    oSplineTrack.m_vctTimes = {0.0f, 1.0f};
    oSplineTrack.m_vctValues = {
        core::math::Vec3::Zero(),         // k0 inTangent
        core::math::Vec3(0.0f, 0.0f, 0.0f), // k0 value
        core::math::Vec3(4.0f, 0.0f, 0.0f), // k0 outTangent
        core::math::Vec3::Zero(),         // k1 inTangent
        core::math::Vec3(2.0f, 0.0f, 0.0f), // k1 value
        core::math::Vec3::Zero()          // k1 outTangent
    };
    REQUIRE(oSplineTrack.IsValid());
    const core::math::Vec3 v3Mid = oSplineTrack.Sample(0.5f, core::math::Vec3::Zero());
    REQUIRE(core::math::NearlyEqual(v3Mid, core::math::Vec3(1.5f, 0.0f, 0.0f), 1.0e-5f));
  }

  SECTION("QuatTrack CubicSpline and duplicate timestamp dt==0 safety")
  {
    const core::math::Quat q0 = core::math::Quat::Identity();
    const core::math::Quat q1 =
        core::math::Quat::FromAxisAngle(core::math::Vec3::UnitY(), core::math::kHalfPi);

    assets::QuatTrack oSplineQuat;
    oSplineQuat.m_eInterpolation = assets::EAnimationInterpolation::CubicSpline;
    oSplineQuat.m_vctTimes = {0.0f, 1.0f};
    oSplineQuat.m_vctValues = {
        core::math::Quat(0.0f, 0.0f, 0.0f, 0.0f), q0, core::math::Quat(0.0f, 0.0f, 0.0f, 0.0f),
        core::math::Quat(0.0f, 0.0f, 0.0f, 0.0f), q1, core::math::Quat(0.0f, 0.0f, 0.0f, 0.0f)};
    REQUIRE(oSplineQuat.IsValid());
    const core::math::Quat qMid = oSplineQuat.Sample(0.5f, core::math::Quat::Identity());
    REQUIRE(std::isfinite(qMid.m_fX));
    REQUIRE(std::isfinite(qMid.m_fY));
    REQUIRE(std::isfinite(qMid.m_fZ));
    REQUIRE(std::isfinite(qMid.m_fW));
    REQUIRE(core::math::NearlyEqual(qMid.Length(), 1.0f, 1.0e-4f));

    // Duplicate timestamps (dt == 0) must not produce NaN.
    assets::VectorTrack oDupTrack;
    oDupTrack.m_eInterpolation = assets::EAnimationInterpolation::Linear;
    oDupTrack.m_vctTimes = {0.0f, 0.5f, 0.5f, 1.0f};
    oDupTrack.m_vctValues = {
        core::math::Vec3(0.0f),
        core::math::Vec3(1.0f),
        core::math::Vec3(2.0f),
        core::math::Vec3(3.0f)};
    REQUIRE(oDupTrack.IsValid());
    const core::math::Vec3 v3AtDup = oDupTrack.Sample(0.5f, core::math::Vec3::Zero());
    REQUIRE(std::isfinite(v3AtDup.m_fX));
    REQUIRE(std::isfinite(v3AtDup.m_fY));
    REQUIRE(std::isfinite(v3AtDup.m_fZ));
  }

  SECTION("Empty track, single keyframe, NaN time, and loop vs clamp")
  {
    assets::VectorTrack oEmpty;
    REQUIRE(oEmpty.IsEmpty());
    REQUIRE(oEmpty.IsValid());
    REQUIRE(core::math::NearlyEqual(
        oEmpty.Sample(0.5f, core::math::Vec3(7.0f, 8.0f, 9.0f)),
        core::math::Vec3(7.0f, 8.0f, 9.0f),
        1.0e-5f));

    assets::VectorTrack oSingle;
    oSingle.m_vctTimes = {0.25f};
    oSingle.m_vctValues = {core::math::Vec3(3.0f, 4.0f, 5.0f)};
    REQUIRE(oSingle.IsValid());
    REQUIRE(core::math::NearlyEqual(
        oSingle.Sample(0.0f, core::math::Vec3::Zero()),
        core::math::Vec3(3.0f, 4.0f, 5.0f),
        1.0e-5f));
    REQUIRE(core::math::NearlyEqual(
        oSingle.Sample(10.0f, core::math::Vec3::Zero()),
        core::math::Vec3(3.0f, 4.0f, 5.0f),
        1.0e-5f));

    assets::AnimationClip oClip;
    oClip.m_fDurationSeconds = 2.0f;
    REQUIRE(core::math::NearlyEqual(oClip.NormalizeTime(0.0f, true), 0.0f, 1.0e-5f));
    REQUIRE(core::math::NearlyEqual(oClip.NormalizeTime(2.5f, true), 0.5f, 1.0e-5f));
    REQUIRE(core::math::NearlyEqual(oClip.NormalizeTime(-0.5f, true), 1.5f, 1.0e-5f));
    REQUIRE(core::math::NearlyEqual(oClip.NormalizeTime(2.5f, false), 2.0f, 1.0e-5f));
    REQUIRE(core::math::NearlyEqual(oClip.NormalizeTime(-0.5f, false), 0.0f, 1.0e-5f));
    REQUIRE(core::math::NearlyEqual(
        oClip.NormalizeTime(std::numeric_limits<float>::quiet_NaN(), true),
        0.0f,
        1.0e-5f));
    REQUIRE(core::math::NearlyEqual(
        oClip.NormalizeTime(std::numeric_limits<float>::infinity(), false),
        0.0f,
        1.0e-5f));
  }
}

TEST_CASE("F5-01a: SkeletonAsset topological order, cycle rejection, and clip rebinding", "[assets][skeletal][skeleton]")
{
  SECTION("Unsorted joint hierarchy evaluates parent before child")
  {
    // Joint 0: Leaf (parent 2), Joint 1: Root (parent -1), Joint 2: Mid (parent 1)
    assets::SkeletonAsset oSkeleton;
    oSkeleton.m_vctJointNames = {"Leaf", "Root", "Mid"};
    oSkeleton.m_vctParentIndices = {2, assets::kInvalidJointIndex, 1};

    assets::JointTransform oLeafBind = assets::JointTransform::Identity();
    oLeafBind.m_v3Translation = core::math::Vec3(0.0f, 3.0f, 0.0f);

    assets::JointTransform oRootBind = assets::JointTransform::Identity();
    oRootBind.m_v3Translation = core::math::Vec3(1.0f, 0.0f, 0.0f);

    assets::JointTransform oMidBind = assets::JointTransform::Identity();
    oMidBind.m_v3Translation = core::math::Vec3(0.0f, 2.0f, 0.0f);

    oSkeleton.m_vctBindLocalPoses = {oLeafBind, oRootBind, oMidBind};
    oSkeleton.m_vctInverseBindMatrices.assign(3u, core::math::Mat4::Identity());

    REQUIRE(oSkeleton.Finalize());
    REQUIRE(oSkeleton.HasValidTopologicalOrder());
    REQUIRE(oSkeleton.m_vctTopologicalOrder[0] == 1u); // Root
    REQUIRE(oSkeleton.m_vctTopologicalOrder[1] == 2u); // Mid
    REQUIRE(oSkeleton.m_vctTopologicalOrder[2] == 0u); // Leaf

    core::math::Mat4 am4Model[3];
    oSkeleton.ComputeBindPoseModelMatrices(am4Model, 3u);
    REQUIRE(core::math::NearlyEqual(
        am4Model[0].Column(3u).XYZ(),
        core::math::Vec3(1.0f, 5.0f, 0.0f),
        1.0e-4f));

    assets::AnimationClip oClip;
    assets::AnimationChannel oChan;
    oChan.m_sJointName = "Leaf";
    oChan.m_oTranslation.m_vctTimes = {0.0f};
    oChan.m_oTranslation.m_vctValues = {core::math::Vec3(0.0f, 10.0f, 0.0f)};
    oClip.m_vctChannels.push_back(oChan);
    REQUIRE(oClip.BindToSkeleton(oSkeleton) == 1u);
    REQUIRE(oClip.m_vctChannels[0].m_iJointIndex == 0);
  }

  SECTION("Cycle in parent hierarchy fails Finalize")
  {
    assets::SkeletonAsset oCyclic;
    oCyclic.m_vctJointNames = {"A", "B"};
    oCyclic.m_vctParentIndices = {1, 0};
    oCyclic.m_vctBindLocalPoses.assign(2u, assets::JointTransform::Identity());
    oCyclic.m_vctInverseBindMatrices.assign(2u, core::math::Mat4::Identity());

    REQUIRE_FALSE(oCyclic.BuildTopologicalOrder());
    REQUIRE_FALSE(oCyclic.Finalize());
  }
}

TEST_CASE("F5-01b: FBX in-memory skeletal import and pose evaluation at t=0.5s", "[assets][skeletal][fbx]")
{
  SECTION("Skinned FBX rig converts cm to meters and evaluates cleanly at t=0.5s without NaNs")
  {
    const std::string sFbxAscii = BuildSkinnedRigFbxAscii(true);
    assets::CFbxAnimationImporter oImporter;
    assets::SkeletalImportResult oResult;

    REQUIRE(oImporter.ImportFromMemory(
        reinterpret_cast<const uint8_t*>(sFbxAscii.data()),
        sFbxAscii.size(),
        oResult));

    REQUIRE(oResult.HasSkeleton());
    REQUIRE(oResult.HasClips());

    const assets::SkeletonAsset& rSkeleton = oResult.m_oSkeleton;
    REQUIRE(rSkeleton.IsValid());
    REQUIRE(rSkeleton.JointCount() == 3u);
    REQUIRE(rSkeleton.m_sName == "Rig");
    REQUIRE(rSkeleton.FindJointIndex("Root") == 0);
    REQUIRE(rSkeleton.FindJointIndex("Spine") == 1);
    REQUIRE(rSkeleton.FindJointIndex("Hand") == 2);
    REQUIRE(rSkeleton.m_vctParentIndices[0] == assets::kInvalidJointIndex);
    REQUIRE(rSkeleton.m_vctParentIndices[1] == 0);
    REQUIRE(rSkeleton.m_vctParentIndices[2] == 1);
    REQUIRE(rSkeleton.HasValidTopologicalOrder());

    // Bind local translations converted from 100 cm to 1.0 m.
    REQUIRE(core::math::NearlyEqual(
        rSkeleton.m_vctBindLocalPoses[0].m_v3Translation,
        core::math::Vec3(0.0f, 0.0f, 0.0f),
        1.0e-4f));
    REQUIRE(core::math::NearlyEqual(
        rSkeleton.m_vctBindLocalPoses[1].m_v3Translation,
        core::math::Vec3(0.0f, 1.0f, 0.0f),
        1.0e-4f));
    REQUIRE(core::math::NearlyEqual(
        rSkeleton.m_vctBindLocalPoses[2].m_v3Translation,
        core::math::Vec3(0.0f, 1.0f, 0.0f),
        1.0e-4f));

    // Bind pose skinning palette must yield identity matrices (model * invBind == I).
    core::math::Mat4 am4BindSkinning[3];
    rSkeleton.ComputeSkinningPalette(rSkeleton.m_vctBindLocalPoses.data(), am4BindSkinning, 3u);
    for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
    {
      REQUIRE(IsFiniteMat4(am4BindSkinning[uIdx]));
      REQUIRE(core::math::NearlyEqual(am4BindSkinning[uIdx], core::math::Mat4::Identity(), 1.0e-4f));
    }

    REQUIRE(oResult.m_vctClips.size() == 1u);
    const assets::AnimationClip& rClip = oResult.m_vctClips[0];
    REQUIRE(rClip.IsValid());
    REQUIRE(rClip.m_sName == "Walk");
    REQUIRE(core::math::NearlyEqual(rClip.m_fDurationSeconds, 1.0f, 1.0e-4f));
    REQUIRE(rClip.ChannelCount() >= 3u);

    // Evaluate animation at t = 0.5s.
    assets::JointTransform aoLocalPoses[3];
    core::math::Mat4 am4ModelMatrices[3];
    core::math::Mat4 am4SkinningMatrices[3];

    rClip.EvaluateModelMatrices(rSkeleton, 0.5f, aoLocalPoses, am4ModelMatrices, 3u, true);
    rClip.EvaluateSkinningMatrices(rSkeleton, 0.5f, aoLocalPoses, am4SkinningMatrices, 3u, true);

    for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
    {
      REQUIRE(aoLocalPoses[uIdx].IsValid());
      REQUIRE(core::math::NearlyEqual(aoLocalPoses[uIdx].m_qRotation.Length(), 1.0f, 1.0e-4f));
      REQUIRE(IsFiniteMat4(am4ModelMatrices[uIdx]));
      REQUIRE(IsFiniteMat4(am4SkinningMatrices[uIdx]));
    }

    // Root at t=0.5s: translated to (1, 0, 0) m.
    REQUIRE(core::math::NearlyEqual(
        aoLocalPoses[0].m_v3Translation,
        core::math::Vec3(1.0f, 0.0f, 0.0f),
        1.0e-3f));
    REQUIRE(core::math::NearlyEqual(
        am4ModelMatrices[0].Column(3u).XYZ(),
        core::math::Vec3(1.0f, 0.0f, 0.0f),
        1.0e-3f));

    // Spine at t=0.5s: model pos (1, 1, 0), rotated +45 deg around Z.
    const core::math::Quat qExpectedSpine =
        core::math::Quat::FromAxisAngle(core::math::Vec3::UnitZ(), core::math::kHalfPi * 0.5f);
    REQUIRE(core::math::NearlyEqual(
        std::fabs(core::math::Dot(aoLocalPoses[1].m_qRotation, qExpectedSpine)),
        1.0f,
        1.0e-3f));
    REQUIRE(core::math::NearlyEqual(
        am4ModelMatrices[1].Column(3u).XYZ(),
        core::math::Vec3(1.0f, 1.0f, 0.0f),
        1.0e-3f));

    // Hand at t=0.5s: linear scale (1.5, 1.5, 1.5); model pos = (1,1,0) + RotZ(45 deg) * (0,1,0).
    REQUIRE(core::math::NearlyEqual(
        aoLocalPoses[2].m_v3Scale,
        core::math::Vec3(1.5f, 1.5f, 1.5f),
        1.0e-3f));
    const float fSin45 = std::sin(core::math::kHalfPi * 0.5f);
    const float fCos45 = std::cos(core::math::kHalfPi * 0.5f);
    const core::math::Vec3 v3ExpectedHandPos(1.0f - fSin45, 1.0f + fCos45, 0.0f);
    REQUIRE(core::math::NearlyEqual(
        am4ModelMatrices[2].Column(3u).XYZ(),
        v3ExpectedHandPos,
        1.0e-3f));

    // Verify skinning matrices match modelMatrix * inverseBindMatrix.
    for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
    {
      const core::math::Mat4 m4ExpectedSkin =
          am4ModelMatrices[uIdx] * rSkeleton.m_vctInverseBindMatrices[uIdx];
      REQUIRE(core::math::NearlyEqual(am4SkinningMatrices[uIdx], m4ExpectedSkin, 1.0e-4f));
    }
  }

  SECTION("Bone-only FBX (no skin deformer) computes valid inverse bind matrices and evaluates at t=0.5s")
  {
    const std::string sFbxAscii = BuildSkinnedRigFbxAscii(false);
    assets::CFbxAnimationImporter oImporter;
    assets::SkeletalImportResult oResult;

    REQUIRE(oImporter.ImportFromMemory(
        reinterpret_cast<const uint8_t*>(sFbxAscii.data()),
        sFbxAscii.size(),
        oResult));

    REQUIRE(oResult.HasSkeleton());
    REQUIRE(oResult.HasClips());

    const assets::SkeletonAsset& rSkeleton = oResult.m_oSkeleton;
    REQUIRE(rSkeleton.IsValid());
    REQUIRE(rSkeleton.JointCount() == 3u);

    core::math::Mat4 am4BindSkinning[3];
    rSkeleton.ComputeSkinningPalette(rSkeleton.m_vctBindLocalPoses.data(), am4BindSkinning, 3u);
    for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
    {
      REQUIRE(IsFiniteMat4(am4BindSkinning[uIdx]));
      REQUIRE(core::math::NearlyEqual(am4BindSkinning[uIdx], core::math::Mat4::Identity(), 1.0e-4f));
    }

    assets::JointTransform aoLocalPoses[3];
    core::math::Mat4 am4SkinningMatrices[3];
    oResult.m_vctClips[0].EvaluateSkinningMatrices(
        rSkeleton,
        0.5f,
        aoLocalPoses,
        am4SkinningMatrices,
        3u,
        true);

    for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
    {
      REQUIRE(aoLocalPoses[uIdx].IsValid());
      REQUIRE(IsFiniteMat4(am4SkinningMatrices[uIdx]));
    }
  }

  SECTION("Invalid FBX inputs fail cleanly")
  {
    assets::CFbxAnimationImporter oImporter;
    assets::SkeletalImportResult oResult;

    REQUIRE_FALSE(oImporter.ImportFromMemory(nullptr, 0u, oResult));
    REQUIRE_FALSE(oResult.HasSkeleton());
    REQUIRE_FALSE(oResult.HasClips());

    constexpr char kGarbage[] = "not a valid fbx payload";
    REQUIRE_FALSE(oImporter.ImportFromMemory(
        reinterpret_cast<const uint8_t*>(kGarbage),
        sizeof(kGarbage) - 1u,
        oResult));
    REQUIRE_FALSE(oResult.HasSkeleton());

    REQUIRE_FALSE(oImporter.ImportFile("", oResult));
  }
}
