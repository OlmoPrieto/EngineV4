# EngineV4 — API Index (Auto-generado)

> **NO editar a mano.** Regenerar con `python scripts/generate_api_index.py`.
> **Uso obligatorio para agentes:** lee este índice primero y abre **SOLO los 1–2 archivos `docs/api/<modulo>.md`** estrictamente relevantes para tu tarea.
> Headers indexados: **174** en **15** módulos.

## `assets` — ver `docs/api/assets.md` (24 headers)
- `include/assets/AnimationClip.h` — EAnimationInterpolation, VectorTrack, QuatTrack, AnimationChannel, AnimationClip
- `include/assets/AnimationImporter.h` — SkeletalImportResult, ISkeletalImporter
- `include/assets/AssetCodecRegistry.h` — SBinaryCodecDesc, IBinaryAssetCodec, TBinaryAssetCodec, CAssetCodecRegistry, ReadAssetContextAlignedBytes()
- `include/assets/AssetLoader.h` — AssetLoadContext, IAssetLoader
- `include/assets/AssetManager.h` — AssetUploadCallback, CAssetManager, AssetManager, DestroyStorageFn(), UnloadRawFn(), UnloadAllFn(), LoadedCountFn(), IsRawLoadedFn(), DestroyPayloadFn(), ApplyUploadFn(), ... (+20)
- `include/assets/AssetTypes.h` — AssetID, AssetId, inline constexpr AssetID kInvalidAss, inline constexpr AssetId kInvalidAss, AssetTypeId, inline constexpr AssetTypeId kInvali, inline constexpr std::string_view kE, inline constexpr std::string_view kD, EAssetLoadStatus, EAssetState, ... (+11)
- `include/assets/BinaryContainer.h` — BinaryAssetTypeId, inline constexpr BinaryAssetTypeId k, MakeFourCC(), HashBinaryAssetTypeId(), inline constexpr uint16_t kAssetBina, inline constexpr uint32_t kDefaultBi, inline constexpr uint32_t kSimdBinar, inline constexpr uint32_t kMaxBinary, inline constexpr uint16_t kMaxBinary, EPlatformTag, ... (+13)
- `include/assets/BinaryStream.h` — inline constexpr uint32_t kMaxBinary, EBinaryError, BinaryErrorToString(), CBinaryWriter, CBinaryReader
- `include/assets/codecs/GeometryAnimCodecs.h` — inline constexpr uint32_t kMeshBinar, inline constexpr uint32_t kSkeletonB, inline constexpr uint32_t kAnimation, inline constexpr std::string_view kC, CMeshBinaryCodec, CMeshBinaryLoader, CSkeletonBinaryCodec, CSkeletonBinaryLoader, CAnimationBinaryCodec, CAnimationBinaryLoader, ... (+2)
- `include/assets/codecs/PlatformBinaryCodecs.h` — inline constexpr uint32_t kTextureBi, inline constexpr uint32_t kShaderBin, inline constexpr uint32_t kTextureMi, inline constexpr uint32_t kShaderByt, inline constexpr std::string_view kC, STextureBinaryMipRecord, CTextureBinaryCodec, CTextureBinaryLoader, EShaderBinaryStage, EShaderBinaryEncoding, ... (+8)
- `include/assets/codecs/SceneMaterialPsyCodecs.h` — inline constexpr uint32_t kMaterialB, inline constexpr uint32_t kPsyBinary, inline constexpr uint32_t kSceneBina, inline constexpr uint32_t kPrefabBin, inline constexpr std::string_view kC, CMaterialBinaryCodec, CMaterialBinaryLoader, CPsyBinaryCodec, CPsyBinaryLoader, CPrefabBinaryCodec, ... (+7)
- `include/assets/codecs/UiAudioConfigCodecs.h` — inline constexpr uint32_t kUiFontBin, inline constexpr uint32_t kAudioBina, inline constexpr uint32_t kGameManif, inline constexpr uint32_t kInputBind, inline constexpr std::string_view kC, CUiFontBinaryCodec, CUiFontBinaryLoader, SAudioBinaryMeta, CAudioBinaryCodec, CAudioBinaryLoader, ... (+6)
- `include/assets/FbxAnimationImporter.h` — CFbxAnimationImporter
- `include/assets/FbxMeshImporter.h` — CFbxMeshImporter
- `include/assets/GltfAnimationImporter.h` — CGltfAnimationImporter
- `include/assets/GltfMeshImporter.h` — CGltfMeshImporter
- `include/assets/MaterialAsset.h` — inline constexpr uint32_t kInvalidBi, inline constexpr uint32_t kMaterialS, EMaterialAlphaMode, AlphaModeToString(), TryParseAlphaMode(), MaterialTextureSlot, MaterialAsset
- `include/assets/MaterialLoader.h` — CMaterialLoader
- `include/assets/MeshAsset.h` — inline constexpr uint32_t kMaxVertex, MeshVertex, MeshSkinData, SkinnedMeshVertex, MeshSubmesh, MeshAsset
- `include/assets/MeshImporter.h` — IMeshImporter
- `include/assets/ObjMeshImporter.h` — CObjMeshImporter
- `include/assets/SkeletonAsset.h` — inline constexpr int32_t kInvalidJoi, inline constexpr uint32_t kMaxSkinni, JointTransform, SkeletonAsset
- `include/assets/TextureAsset.h` — ETextureColorSpace, ETexturePixelFormat, IsCompressedPixelFormat(), GetPixelFormatBlockWidth(), GetPixelFormatBlockHeight(), GetPixelFormatBlockBytes(), CalculateMipByteSize(), TextureMipLevel, TextureAsset
- `include/assets/TextureLoader.h` — CTextureLoader

