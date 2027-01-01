#include "assets/AssetCodecRegistry.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "assets/codecs/GeometryAnimCodecs.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{

using namespace assets;
using namespace core::math;

CAlignedByteBuffer CopyToAlignedBuffer(
    const std::vector<uint8_t>& _rvctSrc,
    size_t _uAlignment = kSimdBinaryPayloadAlignment)
{
  CAlignedByteBuffer oAligned{};
  REQUIRE(oAligned.Resize(_rvctSrc.size(), _uAlignment, false));
  if (!_rvctSrc.empty())
  {
    std::memcpy(oAligned.Data(), _rvctSrc.data(), _rvctSrc.size());
  }
  return oAligned;
}

MeshAsset BuildTestMesh(bool _bWithSkinning)
{
  MeshAsset oMesh{};
  oMesh.m_vctVertices.resize(4u);

  oMesh.m_vctVertices[0].m_v3Position = Vec3(-1.0f, 0.0f, 0.5f);
  oMesh.m_vctVertices[0].m_v3Normal = Vec3(0.0f, 1.0f, 0.0f);
  oMesh.m_vctVertices[0].m_v2Uv = Vec2(0.0f, 0.0f);
  oMesh.m_vctVertices[0].m_v4Tangent = Vec4(1.0f, 0.0f, 0.0f, 1.0f);

  oMesh.m_vctVertices[1].m_v3Position = Vec3(1.0f, 0.0f, 0.5f);
  oMesh.m_vctVertices[1].m_v3Normal = Vec3(0.0f, 1.0f, 0.0f);
  oMesh.m_vctVertices[1].m_v2Uv = Vec2(1.0f, 0.0f);
  oMesh.m_vctVertices[1].m_v4Tangent = Vec4(1.0f, 0.0f, 0.0f, 1.0f);

  oMesh.m_vctVertices[2].m_v3Position = Vec3(1.0f, 2.0f, -0.5f);
  oMesh.m_vctVertices[2].m_v3Normal = Vec3(0.0f, 0.0f, 1.0f);
  oMesh.m_vctVertices[2].m_v2Uv = Vec2(1.0f, 1.0f);
  oMesh.m_vctVertices[2].m_v4Tangent = Vec4(0.0f, 1.0f, 0.0f, -1.0f);

  oMesh.m_vctVertices[3].m_v3Position = Vec3(-1.0f, 2.0f, -0.5f);
  oMesh.m_vctVertices[3].m_v3Normal = Vec3(0.0f, 0.0f, 1.0f);
  oMesh.m_vctVertices[3].m_v2Uv = Vec2(0.0f, 1.0f);
  oMesh.m_vctVertices[3].m_v4Tangent = Vec4(0.0f, 1.0f, 0.0f, -1.0f);

  if (_bWithSkinning)
  {
    oMesh.m_vctSkinData.resize(4u);
    for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
    {
      oMesh.m_vctSkinData[uIdx].m_auJoints[0] = static_cast<uint16_t>(uIdx % 3u);
      oMesh.m_vctSkinData[uIdx].m_auJoints[1] = static_cast<uint16_t>((uIdx + 1u) % 3u);
      oMesh.m_vctSkinData[uIdx].m_auJoints[2] = 0u;
      oMesh.m_vctSkinData[uIdx].m_auJoints[3] = 0u;
      oMesh.m_vctSkinData[uIdx].m_v4Weights = Vec4(0.75f, 0.25f, 0.0f, 0.0f);
    }
  }

  oMesh.m_vctIndices = {0u, 1u, 2u, 0u, 2u, 3u};

  MeshSubmesh oSub0{};
  oSub0.m_uFirstIndex = 0u;
  oSub0.m_uIndexCount = 3u;
  oSub0.m_uBaseVertex = 0u;
  oSub0.m_uMaterialSlot = 0u;

  MeshSubmesh oSub1{};
  oSub1.m_uFirstIndex = 3u;
  oSub1.m_uIndexCount = 3u;
  oSub1.m_uBaseVertex = 0u;
  oSub1.m_uMaterialSlot = 1u;

  oMesh.m_vctSubmeshes = {oSub0, oSub1};
  oMesh.RecalculateBounds();
  return oMesh;
}

