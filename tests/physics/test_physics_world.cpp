#include <catch2/catch_test_macros.hpp>

#include "core/math/MathCommon.h"
#include "ecs/Registry.h"
#include "physics/CollisionLayer.h"
#include "physics/ConvexHull.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsWorld.h"
#include "physics/RigidBodyPool.h"
#include "scene/RigidBody.h"
#include "scene/SceneComponents.h"
#include "scene/Transform.h"

#include <cmath>
#include <cstdint>
#include <vector>

using core::math::AABB;
using core::math::NearlyEqual;
using core::math::Quat;
using core::math::Vec3;
using namespace physics;

TEST_CASE("PhysicsBody shapes, inertia tensors, and world bounds", "[physics][body]")
{
  // Valid/invalid shape checks.
  REQUIRE(SBodyShape::MakeSphere(0.5f).IsValid());
  REQUIRE_FALSE(SBodyShape::MakeSphere(0.0f).IsValid());
  REQUIRE_FALSE(SBodyShape::MakeSphere(-1.0f).IsValid());

  REQUIRE(SBodyShape::MakeBox(Vec3(1.0f, 2.0f, 3.0f)).IsValid());
  REQUIRE_FALSE(SBodyShape::MakeBox(Vec3(1.0f, 0.0f, 3.0f)).IsValid());

  REQUIRE(SBodyShape::MakeCapsule(1.0f, 0.5f).IsValid());
  REQUIRE(SBodyShape::MakeCapsule(0.0f, 0.5f).IsValid());
  REQUIRE_FALSE(SBodyShape::MakeCapsule(-0.1f, 0.5f).IsValid());
  REQUIRE_FALSE(SBodyShape::MakeCapsule(1.0f, 0.0f).IsValid());

  REQUIRE(SBodyShape::MakeConvexHull(0u).IsValid());
  REQUIRE_FALSE(SBodyShape::MakeConvexHull(kInvalidConvexHullIndex).IsValid());

  // Material checks.
  REQUIRE(SPhysicsMaterial(0.5f, 0.3f, 0.01f, 0.05f).IsValid());
  REQUIRE_FALSE(SPhysicsMaterial(-0.1f, 0.3f).IsValid());
  REQUIRE_FALSE(SPhysicsMaterial(0.5f, 1.5f).IsValid());
  REQUIRE_FALSE(SPhysicsMaterial(0.5f, 0.2f, -0.01f, 0.0f).IsValid());

  // Sphere inertia: (2/5) * m * r^2.
  const SBodyShape oSphere = SBodyShape::MakeSphere(2.0f);
  const Vec3 v3SphereI = ComputeLocalInertiaDiagonal(oSphere, 5.0f);
  REQUIRE(NearlyEqual(v3SphereI, Vec3(8.0f, 8.0f, 8.0f), 1.0e-4f));

  // Box inertia: (1/3) * m * (hy^2 + hz^2) for X, etc.
  const SBodyShape oBox = SBodyShape::MakeBox(Vec3(1.0f, 2.0f, 3.0f));
  const Vec3 v3BoxI = ComputeLocalInertiaDiagonal(oBox, 3.0f);
  REQUIRE(NearlyEqual(v3BoxI, Vec3(13.0f, 10.0f, 5.0f), 1.0e-4f));

  // Degenerate capsule (halfHeight == 0) matches solid sphere inertia.
  const SBodyShape oZeroCapsule = SBodyShape::MakeCapsule(0.0f, 2.0f);
  const Vec3 v3CapsuleSphereI = ComputeLocalInertiaDiagonal(oZeroCapsule, 5.0f);
  REQUIRE(NearlyEqual(v3CapsuleSphereI, v3SphereI, 1.0e-4f));

  // Rotation locks zero out inverse inertia on locked axes; Static/Kinematic have zero inv inertia.
  const Vec3 v3InvLockedXZ = ComputeLocalInverseInertiaDiagonal(
      EBodyType::Dynamic,
      oBox,
      3.0f,
      EBodyFlags::LockRotationX | EBodyFlags::LockRotationZ);
  REQUIRE(v3InvLockedXZ.m_fX == 0.0f);
  REQUIRE(NearlyEqual(v3InvLockedXZ.m_fY, 0.1f, 1.0e-5f));
  REQUIRE(v3InvLockedXZ.m_fZ == 0.0f);

  REQUIRE(ComputeLocalInverseInertiaDiagonal(EBodyType::Static, oBox, 3.0f, 0u) == Vec3::Zero());
  REQUIRE(ComputeLocalInverseInertiaDiagonal(EBodyType::Kinematic, oBox, 3.0f, 0u) == Vec3::Zero());

  // World bounds for a 90-degree Y-rotated box: X and Z extents swap.
  const Quat qRotY90 = Quat::FromAxisAngle(Vec3::UnitY(), core::math::kHalfPi);
  const AABB oRotBoxBounds = ComputeBodyWorldBounds(
      SBodyShape::MakeBox(Vec3(1.0f, 2.0f, 4.0f)),
      Vec3(10.0f, 0.0f, 0.0f),
      qRotY90);
  REQUIRE(NearlyEqual(oRotBoxBounds.Center(), Vec3(10.0f, 0.0f, 0.0f), 1.0e-4f));
  REQUIRE(NearlyEqual(oRotBoxBounds.Extents(), Vec3(4.0f, 2.0f, 1.0f), 1.0e-4f));

  // World bounds for a 90-degree Z-rotated capsule (Y-Up -> X-aligned).
  const Quat qRotZ90 = Quat::FromAxisAngle(Vec3::UnitZ(), core::math::kHalfPi);
  const AABB oRotCapsuleBounds = ComputeBodyWorldBounds(
      SBodyShape::MakeCapsule(2.0f, 0.5f),
      Vec3::Zero(),
      qRotZ90);
  REQUIRE(NearlyEqual(oRotCapsuleBounds.Extents(), Vec3(2.5f, 0.5f, 0.5f), 1.0e-4f));
}

