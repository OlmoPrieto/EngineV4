#include <catch2/catch_test_macros.hpp>

#include "core/math/MathCommon.h"
#include "physics/CollisionLayer.h"
#include "physics/ConvexHull.h"
#include "physics/DynamicBVH.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsQueries.h"
#include "physics/PhysicsWorld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using core::math::AABB;
using core::math::Dot;
using core::math::NearlyEqual;
using core::math::Quat;
using core::math::Vec3;
using namespace physics;

namespace
{

class CXorshift32
{
public:
  explicit CXorshift32(uint32_t _uSeed) noexcept
    : m_uState(_uSeed != 0u ? _uSeed : 0xA341316Cu)
  {
  }

  uint32_t NextU32() noexcept
  {
    uint32_t uX = m_uState;
    uX ^= (uX << 13u);
    uX ^= (uX >> 17u);
    uX ^= (uX << 5u);
    m_uState = uX;
    return uX;
  }

  float NextUnitFloat() noexcept
  {
    return static_cast<float>(NextU32() & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
  }

  float NextRange(float _fMin, float _fMax) noexcept
  {
    return _fMin + ((_fMax - _fMin) * NextUnitFloat());
  }

private:
  uint32_t m_uState;
};

} // namespace

TEST_CASE("SRay, SCapsuleSweep, and SQueryFilter validation & helpers", "[physics][queries]")
{
  // SRay::FromSegment and IsValid.
  const SRay oSegRay = SRay::FromSegment(Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 1.0f, -10.0f));
  REQUIRE(oSegRay.IsValid());
  REQUIRE(NearlyEqual(oSegRay.m_v3Direction, Vec3(0.0f, 0.0f, -1.0f), 1.0e-5f));
  REQUIRE(NearlyEqual(oSegRay.m_fMaxDistance, 10.0f, 1.0e-5f));
  REQUIRE(NearlyEqual(oSegRay.PointAt(4.0f), Vec3(0.0f, 1.0f, -4.0f), 1.0e-5f));

  const SRay oZeroSeg = SRay::FromSegment(Vec3(1.0f, 2.0f, 3.0f), Vec3(1.0f, 2.0f, 3.0f));
  REQUIRE(oZeroSeg.IsValid());
  REQUIRE(oZeroSeg.m_fMaxDistance == 0.0f);

  const float fNan = std::numeric_limits<float>::quiet_NaN();
  REQUIRE_FALSE(SRay(Vec3::Zero(), Vec3::Zero(), 10.0f).IsValid());
  REQUIRE_FALSE(SRay(Vec3::Zero(), Vec3::UnitX(), -1.0f).IsValid());
  REQUIRE_FALSE(SRay(Vec3(fNan, 0.0f, 0.0f), Vec3::UnitX(), 10.0f).IsValid());
  REQUIRE_FALSE(SRay(Vec3::Zero(), Vec3::UnitX(), fNan).IsValid());

  // SCapsuleSweep::FromDisplacement and IsValid.
  const SCapsule oCap(Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 2.0f, 0.0f), 0.5f);
  const SCapsuleSweep oSweep = SCapsuleSweep::FromDisplacement(oCap, Vec3(0.0f, -4.0f, 0.0f), 0.05f);
  REQUIRE(oSweep.IsValid());
  REQUIRE(NearlyEqual(oSweep.m_v3Direction, Vec3(0.0f, -1.0f, 0.0f), 1.0e-5f));
  REQUIRE(NearlyEqual(oSweep.m_fMaxDistance, 4.0f, 1.0e-5f));
  REQUIRE(NearlyEqual(oSweep.m_fSkinWidth, 0.05f, 1.0e-5f));

  Vec3 v3Origin;
  Vec3 v3HalfExtents;
  oSweep.ComputeBroadphaseOriginAndExtents(v3Origin, v3HalfExtents);
  REQUIRE(NearlyEqual(v3Origin, Vec3(0.0f, 1.5f, 0.0f), 1.0e-5f));
  REQUIRE(NearlyEqual(v3HalfExtents, Vec3(0.55f, 1.05f, 0.55f), 1.0e-5f));

  const SCapsuleSweep oZeroSweep = SCapsuleSweep::FromDisplacement(oCap, Vec3::Zero());
  REQUIRE(oZeroSweep.IsValid());
  REQUIRE(oZeroSweep.m_fMaxDistance == 0.0f);

  REQUIRE_FALSE(SCapsuleSweep(oCap, Vec3::Zero(), 2.0f).IsValid());
  REQUIRE_FALSE(SCapsuleSweep(oCap, Vec3::UnitY(), -0.5f).IsValid());
  REQUIRE_FALSE(SCapsuleSweep(oCap, Vec3::UnitY(), 2.0f, -0.01f).IsValid());
  REQUIRE_FALSE(SCapsuleSweep(oCap, Vec3(fNan, 0.0f, 0.0f), 2.0f).IsValid());
}