SkeletonAsset BuildTestSkeleton()
{
  // Intentionally unsorted parent indices (child at index 0, root at index 2)
  // to verify topological order serialization.
  SkeletonAsset oSkel{};
  oSkel.m_sName = "HeroRig";
  oSkel.m_vctJointNames = {"Hand_R", "Spine", "Root"};
  oSkel.m_vctParentIndices = {1, 2, kInvalidJointIndex};

  JointTransform oHand{};
  oHand.m_v3Translation = Vec3(0.5f, 1.2f, 0.1f);
  oHand.m_qRotation = Quat::FromAxisAngle(Vec3::UnitZ(), 0.35f);
  oHand.m_v3Scale = Vec3(1.0f, 1.0f, 1.0f);

  JointTransform oSpine{};
  oSpine.m_v3Translation = Vec3(0.0f, 0.9f, 0.0f);
  oSpine.m_qRotation = Quat::FromAxisAngle(Vec3::UnitY(), 0.2f);
  oSpine.m_v3Scale = Vec3(1.0f, 1.05f, 1.0f);

  JointTransform oRoot{};
  oRoot.m_v3Translation = Vec3(0.0f, 0.0f, 0.0f);
  oRoot.m_qRotation = Quat::Identity();
  oRoot.m_v3Scale = Vec3::One();

  oSkel.m_vctBindLocalPoses = {oHand, oSpine, oRoot};
  oSkel.m_vctInverseBindMatrices = {
      Mat4::Translate(Vec3(-0.5f, -2.1f, -0.1f)),
      Mat4::Translate(Vec3(0.0f, -0.9f, 0.0f)),
      Mat4::Identity()};

  REQUIRE(oSkel.Finalize());
  return oSkel;
}

AnimationClip BuildTestClip(const SkeletonAsset& _roSkel)
{
  AnimationClip oClip{};
  oClip.m_sName = "HeroWalk";

  // Channel 0: Linear translation + Linear quat rotation + Step scale
  AnimationChannel oChan0{};
  oChan0.m_sJointName = "Spine";
  oChan0.m_oTranslation.m_eInterpolation = EAnimationInterpolation::Linear;
  oChan0.m_oTranslation.m_vctTimes = {0.0f, 0.5f, 1.0f};
  oChan0.m_oTranslation.m_vctValues = {
      Vec3(0.0f, 0.9f, 0.0f),
      Vec3(0.0f, 1.0f, 0.1f),
      Vec3(0.0f, 0.9f, 0.0f)};

  oChan0.m_oRotation.m_eInterpolation = EAnimationInterpolation::Linear;
  oChan0.m_oRotation.m_vctTimes = {0.0f, 1.0f};
  oChan0.m_oRotation.m_vctValues = {
      Quat::Identity(),
      Quat::FromAxisAngle(Vec3::UnitY(), 0.75f)};

  oChan0.m_oScale.m_eInterpolation = EAnimationInterpolation::Step;
  oChan0.m_oScale.m_vctTimes = {0.0f, 0.5f};
  oChan0.m_oScale.m_vctValues = {Vec3::One(), Vec3(1.1f, 1.1f, 1.1f)};

  // Channel 1: CubicSpline translation (3 values per keyframe) + CubicSpline rotation + empty scale
  AnimationChannel oChan1{};
  oChan1.m_sJointName = "Hand_R";
  oChan1.m_oTranslation.m_eInterpolation = EAnimationInterpolation::CubicSpline;
  oChan1.m_oTranslation.m_vctTimes = {0.0f, 1.0f};
  oChan1.m_oTranslation.m_vctValues = {
      Vec3::Zero(), Vec3(0.5f, 1.2f, 0.1f), Vec3(0.1f, 0.0f, 0.0f),
      Vec3(0.1f, 0.0f, 0.0f), Vec3(0.7f, 1.3f, 0.2f), Vec3::Zero()};

  oChan1.m_oRotation.m_eInterpolation = EAnimationInterpolation::CubicSpline;
  oChan1.m_oRotation.m_vctTimes = {0.0f, 1.0f};
  oChan1.m_oRotation.m_vctValues = {
      Quat(0.0f, 0.0f, 0.0f, 0.0f), Quat::Identity(), Quat(0.0f, 0.0f, 0.0f, 0.0f),
      Quat(0.0f, 0.0f, 0.0f, 0.0f), Quat::FromAxisAngle(Vec3::UnitX(), 0.5f), Quat(0.0f, 0.0f, 0.0f, 0.0f)};

  oClip.m_vctChannels = {oChan0, oChan1};
  oClip.RecalculateDuration();
  REQUIRE(oClip.BindToSkeleton(_roSkel) == 2u);
  return oClip;
}

