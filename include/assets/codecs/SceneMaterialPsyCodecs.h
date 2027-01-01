#pragma once

#include "assets/AssetCodecRegistry.h"
#include "assets/AssetLoader.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "assets/MaterialAsset.h"
#include "ecs/Registry.h"
#include "game/SceneManager.h"
#include "psy/ParticleSystemAsset.h"
#include "scene/PrefabAsset.h"
#include "scene/SceneSerializer.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vfs
{
class CVirtualFileSystem;
} // namespace vfs

// ============================================================================
// F8-01b Group B — Platform-Independent Scene, Material, Prefab & PSY Codecs
// ============================================================================
// Runtime-pure header: ZERO dependencies on MaterialLoader, PsyLoader,
// PsyExpressionCompiler, stb_image, nlohmann::json, or editor modules.
// - .psyb stores pre-baked Curve/ColorGradient HDR LUTs, pre-compiled
//   ExpressionBytecode VM blobs, and pre-computed SPsyCutoutPolygon hulls.
// - .sceneb plugs directly into game::CSceneManager via CSceneBinaryLoaderHook.
// ============================================================================

namespace assets
{

// Schema versions for .matb, .psyb, .sceneb, and .prefabb generic binary payloads.
inline constexpr uint32_t kMaterialBinarySchemaVersion = 1u;
inline constexpr uint32_t kPsyBinarySchemaVersion = 1u;
inline constexpr uint32_t kSceneBinarySchemaVersion = 1u;
inline constexpr uint32_t kPrefabBinarySchemaVersion = 1u;

// Named chunk tags used inside Group B containers.
inline constexpr std::string_view kChunkMatMeta        = "META";
inline constexpr std::string_view kChunkMatTextures    = "TEXS";

inline constexpr std::string_view kChunkPsyMeta        = "META";
inline constexpr std::string_view kChunkPsyChannels    = "CHAN";
inline constexpr std::string_view kChunkPsyCurveLuts   = "CLUT";
inline constexpr std::string_view kChunkPsyGradLuts    = "GLUT";
inline constexpr std::string_view kChunkPsyExpressions = "EXPR";
inline constexpr std::string_view kChunkPsySets        = "SETS";

inline constexpr std::string_view kChunkSceneMeta      = "META";
inline constexpr std::string_view kChunkSceneAssets    = "ASTS";
inline constexpr std::string_view kChunkSceneEntities  = "ENTS";

inline constexpr std::string_view kChunkPrefabMeta     = "META";
inline constexpr std::string_view kChunkPrefabNodes    = "NODE";

// ----------------------------------------------------------------------------
// .matb <-> assets::MaterialAsset (EPlatformTag::Generic)
// ----------------------------------------------------------------------------
class CMaterialBinaryCodec final : public TBinaryAssetCodec<MaterialAsset>
{
public:
  CMaterialBinaryCodec();
  ~CMaterialBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const MaterialAsset& _roMaterial,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      MaterialAsset& _rOutMaterial,
      std::string* _pOutError = nullptr) const override;
};

class CMaterialBinaryLoader final : public IAssetLoader<MaterialAsset>
{
public:
  explicit CMaterialBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CMaterialBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _roContext, MaterialAsset& _rOutMaterial) override;
  void Unload(MaterialAsset& _rMaterial) noexcept override;

private:
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// .psyb <-> psy::CParticleSystemAsset (EPlatformTag::Generic, 64B SIMD aligned)
// ----------------------------------------------------------------------------
// Serializes and reconstructs all pre-baked LUT float tables, pre-compiled VM
// bytecode programs, pre-computed particle cutout polygons, sub-emitter event
// handlers, and runtime module bindings in m_vctCompiledPayloads without any
// runtime JSON parser, text expression compiler, or image convex-hull builder.
class CPsyBinaryCodec final : public TBinaryAssetCodec<psy::CParticleSystemAsset>
{
public:
  CPsyBinaryCodec();
  ~CPsyBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const psy::CParticleSystemAsset& _roPsyAsset,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      psy::CParticleSystemAsset& _rOutPsyAsset,
      std::string* _pOutError = nullptr) const override;
};

class CPsyBinaryLoader final : public IAssetLoader<psy::CParticleSystemAsset>
{
public:
  explicit CPsyBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CPsyBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(
      const AssetLoadContext& _roContext,
      psy::CParticleSystemAsset& _rOutPsyAsset) override;
  void OnBeforeHotSwap(
      psy::CParticleSystemAsset& _rOldAsset,
      psy::CParticleSystemAsset& _rNewAsset) noexcept override;
  void Unload(psy::CParticleSystemAsset& _rPsyAsset) noexcept override;

private:
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// .prefabb <-> scene::CPrefabAsset (EPlatformTag::Generic)
// ----------------------------------------------------------------------------
class CPrefabBinaryCodec final : public TBinaryAssetCodec<scene::CPrefabAsset>
{
public:
  CPrefabBinaryCodec();
  ~CPrefabBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const scene::CPrefabAsset& _roPrefab,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      scene::CPrefabAsset& _rOutPrefab,
      std::string* _pOutError = nullptr) const override;
};