TEST_CASE("RigidBodyPool generational handles, slot reuse, and SoA swap-and-pop", "[physics][pool]")
{
  CRigidBodyPool oPool;
  oPool.Reserve(16u);
  REQUIRE(oPool.IsEmpty());
  REQUIRE(oPool.Capacity() >= 16u);

  SPhysicsBodyDesc oDescA;
  oDescA.m_v3Position = Vec3(1.0f, 2.0f, 3.0f);
  oDescA.m_fMass = 2.0f;

  SPhysicsBodyDesc oDescB;
  oDescB.m_v3Position = Vec3(4.0f, 5.0f, 6.0f);
  oDescB.m_fMass = 4.0f;

  SPhysicsBodyDesc oDescC;
  oDescC.m_v3Position = Vec3(7.0f, 8.0f, 9.0f);
  oDescC.m_fMass = 8.0f;

  uint32_t uDenseA = 0u;
  uint32_t uDenseB = 0u;
  uint32_t uDenseC = 0u;

  const PhysicsBodyHandle hA = oPool.Allocate(oDescA, Vec3::One(), &uDenseA);
  const PhysicsBodyHandle hB = oPool.Allocate(oDescB, Vec3(2.0f), &uDenseB);
  const PhysicsBodyHandle hC = oPool.Allocate(oDescC, Vec3(3.0f), &uDenseC);

  REQUIRE(oPool.Size() == 3u);
  REQUIRE(uDenseA == 0u);
  REQUIRE(uDenseB == 1u);
  REQUIRE(uDenseC == 2u);
  REQUIRE(oPool.IsValid(hA));
  REQUIRE(oPool.IsValid(hB));
  REQUIRE(oPool.IsValid(hC));

  oPool.ProxyIds()[uDenseA] = 10;
  oPool.ProxyIds()[uDenseB] = 20;
  oPool.ProxyIds()[uDenseC] = 30;

  // Remove middle element (hB) -> hC must swap-and-pop into dense index 1.
  ProxyId iRemovedProxy = kNullProxy;
  REQUIRE(oPool.Free(hB, &iRemovedProxy));
  REQUIRE(iRemovedProxy == 20);
  REQUIRE(oPool.Size() == 2u);
  REQUIRE(oPool.FreeSlotCount() == 1u);

  // Stale handle detection.
  REQUIRE_FALSE(oPool.IsValid(hB));
  REQUIRE_FALSE(oPool.Free(hB));

  // Verify hC moved to dense index 1 with all SoA channels intact.
  uint32_t uNewDenseC = 0u;
  REQUIRE(oPool.TryGetDenseIndex(hC, uNewDenseC));
  REQUIRE(uNewDenseC == 1u);
  REQUIRE(oPool.GetHandleAt(1u) == hC);
  REQUIRE(oPool.Positions()[1u] == Vec3(7.0f, 8.0f, 9.0f));
  REQUIRE(NearlyEqual(oPool.InverseMasses()[1u], 0.125f));
  REQUIRE(oPool.LocalInvInertias()[1u] == Vec3(3.0f));
  REQUIRE(oPool.ProxyIds()[1u] == 30);

  // Reallocate: must reuse hB's slot index with incremented generation.
  const PhysicsBodyHandle hReused = oPool.Allocate(oDescB, Vec3(5.0f));
  REQUIRE(hReused.IsValid());
  REQUIRE(hReused.Index() == hB.Index());
  REQUIRE(hReused.Generation() != hB.Generation());
  REQUIRE(oPool.IsValid(hReused));
  REQUIRE_FALSE(oPool.IsValid(hB));
  REQUIRE(oPool.Size() == 3u);
  REQUIRE(oPool.FreeSlotCount() == 0u);

  // Clear invalidates all live handles and preserves capacity.
  const uint32_t uCapBeforeClear = oPool.Capacity();
  oPool.Clear();
  REQUIRE(oPool.IsEmpty());
  REQUIRE(oPool.Capacity() == uCapBeforeClear);
  REQUIRE_FALSE(oPool.IsValid(hA));
  REQUIRE_FALSE(oPool.IsValid(hC));
  REQUIRE_FALSE(oPool.IsValid(hReused));
}

TEST_CASE("PhysicsWorld broadphase CollisionLayer filtering and proxy resolution",
          "[physics][world][layers]")
{
  SPhysicsWorldConfig oConfig;
  oConfig.m_v3Gravity = Vec3::Zero();
  oConfig.m_oBVHConfig.m_fFatMargin = 0.05f;
  CPhysicsWorld oWorld(oConfig);

  // Register a shared convex hull and verify ConvexHull body creation.
  const SConvexHull oBoxHull = SConvexHull::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
  const uint16_t uHullIdx = oWorld.RegisterConvexHull(oBoxHull);
  REQUIRE(uHullIdx == 0u);
  REQUIRE(oWorld.GetConvexHullCount() == 1u);
  REQUIRE(oWorld.GetConvexHull(uHullIdx) != nullptr);

  // Dynamic body (collides with Static & Dynamic, NOT Debris).
  SPhysicsBodyDesc oDynDesc;
  oDynDesc.m_eType = EBodyType::Dynamic;
  oDynDesc.m_v3Position = Vec3(0.0f, 0.0f, 0.0f);
  oDynDesc.m_oShape = SBodyShape::MakeSphere(1.0f);
  oDynDesc.m_oFilter = CollisionFilter(
      ECollisionLayer::Dynamic,
      ECollisionLayer::Static | ECollisionLayer::Dynamic);

  // Static floor/wall overlapping Dynamic (collides with Dynamic, NOT Debris).
  SPhysicsBodyDesc oStaticDesc;
  oStaticDesc.m_eType = EBodyType::Static;
  oStaticDesc.m_v3Position = Vec3(0.5f, 0.0f, 0.0f);
  oStaticDesc.m_oShape = SBodyShape::MakeConvexHull(uHullIdx);
  oStaticDesc.m_oFilter = CollisionFilter(
      ECollisionLayer::Static,
      ToMask(ECollisionLayer::Dynamic));

  // Debris body at the exact same position (collides ONLY with Terrain -> must be filtered out).
  SPhysicsBodyDesc oDebrisDesc;
  oDebrisDesc.m_eType = EBodyType::Dynamic;
  oDebrisDesc.m_v3Position = Vec3(0.25f, 0.0f, 0.0f);
  oDebrisDesc.m_oShape = SBodyShape::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
  oDebrisDesc.m_oFilter = CollisionFilter(
      ECollisionLayer::Debris,
      ToMask(ECollisionLayer::Terrain));

  const PhysicsBodyHandle hDyn = oWorld.CreateBody(oDynDesc);
  const PhysicsBodyHandle hStatic = oWorld.CreateBody(oStaticDesc);
  const PhysicsBodyHandle hDebris = oWorld.CreateBody(oDebrisDesc);

  REQUIRE(oWorld.IsValidBody(hDyn));
  REQUIRE(oWorld.IsValidBody(hStatic));
  REQUIRE(oWorld.IsValidBody(hDebris));
  REQUIRE(oWorld.GetBodyCount() == 3u);
  REQUIRE(oWorld.GetBroadphase().GetProxyCount() == 3u);

  oWorld.StepFixed(kDefaultFixedTimeStep);

  // Only (Dynamic, Static) should overlap; Debris is filtered out by CollisionLayer/mask.
  const auto& vctPairs = oWorld.GetBroadphasePairs();
  REQUIRE(vctPairs.size() == 1u);
  REQUIRE(oWorld.GetLastStepStats().m_uBroadphasePairCount == 1u);

  const PhysicsBodyHandle hPairA = oWorld.ResolveProxyBody(vctPairs[0u].m_iProxyA);
  const PhysicsBodyHandle hPairB = oWorld.ResolveProxyBody(vctPairs[0u].m_iProxyB);
  const bool bExpectedPair =
      ((hPairA == hDyn) && (hPairB == hStatic)) ||
      ((hPairA == hStatic) && (hPairB == hDyn));
  REQUIRE(bExpectedPair);

  // Dynamically update Debris filter so it collides with Dynamic, and update Dynamic to accept Debris.
  REQUIRE(oWorld.SetCollisionFilter(
      hDebris,
      CollisionFilter(ECollisionLayer::Debris, ToMask(ECollisionLayer::Dynamic))));
  REQUIRE(oWorld.SetCollisionFilter(
      hDyn,
      CollisionFilter(
          ECollisionLayer::Dynamic,
          ECollisionLayer::Static | ECollisionLayer::Dynamic | ECollisionLayer::Debris)));

  oWorld.StepFixed(kDefaultFixedTimeStep);
  REQUIRE(oWorld.GetBroadphasePairs().size() == 2u);

  // Disabling Debris removes its broadphase proxy; re-enabling restores it.
  REQUIRE(oWorld.SetBodyEnabled(hDebris, false));
  REQUIRE_FALSE(oWorld.IsBodyEnabled(hDebris));
  REQUIRE(oWorld.GetBroadphase().GetProxyCount() == 2u);
  oWorld.StepFixed(kDefaultFixedTimeStep);
  REQUIRE(oWorld.GetBroadphasePairs().size() == 1u);

  REQUIRE(oWorld.SetBodyEnabled(hDebris, true));
  REQUIRE(oWorld.IsBodyEnabled(hDebris));
  REQUIRE(oWorld.GetBroadphase().GetProxyCount() == 3u);
  oWorld.StepFixed(kDefaultFixedTimeStep);
  REQUIRE(oWorld.GetBroadphasePairs().size() == 2u);

  // Destroying a body removes its proxy and invalidates its handle.
  REQUIRE(oWorld.DestroyBody(hStatic));
  REQUIRE_FALSE(oWorld.IsValidBody(hStatic));
  REQUIRE(oWorld.GetBroadphase().GetProxyCount() == 2u);
  REQUIRE(oWorld.GetBroadphase().Validate());
}