void WriteBinaryFile(const std::filesystem::path& _roPath, const std::vector<uint8_t>& _rvctBytes)
{
  std::filesystem::create_directories(_roPath.parent_path());
  std::ofstream oOut(_roPath, std::ios::binary | std::ios::trunc);
  REQUIRE(oOut.is_open());
  if (!_rvctBytes.empty())
  {
    oOut.write(
        reinterpret_cast<const char*>(_rvctBytes.data()),
        static_cast<std::streamsize>(_rvctBytes.size()));
  }
  REQUIRE(oOut.good());
}

void PatchHeaderSchemaVersionAndRehash(
    std::vector<uint8_t>& _rvctBytes,
    uint32_t _uNewSchemaVersion)
{
  REQUIRE(_rvctBytes.size() >= sizeof(AssetBinaryHeader));
  AssetBinaryHeader oHeader{};
  std::memcpy(&oHeader, _rvctBytes.data(), sizeof(AssetBinaryHeader));
  oHeader.m_uSchemaVersion = _uNewSchemaVersion;
  oHeader.m_uXXHash64 = ComputeXXHash64(
      _rvctBytes.data() + sizeof(AssetBinaryHeader),
      _rvctBytes.size() - sizeof(AssetBinaryHeader));
  std::memcpy(_rvctBytes.data(), &oHeader, sizeof(AssetBinaryHeader));
}

} // namespace

