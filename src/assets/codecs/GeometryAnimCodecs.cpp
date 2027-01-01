#include "assets/codecs/GeometryAnimCodecs.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace assets
{
namespace
{

static_assert(
    std::is_trivially_copyable_v<MeshVertex> && std::is_standard_layout_v<MeshVertex>,
    "MeshVertex must be trivially copyable and standard-layout for binary codec serialization.");
static_assert(
    std::is_trivially_copyable_v<MeshSkinData> && std::is_standard_layout_v<MeshSkinData>,
    "MeshSkinData must be trivially copyable and standard-layout for binary codec serialization.");
static_assert(
    std::is_trivially_copyable_v<MeshSubmesh> && std::is_standard_layout_v<MeshSubmesh>,
    "MeshSubmesh must be trivially copyable and standard-layout for binary codec serialization.");
static_assert(
    std::is_trivially_copyable_v<JointTransform> && std::is_standard_layout_v<JointTransform>,
    "JointTransform must be trivially copyable and standard-layout for binary codec serialization.");
static_assert(
    std::is_trivially_copyable_v<core::math::Mat4> && std::is_standard_layout_v<core::math::Mat4>,
    "Mat4 must be trivially copyable and standard-layout for binary codec serialization.");
static_assert(
    std::is_trivially_copyable_v<core::math::Vec3> && std::is_standard_layout_v<core::math::Vec3>,
    "Vec3 must be trivially copyable and standard-layout for binary codec serialization.");
static_assert(
    std::is_trivially_copyable_v<core::math::Quat> && std::is_standard_layout_v<core::math::Quat>,
    "Quat must be trivially copyable and standard-layout for binary codec serialization.");

void SetCodecError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    *_pOutError = std::string(_svMessage);
  }
}

void SetStreamError(std::string* _pOutError, std::string_view _svContext, EBinaryError _eError)
{
  if (_pOutError != nullptr)
  {
    *_pOutError = std::string(_svContext) + ": " + std::string(BinaryErrorToString(_eError));
  }
}

template <typename TPod>
[[nodiscard]] bool ReadPodVector(
    CBinaryReader& _rReader,
    uint32_t _uCount,
    std::vector<TPod>& _rvctOut,
    size_t _uAlignment = alignof(TPod))
{
  static_assert(
      std::is_trivially_copyable_v<TPod>,
      "ReadPodVector requires a trivially copyable POD element type.");

  _rvctOut.clear();
  if (_uCount == 0u)
  {
    return !_rReader.HasError();
  }

  if (!_rReader.AlignPayloadTo(_uAlignment))
  {
    return false;
  }

  const size_t uRemaining = _rReader.RemainingBytes();
  if (static_cast<size_t>(_uCount) > uRemaining / sizeof(TPod))
  {
    return false;
  }

  const uint8_t* pCurrent = _rReader.Data() + _rReader.Tell();
  const bool bPointerAligned =
      (_uAlignment <= 1u) ||
      ((reinterpret_cast<uintptr_t>(pCurrent) & (static_cast<uintptr_t>(_uAlignment) - 1u)) == 0u);

  if (bPointerAligned)
  {
    const TPod* pSpan = nullptr;
    if (!_rReader.ReadAlignedSpan<TPod>(_uCount, pSpan, _uAlignment))
    {
      return false;
    }
    _rvctOut.assign(pSpan, pSpan + _uCount);
    return true;
  }

  _rvctOut.resize(_uCount);
  return _rReader.ReadPodArray<TPod>(_rvctOut.data(), _uCount, _uAlignment);
}

[[nodiscard]] bool IsValidInterpolationByte(uint8_t _uValue) noexcept
{
  return _uValue <= static_cast<uint8_t>(EAnimationInterpolation::CubicSpline);
}

[[nodiscard]] bool ValidateTrackCounts(
    EAnimationInterpolation _eInterpolation,
    uint32_t _uTimeCount,
    uint32_t _uValueCount) noexcept
{
  if (_uTimeCount == 0u)
  {
    return _uValueCount == 0u;
  }

  if (_eInterpolation == EAnimationInterpolation::CubicSpline)
  {
    if (_uTimeCount > std::numeric_limits<uint32_t>::max() / 3u)
    {
      return false;
    }
    return _uValueCount == (_uTimeCount * 3u);
  }

  return _uValueCount == _uTimeCount;
}