TEST_CASE("Standalone narrowphase raycasts against Sphere, AABB, OBB, Capsule, ConvexHull",
          "[physics][queries][raycast]")
{
  SECTION("RaycastSphere: hit, unnormalized direction, miss, cutoff, initial overlap")
  {
    const SSphere oSphere(Vec3(0.0f, 0.0f, -10.0f), 2.0f);
    SRaycastHit oHit;

    // Unnormalized direction must still measure distance in world meters.
    const SRay oRay(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -5.0f), 20.0f);
    REQUIRE(RaycastSphere(oRay, oSphere, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, 8.0f, 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_fFraction, 0.4f, 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Point, Vec3(0.0f, 0.0f, -8.0f), 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 0.0f, 1.0f), 1.0e-4f));

    // Distance cutoff misses.
    REQUIRE_FALSE(RaycastSphere(SRay(Vec3::Zero(), Vec3(0.0f, 0.0f, -1.0f), 7.5f), oSphere, oHit));

    // Off-axis miss.
    REQUIRE_FALSE(RaycastSphere(SRay(Vec3(2.5f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f), oSphere, oHit));

    // Initial overlap (origin inside sphere).
    const SRay oInsideRay(Vec3(0.0f, 1.0f, -10.0f), Vec3(0.0f, 0.0f, -1.0f), 10.0f);
    REQUIRE(RaycastSphere(oInsideRay, oSphere, oHit, true));
    REQUIRE(oHit.IsInitialOverlap());
    REQUIRE(oHit.m_fDistance == 0.0f);
    REQUIRE(oHit.m_fFraction == 0.0f);
    REQUIRE(NearlyEqual(oHit.m_v3Point, oInsideRay.m_v3Origin, 1.0e-5f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), 1.0e-4f));

    // Ignored when _bHitInitialOverlap == false.
    REQUIRE_FALSE(RaycastSphere(oInsideRay, oSphere, oHit, false));
  }

  SECTION("RaycastAABB and RaycastOrientedBox")
  {
    const SAABB oAABB(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -4.0f));
    SRaycastHit oHit;

    REQUIRE(RaycastAABB(SRay(Vec3(0.0f, 0.25f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 10.0f), oAABB, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, 4.0f, 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Point, Vec3(0.0f, 0.25f, -4.0f), 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 0.0f, 1.0f), 1.0e-4f));

    // Inside AABB.
    REQUIRE(RaycastAABB(SRay(Vec3(0.0f, 0.0f, -5.0f), Vec3::UnitX(), 10.0f), oAABB, oHit, true));
    REQUIRE(oHit.IsInitialOverlap());
    REQUIRE(oHit.m_fDistance == 0.0f);
    REQUIRE_FALSE(RaycastAABB(SRay(Vec3(0.0f, 0.0f, -5.0f), Vec3::UnitX(), 10.0f), oAABB, oHit, false));

    // 45-degree Y-rotated OBB centered at (0, 0, -5) with half-extents (1, 1, 1).
    const Quat qRot45 = Quat::FromAxisAngle(Vec3::UnitY(), core::math::kPi * 0.25f);
    const SOrientedBox oOBB(Vec3(0.0f, 0.0f, -5.0f), Vec3(1.0f, 1.0f, 1.0f), qRot45);
    // Ray along -Z at x = 0 hits the front corner at z = -5 + sqrt(2).
    const float fExpectedDist = 5.0f - std::sqrt(2.0f);
    REQUIRE(RaycastOrientedBox(SRay(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f), oOBB, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, fExpectedDist, 1.0e-3f));
    REQUIRE(Dot(oHit.m_v3Normal, Vec3(0.0f, 0.0f, -1.0f)) < 0.0f);
    REQUIRE(NearlyEqual(oHit.m_v3Normal.Length(), 1.0f, 1.0e-4f));

    // Ray shifted to x = 0.2 hits the +X/+Z tilted face cleanly with normal (+sqrt(0.5), 0, +sqrt(0.5)).
    REQUIRE(RaycastOrientedBox(SRay(Vec3(0.2f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f), oOBB, oHit));
    const float fInvSqrt2 = std::sqrt(0.5f);
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(fInvSqrt2, 0.0f, fInvSqrt2), 1.0e-4f));

    // Miss outside rotated corner.
    REQUIRE_FALSE(RaycastOrientedBox(SRay(Vec3(1.5f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f), oOBB, oHit));
  }

  SECTION("RaycastCapsule: cylinder body, endcaps, degenerate sphere, initial overlap")
  {
    const SCapsule oCap(Vec3(0.0f, -1.0f, -6.0f), Vec3(0.0f, 1.0f, -6.0f), 1.0f);
    SRaycastHit oHit;

    // Cylinder body hit at y = 0.
    REQUIRE(RaycastCapsule(SRay(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f), oCap, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, 5.0f, 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 0.0f, 1.0f), 1.0e-4f));

    // Top hemisphere cap hit from above.
    REQUIRE(RaycastCapsule(SRay(Vec3(0.0f, 5.0f, -6.0f), Vec3(0.0f, -1.0f, 0.0f), 10.0f), oCap, oHit));
    REQUIRE(NearlyEqual(oHit.m_fDistance, 3.0f, 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Point, Vec3(0.0f, 2.0f, -6.0f), 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), 1.0e-4f));

    // Initial overlap.
    REQUIRE(RaycastCapsule(SRay(Vec3(0.2f, 0.0f, -6.0f), Vec3::UnitX(), 5.0f), oCap, oHit, true));
    REQUIRE(oHit.IsInitialOverlap());
    REQUIRE(oHit.m_fDistance == 0.0f);
    REQUIRE_FALSE(RaycastCapsule(SRay(Vec3(0.2f, 0.0f, -6.0f), Vec3::UnitX(), 5.0f), oCap, oHit, false));

    // Degenerate zero-length capsule acts like a sphere.
    const SCapsule oDegCap(Vec3(0.0f, 0.0f, -5.0f), Vec3(0.0f, 0.0f, -5.0f), 1.0f);
    REQUIRE(RaycastCapsule(SRay(Vec3::Zero(), Vec3(0.0f, 0.0f, -1.0f), 10.0f), oDegCap, oHit));
    REQUIRE(NearlyEqual(oHit.m_fDistance, 4.0f, 1.0e-4f));
  }

  SECTION("RaycastConvexHull: box hull & tetrahedron")
  {
    const SConvexHull oBoxHull = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
    const STransformedConvexHull oWorldHull(
        oBoxHull.GetView(),
        SConvexTransform(Vec3(0.0f, 0.0f, -8.0f), Quat::Identity(), Vec3::One()));
    SRaycastHit oHit;

    REQUIRE(RaycastConvexHull(SRay(Vec3(0.2f, -0.3f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f), oWorldHull, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, 7.0f, 2.0e-3f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 0.0f, 1.0f), 1.0e-2f));
    REQUIRE(NearlyEqual(oHit.m_v3Point, Vec3(0.2f, -0.3f, -7.0f), 2.0e-3f));

    // Miss.
    REQUIRE_FALSE(RaycastConvexHull(SRay(Vec3(2.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f), oWorldHull, oHit));

    // Initial overlap.
    REQUIRE(RaycastConvexHull(SRay(Vec3(0.0f, 0.0f, -8.0f), Vec3(0.0f, 0.0f, -1.0f), 10.0f), oWorldHull, oHit, true));
    REQUIRE(oHit.IsInitialOverlap());
    REQUIRE(oHit.m_fDistance == 0.0f);
    REQUIRE_FALSE(RaycastConvexHull(SRay(Vec3(0.0f, 0.0f, -8.0f), Vec3(0.0f, 0.0f, -1.0f), 10.0f), oWorldHull, oHit, false));
  }

  SECTION("RaycastBodyShape respects local offset and rotation")
  {
    const SBodyShape oOffsetSphere = SBodyShape::MakeSphere(1.0f, Vec3(2.0f, 0.0f, 0.0f));
    const Quat qRotY90 = Quat::FromAxisAngle(Vec3::UnitY(), core::math::kHalfPi);
    // Local offset (+2, 0, 0) rotated +90 deg around Y maps to (0, 0, -2) in RH Y-Up.
    SRaycastHit oHit;
    REQUIRE(RaycastBodyShape(
        SRay(Vec3(0.0f, 0.0f, 5.0f), Vec3(0.0f, 0.0f, -1.0f), 20.0f),
        oOffsetSphere,
        Vec3::Zero(),
        qRotY90,
        nullptr,
        oHit));
    REQUIRE(NearlyEqual(oHit.m_fDistance, 6.0f, 1.0e-4f));
    REQUIRE(NearlyEqual(oHit.m_v3Point, Vec3(0.0f, 0.0f, -1.0f), 1.0e-4f));
  }
}

