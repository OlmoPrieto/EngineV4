#include <catch2/catch_test_macros.hpp>

#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"
#include "physics/ConvexHull.h"
#include "physics/GJK.h"

#include <cmath>
#include <cstdint>
#include <limits>

using core::math::AABB;
using core::math::Dot;
using core::math::kPi;
using core::math::Quat;
using core::math::Radians;
using core::math::Vec3;
using namespace physics;

namespace
{

constexpr float kTol = 1.0e-3f;
constexpr float kStrictTol = 1.0e-4f;

[[nodiscard]] bool IsFiniteVec3(const Vec3& _v3Vec) noexcept
{
  return std::isfinite(_v3Vec.m_fX) &&
         std::isfinite(_v3Vec.m_fY) &&
         std::isfinite(_v3Vec.m_fZ);
}

void VerifyResultInvariants(const SGJKResult& _oResult, bool _bExpectClosestPoints = true)
{
  if (_oResult.m_eStatus == EGJKStatus::InvalidInput)
  {
    REQUIRE_FALSE(_oResult.m_bIntersecting);
    REQUIRE(_oResult.m_oSimplex.m_uCount == 0u);
    return;
  }

  REQUIRE(_oResult.m_uIterations >= 1u);
  REQUIRE(_oResult.m_oSimplex.m_uCount >= 1u);
  REQUIRE(_oResult.m_oSimplex.m_uCount <= kMaxSimplexVertices);
  REQUIRE(IsFiniteVec3(_oResult.m_v3ClosestPointA));
  REQUIRE(IsFiniteVec3(_oResult.m_v3ClosestPointB));
  REQUIRE(IsFiniteVec3(_oResult.m_v3SeparatingAxis));
  REQUIRE(std::isfinite(_oResult.m_fDistanceSquared));

  if (_oResult.m_bIntersecting)
  {
    REQUIRE(_oResult.m_fDistanceSquared == 0.0f);
  }
  else
  {
    REQUIRE(_oResult.m_fDistanceSquared > 0.0f);
    REQUIRE(std::fabs(_oResult.m_v3SeparatingAxis.Length() - 1.0f) <= kStrictTol);
    if (_bExpectClosestPoints)
    {
      const float fWitnessDistSq =
          core::math::DistanceSquared(_oResult.m_v3ClosestPointA, _oResult.m_v3ClosestPointB);
      REQUIRE(std::fabs(fWitnessDistSq - _oResult.m_fDistanceSquared) <= kTol);
    }
  }
}

[[nodiscard]] SConvexHull MakeOctahedron(float _fRadius, float _fMargin = 0.0f) noexcept
{
  const Vec3 av3Pts[6u] = {
      Vec3(_fRadius, 0.0f, 0.0f),
      Vec3(-_fRadius, 0.0f, 0.0f),
      Vec3(0.0f, _fRadius, 0.0f),
      Vec3(0.0f, -_fRadius, 0.0f),
      Vec3(0.0f, 0.0f, _fRadius),
      Vec3(0.0f, 0.0f, -_fRadius),
  };
  return SConvexHull::FromPoints(av3Pts, 6u, _fMargin);
}

} // namespace