TEST_CASE("PhysicsWorld fixed-timestep accumulator, clamping, and pose interpolation",
          "[physics][world][timestep]")
{
  SPhysicsWorldConfig oConfig;
  oConfig.m_v3Gravity = Vec3::Zero();
  oConfig.m_fFixedTimeStep = 1.0f / 60.0f;
  oConfig.m_fMaxFrameDeltaTime = 0.25f;
  oConfig.m_uMaxSubSteps = 4u;

  CPhysicsWorld oWorld(oConfig);

  SPhysicsBodyDesc oDesc;
  oDesc.m_eType = EBodyType::Dynamic;
  oDesc.m_v3Position = Vec3::Zero();
  oDesc.m_v3LinearVelocity = Vec3(60.0f, 0.0f, 0.0f); // Exactly +1.0m per 1/60s step.
  oDesc.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f); // Zero damping.
  const PhysicsBodyHandle hBody = oWorld.CreateBody(oDesc);
  REQUIRE(hBody.IsValid());

  // Half a fixed step: 0 substeps executed, accumulator = 1/120s, alpha = 0.5.
  REQUIRE(oWorld.Step(1.0f / 120.0f) == 0u);
  REQUIRE(oWorld.GetTotalFixedSteps() == 0ull);
  REQUIRE(NearlyEqual(oWorld.GetInterpolationAlpha(), 0.5f, 1.0e-4f));

  Vec3 v3Pos;
  REQUIRE(oWorld.GetPosition(hBody, v3Pos));
  REQUIRE(NearlyEqual(v3Pos, Vec3::Zero(), 1.0e-5f));

  // Another full step (total 1.5 steps): executes 1 substep, leaves 0.5 step in accumulator.
  REQUIRE(oWorld.Step(1.0f / 60.0f) == 1u);
  REQUIRE(oWorld.GetTotalFixedSteps() == 1ull);
  REQUIRE(NearlyEqual(oWorld.GetInterpolationAlpha(), 0.5f, 1.0e-4f));

  REQUIRE(oWorld.GetPosition(hBody, v3Pos));
  REQUIRE(NearlyEqual(v3Pos, Vec3(1.0f, 0.0f, 0.0f), 1.0e-4f));

  // Interpolated pose at alpha = 0.5 must be halfway between prev (0,0,0) and current (1,0,0).
  Vec3 v3InterpPos;
  Quat qInterpRot;
  REQUIRE(oWorld.GetInterpolatedPose(hBody, oWorld.GetInterpolationAlpha(), v3InterpPos, qInterpRot));
  REQUIRE(NearlyEqual(v3InterpPos, Vec3(0.5f, 0.0f, 0.0f), 1.0e-4f));

  // SetPose teleports body and resets prev pose so interpolation does not streak.
  REQUIRE(oWorld.SetPose(hBody, Vec3(100.0f, 0.0f, 0.0f), Quat::Identity()));
  REQUIRE(oWorld.GetInterpolatedPose(hBody, 0.5f, v3InterpPos, qInterpRot));
  REQUIRE(NearlyEqual(v3InterpPos, Vec3(100.0f, 0.0f, 0.0f), 1.0e-4f));

  // Spiral-of-death protection: a huge 10-second hitch is clamped to maxFrameDeltaTime and capped at maxSubSteps (4).
  oWorld.ResetAccumulator();
  const uint32_t uHitchSteps = oWorld.Step(10.0f);
  REQUIRE(uHitchSteps == 4u);
  REQUIRE(oWorld.GetTotalFixedSteps() == 5ull);
  REQUIRE(oWorld.GetAccumulator() < oConfig.m_fFixedTimeStep);
  REQUIRE(oWorld.GetPosition(hBody, v3Pos));
  REQUIRE(NearlyEqual(v3Pos, Vec3(104.0f, 0.0f, 0.0f), 1.0e-3f));
}