## `audio` — ver `docs/api/audio.md` (4 headers)
- `include/audio/AudioEcsSystem.h` — SAudioEcsSystemConfig, SAudioEcsTickStats, CAudioEcsSystem
- `include/audio/AudioTypes.h` — EAudioBus, AudioBusToString(), TryParseAudioBus(), EAudioAttenuationModel, EAudioSeekOrigin, EAudioClipFormat, inline constexpr size_t kDefaultAudi, IAudioDataSource, IAudioStreamResolver, AudioClipAsset, ... (+5)
- `include/audio/IAudioBackend.h` — AudioClipHandle, AudioSourceHandle, AssetId, inline constexpr AssetId kInvalidAss, AudioSourceDesc, IAudioBackend, CNullAudioBackend, NullAudioBackend
- `include/audio/MiniaudioBackend.h` — SMiniaudioBackendConfig, CMiniaudioBackend

## `base` — ver `docs/api/base.md` (2 headers)
- `include/base/maths.h` — CVector2D, CVector2D(), inline CVector2D operator*(const flo, Clamp(), Remap(), InitializeRandom(), GetRandomEngine(), GetRandom(), Lerp(), HermiteInterpolation()
- `include/base/network_serialization.h` — SNetStream, InitNetStream(), WriteUint8(), WriteUint16(), WriteUint32(), WriteFloat32(), WriteUint64(), ReadUint8(), ReadUint16(), ReadUint32(), ... (+2)

## `cooker` — ver `docs/api/cooker.md` (5 headers)
- `include/cooker/CookCacheManifest.h` — inline constexpr uint32_t kCookCache, SCookDependencyRecord, SCookCacheRecord, SCookUpToDateQuery, CCookCacheManifest
- `include/cooker/CookerPipeline.h` — IPakPackagerHook, CCookerRegistry, RegisterBuiltInGenericCookers(), VerifyCookedContainerBytes(), CCookerPipeline
- `include/cooker/CookerTypes.h` — inline constexpr uint32_t kCookerToo, inline constexpr std::string_view kD, inline constexpr std::string_view kG, inline constexpr std::string_view kT, ECookDomain, ECookItemStatus, ECookSeverity, SCookDiagnostic, SCookSourceRoot, SCookerCliOptions, ... (+5)
- `include/cooker/IAssetCooker.h` — SCookOutputArtifact, SCookJobContext, IGenericAssetCooker, IPlatformCookerTarget
- `include/cooker/targets/OpenPlatformTargets.h` — ETextureCompressionQuality, SPlatformTextureCookConfig, SPlatformShaderCookConfig, CompressTextureAssetForPlatform(), CompileVulkanGlslStageToSpirV(), CompileMetalMslToStageBlob(), COpenPlatformCookerTargetBase, CPcVulkanCookerTarget, CAndroidVulkanCookerTarget, CQuestVulkanCookerTarget, ... (+2)

## `core` — ver `docs/api/core.md` (14 headers)
- `include/core/config/ShippingConfig.h` — inline constexpr bool kIsShippingBui, inline constexpr bool kEnableEditor , inline constexpr bool kEnableImGui =, inline constexpr bool kEnablePie = (, inline constexpr bool kEnableHotRelo, inline constexpr bool kEnableDebugRe, inline constexpr bool kEnableSourceA, inline constexpr bool kEnablePakOnly, inline constexpr bool kEnableUserSet
- `include/core/containers/EventQueue.h` — CEventQueue
- `include/core/containers/Handle.h` — inline constexpr uint32_t kHandleInd, inline constexpr uint32_t kHandleGen, inline constexpr uint32_t kMaxHandle, inline constexpr uint16_t kInvalidHa, inline constexpr uint16_t kMinValidH, inline constexpr uint16_t kMaxHandle, inline constexpr uint32_t kInvalidPa, inline constexpr uint32_t kInvalidSp, PackHandle(), UnpackHandleIndex(), ... (+6)
- `include/core/containers/ResourcePool.h` — CResourcePool
- `include/core/jobs/JobSystem.h` — constexpr size_t kCacheLineSize = 64, JobFunc, RangeFunc, SJobCounter, SJob, SWorkerMetrics, SJobSystemMetrics, CJobQueue, CJobSystem
- `include/core/math/AABB.h` — AABB, NearlyEqual()
- `include/core/math/Frustum.h` — EFrustumPlane, Frustum
- `include/core/math/Mat4.h` — Mat4, NearlyEqual()
- `include/core/math/MathCommon.h` — inline constexpr float kPi = 3.14159, inline constexpr float kTwoPi = 6.28, inline constexpr float kHalfPi = 1.5, inline constexpr float kInvPi = 0.31, inline constexpr float kDegToRad = k, inline constexpr float kRadToDeg = 1, inline constexpr float kEpsilon = 1., inline constexpr float kNormalizeEps, Radians(), Degrees(), ... (+6)
- `include/core/math/Plane.h` — Plane, Normalize(), NearlyEqual()
- `include/core/math/Quat.h` — Quat, [[nodiscard]] Quat operator*(float _, NearlyEqual(), Dot(), Length(), LengthSquared(), Normalize(), Lerp(), Nlerp(), Slerp()
- `include/core/math/Vec2.h` — Vec2, [[nodiscard]] Vec2 operator*(float _, NearlyEqual(), Dot(), Length(), LengthSquared(), Normalize(), Distance(), DistanceSquared(), Lerp(), ... (+3)
- `include/core/math/Vec3.h` — Vec3, [[nodiscard]] Vec3 operator*(float _, NearlyEqual(), Dot(), Cross(), Length(), LengthSquared(), Normalize(), Distance(), DistanceSquared(), ... (+4)
- `include/core/math/Vec4.h` — Vec4, [[nodiscard]] Vec4 operator*(float _, NearlyEqual(), Dot(), Length(), LengthSquared(), Normalize(), Distance(), DistanceSquared(), Lerp(), ... (+3)

## `ecs` — ver `docs/api/ecs.md` (6 headers)
- `include/ecs/CommandBuffer.h` — CCommandBuffer, CommandBuffer
- `include/ecs/ComponentReflection.h` — ComponentTypeId, inline constexpr ComponentTypeId kIn, NextComponentTypeId(), ComponentType, EFieldType, FieldDescriptor, MakeFieldDescriptor(), ComponentDescriptor
- `include/ecs/Entity.h` — EntityTag, Entity, inline constexpr uint32_t kMaxEntiti, inline constexpr uint32_t kInvalidDe, DeferredEntity, hash
- `include/ecs/Registry.h` — CRegistry, Registry
- `include/ecs/SparseSet.h` — inline constexpr uint32_t kInvalidDe, CSparseSet, SparseSetOps, MakeSparseSetOps()
- `include/ecs/View.h` — CView

## `editor` — ver `docs/api/editor.md` (12 headers)
- `include/editor/EditorContext.h` — SEntityName, RegisterEditorComponents(), CEditorState, SHierarchyNode, BuildHierarchyNodes(), FormatEntityLabel(), CreateSceneEntity(), RenameEntity(), DestroyEntityRecursive()
- `include/editor/HierarchyPanel.h` — CHierarchyPanel
- `include/editor/InspectorPanel.h` — CInspectorPanel
- `include/editor/MaterialEditorContext.h` — EMaterialTextureSlotKind, SMaterialCatalogEntry, CMaterialEditorContext
- `include/editor/MaterialEditorPanel.h` — CMaterialEditorPanel
- `include/editor/MetricsPanel.h` — SPassMetric, SPsySetMetric, SPsyFrameMetrics, SFrameMetrics, SMetricsCollectorSources, CollectFrameMetrics(), CMetricsPanel
- `include/editor/ParticleInspectorPanel.h` — SParticleInspectorConfig, SBlackboardParamDescriptor, SParticleDemoPreset, CParticleInspectorPanel
- `include/editor/PieSession.h` — EPieState, SPieSubsystemBindings, SPieGameContext, IPieGameHook, SPieSessionConfig, CPieSession
- `include/editor/ReflectionInspector.h` — GetFieldPtr(), FormatFieldLabel(), IsFieldReadOnly(), FormatFieldValue(), TryReadFieldBool(), TryWriteFieldBool(), TryReadFieldInt32(), TryWriteFieldInt32(), TryReadFieldUInt32(), TryWriteFieldUInt32(), ... (+15)
- `include/editor/TransformGizmo.h` — SGizmoViewportRect, CTransformGizmo
- `include/editor/TransformGizmoContext.h` — EGizmoOperation, EGizmoSpace, SDecomposedTRS, CTransformGizmoState, DecomposeTRS(), BuildGizmoProjectionMatrix(), ComputeEntityWorldMatrix(), ApplyManipulatedWorldMatrix()
- `include/editor/ViewportPicking.h` — SRay, SRaycastHit, IntersectRayAABB(), BuildViewportRay(), ComputeEntityWorldAABB(), PickEntityByRay()

## `game` — ver `docs/api/game.md` (12 headers)
- `include/game/game.h` — CGame
- `include/game/game_manager.h` — CGameManager
- `include/game/game_scene.h` — CGameScene
- `include/game/GameManifest.h` — inline constexpr uint32_t kGameManif, inline constexpr std::string_view kD, HashSceneId(), SGameSceneCatalogEntry, SGameWindowManifest, SGameManifest, CGameManifestLoader
- `include/game/GameStateMachine.h` — EGameStateId, GameStateIdToString(), CPersistentGameStore, SGameRuntimeContext, IGameState, CGameStateMachine
- `include/game/IGameApp.h` — IGameApp, CreateGameAppFn, SGameAppHostConfig, CGameAppHost
- `include/game/inventory_scene.h` — CInventoryScene
- `include/game/network_protocol.h` — EMsgType, EMsgPriority, GetMsgPayload(), constexpr static uint32 s_uPongDxPro, constexpr static uint8 s_uVersion = , SPacketHeader, _GetPacketHeaderSize(), _GetPacketHeaderPadding(), GetPacketHeaderSize(), ReadHeader(), ... (+1)
- `include/game/potions_scene.h` — CPotionsScene
- `include/game/scene.h` — CScene
- `include/game/SceneManager.h` — ESceneLoadPhase, ISceneBinaryLoaderHook, SSceneManagerConfig, SSceneTransitionStats, CSceneManager
- `include/game/ShippingBootstrap.h` — SShippingBootConfig, CShippingRuntimeEnvironment

## `input` — ver `docs/api/input.md` (4 headers)
- `include/input/input_manager.h` — EInputAction, SPointerState, CInputManager
- `include/input/InputSystem.h` — SInputContextDesc, SInputSystemConfig, CInputSystem
- `include/input/InputTypes.h` — ActionId, ContextId, inline constexpr ActionId kInvalidAc, inline constexpr ContextId kInvalidC, inline constexpr uint32_t kMaxGamepa, inline constexpr uint32_t kMaxTouchP, inline constexpr uint32_t kMaxCompos, HashInputIdentifier(), HashActionName(), HashContextName(), ... (+40)
- `include/input/UserSettingsStorage.h` — inline constexpr uint32_t kUserSetti, inline constexpr uint32_t kInputBind, inline constexpr std::string_view kD, inline constexpr std::string_view kI, EUserStoragePlatform, IPlatformUserPathProvider, SUserSettingsSection, CUserSettingsStorage

## `physics` — ver `docs/api/physics.md` (14 headers)
- `include/physics/CapsuleController.h` — SCapsuleControllerConfig, SCapsuleMoveResult, CCapsuleCharacterController
- `include/physics/CollisionLayer.h` — CollisionMask, inline constexpr CollisionMask kColl, ECollisionLayer, CollisionLayer, ToMask(), [[nodiscard]] constexpr CollisionMas, CollisionFilter, ShouldCollide()
- `include/physics/CollisionShapes.h` — EColliderType, ColliderType, SAABB, AABB, SSphere, Sphere, SCapsule, Capsule, SCollisionPrimitive, CollisionPrimitive, ... (+2)
- `include/physics/ContactManifold.h` — inline constexpr uint32_t kMaxManifo, inline constexpr float kContactEpsil, inline constexpr float kDegenerateAx, UnitY(), SContactPoint, ContactPoint, SContactManifold, ContactManifold
- `include/physics/ContactSolver.h` — inline constexpr uint32_t kInvalidSo, inline constexpr uint32_t kInvalidCo, inline constexpr float kDefaultResti, inline constexpr float kDefaultMaxDe, inline constexpr float kDefaultPosit, inline constexpr float kDefaultMaxPo, inline constexpr float kDefaultWarmS, inline constexpr float kEffectiveMas, inline constexpr float kBoxSatFaceAx, MakeBodyPairKey(), ... (+29)
- `include/physics/ConvexHull.h` — inline constexpr uint32_t kMaxConvex, inline constexpr float kConvexVertex, inline constexpr uint32_t kInvalidSu, SConvexTransform, ConvexTransform, SConvexHullView, ConvexHullView, SConvexHull, ConvexHull, STransformedConvexHull, ... (+5)
- `include/physics/DynamicBVH.h` — ProxyId, inline constexpr int32_t kNullNode =, inline constexpr ProxyId kNullProxy , inline constexpr uint32_t kBVHNodeFl, BVHConfig, BVHNode, BVHOverlapPair, BVHRayInput, SBVHRayHit, BVHRayHit, ... (+9)
- `include/physics/EPA.h` — inline constexpr uint32_t kDefaultEP, inline constexpr uint32_t kMaxEPAVer, inline constexpr uint32_t kMaxEPAFac, inline constexpr uint32_t kMaxEPAHor, inline constexpr uint16_t kInvalidEP, inline constexpr float kDefaultEPAAb, inline constexpr float kDefaultEPARe, inline constexpr float kDefaultEPATo, inline constexpr float kDefaultEPADu, inline constexpr float kDefaultEPAMi, ... (+28)
- `include/physics/GJK.h` — inline constexpr uint32_t kMaxSimple, inline constexpr uint32_t kDefaultGJ, inline constexpr float kDefaultGJKIn, inline constexpr float kDefaultGJKRe, inline constexpr float kDefaultGJKDu, SGJKVertex, GJKVertex, SGJKSimplex, GJKSimplex, EGJKStatus, ... (+9)
- `include/physics/Narrowphase.h` — SSegmentClosestResult, SSegmentAABBClosestResult, ClosestPointOnAABB(), ClosestPointOnSegment(), ClosestSegmentSegment(), ClosestSegmentAABB(), DistanceSquaredPointAABB(), DistanceSquaredPointSegment(), TestSphereSphere(), TestSphereAABB(), ... (+8)
- `include/physics/PhysicsBody.h` — PhysicsBodyHandle, PhysicsBodyTag, inline constexpr uint16_t kInvalidCo, inline constexpr float kDefaultFixed, inline constexpr float kDefaultGravi, EBodyType, BodyType, EBodyShapeType, BodyShapeType, EBodyFlags, ... (+12)
- `include/physics/PhysicsQueries.h` — inline constexpr float kDefaultQuery, inline constexpr uint32_t kDefaultCo, inline constexpr float kDefaultConve, inline constexpr uint32_t kQueryHitF, SQueryFilter, QueryFilter, SRay, Ray, SCapsuleSweep, CapsuleSweep, ... (+20)
- `include/physics/PhysicsWorld.h` — SPhysicsWorldConfig, PhysicsWorldConfig, SPhysicsStepStats, PhysicsStepStats, CPhysicsWorld, PhysicsWorld, RaycastAll(), SweepCapsuleAll()
- `include/physics/RigidBodyPool.h` — CRigidBodyPool, RigidBodyPool

## `psy` — ver `docs/api/psy.md` (28 headers)
- `include/psy/ChannelStore.h` — BitCast(), SChannelDefaultValue, SChannelDescriptor, SVectorChannelGroup, CChannelRegistry, ChannelRegistry, SActiveChannelSlot, CChannelStore, ChannelStore
- `include/psy/DataProvider.h` — SPsyRayQuery, SPsyRayHit, SPsySurfaceSample, IDataProvider, CNullDataProvider, NullDataProvider
- `include/psy/EventRingBuffer.h` — EParticleEventType, EEventOverflowPolicy, SParticleEvent, SReadEventSpan, SReadEventSpans, CEventRingBuffer, EventRingBuffer
- `include/psy/ParticleStorage.h` — SParticleStorageConfig, SSpawnResult, CParticleStorage, ParticleStorage
- `include/psy/ParticleSystemAsset.h` — ParticleSystemAssetHandle, ParticleSystemInstanceHandle, inline constexpr uint32_t kPsySchema, inline constexpr uint32_t kMaxPartic, inline constexpr uint32_t kMaxBursts, inline constexpr uint32_t kDefaultMa, inline constexpr uint32_t kMaxSubEmi, inline constexpr uint16_t kInvalidSe, inline constexpr uint16_t kInvalidMo, SPsyPayloadBlock16, ... (+26)
- `include/psy/ParticleSystemComponent.h` — inline constexpr uint32_t kDefaultMa, inline constexpr float kDefaultMaxSc, ParticleSystemComponent, RegisterPsyComponents(), SPsyEcsSetMetric, SPsyEcsTickMetrics, CParticleSystemEcsSystem
- `include/psy/ParticleSystemInstance.h` — SParticleSetRuntimeState, SParticleTickStats, CParticleSystemInstance, ParticleSystemInstance
- `include/psy/ParticleSystemPool.h` — SParticleSpawnParams, SPoolTickStats, CParticleSystemPool, ParticleSystemPool
- `include/psy/Pcg32.h` — inline constexpr uint64_t kDefaultPc, CPcg32, Pcg32, HashParticleId(), HashParticleFloat01()
- `include/psy/PsyClock.h` — inline constexpr float kMinSafeParti, inline constexpr float kDefaultFixed, inline constexpr float kDefaultMaxDe, inline constexpr float kDefaultWarmu, inline constexpr uint32_t kDefaultMa, ComputeNormalizedAge(), ETimeMode, SPsyFrameTime, SPsyClockConfig, SClockAdvanceResult, ... (+3)
- `include/psy/PsyCulling.h` — SPsyBoundsResult, ComputeParticleSetBounds(), SPsyCullStats, CPsyFrustumCuller, PsyFrustumCuller
- `include/psy/PsyCutout.h` — inline constexpr uint32_t kPsyMinCut, inline constexpr uint32_t kPsyMaxCut, inline constexpr uint32_t kPsyDefaul, inline constexpr uint32_t kPsyCutout, inline constexpr uint8_t kPsyDefault, inline constexpr float kPsyDefaultCu, SPsyCutoutBuildConfig, SPsyCutoutBuildResult, SPsyCutoutPolygon, CutoutUvToLocalCorner(), ... (+6)
- `include/psy/PsyDebugDraw.h` — SPsyDebugDrawOptions, DrawParticleSystemDebug(), DrawParticleSystemsDebug()
- `include/psy/PsyEmitter.h` — EEmitterShapeType, EParentScalePolicy, SEmitterShapeDesc, SEmitterShapeSample, SPsyBurstDesc, SPsyEmitterDesc, SampleEmitterShape(), ExtractTransformScale(), RemoveTransformScale(), InterpolateTransform(), ... (+5)
- `include/psy/PsyExpression.h` — inline constexpr uint32_t kExprChunk, inline constexpr uint32_t kMaxExprRe, inline constexpr uint32_t kMaxExprIn, inline constexpr uint32_t kMaxExprCo, inline constexpr float kExprSafeEpsi, inline constexpr uint32_t kExprProgr, inline constexpr uint16_t kExprProgr, inline constexpr uint8_t kExprInvali, EExprOp, GetExprOpSourceCount(), ... (+25)
- `include/psy/PsyExpressionCompiler.h` — inline constexpr uint32_t kMaxExprSo, inline constexpr uint32_t kMaxExprNe, inline constexpr uint32_t kExprError, inline constexpr uint32_t kExprNoErr, inline constexpr uint32_t kMaxExprBl, EExprCompileError, SExprCompileResult, SExprBlackboardDecl, SExprCompileOptions, CompileExpression(), ... (+3)
- `include/psy/PsyHotReloader.h` — inline constexpr float kDefaultPsyHo, EPsyHotReloadOutcome, SPsyHotReloadEvent, PsyHotReloadCallbackFn, SPsyHotReloaderConfig, SPsyHotReloadStats, CPsyHotReloader, PsyHotReloader
- `include/psy/PsyLoader.h` — EPsyDiagnosticSeverity, SPsyDiagnostic, SPsyExpressionCompileContext, SPsyExpressionCompileOutput, PsyExpressionCompileFn, IPsyExpressionCompiler, SPsyExpressionCompilerHook, SPsyLoadOptions, SPsyLoadResult, CPsyLoader, ... (+1)
- `include/psy/PsyLut.h` — inline constexpr uint32_t kPsyLutMin, inline constexpr uint32_t kPsyLutDef, inline constexpr uint32_t kPsyLutMax, ECurveInterpolation, SCurveKeyframe, SColorGradientKeyframe, CCurveLut, CColorGradientLut, CurveLut, ColorGradientLut
- `include/psy/PsyModules.h` — ESamplerMode, PsySampleFloatChunkFn, PsySampleVec3ChunkFn, PsySampleVec4ChunkFn, SSamplerFloatDesc, SSamplerVec3Desc, SSamplerVec4Desc, EvaluateSamplerFloatChunk(), EvaluateSamplerVec3Chunk(), EvaluateSamplerVec4Chunk(), ... (+20)
- `include/psy/PsyRenderPass.h` — SPsyCameraViewDesc, SPsyDrawBatchDesc, SPsyMeshDrawBatchDesc, SPsyRibbonDrawBatchDesc, SPsyRenderPassConfig, SPsyRenderStats, SPsyRenderGraphPasses, CPsyRenderPass, CParticleRenderPass
- `include/psy/PsyRenderTypes.h` — inline constexpr uint32_t kPsyPartic, inline constexpr uint32_t kPsyCutout, inline constexpr uint32_t kPsyDefaul, inline constexpr uint32_t kPsyQuadIn, inline constexpr uint32_t kPsyMaxCut, inline constexpr size_t kMaxPsyRende, inline constexpr float kPsyMinDepthL, inline constexpr float kPsyMinSoftFa, inline constexpr float kPsyDefaultLi, EPsyBillboardMode, ... (+59)
- `include/psy/PsySamplers.h` — EInterpolationMode, SInterpolationInput, EvaluateInterpolationInputChunk(), EChannelWriteOp, STargetChannelBinding, EEasingMode, EOscillatorWaveform, EvaluateEasing(), SimplexNoise1D(), SimplexNoise3D(), ... (+103)
- `include/psy/PsySubEmitter.h` — inline constexpr uint8_t kEventHandl, SPsyEventHandlerDesc, SPsyLocationEventGeneratorDesc, SSubEmitterGraphValidation, ValidateSubEmitterGraph(), CompileEventHandlerDesc(), ExecutePsyEventHandler(), MakePsyEventHandlerBinding(), ExecutePsyLocationEventGenerator(), MakePsyLocationEventGeneratorBinding(), ... (+1)
- `include/psy/PsyTypes.h` — inline constexpr size_t kPsyCacheLin, inline constexpr size_t kPsyChannelA, AlignUp64(), ChannelId, inline constexpr ChannelId kInvalidC, inline constexpr uint32_t kMaxChanne, inline constexpr uint32_t kMaxActive, inline constexpr size_t kMaxChannelN, inline constexpr uint32_t kInvalidPa, inline constexpr uint32_t kFirstPart, ... (+15)
- `include/psy/TransientBuffer.h` — inline constexpr uint32_t kTransient, inline constexpr uint32_t kDefaultTr, STransientChunk, STransientFloatChunk64, STransientUIntChunk64, STransientIntChunk64, STransientFloatChunk128, STransientUIntChunk128, STransientIntChunk128, STransientFloatChunk, ... (+5)
- `include/psy/VfxBlackboard.h` — ParamId, inline constexpr ParamId kInvalidPar, inline constexpr uint32_t kMaxBlackb, HashParamName(), EBlackboardValueType, SBlackboardEntry, CVfxBlackboard, VfxBlackboard
- `src/psy/PsyExpressionMath.h` — inline constexpr float kExprTanLimit, ExprDiv(), ExprSqrt(), ExprInvSafe(), ExprFract(), ExprTan(), ExprPow(), ExprMin(), ExprMax(), ExprStep(), ... (+7)

## `render` — ver `docs/api/render.md` (28 headers)
- `include/render/AnimationDemo.h` — CAnimationDemo
- `include/render/BindlessTable.h` — CBindlessSlotAllocator
- `include/render/CubeOrbitDemo.h` — COrbitCamera, CCubeOrbitDemo
- `include/render/DebugDraw.h` — inline constexpr std::uint32_t kDefa, SDebugLineVertex, SPhysicsDebugDrawOptions, CDebugDraw
- `include/render/DebugLinePass.h` — SDebugLinePushConstants, CDebugLinePass
- `include/render/FrustumCuller.h` — SCullFrustum, SCullBoundsSoA, SFrustumCullConfig, SFrustumCullStats, CFrustumCuller
- `include/render/GameCompat.h` — Color, Vector2, Rectangle, SafeAreaInsets, TouchPoint, Texture2D, RenderTexture2D, Image, Font, using render::BLACK;, ... (+95)
- `include/render/ImGuiPass.h` — SImGuiPassConfig, CImGuiPass
- `include/render/LightSyncSystem.h` — SLightSyncConfig, SLightSyncStats, CLightSyncSystem
- `include/render/MaterialBindlessSystem.h` — inline constexpr std::uint32_t kGpuM, inline constexpr std::uint32_t kPbrM, SMaterialTextureSet, SGpuMaterialData, CMaterialBindlessSystem
- `include/render/MaterialMeshDemo.h` — CMaterialMeshDemo
- `include/render/PbrPass.h` — inline constexpr std::uint32_t kPbrM, SPbrDrawItem, GenerateUvSphereMesh(), GeneratePlaneMesh(), CPbrPass
- `include/render/PbrSphereDemo.h` — CPbrSphereDemo
- `include/render/PbrTypes.h` — inline constexpr std::uint32_t kPbrI, inline constexpr std::uint32_t kPbrM, inline constexpr std::uint32_t kPbrL, inline constexpr std::uint32_t kPbrS, inline constexpr std::uint32_t kPbrR, inline constexpr float kPbrMinRoughn, inline constexpr std::uint32_t kGpuL, inline constexpr std::uint32_t kGpuD, SPbrPushConstants, SGpuDirectionalLight, ... (+18)
- `include/render/PsyParticleDemo.h` — CPsyParticleDemo
- `include/render/RenderAPI.h` — Initialize(), SelectBackend(), GetSelectedBackend(), InitializeSelected(), InitWindow(), Shutdown(), CloseWindow(), LoadTexture(), CreateTexture(), GenImageColor(), ... (+75)
- `include/render/RenderDevice.h` — IRenderDevice, CreateVulkanDevice(), CreateRaylibDevice(), CreateMetalDevice(), CreateHeadlessDevice(), Device(), SetDevice()
- `include/render/RenderGraph.h` — inline constexpr std::uint32_t kInva, RGResourceHandle, RGPassHandle, ERGResourceKind, RGTextureDesc, RGResourceUsage, RGCompiledBarrier, SRGPassTiming, CRGPassContext, CRGPassBuilder, ... (+2)
- `include/render/Rhi3D.h` — DepthFormat, CompareOp, inline constexpr float kReverseZClea, DepthState, CullMode, RasterState, BufferUsage, IndexType, inline constexpr std::uint32_t kMaxF, inline constexpr std::uint32_t kRing, ... (+28)
- `include/render/RingAllocator.h` — CRingAllocator
- `include/render/Shader.h` — Shader, LoadShader(), UseShader(), SetUniform(), DestroyShader()
- `include/render/ShadowPass.h` — inline constexpr std::uint32_t kShad, inline constexpr int kShadowDefaultR, inline constexpr int kShadowMinResol, inline constexpr int kShadowMaxResol, SShadowPushConstants, SDirectionalShadowFrustumDesc, ComputeDirectionalLightViewProj(), ComputeDirectionalLightViewProjForBounds(), ProjectWorldToShadowUvDepth(), IsShadowUvDepthInFrustum(), ... (+6)
- `include/render/SkinningSystem.h` — inline constexpr std::uint32_t kSkin, SSkinningConfig, SSkinningEvalStats, SSkinningEvalTask, SCpuSkinnedVertexResult, EvaluateCpuLinearBlendSkinning(), CSkinningSystem
- `include/render/Texture.h` — ImageData, TextureMipData, TextureUploadDesc, ResolveTextureUploadFormat(), Image, Texture2D, RenderTexture2D, ReadAssetBytes(), LoadImage(), CreateTexture(), ... (+3)
- `include/render/Types.h` — Color, Vec2, Rect, SafeAreaInsets, inline constexpr std::size_t kMaxTou, TouchPhase, TouchPoint, inline constexpr std::uint32_t kInva, ETextureFormat, IsBC7TextureFormat(), ... (+44)
- `include/render/Viewport.h` — SViewportConfig, CViewport
- `include/render/Window.h` — WindowShouldClose(), PollEvents(), SetTargetFPS(), GetFrameTime(), GetTime(), GetScreenWidth(), GetScreenHeight(), GetSafeAreaInsets(), GetMousePosition(), GetMouseX(), ... (+18)
- `src/render/core/DefaultFont.h` — inline constexpr int kDefaultFontBas, inline constexpr int kDefaultFontAtl, inline constexpr int kDefaultFontGly, inline constexpr float kDefaultFontL, DefaultGlyphRect, DecodeUtf8Codepoint(), GetDefaultGlyph(), BuildDefaultFontAtlasImage(), MeasureDefaultFontText()

## `scene` — ver `docs/api/scene.md` (11 headers)
- `include/scene/AudioComponents.h` — AudioSource, AudioListener
- `include/scene/Light.h` — ELightType, Light
- `include/scene/MeshRenderer.h` — MeshRenderer
- `include/scene/ParticleEmitter.h` — inline constexpr const char* kPartic, ParticleEmitter
- `include/scene/PrefabAsset.h` — inline constexpr uint32_t kPrefabSch, inline constexpr std::string_view kP, inline constexpr int32_t kInvalidPre, inline constexpr uint32_t kMaxPrefab, EPrefabComponentMask, ToPrefabMask(), SPrefabEntityFieldRemap, SPrefabCustomComponentBlob, SPrefabNode, SPrefabSpawnDesc, ... (+5)
- `include/scene/RigidBody.h` — RigidBody
- `include/scene/SceneComponents.h` — RegisterSceneComponents()
- `include/scene/SceneHandles.h` — AssetId, inline constexpr AssetId kInvalidAss, MeshTag, MaterialTag, TextureTag, PhysicsBodyTag, ParticleEmitterTag, ParticleEffectTag, AudioClipTag, AudioSourceTag, ... (+16)
- `include/scene/SceneSerializer.h` — inline constexpr uint32_t kSceneSche, inline constexpr std::string_view kS, SSceneSerializeOptions, SSceneDeserializeOptions, SSceneDeserializeResult, CSceneSerializer
- `include/scene/SkinnedMeshRenderer.h` — inline constexpr uint32_t kInvalidSk, SkinnedMeshRenderer
- `include/scene/Transform.h` — ETransformDirtyFlags, ToDirtyMask(), [[nodiscard]] constexpr ETransformDi, [[nodiscard]] constexpr uint8_t oper, constexpr uint8_t& operator|=(uint8_, constexpr uint8_t& operator&=(uint8_, Transform, CTransformHierarchy, TransformHierarchy

## `ui` — ver `docs/api/ui.md` (6 headers)
- `include/ui/UI.h` — EUIElementState, SUIStateColors, SUIButtonConfig, SUICheckboxConfig, SUIInputTextConfig, CButton, CCheckbox, CInputText
- `include/ui/UiFontAsset.h` — inline constexpr uint32_t kUiFontSch, inline constexpr uint32_t kUiAsciiFa, inline constexpr uint32_t kInvalidGl, EUiFontAtlasKind, SUiGlyphMetrics, SUiKerningPair, SUiTextMeasureResult, CUiFontAsset, CUiFontLoader
- `include/ui/UiLayout.h` — inline constexpr uint32_t kMaxUiCont, inline constexpr uint32_t kMaxUiClip, SUiPanelStyle, SUiTextStyle, SUiContainerDesc, EUiWidgetKind, SUiInteractiveWidgetRecord, SUiCanvasDrawSlice, ResolveAnchoredRect(), ComputeSafeAreaRect(), ... (+1)
- `include/ui/UiNavigation.h` — SUiRayPointerDesc, SUiWidgetVisualTheme, SUiVirtualJoystickDesc, SUiVirtualButtonDesc, SUiWidgetInteraction, CUiNavigator
- `include/ui/UiRenderPass.h` — SUiRenderPassConfig, SUiRenderStats, CUiRenderPass
- `include/ui/UiTypes.h` — UiWidgetId, inline constexpr UiWidgetId kInvalid, UiCanvasId, inline constexpr UiCanvasId kScreenS, HashUiWidgetId(), EUiProjectionMode, EUiAnchor, EUiContainerAxis, EUiTextAlign, EUiTextVerticalAlign, ... (+10)

## `vfs` — ver `docs/api/vfs.md` (4 headers)
- `include/vfs/IVfsMountBackend.h` — EVfsSeekOrigin, EVfsMountKind, SVfsFileInfo, IVfsReadStream, CVfsSubRangeStream, IVfsMountBackend, CStdFilesystemMountBackend, CIosBundleMountBackend, CAndroidAssetMountBackend, CPakMountBackend
- `include/vfs/MiniaudioVfsBridge.h` — CVfsAudioDataSource, CVfsAudioStreamResolver, CMiniaudioVfsAdapter
- `include/vfs/PakFormat.h` — MakeFourCC(), inline constexpr uint16_t kPakFormat, inline constexpr uint32_t kDefaultPa, inline constexpr uint32_t kInvalidPa, EPakCompression, PakCompressionToString(), TryParsePakCompression(), EPakHeaderFlags, ToPakHeaderFlagsMask(), PakHeader, ... (+8)
- `include/vfs/VirtualFileSystem.h` — VfsMountId, inline constexpr VfsMountId kInvalid, inline constexpr int32_t kVfsPriorit, SVfsMountRecord, CVirtualFileSystem
