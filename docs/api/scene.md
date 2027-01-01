# API del módulo `scene` (Auto-generado)

> **NO editar a mano.** Regenerar con `python scripts/generate_api_index.py`.

## `include/scene/AudioComponents.h`
- `scene` `struct AudioSource`
  - `AudioClipHandle m_hClip = AudioClipHandle::Invalid();`
  - `AudioSourceHandle m_hRuntimeSource = AudioSourceHandle::Invalid();`
  - `AssetId m_uClipAssetId = kInvalidAssetId;`
  - `float m_fVolume = 1.0f;`
  - `float m_fPitch = 1.0f;`
  - `float m_fMinDistance = 1.0f;`
  - `float m_fMaxDistance = 50.0f;`
  - `bool m_bLooping = false;`
  - `bool m_bSpatialized = true;`
  - `bool m_bPlayOnAwake = false;`
- `scene` `struct AudioListener`
  - `float m_fMasterVolume = 1.0f;`
  - `bool m_bActive = true;`

## `include/scene/Light.h`
- `scene` `enum class ELightType : uint8_t`
  - `Directional, Point`
- `scene` `struct Light`
  - `core::math::Vec3 m_v3Color = core::math::Vec3::One();`
  - `float m_fIntensity = 3.0f;`
  - `float m_fRange = 10.0f;`
  - `ELightType m_eType = ELightType::Point;`
  - `bool m_bEnabled = true;`
  - `bool m_bCastShadows = false;`
  - `uint8_t m_uPadding = 0u;`
  - `[[nodiscard]] static constexpr Light MakeDirectional(const core::math::Vec3& _v3Color = core::math::Vec3(1.0f, 0.98f, 0.94f), float _fIntensity = 3.2f, bool _bCastShadows = false) noexcept;`
  - `[[nodiscard]] static constexpr Light MakePoint(const core::math::Vec3& _v3Color = core::math::Vec3::One(), float _fIntensity = 12.0f, float _fRange = 10.0f, bool _bCastShadows = false) noexcept;`

## `include/scene/MeshRenderer.h`
- `scene` `struct MeshRenderer`
  - `MeshHandle m_hMesh = MeshHandle::Invalid();`
  - `MaterialHandle m_hMaterial = MaterialHandle::Invalid();`
  - `uint32_t m_uLayerMask = 0xFFFFFFFFu;`
  - `bool m_bVisible = true;`
  - `bool m_bCastShadows = true;`
  - `bool m_bReceiveShadows = true;`

## `include/scene/ParticleEmitter.h`
- `scene` `inline constexpr const char* kParticleAssetExtension = ".psy";`
- `scene` `struct ParticleEmitter`
  - `ParticleEmitterHandle m_hRuntimeEmitter = ParticleEmitterHandle::Invalid();`
  - `ParticleEffectHandle m_hEffectAsset = ParticleEffectHandle::Invalid();`
  - `AssetId m_uPsyAssetId = kInvalidAssetId;`
  - `float m_fEmissionRateScale = 1.0f;`
  - `bool m_bPlaying = true;`
  - `bool m_bLooping = true;`

## `include/scene/RigidBody.h`
- `scene` `struct RigidBody`
  - `PhysicsBodyHandle m_hBody = PhysicsBodyHandle::Invalid();`
  - `bool m_bSyncToTransform = true;`
  - `bool m_bSyncFromTransform = false;`
  - `bool m_bInterpolate = false;`
  - `uint8_t m_uReserved = 0u;`

## `include/scene/SceneComponents.h`
- `scene` `void RegisterSceneComponents(ecs::CRegistry& _rRegistry);`

## `include/scene/SceneHandles.h`
- `scene` `using AssetId = uint64_t;`
- `scene` `inline constexpr AssetId kInvalidAssetId = 0ull;`
- `scene` `struct MeshTag`
- `scene` `struct MaterialTag`
- `scene` `struct TextureTag`
- `scene` `struct PhysicsBodyTag`
- `scene` `struct ParticleEmitterTag`
- `scene` `struct ParticleEffectTag`
- `scene` `struct AudioClipTag`
- `scene` `struct AudioSourceTag`
- `scene` `struct SkeletonTag`
- `scene` `struct AnimationClipTag`
- `scene` `using MeshHandle = core::containers::Handle<MeshTag>;`
- `scene` `using MaterialHandle = core::containers::Handle<MaterialTag>;`
- `scene` `using TextureHandle = core::containers::Handle<TextureTag>;`
- `scene` `using PhysicsBodyHandle = core::containers::Handle<PhysicsBodyTag>;`
- `scene` `using ParticleEmitterHandle = core::containers::Handle<ParticleEmitterTag>;`
- `scene` `using ParticleEffectHandle = core::containers::Handle<ParticleEffectTag>;`
- `scene` `using AudioClipHandle = core::containers::Handle<AudioClipTag>;`
- `scene` `using AudioSourceHandle = core::containers::Handle<AudioSourceTag>;`
- `scene` `using SkeletonHandle = core::containers::Handle<SkeletonTag>;`
- `scene` `using AnimationClipHandle = core::containers::Handle<AnimationClipTag>;`