TEST_CASE("F4_03a GJK: ConvexTransform and ConvexHull construction", "[physics][GJK][F4_03a]")
{
  SECTION("Transform adjoint support duality and validation")
  {
    const Quat qRot = Quat::FromEulerXYZ(Vec3(0.4f, 0.9f, -0.3f));
    const SConvexTransform oTransform = SConvexTransform::FromTRS(
        Vec3(3.0f, -2.0f, 5.0f),
        qRot,
        Vec3(1.5f, 0.5f, 2.0f));
    REQUIRE(oTransform.IsValid());

    const Vec3 v3LocalPt(0.7f, -1.2f, 0.4f);
    const Vec3 v3WorldDir(0.3f, 0.8f, -0.5f);
    const Vec3 v3WorldOffset = oTransform.TransformPoint(v3LocalPt) - oTransform.m_v3Position;
    const Vec3 v3LocalDir = oTransform.InverseTransformSupportDirection(v3WorldDir);

    REQUIRE(std::fabs(Dot(v3WorldOffset, v3WorldDir) - Dot(v3LocalPt, v3LocalDir)) <= kStrictTol);

    // Invalid transforms: negative scale, zero quaternion, NaN position.
    const SConvexTransform oNegScale(Vec3::Zero(), Quat::Identity(), Vec3(1.0f, -1.0f, 1.0f));
    REQUIRE_FALSE(oNegScale.IsValid());

    const SConvexTransform oZeroQuat(Vec3::Zero(), Quat(0.0f, 0.0f, 0.0f, 0.0f), Vec3::One());
    REQUIRE_FALSE(oZeroQuat.IsValid());

    const float fNaN = std::numeric_limits<float>::quiet_NaN();
    const SConvexTransform oNanPos(Vec3(fNaN, 0.0f, 0.0f), Quat::Identity(), Vec3::One());
    REQUIRE_FALSE(oNanPos.IsValid());
  }

  SECTION("MakeBox welding and >64 point deterministic downsampling")
  {
    const SConvexHull oBox = SConvexHull::MakeBox(Vec3(1.0f, 2.0f, 3.0f));
    REQUIRE(oBox.IsValid());
    REQUIRE(oBox.m_uVertexCount == 8u);
    REQUIRE(core::math::NearlyEqual(oBox.m_v3Centroid, Vec3::Zero(), kStrictTol));

    // Planar quad box (zero Y half-extent) welds to 4 vertices.
    const SConvexHull oQuad = SConvexHull::MakeBox(Vec3(1.0f, 0.0f, 1.0f));
    REQUIRE(oQuad.IsValid());
    REQUIRE(oQuad.m_uVertexCount == 4u);

    // Point cloud with 125 points (> kMaxConvexHullVertices) downsamples to 64 deterministically.
    Vec3 av3Cloud[125u];
    uint32_t uIdx = 0u;
    for (int32_t iZ = -2; iZ <= 2; ++iZ)
    {
      for (int32_t iY = -2; iY <= 2; ++iY)
      {
        for (int32_t iX = -2; iX <= 2; ++iX)
        {
          av3Cloud[uIdx++] = Vec3(
              static_cast<float>(iX),
              static_cast<float>(iY),
              static_cast<float>(iZ));
        }
      }
    }

    const SConvexHull oDownsampledA = SConvexHull::FromPoints(av3Cloud, 125u);
    const SConvexHull oDownsampledB = SConvexHull::FromPoints(av3Cloud, 125u);
    REQUIRE(oDownsampledA.IsValid());
    REQUIRE(oDownsampledA.m_uVertexCount == kMaxConvexHullVertices);
    REQUIRE(oDownsampledB.m_uVertexCount == kMaxConvexHullVertices);
    // Extreme corners (+/-2, +/-2, +/-2) must be preserved by the 26-direction seed.
    const SAABB oBounds = oDownsampledA.ComputeLocalBounds();
    REQUIRE(core::math::NearlyEqual(oBounds.m_v3Min, Vec3(-2.0f, -2.0f, -2.0f), kStrictTol));
    REQUIRE(core::math::NearlyEqual(oBounds.m_v3Max, Vec3(2.0f, 2.0f, 2.0f), kStrictTol));
    for (uint32_t uV = 0u; uV < kMaxConvexHullVertices; ++uV)
    {
      REQUIRE(oDownsampledA.m_av3Vertices[uV] == oDownsampledB.m_av3Vertices[uV]);
    }
  }
}