TEST_CASE("Standalone narrowphase capsule sweeps against Sphere, AABB, OBB, Capsule, ConvexHull",
          "[physics][queries][sweep]")
{
  // Vertical capsule centered at (0, 5, 0): segment [4.5, 5.5], radius 0.5 -> bottom at y = 4.0.
  const SCapsule oStartCap(Vec3(0.0f, 4.5f, 0.0f), Vec3(0.0f, 5.5f, 0.0f), 0.5f);

  SECTION("SweepCapsuleSphere: clean hit, skinWidth, miss, initial overlap")
  {
    const SSphere oTarget(Vec3(0.0f, 0.0f, 0.0f), 1.0f); // top at y = 1.0
    const SCapsuleSweep oSweep(oStartCap, Vec3(0.0f, -1.0f, 0.0f), 10.0f);
    SSweepHit oHit;

    REQUIRE(SweepCapsuleSphere(oSweep, oTarget, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    // Capsule bottom at y=4.0 hits sphere top at y=1.0 -> travel distance = 3.0m.
    REQUIRE(NearlyEqual(oHit.m_fDistance, 3.0f, 2.0e-3f));
    REQUIRE(NearlyEqual(oHit.m_fFraction, 0.3f, 2.0e-3f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), 1.0e-2f));
    REQUIRE(NearlyEqual(oHit.m_v3Point, Vec3(0.0f, 1.0f, 0.0f), 2.0e-3f));
    REQUIRE(oHit.m_fPenetrationDepth == 0.0f);

    // With skinWidth = 0.25m, hits 0.25m earlier (distance = 2.75m).
    const SCapsuleSweep oSkinSweep(oStartCap, Vec3(0.0f, -1.0f, 0.0f), 10.0f, 0.25f);
    REQUIRE(SweepCapsuleSphere(oSkinSweep, oTarget, oHit));
    REQUIRE(NearlyEqual(oHit.m_fDistance, 2.75f, 2.0e-3f));

    // Miss when swept horizontally away.
    REQUIRE_FALSE(SweepCapsuleSphere(SCapsuleSweep(oStartCap, Vec3(1.0f, 0.0f, 0.0f), 10.0f), oTarget, oHit));

    // Initial overlap: capsule bottom at y = 0.5 overlaps sphere top at y = 1.0 by 0.5m.
    const SCapsule oOverlapCap(Vec3(0.0f, 1.0f, 0.0f), Vec3(0.0f, 2.0f, 0.0f), 0.5f);
    const SCapsuleSweep oOverlapSweep(oOverlapCap, Vec3(0.0f, -1.0f, 0.0f), 5.0f);
    REQUIRE(SweepCapsuleSphere(oOverlapSweep, oTarget, oHit, true));
    REQUIRE(oHit.IsInitialOverlap());
    REQUIRE(oHit.m_fDistance == 0.0f);
    REQUIRE(oHit.m_fFraction == 0.0f);
    REQUIRE(NearlyEqual(oHit.m_fPenetrationDepth, 0.5f, 1.0e-2f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), 1.0e-2f));

    // Ignored when _bHitInitialOverlap == false.
    REQUIRE_FALSE(SweepCapsuleSphere(oOverlapSweep, oTarget, oHit, false));

    // Zero-distance sweep acts as instantaneous overlap check.
    const SCapsuleSweep oZeroSweep = SCapsuleSweep::FromDisplacement(oOverlapCap, Vec3::Zero());
    REQUIRE(SweepCapsuleSphere(oZeroSweep, oTarget, oHit, true));
    REQUIRE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fPenetrationDepth, 0.5f, 1.0e-2f));
    REQUIRE_FALSE(SweepCapsuleSphere(SCapsuleSweep::FromDisplacement(oStartCap, Vec3::Zero()), oTarget, oHit, true));
  }

  SECTION("SweepCapsuleAABB and SweepCapsuleOrientedBox")
  {
    const SAABB oFloor(Vec3(-5.0f, -1.0f, -5.0f), Vec3(5.0f, 0.0f, 5.0f));
    const SCapsuleSweep oDownSweep(oStartCap, Vec3(0.0f, -1.0f, 0.0f), 10.0f);
    SSweepHit oHit;

    REQUIRE(SweepCapsuleAABB(oDownSweep, oFloor, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, 4.0f, 2.0e-3f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), 1.0e-2f));
    REQUIRE(NearlyEqual(oHit.m_v3Point.m_fY, 0.0f, 2.0e-3f));

    // 45-degree tilted OBB ramp centered at origin.
    const Quat qRamp = Quat::FromAxisAngle(Vec3::UnitZ(), core::math::kPi * 0.25f);
    const SOrientedBox oRamp(Vec3(0.0f, 0.0f, 0.0f), Vec3(4.0f, 0.5f, 4.0f), qRamp);
    REQUIRE(SweepCapsuleOrientedBox(oDownSweep, oRamp, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    const Vec3 v3ExpectedRampNormal = qRamp.Rotate(Vec3::UnitY());
    REQUIRE(NearlyEqual(oHit.m_v3Normal, v3ExpectedRampNormal, 2.0e-2f));
    REQUIRE(Dot(oHit.m_v3Normal, Vec3(0.0f, -1.0f, 0.0f)) < 0.0f);
  }

  SECTION("SweepCapsuleCapsule and SweepCapsuleConvexHull")
  {
    const SCapsule oTargetCap(Vec3(-1.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), 0.5f); // top at y = 0.5
    const SCapsuleSweep oDownSweep(oStartCap, Vec3(0.0f, -1.0f, 0.0f), 10.0f);
    SSweepHit oHit;

    REQUIRE(SweepCapsuleCapsule(oDownSweep, oTargetCap, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, 3.5f, 2.0e-3f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), 1.0e-2f));

    // ConvexHull box centered at (0, 0, 0) with half-extents (2, 1, 2) -> top at y = 1.0.
    const SConvexHull oBoxHull = SConvexHull::MakeBox(Vec3(2.0f, 1.0f, 2.0f));
    const STransformedConvexHull oWorldHull(oBoxHull.GetView(), SConvexTransform::Identity());
    REQUIRE(SweepCapsuleConvexHull(oDownSweep, oWorldHull, oHit));
    REQUIRE_FALSE(oHit.IsInitialOverlap());
    REQUIRE(NearlyEqual(oHit.m_fDistance, 3.0f, 2.0e-3f));
    REQUIRE(NearlyEqual(oHit.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), 1.0e-2f));
  }
}

