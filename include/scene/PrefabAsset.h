#pragma once

#include "assets/AssetLoader.h"
#include "assets/AssetTypes.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/CommandBuffer.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "physics/PhysicsBody.h"
#include "psy/ParticleSystemComponent.h"
#include "scene/AudioComponents.h"
#include "scene/Light.h"
#include "scene/MeshRenderer.h"
#include "scene/ParticleEmitter.h"
#include "scene/RigidBody.h"
#include "scene/SceneHandles.h"
#include "scene/SkinnedMeshRenderer.h"
#include "scene/Transform.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace physics
{
class CPhysicsWorld;
} // namespace physics

namespace scene
{

inline constexpr uint32_t kPrefabSchemaVersion = 1u;
inline constexpr std::string_view kPrefabFileExtension = ".prefab";
inline constexpr int32_t kInvalidPrefabNodeIndex = -1;
inline constexpr uint32_t kMaxPrefabNodeNameLength = 64u;

// Bitmask describing which built-in components are present on an SPrefabNode template.
enum class EPrefabComponentMask : uint32_t
{
  None = 0u,
  EntityName = 1u << 0u,
  Transform = 1u << 1u,
  MeshRenderer = 1u << 2u,
  SkinnedMeshRenderer = 1u << 3u,
  Light = 1u << 4u,
  RigidBody = 1u << 5u,
  ParticleEmitter = 1u << 6u,
  PsyParticleSystem = 1u << 7u,
  AudioSource = 1u << 8u,
  AudioListener = 1u << 9u
};

[[nodiscard]] constexpr uint32_t ToPrefabMask(EPrefabComponentMask _eFlag) noexcept
{
  return static_cast<uint32_t>(_eFlag);
}

// Type-erased trivially-copyable reflected custom component payload stored in a prefab node,
// including intra-prefab Entity field remapping records (zero RTTI).
struct SPrefabEntityFieldRemap
{
  uint32_t m_uByteOffset = 0u;
  int32_t m_iTargetNodeIndex = kInvalidPrefabNodeIndex;
};

struct SPrefabCustomComponentBlob
{
  std::string m_sComponentName{};
  std::vector<uint8_t> m_vctRawBytes{};
  std::vector<SPrefabEntityFieldRemap> m_vctEntityRemaps{};
};

// Pre-decoded template node inside a CPrefabAsset (topologically sorted so parent index < node index).
// Zero JSON parsing occurs during runtime instantiation.
struct SPrefabNode
{
  char m_acName[kMaxPrefabNodeNameLength]{};
  int32_t m_iParentNodeIndex = kInvalidPrefabNodeIndex;
  uint32_t m_uComponentMask = 0u;

  // Local TRS template.
  core::math::Vec3 m_v3LocalPosition = core::math::Vec3::Zero();
  core::math::Quat m_qLocalRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3LocalScale = core::math::Vec3::One();

  // Static & skinned mesh renderer templates + asset references.
  MeshRenderer m_oMeshRenderer{};
  std::string m_sMeshPath{};
  AssetId m_uMeshAssetId = kInvalidAssetId;
  std::string m_sMaterialPath{};
  AssetId m_uMaterialAssetId = kInvalidAssetId;

  SkinnedMeshRenderer m_oSkinnedMeshRenderer{};
  std::string m_sSkeletonPath{};
  AssetId m_uSkeletonAssetId = kInvalidAssetId;
  std::string m_sAnimationClipPath{};
  AssetId m_uAnimationClipAssetId = kInvalidAssetId;

  // Lighting template.
  Light m_oLight{};

  // Physics RigidBody component + full CPhysicsWorld body creation template.
  RigidBody m_oRigidBody{};
  physics::SPhysicsBodyDesc m_oPhysicsBodyDesc{};
  std::vector<core::math::Vec3> m_vctConvexHullVertices{};

  // Legacy F1 ParticleEmitter + F6 PSY ParticleSystemComponent template.
  ParticleEmitter m_oParticleEmitter{};
  psy::ParticleSystemComponent m_oPsyComponent{};
  std::string m_sPsyPath{};
  AssetId m_uPsyAssetId = kInvalidAssetId;