TEST_CASE("F4_03a GJK: Separated convex hulls and boxes", "[physics][GJK][F4_03a]")
{
  const SConvexHull oUnitBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));

  SECTION("Axis-aligned separated boxes along +X")
  {
    const SConvexTransform oTxA = SConvexTransform::FromPosition(Vec3(0.0f, 0.0f, 0.0f));
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(5.0f, 0.0f, 0.0f));

    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE_FALSE(oRes.IsIntersecting());
    REQUIRE(oRes.m_eStatus == EGJKStatus::Separated);
    REQUIRE(std::fabs(oRes.m_fDistanceSquared - 9.0f) <= kTol);
    REQUIRE(std::fabs(oRes.m_v3ClosestPointA.m_fX - 1.0f) <= kTol);
    REQUIRE(std::fabs(oRes.m_v3ClosestPointB.m_fX - 4.0f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oRes.m_v3SeparatingAxis, Vec3::UnitX(), kTol));
    REQUIRE_FALSE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
  }

  SECTION("Diagonally separated boxes (vertex-to-vertex closest distance)")
  {
    const SConvexTransform oTxA = SConvexTransform::FromPosition(Vec3(0.0f, 0.0f, 0.0f));
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(3.0f, 3.0f, 3.0f));

    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE_FALSE(oRes.IsIntersecting());
    REQUIRE(oRes.m_eStatus == EGJKStatus::Separated);
    // Closest corners: (1,1,1) on A and (2,2,2) on B -> dist^2 = 3.0.
    REQUIRE(std::fabs(oRes.m_fDistanceSquared - 3.0f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oRes.m_v3ClosestPointA, Vec3(1.0f, 1.0f, 1.0f), kTol));
    REQUIRE(core::math::NearlyEqual(oRes.m_v3ClosestPointB, Vec3(2.0f, 2.0f, 2.0f), kTol));
    const Vec3 v3ExpectedAxis = Vec3(1.0f, 1.0f, 1.0f).Normalize();
    REQUIRE(core::math::NearlyEqual(oRes.m_v3SeparatingAxis, v3ExpectedAxis, kTol));
    REQUIRE_FALSE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
  }

  SECTION("Separated tetrahedron and octahedron")
  {
    const SConvexHull oTet = SConvexHull::MakeTetrahedron(
        Vec3(0.0f, 1.0f, 0.0f),
        Vec3(-1.0f, -1.0f, -1.0f),
        Vec3(1.0f, -1.0f, -1.0f),
        Vec3(0.0f, -1.0f, 1.0f));
    const SConvexHull oOct = MakeOctahedron(1.0f);

    const SConvexTransform oTxA = SConvexTransform::FromPosition(Vec3(-4.0f, 0.0f, 0.0f));
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(4.0f, 0.5f, -0.5f));

    const SGJKResult oRes = IntersectGJK(oTet, oTxA, oOct, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE_FALSE(oRes.IsIntersecting());
    REQUIRE(oRes.m_eStatus == EGJKStatus::Separated);
    REQUIRE(oRes.m_fDistanceSquared > 30.0f);
    REQUIRE_FALSE(TestGJK(oTet, oTxA, oOct, oTxB));
  }
}

