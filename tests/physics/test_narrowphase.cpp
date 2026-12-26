#include <catch2/catch_test_macros.hpp>

#include "physics/CollisionShapes.h"
#include "physics/ContactManifold.h"
#include "physics/Narrowphase.h"

#include <cmath>
#include <cstdint>
#include <limits>

using core::math::AABB;
using core::math::Dot;
using core::math::NearlyEqual;
using core::math::Vec3;
using namespace physics;

namespace
{

constexpr float kTestTol = 1.0e-4f;

[[nodiscard]] bool IsFiniteVec3(const Vec3& _v3Vec) noexcept
{
  return std::isfinite(_v3Vec.m_fX) &&
         std::isfinite(_v3Vec.m_fY) &&
         std::isfinite(_v3Vec.m_fZ);
}

[[nodiscard]] SCollisionPrimitive TranslatePrimitive(
    const SCollisionPrimitive& _oPrim,
    const Vec3& _v3Offset) noexcept
{
  switch (_oPrim.m_eType)
  {
    case EColliderType::Sphere:
    {
      SSphere oSphere = _oPrim.m_uData.m_oSphere;
      oSphere.m_v3Center += _v3Offset;
      return SCollisionPrimitive::FromSphere(oSphere);
    }
    case EColliderType::AABB:
    {
      SAABB oBox = _oPrim.m_uData.m_oAABB;
      oBox.m_v3Min += _v3Offset;
      oBox.m_v3Max += _v3Offset;
      return SCollisionPrimitive::FromAABB(oBox);
    }
    case EColliderType::Capsule:
    {
      SCapsule oCapsule = _oPrim.m_uData.m_oCapsule;
      oCapsule.m_v3PointA += _v3Offset;
      oCapsule.m_v3PointB += _v3Offset;
      return SCollisionPrimitive::FromCapsule(oCapsule);
    }
  }
  return _oPrim;
}

void VerifyManifoldInvariants(const SContactManifold& _oManifold)
{
  REQUIRE(_oManifold.HasContact());
  REQUIRE_FALSE(_oManifold.IsEmpty());
  REQUIRE(_oManifold.m_uPointCount >= 1u);
  REQUIRE(_oManifold.m_uPointCount <= kMaxManifoldPoints);

  REQUIRE(IsFiniteVec3(_oManifold.m_v3Normal));
  REQUIRE(std::fabs(_oManifold.m_v3Normal.Length() - 1.0f) <= kTestTol);

  for (uint32_t uIdx = 0u; uIdx < _oManifold.m_uPointCount; ++uIdx)
  {
    const SContactPoint& rPt = _oManifold.m_aPoints[uIdx];
    REQUIRE(IsFiniteVec3(rPt.m_v3PositionOnA));
    REQUIRE(IsFiniteVec3(rPt.m_v3PositionOnB));
    REQUIRE(IsFiniteVec3(rPt.m_v3WorldPosition));
    REQUIRE(std::isfinite(rPt.m_fPenetration));
    REQUIRE(rPt.m_fPenetration >= 0.0f);

    const float fProjected = Dot(rPt.m_v3PositionOnA - rPt.m_v3PositionOnB, _oManifold.m_v3Normal);
    REQUIRE(std::fabs(fProjected - rPt.m_fPenetration) <= kTestTol);

    const Vec3 v3ExpectedWorld = (rPt.m_v3PositionOnA + rPt.m_v3PositionOnB) * 0.5f;
    REQUIRE(NearlyEqual(rPt.m_v3WorldPosition, v3ExpectedWorld, kTestTol));
  }
}

void VerifySeparationResolvesOverlap(
    const SCollisionPrimitive& _oPrimA,
    const SCollisionPrimitive& _oPrimB,
    const SContactManifold& _oManifold)
{
  VerifyManifoldInvariants(_oManifold);

  const float fPen = _oManifold.GetDeepestPenetration();
  const Vec3 v3SepOffset = _oManifold.m_v3Normal * (fPen + 1.0e-3f);
  const SCollisionPrimitive oMovedB = TranslatePrimitive(_oPrimB, v3SepOffset);

  SContactManifold oAfter;
  REQUIRE_FALSE(TestPrimitivePair(_oPrimA, oMovedB, oAfter));
  REQUIRE(oAfter.IsEmpty());
}

void VerifyPairSymmetry(
    const SCollisionPrimitive& _oPrimA,
    const SCollisionPrimitive& _oPrimB)
{
  SContactManifold oManAB;
  SContactManifold oManBA;
  const bool bHitAB = TestPrimitivePair(_oPrimA, _oPrimB, oManAB);
  const bool bHitBA = TestPrimitivePair(_oPrimB, _oPrimA, oManBA);

  REQUIRE(bHitAB == bHitBA);
  if (!bHitAB)
  {
    REQUIRE(oManAB.IsEmpty());
    REQUIRE(oManBA.IsEmpty());
    return;
  }

  VerifyManifoldInvariants(oManAB);
  VerifyManifoldInvariants(oManBA);

  REQUIRE(NearlyEqual(oManAB.m_v3Normal, -oManBA.m_v3Normal, kTestTol));
  REQUIRE(std::fabs(oManAB.GetDeepestPenetration() - oManBA.GetDeepestPenetration()) <= kTestTol);
  REQUIRE(oManAB.m_uPointCount == oManBA.m_uPointCount);

  if (oManAB.m_uPointCount == 1u)
  {
    REQUIRE(NearlyEqual(oManAB.m_aPoints[0].m_v3PositionOnA, oManBA.m_aPoints[0].m_v3PositionOnB, kTestTol));
    REQUIRE(NearlyEqual(oManAB.m_aPoints[0].m_v3PositionOnB, oManBA.m_aPoints[0].m_v3PositionOnA, kTestTol));
  }
}

} // namespace

