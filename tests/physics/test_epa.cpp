#include <catch2/catch_test_macros.hpp>

#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"
#include "physics/ContactManifold.h"
#include "physics/ConvexHull.h"
#include "physics/EPA.h"
#include "physics/GJK.h"
#include "physics/Narrowphase.h"

#include <cmath>
#include <cstdint>
#include <limits>

using core::math::AABB;
using core::math::Dot;
using core::math::Quat;
using core::math::Radians;
using core::math::Vec3;
using namespace physics;

namespace
{

constexpr float kTol = 2.0e-3f;
constexpr float kStrictTol = 1.0e-4f;

[[nodiscard]] bool IsFiniteVec3(const Vec3& _v3Vec) noexcept
{
  return std::isfinite(_v3Vec.m_fX) &&
         std::isfinite(_v3Vec.m_fY) &&
         std::isfinite(_v3Vec.m_fZ);
}

void VerifyPolytopeTopology(const SEPAPolytope& _oPolytope)
{
  REQUIRE(_oPolytope.m_uVertexCount >= 4u);
  REQUIRE(_oPolytope.m_uVertexCount <= kMaxEPAVertices);
  REQUIRE(_oPolytope.m_uActiveFaceCount >= 4u);
  REQUIRE(_oPolytope.m_uFacePoolHighWater <= kMaxEPAFaces);

  uint32_t uCountedActive = 0u;
  bool abReferencedVertex[kMaxEPAVertices] = {};
  for (uint32_t uIdx = 0u; uIdx < _oPolytope.m_uFacePoolHighWater; ++uIdx)
  {
    const SEPAFace& rFace = _oPolytope.m_aFaces[uIdx];
    if (!rFace.IsActive())
    {
      continue;
    }
    ++uCountedActive;

    REQUIRE(IsFiniteVec3(rFace.m_v3Normal));
    REQUIRE(std::fabs(rFace.m_v3Normal.Length() - 1.0f) <= kStrictTol);
    REQUIRE(std::isfinite(rFace.m_fPlaneDistance));
    REQUIRE(std::isfinite(rFace.m_fClosestDistanceSq));

    const Vec3 v3V0 = _oPolytope.m_aVertices[rFace.m_auVertexIndices[0u]].m_v3Point;
    REQUIRE(Dot(rFace.m_v3Normal, v3V0 - _oPolytope.m_v3InteriorPoint) > 0.0f);

    for (uint32_t uEdge = 0u; uEdge < 3u; ++uEdge)
    {
      const uint16_t uVa = rFace.m_auVertexIndices[uEdge];
      const uint16_t uVb = rFace.m_auVertexIndices[(uEdge + 1u) % 3u];
      const uint16_t uNeighborIdx = rFace.m_auAdjacentFaces[uEdge];
      const uint8_t uNeighborEdge = rFace.m_auAdjacentEdges[uEdge];

      REQUIRE(uVa < _oPolytope.m_uVertexCount);
      REQUIRE(uVb < _oPolytope.m_uVertexCount);
      abReferencedVertex[uVa] = true;
      abReferencedVertex[uVb] = true;
      REQUIRE(uNeighborIdx < _oPolytope.m_uFacePoolHighWater);
      REQUIRE(uNeighborEdge < 3u);

      const SEPAFace& rNeighbor = _oPolytope.m_aFaces[uNeighborIdx];
      REQUIRE(rNeighbor.IsActive());
      REQUIRE(rNeighbor.m_auAdjacentFaces[uNeighborEdge] == static_cast<uint16_t>(uIdx));
      REQUIRE(rNeighbor.m_auAdjacentEdges[uNeighborEdge] == static_cast<uint8_t>(uEdge));

      const uint16_t uNva = rNeighbor.m_auVertexIndices[uNeighborEdge];
      const uint16_t uNvb = rNeighbor.m_auVertexIndices[(uNeighborEdge + 1u) % 3u];
      REQUIRE(uNva == uVb);
      REQUIRE(uNvb == uVa);
    }
  }

  uint32_t uActiveVertexCount = 0u;
  for (uint32_t uV = 0u; uV < _oPolytope.m_uVertexCount; ++uV)
  {
    if (abReferencedVertex[uV])
    {
      ++uActiveVertexCount;
    }
  }

  REQUIRE(uCountedActive == _oPolytope.m_uActiveFaceCount);
  REQUIRE(uActiveVertexCount >= 4u);
  // Closed genus-0 triangulated manifold obeys Euler's formula: F = 2 * V_active - 4.
  REQUIRE(_oPolytope.m_uActiveFaceCount == ((2u * uActiveVertexCount) - 4u));
}

void VerifyEPAResultInvariants(const SEPAResult& _oResult)
{
  REQUIRE(_oResult.IsValid());
  REQUIRE(static_cast<bool>(_oResult));
  REQUIRE(IsFiniteVec3(_oResult.m_v3Normal));
  REQUIRE(IsFiniteVec3(_oResult.m_v3ContactPointA));
  REQUIRE(IsFiniteVec3(_oResult.m_v3ContactPointB));
  REQUIRE(IsFiniteVec3(_oResult.m_v3WorldContactPoint));
  REQUIRE(std::isfinite(_oResult.m_fPenetrationDepth));

  REQUIRE(std::fabs(_oResult.m_v3Normal.Length() - 1.0f) <= kStrictTol);
  REQUIRE(_oResult.m_fPenetrationDepth >= 0.0f);

  if (_oResult.m_eStatus == EEPAStatus::Touching)
  {
    REQUIRE(_oResult.m_fPenetrationDepth == 0.0f);
  }

  const float fProjectedDepth =
      Dot(_oResult.m_v3ContactPointA - _oResult.m_v3ContactPointB, _oResult.m_v3Normal);
  REQUIRE(std::fabs(fProjectedDepth - _oResult.m_fPenetrationDepth) <= kTol);

  const Vec3 v3Midpoint = (_oResult.m_v3ContactPointA + _oResult.m_v3ContactPointB) * 0.5f;
  REQUIRE(core::math::NearlyEqual(_oResult.m_v3WorldContactPoint, v3Midpoint, kStrictTol));
}

void VerifyManifoldInvariants(const SContactManifold& _oManifold)
{
  REQUIRE(_oManifold.HasContact());
  REQUIRE(_oManifold.m_uPointCount == 1u);
  REQUIRE(std::fabs(_oManifold.m_v3Normal.Length() - 1.0f) <= kStrictTol);

  const SContactPoint& rPt = _oManifold.m_aPoints[0u];
  REQUIRE(rPt.m_fPenetration >= 0.0f);
  const float fProj = Dot(rPt.m_v3PositionOnA - rPt.m_v3PositionOnB, _oManifold.m_v3Normal);
  REQUIRE(std::fabs(fProj - rPt.m_fPenetration) <= kTol);
  const Vec3 v3Mid = (rPt.m_v3PositionOnA + rPt.m_v3PositionOnB) * 0.5f;
  REQUIRE(core::math::NearlyEqual(rPt.m_v3WorldPosition, v3Mid, kStrictTol));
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

[[nodiscard]] SConvexHull MakeTriangularPrism(
    float _fRadius,
    float _fHalfHeight,
    float _fMargin = 0.0f) noexcept
{
  const float fSin60 = 0.86602540378443864676f;
  const Vec3 av3Pts[6u] = {
      Vec3(_fRadius, -_fHalfHeight, 0.0f),
      Vec3(-0.5f * _fRadius, -_fHalfHeight, _fRadius * fSin60),
      Vec3(-0.5f * _fRadius, -_fHalfHeight, -_fRadius * fSin60),
      Vec3(_fRadius, _fHalfHeight, 0.0f),
      Vec3(-0.5f * _fRadius, _fHalfHeight, _fRadius * fSin60),
      Vec3(-0.5f * _fRadius, _fHalfHeight, -_fRadius * fSin60),
  };
  return SConvexHull::FromPoints(av3Pts, 6u, _fMargin);
}

} // namespace

TEST_CASE("F4_03b EPA: Low-level InitializeEPAPolytope, FindClosestEPAFace, ExpandEPAPolytope",
          "[physics][EPA][F4_03b]")
{
  const SConvexHull oBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  const STransformedConvexHull oTxA(oBox.GetView(), SConvexTransform::FromPosition(Vec3::Zero()));
  const STransformedConvexHull oTxB(
      oBox.GetView(),
      SConvexTransform::FromPosition(Vec3(0.5f, 0.0f, 0.0f)));
  const SConvexSupportProxy oProxyA = MakeSupportProxy(oTxA);
  const SConvexSupportProxy oProxyB = MakeSupportProxy(oTxB);
  const SEPAConfig oConfig;

  SECTION("InitializeEPAPolytope inflates 1-simplex, 2-simplex, 3-simplex, and 4-simplex")
  {
    // 1-simplex at origin.
    SGJKSimplex oSimplex1;
    oSimplex1.PushVertex(SGJKVertex(Vec3(0.25f, 0.0f, 0.0f), Vec3(0.25f, 0.0f, 0.0f)));
    SEPAPolytope oPoly1;
    REQUIRE(InitializeEPAPolytope(oProxyA, oProxyB, oSimplex1, oConfig, oPoly1));
    VerifyPolytopeTopology(oPoly1);

    // 2-simplex segment crossing origin -> builds 5-vertex, 6-face hexahedron (or valid closed polytope).
    SGJKSimplex oSimplex2;
    oSimplex2.PushVertex(ComputeMinkowskiSupport(oProxyA, oProxyB, Vec3::UnitX()));
    oSimplex2.PushVertex(ComputeMinkowskiSupport(oProxyA, oProxyB, -Vec3::UnitX()));
    SEPAPolytope oPoly2;
    REQUIRE(InitializeEPAPolytope(oProxyA, oProxyB, oSimplex2, oConfig, oPoly2));
    VerifyPolytopeTopology(oPoly2);
    REQUIRE(oPoly2.m_uVertexCount == 5u);
    REQUIRE(oPoly2.m_uActiveFaceCount == 6u);

    // 3-simplex triangle containing origin.
    SGJKSimplex oSimplex3;
    oSimplex3.PushVertex(ComputeMinkowskiSupport(oProxyA, oProxyB, Vec3(1.0f, 0.0f, 0.0f)));
    oSimplex3.PushVertex(ComputeMinkowskiSupport(oProxyA, oProxyB, Vec3(-1.0f, 1.0f, 0.0f)));
    oSimplex3.PushVertex(ComputeMinkowskiSupport(oProxyA, oProxyB, Vec3(-1.0f, -1.0f, 0.0f)));
    SEPAPolytope oPoly3;
    REQUIRE(InitializeEPAPolytope(oProxyA, oProxyB, oSimplex3, oConfig, oPoly3));
    VerifyPolytopeTopology(oPoly3);

    // 4-simplex valid tetrahedron.
    SGJKSimplex oSimplex4;
    oSimplex4.PushVertex(SGJKVertex(Vec3(1.0f, 1.0f, 1.0f), Vec3::Zero()));
    oSimplex4.PushVertex(SGJKVertex(Vec3(-1.0f, -1.0f, 1.0f), Vec3::Zero()));
    oSimplex4.PushVertex(SGJKVertex(Vec3(-1.0f, 1.0f, -1.0f), Vec3::Zero()));
    oSimplex4.PushVertex(SGJKVertex(Vec3(1.0f, -1.0f, -1.0f), Vec3::Zero()));
    SEPAPolytope oPoly4;
    REQUIRE(InitializeEPAPolytope(oProxyA, oProxyB, oSimplex4, oConfig, oPoly4));
    VerifyPolytopeTopology(oPoly4);
    REQUIRE(oPoly4.m_uVertexCount == 4u);
    REQUIRE(oPoly4.m_uActiveFaceCount == 4u);
  }

  SECTION("InitializeEPAPolytope deflates coplanar 4-simplex and handles flat 2D hull")
  {
    // Coplanar 4-simplex in XY plane -> deflated and re-inflated into 3D volume.
    SGJKSimplex oCoplanar;
    oCoplanar.PushVertex(SGJKVertex(Vec3(1.0f, 1.0f, 0.0f), Vec3::Zero()));
    oCoplanar.PushVertex(SGJKVertex(Vec3(-1.0f, 1.0f, 0.0f), Vec3::Zero()));
    oCoplanar.PushVertex(SGJKVertex(Vec3(-1.0f, -1.0f, 0.0f), Vec3::Zero()));
    oCoplanar.PushVertex(SGJKVertex(Vec3(1.0f, -1.0f, 0.0f), Vec3::Zero()));

    SEPAPolytope oPoly;
    REQUIRE(InitializeEPAPolytope(oProxyA, oProxyB, oCoplanar, oConfig, oPoly));
    VerifyPolytopeTopology(oPoly);

    // Flat 2D quads in XZ plane (zero Y thickness) -> early Touching result without 3D volume.
    const SConvexHull oQuad = SConvexHull::MakeBox(Vec3(1.0f, 0.0f, 1.0f));
    const SConvexSupportProxy oQuadA = MakeSupportProxy(oQuad);
    const SConvexSupportProxy oQuadB = MakeSupportProxy(oQuad);
    const SGJKResult oGJKQuad = IntersectGJK(oQuadA, oQuadB);
    REQUIRE(oGJKQuad.IsIntersecting());

    SEPAResult oEarly;
    SEPAPolytope oFlatPoly;
    REQUIRE_FALSE(InitializeEPAPolytope(oQuadA, oQuadB, oGJKQuad.m_oSimplex, oConfig, oFlatPoly, &oEarly));
    VerifyEPAResultInvariants(oEarly);
    REQUIRE(oEarly.m_eStatus == EEPAStatus::Touching);
    REQUIRE(oEarly.m_fPenetrationDepth == 0.0f);
  }

  SECTION("FindClosestEPAFace prioritizes OriginProjectionInside and breaks ties deterministically")
  {
    SEPAPolytope oEmpty;
    REQUIRE(FindClosestEPAFace(oEmpty) == kInvalidEPAFaceIndex);

    // Regular symmetric tetrahedron centered at origin: all 4 faces have equal distance and
    // OriginProjectionInside == true -> lowest slot index (0) must win deterministically.
    SGJKSimplex oSymTet;
    oSymTet.PushVertex(SGJKVertex(Vec3(1.0f, 1.0f, 1.0f), Vec3::Zero()));
    oSymTet.PushVertex(SGJKVertex(Vec3(-1.0f, -1.0f, 1.0f), Vec3::Zero()));
    oSymTet.PushVertex(SGJKVertex(Vec3(-1.0f, 1.0f, -1.0f), Vec3::Zero()));
    oSymTet.PushVertex(SGJKVertex(Vec3(1.0f, -1.0f, -1.0f), Vec3::Zero()));

    SEPAPolytope oPoly;
    REQUIRE(InitializeEPAPolytope(oProxyA, oProxyB, oSymTet, oConfig, oPoly));
    REQUIRE(FindClosestEPAFace(oPoly) == 0u);
  }

  SECTION("ExpandEPAPolytope commits valid expansion and leaves polytope unmodified on rejection")
  {
    SGJKSimplex oTet;
    oTet.PushVertex(SGJKVertex(Vec3(1.0f, 1.0f, 1.0f), Vec3::Zero()));
    oTet.PushVertex(SGJKVertex(Vec3(-1.0f, -1.0f, 1.0f), Vec3::Zero()));
    oTet.PushVertex(SGJKVertex(Vec3(-1.0f, 1.0f, -1.0f), Vec3::Zero()));
    oTet.PushVertex(SGJKVertex(Vec3(1.0f, -1.0f, -1.0f), Vec3::Zero()));

    SEPAPolytope oPoly;
    REQUIRE(InitializeEPAPolytope(oProxyA, oProxyB, oTet, oConfig, oPoly));
    VerifyPolytopeTopology(oPoly);

    const uint16_t uClosest = FindClosestEPAFace(oPoly);
    REQUIRE(uClosest != kInvalidEPAFaceIndex);
    const Vec3 v3Normal = oPoly.m_aFaces[uClosest].m_v3Normal;

    // Rejection case 1: point behind the face (not visible) must not mutate polytope.
    SEPAHorizon oHorizon;
    const uint32_t uVertsBefore = oPoly.m_uVertexCount;
    const uint32_t uFacesBefore = oPoly.m_uActiveFaceCount;
    const SGJKVertex oInsidePt(v3Normal * 0.1f, Vec3::Zero());
    REQUIRE_FALSE(ExpandEPAPolytope(oPoly, uClosest, oInsidePt, oHorizon, oConfig));
    REQUIRE(oPoly.m_uVertexCount == uVertsBefore);
    REQUIRE(oPoly.m_uActiveFaceCount == uFacesBefore);
    VerifyPolytopeTopology(oPoly);

    // Rejection case 2: duplicate vertex must not mutate polytope.
    REQUIRE_FALSE(ExpandEPAPolytope(oPoly, uClosest, oPoly.m_aVertices[0u], oHorizon, oConfig));
    REQUIRE(oPoly.m_uVertexCount == uVertsBefore);
    REQUIRE(oPoly.m_uActiveFaceCount == uFacesBefore);

    // Valid expansion along closest face normal.
    const SGJKVertex oOuterPt(v3Normal * 2.5f, Vec3::Zero());
    REQUIRE(ExpandEPAPolytope(oPoly, uClosest, oOuterPt, oHorizon, oConfig));
    REQUIRE(oHorizon.m_uEdgeCount >= 3u);
    REQUIRE(oPoly.m_uVertexCount == uVertsBefore + 1u);
    VerifyPolytopeTopology(oPoly);
  }
}

TEST_CASE("F4_03b EPA: Known penetration depths for axis-aligned and rotated cubes",
          "[physics][EPA][F4_03b]")
{
  const SConvexHull oUnitBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));

  SECTION("Axis-aligned cubes overlapping along +X, -Y, and +Z")
  {
    // Overlap along +X: A in [-1, 1], B centered at (1.6, 0.2, -0.3) -> depth = 0.4, normal = +X.
    const SConvexTransform oTxA = SConvexTransform::Identity();
    const SConvexTransform oTxBX = SConvexTransform::FromPosition(Vec3(1.6f, 0.2f, -0.3f));
    const SEPAResult oResX = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxBX);
    VerifyEPAResultInvariants(oResX);
    REQUIRE(oResX.m_eStatus == EEPAStatus::Converged);
    REQUIRE(std::fabs(oResX.m_fPenetrationDepth - 0.4f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oResX.m_v3Normal, Vec3::UnitX(), kTol));

    // Overlap along -Y: B centered at (0.1, -1.75, 0.1) -> depth = 0.25, normal = -Y.
    const SConvexTransform oTxBY = SConvexTransform::FromPosition(Vec3(0.1f, -1.75f, 0.1f));
    const SEPAResult oResY = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxBY);
    VerifyEPAResultInvariants(oResY);
    REQUIRE(oResY.m_eStatus == EEPAStatus::Converged);
    REQUIRE(std::fabs(oResY.m_fPenetrationDepth - 0.25f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oResY.m_v3Normal, -Vec3::UnitY(), kTol));

    // Overlap along +Z: B centered at (0.0, 0.0, 1.9) -> depth = 0.1, normal = +Z.
    const SConvexTransform oTxBZ = SConvexTransform::FromPosition(Vec3(0.0f, 0.0f, 1.9f));
    const SEPAResult oResZ = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxBZ);
    VerifyEPAResultInvariants(oResZ);
    REQUIRE(oResZ.m_eStatus == EEPAStatus::Converged);
    REQUIRE(std::fabs(oResZ.m_fPenetrationDepth - 0.1f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oResZ.m_v3Normal, Vec3::UnitZ(), kTol));
  }

  SECTION("Cube rotated 45 deg around Y vs axis-aligned cube")
  {
    const float fSqrt2 = std::sqrt(2.0f);
    const float fExpectedDepth = 0.35f;
    const SConvexTransform oTxA = SConvexTransform::Identity();
    const Quat qRot45Y = Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f));
    const SConvexTransform oTxB = SConvexTransform::FromPositionRotation(
        Vec3(1.0f + fSqrt2 - fExpectedDepth, 0.0f, 0.0f),
        qRot45Y);

    const SEPAResult oRes = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyEPAResultInvariants(oRes);
    REQUIRE(oRes.m_eStatus == EEPAStatus::Converged);
    REQUIRE(std::fabs(oRes.m_fPenetrationDepth - fExpectedDepth) <= kTol);
    REQUIRE(core::math::NearlyEqual(oRes.m_v3Normal, Vec3::UnitX(), kTol));
  }

  SECTION("Cube rotated 30 deg around Z vs axis-aligned cube")
  {
    const float fAngle = Radians(30.0f);
    const float fExtentX = std::cos(fAngle) + std::sin(fAngle);
    const float fExpectedDepth = 0.2f;
    const SConvexTransform oTxA = SConvexTransform::Identity();
    const Quat qRot30Z = Quat::FromAxisAngle(Vec3::UnitZ(), fAngle);
    const SConvexTransform oTxB = SConvexTransform::FromPositionRotation(
        Vec3(1.0f + fExtentX - fExpectedDepth, 0.0f, 0.0f),
        qRot30Z);

    const SEPAResult oRes = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyEPAResultInvariants(oRes);
    REQUIRE(oRes.m_eStatus == EEPAStatus::Converged);
    REQUIRE(std::fabs(oRes.m_fPenetrationDepth - fExpectedDepth) <= kTol);
    REQUIRE(core::math::NearlyEqual(oRes.m_v3Normal, Vec3::UnitX(), kTol));
  }

  SECTION("Two cubes rotated on arbitrary 3D axes: MTV separates cleanly and is minimal")
  {
    const Quat qRotA = Quat::FromEulerXYZ(Vec3(0.45f, 0.85f, -0.35f));
    const Quat qRotB = Quat::FromEulerXYZ(Vec3(-0.6f, 0.25f, 0.75f));
    const SConvexTransform oTxA =
        SConvexTransform::FromPositionRotation(Vec3(0.0f, 0.0f, 0.0f), qRotA);
    const SConvexTransform oTxB =
        SConvexTransform::FromPositionRotation(Vec3(1.4f, 0.3f, -0.25f), qRotB);

    const SEPAResult oRes = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxB);
    VerifyEPAResultInvariants(oRes);
    REQUIRE(oRes.m_fPenetrationDepth > 0.05f);

    // Translating B by +N * (depth + eps) must strictly separate A and B.
    const SConvexTransform oTxBSeparated = SConvexTransform::FromPositionRotation(
        oTxB.m_v3Position + (oRes.m_v3Normal * (oRes.m_fPenetrationDepth + 0.01f)),
        qRotB);
    REQUIRE_FALSE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxBSeparated));

    // Translating B by +N * (depth - eps) must still overlap (confirming MTV minimality).
    const SConvexTransform oTxBStillHit = SConvexTransform::FromPositionRotation(
        oTxB.m_v3Position + (oRes.m_v3Normal * (oRes.m_fPenetrationDepth - 0.01f)),
        qRotB);
    REQUIRE(TestGJK(oUnitBox, oTxA, oUnitBox, oTxBStillHit));

    // Symmetry: swapping A and B yields equal depth and negated normal.
    const SEPAResult oResBA = ComputePenetrationGJKEPA(oUnitBox, oTxB, oUnitBox, oTxA);
    VerifyEPAResultInvariants(oResBA);
    REQUIRE(std::fabs(oResBA.m_fPenetrationDepth - oRes.m_fPenetrationDepth) <= kTol);
    REQUIRE(core::math::NearlyEqual(oResBA.m_v3Normal, -oRes.m_v3Normal, kTol));
  }
}