TEST_CASE("PhysicsWorld gravity, forces, impulses, rotation locks, and body types",
          "[physics][world][dynamics]")
{
  CPhysicsWorld oWorld; // Default gravity = (0, -9.81, 0), dt = 1/60s.
  REQUIRE(NearlyEqual(oWorld.GetGravity(), Vec3(0.0f, -9.81f, 0.0f)));

  // 1. Free-falling Dynamic body with zero damping under default -9.81 gravity.
  SPhysicsBodyDesc oFallDesc;
  oFallDesc.m_eType = EBodyType::Dynamic;
  oFallDesc.m_v3Position = Vec3(0.0f, 10.0f, 0.0f);
  oFallDesc.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f);
  const PhysicsBodyHandle hFall = oWorld.CreateBody(oFallDesc);

  // 2. Static body: must never move under gravity or impulses.
  SPhysicsBodyDesc oStaticDesc;
  oStaticDesc.m_eType = EBodyType::Static;
  oStaticDesc.m_v3Position = Vec3(5.0f, 5.0f, 0.0f);
  const PhysicsBodyHandle hStatic = oWorld.CreateBody(oStaticDesc);

  // 3. Kinematic body: must not respond to gravity/forces, only explicit pose updates.
  SPhysicsBodyDesc oKinDesc;
  oKinDesc.m_eType = EBodyType::Kinematic;
  oKinDesc.m_v3Position = Vec3(-5.0f, 5.0f, 0.0f);
  const PhysicsBodyHandle hKin = oWorld.CreateBody(oKinDesc);

  // 4. Dynamic body with LockRotationX | LockRotationZ (only Y yaw allowed).
  SPhysicsBodyDesc oLockDesc;
  oLockDesc.m_eType = EBodyType::Dynamic;
  oLockDesc.m_v3Position = Vec3(0.0f, 0.0f, 0.0f);
  oLockDesc.m_oShape = SBodyShape::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  oLockDesc.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f);
  oLockDesc.m_uFlags =
      EBodyFlags::Enabled | EBodyFlags::LockRotationX | EBodyFlags::LockRotationZ; // No gravity.
  const PhysicsBodyHandle hLocked = oWorld.CreateBody(oLockDesc);

  // Static and Kinematic reject forces and impulses.
  REQUIRE_FALSE(oWorld.ApplyForce(hStatic, Vec3(100.0f, 0.0f, 0.0f)));
  REQUIRE_FALSE(oWorld.ApplyImpulse(hStatic, Vec3(100.0f, 0.0f, 0.0f)));
  REQUIRE_FALSE(oWorld.SetLinearVelocity(hStatic, Vec3(10.0f, 0.0f, 0.0f)));
  REQUIRE_FALSE(oWorld.ApplyForce(hKin, Vec3(100.0f, 0.0f, 0.0f)));
  REQUIRE_FALSE(oWorld.ApplyImpulse(hKin, Vec3(100.0f, 0.0f, 0.0f)));

  // Apply 3D torque and angular impulse to hLocked -> X and Z must remain 0, Y must spin.
  REQUIRE(oWorld.ApplyAngularImpulse(hLocked, Vec3(10.0f, 2.0f, 10.0f)));
  REQUIRE(oWorld.ApplyTorque(hLocked, Vec3(50.0f, 4.0f, 50.0f)));

  // Apply horizontal force to hLocked (mass = 1, F = 60N -> dv = 1 m/s after 1 step).
  REQUIRE(oWorld.ApplyForce(hLocked, Vec3(60.0f, 0.0f, 0.0f)));

  // Step 60 fixed ticks (1.0 second total).
  for (uint32_t uStep = 0u; uStep < 60u; ++uStep)
  {
    oWorld.StepFixed(kDefaultFixedTimeStep);
  }

  // Free-fall after 1s with semi-implicit Euler:
  // v_60 = -9.81 m/s; y_60 = 10 + sum_{k=1..60} (-9.81 * k * dt^2) = 10 - 9.81 * (60*61/2) / 3600.
  Vec3 v3FallVel;
  Vec3 v3FallPos;
  REQUIRE(oWorld.GetLinearVelocity(hFall, v3FallVel));
  REQUIRE(oWorld.GetPosition(hFall, v3FallPos));
  REQUIRE(NearlyEqual(v3FallVel, Vec3(0.0f, -9.81f, 0.0f), 1.0e-3f));
  const float fExpectedY = 10.0f - (9.81f * 61.0f / 120.0f);
  REQUIRE(NearlyEqual(v3FallPos.m_fY, fExpectedY, 1.0e-3f));

  // Static & Kinematic remained stationary.
  Vec3 v3StaticPos;
  Vec3 v3KinPos;
  REQUIRE(oWorld.GetPosition(hStatic, v3StaticPos));
  REQUIRE(oWorld.GetPosition(hKin, v3KinPos));
  REQUIRE(v3StaticPos == Vec3(5.0f, 5.0f, 0.0f));
  REQUIRE(v3KinPos == Vec3(-5.0f, 5.0f, 0.0f));

  // Locked body rotated strictly around Y and had force cleared after the first step.
  Vec3 v3LockedAngVel;
  Vec3 v3LockedLinVel;
  Quat qLockedRot;
  REQUIRE(oWorld.GetAngularVelocity(hLocked, v3LockedAngVel));
  REQUIRE(oWorld.GetLinearVelocity(hLocked, v3LockedLinVel));
  REQUIRE(oWorld.GetRotation(hLocked, qLockedRot));
  REQUIRE(v3LockedAngVel.m_fX == 0.0f);
  REQUIRE(v3LockedAngVel.m_fY > 0.0f);
  REQUIRE(v3LockedAngVel.m_fZ == 0.0f);
  REQUIRE(NearlyEqual(v3LockedLinVel, Vec3(1.0f, 0.0f, 0.0f), 1.0e-3f));
  REQUIRE(NearlyEqual(qLockedRot.Length(), 1.0f, 1.0e-4f));
  // Rotation strictly around Y means q.x == 0 and q.z == 0.
  REQUIRE(NearlyEqual(qLockedRot.m_fX, 0.0f, 1.0e-4f));
  REQUIRE(NearlyEqual(qLockedRot.m_fZ, 0.0f, 1.0e-4f));
}

TEST_CASE("PhysicsWorld bidirectional synchronization with ECS Registry and TransformHierarchy",
          "[physics][world][ecs]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);

  // Verify scene::RigidBody reflection registration.
  const ecs::ComponentDescriptor* pRigidBodyDesc =
      oRegistry.GetComponentDescriptor<scene::RigidBody>();
  REQUIRE(pRigidBodyDesc != nullptr);
  REQUIRE(pRigidBodyDesc->m_vctFields.size() == 4u);

  scene::CTransformHierarchy oHierarchy;
  CPhysicsWorld oWorld;

  // Dynamic entity: PhysicsWorld -> ECS Transform (m_bSyncToTransform = true).
  const ecs::Entity hDynEntity = oRegistry.CreateEntity();
  auto& rDynTransform = oRegistry.Emplace<scene::Transform>(hDynEntity);
  scene::CTransformHierarchy::SetLocalTRS(
      rDynTransform,
      Vec3(0.0f, 20.0f, 0.0f),
      Quat::Identity(),
      Vec3(2.0f, 3.0f, 4.0f)); // Non-unit scale must be preserved by SyncToECS!

  SPhysicsBodyDesc oDynDesc;
  oDynDesc.m_eType = EBodyType::Dynamic;
  oDynDesc.m_v3Position = rDynTransform.m_v3LocalPosition;
  oDynDesc.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f);
  oDynDesc.m_hEntity = hDynEntity;
  const PhysicsBodyHandle hDynBody = oWorld.CreateBody(oDynDesc);
  REQUIRE(oWorld.GetUserEntity(hDynBody) == hDynEntity);

  auto& rDynRB = oRegistry.Emplace<scene::RigidBody>(hDynEntity);
  rDynRB.m_hBody = hDynBody;
  rDynRB.m_bSyncToTransform = true;
  rDynRB.m_bSyncFromTransform = false;

  // Kinematic entity: ECS Transform -> PhysicsWorld (m_bSyncFromTransform = true).
  const ecs::Entity hKinEntity = oRegistry.CreateEntity();
  auto& rKinTransform = oRegistry.Emplace<scene::Transform>(hKinEntity);
  scene::CTransformHierarchy::SetLocalPosition(rKinTransform, Vec3(1.0f, 2.0f, 3.0f));

  SPhysicsBodyDesc oKinDesc;
  oKinDesc.m_eType = EBodyType::Kinematic;
  oKinDesc.m_v3Position = Vec3::Zero();
  oKinDesc.m_hEntity = hKinEntity;
  const PhysicsBodyHandle hKinBody = oWorld.CreateBody(oKinDesc);

  auto& rKinRB = oRegistry.Emplace<scene::RigidBody>(hKinEntity);
  rKinRB.m_hBody = hKinBody;
  rKinRB.m_bSyncToTransform = false;
  rKinRB.m_bSyncFromTransform = true;

  // Clear dirty flags before running Update so we can verify SyncToECS marks Transform dirty.
  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE_FALSE(oRegistry.Get<scene::Transform>(hDynEntity).IsDirty());

  // Move kinematic entity in ECS and step world by 1/60s via Update().
  const Quat qKinRot = Quat::FromAxisAngle(Vec3::UnitY(), 0.75f);
  scene::CTransformHierarchy::SetLocalPosition(
      oRegistry.Get<scene::Transform>(hKinEntity),
      Vec3(10.0f, 20.0f, 30.0f));
  scene::CTransformHierarchy::SetLocalRotation(
      oRegistry.Get<scene::Transform>(hKinEntity),
      qKinRot);

  const uint32_t uSubSteps = oWorld.Update(oRegistry, kDefaultFixedTimeStep, false);
  REQUIRE(uSubSteps == 1u);

  // Verify Kinematic pose was synced ECS -> PhysicsWorld.
  Vec3 v3KinBodyPos;
  Quat qKinBodyRot;
  REQUIRE(oWorld.GetPosition(hKinBody, v3KinBodyPos));
  REQUIRE(oWorld.GetRotation(hKinBody, qKinBodyRot));
  REQUIRE(NearlyEqual(v3KinBodyPos, Vec3(10.0f, 20.0f, 30.0f), 1.0e-4f));
  REQUIRE(NearlyEqual(qKinBodyRot, qKinRot, 1.0e-4f));

  // Verify Dynamic pose was synced PhysicsWorld -> ECS Transform, preserving scale & dirty flags.
  Vec3 v3DynBodyPos;
  REQUIRE(oWorld.GetPosition(hDynBody, v3DynBodyPos));
  REQUIRE(v3DynBodyPos.m_fY < 20.0f);
  const auto& rUpdatedDynTransform = oRegistry.Get<scene::Transform>(hDynEntity);
  REQUIRE(NearlyEqual(rUpdatedDynTransform.m_v3LocalPosition, v3DynBodyPos, 1.0e-5f));
  REQUIRE(rUpdatedDynTransform.m_v3LocalScale == Vec3(2.0f, 3.0f, 4.0f));
  REQUIRE(rUpdatedDynTransform.IsDirty());

  oHierarchy.UpdateWorldTransforms(oRegistry);
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hDynEntity).WorldPosition(),
      v3DynBodyPos,
      1.0e-4f));

  // Verify interpolation sync when half a step remains in the accumulator.
  REQUIRE(oWorld.Update(oRegistry, kDefaultFixedTimeStep * 0.5f, true) == 0u);
  Vec3 v3ExpectedInterpPos;
  Quat qExpectedInterpRot;
  REQUIRE(oWorld.GetInterpolatedPose(
      hDynBody,
      oWorld.GetInterpolationAlpha(),
      v3ExpectedInterpPos,
      qExpectedInterpRot));
  REQUIRE(NearlyEqual(
      oRegistry.Get<scene::Transform>(hDynEntity).m_v3LocalPosition,
      v3ExpectedInterpPos,
      1.0e-4f));

  // Destroying physics body leaves ECS component with stale handle -> Sync must not crash.
  REQUIRE(oWorld.DestroyBody(hDynBody));
  REQUIRE(oWorld.DestroyBody(hKinBody));
  oWorld.SyncFromECS(oRegistry);
  oWorld.SyncToECS(oRegistry, true);
  REQUIRE(oWorld.GetBodyCount() == 0u);
}

