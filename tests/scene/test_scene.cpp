#include <catch2/catch_test_macros.hpp>

#include "audio/IAudioBackend.h"
#include "core/math/Math.h"
#include "ecs/Ecs.h"
#include "scene/SceneComponents.h"

#include <cstring>
#include <type_traits>

namespace
{

using core::math::kHalfPi;
using core::math::Mat4;
using core::math::NearlyEqual;
using core::math::Quat;
using core::math::Vec3;

} // namespace

TEST_CASE("F1-02 Scene handles, component layouts, and reflection registration", "[scene][reflection]")
{
  // Strong generational handle type safety.
  STATIC_REQUIRE(!std::is_same_v<scene::MeshHandle, scene::MaterialHandle>);
  STATIC_REQUIRE(!std::is_convertible_v<scene::MeshHandle, scene::MaterialHandle>);
  STATIC_REQUIRE(!std::is_convertible_v<scene::ParticleEmitterHandle, scene::ParticleEffectHandle>);
  STATIC_REQUIRE(!std::is_convertible_v<scene::AudioClipHandle, scene::AudioSourceHandle>);

  REQUIRE(std::strcmp(scene::kParticleAssetExtension, ".psy") == 0);

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  // Idempotent re-registration must preserve descriptors cleanly.
  scene::RegisterSceneComponents(oRegistry);

  REQUIRE(oRegistry.GetRegisteredComponents().size() == 8u);

  const ecs::ComponentDescriptor* pRigidBodyDesc =
      oRegistry.GetComponentDescriptor<scene::RigidBody>();
  REQUIRE(pRigidBodyDesc != nullptr);
  REQUIRE(std::strcmp(pRigidBodyDesc->m_szName, "RigidBody") == 0);
  REQUIRE(pRigidBodyDesc->m_uSize == 8u);
  REQUIRE(pRigidBodyDesc->m_vctFields.size() == 4u);

  const ecs::ComponentDescriptor* pTransformDesc =
      oRegistry.GetComponentDescriptor<scene::Transform>();
  REQUIRE(pTransformDesc != nullptr);
  REQUIRE(std::strcmp(pTransformDesc->m_szName, "Transform") == 0);
  REQUIRE(pTransformDesc->m_uSize == 192u);
  REQUIRE(pTransformDesc->m_uAlignment == 16u);
  REQUIRE(pTransformDesc->m_bIsTriviallyCopyable);
  REQUIRE(pTransformDesc->m_vctFields.size() == 11u);
  REQUIRE(pTransformDesc->FindField("m_v3LocalPosition") != nullptr);
  REQUIRE(pTransformDesc->FindField("m_qLocalRotation") != nullptr);
  REQUIRE(pTransformDesc->FindField("m_m4WorldMatrix") != nullptr);

  const ecs::ComponentDescriptor* pMeshDesc =
      oRegistry.GetComponentDescriptor<scene::MeshRenderer>();
  REQUIRE(pMeshDesc != nullptr);
  REQUIRE(std::strcmp(pMeshDesc->m_szName, "MeshRenderer") == 0);
  REQUIRE(pMeshDesc->m_uSize == 16u);
  REQUIRE(pMeshDesc->m_vctFields.size() == 6u);

  const ecs::ComponentDescriptor* pParticleDesc =
      oRegistry.GetComponentDescriptor<scene::ParticleEmitter>();
  REQUIRE(pParticleDesc != nullptr);
  REQUIRE(std::strcmp(pParticleDesc->m_szName, "ParticleEmitter") == 0);
  REQUIRE(pParticleDesc->m_uSize == 24u);
  REQUIRE(pParticleDesc->m_vctFields.size() == 6u);
  const ecs::FieldDescriptor* pPsyAssetField = pParticleDesc->FindField("m_uPsyAssetId");
  REQUIRE(pPsyAssetField != nullptr);
  REQUIRE(pPsyAssetField->m_eType == ecs::EFieldType::AssetId64);

  const ecs::ComponentDescriptor* pAudioSourceDesc =
      oRegistry.GetComponentDescriptor<scene::AudioSource>();
  REQUIRE(pAudioSourceDesc != nullptr);
  REQUIRE(std::strcmp(pAudioSourceDesc->m_szName, "AudioSource") == 0);
  REQUIRE(pAudioSourceDesc->m_uSize == 40u);
  REQUIRE(pAudioSourceDesc->m_vctFields.size() == 10u);

  const ecs::ComponentDescriptor* pListenerDesc =
      oRegistry.GetComponentDescriptor<scene::AudioListener>();
  REQUIRE(pListenerDesc != nullptr);
  REQUIRE(std::strcmp(pListenerDesc->m_szName, "AudioListener") == 0);
  REQUIRE(pListenerDesc->m_uSize == 8u);
  REQUIRE(pListenerDesc->m_vctFields.size() == 2u);

  // Verify byte-offset reflection read/write through TryGetRawById on a live entity.
  const ecs::Entity hEntity = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::MeshRenderer>(
      hEntity,
      scene::MeshRenderer{
          scene::MeshHandle::FromParts(7u, 1u),
          scene::MaterialHandle::FromParts(12u, 2u),
          0x0Fu,
          true,
          false,
          true});
  oRegistry.Emplace<scene::ParticleEmitter>(hEntity);

  void* pRawParticle = oRegistry.TryGetRawById(hEntity, pParticleDesc->m_uTypeId);
  REQUIRE(pRawParticle != nullptr);
  const scene::AssetId uExpectedPsyHash = 0xCAFEBABE12345678ull;
  std::memcpy(
      static_cast<uint8_t*>(pRawParticle) + pPsyAssetField->m_uOffset,
      &uExpectedPsyHash,
      sizeof(uExpectedPsyHash));
  REQUIRE(oRegistry.Get<scene::ParticleEmitter>(hEntity).m_uPsyAssetId == uExpectedPsyHash);
}