TEST_CASE("CDynamicBVH QueryRay and QuerySweptAABB vector overloads", "[physics][bvh][queries]")
{
  BVHConfig oCfg{};
  oCfg.m_fFatMargin = 0.0f;
  CDynamicBVH oBvh(oCfg);

  const ProxyId iA = oBvh.CreateProxy(
      AABB(Vec3(-1.0f, -1.0f, -5.0f), Vec3(1.0f, 1.0f, -3.0f)),
      CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll));
  const ProxyId iB = oBvh.CreateProxy(
      AABB(Vec3(-1.0f, -1.0f, -9.0f), Vec3(1.0f, 1.0f, -7.0f)),
      CollisionFilter(ECollisionLayer::Dynamic, kCollisionMaskAll));
  const ProxyId iSide = oBvh.CreateProxy(
      AABB(Vec3(1.5f, -1.0f, -6.0f), Vec3(2.5f, 1.0f, -4.0f)),
      CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll));

  BVHRayInput oRay{};
  oRay.m_v3Origin = Vec3::Zero();
  oRay.m_v3Direction = Vec3(0.0f, 0.0f, -1.0f);
  oRay.m_fMaxDistance = 20.0f;
  oRay.m_uLayerMask = kCollisionMaskAll;

  std::vector<ProxyId> vctHits;
  vctHits.reserve(16u);
  const size_t uCap = vctHits.capacity();

  oBvh.QueryRay(oRay, vctHits);
  REQUIRE(vctHits.capacity() == uCap);
  REQUIRE(vctHits.size() == 2u);
  REQUIRE(std::find(vctHits.begin(), vctHits.end(), iA) != vctHits.end());
  REQUIRE(std::find(vctHits.begin(), vctHits.end(), iB) != vctHits.end());

  // Swept AABB with half-extent X = 2.0 reaches iSide too.
  oBvh.QuerySweptAABB(oRay, Vec3(2.0f, 0.5f, 0.5f), vctHits);
  REQUIRE(vctHits.size() == 3u);
  REQUIRE(std::find(vctHits.begin(), vctHits.end(), iSide) != vctHits.end());

  // Layer mask filters out Dynamic (iB).
  oRay.m_uLayerMask = ToMask(ECollisionLayer::Static);
  oBvh.QuerySweptAABB(oRay, Vec3(2.0f, 0.5f, 0.5f), vctHits);
  REQUIRE(vctHits.size() == 2u);
  REQUIRE(std::find(vctHits.begin(), vctHits.end(), iB) == vctHits.end());

  // Zero-distance instantaneous overlap with two overlapping proxies visits BOTH.
  const ProxyId iOverlap1 = oBvh.CreateProxy(
      AABB(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f)),
      CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll));
  const ProxyId iOverlap2 = oBvh.CreateProxy(
      AABB(Vec3(-0.5f, -0.5f, -0.5f), Vec3(0.5f, 0.5f, 0.5f)),
      CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll));

  BVHRayInput oZeroRay{};
  oZeroRay.m_v3Origin = Vec3::Zero();
  oZeroRay.m_v3Direction = Vec3(0.0f, 0.0f, -1.0f);
  oZeroRay.m_fMaxDistance = 0.0f;
  oZeroRay.m_uLayerMask = kCollisionMaskAll;
  oBvh.QueryRay(oZeroRay, vctHits);
  REQUIRE(vctHits.size() == 2u);
  REQUIRE(std::find(vctHits.begin(), vctHits.end(), iOverlap1) != vctHits.end());
  REQUIRE(std::find(vctHits.begin(), vctHits.end(), iOverlap2) != vctHits.end());
}