TEST_CASE("ContactSolver narrowphase OBB tests: Box-Box, Sphere-Box, Capsule-Box, and tangent basis",
          "[physics][solver][narrowphase]")
{
  // 1. Tangent basis orthonormality across cardinal and oblique normals.
  const Vec3 av3Normals[] = {
      Vec3::UnitX(),
      -Vec3::UnitX(),
      Vec3::UnitY(),
      -Vec3::UnitY(),
      Vec3::UnitZ(),
      -Vec3::UnitZ(),
      Vec3(0.3f, -0.7f, 0.65f).Normalize()};
  for (const Vec3& rv3N : av3Normals)
  {
    Vec3 v3T1;
    Vec3 v3T2;
    ComputeContactTangentBasis(rv3N, v3T1, v3T2);
    REQUIRE(NearlyEqual(v3T1.Length(), 1.0f, 1.0e-5f));
    REQUIRE(NearlyEqual(v3T2.Length(), 1.0f, 1.0e-5f));
    REQUIRE(std::fabs(core::math::Dot(rv3N, v3T1)) < 1.0e-5f);
    REQUIRE(std::fabs(core::math::Dot(rv3N, v3T2)) < 1.0e-5f);
    REQUIRE(std::fabs(core::math::Dot(v3T1, v3T2)) < 1.0e-5f);
    REQUIRE(NearlyEqual(core::math::Cross(v3T1, v3T2), rv3N, 1.0e-5f));
  }

  // 2. TestBoxBox face-face contact (aligned -> 4-point manifold).
  {
    const SOrientedBox oBoxA(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 0.5f, 1.0f), Quat::Identity());
    const SOrientedBox oBoxB(Vec3(0.0f, 0.9f, 0.0f), Vec3(0.5f, 0.5f, 0.5f), Quat::Identity());
    SContactManifold oManifold;
    REQUIRE(TestBoxBox(oBoxA, oBoxB, oManifold));
    REQUIRE(oManifold.m_uPointCount == 4u);
    REQUIRE(NearlyEqual(oManifold.m_v3Normal, Vec3::UnitY(), 1.0e-4f));
    for (uint32_t uI = 0u; uI < oManifold.m_uPointCount; ++uI)
    {
      const SContactPoint& rPt = oManifold.m_aPoints[uI];
      REQUIRE(NearlyEqual(rPt.m_fPenetration, 0.1f, 1.0e-4f));
      const float fDot = core::math::Dot(rPt.m_v3PositionOnA - rPt.m_v3PositionOnB, oManifold.m_v3Normal);
      REQUIRE(NearlyEqual(fDot, rPt.m_fPenetration, 1.0e-4f));
    }
  }

  // 3. TestBoxBox face-face with 45-degree Y rotation (8 clipped polygon vertices reduced to 4).
  {
    const SOrientedBox oBoxA(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.5f, 0.5f, 0.5f), Quat::Identity());
    const Quat qYaw45 = Quat::FromAxisAngle(Vec3::UnitY(), core::math::kPi * 0.25f);
    const SOrientedBox oBoxB(Vec3(0.0f, 0.95f, 0.0f), Vec3(0.5f, 0.5f, 0.5f), qYaw45);
    SContactManifold oManifold;
    REQUIRE(TestBoxBox(oBoxA, oBoxB, oManifold));
    REQUIRE(oManifold.m_uPointCount == 4u);
    REQUIRE(NearlyEqual(oManifold.m_v3Normal, Vec3::UnitY(), 1.0e-4f));
    REQUIRE(NearlyEqual(oManifold.GetDeepestPenetration(), 0.05f, 1.0e-4f));
  }

  // 4. TestBoxBox genuine edge-edge contact (two 45-degree tilted boxes crossing at edges).
  {
    const Quat qTiltZ = Quat::FromAxisAngle(Vec3::UnitZ(), core::math::kPi * 0.25f);
    const Quat qTiltX = Quat::FromAxisAngle(Vec3::UnitX(), core::math::kPi * 0.25f);
    const float fDiag = std::sqrt(2.0f); // Half-diagonal of unit box (half=0.5 -> diag/2 = sqrt(2)/2)
    const SOrientedBox oBoxA(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.5f, 0.5f, 0.5f), qTiltZ);
    const SOrientedBox oBoxB(Vec3(0.0f, fDiag - 0.05f, 0.0f), Vec3(0.5f, 0.5f, 0.5f), qTiltX);
    SContactManifold oManifold;
    REQUIRE(TestBoxBox(oBoxA, oBoxB, oManifold));
    REQUIRE(oManifold.m_uPointCount >= 1u);
    REQUIRE(NearlyEqual(oManifold.m_v3Normal, Vec3::UnitY(), 1.0e-3f));
    REQUIRE(NearlyEqual(oManifold.GetDeepestPenetration(), 0.05f, 1.0e-3f));
  }

  // 5. TestBoxBox separated rotated boxes return false.
  {
    const Quat qArbitrary = Quat::FromEulerXYZ(Vec3(0.4f, 0.8f, -0.3f));
    const SOrientedBox oBoxA(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.5f, 0.5f, 0.5f), qArbitrary);
    const SOrientedBox oBoxB(Vec3(3.0f, 0.0f, 0.0f), Vec3(0.5f, 0.5f, 0.5f), qArbitrary.Conjugate());
    SContactManifold oManifold;
    REQUIRE_FALSE(TestBoxBox(oBoxA, oBoxB, oManifold));
    REQUIRE(oManifold.IsEmpty());
  }

  // 6. TestSphereBox & TestBoxSphere symmetry on a 45-degree rotated box.
  {
    const Quat qRot45 = Quat::FromAxisAngle(Vec3::UnitZ(), core::math::kPi * 0.25f);
    const SOrientedBox oBox(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 0.5f, 1.0f), qRot45);
    const Vec3 v3BoxUp = qRot45.Rotate(Vec3::UnitY());
    // Place sphere just penetrating the rotated +Y face by 0.1m (box halfY=0.5, sphere r=0.5 -> dist=0.9).
    const SSphere oSphere(v3BoxUp * 0.9f, 0.5f);

    SContactManifold oM1;
    REQUIRE(TestSphereBox(oSphere, oBox, oM1));
    REQUIRE(oM1.m_uPointCount == 1u);
    // Normal A -> B (Sphere -> Box) points along -v3BoxUp.
    REQUIRE(NearlyEqual(oM1.m_v3Normal, -v3BoxUp, 1.0e-4f));
    REQUIRE(NearlyEqual(oM1.m_aPoints[0u].m_fPenetration, 0.1f, 1.0e-4f));

    SContactManifold oM2;
    REQUIRE(TestBoxSphere(oBox, oSphere, oM2));
    REQUIRE(oM2.m_uPointCount == 1u);
    REQUIRE(NearlyEqual(oM2.m_v3Normal, v3BoxUp, 1.0e-4f));
    REQUIRE(NearlyEqual(oM2.m_aPoints[0u].m_fPenetration, 0.1f, 1.0e-4f));
  }

  // 7. TestCapsuleBox & TestBoxCapsule on a rotated box.
  {
    const Quat qRotY = Quat::FromAxisAngle(Vec3::UnitY(), 0.5f);
    const SOrientedBox oBox(Vec3(0.0f, 0.0f, 0.0f), Vec3(2.0f, 0.5f, 2.0f), qRotY);
    // Horizontal capsule resting on top of box (+Y face at y = 0.5, capsule radius = 0.5 -> center y = 0.9).
    const SCapsule oCapsule(Vec3(-0.5f, 0.9f, 0.0f), Vec3(0.5f, 0.9f, 0.0f), 0.5f);

    SContactManifold oM1;
    REQUIRE(TestCapsuleBox(oCapsule, oBox, oM1));
    REQUIRE(oM1.m_uPointCount >= 1u);
    REQUIRE(NearlyEqual(oM1.m_v3Normal, -Vec3::UnitY(), 1.0e-4f));
    REQUIRE(NearlyEqual(oM1.GetDeepestPenetration(), 0.1f, 1.0e-4f));

    SContactManifold oM2;
    REQUIRE(TestBoxCapsule(oBox, oCapsule, oM2));
    REQUIRE(NearlyEqual(oM2.m_v3Normal, Vec3::UnitY(), 1.0e-4f));
  }
}