TEST_CASE("F1-02 Depth-ordered parent-child propagation regardless of dense pool order", "[scene][transform]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);

  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(16u, 16u);

  // Insert entities in reverse hierarchy order (deepest leaf at dense index 0, root last)
  // so naive dense-array iteration would evaluate children before parents.
  const ecs::Entity hFinger = oRegistry.CreateEntity();
  const ecs::Entity hHand = oRegistry.CreateEntity();
  const ecs::Entity hArm = oRegistry.CreateEntity();
  const ecs::Entity hRoot = oRegistry.CreateEntity();

  oRegistry.Emplace<scene::Transform>(hFinger);
  oRegistry.Emplace<scene::Transform>(hHand);
  oRegistry.Emplace<scene::Transform>(hArm);
  oRegistry.Emplace<scene::Transform>(hRoot);

  scene::CTransformHierarchy::SetLocalTRS(
      oRegistry,
      hRoot,
      Vec3(10.0f, 0.0f, 0.0f),
      Quat::FromAxisAngle(Vec3::Up(), kHalfPi),
      Vec3(1.0f, 1.0f, 1.0f));
  scene::CTransformHierarchy::SetLocalTRS(
      oRegistry,
      hArm,
      Vec3(0.0f, 2.0f, -4.0f),
      Quat::Identity(),
      Vec3(2.0f, 2.0f, 2.0f));
  scene::CTransformHierarchy::SetLocalTRS(
      oRegistry,
      hHand,
      Vec3(1.5f, 0.0f, 0.0f),
      Quat::FromAxisAngle(Vec3::Up(), -kHalfPi),
      Vec3(1.0f, 1.0f, 1.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hFinger, Vec3(0.0f, 0.0f, -1.0f));

  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hArm, hRoot));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hHand, hArm));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hFinger, hHand));

  REQUIRE(oRegistry.Get<scene::Transform>(hRoot).m_uDepth == 0u);
  REQUIRE(oRegistry.Get<scene::Transform>(hArm).m_uDepth == 1u);
  REQUIRE(oRegistry.Get<scene::Transform>(hHand).m_uDepth == 2u);
  REQUIRE(oRegistry.Get<scene::Transform>(hFinger).m_uDepth == 3u);

  oHierarchy.UpdateWorldTransforms(oRegistry);

  REQUIRE(oHierarchy.LastMaxDepth() == 3u);
  REQUIRE(oHierarchy.LastLocalRecomputeCount() == 4u);
  REQUIRE(oHierarchy.LastWorldRecomputeCount() == 4u);

  const scene::Transform& rRoot = oRegistry.Get<scene::Transform>(hRoot);
  const scene::Transform& rArm = oRegistry.Get<scene::Transform>(hArm);
  const scene::Transform& rHand = oRegistry.Get<scene::Transform>(hHand);
  const scene::Transform& rFinger = oRegistry.Get<scene::Transform>(hFinger);

  REQUIRE(!rRoot.IsDirty());
  REQUIRE(!rArm.IsDirty());
  REQUIRE(!rHand.IsDirty());
  REQUIRE(!rFinger.IsDirty());

  const Mat4 m4ExpectedRoot = Mat4::TRS(
      Vec3(10.0f, 0.0f, 0.0f),
      Quat::FromAxisAngle(Vec3::Up(), kHalfPi),
      Vec3::One());
  const Mat4 m4ExpectedArm = m4ExpectedRoot * Mat4::TRS(
      Vec3(0.0f, 2.0f, -4.0f),
      Quat::Identity(),
      Vec3(2.0f));
  const Mat4 m4ExpectedHand = m4ExpectedArm * Mat4::TRS(
      Vec3(1.5f, 0.0f, 0.0f),
      Quat::FromAxisAngle(Vec3::Up(), -kHalfPi),
      Vec3::One());
  const Mat4 m4ExpectedFinger = m4ExpectedHand * Mat4::Translate(Vec3(0.0f, 0.0f, -1.0f));

  REQUIRE(NearlyEqual(rRoot.m_m4WorldMatrix, m4ExpectedRoot, 1.0e-4f));
  REQUIRE(NearlyEqual(rArm.m_m4WorldMatrix, m4ExpectedArm, 1.0e-4f));
  REQUIRE(NearlyEqual(rHand.m_m4WorldMatrix, m4ExpectedHand, 1.0e-4f));
  REQUIRE(NearlyEqual(rFinger.m_m4WorldMatrix, m4ExpectedFinger, 1.0e-4f));

  // Verify Right-Handed Y-Up basis after +90 deg rotation around +Y:
  // Forward (0, 0, -1) rotates to (-1, 0, 0), Right (1, 0, 0) rotates to (0, 0, -1).
  REQUIRE(NearlyEqual(rRoot.WorldForward(), Vec3(-1.0f, 0.0f, 0.0f), 1.0e-4f));
  REQUIRE(NearlyEqual(rRoot.WorldRight(), Vec3(0.0f, 0.0f, -1.0f), 1.0e-4f));
  REQUIRE(NearlyEqual(rRoot.WorldUp(), Vec3(0.0f, 1.0f, 0.0f), 1.0e-4f));

  // Root at (10,0,0) rotated +90Y moves Arm local (0, 2, -4) -> world (10 - 4, 2, 0) = (6, 2, 0).
  REQUIRE(NearlyEqual(rArm.WorldPosition(), Vec3(6.0f, 2.0f, 0.0f), 1.0e-4f));
  // Arm scales by 2, Hand local (1.5, 0, 0) along Root's rotated +X (0, 0, -1) -> delta (0, 0, -3) => (6, 2, -3).
  REQUIRE(NearlyEqual(rHand.WorldPosition(), Vec3(6.0f, 2.0f, -3.0f), 1.0e-4f));
  // Hand counter-rotates -90Y back to world orientation (still scaled by 2 from Arm), Finger local (0, 0, -1) -> (6, 2, -5).
  REQUIRE(NearlyEqual(rFinger.WorldPosition(), Vec3(6.0f, 2.0f, -5.0f), 1.0e-4f));
}