TEST_CASE("CPhysicsWorld Raycast & SweepCapsule filtering, triggers, ignoreBody, and All overloads",
          "[physics][world][queries]")
{
  CPhysicsWorld oWorld;

  // Body 1: Trigger sphere at z = -4 (Static layer + IsTrigger flag).
  SPhysicsBodyDesc oDesc1;
  oDesc1.m_eType = EBodyType::Static;
  oDesc1.m_v3Position = Vec3(0.0f, 0.0f, -4.0f);
  oDesc1.m_oShape = SBodyShape::MakeSphere(1.0f);
  oDesc1.m_oFilter = CollisionFilter(ECollisionLayer::Trigger, kCollisionMaskAll);
  oDesc1.m_uFlags = ToBodyFlags(EBodyFlags::Enabled) | ToBodyFlags(EBodyFlags::IsTrigger);
  oDesc1.m_hEntity = ecs::Entity::FromParts(10u, 1u);
  const PhysicsBodyHandle hTrigger = oWorld.CreateBody(oDesc1);

  // Body 2: Dynamic box at z = -8 (Dynamic layer).
  SPhysicsBodyDesc oDesc2;
  oDesc2.m_eType = EBodyType::Dynamic;
  oDesc2.m_v3Position = Vec3(0.0f, 0.0f, -8.0f);
  oDesc2.m_oShape = SBodyShape::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  oDesc2.m_oFilter = CollisionFilter(ECollisionLayer::Dynamic, kCollisionMaskAll);
  oDesc2.m_hEntity = ecs::Entity::FromParts(20u, 1u);
  const PhysicsBodyHandle hDynamicBox = oWorld.CreateBody(oDesc2);

  // Body 3: Static capsule at z = -14 (Static layer).
  SPhysicsBodyDesc oDesc3;
  oDesc3.m_eType = EBodyType::Static;
  oDesc3.m_v3Position = Vec3(0.0f, 0.0f, -14.0f);
  oDesc3.m_oShape = SBodyShape::MakeCapsule(1.0f, 1.0f);
  oDesc3.m_oFilter = CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll);
  oDesc3.m_hEntity = ecs::Entity::FromParts(30u, 1u);
  const PhysicsBodyHandle hStaticCap = oWorld.CreateBody(oDesc3);

  // Body 4: Disabled sphere at z = -2 (must never be hit).
  SPhysicsBodyDesc oDesc4;
  oDesc4.m_eType = EBodyType::Static;
  oDesc4.m_v3Position = Vec3(0.0f, 0.0f, -2.0f);
  oDesc4.m_oShape = SBodyShape::MakeSphere(1.0f);
  oDesc4.m_uFlags = ToBodyFlags(EBodyFlags::None);
  const PhysicsBodyHandle hDisabled = oWorld.CreateBody(oDesc4);
  REQUIRE(hDisabled.IsValid());

  const SRay oRay(Vec3::Zero(), Vec3(0.0f, 0.0f, -1.0f), 30.0f);
  SRaycastHit oHit;

  // 1. Default filter skips triggers and disabled bodies -> hits hDynamicBox at z = -7 (dist 7.0).
  REQUIRE(oWorld.Raycast(oRay, oHit));
  REQUIRE(oHit.m_hBody == hDynamicBox);
  REQUIRE(oHit.m_hEntity == ecs::Entity::FromParts(20u, 1u));
  REQUIRE(oHit.m_uLayerBits == ToMask(ECollisionLayer::Dynamic));
  REQUIRE_FALSE(oHit.IsTrigger());
  REQUIRE(NearlyEqual(oHit.m_fDistance, 7.0f, 1.0e-4f));
  REQUIRE(NearlyEqual(oHit.m_fFraction, 7.0f / 30.0f, 1.0e-4f));

  // 2. Enabling m_bHitTriggers hits hTrigger at z = -3 (dist 3.0) with IsTrigger() == true.
  REQUIRE(oWorld.Raycast(oRay, oHit, SQueryFilter::All()));
  REQUIRE(oHit.m_hBody == hTrigger);
  REQUIRE(oHit.IsTrigger());
  REQUIRE(NearlyEqual(oHit.m_fDistance, 3.0f, 1.0e-4f));

  // 3. Ignoring hDynamicBox with default filter hits hStaticCap at z = -13 (dist 13.0).
  const SQueryFilter oIgnoreDynamic(kCollisionMaskAll, hDynamicBox, false, true);
  REQUIRE(oWorld.Raycast(oRay, oHit, oIgnoreDynamic));
  REQUIRE(oHit.m_hBody == hStaticCap);
  REQUIRE(NearlyEqual(oHit.m_fDistance, 13.0f, 1.0e-4f));

  // 4. Layer mask filtering (Static only -> hStaticCap; Projectile only -> miss).
  REQUIRE(oWorld.Raycast(oRay, oHit, SQueryFilter::FromLayer(ECollisionLayer::Static)));
  REQUIRE(oHit.m_hBody == hStaticCap);
  REQUIRE_FALSE(oWorld.RaycastAny(oRay, SQueryFilter::FromLayer(ECollisionLayer::Projectile)));
  REQUIRE(oWorld.RaycastAny(oRay, SQueryFilter::FromLayer(ECollisionLayer::Dynamic)));

  // 5. RaycastAll (vector sorted & unsorted, span top-K, template callback early-stop).
  std::vector<SRaycastHit> vctHits;
  vctHits.reserve(8u);
  const size_t uCap = vctHits.capacity();
  oWorld.RaycastAll(oRay, vctHits, SQueryFilter::All(), true);
  REQUIRE(vctHits.capacity() == uCap);
  REQUIRE(vctHits.size() == 3u);
  REQUIRE(vctHits[0].m_hBody == hTrigger);
  REQUIRE(vctHits[1].m_hBody == hDynamicBox);
  REQUIRE(vctHits[2].m_hBody == hStaticCap);
  REQUIRE(vctHits[0].m_fDistance < vctHits[1].m_fDistance);
  REQUIRE(vctHits[1].m_fDistance < vctHits[2].m_fDistance);

  // Fixed-capacity span with size 2 sorted -> must keep the 2 closest (hTrigger, hDynamicBox).
  std::array<SRaycastHit, 2> aTopTwo;