TEST_CASE("F8_01b_Geo MeshBinaryCodec exact round-trip static and skinned", "[F8_01b_Geo][assets]")
{
  CAssetCodecRegistry oRegistry{};
  REQUIRE(RegisterGeometryAnimBinaryCodecs(oRegistry));
  // Idempotent registration
  REQUIRE(RegisterGeometryAnimBinaryCodecs(oRegistry));
  REQUIRE(oRegistry.FindCodecByExtension(".meshb", EPlatformTag::Generic) != nullptr);

  SECTION("Static mesh without SKIN chunk")
  {
    const MeshAsset oSrc = BuildTestMesh(false);

    CBinaryWriter oWriterA{};
    EBinaryError eErr = EBinaryError::None;
    std::string sErr{};
    REQUIRE(oRegistry.Encode<MeshAsset>(
        kBinaryTypeMesh,
        oSrc,
        oWriterA,
        EPlatformTag::Generic,
        HashAssetPath("meshes/static_quad.meshb"),
        &eErr,
        &sErr));
    REQUIRE(eErr == EBinaryError::None);

    // Determinism check: second encode produces identical bytes
    CBinaryWriter oWriterB{};
    REQUIRE(oRegistry.Encode<MeshAsset>(
        kBinaryTypeMesh,
        oSrc,
        oWriterB,
        EPlatformTag::Generic,
        HashAssetPath("meshes/static_quad.meshb")));
    REQUIRE(oWriterA.Buffer() == oWriterB.Buffer());

    // Inspect chunks: SKIN must be absent for static mesh
    CAlignedByteBuffer oAligned = CopyToAlignedBuffer(oWriterA.Buffer());
    CBinaryReader oInspectReader(oAligned);
    AssetBinaryHeader oInspectHeader{};
    REQUIRE(oInspectReader.OpenContainer(oInspectHeader, true, true));
    REQUIRE(oInspectHeader.m_ePlatformTag == EPlatformTag::Generic);
    REQUIRE(oInspectHeader.m_uSchemaVersion == kMeshBinarySchemaVersion);
    REQUIRE(oInspectReader.HasChunk(kChunkMeshMeta));
    REQUIRE(oInspectReader.HasChunk(kChunkMeshVertices));
    REQUIRE_FALSE(oInspectReader.HasChunk(kChunkMeshSkinData));
    REQUIRE(oInspectReader.HasChunk(kChunkMeshIndices));
    REQUIRE(oInspectReader.HasChunk(kChunkMeshSubmeshes));

    // Aligned zero-copy decode
    MeshAsset oDst{};
    AssetBinaryHeader oDecodedHeader{};
    REQUIRE(oRegistry.Decode<MeshAsset>(
        oAligned,
        kBinaryTypeMesh,
        oDst,
        EPlatformTag::PC_Vulkan,
        true,
        true,
        &oDecodedHeader,
        &eErr,
        &sErr));
    REQUIRE(eErr == EBinaryError::None);
    REQUIRE(oDst.m_vctVertices.size() == oSrc.m_vctVertices.size());
    REQUIRE(oDst.m_vctSkinData.empty());
    REQUIRE(oDst.m_vctIndices == oSrc.m_vctIndices);
    REQUIRE(oDst.m_vctSubmeshes.size() == oSrc.m_vctSubmeshes.size());
    REQUIRE(oDst.m_oLocalBounds == oSrc.m_oLocalBounds);
    REQUIRE(std::memcmp(
                oDst.m_vctVertices.data(),
                oSrc.m_vctVertices.data(),
                oSrc.m_vctVertices.size() * sizeof(MeshVertex)) == 0);
    REQUIRE(std::memcmp(
                oDst.m_vctSubmeshes.data(),
                oSrc.m_vctSubmeshes.data(),
                oSrc.m_vctSubmeshes.size() * sizeof(MeshSubmesh)) == 0);
  }

  SECTION("Skinned mesh with SKIN chunk")
  {
    const MeshAsset oSrc = BuildTestMesh(true);
    REQUIRE(oSrc.HasSkinning());

    CBinaryWriter oWriter{};
    REQUIRE(oRegistry.Encode<MeshAsset>(kBinaryTypeMesh, oSrc, oWriter));

    CAlignedByteBuffer oAligned = CopyToAlignedBuffer(oWriter.Buffer());
    CBinaryReader oInspectReader(oAligned);
    AssetBinaryHeader oInspectHeader{};
    REQUIRE(oInspectReader.OpenContainer(oInspectHeader, true, true));
    REQUIRE(oInspectReader.HasChunk(kChunkMeshSkinData));

    MeshAsset oDst{};
    REQUIRE(oRegistry.Decode<MeshAsset>(oAligned, kBinaryTypeMesh, oDst));
    REQUIRE(oDst.HasSkinning());
    REQUIRE(oDst.m_vctSkinData.size() == oSrc.m_vctSkinData.size());
    REQUIRE(std::memcmp(
                oDst.m_vctSkinData.data(),
                oSrc.m_vctSkinData.data(),
                oSrc.m_vctSkinData.size() * sizeof(MeshSkinData)) == 0);
  }

  SECTION("Empty mesh round-trip and malformed skin rejection")
  {
    MeshAsset oEmpty{};
    CBinaryWriter oWriter{};
    REQUIRE(oRegistry.Encode<MeshAsset>(kBinaryTypeMesh, oEmpty, oWriter));

    CAlignedByteBuffer oAligned = CopyToAlignedBuffer(oWriter.Buffer());
    MeshAsset oDecoded = BuildTestMesh(false);
    REQUIRE(oRegistry.Decode<MeshAsset>(oAligned, kBinaryTypeMesh, oDecoded));
    REQUIRE(oDecoded.IsEmpty());

    // Malformed skin count must fail encode cleanly
    MeshAsset oBad = BuildTestMesh(false);
    oBad.m_vctSkinData.resize(1u);
    CBinaryWriter oBadWriter{};
    std::string sErr{};
    REQUIRE_FALSE(oRegistry.Encode<MeshAsset>(
        kBinaryTypeMesh,
        oBad,
        oBadWriter,
        EPlatformTag::Generic,
        kInvalidAssetID,
        nullptr,
        &sErr));
    REQUIRE_FALSE(sErr.empty());
  }
}