TEST_CASE("F4_03b EPA: Convex polyhedra (tetrahedra, prisms, octahedra) and mixed primitives",
          "[physics][EPA][F4_03b]")
{
  SECTION("Overlapping tetrahedron vs rotated octahedron")
  {
    const SConvexHull oTet = SConvexHull::MakeTetrahedron(
        Vec3(0.0f, 1.0f, 0.0f),
        Vec3(-1.0f, -1.0f, -1.0f),
        Vec3(1.0f, -1.0f, -1.0f),
        Vec3(0.0f, -1.0f, 1.0f));
    const SConvexHull oOct = MakeOctahedron(1.0f);

    const SConvexTransform oTxA = SConvexTransform::FromPositionRotation(
        Vec3(0.0f, 0.0f, 0.0f),
        Quat::FromAxisAngle(Vec3::UnitY(), Radians(20.0f)));
    const SConvexTransform oTxB = SConvexTransform::FromPositionRotation(
        Vec3(0.9f, -0.2f, 0.1f),
        Quat::FromAxisAngle(Vec3(1.0f, 0.0f, 1.0f).Normalize(), Radians(35.0f)));

    const SEPAResult oRes = ComputePenetrationGJKEPA(oTet, oTxA, oOct, oTxB);
    VerifyEPAResultInvariants(oRes);
    REQUIRE(oRes.m_fPenetrationDepth > 0.05f);

    const SConvexTransform oTxBSep = SConvexTransform::FromPositionRotation(
        oTxB.m_v3Position + (oRes.m_v3Normal * (oRes.m_fPenetrationDepth + 0.01f)),
        oTxB.m_qRotation);
    REQUIRE_FALSE(TestGJK(oTet, oTxA, oOct, oTxBSep));
  }

  SECTION("Triangular prism vs scaled convex box")
  {
    const SConvexHull oPrism = MakeTriangularPrism(1.0f, 1.0f);
    const SConvexHull oBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));

    const SConvexTransform oTxA = SConvexTransform::FromPositionRotation(
        Vec3(0.0f, 0.0f, 0.0f),
        Quat::FromEulerXYZ(Vec3(0.2f, 0.5f, 0.1f)));
    const SConvexTransform oTxB = SConvexTransform::FromTRS(
        Vec3(0.0f, 1.6f, 0.0f),
        Quat::Identity(),
        Vec3(1.5f, 0.8f, 1.2f));

    const SEPAResult oRes = ComputePenetrationGJKEPA(oPrism, oTxA, oBox, oTxB);
    VerifyEPAResultInvariants(oRes);
    REQUIRE(oRes.m_fPenetrationDepth > 0.05f);
    REQUIRE(Dot(oRes.m_v3Normal, Vec3::UnitY()) > 0.5f);

    const SConvexTransform oTxBSep = SConvexTransform::FromTRS(
        oTxB.m_v3Position + (oRes.m_v3Normal * (oRes.m_fPenetrationDepth + 0.01f)),
        oTxB.m_qRotation,
        oTxB.m_v3Scale);
    REQUIRE_FALSE(TestGJK(oPrism, oTxA, oBox, oTxBSep));
  }

  SECTION("Capsule vs convex hull (known depth) and Sphere vs convex hull")
  {
    const SConvexHull oBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
    const SConvexTransform oTxBox = SConvexTransform::Identity();

    // Vertical capsule with segment (0, 1.2, 0)-(0, 2.2, 0) and radius 0.5 -> penetrates top face
    // y = 1.0 by 0.3m along +Y (normal box -> capsule is +Y).
    const SCollisionPrimitive oCapsule = SCollisionPrimitive::FromCapsule(
        SCapsule(Vec3(0.0f, 1.2f, 0.0f), Vec3(0.0f, 2.2f, 0.0f), 0.5f));

    const SEPAResult oResBoxCap = ComputePenetrationGJKEPA(oBox.GetView(), oTxBox, oCapsule);
    VerifyEPAResultInvariants(oResBoxCap);
    REQUIRE(std::fabs(oResBoxCap.m_fPenetrationDepth - 0.3f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oResBoxCap.m_v3Normal, Vec3::UnitY(), kTol));

    // Reversed order: Capsule (A) vs Box (B) -> normal points -Y, same depth 0.3m.
    const SEPAResult oResCapBox = ComputePenetrationGJKEPA(oCapsule, oBox.GetView(), oTxBox);
    VerifyEPAResultInvariants(oResCapBox);
    REQUIRE(std::fabs(oResCapBox.m_fPenetrationDepth - 0.3f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oResCapBox.m_v3Normal, -Vec3::UnitY(), kTol));

    // Sphere vs rotated box (45 deg around Y): box tip at x = sqrt(2), sphere at x = sqrt(2) + 0.35
    // with radius 0.5 -> penetration = 0.15 along +X.
    const float fSqrt2 = std::sqrt(2.0f);
    const SConvexTransform oTxRot = SConvexTransform::FromPositionRotation(
        Vec3::Zero(),
        Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f)));
    const SCollisionPrimitive oSphere =
        SCollisionPrimitive::FromSphere(SSphere(Vec3(fSqrt2 + 0.35f, 0.0f, 0.0f), 0.5f));

    const SEPAResult oResSphere = ComputePenetrationGJKEPA(oBox.GetView(), oTxRot, oSphere);
    VerifyEPAResultInvariants(oResSphere);
    REQUIRE(std::fabs(oResSphere.m_fPenetrationDepth - 0.15f) <= kTol);
    // On a smooth sphere of radius R=0.5, duality gap eps=1e-4 bounds normal angle by O(sqrt(2*eps/R)) ~= 0.02 rad.
    REQUIRE(core::math::NearlyEqual(oResSphere.m_v3Normal, Vec3::UnitX(), 2.5e-2f));
  }
}