#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
  const uint32_t uSpanCount = oWorld.RaycastAll(oRay, aTopTwo, SQueryFilter::All(), true);
#else
  const uint32_t uSpanCount = oWorld.RaycastAll(
      oRay, aTopTwo.data(), static_cast<uint32_t>(aTopTwo.size()), SQueryFilter::All(), true);
#endif
  REQUIRE(uSpanCount == 2u);
  REQUIRE(aTopTwo[0].m_hBody == hTrigger);
  REQUIRE(aTopTwo[1].m_hBody == hDynamicBox);

  // Early-out template callback stops after 1 hit.
  uint32_t uCallbackHits = 0u;
  const uint32_t uReported = oWorld.RaycastAll(
      oRay,
      [&](const SRaycastHit&) noexcept -> bool
      {
        ++uCallbackHits;
        return false;
      },
      SQueryFilter::All());
  REQUIRE(uReported == 1u);
  REQUIRE(uCallbackHits == 1u);

  // 6. SweepCapsule & SweepCapsuleAll with the same scene.
  const SCapsule oPlayerCap(Vec3(0.0f, -0.5f, 0.0f), Vec3(0.0f, 0.5f, 0.0f), 0.5f);
  const SCapsuleSweep oSweep(oPlayerCap, Vec3(0.0f, 0.0f, -1.0f), 30.0f);
  SSweepHit oSweepHit;

  // Default filter skips trigger -> hits hDynamicBox front face at z = -7 -> travel = 6.5m.
  REQUIRE(oWorld.SweepCapsule(oSweep, oSweepHit));
  REQUIRE(oSweepHit.m_hBody == hDynamicBox);
  REQUIRE(NearlyEqual(oSweepHit.m_fDistance, 6.5f, 3.0e-3f));
  REQUIRE(NearlyEqual(oSweepHit.m_fFraction, 6.5f / 30.0f, 3.0e-3f));
  REQUIRE(NearlyEqual(oSweepHit.m_v3Normal, Vec3(0.0f, 0.0f, 1.0f), 1.0e-2f));

  // SweepCapsuleAll sorted with triggers enabled -> 3 hits in ascending distance order.
  std::vector<SSweepHit> vctSweepHits;
  oWorld.SweepCapsuleAll(oSweep, vctSweepHits, SQueryFilter::All(), true);
  REQUIRE(vctSweepHits.size() == 3u);
  REQUIRE(vctSweepHits[0].m_hBody == hTrigger);
  REQUIRE(vctSweepHits[1].m_hBody == hDynamicBox);
  REQUIRE(vctSweepHits[2].m_hBody == hStaticCap);
  REQUIRE(vctSweepHits[0].m_fDistance < vctSweepHits[1].m_fDistance);
  REQUIRE(vctSweepHits[1].m_fDistance < vctSweepHits[2].m_fDistance);

  // SweepCapsuleAny respects layer mask.
  REQUIRE(oWorld.SweepCapsuleAny(oSweep, SQueryFilter::FromLayer(ECollisionLayer::Static)));
  REQUIRE_FALSE(oWorld.SweepCapsuleAny(oSweep, SQueryFilter::FromLayer(ECollisionLayer::Projectile)));
}