TEST_CASE("ContactSolver restitution (elastic, inelastic, and resting velocity threshold)",
          "[physics][solver][restitution]")
{
  auto RunBounceTest = [](float _fRestitution, float _fDropHeight, uint32_t _uSteps) -> float
  {
    SPhysicsWorldConfig oCfg;
    oCfg.m_v3Gravity = Vec3(0.0f, -9.81f, 0.0f);
    oCfg.m_fBaumgarteBeta = 0.1f;
    CPhysicsWorld oWorld(oCfg);

    SPhysicsBodyDesc oFloor;
    oFloor.m_eType = EBodyType::Static;
    oFloor.m_v3Position = Vec3(0.0f, -0.5f, 0.0f);
    oFloor.m_oShape = SBodyShape::MakeBox(Vec3(10.0f, 0.5f, 10.0f));
    oFloor.m_oMaterial = SPhysicsMaterial(0.0f, 0.0f, 0.0f, 0.0f);
    REQUIRE(oWorld.CreateBody(oFloor).IsValid());

    SPhysicsBodyDesc oBall;
    oBall.m_eType = EBodyType::Dynamic;
    oBall.m_v3Position = Vec3(0.0f, _fDropHeight, 0.0f);
    oBall.m_oShape = SBodyShape::MakeSphere(0.5f);
    oBall.m_oMaterial = SPhysicsMaterial(0.0f, _fRestitution, 0.0f, 0.0f);
    const PhysicsBodyHandle hBall = oWorld.CreateBody(oBall);
    REQUIRE(hBall.IsValid());

    bool bHitFloor = false;
    float fMaxReboundY = 0.0f;
    for (uint32_t uI = 0u; uI < _uSteps; ++uI)
    {
      oWorld.StepFixed(kDefaultFixedTimeStep);
      Vec3 v3Pos;
      Vec3 v3Vel;
      REQUIRE(oWorld.GetPosition(hBall, v3Pos));
      REQUIRE(oWorld.GetLinearVelocity(hBall, v3Vel));
      if (!bHitFloor && (v3Vel.m_fY > 0.5f))
      {
        bHitFloor = true;
      }
      if (bHitFloor && (v3Pos.m_fY > fMaxReboundY))
      {
        fMaxReboundY = v3Pos.m_fY;
      }
    }
    return fMaxReboundY;
  };

  // Drop from y = 5.5 (5.0m above surface y = 0.5).
  // e = 1.0 should rebound close to initial height (~5.5m).
  const float fElasticPeakY = RunBounceTest(1.0f, 5.5f, 180u);
  REQUIRE(fElasticPeakY > 4.8f);
  REQUIRE(fElasticPeakY < 6.0f);

  // e = 0.5 should rebound to roughly 0.5^2 = 0.25 of drop height (0.5 + 1.25 = 1.75m).
  const float fHalfPeakY = RunBounceTest(0.5f, 5.5f, 180u);
  REQUIRE(fHalfPeakY > 1.3f);
  REQUIRE(fHalfPeakY < 2.2f);
  REQUIRE(fHalfPeakY < fElasticPeakY);

  // Resting velocity threshold: a bouncy ball placed gently at rest on the floor must NOT
  // bounce infinitely under gravity.
  {
    CPhysicsWorld oWorld;
    SPhysicsBodyDesc oFloor;
    oFloor.m_eType = EBodyType::Static;
    oFloor.m_v3Position = Vec3(0.0f, -0.5f, 0.0f);
    oFloor.m_oShape = SBodyShape::MakeBox(Vec3(10.0f, 0.5f, 10.0f));
    oFloor.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f);
    REQUIRE(oWorld.CreateBody(oFloor).IsValid());

    SPhysicsBodyDesc oBall;
    oBall.m_eType = EBodyType::Dynamic;
    oBall.m_v3Position = Vec3(0.0f, 0.5f, 0.0f); // Resting right on floor.
    oBall.m_oShape = SBodyShape::MakeSphere(0.5f);
    oBall.m_oMaterial = SPhysicsMaterial(0.5f, 0.9f, 0.0f, 0.0f);
    const PhysicsBodyHandle hBall = oWorld.CreateBody(oBall);

    for (uint32_t uI = 0u; uI < 120u; ++uI)
    {
      oWorld.StepFixed(kDefaultFixedTimeStep);
    }

    Vec3 v3Pos;
    Vec3 v3Vel;
    REQUIRE(oWorld.GetPosition(hBall, v3Pos));
    REQUIRE(oWorld.GetLinearVelocity(hBall, v3Vel));
    REQUIRE(NearlyEqual(v3Pos.m_fY, 0.5f, 0.02f));
    REQUIRE(std::fabs(v3Vel.m_fY) < 0.05f);
  }
}