TEST_CASE("F8_01b_Geo SkeletonBinaryCodec exact round-trip", "[F8_01b_Geo][assets]")
{
  CAssetCodecRegistry oRegistry{};
  REQUIRE(RegisterGeometryAnimBinaryCodecs(oRegistry));
  REQUIRE(oRegistry.FindCodecByExtension(".skelb", EPlatformTag::Generic) != nullptr);

  const SkeletonAsset oSrc = BuildTestSkeleton();
  CBinaryWriter oWriter{};
  REQUIRE(oRegistry.Encode<SkeletonAsset>(kBinaryTypeSkeleton, oSrc, oWriter));

  CAlignedByteBuffer oAligned = CopyToAlignedBuffer(oWriter.Buffer());
  SkeletonAsset oDst{};
  REQUIRE(oRegistry.Decode<SkeletonAsset>(oAligned, kBinaryTypeSkeleton, oDst));

  REQUIRE(oDst.IsValid());
  REQUIRE(oDst.m_sName == oSrc.m_sName);
  REQUIRE(oDst.m_vctJointNames == oSrc.m_vctJointNames);
  REQUIRE(oDst.m_vctParentIndices == oSrc.m_vctParentIndices);
  REQUIRE(oDst.m_vctTopologicalOrder == oSrc.m_vctTopologicalOrder);
  REQUIRE(std::memcmp(
              oDst.m_vctBindLocalPoses.data(),
              oSrc.m_vctBindLocalPoses.data(),
              oSrc.m_vctBindLocalPoses.size() * sizeof(JointTransform)) == 0);
  REQUIRE(std::memcmp(
              oDst.m_vctInverseBindMatrices.data(),
              oSrc.m_vctInverseBindMatrices.data(),
              oSrc.m_vctInverseBindMatrices.size() * sizeof(Mat4)) == 0);

  // Verify functional skinning palette equivalence
  std::vector<Mat4> vctSrcPalette(oSrc.JointCount());
  std::vector<Mat4> vctDstPalette(oDst.JointCount());
  oSrc.ComputeSkinningPalette(oSrc.m_vctBindLocalPoses.data(), vctSrcPalette.data(), oSrc.JointCount());
  oDst.ComputeSkinningPalette(oDst.m_vctBindLocalPoses.data(), vctDstPalette.data(), oDst.JointCount());
  for (uint32_t uIdx = 0u; uIdx < oSrc.JointCount(); ++uIdx)
  {
    REQUIRE(NearlyEqual(vctSrcPalette[uIdx], vctDstPalette[uIdx]));
  }
}