TEST_CASE("CPhysicsWorld multi-body Raycast and SweepCapsule exact parity vs brute force",
          "[physics][world][queries][parity]")
{
  CPhysicsWorld oWorld;
  const uint16_t uHullIdx = oWorld.RegisterConvexHull(SConvexHull::MakeBox(Vec3(0.7f, 0.9f, 0.6f)));
  REQUIRE(uHullIdx != kInvalidConvexHullIndex);

  CXorshift32 oRng(0x13579BDFu);
  constexpr uint32_t kNumBodies = 60u;

  struct SBodyRecord
  {
    PhysicsBodyHandle m_hBody;
    SBodyShape m_oShape;
    Vec3 m_v3Pos;
    Quat m_qRot;
    CollisionFilter m_oFilter;
    uint32_t m_uFlags;
  };
  std::vector<SBodyRecord> vctRecords;
  vctRecords.reserve(kNumBodies);

  const ECollisionLayer aeLayers[4] = {
      ECollisionLayer::Static,
      ECollisionLayer::Dynamic,
      ECollisionLayer::Character,
      ECollisionLayer::Trigger};

  for (uint32_t uI = 0u; uI < kNumBodies; ++uI)
  {
    SPhysicsBodyDesc oDesc;
    oDesc.m_eType = EBodyType::Static;
    oDesc.m_v3Position = Vec3(
        oRng.NextRange(-12.0f, 12.0f),
        oRng.NextRange(-6.0f, 6.0f),
        oRng.NextRange(-12.0f, 12.0f));
    oDesc.m_qRotation = Quat::FromAxisAngle(
        Vec3(oRng.NextRange(-1.0f, 1.0f), oRng.NextRange(-1.0f, 1.0f), oRng.NextRange(-1.0f, 1.0f))
            .Normalize(),
        oRng.NextRange(0.0f, core::math::kTwoPi));
    if (oDesc.m_qRotation.LengthSquared() <= core::math::kNormalizeEpsilon)
    {
      oDesc.m_qRotation = Quat::Identity();
    }

    const uint32_t uKind = uI % 4u;
    if (uKind == 0u)
    {
      oDesc.m_oShape = SBodyShape::MakeSphere(oRng.NextRange(0.4f, 1.1f));
    }
    else if (uKind == 1u)
    {
      oDesc.m_oShape = SBodyShape::MakeBox(Vec3(
          oRng.NextRange(0.4f, 1.0f),
          oRng.NextRange(0.4f, 1.0f),
          oRng.NextRange(0.4f, 1.0f)));
    }
    else if (uKind == 2u)
    {
      oDesc.m_oShape = SBodyShape::MakeCapsule(
          oRng.NextRange(0.3f, 0.8f),
          oRng.NextRange(0.3f, 0.7f));
    }
    else
    {
      oDesc.m_oShape = SBodyShape::MakeConvexHull(uHullIdx);
    }

    const ECollisionLayer eLayer = aeLayers[uI % 4u];
    oDesc.m_oFilter = CollisionFilter(eLayer, kCollisionMaskAll);
    oDesc.m_uFlags = ToBodyFlags(EBodyFlags::Enabled) |
                     ((eLayer == ECollisionLayer::Trigger) ? ToBodyFlags(EBodyFlags::IsTrigger) : 0u);

    const PhysicsBodyHandle hBody = oWorld.CreateBody(oDesc);
    REQUIRE(hBody.IsValid());
    vctRecords.push_back(SBodyRecord{
        hBody,
        oDesc.m_oShape,
        oDesc.m_v3Position,
        oDesc.m_qRotation,
        oDesc.m_oFilter,
        oDesc.m_uFlags});
  }

  // Run 40 random raycasts and 25 random capsule sweeps, comparing BVH world query vs brute force.
  const SConvexHull* pHull = oWorld.GetConvexHull(uHullIdx);
  for (uint32_t uQ = 0u; uQ < 40u; ++uQ)
  {
    const Vec3 v3Orig(
        oRng.NextRange(-15.0f, 15.0f),
        oRng.NextRange(-8.0f, 8.0f),
        oRng.NextRange(-15.0f, 15.0f));
    Vec3 v3Dir(
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f));
    if (v3Dir.LengthSquared() < 1.0e-4f)
    {
      v3Dir = Vec3(0.0f, 0.0f, -1.0f);
    }
    const SRay oRay(v3Orig, v3Dir.Normalize(), 30.0f);
    const SQueryFilter oFilter(
        (uQ % 2u == 0u) ? kCollisionMaskAll : (ToMask(ECollisionLayer::Static) | ToMask(ECollisionLayer::Dynamic)),
        vctRecords[uQ % kNumBodies].m_hBody,
        (uQ % 3u == 0u),
        (uQ % 4u != 0u));

    SRaycastHit oWorldHit;
    const bool bWorldHit = oWorld.Raycast(oRay, oWorldHit, oFilter);

    // Brute force reference.
    bool bBruteHit = false;
    SRaycastHit oBruteHit;
    for (const SBodyRecord& rRec : vctRecords)
    {
      if (!oFilter.MatchesBody(rRec.m_hBody, rRec.m_oFilter, rRec.m_uFlags))
      {
        continue;
      }
      SRaycastHit oCand;
      if (RaycastBodyShape(
              oRay,
              rRec.m_oShape,
              rRec.m_v3Pos,
              rRec.m_qRot,
              (rRec.m_oShape.m_eType == EBodyShapeType::ConvexHull) ? pHull : nullptr,
              oCand,
              oFilter.m_bHitInitialOverlap))
      {
        if (!bBruteHit ||
            (oCand.m_fDistance < oBruteHit.m_fDistance) ||
            ((oCand.m_fDistance == oBruteHit.m_fDistance) &&
             (rRec.m_hBody.Raw() < oBruteHit.m_hBody.Raw())))
        {
          oCand.m_hBody = rRec.m_hBody;
          oBruteHit = oCand;
          bBruteHit = true;
        }
      }
    }

    REQUIRE(bWorldHit == bBruteHit);
    if (bWorldHit)
    {
      REQUIRE(NearlyEqual(oWorldHit.m_fDistance, oBruteHit.m_fDistance, 2.0e-3f));
      if (!NearlyEqual(oWorldHit.m_fDistance, 0.0f, 1.0e-4f))
      {
        REQUIRE(oWorldHit.m_hBody == oBruteHit.m_hBody);
      }
    }
  }

  for (uint32_t uQ = 0u; uQ < 25u; ++uQ)
  {
    const Vec3 v3Base(
        oRng.NextRange(-15.0f, 15.0f),
        oRng.NextRange(-8.0f, 8.0f),
        oRng.NextRange(-15.0f, 15.0f));
    const SCapsule oCap(v3Base - Vec3(0.0f, 0.4f, 0.0f), v3Base + Vec3(0.0f, 0.4f, 0.0f), 0.35f);
    Vec3 v3Dir(
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f),
        oRng.NextRange(-1.0f, 1.0f));
    if (v3Dir.LengthSquared() < 1.0e-4f)
    {
      v3Dir = Vec3(0.0f, -1.0f, 0.0f);
    }
    const SCapsuleSweep oSweep(oCap, v3Dir.Normalize(), 25.0f, 0.02f);
    const SQueryFilter oFilter(
        kCollisionMaskAll,
        vctRecords[uQ % kNumBodies].m_hBody,
        (uQ % 2u == 0u),
        (uQ % 3u != 0u));

    SSweepHit oWorldHit;
    const bool bWorldHit = oWorld.SweepCapsule(oSweep, oWorldHit, oFilter);

    bool bBruteHit = false;
    SSweepHit oBruteHit;
    for (const SBodyRecord& rRec : vctRecords)
    {
      if (!oFilter.MatchesBody(rRec.m_hBody, rRec.m_oFilter, rRec.m_uFlags))
      {
        continue;
      }
      SSweepHit oCand;
      if (SweepCapsuleBodyShape(
              oSweep,
              rRec.m_oShape,
              rRec.m_v3Pos,
              rRec.m_qRot,
              (rRec.m_oShape.m_eType == EBodyShapeType::ConvexHull) ? pHull : nullptr,
              oCand,
              oFilter.m_bHitInitialOverlap))
      {
        if (!bBruteHit ||
            (oCand.m_fDistance < oBruteHit.m_fDistance) ||
            ((oCand.m_fDistance == oBruteHit.m_fDistance) &&
             (rRec.m_hBody.Raw() < oBruteHit.m_hBody.Raw())))
        {
          oCand.m_hBody = rRec.m_hBody;
          oBruteHit = oCand;
          bBruteHit = true;
        }
      }
    }

    REQUIRE(bWorldHit == bBruteHit);
    if (bWorldHit)
    {
      REQUIRE(NearlyEqual(oWorldHit.m_fDistance, oBruteHit.m_fDistance, 5.0e-3f));
    }
  }
}