TEST_CASE("F4_03b EPA: Edge cases (touching, coincident centers, degenerate simplices, invalid)",
          "[physics][EPA][F4_03b]")
{
  const SConvexHull oUnitBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  const SConvexTransform oTxA = SConvexTransform::Identity();

  SECTION("Tangent/grazing contacts report Touching with depth == 0.0f")
  {
    // Face-to-face touch at x = 1.0.
    const SConvexTransform oTxFace = SConvexTransform::FromPosition(Vec3(2.0f, 0.0f, 0.0f));
    const SEPAResult oResFace = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxFace);
    VerifyEPAResultInvariants(oResFace);
    REQUIRE(oResFace.m_eStatus == EEPAStatus::Touching);
    REQUIRE(oResFace.m_fPenetrationDepth == 0.0f);
    REQUIRE(core::math::NearlyEqual(oResFace.m_v3Normal, Vec3::UnitX(), kTol));

    // Vertex-to-vertex touch at (1, 1, 1).
    const SConvexTransform oTxVert = SConvexTransform::FromPosition(Vec3(2.0f, 2.0f, 2.0f));
    const SEPAResult oResVert = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxVert);
    VerifyEPAResultInvariants(oResVert);
    REQUIRE(oResVert.m_eStatus == EEPAStatus::Touching);
    REQUIRE(oResVert.m_fPenetrationDepth == 0.0f);

    // Rotated cube corner touching axis-aligned cube face.
    const float fSqrt2 = std::sqrt(2.0f);
    const SConvexTransform oTxRotTouch = SConvexTransform::FromPositionRotation(
        Vec3(1.0f + fSqrt2, 0.0f, 0.0f),
        Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f)));
    const SEPAResult oResRot = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxRotTouch);
    VerifyEPAResultInvariants(oResRot);
    REQUIRE(oResRot.m_eStatus == EEPAStatus::Touching);
    REQUIRE(oResRot.m_fPenetrationDepth == 0.0f);
  }

  SECTION("Coincident centers resolve symmetric penetration cleanly")
  {
    const SConvexTransform oTxSame = SConvexTransform::FromPosition(Vec3(1.0f, -2.0f, 3.0f));
    const SEPAResult oResBox = ComputePenetrationGJKEPA(oUnitBox, oTxSame, oUnitBox, oTxSame);
    VerifyEPAResultInvariants(oResBox);
    REQUIRE(oResBox.m_eStatus == EEPAStatus::Converged);
    // Unit cube [-1, 1]^3 with itself has exact symmetric penetration 2.0m along a cardinal axis.
    REQUIRE(std::fabs(oResBox.m_fPenetrationDepth - 2.0f) <= kTol);

    // Coincident spheres of radius 1.0: Minkowski difference is a sphere of radius 2.0 centered at
    // origin (all directions equally minimal), so fixed-budget EPA tessellates uniformly and returns
    // a valid bounded lower-bound approximation with exact invariants.
    const SSphere oSphere(Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    const SConvexSupportProxy oProxyS = MakeSupportProxy(oSphere);
    const SEPAResult oResSphere = ComputePenetrationGJKEPA(oProxyS, oProxyS);
    VerifyEPAResultInvariants(oResSphere);
    REQUIRE(oResSphere.m_fPenetrationDepth > 1.8f);
    REQUIRE(oResSphere.m_fPenetrationDepth <= (2.0f + kTol));

    // Slightly offset overlapping spheres have a unique minimum direction and converge accurately.
    const SSphere oSphereB(Vec3(0.4f, 0.0f, 0.0f), 1.0f);
    const SConvexSupportProxy oProxySB = MakeSupportProxy(oSphereB);
    const SEPAResult oResOffsetSpheres = ComputePenetrationGJKEPA(oProxyS, oProxySB);
    VerifyEPAResultInvariants(oResOffsetSpheres);
    REQUIRE(std::fabs(oResOffsetSpheres.m_fPenetrationDepth - 1.6f) <= kTol);
  }

  SECTION("Degenerate simplex at origin fed directly into ComputeEPA")
  {
    const STransformedConvexHull oTrA(oUnitBox.GetView(), oTxA);
    const STransformedConvexHull oTrB(
        oUnitBox.GetView(),
        SConvexTransform::FromPosition(Vec3(1.5f, 0.0f, 0.0f)));
    const SConvexSupportProxy oProxyA = MakeSupportProxy(oTrA);
    const SConvexSupportProxy oProxyB = MakeSupportProxy(oTrB);

    SGJKSimplex oPointAtOrigin;
    oPointAtOrigin.PushVertex(SGJKVertex(Vec3(0.75f, 0.0f, 0.0f), Vec3(0.75f, 0.0f, 0.0f)));

    SEPAPolytope oDebugPoly;
    const SEPAResult oRes = ComputeEPA(oProxyA, oProxyB, oPointAtOrigin, SEPAConfig{}, &oDebugPoly);
    VerifyEPAResultInvariants(oRes);
    VerifyPolytopeTopology(oDebugPoly);
    REQUIRE(std::fabs(oRes.m_fPenetrationDepth - 0.5f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oRes.m_v3Normal, Vec3::UnitX(), kTol));
  }

  SECTION("Separated shapes, invalid inputs, and hard iteration cap")
  {
    const SConvexTransform oTxSep = SConvexTransform::FromPosition(Vec3(5.0f, 0.0f, 0.0f));
    const SEPAResult oResSep = ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxSep);
    REQUIRE_FALSE(oResSep.IsValid());
    REQUIRE(oResSep.m_eStatus == EEPAStatus::NotIntersecting);

    const SConvexHull oEmpty;
    const SEPAResult oResInvalid = ComputePenetrationGJKEPA(oEmpty, oUnitBox);
    REQUIRE_FALSE(oResInvalid.IsValid());
    REQUIRE(oResInvalid.m_eStatus == EEPAStatus::InvalidInput);

    // Invalid SEPAConfig (negative epsilon).
    SEPAConfig oBadCfg;
    oBadCfg.m_fAbsoluteConvergenceEpsilon = -1.0f;
    const SEPAResult oResBadCfg =
        ComputePenetrationGJKEPA(oUnitBox, oTxA, oUnitBox, oTxA, SGJKConfig{}, oBadCfg);
    REQUIRE_FALSE(oResBadCfg.IsValid());
    REQUIRE(oResBadCfg.m_eStatus == EEPAStatus::InvalidInput);

    // Tight iteration budget on smooth spheres triggers MaxIterations with valid approximation.
    const SSphere oSphA(Vec3(0.0f, 0.0f, 0.0f), 1.0f);
    const SSphere oSphB(Vec3(1.2f, 0.0f, 0.0f), 1.0f);
    const SConvexSupportProxy oPSphA = MakeSupportProxy(oSphA);
    const SConvexSupportProxy oPSphB = MakeSupportProxy(oSphB);
    SEPAConfig oTinyCfg;
    oTinyCfg.m_uMaxIterations = 1u;
    const SEPAResult oResCap = ComputePenetrationGJKEPA(oPSphA, oPSphB, SGJKConfig{}, oTinyCfg);
    VerifyEPAResultInvariants(oResCap);
    REQUIRE(oResCap.m_uIterations <= 1u);
  }
}