TEST_CASE("F1-02 Dirty-flag selectivity only updates affected subtrees", "[scene][transform]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(16u, 8u);

  const ecs::Entity hRootA = oRegistry.CreateEntity();
  const ecs::Entity hChildA = oRegistry.CreateEntity();
  const ecs::Entity hLeafA = oRegistry.CreateEntity();

  const ecs::Entity hRootB = oRegistry.CreateEntity();
  const ecs::Entity hChildB = oRegistry.CreateEntity();
  const ecs::Entity hLeafB = oRegistry.CreateEntity();

  for (ecs::Entity hEnt : {hRootA, hChildA, hLeafA, hRootB, hChildB, hLeafB})
  {
    oRegistry.Emplace<scene::Transform>(hEnt);
  }

  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hChildA, hRootA));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hLeafA, hChildA));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hChildB, hRootB));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hLeafB, hChildB));

  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChildA, Vec3(0.0f, 3.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hLeafA, Vec3(0.0f, 0.0f, -2.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hRootB, Vec3(-5.0f, 1.0f, 4.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChildB, Vec3(1.0f, 0.0f, 0.0f));

  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(oHierarchy.LastLocalRecomputeCount() == 6u);
  REQUIRE(oHierarchy.LastWorldRecomputeCount() == 6u);

  // Second pass with no changes must recompute nothing.
  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(oHierarchy.LastLocalRecomputeCount() == 0u);
  REQUIRE(oHierarchy.LastWorldRecomputeCount() == 0u);

  // Mutating only RootA must recompute Local only on RootA (1) and World only on Branch A (3),
  // leaving Branch B completely untouched.
  scene::CTransformHierarchy::TranslateLocal(oRegistry, hRootA, Vec3(4.0f, 0.0f, 1.0f));
  oHierarchy.UpdateWorldTransforms(oRegistry);

  REQUIRE(oHierarchy.LastLocalRecomputeCount() == 1u);
  REQUIRE(oHierarchy.LastWorldRecomputeCount() == 3u);
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hLeafA).WorldPosition(),
      Vec3(4.0f, 3.0f, -1.0f)));
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hChildB).WorldPosition(),
      Vec3(-4.0f, 1.0f, 4.0f)));
}

