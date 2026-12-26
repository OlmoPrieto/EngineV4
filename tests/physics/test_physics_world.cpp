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