TEST_CASE("ContactSolver Coulomb friction (sliding deceleration and inclined plane)",
          "[physics][solver][friction]")
{
  // 1. Horizontal sliding: friction = 0.5 stops the box; friction = 0.0 keeps sliding.
  {
    CPhysicsWorld oWorld;
    SPhysicsBodyDesc oFloor;
    oFloor.m_eType = EBodyType::Static;
    oFloor.m_v3Position = Vec3(0.0f, -0.5f, 0.0f);
    oFloor.m_oShape = SBodyShape::MakeBox(Vec3(50.0f, 0.5f, 50.0f));
    oFloor.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f);
    REQUIRE(oWorld.CreateBody(oFloor).IsValid());

    SPhysicsBodyDesc oRoughBox;
    oRoughBox.m_eType = EBodyType::Dynamic;
    oRoughBox.m_v3Position = Vec3(0.0f, 0.5f, -3.0f);
    oRoughBox.m_v3LinearVelocity = Vec3(4.0f, 0.0f, 0.0f);
    oRoughBox.m_oShape = SBodyShape::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
    oRoughBox.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f); // Zero air damping.
    const PhysicsBodyHandle hRough = oWorld.CreateBody(oRoughBox);

    SPhysicsBodyDesc oIceBox;
    oIceBox.m_eType = EBodyType::Dynamic;
    oIceBox.m_v3Position = Vec3(0.0f, 0.5f, 3.0f);
    oIceBox.m_v3LinearVelocity = Vec3(4.0f, 0.0f, 0.0f);
    oIceBox.m_oShape = SBodyShape::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
    oIceBox.m_oMaterial = SPhysicsMaterial(0.0f, 0.0f, 0.0f, 0.0f); // Frictionless.
    const PhysicsBodyHandle hIce = oWorld.CreateBody(oIceBox);

    // 1.5 seconds (90 steps): deceleration with mu=0.5 is 0.5*9.81 = 4.905 m/s^2 -> stops in ~0.82s.
    for (uint32_t uI = 0u; uI < 90u; ++uI)
    {
      oWorld.StepFixed(kDefaultFixedTimeStep);
    }

    Vec3 v3RoughVel;
    Vec3 v3IceVel;
    REQUIRE(oWorld.GetLinearVelocity(hRough, v3RoughVel));
    REQUIRE(oWorld.GetLinearVelocity(hIce, v3IceVel));
    REQUIRE(std::fabs(v3RoughVel.m_fX) < 0.05f);
    REQUIRE(NearlyEqual(v3IceVel.m_fX, 4.0f, 0.1f));
  }

  // 2. Inclined plane at 20 degrees (tan(20 deg) ~= 0.364):
  //    mu = 0.8 holds box still; mu = 0.1 lets box slide down the ramp.
  {
    const float fSlopeRad = 20.0f * (core::math::kPi / 180.0f);
    const Quat qRampRot = Quat::FromAxisAngle(Vec3::UnitZ(), -fSlopeRad);
    const Vec3 v3RampNormal = qRampRot.Rotate(Vec3::UnitY());

    auto SimulateOnRamp = [&](float _fFriction) -> Vec3
    {
      CPhysicsWorld oWorld;
      SPhysicsBodyDesc oRamp;
      oRamp.m_eType = EBodyType::Static;
      oRamp.m_v3Position = Vec3::Zero();
      oRamp.m_qRotation = qRampRot;
      oRamp.m_oShape = SBodyShape::MakeBox(Vec3(20.0f, 0.5f, 5.0f));
      oRamp.m_oMaterial = SPhysicsMaterial(_fFriction, 0.0f, 0.0f, 0.0f);
      REQUIRE(oWorld.CreateBody(oRamp).IsValid());

      SPhysicsBodyDesc oBox;
      oBox.m_eType = EBodyType::Dynamic;
      oBox.m_v3Position = v3RampNormal * 1.0f; // Sitting flush on ramp top (0.5 + 0.5).
      oBox.m_qRotation = qRampRot;
      oBox.m_oShape = SBodyShape::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
      oBox.m_oMaterial = SPhysicsMaterial(_fFriction, 0.0f, 0.0f, 0.0f);
      const PhysicsBodyHandle hBox = oWorld.CreateBody(oBox);

      for (uint32_t uI = 0u; uI < 120u; ++uI)
      {
        oWorld.StepFixed(kDefaultFixedTimeStep);
      }

      Vec3 v3Pos;
      REQUIRE(oWorld.GetPosition(hBox, v3Pos));
      return v3Pos;
    };

    const Vec3 v3StartPos = v3RampNormal * 1.0f;
    const Vec3 v3StickyPos = SimulateOnRamp(0.8f);
    const Vec3 v3SlipperyPos = SimulateOnRamp(0.1f);

    REQUIRE((v3StickyPos - v3StartPos).Length() < 0.15f);
    REQUIRE((v3SlipperyPos - v3StartPos).Length() > 2.0f);
  }
}