template <typename TTrack, typename TValue>
[[nodiscard]] bool WriteAnimationTrack(
    const TTrack& _roTrack,
    CBinaryWriter& _rWriter,
    std::string* _pOutError)
{
  const uint8_t uInterp = static_cast<uint8_t>(_roTrack.m_eInterpolation);
  if (!IsValidInterpolationByte(uInterp))
  {
    SetCodecError(_pOutError, "Animation track has invalid interpolation mode.");
    return false;
  }

  if (_roTrack.m_vctTimes.size() > std::numeric_limits<uint32_t>::max() ||
      _roTrack.m_vctValues.size() > std::numeric_limits<uint32_t>::max())
  {
    SetCodecError(_pOutError, "Animation track keyframe count exceeds uint32_t limit.");
    return false;
  }

  const uint32_t uTimeCount = static_cast<uint32_t>(_roTrack.m_vctTimes.size());
  const uint32_t uValueCount = static_cast<uint32_t>(_roTrack.m_vctValues.size());
  if (!ValidateTrackCounts(_roTrack.m_eInterpolation, uTimeCount, uValueCount))
  {
    SetCodecError(_pOutError, "Animation track timestamp/value count mismatch.");
    return false;
  }

  if (!_rWriter.WriteU8(uInterp) ||
      !_rWriter.WriteU32(uTimeCount) ||
      !_rWriter.WriteU32(uValueCount))
  {
    SetStreamError(_pOutError, "Failed to write animation track header", _rWriter.GetError());
    return false;
  }

  if (uTimeCount > 0u)
  {
    if (!_rWriter.WritePodArray<float>(_roTrack.m_vctTimes.data(), uTimeCount, alignof(float)))
    {
      SetStreamError(_pOutError, "Failed to write animation track timestamps", _rWriter.GetError());
      return false;
    }

    if (!_rWriter.WritePodArray<TValue>(_roTrack.m_vctValues.data(), uValueCount, alignof(TValue)))
    {
      SetStreamError(_pOutError, "Failed to write animation track values", _rWriter.GetError());
      return false;
    }
  }

  return true;
}

template <typename TTrack, typename TValue>
[[nodiscard]] bool ReadAnimationTrack(
    CBinaryReader& _rReader,
    TTrack& _rOutTrack,
    std::string* _pOutError)
{
  uint8_t uInterp = 0u;
  uint32_t uTimeCount = 0u;
  uint32_t uValueCount = 0u;
  if (!_rReader.ReadU8(uInterp) ||
      !_rReader.ReadU32(uTimeCount) ||
      !_rReader.ReadU32(uValueCount))
  {
    SetStreamError(_pOutError, "Failed to read animation track header", _rReader.GetError());
    return false;
  }

  if (!IsValidInterpolationByte(uInterp))
  {
    SetCodecError(_pOutError, "Corrupt animation track interpolation mode.");
    return false;
  }

  const EAnimationInterpolation eInterp = static_cast<EAnimationInterpolation>(uInterp);
  if (!ValidateTrackCounts(eInterp, uTimeCount, uValueCount))
  {
    SetCodecError(_pOutError, "Corrupt animation track timestamp/value count.");
    return false;
  }

  _rOutTrack.m_eInterpolation = eInterp;
  if (!ReadPodVector<float>(_rReader, uTimeCount, _rOutTrack.m_vctTimes, alignof(float)))
  {
    SetCodecError(_pOutError, "Failed to read animation track timestamps.");
    return false;
  }

  if (!ReadPodVector<TValue>(_rReader, uValueCount, _rOutTrack.m_vctValues, alignof(TValue)))
  {
    SetCodecError(_pOutError, "Failed to read animation track values.");
    return false;
  }

  return true;
}

SBinaryCodecDesc MakeMeshCodecDesc()
{
  SBinaryCodecDesc oDesc{};
  oDesc.m_uBinaryTypeId = kBinaryTypeMesh;
  oDesc.m_uMinSchemaVersion = kMeshBinarySchemaVersion;
  oDesc.m_uCurrentSchemaVersion = kMeshBinarySchemaVersion;
  oDesc.m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  oDesc.m_ePlatformTag = EPlatformTag::Generic;
  oDesc.m_uMaxChunks = 5u;
  oDesc.m_uContainerFlags = 0u;
  oDesc.m_sTypeName = "MeshAsset";
  oDesc.m_sBinaryExtension = std::string(kExtMeshBin);
  return oDesc;
}

SBinaryCodecDesc MakeSkeletonCodecDesc()
{
  SBinaryCodecDesc oDesc{};
  oDesc.m_uBinaryTypeId = kBinaryTypeSkeleton;
  oDesc.m_uMinSchemaVersion = kSkeletonBinarySchemaVersion;
  oDesc.m_uCurrentSchemaVersion = kSkeletonBinarySchemaVersion;
  oDesc.m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  oDesc.m_ePlatformTag = EPlatformTag::Generic;
  oDesc.m_uMaxChunks = 6u;
  oDesc.m_uContainerFlags = 0u;
  oDesc.m_sTypeName = "SkeletonAsset";
  oDesc.m_sBinaryExtension = std::string(kExtSkelBin);
  return oDesc;
}