TEST_CASE("F4_03a GJK: Overlapping convex hulls and boxes", "[physics][GJK][F4_03a]")
{
  const SConvexHull oUnitBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));

  SECTION("Partially overlapping boxes")
  {
    const SConvexTransform oTxA = SConvexTransform::FromPosition(Vec3(0.0f, 0.0f, 0.0f));
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(1.25f, 0.5f, -0.5f));

    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(oRes.m_eStatus == EGJKStatus::Intersecting);
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
  }

  SECTION("Coincident identical boxes (degenerate center delta fallback)")
  {
    const SConvexTransform oTx = SConvexTransform::FromPosition(Vec3(2.0f, -3.0f, 1.0f));

    const SGJKResult oRes = IntersectGJK(oUnitBox, oTx, oUnitBox, oTx);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(oRes.m_eStatus == EGJKStatus::Intersecting);
    REQUIRE(TestGJK(oUnitBox, oTx, oUnitBox, oTx));
  }

  SECTION("Small hull fully nested inside large scaled hull")
  {
    const SConvexHull oSmallOct = MakeOctahedron(0.25f);
    const SConvexTransform oTxLarge = SConvexTransform::FromTRS(
        Vec3(0.0f, 0.0f, 0.0f),
        Quat::Identity(),
        Vec3(5.0f, 5.0f, 5.0f));
    const SConvexTransform oTxSmall = SConvexTransform::FromPosition(Vec3(0.5f, -0.3f, 0.2f));

    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxLarge, oSmallOct, oTxSmall);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxLarge, oSmallOct, oTxSmall));
  }

  SECTION("Margin expansion bridges narrow gap")
  {
    const SConvexHull oBoxWithMargin = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f), 0.15f);
    const SConvexTransform oTxA = SConvexTransform::FromPosition(Vec3(0.0f, 0.0f, 0.0f));
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(2.2f, 0.0f, 0.0f));

    // Without margin, gap is 0.2. With 0.15 margin on each hull (0.3 total), they overlap by 0.1.
    REQUIRE_FALSE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
    const SGJKResult oRes = IntersectGJK(oBoxWithMargin, oTxA, oBoxWithMargin, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(TestGJK(oBoxWithMargin, oTxA, oBoxWithMargin, oTxB));
  }
}

TEST_CASE("F4_03a GJK: Rotated boxes and convex hulls", "[physics][GJK][F4_03a]")
{
  const SConvexHull oUnitBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  const float fSqrt2 = std::sqrt(2.0f);

  SECTION("Box rotated 45 deg around Y vs axis-aligned box")
  {
    const SConvexTransform oTxA = SConvexTransform::FromPosition(Vec3(0.0f, 0.0f, 0.0f));
    const Quat qRot45Y = Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f));

    // Exact contact distance along X is 1.0 + sqrt(2) ~= 2.41421356.
    const SConvexTransform oTxSep =
        SConvexTransform::FromPositionRotation(Vec3(1.0f + fSqrt2 + 0.05f, 0.0f, 0.0f), qRot45Y);
    const SGJKResult oResSep = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxSep);
    VerifyResultInvariants(oResSep);
    REQUIRE_FALSE(oResSep.IsIntersecting());
    REQUIRE(std::fabs(std::sqrt(oResSep.m_fDistanceSquared) - 0.05f) <= kTol);
    REQUIRE_FALSE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxSep));

    const SConvexTransform oTxHit =
        SConvexTransform::FromPositionRotation(Vec3(1.0f + fSqrt2 - 0.05f, 0.0f, 0.0f), qRot45Y);
    const SGJKResult oResHit = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxHit);
    VerifyResultInvariants(oResHit);
    REQUIRE(oResHit.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxHit));
  }

  SECTION("Two arbitrarily rotated 3D boxes: separated vs overlapping")
  {
    const Quat qRotA = Quat::FromEulerXYZ(Vec3(0.6f, 1.1f, -0.4f));
    const Quat qRotB = Quat::FromEulerXYZ(Vec3(-0.7f, 0.3f, 0.9f));

    const SConvexTransform oTxA =
        SConvexTransform::FromPositionRotation(Vec3(0.0f, 0.0f, 0.0f), qRotA);
    const SConvexTransform oTxBOverlap =
        SConvexTransform::FromPositionRotation(Vec3(1.1f, 0.2f, -0.3f), qRotB);
    const SConvexTransform oTxBSeparated =
        SConvexTransform::FromPositionRotation(Vec3(4.0f, 0.2f, -0.3f), qRotB);

    const SGJKResult oHit = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxBOverlap);
    VerifyResultInvariants(oHit);
    REQUIRE(oHit.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxBOverlap));

    const SGJKResult oMiss = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxBSeparated);
    VerifyResultInvariants(oMiss);
    REQUIRE_FALSE(oMiss.IsIntersecting());
    REQUIRE(oMiss.m_eStatus == EGJKStatus::Separated);
    REQUIRE_FALSE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxBSeparated));
  }

  SECTION("Rotated octahedra crossing boundary")
  {
    const SConvexHull oOct = MakeOctahedron(1.0f);
    const Quat qRot = Quat::FromAxisAngle(Vec3(1.0f, 1.0f, 0.0f), kPi * 0.25f);
    const SConvexTransform oTxA = SConvexTransform::FromPositionRotation(Vec3::Zero(), qRot);
    const SConvexTransform oTxBHit = SConvexTransform::FromPosition(Vec3(1.2f, 0.0f, 0.0f));
    const SConvexTransform oTxBMiss = SConvexTransform::FromPosition(Vec3(2.5f, 0.0f, 0.0f));

    REQUIRE(IntersectGJK(oOct, oTxA, oOct, oTxBHit).IsIntersecting());
    REQUIRE_FALSE(IntersectGJK(oOct, oTxA, oOct, oTxBMiss).IsIntersecting());
  }
}

