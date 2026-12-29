#include "scene/SceneComponents.h"

#include "ecs/ComponentReflection.h"

namespace scene
{

void RegisterSceneComponents(ecs::CRegistry& _rRegistry)
{
  _rRegistry.RegisterComponent<Transform>(
      "Transform",
      {
          ECS_FIELD(Transform, m_v3LocalPosition, ecs::EFieldType::Vec3),
          ECS_FIELD(Transform, m_qLocalRotation, ecs::EFieldType::Quat),
          ECS_FIELD(Transform, m_v3LocalScale, ecs::EFieldType::Vec3),
          ECS_FIELD(Transform, m_uDepth, ecs::EFieldType::Custom),
          ECS_FIELD(Transform, m_uDirtyFlags, ecs::EFieldType::Custom),
          ECS_FIELD(Transform, m_hParent, ecs::EFieldType::Entity),
          ECS_FIELD(Transform, m_hFirstChild, ecs::EFieldType::Entity),
          ECS_FIELD(Transform, m_hNextSibling, ecs::EFieldType::Entity),
          ECS_FIELD(Transform, m_hPrevSibling, ecs::EFieldType::Entity),
          ECS_FIELD(Transform, m_m4LocalMatrix, ecs::EFieldType::Mat4),
          ECS_FIELD(Transform, m_m4WorldMatrix, ecs::EFieldType::Mat4),
      });

  _rRegistry.RegisterComponent<MeshRenderer>(
      "MeshRenderer",
      {
          ECS_FIELD(MeshRenderer, m_hMesh, ecs::EFieldType::Handle32),
          ECS_FIELD(MeshRenderer, m_hMaterial, ecs::EFieldType::Handle32),
          ECS_FIELD(MeshRenderer, m_uLayerMask, ecs::EFieldType::UInt32),
          ECS_FIELD(MeshRenderer, m_bVisible, ecs::EFieldType::Bool),
          ECS_FIELD(MeshRenderer, m_bCastShadows, ecs::EFieldType::Bool),
          ECS_FIELD(MeshRenderer, m_bReceiveShadows, ecs::EFieldType::Bool),
      });

  _rRegistry.RegisterComponent<SkinnedMeshRenderer>(
      "SkinnedMeshRenderer",
      {
          ECS_FIELD(SkinnedMeshRenderer, m_hMesh, ecs::EFieldType::Handle32),
          ECS_FIELD(SkinnedMeshRenderer, m_hMaterial, ecs::EFieldType::Handle32),
          ECS_FIELD(SkinnedMeshRenderer, m_hSkeleton, ecs::EFieldType::Handle32),
          ECS_FIELD(SkinnedMeshRenderer, m_hClip, ecs::EFieldType::Handle32),
          ECS_FIELD(SkinnedMeshRenderer, m_fPlaybackTime, ecs::EFieldType::Float),
          ECS_FIELD(SkinnedMeshRenderer, m_fPlaybackSpeed, ecs::EFieldType::Float),
          ECS_FIELD(SkinnedMeshRenderer, m_uLayerMask, ecs::EFieldType::UInt32),
          ECS_FIELD(SkinnedMeshRenderer, m_uPaletteOffset, ecs::EFieldType::UInt32),
          ECS_FIELD(SkinnedMeshRenderer, m_uJointCount, ecs::EFieldType::UInt32),
          ECS_FIELD(SkinnedMeshRenderer, m_bPlaying, ecs::EFieldType::Bool),
          ECS_FIELD(SkinnedMeshRenderer, m_bLoop, ecs::EFieldType::Bool),
          ECS_FIELD(SkinnedMeshRenderer, m_bVisible, ecs::EFieldType::Bool),
          ECS_FIELD(SkinnedMeshRenderer, m_bCastShadows, ecs::EFieldType::Bool),
          ECS_FIELD(SkinnedMeshRenderer, m_bReceiveShadows, ecs::EFieldType::Bool),
      });

  _rRegistry.RegisterComponent<Light>(
      "Light",
      {
          ECS_FIELD(Light, m_v3Color, ecs::EFieldType::Vec3),
          ECS_FIELD(Light, m_fIntensity, ecs::EFieldType::Float),
          ECS_FIELD(Light, m_fRange, ecs::EFieldType::Float),
          ECS_FIELD(Light, m_eType, ecs::EFieldType::Custom),
          ECS_FIELD(Light, m_bEnabled, ecs::EFieldType::Bool),
          ECS_FIELD(Light, m_bCastShadows, ecs::EFieldType::Bool),
      });

  _rRegistry.RegisterComponent<RigidBody>(
      "RigidBody",
      {
          ECS_FIELD(RigidBody, m_hBody, ecs::EFieldType::Handle32),
          ECS_FIELD(RigidBody, m_bSyncToTransform, ecs::EFieldType::Bool),
          ECS_FIELD(RigidBody, m_bSyncFromTransform, ecs::EFieldType::Bool),
          ECS_FIELD(RigidBody, m_bInterpolate, ecs::EFieldType::Bool),
      });

  _rRegistry.RegisterComponent<ParticleEmitter>(
      "ParticleEmitter",
      {
          ECS_FIELD(ParticleEmitter, m_hRuntimeEmitter, ecs::EFieldType::Handle32),
          ECS_FIELD(ParticleEmitter, m_hEffectAsset, ecs::EFieldType::Handle32),
          ECS_FIELD(ParticleEmitter, m_uPsyAssetId, ecs::EFieldType::AssetId64),
          ECS_FIELD(ParticleEmitter, m_fEmissionRateScale, ecs::EFieldType::Float),
          ECS_FIELD(ParticleEmitter, m_bPlaying, ecs::EFieldType::Bool),
          ECS_FIELD(ParticleEmitter, m_bLooping, ecs::EFieldType::Bool),
      });

  _rRegistry.RegisterComponent<AudioSource>(
      "AudioSource",
      {
          ECS_FIELD(AudioSource, m_hClip, ecs::EFieldType::Handle32),
          ECS_FIELD(AudioSource, m_hRuntimeSource, ecs::EFieldType::Handle32),
          ECS_FIELD(AudioSource, m_uClipAssetId, ecs::EFieldType::AssetId64),
          ECS_FIELD(AudioSource, m_fVolume, ecs::EFieldType::Float),
          ECS_FIELD(AudioSource, m_fPitch, ecs::EFieldType::Float),
          ECS_FIELD(AudioSource, m_fMinDistance, ecs::EFieldType::Float),
          ECS_FIELD(AudioSource, m_fMaxDistance, ecs::EFieldType::Float),
          ECS_FIELD(AudioSource, m_bLooping, ecs::EFieldType::Bool),
          ECS_FIELD(AudioSource, m_bSpatialized, ecs::EFieldType::Bool),
          ECS_FIELD(AudioSource, m_bPlayOnAwake, ecs::EFieldType::Bool),
      });

  _rRegistry.RegisterComponent<AudioListener>(
      "AudioListener",
      {
          ECS_FIELD(AudioListener, m_fMasterVolume, ecs::EFieldType::Float),
          ECS_FIELD(AudioListener, m_bActive, ecs::EFieldType::Bool),
      });
}

} // namespace scene
