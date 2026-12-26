#pragma once

#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace assets
{
class CAssetManager;
} // namespace assets

namespace scene
{

// Current supported version of the ECS scene JSON schema.
inline constexpr uint32_t kSceneSchemaVersion = 1u;

// Reserved file extension for serialized ECS scenes.
inline constexpr std::string_view kSceneFileExtension = ".scene";

// Options controlling JSON scene serialization.
struct SSceneSerializeOptions
{
  // Optional AssetManager used to resolve virtual paths (.obj/.gltf/.glb/.fbx/.mat)
  // and AssetIDs for live MeshHandle / MaterialHandle references.
  const assets::CAssetManager* m_pAssetManager = nullptr;

  // Optional override map from 64-bit AssetId to virtual path for assets not yet
  // stored in CAssetManager (e.g. ".psy" particle effects or audio clip stubs).
  const std::unordered_map<AssetId, std::string>* m_pAssetPathOverrides = nullptr;

  // Optional human-readable scene name stored in the root JSON object.
  std::string_view m_sSceneName = {};

  // Formats output JSON with 2-space indentation when true, or compact single-line when false.
  bool m_bPrettyPrint = true;
};

// Options controlling JSON scene deserialization.
struct SSceneDeserializeOptions
{
  // Optional AssetManager used to resolve or load referenced mesh and ".mat" assets.
  assets::CAssetManager* m_pAssetManager = nullptr;

  // When m_pAssetManager is provided, attempts to load referenced assets not yet cached.
  bool m_bLoadReferencedAssets = true;

  // When true and m_pAssetManager is provided, fails deserialization if any referenced
  // mesh or ".mat" asset cannot be resolved or loaded.
  bool m_bFailOnMissingAssets = false;

  // Clears the destination CRegistry before creating deserialized entities.
  bool m_bClearRegistryBeforeLoad = true;

  // Recomputes Transform local/world matrices and hierarchy depths after loading.
  bool m_bUpdateWorldTransforms = true;

  // When true, preserves serialized runtime-only handles (e.g. AudioSource::m_hRuntimeSource,
  // ParticleEmitter::m_hRuntimeEmitter); otherwise resets them to Invalid() on load.
  bool m_bPreserveRuntimeHandles = false;
};

// Summary metadata returned from a successful scene deserialization.
struct SSceneDeserializeResult
{
  std::string m_sSceneName;
  uint32_t m_uSchemaVersion = 0u;
  uint32_t m_uEntityCount = 0u;
  std::vector<ecs::Entity> m_vctCreatedEntities;
  std::unordered_map<AssetId, std::string> m_dctResolvedAssetPaths;

  void Reset() noexcept
  {
    m_sSceneName.clear();
    m_uSchemaVersion = 0u;
    m_uEntityCount = 0u;
    m_vctCreatedEntities.clear();
    m_dctResolvedAssetPaths.clear();
  }
};

// Exception-free, RTTI-free ECS scene serializer/deserializer backed privately by nlohmann::json.
//
// Serializes and reconstructs:
// - All alive entities in ecs::CRegistry (and optional editor::SEntityName)
// - scene::Transform local TRS and parent-child hierarchy links
// - scene::MeshRenderer (including mesh and ".mat" asset references)
// - scene::ParticleEmitter (including ".psy" asset references)
// - scene::AudioSource and scene::AudioListener stubs
class CSceneSerializer
{
public:
  // Serializes all live entities and supported scene components from _rRegistry to JSON text.
  // Returns false and writes a diagnostic to _pOutError on invalid data (e.g. non-finite floats).
  [[nodiscard]] static bool SerializeToJsonString(
      const ecs::CRegistry& _rRegistry,
      std::string& _rOutJsonText,
      const SSceneSerializeOptions& _oOptions = {},
      std::string* _pOutError = nullptr);

  // Serializes _rRegistry to JSON and writes it to _sFilePath on disk.
  [[nodiscard]] static bool SaveToFile(
      std::string_view _sFilePath,
      const ecs::CRegistry& _rRegistry,
      const SSceneSerializeOptions& _oOptions = {},
      std::string* _pOutError = nullptr);

  // Parses _sJsonText, validates schema and hierarchy integrity atomically, and populates _rRegistry.
  // On failure, leaves _rRegistry unmodified and writes a diagnostic to _pOutError.
  [[nodiscard]] static bool DeserializeFromJsonString(
      std::string_view _sJsonText,
      ecs::CRegistry& _rRegistry,
      const SSceneDeserializeOptions& _oOptions = {},
      SSceneDeserializeResult* _pOutResult = nullptr,
      std::string* _pOutError = nullptr);

  // Loads a JSON scene file from _sFilePath and deserializes it into _rRegistry.
  // On failure, leaves _rRegistry unmodified and writes a diagnostic to _pOutError.
  [[nodiscard]] static bool LoadFromFile(
      std::string_view _sFilePath,
      ecs::CRegistry& _rRegistry,
      const SSceneDeserializeOptions& _oOptions = {},
      SSceneDeserializeResult* _pOutResult = nullptr,
      std::string* _pOutError = nullptr);
};

} // namespace scene