## `include/scene/SceneSerializer.h`
- `scene` `inline constexpr uint32_t kSceneSchemaVersion = 1u;`
- `scene` `inline constexpr std::string_view kSceneFileExtension = ".scene";`
- `scene` `struct SSceneSerializeOptions`
  - `const assets::CAssetManager* m_pAssetManager = nullptr;`
  - `const std::unordered_map<AssetId, std::string>* m_pAssetPathOverrides = nullptr;`
  - `std::string_view m_sSceneName;`
  - `bool m_bPrettyPrint = true;`
- `scene` `struct SSceneDeserializeOptions`
  - `assets::CAssetManager* m_pAssetManager = nullptr;`
  - `bool m_bLoadReferencedAssets = true;`
  - `bool m_bFailOnMissingAssets = false;`
  - `bool m_bClearRegistryBeforeLoad = true;`
  - `bool m_bUpdateWorldTransforms = true;`
  - `bool m_bPreserveRuntimeHandles = false;`
- `scene` `struct SSceneDeserializeResult`
  - `std::string m_sSceneName;`
  - `uint32_t m_uSchemaVersion = 0u;`
  - `uint32_t m_uEntityCount = 0u;`
  - `std::vector<ecs::Entity> m_vctCreatedEntities;`
  - `std::unordered_map<AssetId, std::string> m_dctResolvedAssetPaths;`
  - `void Reset() noexcept;`
- `scene` `class CSceneSerializer`
  - `[[nodiscard]] static bool SerializeToJsonString(const ecs::CRegistry& _rRegistry, std::string& _rOutJsonText, const SSceneSerializeOptions& _oOptions =;`
  - `, std::string* _pOutError = nullptr);`
  - `[[nodiscard]] static bool SaveToFile(std::string_view _sFilePath, const ecs::CRegistry& _rRegistry, const SSceneSerializeOptions& _oOptions =;`
  - `, std::string* _pOutError = nullptr);`
  - `[[nodiscard]] static bool DeserializeFromJsonString(std::string_view _sJsonText, ecs::CRegistry& _rRegistry, const SSceneDeserializeOptions& _oOptions =;`
  - `, SSceneDeserializeResult* _pOutResult = nullptr, std::string* _pOutError = nullptr);`
  - `[[nodiscard]] static bool LoadFromFile(std::string_view _sFilePath, ecs::CRegistry& _rRegistry, const SSceneDeserializeOptions& _oOptions =;`
  - `, SSceneDeserializeResult* _pOutResult = nullptr, std::string* _pOutError = nullptr);`

## `include/scene/SkinnedMeshRenderer.h`
- `scene` `inline constexpr uint32_t kInvalidSkinningPaletteOffset = 0xFFFFFFFFu;`
- `scene` `struct SkinnedMeshRenderer`
  - `MeshHandle m_hMesh = MeshHandle::Invalid();`
  - `MaterialHandle m_hMaterial = MaterialHandle::Invalid();`
  - `SkeletonHandle m_hSkeleton = SkeletonHandle::Invalid();`
  - `AnimationClipHandle m_hClip = AnimationClipHandle::Invalid();`
  - `float m_fPlaybackTime = 0.0f;`
  - `float m_fPlaybackSpeed = 1.0f;`
  - `uint32_t m_uLayerMask = 0xFFFFFFFFu;`
  - `uint32_t m_uPaletteOffset = kInvalidSkinningPaletteOffset;`
  - `uint32_t m_uJointCount = 0u;`
  - `bool m_bPlaying = true;`
  - `bool m_bLoop = true;`
  - `bool m_bVisible = true;`
  - `bool m_bCastShadows = true;`
  - `bool m_bReceiveShadows = true;`
  - `uint8_t m_auPad[3];`
  - `[[nodiscard]] constexpr bool HasValidPaletteSlice() const noexcept;`

## `include/scene/Transform.h`
- `scene` `enum class ETransformDirtyFlags : uint8_t`
  - `None, Local, World, All`