TEST_CASE("F1-02 Cycle rejection, sibling unlinking, keep-world-position, and orphan recovery", "[scene][transform]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;

  const ecs::Entity hRoot = oRegistry.CreateEntity();
  const ecs::Entity hSibling1 = oRegistry.CreateEntity();
  const ecs::Entity hSibling2 = oRegistry.CreateEntity();
  const ecs::Entity hSibling3 = oRegistry.CreateEntity();
  const ecs::Entity hGrandchild = oRegistry.CreateEntity();

  for (ecs::Entity hEnt : {hRoot, hSibling1, hSibling2, hSibling3, hGrandchild})
  {
    oRegistry.Emplace<scene::Transform>(hEnt);
  }

  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hRoot, Vec3(10.0f, 5.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hSibling1, Vec3(1.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hSibling2, Vec3(2.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hSibling3, Vec3(3.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hGrandchild, Vec3(0.0f, 4.0f, 0.0f));

  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hSibling1, hRoot));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hSibling2, hRoot));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hSibling3, hRoot));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hGrandchild, hSibling2));

  // Reject self-parenting and ancestor cycles.
  REQUIRE_FALSE(scene::CTransformHierarchy::SetParent(oRegistry, hRoot, hRoot));
  REQUIRE_FALSE(scene::CTransformHierarchy::SetParent(oRegistry, hRoot, hSibling2));
  REQUIRE_FALSE(scene::CTransformHierarchy::SetParent(oRegistry, hRoot, hGrandchild));
  REQUIRE_FALSE(scene::CTransformHierarchy::SetParent(oRegistry, hSibling2, hGrandchild));
  REQUIRE(scene::CTransformHierarchy::IsAncestorOf(oRegistry, hRoot, hGrandchild));
  REQUIRE_FALSE(scene::CTransformHierarchy::IsAncestorOf(oRegistry, hSibling1, hGrandchild));

  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hGrandchild).WorldPosition(),
      Vec3(12.0f, 9.0f, 0.0f)));

  // Detach middle sibling2 while preserving its world position (12, 5, 0).
  REQUIRE(scene::CTransformHierarchy::DetachFromParent(oRegistry, hSibling2, true));
  REQUIRE(oRegistry.Get<scene::Transform>(hSibling2).m_uDepth == 0u);
  REQUIRE(oRegistry.Get<scene::Transform>(hGrandchild).m_uDepth == 1u);

  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hSibling2).WorldPosition(),
      Vec3(12.0f, 5.0f, 0.0f)));
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hGrandchild).WorldPosition(),
      Vec3(12.0f, 9.0f, 0.0f)));
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hSibling1).WorldPosition(),
      Vec3(11.0f, 5.0f, 0.0f)));
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hSibling3).WorldPosition(),
      Vec3(13.0f, 5.0f, 0.0f)));

  // Reparent Sibling2 (+ Grandchild) under Sibling1 (world 11, 5, 0) keeping world position (12, 5, 0).
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hSibling2, hSibling1, true));
  REQUIRE(oRegistry.Get<scene::Transform>(hSibling2).m_uDepth == 2u);
  REQUIRE(oRegistry.Get<scene::Transform>(hGrandchild).m_uDepth == 3u);

  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hSibling2).m_v3LocalPosition,
      Vec3(1.0f, 0.0f, 0.0f)));
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hGrandchild).WorldPosition(),
      Vec3(12.0f, 9.0f, 0.0f)));

  // Destroy hSibling1 directly in CRegistry without detaching hSibling2 first:
  // UpdateWorldTransforms must detect the dead generational handle and repair hSibling2's subtree.
  REQUIRE(oRegistry.DestroyEntity(hSibling1));
  oHierarchy.UpdateWorldTransforms(oRegistry);

  const scene::Transform& rOrphanedSibling2 = oRegistry.Get<scene::Transform>(hSibling2);
  const scene::Transform& rOrphanedGrandchild = oRegistry.Get<scene::Transform>(hGrandchild);
  REQUIRE(!rOrphanedSibling2.HasParent());
  REQUIRE(rOrphanedSibling2.m_uDepth == 0u);
  REQUIRE(rOrphanedGrandchild.m_uDepth == 1u);
  REQUIRE(NearlyEqual(rOrphanedGrandchild.WorldPosition(), Vec3(1.0f, 4.0f, 0.0f)));
}