TEST_CASE("F4_03a GJK: Touching at face, edge, and vertex", "[physics][GJK][F4_03a]")
{
  const SConvexHull oUnitBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  const SConvexTransform oTxA = SConvexTransform::Identity();

  SECTION("Face-to-face touching")
  {
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(2.0f, 0.0f, 0.0f));
    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
  }

  SECTION("Edge-to-edge touching")
  {
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(2.0f, 2.0f, 0.0f));
    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
  }

  SECTION("Vertex-to-vertex touching")
  {
    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(2.0f, 2.0f, 2.0f));
    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
  }

  SECTION("Rotated box vertex touching axis-aligned box face")
  {
    const float fSqrt2 = std::sqrt(2.0f);
    const Quat qRot45Y = Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f));
    const SConvexTransform oTxB =
        SConvexTransform::FromPositionRotation(Vec3(1.0f + fSqrt2, 0.0f, 0.0f), qRot45Y);

    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxB));
  }

  SECTION("Rotated box edge touching rotated box edge")
  {
    const float fSqrt2 = std::sqrt(2.0f);
    const Quat qRot45Y = Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f));
    const SConvexTransform oTxRotA =
        SConvexTransform::FromPositionRotation(Vec3(0.0f, 0.0f, 0.0f), qRot45Y);
    const SConvexTransform oTxRotB =
        SConvexTransform::FromPositionRotation(Vec3(2.0f * fSqrt2, 0.0f, 0.0f), qRot45Y);

    const SGJKResult oRes = IntersectGJK(oUnitBox, oTxRotA, oUnitBox, oTxRotB);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.IsIntersecting());
    REQUIRE(TestGJK(oUnitBox, oTxRotA, oUnitBox, oTxRotB));
  }
}