// ============================================================================
// 1. Shapes & ContactManifold Basics
// ============================================================================

TEST_CASE("Narrowphase shapes validity, factories, bounds, and manifold ops", "[physics][narrowphase]")
{
  SECTION("SSphere validity and bounds")
  {
    const SSphere oSphere(Vec3(1.0f, 2.0f, 3.0f), 0.5f);
    REQUIRE(oSphere.IsValid());
    const SAABB oBounds = oSphere.ComputeBounds();
    REQUIRE(NearlyEqual(oBounds.m_v3Min, Vec3(0.5f, 1.5f, 2.5f), kTestTol));
    REQUIRE(NearlyEqual(oBounds.m_v3Max, Vec3(1.5f, 2.5f, 3.5f), kTestTol));

    const SSphere oPointSphere(Vec3::Zero(), 0.0f);
    REQUIRE(oPointSphere.IsValid());

    const SSphere oNegRadius(Vec3::Zero(), -0.1f);
    REQUIRE_FALSE(oNegRadius.IsValid());
    REQUIRE_FALSE(oNegRadius.ComputeBounds().IsValid());
  }

  SECTION("SCapsule factories, degeneracy, and bounds")
  {
    const SCapsule oCapCenter = SCapsule::FromCenterSegmentHeight(Vec3(0.0f, 2.0f, 0.0f), 1.0f, 0.5f);
    REQUIRE(oCapCenter.IsValid());
    REQUIRE_FALSE(oCapCenter.IsDegenerate());
    REQUIRE(NearlyEqual(oCapCenter.m_v3PointA, Vec3(0.0f, 1.5f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oCapCenter.m_v3PointB, Vec3(0.0f, 2.5f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oCapCenter.Center(), Vec3(0.0f, 2.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oCapCenter.SegmentLength() - 1.0f) <= kTestTol);

    const SAABB oBounds = oCapCenter.ComputeBounds();
    REQUIRE(NearlyEqual(oBounds.m_v3Min, Vec3(-0.5f, 1.0f, -0.5f), kTestTol));
    REQUIRE(NearlyEqual(oBounds.m_v3Max, Vec3(0.5f, 3.0f, 0.5f), kTestTol));

    const SCapsule oCapBase = SCapsule::FromBaseTotalHeight(Vec3(1.0f, 0.0f, 2.0f), 1.8f, 0.4f);
    REQUIRE(oCapBase.IsValid());
    REQUIRE(NearlyEqual(oCapBase.m_v3PointA, Vec3(1.0f, 0.4f, 2.0f), kTestTol));
    REQUIRE(NearlyEqual(oCapBase.m_v3PointB, Vec3(1.0f, 1.4f, 2.0f), kTestTol));

    const SCapsule oCollapsed = SCapsule::FromBaseTotalHeight(Vec3::Zero(), 0.5f, 0.4f);
    REQUIRE(oCollapsed.IsValid());
    REQUIRE(oCollapsed.IsDegenerate());
    REQUIRE(NearlyEqual(oCollapsed.m_v3PointA, Vec3(0.0f, 0.4f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oCollapsed.m_v3PointB, Vec3(0.0f, 0.4f, 0.0f), kTestTol));
  }

  SECTION("SContactManifold capacity, deepest penetration, and Flip")
  {
    SContactManifold oMan;
    REQUIRE(oMan.IsEmpty());
    REQUIRE_FALSE(oMan.HasContact());
    REQUIRE(oMan.GetDeepestPenetration() == 0.0f);

    oMan.m_v3Normal = Vec3::UnitX();
    REQUIRE(oMan.AddPoint(SContactPoint(Vec3(1.0f, 0.0f, 0.0f), Vec3(0.8f, 0.0f, 0.0f), Vec3(0.9f, 0.0f, 0.0f), 0.2f, 1u)));
    REQUIRE(oMan.AddPoint(SContactPoint(Vec3(1.0f, 1.0f, 0.0f), Vec3(0.5f, 1.0f, 0.0f), Vec3(0.75f, 1.0f, 0.0f), 0.5f, 2u)));
    REQUIRE(oMan.AddPoint(SContactPoint(Vec3(1.0f, 2.0f, 0.0f), Vec3(0.9f, 2.0f, 0.0f), Vec3(0.95f, 2.0f, 0.0f), 0.1f, 3u)));
    REQUIRE(oMan.AddPoint(SContactPoint(Vec3(1.0f, 3.0f, 0.0f), Vec3(0.7f, 3.0f, 0.0f), Vec3(0.85f, 3.0f, 0.0f), 0.3f, 4u)));
    REQUIRE_FALSE(oMan.AddPoint(SContactPoint()));
    REQUIRE(oMan.m_uPointCount == kMaxManifoldPoints);
    REQUIRE(std::fabs(oMan.GetDeepestPenetration() - 0.5f) <= kTestTol);

    oMan.Flip();
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(-1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oMan.m_aPoints[0].m_v3PositionOnA, Vec3(0.8f, 0.0f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oMan.m_aPoints[0].m_v3PositionOnB, Vec3(1.0f, 0.0f, 0.0f), kTestTol));

    oMan.Clear();
    REQUIRE(oMan.IsEmpty());
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3::Zero(), kTestTol));
  }
}

// ============================================================================
// 2. Closest-Point & Distance Helpers
// ============================================================================

TEST_CASE("Narrowphase closest-point helpers handle general, parallel, and degenerate cases", "[physics][narrowphase]")
{
  SECTION("ClosestPointOnAABB and DistanceSquaredPointAABB")
  {
    const SAABB oBox(Vec3(-1.0f, -2.0f, -3.0f), Vec3(1.0f, 2.0f, 3.0f));
    REQUIRE(NearlyEqual(ClosestPointOnAABB(Vec3(0.0f, 0.5f, -1.0f), oBox), Vec3(0.0f, 0.5f, -1.0f), kTestTol));
    REQUIRE(NearlyEqual(ClosestPointOnAABB(Vec3(4.0f, -5.0f, 0.0f), oBox), Vec3(1.0f, -2.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(DistanceSquaredPointAABB(Vec3(4.0f, -5.0f, 0.0f), oBox) - 18.0f) <= kTestTol);
  }

  SECTION("ClosestPointOnSegment and degenerate zero-length segment")
  {
    float fT = -1.0f;
    const Vec3 v3Mid = ClosestPointOnSegment(Vec3(1.0f, 5.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f), Vec3(4.0f, 0.0f, 0.0f), &fT);
    REQUIRE(NearlyEqual(v3Mid, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(fT - 0.25f) <= kTestTol);
    REQUIRE(std::fabs(DistanceSquaredPointSegment(Vec3(1.0f, 5.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f), Vec3(4.0f, 0.0f, 0.0f)) - 25.0f) <= kTestTol);

    const Vec3 v3Deg = ClosestPointOnSegment(Vec3(3.0f, 4.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f), Vec3(1.0f, 1.0f, 1.0f), &fT);
    REQUIRE(NearlyEqual(v3Deg, Vec3(1.0f, 1.0f, 1.0f), kTestTol));
    REQUIRE(fT == 0.0f);
  }

  SECTION("ClosestSegmentSegment: skew, parallel, collinear, and degenerate")
  {
    // Skew orthogonal segments separated by 2.0 along Y.
    const SSegmentClosestResult oSkew = ClosestSegmentSegment(
        Vec3(-1.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),
        Vec3(0.0f, 2.0f, -1.0f), Vec3(0.0f, 2.0f, 1.0f));
    REQUIRE(NearlyEqual(oSkew.m_v3PointOnA, Vec3(0.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oSkew.m_v3PointOnB, Vec3(0.0f, 2.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oSkew.m_fDistanceSquared - 4.0f) <= kTestTol);

    // Parallel overlapping segments.
    const SSegmentClosestResult oPar = ClosestSegmentSegment(
        Vec3(0.0f, 0.0f, 0.0f), Vec3(2.0f, 0.0f, 0.0f),
        Vec3(0.0f, 1.0f, 0.0f), Vec3(2.0f, 1.0f, 0.0f));
    REQUIRE(IsFiniteVec3(oPar.m_v3PointOnA));
    REQUIRE(IsFiniteVec3(oPar.m_v3PointOnB));
    REQUIRE(std::fabs(oPar.m_fDistanceSquared - 1.0f) <= kTestTol);

    // Anti-parallel overlapping collinear segments.
    const SSegmentClosestResult oCol = ClosestSegmentSegment(
        Vec3(0.0f, 0.0f, 0.0f), Vec3(2.0f, 0.0f, 0.0f),
        Vec3(3.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f));
    REQUIRE(std::fabs(oCol.m_fDistanceSquared) <= kTestTol);
    REQUIRE(IsFiniteVec3(oCol.m_v3PointOnA));
    REQUIRE(IsFiniteVec3(oCol.m_v3PointOnB));

    // Collinear disjoint segments.
    const SSegmentClosestResult oColDisjoint = ClosestSegmentSegment(
        Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f),
        Vec3(3.0f, 0.0f, 0.0f), Vec3(5.0f, 0.0f, 0.0f));
    REQUIRE(NearlyEqual(oColDisjoint.m_v3PointOnA, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oColDisjoint.m_v3PointOnB, Vec3(3.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oColDisjoint.m_fDistanceSquared - 4.0f) <= kTestTol);

    // Both segments degenerate (zero length).
    const SSegmentClosestResult oBothDeg = ClosestSegmentSegment(
        Vec3(1.0f, 2.0f, 3.0f), Vec3(1.0f, 2.0f, 3.0f),
        Vec3(4.0f, 2.0f, 3.0f), Vec3(4.0f, 2.0f, 3.0f));
    REQUIRE(std::fabs(oBothDeg.m_fDistanceSquared - 9.0f) <= kTestTol);
    REQUIRE(oBothDeg.m_fParamA == 0.0f);
    REQUIRE(oBothDeg.m_fParamB == 0.0f);
  }

  SECTION("ClosestSegmentAABB: outside, parallel to face, intersecting, and degenerate")
  {
    const SAABB oBox(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));

    // Segment parallel to +Y face at y = 2.0.
    const SSegmentAABBClosestResult oParFace = ClosestSegmentAABB(
        Vec3(-2.0f, 2.0f, 0.0f), Vec3(2.0f, 2.0f, 0.0f), oBox);
    REQUIRE(std::fabs(oParFace.m_fDistanceSquared - 1.0f) <= kTestTol);
    REQUIRE(NearlyEqual(oParFace.m_v3PointOnSegment, Vec3(0.0f, 2.0f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oParFace.m_v3PointOnAABB, Vec3(0.0f, 1.0f, 0.0f), kTestTol));

    // Diagonal segment grazing near the (+1, +1, +1) corner.
    const SSegmentAABBClosestResult oDiag = ClosestSegmentAABB(
        Vec3(2.0f, 0.0f, 0.0f), Vec3(0.0f, 2.0f, 0.0f), oBox);
    REQUIRE(NearlyEqual(oDiag.m_v3PointOnSegment, Vec3(1.0f, 1.0f, 0.0f), kTestTol));
    REQUIRE(NearlyEqual(oDiag.m_v3PointOnAABB, Vec3(1.0f, 1.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oDiag.m_fDistanceSquared) <= kTestTol);

    // Segment wholly inside the AABB.
    const SSegmentAABBClosestResult oInside = ClosestSegmentAABB(
        Vec3(-0.5f, 0.0f, 0.0f), Vec3(0.5f, 0.0f, 0.0f), oBox);
    REQUIRE(oInside.m_fDistanceSquared == 0.0f);
    REQUIRE(NearlyEqual(oInside.m_v3PointOnSegment, Vec3(0.0f, 0.0f, 0.0f), kTestTol));

    // Degenerate zero-length segment outside the AABB.
    const SSegmentAABBClosestResult oDeg = ClosestSegmentAABB(
        Vec3(3.0f, 0.0f, 0.0f), Vec3(3.0f, 0.0f, 0.0f), oBox);
    REQUIRE(std::fabs(oDeg.m_fDistanceSquared - 4.0f) <= kTestTol);
    REQUIRE(NearlyEqual(oDeg.m_v3PointOnAABB, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
  }
}

// ============================================================================
// 3. Sphere-Sphere Tests
// ============================================================================

TEST_CASE("Narrowphase TestSphereSphere covers overlap, tangent, separation, and coincident", "[physics][narrowphase]")
{
  SContactManifold oMan;

  SECTION("Separated spheres")
  {
    const SSphere oA(Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    const SSphere oB(Vec3(2.5f, 0.0f, 0.0f), 1.0f);
    REQUIRE_FALSE(TestSphereSphere(oA, oB, oMan));
    REQUIRE(oMan.IsEmpty());
  }

  SECTION("Overlapping spheres with A -> B normal and symmetry")
  {
    const SSphere oA(Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    const SSphere oB(Vec3(1.5f, 0.0f, 0.0f), 1.0f);
    REQUIRE(TestSphereSphere(oA, oB, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.5f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromSphere(oA),
        SCollisionPrimitive::FromSphere(oB),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromSphere(oA),
        SCollisionPrimitive::FromSphere(oB));
  }

  SECTION("Tangent (grazing) spheres return true with penetration == 0")
  {
    const SSphere oA(Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    const SSphere oB(Vec3(0.0f, 2.0f, 0.0f), 1.0f);
    REQUIRE(TestSphereSphere(oA, oB, oMan));
    VerifyManifoldInvariants(oMan);
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration) <= kTestTol);
  }

  SECTION("Coincident centers resolve deterministically along +Y")
  {
    const SSphere oA(Vec3(2.0f, -1.0f, 3.0f), 1.25f);
    const SSphere oB(Vec3(2.0f, -1.0f, 3.0f), 0.75f);
    REQUIRE(TestSphereSphere(oA, oB, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, kDefaultSeparationNormal, kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 2.0f) <= kTestTol);
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromSphere(oA),
        SCollisionPrimitive::FromSphere(oB),
        oMan);
  }
}

// ============================================================================
// 4. Sphere-AABB & AABB-Sphere Tests (including center inside AABB)
// ============================================================================

TEST_CASE("Narrowphase TestSphereAABB and TestAABBSphere cover outside, inside, tangent, and symmetry", "[physics][narrowphase]")
{
  const SAABB oBox(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));
  SContactManifold oMan;

  SECTION("Separated sphere and AABB")
  {
    const SSphere oSphere(Vec3(2.0f, 0.0f, 0.0f), 0.5f);
    REQUIRE_FALSE(TestSphereAABB(oSphere, oBox, oMan));
    REQUIRE(oMan.IsEmpty());
  }

  SECTION("Sphere outside AABB overlapping +X face")
  {
    const SSphere oSphere(Vec3(1.25f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestSphereAABB(oSphere, oBox, oMan));
    // Normal points A (sphere at +1.25) -> B (box at [-1, 1]), so -X.
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(-1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.25f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromSphere(oSphere),
        SCollisionPrimitive::FromAABB(oBox),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromSphere(oSphere),
        SCollisionPrimitive::FromAABB(oBox));
  }

  SECTION("Sphere tangent to AABB face")
  {
    const SSphere oSphere(Vec3(0.0f, 1.5f, 0.0f), 0.5f);
    REQUIRE(TestSphereAABB(oSphere, oBox, oMan));
    VerifyManifoldInvariants(oMan);
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(0.0f, -1.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration) <= kTestTol);
  }

  SECTION("Sphere center strictly inside AABB (exact center -> +Y, no NaN/div0)")
  {
    const SSphere oSphere(Vec3(0.0f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestSphereAABB(oSphere, oBox, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, kDefaultSeparationNormal, kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 1.5f) <= kTestTol);
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromSphere(oSphere),
        SCollisionPrimitive::FromAABB(oBox),
        oMan);
  }

  SECTION("Sphere center inside AABB near each face (continuous normal across face)")
  {
    const Vec3 av3Centers[6] = {
      Vec3(0.8f, 0.0f, 0.0f),  // near +X face -> normal -X
      Vec3(-0.8f, 0.0f, 0.0f), // near -X face -> normal +X
      Vec3(0.0f, 0.8f, 0.0f),  // near +Y face -> normal -Y
      Vec3(0.0f, -0.8f, 0.0f), // near -Y face -> normal +Y
      Vec3(0.0f, 0.0f, 0.8f),  // near +Z face -> normal -Z
      Vec3(0.0f, 0.0f, -0.8f)  // near -Z face -> normal +Z
    };
    const Vec3 av3ExpectedNormals[6] = {
      Vec3(-1.0f, 0.0f, 0.0f),
      Vec3(1.0f, 0.0f, 0.0f),
      Vec3(0.0f, -1.0f, 0.0f),
      Vec3(0.0f, 1.0f, 0.0f),
      Vec3(0.0f, 0.0f, -1.0f),
      Vec3(0.0f, 0.0f, 1.0f)
    };

    for (uint32_t uIdx = 0u; uIdx < 6u; ++uIdx)
    {
      const SSphere oSphere(av3Centers[uIdx], 0.5f);
      REQUIRE(TestSphereAABB(oSphere, oBox, oMan));
      REQUIRE(NearlyEqual(oMan.m_v3Normal, av3ExpectedNormals[uIdx], kTestTol));
      REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.7f) <= kTestTol);
      VerifySeparationResolvesOverlap(
          SCollisionPrimitive::FromSphere(oSphere),
          SCollisionPrimitive::FromAABB(oBox),
          oMan);
      VerifyPairSymmetry(
          SCollisionPrimitive::FromSphere(oSphere),
          SCollisionPrimitive::FromAABB(oBox));
    }
  }

  SECTION("Sphere center directly on AABB face boundary (no NaN/div0)")
  {
    const SSphere oSphere(Vec3(1.0f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestSphereAABB(oSphere, oBox, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(-1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.5f) <= kTestTol);
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromSphere(oSphere),
        SCollisionPrimitive::FromAABB(oBox),
        oMan);
  }
}

// ============================================================================
// 5. AABB-AABB Tests
// ============================================================================

TEST_CASE("Narrowphase TestAABBAABB covers overlap, tangent, contained, concentric, and symmetry", "[physics][narrowphase]")
{
  SContactManifold oMan;

  SECTION("Separated AABBs")
  {
    const SAABB oA(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f));
    const SAABB oB(Vec3(1.1f, 0.0f, 0.0f), Vec3(2.1f, 1.0f, 1.0f));
    REQUIRE_FALSE(TestAABBAABB(oA, oB, oMan));
    REQUIRE(oMan.IsEmpty());
  }

  SECTION("Overlapping AABBs pick axis of minimum penetration and satisfy symmetry")
  {
    const SAABB oA(Vec3(0.0f, 0.0f, 0.0f), Vec3(2.0f, 2.0f, 2.0f));
    const SAABB oB(Vec3(1.7f, 0.2f, 0.3f), Vec3(3.7f, 2.2f, 2.3f));
    REQUIRE(TestAABBAABB(oA, oB, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.3f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromAABB(oA),
        SCollisionPrimitive::FromAABB(oB),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromAABB(oA),
        SCollisionPrimitive::FromAABB(oB));
  }

  SECTION("Tangent AABBs return true with penetration == 0")
  {
    const SAABB oA(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f));
    const SAABB oB(Vec3(0.0f, 0.0f, 1.0f), Vec3(1.0f, 1.0f, 2.0f));
    REQUIRE(TestAABBAABB(oA, oB, oMan));
    VerifyManifoldInvariants(oMan);
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(0.0f, 0.0f, 1.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration) <= kTestTol);
  }

  SECTION("Concentric AABBs resolve deterministically along +Y")
  {
    const SAABB oA(Vec3(-2.0f, -2.0f, -2.0f), Vec3(2.0f, 2.0f, 2.0f));
    const SAABB oB(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));
    REQUIRE(TestAABBAABB(oA, oB, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, kDefaultSeparationNormal, kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 3.0f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromAABB(oA),
        SCollisionPrimitive::FromAABB(oB),
        oMan);
  }
}

// ============================================================================
// 6. Capsule-Sphere & Sphere-Capsule Tests
// ============================================================================

TEST_CASE("Narrowphase TestCapsuleSphere and TestSphereCapsule cover side, cap, tangent, degenerate, and coincident", "[physics][narrowphase]")
{
  const SCapsule oCap(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), 0.5f);
  SContactManifold oMan;

  SECTION("Side overlap and symmetry")
  {
    const SSphere oSphere(Vec3(0.75f, 0.25f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleSphere(oCap, oSphere, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.25f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oCap),
        SCollisionPrimitive::FromSphere(oSphere),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromCapsule(oCap),
        SCollisionPrimitive::FromSphere(oSphere));
  }

  SECTION("Top hemisphere cap tangent contact")
  {
    const SSphere oSphere(Vec3(0.0f, 2.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleSphere(oCap, oSphere, oMan));
    VerifyManifoldInvariants(oMan);
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration) <= kTestTol);
  }

  SECTION("Sphere centered on capsule axis resolves along +Y and separates cleanly")
  {
    const SSphere oSphere(Vec3(0.0f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleSphere(oCap, oSphere, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, kDefaultSeparationNormal, kTestTol));
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oCap),
        SCollisionPrimitive::FromSphere(oSphere),
        oMan);
  }

  SECTION("Degenerate zero-length capsule behaves identically to sphere")
  {
    const SCapsule oDegCap(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f), 0.5f);
    const SSphere oSphere(Vec3(0.6f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleSphere(oDegCap, oSphere, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.4f) <= kTestTol);
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oDegCap),
        SCollisionPrimitive::FromSphere(oSphere),
        oMan);
  }
}

// ============================================================================
// 7. Capsule-AABB & AABB-Capsule Tests
// ============================================================================

TEST_CASE("Narrowphase TestCapsuleAABB and TestAABBCapsule cover outside, parallel face, inside, tangent, and degenerate", "[physics][narrowphase]")
{
  const SAABB oBox(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f));
  SContactManifold oMan;

  SECTION("Horizontal capsule parallel to +Y face generates 2 clipped contact points")
  {
    const SCapsule oCap(Vec3(-2.0f, 1.25f, 0.0f), Vec3(2.0f, 1.25f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleAABB(oCap, oBox, oMan));
    REQUIRE(oMan.m_uPointCount == 2u);
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(0.0f, -1.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.GetDeepestPenetration() - 0.25f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oCap),
        SCollisionPrimitive::FromAABB(oBox),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromCapsule(oCap),
        SCollisionPrimitive::FromAABB(oBox));
  }

  SECTION("Capsule tangent to AABB face")
  {
    const SCapsule oCap(Vec3(1.5f, -0.5f, 0.0f), Vec3(1.5f, 0.5f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleAABB(oCap, oBox, oMan));
    VerifyManifoldInvariants(oMan);
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(-1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.GetDeepestPenetration()) <= kTestTol);
  }

  SECTION("Capsule segment intersecting/inside AABB separates cleanly without NaN")
  {
    const SCapsule oCap(Vec3(0.7f, -0.5f, 0.0f), Vec3(0.7f, 0.5f, 0.0f), 0.4f);
    REQUIRE(TestCapsuleAABB(oCap, oBox, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(-1.0f, 0.0f, 0.0f), kTestTol));
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oCap),
        SCollisionPrimitive::FromAABB(oBox),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromCapsule(oCap),
        SCollisionPrimitive::FromAABB(oBox));
  }

  SECTION("Degenerate zero-length capsule vs AABB")
  {
    const SCapsule oDegCap(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleAABB(oDegCap, oBox, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, kDefaultSeparationNormal, kTestTol));
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oDegCap),
        SCollisionPrimitive::FromAABB(oBox),
        oMan);
  }
}