TEST_CASE("F1-02 Direct destruction of middle sibling preserves surviving siblings on reparent", "[scene][transform]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(16u, 8u);

  // Create ChildA first so its dense index is lower than Parent and GrandParent.
  const ecs::Entity hChildA = oRegistry.CreateEntity();
  const ecs::Entity hChildB = oRegistry.CreateEntity();
  const ecs::Entity hChildC = oRegistry.CreateEntity();
  const ecs::Entity hChildALeaf = oRegistry.CreateEntity();
  const ecs::Entity hParent = oRegistry.CreateEntity();
  const ecs::Entity hGrandParent = oRegistry.CreateEntity();

  for (ecs::Entity hEnt : {hChildA, hChildB, hChildC, hChildALeaf, hParent, hGrandParent})
  {
    oRegistry.Emplace<scene::Transform>(hEnt);
  }

  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hGrandParent, Vec3(100.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hParent, Vec3(10.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChildA, Vec3(1.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChildB, Vec3(2.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChildC, Vec3(3.0f, 0.0f, 0.0f));
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChildALeaf, Vec3(0.0f, 5.0f, 0.0f));

  // Intrusive list under hParent is head-inserted: hChildC -> hChildB -> hChildA.
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hChildA, hParent));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hChildB, hParent));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hChildC, hParent));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hChildALeaf, hChildA));

  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(NearlyEqual(oRegistry.Get<scene::Transform>(hChildALeaf).WorldPosition(), Vec3(11.0f, 5.0f, 0.0f)));

  // Destroy middle sibling hChildB directly in CRegistry, then reparent hParent under hGrandParent
  // BEFORE calling UpdateWorldTransforms.
  REQUIRE(oRegistry.DestroyEntity(hChildB));
  REQUIRE(scene::CTransformHierarchy::SetParent(oRegistry, hParent, hGrandParent));

  oHierarchy.UpdateWorldTransforms(oRegistry);

  REQUIRE(oRegistry.Get<scene::Transform>(hGrandParent).m_uDepth == 0u);
  REQUIRE(oRegistry.Get<scene::Transform>(hParent).m_uDepth == 1u);
  REQUIRE(oRegistry.Get<scene::Transform>(hChildA).m_uDepth == 2u);
  REQUIRE(oRegistry.Get<scene::Transform>(hChildC).m_uDepth == 2u);
  REQUIRE(oRegistry.Get<scene::Transform>(hChildALeaf).m_uDepth == 3u);

  REQUIRE(NearlyEqual(oRegistry.Get<scene::Transform>(hChildA).WorldPosition(), Vec3(111.0f, 0.0f, 0.0f)));
  REQUIRE(NearlyEqual(oRegistry.Get<scene::Transform>(hChildC).WorldPosition(), Vec3(113.0f, 0.0f, 0.0f)));
  REQUIRE(NearlyEqual(oRegistry.Get<scene::Transform>(hChildALeaf).WorldPosition(), Vec3(111.0f, 5.0f, 0.0f)));

  // Subsequent pass with no changes must remain completely clean.
  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(oHierarchy.LastLocalRecomputeCount() == 0u);
  REQUIRE(oHierarchy.LastWorldRecomputeCount() == 0u);
}