  // Spatial Audio templates.
  AudioSource m_oAudioSource{};
  std::string m_sAudioClipPath{};
  AudioListener m_oAudioListener{};

  // Optional custom reflected POD components registered by gameplay code.
  std::vector<SPrefabCustomComponentBlob> m_vctCustomComponents{};

  [[nodiscard]] constexpr bool HasComponent(EPrefabComponentMask _eFlag) const noexcept
  {
    return (m_uComponentMask & ToPrefabMask(_eFlag)) != 0u;
  }
};

// Runtime spawn override parameters when instantiating a CPrefabAsset.
struct SPrefabSpawnDesc
{
  ecs::Entity m_hParent = ecs::Entity::Invalid();
  core::math::Vec3 m_v3RootPosition = core::math::Vec3::Zero();
  core::math::Quat m_qRootRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3RootScale = core::math::Vec3::One();
  bool m_bOverrideRootPosition = false;
  bool m_bOverrideRootRotation = false;
  bool m_bOverrideRootScale = false;
  bool m_bUpdateWorldTransforms = true;
};

// Output mapping produced by immediate prefab instantiation (or finalized deferred spawn).
struct SPrefabSpawnResult
{
  ecs::Entity m_hRootEntity = ecs::Entity::Invalid();
  std::vector<ecs::Entity> m_vctSpawnedEntities{};
  std::vector<PhysicsBodyHandle> m_vctCreatedPhysicsBodies{};

  void Reset() noexcept
  {
    m_hRootEntity = ecs::Entity::Invalid();
    m_vctSpawnedEntities.clear();
    m_vctCreatedPhysicsBodies.clear();
  }
};

// Pending linkage record produced by CPrefabAsset::SpawnDeferred() into an ecs::CCommandBuffer.
// Call CPrefabAsset::FinalizeDeferredSpawn() immediately after _rCmdBuffer.Flush(_rRegistry)
// to wire CTransformHierarchy parent/child links, custom Entity field remaps, and PhysicsWorld bodies.
struct SPrefabDeferredSpawnTicket
{
  const class CPrefabAsset* m_pPrefab = nullptr;
  ecs::Entity m_hExternalParent = ecs::Entity::Invalid();
  std::vector<ecs::DeferredEntity> m_vctDeferredNodes{};
  bool m_bUpdateWorldTransforms = true;
};

// Options when capturing a live ECS sub-hierarchy into a CPrefabAsset.
struct SPrefabCaptureOptions
{
  const assets::CAssetManager* m_pAssetManager = nullptr;
  const physics::CPhysicsWorld* m_pPhysicsWorld = nullptr;
  std::string_view m_sPrefabName{};
  bool m_bResetRootPositionToOrigin = false;
};

// Hierarchical ECS Prefab Asset (.prefab, F7-03a) integrated into assets::CAssetManager.
//
// Invariants:
// - Fast Zero-JSON Runtime Instantiation: Nodes are pre-decoded and topologically ordered at load time.
// - Complete Subsystem Coverage: Preserves and remaps Transform hierarchies, MeshRenderer,
//   SkinnedMeshRenderer, Light, RigidBody (+ CPhysicsWorld bodies), ParticleEmitter,
//   psy::ParticleSystemComponent, AudioSource, AudioListener, and reflected custom POD components.
// - Deferred CommandBuffer Spawning: SpawnDeferred() enqueues all entity/component creations into an
//   ecs::CCommandBuffer without mutating ecs::CRegistry mid-phase, while FinalizeDeferredSpawn()
//   deterministically wires remapped Entity references and physics bodies right after Flush().
class CPrefabAsset
{
public:
  CPrefabAsset() = default;
  ~CPrefabAsset() noexcept = default;

  CPrefabAsset(const CPrefabAsset&) = default;
  CPrefabAsset& operator=(const CPrefabAsset&) = default;

  CPrefabAsset(CPrefabAsset&&) noexcept = default;
  CPrefabAsset& operator=(CPrefabAsset&&) noexcept = default;

  uint32_t m_uSchemaVersion = kPrefabSchemaVersion;
  std::string m_sPrefabName{};
  std::vector<SPrefabNode> m_vctNodes{};

  void Clear() noexcept;

  [[nodiscard]] bool IsEmpty() const noexcept
  {
    return m_vctNodes.empty();
  }