TEST_CASE("F4_03a GJK: Mixed ConvexHull vs Analytical Primitives", "[physics][GJK][F4_03a]")
{
  const SConvexHull oBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  const SConvexHullView oBoxView = oBox.GetView();
  const SConvexTransform oTxBox = SConvexTransform::FromPositionRotation(
      Vec3(0.0f, 0.0f, 0.0f),
      Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f)));

  const SCollisionPrimitive oSphereHit =
      SCollisionPrimitive::FromSphere(SSphere(Vec3(1.8f, 0.0f, 0.0f), 0.5f));
  const SCollisionPrimitive oSphereMiss =
      SCollisionPrimitive::FromSphere(SSphere(Vec3(3.0f, 0.0f, 0.0f), 0.5f));

  const SGJKResult oResHit = IntersectGJK(oBoxView, oTxBox, oSphereHit);
  VerifyResultInvariants(oResHit);
  REQUIRE(oResHit.IsIntersecting());

  const SGJKResult oResMiss = IntersectGJK(oBoxView, oTxBox, oSphereMiss);
  VerifyResultInvariants(oResMiss);
  REQUIRE_FALSE(oResMiss.IsIntersecting());
  // Distance from rotated box tip at x=sqrt(2) to sphere at x=3 with r=0.5 is 3 - 0.5 - sqrt(2).
  const float fExpectedDist = 2.5f - std::sqrt(2.0f);
  REQUIRE(std::fabs(std::sqrt(oResMiss.m_fDistanceSquared) - fExpectedDist) <= kTol);

  // Reversed argument order: Primitive vs ConvexHull.
  const SCollisionPrimitive oCapsule =
      SCollisionPrimitive::FromCapsule(SCapsule(Vec3(0.0f, 2.0f, 0.0f), Vec3(0.0f, 3.0f, 0.0f), 0.5f));
  const SGJKResult oCapMiss = IntersectGJK(oCapsule, oBoxView, oTxBox);
  VerifyResultInvariants(oCapMiss);
  REQUIRE_FALSE(oCapMiss.IsIntersecting());
  REQUIRE(std::fabs(std::sqrt(oCapMiss.m_fDistanceSquared) - 0.5f) <= kTol);
  REQUIRE(core::math::NearlyEqual(oCapMiss.m_v3SeparatingAxis, -Vec3::UnitY(), kTol));

  const SCollisionPrimitive oBoxPrim =
      SCollisionPrimitive::FromAABB(AABB(Vec3(-0.5f, -0.5f, -0.5f), Vec3(0.5f, 0.5f, 0.5f)));
  const SGJKResult oBoxHit = IntersectGJK(oBoxPrim, oBoxView, oTxBox);
  VerifyResultInvariants(oBoxHit);
  REQUIRE(oBoxHit.IsIntersecting());
}

