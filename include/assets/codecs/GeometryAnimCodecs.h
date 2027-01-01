#pragma once

#include "assets/AnimationClip.h"
#include "assets/AssetCodecRegistry.h"
#include "assets/AssetLoader.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "assets/MeshAsset.h"
#include "assets/SkeletonAsset.h"

#include <cstdint>
#include <string>
#include <string_view>

// ============================================================================
// F8-01b Group A — Platform-Independent Geometry & Animation Binary Codecs
// ============================================================================
// Runtime-pure header: ZERO dependencies on ObjMeshImporter, GltfMeshImporter,
// FbxMeshImporter, AnimationImporter, JSON parsers, or editor modules.
// ============================================================================

namespace assets
{

// Schema versions for .meshb, .skelb, and .animb generic binary payloads.
inline constexpr uint32_t kMeshBinarySchemaVersion = 1u;
inline constexpr uint32_t kSkeletonBinarySchemaVersion = 1u;
inline constexpr uint32_t kAnimationBinarySchemaVersion = 1u;

// Named chunk tags used inside .meshb, .skelb, and .animb containers.
inline constexpr std::string_view kChunkMeshMeta      = "META";
inline constexpr std::string_view kChunkMeshVertices  = "VERT";
inline constexpr std::string_view kChunkMeshSkinData  = "SKIN";
inline constexpr std::string_view kChunkMeshIndices   = "INDX";
inline constexpr std::string_view kChunkMeshSubmeshes = "SUBM";

inline constexpr std::string_view kChunkSkelMeta      = "META";
inline constexpr std::string_view kChunkSkelNames     = "NAME";
inline constexpr std::string_view kChunkSkelParents   = "PARN";
inline constexpr std::string_view kChunkSkelBindPoses = "BIND";
inline constexpr std::string_view kChunkSkelInvBinds  = "IBMS";
inline constexpr std::string_view kChunkSkelTopoOrder = "TOPO";

inline constexpr std::string_view kChunkAnimMeta      = "META";
inline constexpr std::string_view kChunkAnimChannels  = "CHAN";

// ----------------------------------------------------------------------------
// .meshb <-> assets::MeshAsset (EPlatformTag::Generic, 16B aligned)
// ----------------------------------------------------------------------------
class CMeshBinaryCodec final : public TBinaryAssetCodec<MeshAsset>
{
public:
  CMeshBinaryCodec();
  ~CMeshBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const MeshAsset& _roMesh,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      MeshAsset& _rOutMesh,
      std::string* _pOutError = nullptr) const override;
};

class CMeshBinaryLoader final : public IAssetLoader<MeshAsset>
{
public:
  explicit CMeshBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CMeshBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _roContext, MeshAsset& _rOutMesh) override;
  void Unload(MeshAsset& _rMesh) noexcept override;

private:
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// .skelb <-> assets::SkeletonAsset (EPlatformTag::Generic, 16B aligned)
// ----------------------------------------------------------------------------
class CSkeletonBinaryCodec final : public TBinaryAssetCodec<SkeletonAsset>
{
public:
  CSkeletonBinaryCodec();
  ~CSkeletonBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const SkeletonAsset& _roSkeleton,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      SkeletonAsset& _rOutSkeleton,
      std::string* _pOutError = nullptr) const override;
};

class CSkeletonBinaryLoader final : public IAssetLoader<SkeletonAsset>
{
public:
  explicit CSkeletonBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CSkeletonBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _roContext, SkeletonAsset& _rOutSkeleton) override;
  void Unload(SkeletonAsset& _rSkeleton) noexcept override;

private:
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// .animb <-> assets::AnimationClip (EPlatformTag::Generic, 16B aligned)
// ----------------------------------------------------------------------------
class CAnimationBinaryCodec final : public TBinaryAssetCodec<AnimationClip>
{
public:
  CAnimationBinaryCodec();
  ~CAnimationBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const AnimationClip& _roClip,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      AnimationClip& _rOutClip,
      std::string* _pOutError = nullptr) const override;
};

class CAnimationBinaryLoader final : public IAssetLoader<AnimationClip>
{
public:
  explicit CAnimationBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CAnimationBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _roContext, AnimationClip& _rOutClip) override;
  void Unload(AnimationClip& _rClip) noexcept override;

private:
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// Registers .meshb, .skelb, and .animb codecs into _rCodecRegistry.
[[nodiscard]] bool RegisterGeometryAnimBinaryCodecs(CAssetCodecRegistry& _rCodecRegistry);

// Registers .meshb, .skelb, and .animb loaders into _rAssetManager.
[[nodiscard]] bool RegisterGeometryAnimBinaryLoaders(
    CAssetManager& _rAssetManager,
    const CAssetCodecRegistry* _pCodecRegistry = nullptr);

} // namespace assets

ASSETS_BIND_COOKED_EXTENSION(assets::MeshAsset, assets::kExtMeshBin)
ASSETS_BIND_COOKED_EXTENSION(assets::SkeletonAsset, assets::kExtSkelBin)
ASSETS_BIND_COOKED_EXTENSION(assets::AnimationClip, assets::kExtAnimBin)