TEST_CASE("F8_01b_Geo AnimationBinaryCodec exact round-trip", "[F8_01b_Geo][assets]")
{
  CAssetCodecRegistry oRegistry{};
  REQUIRE(RegisterGeometryAnimBinaryCodecs(oRegistry));
  REQUIRE(oRegistry.FindCodecByExtension(".animb", EPlatformTag::Generic) != nullptr);

  const SkeletonAsset oSkel = BuildTestSkeleton();
  const AnimationClip oSrc = BuildTestClip(oSkel);

  CBinaryWriter oWriter{};
  REQUIRE(oRegistry.Encode<AnimationClip>(kBinaryTypeAnimation, oSrc, oWriter));

  CAlignedByteBuffer oAligned = CopyToAlignedBuffer(oWriter.Buffer());
  AnimationClip oDst{};
  REQUIRE(oRegistry.Decode<AnimationClip>(oAligned, kBinaryTypeAnimation, oDst));

  REQUIRE(oDst.IsValid());
  REQUIRE(oDst.m_sName == oSrc.m_sName);
  REQUIRE(oDst.m_fDurationSeconds == oSrc.m_fDurationSeconds);
  REQUIRE(oDst.m_vctChannels.size() == oSrc.m_vctChannels.size());

  for (size_t uIdx = 0u; uIdx < oSrc.m_vctChannels.size(); ++uIdx)
  {
    const AnimationChannel& roA = oSrc.m_vctChannels[uIdx];
    const AnimationChannel& roB = oDst.m_vctChannels[uIdx];
    REQUIRE(roA.m_iJointIndex == roB.m_iJointIndex);
    REQUIRE(roA.m_sJointName == roB.m_sJointName);

    REQUIRE(roA.m_oTranslation.m_eInterpolation == roB.m_oTranslation.m_eInterpolation);
    REQUIRE(roA.m_oTranslation.m_vctTimes == roB.m_oTranslation.m_vctTimes);
    REQUIRE(roA.m_oTranslation.m_vctValues == roB.m_oTranslation.m_vctValues);

    REQUIRE(roA.m_oRotation.m_eInterpolation == roB.m_oRotation.m_eInterpolation);
    REQUIRE(roA.m_oRotation.m_vctTimes == roB.m_oRotation.m_vctTimes);
    REQUIRE(roA.m_oRotation.m_vctValues == roB.m_oRotation.m_vctValues);

    REQUIRE(roA.m_oScale.m_eInterpolation == roB.m_oScale.m_eInterpolation);
    REQUIRE(roA.m_oScale.m_vctTimes == roB.m_oScale.m_vctTimes);
    REQUIRE(roA.m_oScale.m_vctValues == roB.m_oScale.m_vctValues);
  }

  // Verify functional evaluation equivalence at mid-clip
  std::vector<JointTransform> vctScratchA(oSkel.JointCount());
  std::vector<JointTransform> vctScratchB(oSkel.JointCount());
  std::vector<Mat4> vctMatA(oSkel.JointCount());
  std::vector<Mat4> vctMatB(oSkel.JointCount());
  oSrc.EvaluateSkinningMatrices(oSkel, 0.42f, vctScratchA.data(), vctMatA.data(), oSkel.JointCount(), true);
  oDst.EvaluateSkinningMatrices(oSkel, 0.42f, vctScratchB.data(), vctMatB.data(), oSkel.JointCount(), true);
  for (uint32_t uIdx = 0u; uIdx < oSkel.JointCount(); ++uIdx)
  {
    REQUIRE(NearlyEqual(vctMatA[uIdx], vctMatB[uIdx]));
  }
}