TEST_CASE("F4_03a GJK: Symmetry, Simplex solver, Iteration cap and Invalid inputs",
          "[physics][GJK][F4_03a]")
{
  const SConvexHull oBox = SConvexHull::MakeBox(Vec3(1.0f, 0.5f, 1.5f));

  SECTION("Symmetry of IntersectGJK(A, B) vs IntersectGJK(B, A)")
  {
    const SConvexTransform oTxA = SConvexTransform::FromPositionRotation(
        Vec3(-2.0f, 0.5f, 0.0f),
        Quat::FromEulerXYZ(Vec3(0.2f, 0.5f, -0.1f)));
    const SConvexTransform oTxB = SConvexTransform::FromPositionRotation(
        Vec3(3.0f, -0.25f, 1.0f),
        Quat::FromEulerXYZ(Vec3(-0.3f, 0.8f, 0.4f)));

    const SGJKResult oAB = IntersectGJK(oBox, oTxA, oBox, oTxB);
    const SGJKResult oBA = IntersectGJK(oBox, oTxB, oBox, oTxA);
    VerifyResultInvariants(oAB);
    VerifyResultInvariants(oBA);
    REQUIRE(oAB.IsIntersecting() == oBA.IsIntersecting());
    REQUIRE(std::fabs(oAB.m_fDistanceSquared - oBA.m_fDistanceSquared) <= kTol);
    REQUIRE(core::math::NearlyEqual(oAB.m_v3SeparatingAxis, -oBA.m_v3SeparatingAxis, kTol));
    REQUIRE(core::math::NearlyEqual(oAB.m_v3ClosestPointA, oBA.m_v3ClosestPointB, kTol));
    REQUIRE(core::math::NearlyEqual(oAB.m_v3ClosestPointB, oBA.m_v3ClosestPointA, kTol));
  }

  SECTION("Direct SolveSimplexClosestToOrigin: degenerate collinear triangle and interior tetrahedron")
  {
    // Collinear triangle along X: (-2, 1, 0), (0, 1, 0), (2, 1, 0) -> closest to origin is (0, 1, 0).
    SGJKSimplex oCollinear;
    oCollinear.PushVertex(SGJKVertex(Vec3(-2.0f, 1.0f, 0.0f), Vec3::Zero()));
    oCollinear.PushVertex(SGJKVertex(Vec3(0.0f, 1.0f, 0.0f), Vec3::Zero()));
    oCollinear.PushVertex(SGJKVertex(Vec3(2.0f, 1.0f, 0.0f), Vec3::Zero()));

    Vec3 v3Closest = Vec3::Zero();
    bool bContains = false;
    SolveSimplexClosestToOrigin(oCollinear, v3Closest, bContains);
    REQUIRE_FALSE(bContains);
    REQUIRE(oCollinear.m_uCount <= 2u);
    REQUIRE(core::math::NearlyEqual(v3Closest, Vec3(0.0f, 1.0f, 0.0f), kStrictTol));

    // Tetrahedron containing the origin preserves all 4 vertices for EPA handoff.
    SGJKSimplex oTet;
    oTet.PushVertex(SGJKVertex(Vec3(1.0f, 1.0f, 1.0f), Vec3::Zero()));
    oTet.PushVertex(SGJKVertex(Vec3(-1.0f, -1.0f, 1.0f), Vec3::Zero()));
    oTet.PushVertex(SGJKVertex(Vec3(-1.0f, 1.0f, -1.0f), Vec3::Zero()));
    oTet.PushVertex(SGJKVertex(Vec3(1.0f, -1.0f, -1.0f), Vec3::Zero()));

    SolveSimplexClosestToOrigin(oTet, v3Closest, bContains);
    REQUIRE(bContains);
    REQUIRE(oTet.m_uCount == 4u);
    REQUIRE(core::math::NearlyEqual(v3Closest, Vec3::Zero(), kStrictTol));
  }

  SECTION("Hard iteration budget terminates deterministically")
  {
    SGJKConfig oTinyBudget;
    oTinyBudget.m_uMaxIterations = 1u;

    const SConvexTransform oTxA = SConvexTransform::FromPositionRotation(
        Vec3(0.0f, 0.0f, 0.0f),
        Quat::FromEulerXYZ(Vec3(0.4f, 0.7f, 0.2f)));
    const SConvexTransform oTxB = SConvexTransform::FromPositionRotation(
        Vec3(1.3f, 0.6f, -0.5f),
        Quat::FromEulerXYZ(Vec3(-0.5f, 0.3f, 0.8f)));

    const SGJKResult oRes = IntersectGJK(oBox, oTxA, oBox, oTxB, oTinyBudget);
    VerifyResultInvariants(oRes);
    REQUIRE(oRes.m_uIterations <= 1u);
  }

  SECTION("Invalid inputs return InvalidInput safely")
  {
    const SConvexHull oEmpty;
    const SGJKResult oResEmpty = IntersectGJK(oEmpty, oBox);
    REQUIRE(oResEmpty.m_eStatus == EGJKStatus::InvalidInput);
    REQUIRE_FALSE(oResEmpty.IsIntersecting());
    REQUIRE(oResEmpty.m_oSimplex.m_uCount == 0u);

    const float fNaN = std::numeric_limits<float>::quiet_NaN();
    const SConvexTransform oBadTx(Vec3(fNaN, 0.0f, 0.0f), Quat::Identity(), Vec3::One());
    const SGJKResult oResBadTx = IntersectGJK(oBox, oBadTx, oBox, SConvexTransform::Identity());
    REQUIRE(oResBadTx.m_eStatus == EGJKStatus::InvalidInput);
    REQUIRE_FALSE(oResBadTx.IsIntersecting());

    SGJKConfig oBadConfig;
    oBadConfig.m_fIntersectionEpsilonSq = -1.0f;
    const SGJKResult oResBadCfg = IntersectGJK(oBox, oBox, oBadConfig);
    REQUIRE(oResBadCfg.m_eStatus == EGJKStatus::InvalidInput);
    REQUIRE_FALSE(oResBadCfg.IsIntersecting());
  }
}