TEST_CASE("F4_03b EPA: Narrowphase SContactManifold integration", "[physics][EPA][F4_03b]")
{
  const SConvexHull oBox = SConvexHull::MakeBox(Vec3(1.0f, 1.0f, 1.0f));
  const SConvexTransform oTxA = SConvexTransform::Identity();

  SECTION("PopulateManifoldFromEPA clears manifold and propagates all fields")
  {
    SContactManifold oManifold;
    oManifold.m_v3Normal = Vec3::UnitZ();
    oManifold.AddPoint(SContactPoint(Vec3::One(), Vec3::Zero(), Vec3::Zero(), 1.0f, 42u));

    SEPAResult oInvalid;
    REQUIRE_FALSE(PopulateManifoldFromEPA(oInvalid, oManifold));
    REQUIRE(oManifold.IsEmpty());

    const SConvexTransform oTxB = SConvexTransform::FromPosition(Vec3(1.5f, 0.0f, 0.0f));
    const SEPAResult oValid = ComputePenetrationGJKEPA(oBox, oTxA, oBox, oTxB);
    REQUIRE(PopulateManifoldFromEPA(oValid, oManifold));
    VerifyManifoldInvariants(oManifold);
    REQUIRE(std::fabs(oManifold.GetDeepestPenetration() - 0.5f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oManifold.m_v3Normal, Vec3::UnitX(), kTol));
  }

  SECTION("TestConvexHullPair, TestConvexHullPrimitive, TestPrimitiveConvexHull, TestConvexSupportPair")
  {
    SContactManifold oManifold;

    // Overlapping rotated cubes via TestConvexHullPair (SConvexHull overload).
    const float fSqrt2 = std::sqrt(2.0f);
    const SConvexTransform oTxRot = SConvexTransform::FromPositionRotation(
        Vec3(1.0f + fSqrt2 - 0.25f, 0.0f, 0.0f),
        Quat::FromAxisAngle(Vec3::UnitY(), Radians(45.0f)));
    REQUIRE(TestConvexHullPair(oBox, oTxA, oBox, oTxRot, oManifold));
    VerifyManifoldInvariants(oManifold);
    REQUIRE(std::fabs(oManifold.GetDeepestPenetration() - 0.25f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oManifold.m_v3Normal, Vec3::UnitX(), kTol));

    // Separated cubes clear manifold and return false.
    const SConvexTransform oTxFar = SConvexTransform::FromPosition(Vec3(6.0f, 0.0f, 0.0f));
    REQUIRE_FALSE(TestConvexHullPair(oBox.GetView(), oTxA, oBox.GetView(), oTxFar, oManifold));
    REQUIRE(oManifold.IsEmpty());

    // Mixed ConvexHull <-> Primitive (both orders) match analytical TestAABBAABB / TestSphereAABB.
    const SCollisionPrimitive oSphere =
        SCollisionPrimitive::FromSphere(SSphere(Vec3(0.0f, 1.3f, 0.0f), 0.5f));
    REQUIRE(TestConvexHullPrimitive(oBox.GetView(), oTxA, oSphere, oManifold));
    VerifyManifoldInvariants(oManifold);
    REQUIRE(std::fabs(oManifold.GetDeepestPenetration() - 0.2f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oManifold.m_v3Normal, Vec3::UnitY(), kTol));

    SContactManifold oManifoldRev;
    REQUIRE(TestPrimitiveConvexHull(oSphere, oBox.GetView(), oTxA, oManifoldRev));
    VerifyManifoldInvariants(oManifoldRev);
    REQUIRE(std::fabs(oManifoldRev.GetDeepestPenetration() - 0.2f) <= kTol);
    REQUIRE(core::math::NearlyEqual(oManifoldRev.m_v3Normal, -Vec3::UnitY(), kTol));

    // Generic TestConvexSupportPair.
    const STransformedConvexHull oTrA(oBox.GetView(), oTxA);
    const STransformedConvexHull oTrB(oBox.GetView(), oTxRot);
    SContactManifold oSupportManifold;
    REQUIRE(TestConvexSupportPair(
        MakeSupportProxy(oTrA),
        MakeSupportProxy(oTrB),
        oSupportManifold));
    VerifyManifoldInvariants(oSupportManifold);
    REQUIRE(std::fabs(oSupportManifold.GetDeepestPenetration() - 0.25f) <= kTol);
  }
}