  [[nodiscard]] uint32_t NodeCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctNodes.size());
  }

  // Validates topological parent ordering (0 == root, parentIndex < nodeIndex) and finite TRS floats.
  [[nodiscard]] bool Validate(std::string* _pOutError = nullptr) const;

  // Resolves and caches MeshHandle / MaterialHandle / SkeletonHandle / AnimationClipHandle /
  // ParticleSystemAssetHandle / AudioClipHandle references against _rAssetManager.
  bool ResolveAssetHandles(
      assets::CAssetManager& _rAssetManager,
      bool _bLoadMissing = true,
      bool _bFailOnMissing = false,
      std::string* _pOutError = nullptr);

  // Immediate instantiation onto _rRegistry (used by Editor drag-and-drop, scene setup, and tests).
  [[nodiscard]] ecs::Entity SpawnImmediate(
      ecs::CRegistry& _rRegistry,
      const SPrefabSpawnDesc& _roSpawnDesc = {},
      assets::CAssetManager* _pAssetManager = nullptr,
      physics::CPhysicsWorld* _pPhysicsWorld = nullptr,
      SPrefabSpawnResult* _pOutResult = nullptr) const;

  // Deferred runtime instantiation via ecs::CCommandBuffer (safe inside gameplay/worker update phases).
  [[nodiscard]] bool SpawnDeferred(
      ecs::CCommandBuffer& _rCmdBuffer,
      SPrefabDeferredSpawnTicket& _rOutTicket,
      const SPrefabSpawnDesc& _roSpawnDesc = {}) const;

  // Finalizes Transform parent/child links, custom Entity field remaps, and optional CPhysicsWorld
  // body creation after the CCommandBuffer used in SpawnDeferred() has been flushed into _rRegistry.
  static bool FinalizeDeferredSpawn(
      ecs::CRegistry& _rRegistry,
      const ecs::CCommandBuffer& _roFlushedCmdBuffer,
      const SPrefabDeferredSpawnTicket& _roTicket,
      physics::CPhysicsWorld* _pPhysicsWorld = nullptr,
      SPrefabSpawnResult* _pOutResult = nullptr);

  // Destroys a previously spawned prefab instance sub-hierarchy and its associated physics bodies cleanly.
  static uint32_t DestroySpawnedHierarchy(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hRootEntity,
      physics::CPhysicsWorld* _pPhysicsWorld = nullptr) noexcept;

  // Captures a live entity and all of its scene::Transform descendants from _rRegistry into _rOutPrefab.
  [[nodiscard]] static bool CaptureFromEntityHierarchy(
      const ecs::CRegistry& _rRegistry,
      ecs::Entity _hRootEntity,
      CPrefabAsset& _rOutPrefab,
      const SPrefabCaptureOptions& _roOptions = {},
      std::string* _pOutError = nullptr);
};

// CAssetManager loader and JSON serializer for .prefab assets (privately backed by nlohmann::json).
class CPrefabLoader final : public assets::IAssetLoader<CPrefabAsset>
{
public:
  CPrefabLoader() noexcept = default;
  ~CPrefabLoader() noexcept override = default;

  [[nodiscard]] bool Load(const assets::AssetLoadContext& _rContext, CPrefabAsset& _rOutPrefab) override;
  [[nodiscard]] bool FinalizeUpload(const assets::AssetLoadContext& _rContext, CPrefabAsset& _rPrefab) override;
  void Unload(CPrefabAsset& _rPrefab) noexcept override;

  [[nodiscard]] static bool LoadFromFile(
      std::string_view _svFilePath,
      CPrefabAsset& _rOutPrefab,
      assets::CAssetManager* _pAssetManager = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadFromJsonString(
      std::string_view _svJsonText,
      CPrefabAsset& _rOutPrefab,
      assets::CAssetManager* _pAssetManager = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SerializeToJsonString(
      const CPrefabAsset& _roPrefab,
      std::string& _rsOutJsonText,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SaveToFile(
      std::string_view _svFilePath,
      const CPrefabAsset& _roPrefab,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);
};

} // namespace scene

ASSETS_BIND_HANDLE_TAG(scene::CPrefabAsset, scene::PrefabTag)