SBinaryCodecDesc MakeAnimationCodecDesc()
{
  SBinaryCodecDesc oDesc{};
  oDesc.m_uBinaryTypeId = kBinaryTypeAnimation;
  oDesc.m_uMinSchemaVersion = kAnimationBinarySchemaVersion;
  oDesc.m_uCurrentSchemaVersion = kAnimationBinarySchemaVersion;
  oDesc.m_uRequiredAlignment = kDefaultBinaryPayloadAlignment;
  oDesc.m_ePlatformTag = EPlatformTag::Generic;
  oDesc.m_uMaxChunks = 2u;
  oDesc.m_uContainerFlags = 0u;
  oDesc.m_sTypeName = "AnimationClip";
  oDesc.m_sBinaryExtension = std::string(kExtAnimBin);
  return oDesc;
}

} // namespace

// ============================================================================
// CMeshBinaryCodec & CMeshBinaryLoader (.meshb)
// ============================================================================

CMeshBinaryCodec::CMeshBinaryCodec()
    : TBinaryAssetCodec<MeshAsset>(MakeMeshCodecDesc())
{
}

bool CMeshBinaryCodec::EncodePayload(
    const MeshAsset& _roMesh,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (_roMesh.m_vctVertices.size() > std::numeric_limits<uint32_t>::max() ||
      _roMesh.m_vctSkinData.size() > std::numeric_limits<uint32_t>::max() ||
      _roMesh.m_vctIndices.size() > std::numeric_limits<uint32_t>::max() ||
      _roMesh.m_vctSubmeshes.size() > std::numeric_limits<uint32_t>::max())
  {
    SetCodecError(_pOutError, "MeshAsset element counts exceed uint32_t limit.");
    return false;
  }

  const uint32_t uVertexCount = static_cast<uint32_t>(_roMesh.m_vctVertices.size());
  const uint32_t uSkinDataCount = static_cast<uint32_t>(_roMesh.m_vctSkinData.size());
  const uint32_t uIndexCount = static_cast<uint32_t>(_roMesh.m_vctIndices.size());
  const uint32_t uSubmeshCount = static_cast<uint32_t>(_roMesh.m_vctSubmeshes.size());

  if (uSkinDataCount != 0u && uSkinDataCount != uVertexCount)
  {
    SetCodecError(_pOutError, "MeshAsset skin data count must be 0 or match vertex count.");
    return false;
  }

  // Chunk 1: META
  if (!_rWriter.BeginChunk(kChunkMeshMeta, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(uVertexCount) ||
      !_rWriter.WriteU32(uSkinDataCount) ||
      !_rWriter.WriteU32(uIndexCount) ||
      !_rWriter.WriteU32(uSubmeshCount) ||
      !_rWriter.WriteAABB(_roMesh.m_oLocalBounds) ||
      !_rWriter.EndChunk())
  {
    SetStreamError(_pOutError, "Failed to write .meshb META chunk", _rWriter.GetError());
    return false;
  }

  // Chunk 2: VERT (16-byte aligned MeshVertex array)
  if (uVertexCount > 0u)
  {
    if (!_rWriter.BeginChunk(kChunkMeshVertices, alignof(MeshVertex), 1u) ||
        !_rWriter.WritePodArray<MeshVertex>(
            _roMesh.m_vctVertices.data(),
            uVertexCount,
            alignof(MeshVertex)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .meshb VERT chunk", _rWriter.GetError());
      return false;
    }
  }

  // Chunk 3 (optional): SKIN (16-byte aligned MeshSkinData array)
  if (uSkinDataCount > 0u)
  {
    if (!_rWriter.BeginChunk(kChunkMeshSkinData, alignof(MeshSkinData), 1u) ||
        !_rWriter.WritePodArray<MeshSkinData>(
            _roMesh.m_vctSkinData.data(),
            uSkinDataCount,
            alignof(MeshSkinData)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .meshb SKIN chunk", _rWriter.GetError());
      return false;
    }
  }

  // Chunk 4: INDX (uint32_t index array)
  if (uIndexCount > 0u)
  {
    if (!_rWriter.BeginChunk(kChunkMeshIndices, kDefaultBinaryPayloadAlignment, 1u) ||
        !_rWriter.WritePodArray<uint32_t>(
            _roMesh.m_vctIndices.data(),
            uIndexCount,
            alignof(uint32_t)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .meshb INDX chunk", _rWriter.GetError());
      return false;
    }
  }

  // Chunk 5: SUBM (MeshSubmesh array)
  if (uSubmeshCount > 0u)
  {
    if (!_rWriter.BeginChunk(kChunkMeshSubmeshes, kDefaultBinaryPayloadAlignment, 1u) ||
        !_rWriter.WritePodArray<MeshSubmesh>(
            _roMesh.m_vctSubmeshes.data(),
            uSubmeshCount,
            alignof(MeshSubmesh)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .meshb SUBM chunk", _rWriter.GetError());
      return false;
    }
  }

  return true;
}

bool CMeshBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    MeshAsset& _rOutMesh,
    std::string* _pOutError) const
{
  (void)_roHeader;

  CBinaryReader oMetaReader{};
  if (!_rReader.OpenChunkReader(kChunkMeshMeta, oMetaReader))
  {
    SetCodecError(_pOutError, "Missing required .meshb META chunk.");
    return false;
  }

  uint32_t uVertexCount = 0u;
  uint32_t uSkinDataCount = 0u;
  uint32_t uIndexCount = 0u;
  uint32_t uSubmeshCount = 0u;
  MeshAsset oDecoded{};

  if (!oMetaReader.ReadU32(uVertexCount) ||
      !oMetaReader.ReadU32(uSkinDataCount) ||
      !oMetaReader.ReadU32(uIndexCount) ||
      !oMetaReader.ReadU32(uSubmeshCount) ||
      !oMetaReader.ReadAABB(oDecoded.m_oLocalBounds))
  {
    SetStreamError(_pOutError, "Failed to read .meshb META chunk", oMetaReader.GetError());
    return false;
  }

  if (uSkinDataCount != 0u && uSkinDataCount != uVertexCount)
  {
    SetCodecError(_pOutError, "Malformed .meshb META: skin count does not match vertex count.");
    return false;
  }

  if (uVertexCount > 0u)
  {
    CBinaryReader oVertReader{};
    if (!_rReader.OpenChunkReader(kChunkMeshVertices, oVertReader))
    {
      SetCodecError(_pOutError, "Missing required .meshb VERT chunk.");
      return false;
    }
    if (!ReadPodVector<MeshVertex>(
            oVertReader,
            uVertexCount,
            oDecoded.m_vctVertices,
            alignof(MeshVertex)))
    {
      SetCodecError(_pOutError, "Failed to decode .meshb VERT chunk.");
      return false;
    }
  }

  if (uSkinDataCount > 0u)
  {
    CBinaryReader oSkinReader{};
    if (!_rReader.OpenChunkReader(kChunkMeshSkinData, oSkinReader))
    {
      SetCodecError(_pOutError, "Missing required .meshb SKIN chunk.");
      return false;
    }
    if (!ReadPodVector<MeshSkinData>(
            oSkinReader,
            uSkinDataCount,
            oDecoded.m_vctSkinData,
            alignof(MeshSkinData)))
    {
      SetCodecError(_pOutError, "Failed to decode .meshb SKIN chunk.");
      return false;
    }
  }

  if (uIndexCount > 0u)
  {
    CBinaryReader oIdxReader{};
    if (!_rReader.OpenChunkReader(kChunkMeshIndices, oIdxReader))
    {
      SetCodecError(_pOutError, "Missing required .meshb INDX chunk.");
      return false;
    }
    if (!ReadPodVector<uint32_t>(
            oIdxReader,
            uIndexCount,
            oDecoded.m_vctIndices,
            alignof(uint32_t)))
    {
      SetCodecError(_pOutError, "Failed to decode .meshb INDX chunk.");
      return false;
    }
  }

  if (uSubmeshCount > 0u)
  {
    CBinaryReader oSubmReader{};
    if (!_rReader.OpenChunkReader(kChunkMeshSubmeshes, oSubmReader))
    {
      SetCodecError(_pOutError, "Missing required .meshb SUBM chunk.");
      return false;
    }
    if (!ReadPodVector<MeshSubmesh>(
            oSubmReader,
            uSubmeshCount,
            oDecoded.m_vctSubmeshes,
            alignof(MeshSubmesh)))
    {
      SetCodecError(_pOutError, "Failed to decode .meshb SUBM chunk.");
      return false;
    }
  }

  _rOutMesh = std::move(oDecoded);
  return true;
}

CMeshBinaryLoader::CMeshBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pCodecRegistry(_pCodecRegistry)
{
}

bool CMeshBinaryLoader::Load(const AssetLoadContext& _roContext, MeshAsset& _rOutMesh)
{
  const CAssetCodecRegistry& roRegistry =
      (m_pCodecRegistry != nullptr) ? *m_pCodecRegistry : CAssetCodecRegistry::GetGlobal();

  CAlignedByteBuffer oAlignedBuffer{};
  if (!ReadAssetContextAlignedBytes(_roContext, oAlignedBuffer, kSimdBinaryPayloadAlignment))
  {
    return false;
  }

  return roRegistry.Decode<MeshAsset>(
      oAlignedBuffer,
      kBinaryTypeMesh,
      _rOutMesh,
      EPlatformTag::Generic,
      true,
      true);
}

void CMeshBinaryLoader::Unload(MeshAsset& _rMesh) noexcept
{
  _rMesh.Clear();
}

// ============================================================================
// CSkeletonBinaryCodec & CSkeletonBinaryLoader (.skelb)
// ============================================================================

CSkeletonBinaryCodec::CSkeletonBinaryCodec()
    : TBinaryAssetCodec<SkeletonAsset>(MakeSkeletonCodecDesc())
{
}

bool CSkeletonBinaryCodec::EncodePayload(
    const SkeletonAsset& _roSkeleton,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  const size_t uJointCountSz = _roSkeleton.m_vctJointNames.size();
  if (uJointCountSz > std::numeric_limits<uint32_t>::max())
  {
    SetCodecError(_pOutError, "SkeletonAsset joint count exceeds uint32_t limit.");
    return false;
  }

  if (_roSkeleton.m_vctParentIndices.size() != uJointCountSz ||
      _roSkeleton.m_vctBindLocalPoses.size() != uJointCountSz ||
      _roSkeleton.m_vctInverseBindMatrices.size() != uJointCountSz)
  {
    SetCodecError(_pOutError, "SkeletonAsset SoA arrays have inconsistent joint counts.");
    return false;
  }

  const size_t uTopoCountSz = _roSkeleton.m_vctTopologicalOrder.size();
  if (uTopoCountSz != 0u && uTopoCountSz != uJointCountSz)
  {
    SetCodecError(_pOutError, "SkeletonAsset topological order count must be 0 or match joint count.");
    return false;
  }

  const uint32_t uJointCount = static_cast<uint32_t>(uJointCountSz);
  const uint32_t uTopoCount = static_cast<uint32_t>(uTopoCountSz);

  // Chunk 1: META
  if (!_rWriter.BeginChunk(kChunkSkelMeta, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(uJointCount) ||
      !_rWriter.WriteU32(uTopoCount) ||
      !_rWriter.WriteString(_roSkeleton.m_sName) ||
      !_rWriter.EndChunk())
  {
    SetStreamError(_pOutError, "Failed to write .skelb META chunk", _rWriter.GetError());
    return false;
  }

  if (uJointCount > 0u)
  {
    // Chunk 2: NAME
    if (!_rWriter.BeginChunk(kChunkSkelNames, kDefaultBinaryPayloadAlignment, 1u))
    {
      SetStreamError(_pOutError, "Failed to begin .skelb NAME chunk", _rWriter.GetError());
      return false;
    }
    for (uint32_t uIdx = 0u; uIdx < uJointCount; ++uIdx)
    {
      if (!_rWriter.WriteString(_roSkeleton.m_vctJointNames[uIdx]))
      {
        SetStreamError(_pOutError, "Failed to write joint name in .skelb NAME chunk", _rWriter.GetError());
        return false;
      }
    }
    if (!_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to end .skelb NAME chunk", _rWriter.GetError());
      return false;
    }

    // Chunk 3: PARN
    if (!_rWriter.BeginChunk(kChunkSkelParents, kDefaultBinaryPayloadAlignment, 1u) ||
        !_rWriter.WritePodArray<int32_t>(
            _roSkeleton.m_vctParentIndices.data(),
            uJointCount,
            alignof(int32_t)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .skelb PARN chunk", _rWriter.GetError());
      return false;
    }

    // Chunk 4: BIND (16-byte aligned JointTransform array)
    if (!_rWriter.BeginChunk(kChunkSkelBindPoses, alignof(JointTransform), 1u) ||
        !_rWriter.WritePodArray<JointTransform>(
            _roSkeleton.m_vctBindLocalPoses.data(),
            uJointCount,
            alignof(JointTransform)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .skelb BIND chunk", _rWriter.GetError());
      return false;
    }

    // Chunk 5: IBMS (16-byte aligned Mat4 array)
    if (!_rWriter.BeginChunk(kChunkSkelInvBinds, alignof(core::math::Mat4), 1u) ||
        !_rWriter.WritePodArray<core::math::Mat4>(
            _roSkeleton.m_vctInverseBindMatrices.data(),
            uJointCount,
            alignof(core::math::Mat4)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .skelb IBMS chunk", _rWriter.GetError());
      return false;
    }
  }

  // Chunk 6 (optional): TOPO
  if (uTopoCount > 0u)
  {
    if (!_rWriter.BeginChunk(kChunkSkelTopoOrder, kDefaultBinaryPayloadAlignment, 1u) ||
        !_rWriter.WritePodArray<uint32_t>(
            _roSkeleton.m_vctTopologicalOrder.data(),
            uTopoCount,
            alignof(uint32_t)) ||
        !_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to write .skelb TOPO chunk", _rWriter.GetError());
      return false;
    }
  }

  return true;
}

bool CSkeletonBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    SkeletonAsset& _rOutSkeleton,
    std::string* _pOutError) const
{
  (void)_roHeader;

  CBinaryReader oMetaReader{};
  if (!_rReader.OpenChunkReader(kChunkSkelMeta, oMetaReader))
  {
    SetCodecError(_pOutError, "Missing required .skelb META chunk.");
    return false;
  }

  uint32_t uJointCount = 0u;
  uint32_t uTopoCount = 0u;
  SkeletonAsset oDecoded{};

  if (!oMetaReader.ReadU32(uJointCount) ||
      !oMetaReader.ReadU32(uTopoCount) ||
      !oMetaReader.ReadString(oDecoded.m_sName))
  {
    SetStreamError(_pOutError, "Failed to read .skelb META chunk", oMetaReader.GetError());
    return false;
  }

  if (uTopoCount != 0u && uTopoCount != uJointCount)
  {
    SetCodecError(_pOutError, "Malformed .skelb META: topological order count mismatch.");
    return false;
  }

  if (uJointCount > 0u)
  {
    // NAME
    CBinaryReader oNamesReader{};
    if (!_rReader.OpenChunkReader(kChunkSkelNames, oNamesReader))
    {
      SetCodecError(_pOutError, "Missing required .skelb NAME chunk.");
      return false;
    }
    if (static_cast<size_t>(uJointCount) > oNamesReader.RemainingBytes() / sizeof(uint32_t))
    {
      SetCodecError(_pOutError, "Corrupt .skelb NAME chunk: joint count exceeds remaining bytes.");
      return false;
    }
    oDecoded.m_vctJointNames.resize(uJointCount);
    for (uint32_t uIdx = 0u; uIdx < uJointCount; ++uIdx)
    {
      if (!oNamesReader.ReadString(oDecoded.m_vctJointNames[uIdx]))
      {
        SetStreamError(_pOutError, "Failed to read joint name in .skelb NAME chunk", oNamesReader.GetError());
        return false;
      }
    }

    // PARN
    CBinaryReader oParentsReader{};
    if (!_rReader.OpenChunkReader(kChunkSkelParents, oParentsReader))
    {
      SetCodecError(_pOutError, "Missing required .skelb PARN chunk.");
      return false;
    }
    if (!ReadPodVector<int32_t>(
            oParentsReader,
            uJointCount,
            oDecoded.m_vctParentIndices,
            alignof(int32_t)))
    {
      SetCodecError(_pOutError, "Failed to decode .skelb PARN chunk.");
      return false;
    }

    // BIND
    CBinaryReader oBindReader{};
    if (!_rReader.OpenChunkReader(kChunkSkelBindPoses, oBindReader))
    {
      SetCodecError(_pOutError, "Missing required .skelb BIND chunk.");
      return false;
    }
    if (!ReadPodVector<JointTransform>(
            oBindReader,
            uJointCount,
            oDecoded.m_vctBindLocalPoses,
            alignof(JointTransform)))
    {
      SetCodecError(_pOutError, "Failed to decode .skelb BIND chunk.");
      return false;
    }

    // IBMS
    CBinaryReader oIbmsReader{};
    if (!_rReader.OpenChunkReader(kChunkSkelInvBinds, oIbmsReader))
    {
      SetCodecError(_pOutError, "Missing required .skelb IBMS chunk.");
      return false;
    }
    if (!ReadPodVector<core::math::Mat4>(
            oIbmsReader,
            uJointCount,
            oDecoded.m_vctInverseBindMatrices,
            alignof(core::math::Mat4)))
    {
      SetCodecError(_pOutError, "Failed to decode .skelb IBMS chunk.");
      return false;
    }
  }

  // TOPO
  if (uTopoCount > 0u)
  {
    CBinaryReader oTopoReader{};
    if (!_rReader.OpenChunkReader(kChunkSkelTopoOrder, oTopoReader))
    {
      SetCodecError(_pOutError, "Missing required .skelb TOPO chunk.");
      return false;
    }
    if (!ReadPodVector<uint32_t>(
            oTopoReader,
            uTopoCount,
            oDecoded.m_vctTopologicalOrder,
            alignof(uint32_t)))
    {
      SetCodecError(_pOutError, "Failed to decode .skelb TOPO chunk.");
      return false;
    }
  }

  _rOutSkeleton = std::move(oDecoded);
  return true;
}

CSkeletonBinaryLoader::CSkeletonBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pCodecRegistry(_pCodecRegistry)
{
}

bool CSkeletonBinaryLoader::Load(const AssetLoadContext& _roContext, SkeletonAsset& _rOutSkeleton)
{
  const CAssetCodecRegistry& roRegistry =
      (m_pCodecRegistry != nullptr) ? *m_pCodecRegistry : CAssetCodecRegistry::GetGlobal();

  CAlignedByteBuffer oAlignedBuffer{};
  if (!ReadAssetContextAlignedBytes(_roContext, oAlignedBuffer, kSimdBinaryPayloadAlignment))
  {
    return false;
  }

  return roRegistry.Decode<SkeletonAsset>(
      oAlignedBuffer,
      kBinaryTypeSkeleton,
      _rOutSkeleton,
      EPlatformTag::Generic,
      true,
      true);
}

void CSkeletonBinaryLoader::Unload(SkeletonAsset& _rSkeleton) noexcept
{
  _rSkeleton.Clear();
}

// ============================================================================
// CAnimationBinaryCodec & CAnimationBinaryLoader (.animb)
// ============================================================================

CAnimationBinaryCodec::CAnimationBinaryCodec()
    : TBinaryAssetCodec<AnimationClip>(MakeAnimationCodecDesc())
{
}

bool CAnimationBinaryCodec::EncodePayload(
    const AnimationClip& _roClip,
    CBinaryWriter& _rWriter,
    std::string* _pOutError) const
{
  if (_roClip.m_vctChannels.size() > std::numeric_limits<uint32_t>::max())
  {
    SetCodecError(_pOutError, "AnimationClip channel count exceeds uint32_t limit.");
    return false;
  }

  const uint32_t uChannelCount = static_cast<uint32_t>(_roClip.m_vctChannels.size());

  // Chunk 1: META
  if (!_rWriter.BeginChunk(kChunkAnimMeta, kDefaultBinaryPayloadAlignment, 1u) ||
      !_rWriter.WriteU32(uChannelCount) ||
      !_rWriter.WriteF32(_roClip.m_fDurationSeconds) ||
      !_rWriter.WriteString(_roClip.m_sName) ||
      !_rWriter.EndChunk())
  {
    SetStreamError(_pOutError, "Failed to write .animb META chunk", _rWriter.GetError());
    return false;
  }

  // Chunk 2: CHAN
  if (uChannelCount > 0u)
  {
    if (!_rWriter.BeginChunk(kChunkAnimChannels, kDefaultBinaryPayloadAlignment, 1u))
    {
      SetStreamError(_pOutError, "Failed to begin .animb CHAN chunk", _rWriter.GetError());
      return false;
    }

    for (uint32_t uIdx = 0u; uIdx < uChannelCount; ++uIdx)
    {
      const AnimationChannel& roChannel = _roClip.m_vctChannels[uIdx];
      if (!_rWriter.WriteI32(roChannel.m_iJointIndex) ||
          !_rWriter.WriteString(roChannel.m_sJointName))
      {
        SetStreamError(_pOutError, "Failed to write .animb channel header", _rWriter.GetError());
        return false;
      }

      if (!WriteAnimationTrack<VectorTrack, core::math::Vec3>(
              roChannel.m_oTranslation,
              _rWriter,
              _pOutError) ||
          !WriteAnimationTrack<QuatTrack, core::math::Quat>(
              roChannel.m_oRotation,
              _rWriter,
              _pOutError) ||
          !WriteAnimationTrack<VectorTrack, core::math::Vec3>(
              roChannel.m_oScale,
              _rWriter,
              _pOutError))
      {
        return false;
      }
    }

    if (!_rWriter.EndChunk())
    {
      SetStreamError(_pOutError, "Failed to end .animb CHAN chunk", _rWriter.GetError());
      return false;
    }
  }

  return true;
}

bool CAnimationBinaryCodec::DecodePayload(
    CBinaryReader& _rReader,
    const AssetBinaryHeader& _roHeader,
    AnimationClip& _rOutClip,
    std::string* _pOutError) const
{
  (void)_roHeader;

  CBinaryReader oMetaReader{};
  if (!_rReader.OpenChunkReader(kChunkAnimMeta, oMetaReader))
  {
    SetCodecError(_pOutError, "Missing required .animb META chunk.");
    return false;
  }

  uint32_t uChannelCount = 0u;
  AnimationClip oDecoded{};

  if (!oMetaReader.ReadU32(uChannelCount) ||
      !oMetaReader.ReadF32(oDecoded.m_fDurationSeconds) ||
      !oMetaReader.ReadString(oDecoded.m_sName))
  {
    SetStreamError(_pOutError, "Failed to read .animb META chunk", oMetaReader.GetError());
    return false;
  }

  if (uChannelCount > 0u)
  {
    CBinaryReader oChanReader{};
    if (!_rReader.OpenChunkReader(kChunkAnimChannels, oChanReader))
    {
      SetCodecError(_pOutError, "Missing required .animb CHAN chunk.");
      return false;
    }

    // Minimum bytes per channel: i32 jointIndex (4) + string len (4) + 3 track headers (3 * 9 = 27) = 35 bytes.
    constexpr size_t kMinChannelBytes = 35u;
    if (static_cast<size_t>(uChannelCount) > oChanReader.RemainingBytes() / kMinChannelBytes)
    {
      SetCodecError(_pOutError, "Corrupt .animb CHAN chunk: channel count exceeds remaining bytes.");
      return false;
    }

    oDecoded.m_vctChannels.resize(uChannelCount);
    for (uint32_t uIdx = 0u; uIdx < uChannelCount; ++uIdx)
    {
      AnimationChannel& rChannel = oDecoded.m_vctChannels[uIdx];
      if (!oChanReader.ReadI32(rChannel.m_iJointIndex) ||
          !oChanReader.ReadString(rChannel.m_sJointName))
      {
        SetStreamError(_pOutError, "Failed to read .animb channel header", oChanReader.GetError());
        return false;
      }

      if (!ReadAnimationTrack<VectorTrack, core::math::Vec3>(
              oChanReader,
              rChannel.m_oTranslation,
              _pOutError) ||
          !ReadAnimationTrack<QuatTrack, core::math::Quat>(
              oChanReader,
              rChannel.m_oRotation,
              _pOutError) ||
          !ReadAnimationTrack<VectorTrack, core::math::Vec3>(
              oChanReader,
              rChannel.m_oScale,
              _pOutError))
      {
        return false;
      }
    }
  }

  _rOutClip = std::move(oDecoded);
  return true;
}

CAnimationBinaryLoader::CAnimationBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry) noexcept
    : m_pCodecRegistry(_pCodecRegistry)
{
}

bool CAnimationBinaryLoader::Load(const AssetLoadContext& _roContext, AnimationClip& _rOutClip)
{
  const CAssetCodecRegistry& roRegistry =
      (m_pCodecRegistry != nullptr) ? *m_pCodecRegistry : CAssetCodecRegistry::GetGlobal();

  CAlignedByteBuffer oAlignedBuffer{};
  if (!ReadAssetContextAlignedBytes(_roContext, oAlignedBuffer, kSimdBinaryPayloadAlignment))
  {
    return false;
  }

  return roRegistry.Decode<AnimationClip>(
      oAlignedBuffer,
      kBinaryTypeAnimation,
      _rOutClip,
      EPlatformTag::Generic,
      true,
      true);
}

void CAnimationBinaryLoader::Unload(AnimationClip& _rClip) noexcept
{
  _rClip.Clear();
}

// ============================================================================
// Registration Helpers
// ============================================================================

bool RegisterGeometryAnimBinaryCodecs(CAssetCodecRegistry& _rCodecRegistry)
{
  const bool bMesh =
      (_rCodecRegistry.FindCodec(kBinaryTypeMesh, EPlatformTag::Generic) != nullptr) ||
      _rCodecRegistry.RegisterCodec(std::make_unique<CMeshBinaryCodec>());
  const bool bSkel =
      (_rCodecRegistry.FindCodec(kBinaryTypeSkeleton, EPlatformTag::Generic) != nullptr) ||
      _rCodecRegistry.RegisterCodec(std::make_unique<CSkeletonBinaryCodec>());
  const bool bAnim =
      (_rCodecRegistry.FindCodec(kBinaryTypeAnimation, EPlatformTag::Generic) != nullptr) ||
      _rCodecRegistry.RegisterCodec(std::make_unique<CAnimationBinaryCodec>());
  return bMesh && bSkel && bAnim;
}

bool RegisterGeometryAnimBinaryLoaders(
    CAssetManager& _rAssetManager,
    const CAssetCodecRegistry* _pCodecRegistry)
{
  const bool bMesh = _rAssetManager.RegisterLoader<MeshAsset>(
      kExtMeshBin,
      std::make_unique<CMeshBinaryLoader>(_pCodecRegistry));
  const bool bSkel = _rAssetManager.RegisterLoader<SkeletonAsset>(
      kExtSkelBin,
      std::make_unique<CSkeletonBinaryLoader>(_pCodecRegistry));
  const bool bAnim = _rAssetManager.RegisterLoader<AnimationClip>(
      kExtAnimBin,
      std::make_unique<CAnimationBinaryLoader>(_pCodecRegistry));
  return bMesh && bSkel && bAnim;
}

} // namespace assets