TEST_CASE("F8_01b_Geo Corruption detection and SchemaVersion rejection", "[F8_01b_Geo][assets]")
{
  CAssetCodecRegistry oRegistry{};
  REQUIRE(RegisterGeometryAnimBinaryCodecs(oRegistry));

  const MeshAsset oMeshSrc = BuildTestMesh(true);
  const SkeletonAsset oSkelSrc = BuildTestSkeleton();
  const AnimationClip oAnimSrc = BuildTestClip(oSkelSrc);

  CBinaryWriter oMeshWriter{};
  CBinaryWriter oSkelWriter{};
  CBinaryWriter oAnimWriter{};
  REQUIRE(oRegistry.Encode<MeshAsset>(kBinaryTypeMesh, oMeshSrc, oMeshWriter));
  REQUIRE(oRegistry.Encode<SkeletonAsset>(kBinaryTypeSkeleton, oSkelSrc, oSkelWriter));
  REQUIRE(oRegistry.Encode<AnimationClip>(kBinaryTypeAnimation, oAnimSrc, oAnimWriter));

  SECTION("1-bit payload corruption triggers ChecksumMismatch across all 3 codecs")
  {
    std::vector<uint8_t> vctCorruptMesh = oMeshWriter.Buffer();
    vctCorruptMesh.back() ^= 0x01u;
    MeshAsset oMeshOut{};
    EBinaryError eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<MeshAsset>(
        vctCorruptMesh.data(),
        vctCorruptMesh.size(),
        kBinaryTypeMesh,
        oMeshOut,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr == EBinaryError::ChecksumMismatch);

    std::vector<uint8_t> vctCorruptSkel = oSkelWriter.Buffer();
    vctCorruptSkel[sizeof(AssetBinaryHeader) + 4u] ^= 0x80u;
    SkeletonAsset oSkelOut{};
    eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<SkeletonAsset>(
        vctCorruptSkel.data(),
        vctCorruptSkel.size(),
        kBinaryTypeSkeleton,
        oSkelOut,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr == EBinaryError::ChecksumMismatch);

    std::vector<uint8_t> vctCorruptAnim = oAnimWriter.Buffer();
    vctCorruptAnim.back() ^= 0x40u;
    AnimationClip oAnimOut{};
    eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<AnimationClip>(
        vctCorruptAnim.data(),
        vctCorruptAnim.size(),
        kBinaryTypeAnimation,
        oAnimOut,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr == EBinaryError::ChecksumMismatch);
  }

  SECTION("Unsupported SchemaVersion (obsolete 0 and future +1) is rejected")
  {
    std::vector<uint8_t> vctFutureMesh = oMeshWriter.Buffer();
    PatchHeaderSchemaVersionAndRehash(vctFutureMesh, kMeshBinarySchemaVersion + 1u);
    MeshAsset oMeshOut{};
    EBinaryError eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<MeshAsset>(
        vctFutureMesh.data(),
        vctFutureMesh.size(),
        kBinaryTypeMesh,
        oMeshOut,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr == EBinaryError::UnsupportedSchemaVersion);

    std::vector<uint8_t> vctOldSkel = oSkelWriter.Buffer();
    PatchHeaderSchemaVersionAndRehash(vctOldSkel, 0u);
    SkeletonAsset oSkelOut{};
    eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<SkeletonAsset>(
        vctOldSkel.data(),
        vctOldSkel.size(),
        kBinaryTypeSkeleton,
        oSkelOut,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr == EBinaryError::UnsupportedSchemaVersion);

    std::vector<uint8_t> vctFutureAnim = oAnimWriter.Buffer();
    PatchHeaderSchemaVersionAndRehash(vctFutureAnim, kAnimationBinarySchemaVersion + 99u);
    AnimationClip oAnimOut{};
    eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<AnimationClip>(
        vctFutureAnim.data(),
        vctFutureAnim.size(),
        kBinaryTypeAnimation,
        oAnimOut,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr == EBinaryError::UnsupportedSchemaVersion);
  }

  SECTION("BinaryAssetTypeId mismatch and truncated buffer rejection")
  {
    SkeletonAsset oWrongType{};
    EBinaryError eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<SkeletonAsset>(
        oMeshWriter.Data(),
        oMeshWriter.Size(),
        kBinaryTypeSkeleton,
        oWrongType,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr == EBinaryError::AssetTypeMismatch);

    MeshAsset oTruncOut{};
    eErr = EBinaryError::None;
    REQUIRE_FALSE(oRegistry.Decode<MeshAsset>(
        oMeshWriter.Data(),
        sizeof(AssetBinaryHeader) + 8u,
        kBinaryTypeMesh,
        oTruncOut,
        EPlatformTag::Generic,
        true,
        false,
        nullptr,
        &eErr));
    REQUIRE(eErr != EBinaryError::None);
  }
}