// ============================================================================
// 8. Capsule-Capsule Tests
// ============================================================================

TEST_CASE("Narrowphase TestCapsuleCapsule covers parallel, collinear, crossed, coincident, tangent, and degenerate", "[physics][narrowphase]")
{
  SContactManifold oMan;

  SECTION("Parallel side-by-side overlapping capsules emit 2 contact points and are symmetric")
  {
    const SCapsule oA(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), 0.5f);
    const SCapsule oB(Vec3(0.7f, -1.0f, 0.0f), Vec3(0.7f, 1.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleCapsule(oA, oB, oMan));
    REQUIRE(oMan.m_uPointCount == 2u);
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.GetDeepestPenetration() - 0.3f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oA),
        SCollisionPrimitive::FromCapsule(oB),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromCapsule(oA),
        SCollisionPrimitive::FromCapsule(oB));
  }

  SECTION("Collinear end-to-end overlapping and tangent capsules")
  {
    const SCapsule oA(Vec3(0.0f, 0.0f, 0.0f), Vec3(2.0f, 0.0f, 0.0f), 0.5f);
    const SCapsule oBOverlap(Vec3(2.6f, 0.0f, 0.0f), Vec3(4.6f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleCapsule(oA, oBOverlap, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.4f) <= kTestTol);
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oA),
        SCollisionPrimitive::FromCapsule(oBOverlap),
        oMan);

    const SCapsule oBTangent(Vec3(3.0f, 0.0f, 0.0f), Vec3(5.0f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleCapsule(oA, oBTangent, oMan));
    VerifyManifoldInvariants(oMan);
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration) <= kTestTol);
  }

  SECTION("Crossed skew capsules separated along Y")
  {
    const SCapsule oA(Vec3(-1.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), 0.5f);
    const SCapsule oB(Vec3(0.0f, 0.6f, -1.0f), Vec3(0.0f, 0.6f, 1.0f), 0.5f);
    REQUIRE(TestCapsuleCapsule(oA, oB, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(0.0f, 1.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.4f) <= kTestTol);

    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oA),
        SCollisionPrimitive::FromCapsule(oB),
        oMan);
    VerifyPairSymmetry(
        SCollisionPrimitive::FromCapsule(oA),
        SCollisionPrimitive::FromCapsule(oB));
  }

  SECTION("Coincident vertical and horizontal capsules resolve along +Y and separate cleanly")
  {
    const SCapsule oVert(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleCapsule(oVert, oVert, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, kDefaultSeparationNormal, kTestTol));
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oVert),
        SCollisionPrimitive::FromCapsule(oVert),
        oMan);

    const SCapsule oHoriz(Vec3(-1.0f, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleCapsule(oHoriz, oHoriz, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, kDefaultSeparationNormal, kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 1.0f) <= kTestTol);
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oHoriz),
        SCollisionPrimitive::FromCapsule(oHoriz),
        oMan);
  }

  SECTION("Degenerate zero-length capsules")
  {
    const SCapsule oDegA(Vec3(0.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f), 0.5f);
    const SCapsule oDegB(Vec3(0.5f, 0.0f, 0.0f), Vec3(0.5f, 0.0f, 0.0f), 0.5f);
    REQUIRE(TestCapsuleCapsule(oDegA, oDegB, oMan));
    REQUIRE(NearlyEqual(oMan.m_v3Normal, Vec3(1.0f, 0.0f, 0.0f), kTestTol));
    REQUIRE(std::fabs(oMan.m_aPoints[0].m_fPenetration - 0.5f) <= kTestTol);
    VerifySeparationResolvesOverlap(
        SCollisionPrimitive::FromCapsule(oDegA),
        SCollisionPrimitive::FromCapsule(oDegB),
        oMan);
  }
}