- `scene` `[[nodiscard]] constexpr uint8_t ToDirtyMask(ETransformDirtyFlags _eFlags) noexcept;`
- `scene` `[[nodiscard]] constexpr ETransformDirtyFlags operator|(ETransformDirtyFlags _eLhs, ETransformDirtyFlags _eRhs) noexcept;`
- `scene` `[[nodiscard]] constexpr ETransformDirtyFlags operator&(ETransformDirtyFlags _eLhs, ETransformDirtyFlags _eRhs) noexcept;`
- `scene` `[[nodiscard]] constexpr ETransformDirtyFlags operator~(ETransformDirtyFlags _eFlags) noexcept;`
- `scene` `[[nodiscard]] constexpr uint8_t operator|(uint8_t _uMask, ETransformDirtyFlags _eFlag) noexcept;`
- `scene` `[[nodiscard]] constexpr uint8_t operator&(uint8_t _uMask, ETransformDirtyFlags _eFlag) noexcept;`
- `scene` `constexpr uint8_t& operator|=(uint8_t& _ruMask, ETransformDirtyFlags _eFlag) noexcept;`
- `scene` `constexpr uint8_t& operator&=(uint8_t& _ruMask, ETransformDirtyFlags _eFlag) noexcept;`
- `scene` `struct alignas(16) Transform`
  - `core::math::Quat m_qLocalRotation = core::math::Quat::Identity();`
  - `core::math::Vec3 m_v3LocalPosition = core::math::Vec3::Zero();`
  - `core::math::Vec3 m_v3LocalScale = core::math::Vec3::One();`
  - `ecs::Entity m_hParent = ecs::Entity::Invalid();`
  - `ecs::Entity m_hFirstChild = ecs::Entity::Invalid();`
  - `ecs::Entity m_hNextSibling = ecs::Entity::Invalid();`
  - `ecs::Entity m_hPrevSibling = ecs::Entity::Invalid();`
  - `uint32_t m_uReserved0 = 0u;`
  - `uint16_t m_uDepth = 0u;`
  - `uint8_t m_uDirtyFlags = ToDirtyMask(ETransformDirtyFlags::All);`
  - `uint8_t m_uReserved1 = 0u;`
  - `core::math::Mat4 m_m4LocalMatrix = core::math::Mat4::Identity();`
  - `core::math::Mat4 m_m4WorldMatrix = core::math::Mat4::Identity();`
  - `[[nodiscard]] constexpr bool IsLocalDirty() const noexcept;`
  - `[[nodiscard]] constexpr bool IsWorldDirty() const noexcept;`
  - `[[nodiscard]] constexpr bool IsDirty() const noexcept;`
  - `[[nodiscard]] constexpr bool HasParent() const noexcept;`
  - `[[nodiscard]] constexpr bool HasChildren() const noexcept;`
  - `[[nodiscard]] core::math::Vec3 WorldPosition() const noexcept;`
  - `[[nodiscard]] core::math::Vec3 WorldRight() const noexcept;`
  - `[[nodiscard]] core::math::Vec3 WorldUp() const noexcept;`
  - `[[nodiscard]] core::math::Vec3 WorldForward() const noexcept;`
- `scene` `class CTransformHierarchy`
  - `static constexpr uint32_t kDefaultMaxDepth = 64u;`
  - `static constexpr uint32_t kDefaultParallelBatchSize = 64u;`
  - `CTransformHierarchy() noexcept = default;`
  - `~CTransformHierarchy() noexcept = default;`
  - `CTransformHierarchy(const CTransformHierarchy&) = delete;`
  - `CTransformHierarchy& operator=(const CTransformHierarchy&) = delete;`
  - `CTransformHierarchy(CTransformHierarchy&& _oOther) noexcept = default;`
  - `CTransformHierarchy& operator=(CTransformHierarchy&& _oOther) noexcept = default;`
  - `static void SetLocalPosition(Transform& _rTransform, const core::math::Vec3& _v3Position) noexcept;`
  - `static bool SetLocalPosition(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const core::math::Vec3& _v3Position) noexcept;`
  - `static void SetLocalRotation(Transform& _rTransform, const core::math::Quat& _qRotation) noexcept;`
  - `static bool SetLocalRotation(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const core::math::Quat& _qRotation) noexcept;`
  - `static void SetLocalScale(Transform& _rTransform, const core::math::Vec3& _v3Scale) noexcept;`
  - `static bool SetLocalScale(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const core::math::Vec3& _v3Scale) noexcept;`
  - `static void SetLocalTRS(Transform& _rTransform, const core::math::Vec3& _v3Position, const core::math::Quat& _qRotation, const core::math::Vec3& _v3Scale) noexcept;`
  - `static bool SetLocalTRS(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const core::math::Vec3& _v3Position, const core::math::Quat& _qRotation, const core::math::Vec3& _v3Scale) noexcept;`
  - `static void TranslateLocal(Transform& _rTransform, const core::math::Vec3& _v3Delta) noexcept;`
  - `static bool TranslateLocal(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const core::math::Vec3& _v3Delta) noexcept;`
  - `static void RotateLocal(Transform& _rTransform, const core::math::Quat& _qDeltaRotation) noexcept;`
  - `static bool RotateLocal(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const core::math::Quat& _qDeltaRotation) noexcept;`
  - `static void MarkDirty(Transform& _rTransform, ETransformDirtyFlags _eFlags = ETransformDirtyFlags::All) noexcept;`
  - `static bool MarkDirty(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, ETransformDirtyFlags _eFlags = ETransformDirtyFlags::All) noexcept;`
  - `static bool SetParent(ecs::CRegistry& _rRegistry, ecs::Entity _hChild, ecs::Entity _hNewParent, bool _bKeepWorldPosition = false) noexcept;`
  - `static bool DetachFromParent(ecs::CRegistry& _rRegistry, ecs::Entity _hChild, bool _bKeepWorldPosition = false) noexcept;`
  - `// ... (+8 miembros públicos más)`
- `scene` `using TransformHierarchy = CTransformHierarchy;`