TEST_CASE("F8_01b_Geo AssetManager binary loaders and PreferCookedAssets", "[F8_01b_Geo][assets]")
{
  CAssetCodecRegistry oRegistry{};
  REQUIRE(RegisterGeometryAnimBinaryCodecs(oRegistry));

  const MeshAsset oMeshSrc = BuildTestMesh(true);
  const SkeletonAsset oSkelSrc = BuildTestSkeleton();
  const AnimationClip oAnimSrc = BuildTestClip(oSkelSrc);

  CBinaryWriter oMeshWriter{};
  CBinaryWriter oSkelWriter{};
  CBinaryWriter oAnimWriter{};
  REQUIRE(oRegistry.Encode<MeshAsset>(kBinaryTypeMesh, oMeshSrc, oMeshWriter));
  REQUIRE(oRegistry.Encode<SkeletonAsset>(kBinaryTypeSkeleton, oSkelSrc, oSkelWriter));
  REQUIRE(oRegistry.Encode<AnimationClip>(kBinaryTypeAnimation, oAnimSrc, oAnimWriter));

  const std::filesystem::path oTempRoot =
      std::filesystem::temp_directory_path() / "enginev4_f8_01b_geo_tests";
  std::error_code oEc{};
  std::filesystem::remove_all(oTempRoot, oEc);
  std::filesystem::create_directories(oTempRoot / "chars", oEc);

  WriteBinaryFile(oTempRoot / "chars" / "hero.meshb", oMeshWriter.Buffer());
  WriteBinaryFile(oTempRoot / "chars" / "hero.skelb", oSkelWriter.Buffer());
  WriteBinaryFile(oTempRoot / "chars" / "hero.animb", oAnimWriter.Buffer());

  CAssetManager oManager{};
  oManager.SetAssetRoot(oTempRoot.string());
  oManager.SetPreferCookedAssets(true);
  REQUIRE(RegisterGeometryAnimBinaryLoaders(oManager, &oRegistry));

  // Direct load via cooked extensions
  EAssetLoadStatus eStatus = EAssetLoadStatus::LoadFailed;
  const auto hMeshDirect = oManager.Load<MeshAsset>("chars/hero.meshb", &eStatus);
  REQUIRE(eStatus == EAssetLoadStatus::Success);
  REQUIRE(hMeshDirect.IsValid());
  const MeshAsset* pMeshDirect = oManager.Get<MeshAsset>(hMeshDirect);
  REQUIRE(pMeshDirect != nullptr);
  REQUIRE(pMeshDirect->VertexCount() == oMeshSrc.VertexCount());
  REQUIRE(pMeshDirect->HasSkinning());

  // Transparent cooked redirection from logical source path ("chars/hero.glb")
  const auto hSkelCooked = oManager.Load<SkeletonAsset>("chars/hero.glb", &eStatus);
  REQUIRE(eStatus == EAssetLoadStatus::Success);
  const SkeletonAsset* pSkelCooked = oManager.Get<SkeletonAsset>(hSkelCooked);
  REQUIRE(pSkelCooked != nullptr);
  REQUIRE(pSkelCooked->m_sName == oSkelSrc.m_sName);
  REQUIRE(pSkelCooked->JointCount() == oSkelSrc.JointCount());

  const auto hAnimCooked = oManager.Load<AnimationClip>("chars/hero.glb", &eStatus);
  REQUIRE(eStatus == EAssetLoadStatus::Success);
  const AnimationClip* pAnimCooked = oManager.Get<AnimationClip>(hAnimCooked);
  REQUIRE(pAnimCooked != nullptr);
  REQUIRE(pAnimCooked->m_sName == oAnimSrc.m_sName);
  REQUIRE(pAnimCooked->ChannelCount() == oAnimSrc.ChannelCount());

  oManager.UnloadAll();
  std::filesystem::remove_all(oTempRoot, oEc);
}