// ============================================================================
// 9. TestPrimitivePair All 9 Combinations & Invalid Inputs
// ============================================================================

TEST_CASE("Narrowphase TestPrimitivePair dispatches all 9 combinations and rejects invalid inputs", "[physics][narrowphase]")
{
  const SCollisionPrimitive aPrims[3] = {
    SCollisionPrimitive::FromSphere(SSphere(Vec3(0.0f, 0.0f, 0.0f), 1.0f)),
    SCollisionPrimitive::FromAABB(SAABB(Vec3(-0.8f, -0.8f, -0.8f), Vec3(0.8f, 0.8f, 0.8f))),
    SCollisionPrimitive::FromCapsule(SCapsule(Vec3(0.0f, -0.6f, 0.0f), Vec3(0.0f, 0.6f, 0.0f), 0.5f))
  };

  const SCollisionPrimitive aOffsetPrims[3] = {
    SCollisionPrimitive::FromSphere(SSphere(Vec3(0.9f, 0.1f, 0.0f), 0.6f)),
    SCollisionPrimitive::FromAABB(SAABB(Vec3(0.4f, -0.5f, -0.5f), Vec3(1.4f, 0.5f, 0.5f))),
    SCollisionPrimitive::FromCapsule(SCapsule(Vec3(0.7f, -0.4f, 0.0f), Vec3(0.7f, 0.4f, 0.0f), 0.4f))
  };

  SECTION("All 9 type pairs hit, satisfy invariants, separate cleanly, and are symmetric")
  {
    for (uint32_t uA = 0u; uA < 3u; ++uA)
    {
      for (uint32_t uB = 0u; uB < 3u; ++uB)
      {
        SContactManifold oMan;
        REQUIRE(TestPrimitivePair(aPrims[uA], aOffsetPrims[uB], oMan));
        VerifySeparationResolvesOverlap(aPrims[uA], aOffsetPrims[uB], oMan);
        VerifyPairSymmetry(aPrims[uA], aOffsetPrims[uB]);
      }
    }
  }

  SECTION("Invalid inputs (NaN, Inf, negative radius, inverted AABB) clear manifold and return false")
  {
    const float fNaN = std::numeric_limits<float>::quiet_NaN();
    const float fInf = std::numeric_limits<float>::infinity();

    const SSphere oValidSphere(Vec3::Zero(), 1.0f);
    const SAABB oValidBox(Vec3(-1.0f), Vec3(1.0f));
    const SCapsule oValidCap(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), 0.5f);

    const SSphere oNaNSphere(Vec3(fNaN, 0.0f, 0.0f), 1.0f);
    const SSphere oNegSphere(Vec3::Zero(), -0.5f);
    const SAABB oInvertedBox(Vec3(1.0f), Vec3(-1.0f));
    const SAABB oInfBox(Vec3(-fInf), Vec3(1.0f));
    const SCapsule oNaNCap(Vec3(0.0f, fNaN, 0.0f), Vec3(0.0f, 1.0f, 0.0f), 0.5f);
    const SCapsule oNegCap(Vec3(0.0f, -1.0f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), -0.1f);

    auto MakeDirtyManifold = []() noexcept
    {
      SContactManifold oDirty;
      oDirty.m_v3Normal = Vec3::UnitX();
      oDirty.AddPoint(SContactPoint(Vec3::UnitX(), Vec3::Zero(), Vec3::Zero(), 1.0f, 7u));
      return oDirty;
    };

    SContactManifold oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestSphereSphere(oNaNSphere, oValidSphere, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestSphereSphere(oValidSphere, oNegSphere, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestSphereAABB(oValidSphere, oInvertedBox, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestAABBAABB(oValidBox, oInfBox, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestCapsuleSphere(oNaNCap, oValidSphere, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestCapsuleAABB(oNegCap, oValidBox, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestCapsuleCapsule(oValidCap, oNaNCap, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestAABBSphere(oInvertedBox, oValidSphere, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestSphereCapsule(oValidSphere, oNegCap, oMan));
    REQUIRE(oMan.IsEmpty());

    oMan = MakeDirtyManifold();
    REQUIRE_FALSE(TestAABBCapsule(oInfBox, oValidCap, oMan));
    REQUIRE(oMan.IsEmpty());
  }
}