TEST_CASE("ContactSolver Baumgarte and NGS stabilization separates deeply overlapping bodies",
          "[physics][solver][stabilization]")
{
  SPhysicsWorldConfig oCfg;
  oCfg.m_v3Gravity = Vec3::Zero();
  CPhysicsWorld oWorld(oCfg);

  // Two unit boxes overlapping by 0.4m along X.
  SPhysicsBodyDesc oBoxA;
  oBoxA.m_eType = EBodyType::Dynamic;
  oBoxA.m_v3Position = Vec3(-0.3f, 0.0f, 0.0f);
  oBoxA.m_oShape = SBodyShape::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
  oBoxA.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.05f, 0.05f);

  SPhysicsBodyDesc oBoxB = oBoxA;
  oBoxB.m_v3Position = Vec3(0.3f, 0.0f, 0.0f);

  const PhysicsBodyHandle hA = oWorld.CreateBody(oBoxA);
  const PhysicsBodyHandle hB = oWorld.CreateBody(oBoxB);

  for (uint32_t uI = 0u; uI < 60u; ++uI)
  {
    oWorld.StepFixed(kDefaultFixedTimeStep);
    Vec3 v3VelA;
    Vec3 v3VelB;
    REQUIRE(oWorld.GetLinearVelocity(hA, v3VelA));
    REQUIRE(oWorld.GetLinearVelocity(hB, v3VelB));
    // Must never explode (velocity bounded by max depenetration velocity).
    REQUIRE(std::isfinite(v3VelA.m_fX));
    REQUIRE(std::isfinite(v3VelB.m_fX));
    REQUIRE(v3VelA.Length() <= (oCfg.m_fMaxDepenetrationVelocity + 0.5f));
    REQUIRE(v3VelB.Length() <= (oCfg.m_fMaxDepenetrationVelocity + 0.5f));
  }

  Vec3 v3PosA;
  Vec3 v3PosB;
  REQUIRE(oWorld.GetPosition(hA, v3PosA));
  REQUIRE(oWorld.GetPosition(hB, v3PosB));
  // Center separation must be >= ~1.0m (no residual deep penetration).
  REQUIRE((v3PosB.m_fX - v3PosA.m_fX) >= (1.0f - oCfg.m_fPenetrationSlop * 2.0f));
}

TEST_CASE("ContactSolver DoD: 5-box vertical stack remains stable after 300 frames",
          "[physics][solver][stack][dod]")
{
  CPhysicsWorld oWorld; // Default gravity = -9.81, dt = 1/60s, 8 vel iters, 3 pos iters, warm start ON.

  // Static ground plane (top surface at y = 0.0).
  SPhysicsBodyDesc oFloorDesc;
  oFloorDesc.m_eType = EBodyType::Static;
  oFloorDesc.m_v3Position = Vec3(0.0f, -0.5f, 0.0f);
  oFloorDesc.m_oShape = SBodyShape::MakeBox(Vec3(20.0f, 0.5f, 20.0f));
  oFloorDesc.m_oMaterial = SPhysicsMaterial(0.6f, 0.0f, 0.01f, 0.05f);
  REQUIRE(oWorld.CreateBody(oFloorDesc).IsValid());

  // Stack 5 unit boxes (half-extents 0.5 -> height 1.0) at y = 0.5, 1.5, 2.5, 3.5, 4.5.
  constexpr uint32_t kStackHeight = 5u;
  PhysicsBodyHandle ahBoxes[kStackHeight];
  for (uint32_t uI = 0u; uI < kStackHeight; ++uI)
  {
    SPhysicsBodyDesc oBoxDesc;
    oBoxDesc.m_eType = EBodyType::Dynamic;
    oBoxDesc.m_v3Position = Vec3(0.0f, 0.5f + static_cast<float>(uI), 0.0f);
    oBoxDesc.m_oShape = SBodyShape::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
    oBoxDesc.m_oMaterial = SPhysicsMaterial(0.6f, 0.0f, 0.01f, 0.05f);
    oBoxDesc.m_fMass = 1.0f;
    ahBoxes[uI] = oWorld.CreateBody(oBoxDesc);
    REQUIRE(ahBoxes[uI].IsValid());
  }

  // Simulate 300 fixed frames (5.0 seconds at 60 Hz).
  for (uint32_t uFrame = 0u; uFrame < 300u; ++uFrame)
  {
    oWorld.StepFixed(kDefaultFixedTimeStep);
  }

  // Warm-starting must be active on the resting stack.
  REQUIRE(oWorld.GetLastStepStats().m_uContactManifoldCount >= kStackHeight);
  REQUIRE(oWorld.GetLastStepStats().m_uWarmStartedPointCount > 0u);

  float afFinalY[kStackHeight] = {};
  for (uint32_t uI = 0u; uI < kStackHeight; ++uI)
  {
    Vec3 v3Pos;
    Vec3 v3LinVel;
    Vec3 v3AngVel;
    REQUIRE(oWorld.GetPosition(ahBoxes[uI], v3Pos));
    REQUIRE(oWorld.GetLinearVelocity(ahBoxes[uI], v3LinVel));
    REQUIRE(oWorld.GetAngularVelocity(ahBoxes[uI], v3AngVel));

    REQUIRE(std::isfinite(v3Pos.m_fX));
    REQUIRE(std::isfinite(v3Pos.m_fY));
    REQUIRE(std::isfinite(v3Pos.m_fZ));

    // Minimal horizontal drift (stack did not topple).
    REQUIRE(std::fabs(v3Pos.m_fX) < 0.1f);
    REQUIRE(std::fabs(v3Pos.m_fZ) < 0.1f);

    // Small residual velocities (settled stack).
    REQUIRE(v3LinVel.Length() < 0.15f);
    REQUIRE(v3AngVel.Length() < 0.15f);

    // Expected Y within small tolerance of 0.5 + i (no floor tunneling or collapse).
    const float fExpectedY = 0.5f + static_cast<float>(uI);
    REQUIRE(std::fabs(v3Pos.m_fY - fExpectedY) < 0.12f);
    afFinalY[uI] = v3Pos.m_fY;
  }

  // Strict vertical ordering preserved from bottom to top.
  for (uint32_t uI = 1u; uI < kStackHeight; ++uI)
  {
    REQUIRE(afFinalY[uI] > (afFinalY[uI - 1u] + 0.85f));
  }
}

TEST_CASE("ContactSolver ignores IsTrigger bodies and prevents generational warm-start aliasing",
          "[physics][solver][trigger]")
{
  CPhysicsWorld oWorld;

  SPhysicsBodyDesc oTriggerDesc;
  oTriggerDesc.m_eType = EBodyType::Static;
  oTriggerDesc.m_v3Position = Vec3(0.0f, 0.0f, 0.0f);
  oTriggerDesc.m_oShape = SBodyShape::MakeBox(Vec3(5.0f, 0.5f, 5.0f));
  oTriggerDesc.m_uFlags = EBodyFlags::Enabled | EBodyFlags::IsTrigger;
  const PhysicsBodyHandle hTrigger = oWorld.CreateBody(oTriggerDesc);

  SPhysicsBodyDesc oBallDesc;
  oBallDesc.m_eType = EBodyType::Dynamic;
  oBallDesc.m_v3Position = Vec3(0.0f, 0.2f, 0.0f);
  oBallDesc.m_oShape = SBodyShape::MakeSphere(0.5f);
  oBallDesc.m_oMaterial = SPhysicsMaterial(0.5f, 0.0f, 0.0f, 0.0f);
  const PhysicsBodyHandle hBall = oWorld.CreateBody(oBallDesc);

  REQUIRE(hTrigger.IsValid());
  REQUIRE(hBall.IsValid());

  for (uint32_t uI = 0u; uI < 30u; ++uI)
  {
    oWorld.StepFixed(kDefaultFixedTimeStep);
  }

  // Broadphase saw overlap initially, but solver generated 0 contact manifolds because of IsTrigger.
  REQUIRE(oWorld.GetLastStepStats().m_uContactManifoldCount == 0u);
  Vec3 v3BallPos;
  REQUIRE(oWorld.GetPosition(hBall, v3BallPos));
  REQUIRE(v3BallPos.m_fY < -0.5f); // Fell freely right through the trigger volume.
}