TEST_CASE("F1-02 NullAudioBackend generational handles and ECS scene integration", "[scene][audio]")
{
  audio::CNullAudioBackend oNullAudio;
  audio::IAudioBackend& rAudio = oNullAudio;

  REQUIRE(rAudio.IsNullBackend());
  REQUIRE_FALSE(rAudio.IsInitialized());
  REQUIRE_FALSE(rAudio.CreateSource().IsValid());

  oNullAudio.Reserve(16u);
  REQUIRE(rAudio.Initialize());
  REQUIRE(rAudio.IsInitialized());

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;

  // Listener entity (camera) + emitter entity with Transform, MeshRenderer, ParticleEmitter, AudioSource.
  const ecs::Entity hCamera = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hCamera);
  oRegistry.Emplace<scene::AudioListener>(hCamera, scene::AudioListener{0.85f, true});
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hCamera, Vec3(0.0f, 1.8f, 5.0f));

  const ecs::Entity hTorch = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hTorch);
  oRegistry.Emplace<scene::MeshRenderer>(
      hTorch,
      scene::MeshRenderer{
          scene::MeshHandle::FromParts(0u, 1u),
          scene::MaterialHandle::FromParts(1u, 1u),
          0x1u,
          true,
          true,
          true});
  oRegistry.Emplace<scene::ParticleEmitter>(
      hTorch,
      scene::ParticleEmitter{
          scene::ParticleEmitterHandle::FromParts(0u, 1u),
          scene::ParticleEffectHandle::FromParts(0u, 1u),
          0x1122334455667788ull,
          2.0f,
          true,
          true});

  audio::AudioSourceDesc oDesc{};
  oDesc.m_hClip = scene::AudioClipHandle::FromParts(3u, 1u);
  oDesc.m_fVolume = 0.75f;
  oDesc.m_bLooping = true;
  const scene::AudioSourceHandle hSource1 = rAudio.CreateSource(oDesc);
  REQUIRE(hSource1.IsValid());
  REQUIRE(rAudio.IsSourceValid(hSource1));
  REQUIRE(oNullAudio.ActiveSourceCount() == 1u);

  oRegistry.Emplace<scene::AudioSource>(
      hTorch,
      scene::AudioSource{
          oDesc.m_hClip,
          hSource1,
          0x99AABBCCDDEEFF00ull,
          oDesc.m_fVolume,
          1.0f,
          1.0f,
          30.0f,
          true,
          true,
          true});
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hTorch, Vec3(3.0f, 1.0f, -2.0f));

  oHierarchy.UpdateWorldTransforms(oRegistry);

  // Sync ECS AudioListener and AudioSource transforms to IAudioBackend via multi-component views.
  oRegistry.View<const scene::Transform, const scene::AudioListener>().Each(
      [&rAudio](ecs::Entity, const scene::Transform& _rTr, const scene::AudioListener& _rListener)
      {
        if (_rListener.m_bActive)
        {
          rAudio.SetListenerTransform(
              _rTr.WorldPosition(),
              _rTr.m_qLocalRotation,
              _rListener.m_fMasterVolume);
        }
      });

  oRegistry.View<const scene::Transform, scene::AudioSource>().Each(
      [&rAudio](ecs::Entity, const scene::Transform& _rTr, scene::AudioSource& _rSrc)
      {
        REQUIRE(rAudio.SetSourceTransform(_rSrc.m_hRuntimeSource, _rTr.WorldPosition()));
        if (_rSrc.m_bPlayOnAwake && !rAudio.IsPlaying(_rSrc.m_hRuntimeSource))
        {
          REQUIRE(rAudio.Play(_rSrc.m_hRuntimeSource));
        }
      });

  rAudio.Update(1.0f / 60.0f);

  REQUIRE(NearlyEqual(oNullAudio.ListenerPosition(), Vec3(0.0f, 1.8f, 5.0f)));
  REQUIRE(NearlyEqual(oNullAudio.MasterVolume(), 0.85f));
  REQUIRE(rAudio.IsPlaying(hSource1));
  REQUIRE(oNullAudio.ElapsedSeconds() > 0.01);

  // Generational use-after-free detection on AudioSourceHandle recycling.
  REQUIRE(rAudio.Stop(hSource1));
  REQUIRE_FALSE(rAudio.IsPlaying(hSource1));
  REQUIRE(rAudio.DestroySource(hSource1));
  REQUIRE_FALSE(rAudio.IsSourceValid(hSource1));
  REQUIRE_FALSE(rAudio.Play(hSource1));

  const scene::AudioSourceHandle hSource2 = rAudio.CreateSource(oDesc);
  REQUIRE(hSource2.IsValid());
  REQUIRE(hSource2.Index() == hSource1.Index());
  REQUIRE(hSource2.Generation() != hSource1.Generation());
  REQUIRE_FALSE(rAudio.IsSourceValid(hSource1));
  REQUIRE(rAudio.IsSourceValid(hSource2));

  rAudio.Shutdown();
  REQUIRE_FALSE(rAudio.IsInitialized());
  REQUIRE_FALSE(rAudio.IsSourceValid(hSource2));
}