class CPrefabBinaryLoader final : public IAssetLoader<scene::CPrefabAsset>
{
public:
  explicit CPrefabBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CPrefabBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(
      const AssetLoadContext& _roContext,
      scene::CPrefabAsset& _rOutPrefab) override;
  [[nodiscard]] bool FinalizeUpload(
      const AssetLoadContext& _roContext,
      scene::CPrefabAsset& _rPrefab) override;
  void Unload(scene::CPrefabAsset& _rPrefab) noexcept override;

private:
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// .sceneb <-> ecs::CRegistry (EPlatformTag::Generic) + game::ISceneBinaryLoaderHook
// ----------------------------------------------------------------------------
// Value-type container payload representation allowing .sceneb to register into
// CAssetCodecRegistry for schema/version validation and incremental cooking.
struct SSceneBinaryPayload
{
  uint32_t m_uSchemaVersion = kSceneBinarySchemaVersion;
  std::string m_sSceneName{};
  std::vector<scene::SPrefabNode> m_vctEntityNodes{};
};

class CSceneBinaryCodec final : public TBinaryAssetCodec<SSceneBinaryPayload>
{
public:
  CSceneBinaryCodec();
  ~CSceneBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const SSceneBinaryPayload& _roScenePayload,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      SSceneBinaryPayload& _rOutScenePayload,
      std::string* _pOutError = nullptr) const override;
};

// Direct ecs::CRegistry <-> .sceneb binary serializer/deserializer (zero JSON, zero editor dependency).
class CSceneBinarySerializer
{
public:
  [[nodiscard]] static bool CaptureRegistryToPayload(
      const ecs::CRegistry& _roRegistry,
      SSceneBinaryPayload& _rOutPayload,
      const scene::SSceneSerializeOptions& _roOptions = {},
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool ApplyPayloadToRegistry(
      const SSceneBinaryPayload& _roPayload,
      ecs::CRegistry& _rRegistry,
      const scene::SSceneDeserializeOptions& _roOptions = {},
      scene::SSceneDeserializeResult* _pOutResult = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SaveToBuffer(
      const ecs::CRegistry& _roRegistry,
      CBinaryWriter& _rWriter,
      const scene::SSceneSerializeOptions& _roOptions = {},
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SaveToFile(
      std::string_view _svFilePath,
      const ecs::CRegistry& _roRegistry,
      const scene::SSceneSerializeOptions& _roOptions = {},
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadFromBuffer(
      const uint8_t* _pData,
      size_t _uSizeBytes,
      ecs::CRegistry& _rRegistry,
      const scene::SSceneDeserializeOptions& _roOptions = {},
      scene::SSceneDeserializeResult* _pOutResult = nullptr,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadFromVfsOrFile(
      std::string_view _svVirtualOrDiskPath,
      const vfs::CVirtualFileSystem* _pVfs,
      ecs::CRegistry& _rRegistry,
      const scene::SSceneDeserializeOptions& _roOptions = {},
      scene::SSceneDeserializeResult* _pOutResult = nullptr,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);
};

// Bridge plugging cooked .sceneb loading seamlessly into game::CSceneManager (F7-05b / F8-03a).
class CSceneBinaryLoaderHook final : public game::ISceneBinaryLoaderHook
{
public:
  explicit CSceneBinaryLoaderHook(
      const vfs::CVirtualFileSystem* _pVfs = nullptr,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CSceneBinaryLoaderHook() noexcept override = default;

  void SetVirtualFileSystem(const vfs::CVirtualFileSystem* _pVfs) noexcept
  {
    m_pVfs = _pVfs;
  }

  void SetCodecRegistry(const CAssetCodecRegistry* _pCodecRegistry) noexcept
  {
    m_pCodecRegistry = _pCodecRegistry;
  }

  [[nodiscard]] bool CanLoadCookedScene(
      std::string_view _svCookedVirtualPath,
      const CAssetManager* _pAssetManager) const noexcept override;

  [[nodiscard]] bool DeserializeCookedScene(
      std::string_view _svCookedVirtualPath,
      ecs::CRegistry& _rRegistry,
      CAssetManager* _pAssetManager,
      scene::SSceneDeserializeResult* _pOutResult,
      std::string* _pOutError) const override;

private:
  const vfs::CVirtualFileSystem* m_pVfs = nullptr;
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// Registers .matb, .psyb, .prefabb, and .sceneb codecs into _rCodecRegistry.
[[nodiscard]] bool RegisterSceneMaterialPsyBinaryCodecs(CAssetCodecRegistry& _rCodecRegistry);

// Registers .matb, .psyb, and .prefabb loaders into _rAssetManager.
[[nodiscard]] bool RegisterSceneMaterialPsyBinaryLoaders(
    CAssetManager& _rAssetManager,
    const CAssetCodecRegistry* _pCodecRegistry = nullptr);

} // namespace assets

ASSETS_BIND_COOKED_EXTENSION(assets::MaterialAsset, assets::kExtMatBin)
ASSETS_BIND_COOKED_EXTENSION(psy::CParticleSystemAsset, assets::kExtPsyBin)
ASSETS_BIND_COOKED_EXTENSION(scene::CPrefabAsset, assets::kExtPrefabBin)
