#include <catch2/catch_test_macros.hpp>

#include "core/math/Math.h"

#include <cmath>

using namespace core::math;

TEST_CASE("Math types binary layout and alignment", "[core][math][layout]")
{
  STATIC_REQUIRE(sizeof(Vec2) == 8u);
  STATIC_REQUIRE(alignof(Vec2) == 4u);

  STATIC_REQUIRE(sizeof(Vec3) == 12u);
  STATIC_REQUIRE(alignof(Vec3) == 4u);

  STATIC_REQUIRE(sizeof(Vec4) == 16u);
  STATIC_REQUIRE(alignof(Vec4) == 16u);

  STATIC_REQUIRE(sizeof(Quat) == 16u);
  STATIC_REQUIRE(alignof(Quat) == 16u);

  STATIC_REQUIRE(sizeof(Mat4) == 64u);
  STATIC_REQUIRE(alignof(Mat4) == 16u);

  STATIC_REQUIRE(sizeof(AABB) == 24u);
  STATIC_REQUIRE(alignof(AABB) == 4u);

  STATIC_REQUIRE(sizeof(Plane) == 16u);
  STATIC_REQUIRE(alignof(Plane) == 16u);

  STATIC_REQUIRE(sizeof(Frustum) == 96u);
  STATIC_REQUIRE(alignof(Frustum) == 16u);
}

TEST_CASE("MathCommon scalar utilities", "[core][math][common]")
{
  CHECK(NearlyEqual(Radians(180.0f), kPi));
  CHECK(NearlyEqual(Radians(90.0f), kHalfPi));
  CHECK(NearlyEqual(Degrees(kPi), 180.0f));
  CHECK(NearlyEqual(Degrees(kTwoPi), 360.0f));

  CHECK(Min(3.0f, -2.0f) == -2.0f);
  CHECK(Max(3.0f, -2.0f) == 3.0f);
  CHECK(Clamp(5.0f, 0.0f, 2.0f) == 2.0f);
  CHECK(Clamp(-1.0f, 0.0f, 2.0f) == 0.0f);
  CHECK(Clamp(1.5f, 0.0f, 2.0f) == 1.5f);

  CHECK(NearlyEqual(Lerp(10.0f, 20.0f, 0.25f), 12.5f));
  CHECK(NearlyZero(1.0e-6f));
  CHECK_FALSE(NearlyZero(1.0e-3f));
}

TEST_CASE("Vec2 operations", "[core][math][vec2]")
{
  const Vec2 v2Zero = Vec2::Zero();
  const Vec2 v2One = Vec2::One();
  const Vec2 v2A(3.0f, 4.0f);
  const Vec2 v2B(-1.0f, 2.0f);

  CHECK(v2Zero == Vec2(0.0f, 0.0f));
  CHECK(v2One == Vec2(1.0f));
  CHECK(Vec2::UnitX() == Vec2(1.0f, 0.0f));
  CHECK(Vec2::UnitY() == Vec2(0.0f, 1.0f));

  CHECK(v2A[0] == 3.0f);
  CHECK(v2A[1] == 4.0f);
  CHECK(v2A.Data()[0] == 3.0f);
  CHECK(v2A.Data()[1] == 4.0f);

  CHECK((-v2A) == Vec2(-3.0f, -4.0f));
  CHECK((v2A + v2B) == Vec2(2.0f, 6.0f));
  CHECK((v2A - v2B) == Vec2(4.0f, 2.0f));
  CHECK((v2A * v2B) == Vec2(-3.0f, 8.0f));
  CHECK((Vec2(6.0f, 8.0f) / Vec2(2.0f, 4.0f)) == Vec2(3.0f, 2.0f));
  CHECK((v2A * 2.0f) == Vec2(6.0f, 8.0f));
  CHECK((2.0f * v2A) == Vec2(6.0f, 8.0f));
  CHECK((Vec2(6.0f, 9.0f) / 3.0f) == Vec2(2.0f, 3.0f));

  Vec2 v2Mut = v2A;
  v2Mut += v2B;
  CHECK(v2Mut == Vec2(2.0f, 6.0f));
  v2Mut -= v2B;
  CHECK(v2Mut == v2A);
  v2Mut *= 2.0f;
  CHECK(v2Mut == Vec2(6.0f, 8.0f));
  v2Mut /= 2.0f;
  CHECK(v2Mut == v2A);

  CHECK(Dot(v2A, v2B) == 5.0f);
  CHECK(v2A.LengthSquared() == 25.0f);
  CHECK(NearlyEqual(v2A.Length(), 5.0f));
  CHECK(NearlyEqual(Distance(v2A, Vec2::Zero()), 5.0f));
  CHECK(DistanceSquared(v2A, Vec2::Zero()) == 25.0f);

  const Vec2 v2Norm = v2A.Normalize();
  CHECK(NearlyEqual(v2Norm, Vec2(0.6f, 0.8f)));
  CHECK(NearlyEqual(v2Norm.Length(), 1.0f));
  CHECK(Vec2::Zero().Normalize() == Vec2::Zero());
  CHECK(Vec2(1.0e-12f, -1.0e-12f).Normalize() == Vec2::Zero());

  CHECK(NearlyEqual(Lerp(Vec2(0.0f, 10.0f), Vec2(10.0f, 20.0f), 0.5f), Vec2(5.0f, 15.0f)));
  CHECK(Min(v2A, v2B) == Vec2(-1.0f, 2.0f));
  CHECK(Max(v2A, v2B) == Vec2(3.0f, 4.0f));
  CHECK(Clamp(Vec2(-5.0f, 10.0f), Vec2(0.0f, 0.0f), Vec2(2.0f, 4.0f)) == Vec2(0.0f, 4.0f));
}

TEST_CASE("Vec3 operations and Right-Handed basis", "[core][math][vec3]")
{
  const Vec3 v3Right = Vec3::Right();
  const Vec3 v3Up = Vec3::Up();
  const Vec3 v3Forward = Vec3::Forward();

  CHECK(v3Right == Vec3::UnitX());
  CHECK(v3Up == Vec3::UnitY());
  CHECK(v3Forward == -Vec3::UnitZ());

  // Right-Handed basis cross products: Right x Up == +Z == -Forward.
  CHECK(Cross(v3Right, v3Up) == Vec3::UnitZ());
  CHECK(Cross(v3Right, v3Up) == -v3Forward);
  CHECK(Cross(v3Up, Vec3::UnitZ()) == v3Right);
  CHECK(Cross(Vec3::UnitZ(), v3Right) == v3Up);
  CHECK(Cross(v3Forward, v3Up) == v3Right);

  const Vec3 v3A(1.0f, 2.0f, 2.0f);
  const Vec3 v3B(4.0f, -1.0f, 3.0f);

  CHECK(Vec3(Vec2(1.0f, 2.0f), 3.0f) == Vec3(1.0f, 2.0f, 3.0f));
  CHECK((v3A + v3B) == Vec3(5.0f, 1.0f, 5.0f));
  CHECK((v3A - v3B) == Vec3(-3.0f, 3.0f, -1.0f));
  CHECK((v3A * v3B) == Vec3(4.0f, -2.0f, 6.0f));
  CHECK((2.0f * v3A) == Vec3(2.0f, 4.0f, 4.0f));
  CHECK(Dot(v3A, v3B) == 8.0f);
  CHECK(NearlyEqual(v3A.Length(), 3.0f));

  const Vec3 v3Norm = Normalize(v3A);
  CHECK(NearlyEqual(v3Norm.Length(), 1.0f));
  CHECK(Vec3::Zero().Normalize() == Vec3::Zero());
  CHECK(Vec3(0.0f, 1.0e-10f, 0.0f).Normalize() == Vec3::Zero());

  CHECK(NearlyEqual(Lerp(Vec3::Zero(), Vec3(2.0f, 4.0f, 6.0f), 0.25f), Vec3(0.5f, 1.0f, 1.5f)));
  CHECK(Clamp(Vec3(-2.0f, 0.5f, 9.0f), Vec3(0.0f), Vec3(1.0f)) == Vec3(0.0f, 0.5f, 1.0f));
}

TEST_CASE("Vec4 operations", "[core][math][vec4]")
{
  const Vec4 v4A(Vec3(1.0f, 2.0f, 3.0f), 4.0f);
  const Vec4 v4B(Vec2(2.0f, 3.0f), 4.0f, 5.0f);

  CHECK(v4A.XYZ() == Vec3(1.0f, 2.0f, 3.0f));
  CHECK((v4A + v4B) == Vec4(3.0f, 5.0f, 7.0f, 9.0f));
  CHECK((v4B - v4A) == Vec4(1.0f, 1.0f, 1.0f, 1.0f));
  CHECK(Dot(v4A, v4B) == 40.0f);

  const Vec4 v4Norm = Vec4(2.0f, 0.0f, 0.0f, 0.0f).Normalize();
  CHECK(NearlyEqual(v4Norm, Vec4::UnitX()));
  CHECK(Vec4::Zero().Normalize() == Vec4::Zero());

  CHECK(Clamp(Vec4(-1.0f, 0.5f, 2.0f, 5.0f), Vec4(0.0f), Vec4(1.0f)) == Vec4(0.0f, 0.5f, 1.0f, 1.0f));
}

TEST_CASE("Mat4 algebra, column-major layout, TRS and Inverse", "[core][math][mat4]")
{
  const Mat4 m4Identity = Mat4::Identity();
  CHECK(m4Identity == Mat4());
  CHECK(NearlyEqual(m4Identity.Determinant(), 1.0f));

  // Verify column-major memory layout: Data()[col * 4 + row].
  const Mat4 m4Custom(
    Vec4(1.0f, 2.0f, 3.0f, 4.0f),
    Vec4(5.0f, 6.0f, 7.0f, 8.0f),
    Vec4(9.0f, 10.0f, 11.0f, 12.0f),
    Vec4(13.0f, 14.0f, 15.0f, 16.0f));

  CHECK(m4Custom(2u, 1u) == 10.0f);
  CHECK(m4Custom.At(3u, 0u) == 13.0f);
  CHECK(m4Custom.Row(0u) == Vec4(1.0f, 5.0f, 9.0f, 13.0f));
  CHECK(m4Custom.Data()[2u * 4u + 1u] == 10.0f);
  CHECK(m4Custom.Transpose().Transpose() == m4Custom);
  CHECK(m4Custom.Transpose().Column(0u) == m4Custom.Row(0u));

  // TRS composition: T * R * S == Mat4::TRS(t, r, s).
  const Vec3 v3Trans(10.0f, -4.0f, 7.5f);
  const Quat qRot = Quat::FromAxisAngle(Vec3(1.0f, 2.0f, -1.0f), Radians(53.0f));
  const Vec3 v3Scale(2.0f, 0.5f, 3.0f);

  const Mat4 m4TRS = Mat4::TRS(v3Trans, qRot, v3Scale);
  const Mat4 m4Composed = Mat4::Translate(v3Trans) * Mat4::FromQuat(qRot) * Mat4::Scale(v3Scale);
  CHECK(NearlyEqual(m4TRS, m4Composed));

  // TransformPoint vs TransformDirection.
  const Vec3 v3LocalPt(1.0f, 2.0f, -1.0f);
  const Vec3 v3ExpectedPt = qRot.Rotate(v3LocalPt * v3Scale) + v3Trans;
  CHECK(NearlyEqual(m4TRS.TransformPoint(v3LocalPt), v3ExpectedPt));

  const Vec3 v3ExpectedDir = qRot.Rotate(v3LocalPt * v3Scale);
  CHECK(NearlyEqual(m4TRS.TransformDirection(v3LocalPt), v3ExpectedDir));

  // Affine inverse verification: M * M^-1 == I and M^-1 * M == I.
  Mat4 m4TRSInv;
  REQUIRE(m4TRS.TryInverse(m4TRSInv));
  CHECK(NearlyEqual(m4TRS * m4TRSInv, m4Identity, 1.0e-4f));
  CHECK(NearlyEqual(m4TRSInv * m4TRS, m4Identity, 1.0e-4f));
  CHECK(NearlyEqual(m4TRSInv.TransformPoint(v3ExpectedPt), v3LocalPt, 1.0e-4f));

  // Singular matrix detection.
  Mat4 m4Singular = Mat4::Zero();
  Mat4 m4FailedInv;
  CHECK_FALSE(m4Singular.TryInverse(m4FailedInv));
  CHECK(m4Singular.Inverse() == Mat4::Identity());

  // Rank-deficient matrix (Col2 == Col0 + Col1).
  const Mat4 m4RankDeficient(
    Vec4(1.0f, 0.0f, 2.0f, 0.0f),
    Vec4(0.0f, 1.0f, 3.0f, 0.0f),
    Vec4(1.0f, 1.0f, 5.0f, 0.0f),
    Vec4(0.0f, 0.0f, 0.0f, 1.0f));
  CHECK(NearlyZero(m4RankDeficient.Determinant()));
  CHECK_FALSE(m4RankDeficient.TryInverse(m4FailedInv));
}

TEST_CASE("Mat4 LookAt and Reverse-Z projections", "[core][math][projection]")
{
  // Right-Handed LookAt.
  const Vec3 v3Eye(3.0f, 4.0f, 10.0f);
  const Vec3 v3Target(3.0f, 4.0f, 0.0f);
  const Mat4 m4View = Mat4::LookAt(v3Eye, v3Target, Vec3::Up());

  CHECK(NearlyEqual(m4View.TransformPoint(v3Eye), Vec3::Zero()));
  CHECK(NearlyEqual(m4View.TransformPoint(v3Target), Vec3(0.0f, 0.0f, -10.0f)));
  CHECK(NearlyEqual(m4View.TransformDirection(Vec3::Right()), Vec3(1.0f, 0.0f, 0.0f)));
  CHECK(NearlyEqual(m4View.TransformDirection(Vec3::Up()), Vec3(0.0f, 1.0f, 0.0f)));
  CHECK(NearlyEqual(m4View.Determinant(), 1.0f));

  // Reverse-Z finite perspective: z_view = -near -> 1.0, z_view = -far -> 0.0.
  const float fFovY = Radians(60.0f);
  const float fAspect = 16.0f / 9.0f;
  const float fNear = 0.1f;
  const float fFar = 1000.0f;
  const Mat4 m4Persp = Mat4::PerspectiveReverseZ(fFovY, fAspect, fNear, fFar);

  const Vec3 v3NdcNear = m4Persp.TransformPoint(Vec3(0.0f, 0.0f, -fNear));
  const Vec3 v3NdcMidA = m4Persp.TransformPoint(Vec3(0.0f, 0.0f, -1.0f));
  const Vec3 v3NdcMidB = m4Persp.TransformPoint(Vec3(0.0f, 0.0f, -50.0f));
  const Vec3 v3NdcFar = m4Persp.TransformPoint(Vec3(0.0f, 0.0f, -fFar));

  CHECK(NearlyEqual(v3NdcNear.m_fZ, 1.0f));
  CHECK(NearlyEqual(v3NdcFar.m_fZ, 0.0f));
  CHECK(v3NdcNear.m_fZ > v3NdcMidA.m_fZ);
  CHECK(v3NdcMidA.m_fZ > v3NdcMidB.m_fZ);
  CHECK(v3NdcMidB.m_fZ > v3NdcFar.m_fZ);

  // Verify +Y up and +X right in NDC at z_view = -10.
  const float fHalfH = 10.0f * std::tan(fFovY * 0.5f);
  const float fHalfW = fHalfH * fAspect;
  const Vec3 v3TopRightNdc = m4Persp.TransformPoint(Vec3(fHalfW, fHalfH, -10.0f));
  CHECK(NearlyEqual(v3TopRightNdc.m_fX, 1.0f));
  CHECK(NearlyEqual(v3TopRightNdc.m_fY, 1.0f));

  // Projective inverse test (ViewProj * ViewProj^-1 == I).
  const Mat4 m4ViewProj = m4Persp * m4View;
  Mat4 m4InvViewProj;
  REQUIRE(m4ViewProj.TryInverse(m4InvViewProj));
  CHECK(NearlyEqual(m4ViewProj * m4InvViewProj, Mat4::Identity(), 1.0e-4f));
  CHECK(NearlyEqual(m4InvViewProj * m4ViewProj, Mat4::Identity(), 1.0e-4f));

  // Reverse-Z infinite perspective: z_view = -near -> 1.0, z_view -> -inf -> 0.0.
  const Mat4 m4PerspInf = Mat4::PerspectiveReverseZInfinite(fFovY, fAspect, fNear);
  CHECK(NearlyEqual(m4PerspInf.TransformPoint(Vec3(0.0f, 0.0f, -fNear)).m_fZ, 1.0f));
  const float fInfZ10 = m4PerspInf.TransformPoint(Vec3(0.0f, 0.0f, -10.0f)).m_fZ;
  const float fInfZ1000 = m4PerspInf.TransformPoint(Vec3(0.0f, 0.0f, -1000.0f)).m_fZ;
  const float fInfZ100k = m4PerspInf.TransformPoint(Vec3(0.0f, 0.0f, -100000.0f)).m_fZ;
  CHECK(1.0f > fInfZ10);
  CHECK(fInfZ10 > fInfZ1000);
  CHECK(fInfZ1000 > fInfZ100k);
  CHECK(fInfZ100k > 0.0f);
  CHECK(NearlyEqual(m4PerspInf * m4PerspInf.Inverse(), Mat4::Identity(), 1.0e-4f));

  // Reverse-Z orthographic projection.
  const Mat4 m4Ortho = Mat4::OrthographicReverseZ(-20.0f, 20.0f, -10.0f, 10.0f, 1.0f, 101.0f);
  CHECK(NearlyEqual(m4Ortho.TransformPoint(Vec3(-20.0f, -10.0f, -1.0f)), Vec3(-1.0f, -1.0f, 1.0f)));
  CHECK(NearlyEqual(m4Ortho.TransformPoint(Vec3(20.0f, 10.0f, -101.0f)), Vec3(1.0f, 1.0f, 0.0f)));
  CHECK(NearlyEqual(m4Ortho.TransformPoint(Vec3(0.0f, 0.0f, -51.0f)), Vec3(0.0f, 0.0f, 0.5f)));
  CHECK(NearlyEqual(m4Ortho * m4Ortho.Inverse(), Mat4::Identity(), 1.0e-4f));
}

TEST_CASE("Quat rotations, Slerp, FromMat4/ToMat4 and Euler round-trip", "[core][math][quat]")
{
  const Quat qIdentity = Quat::Identity();
  CHECK(qIdentity == Quat(0.0f, 0.0f, 0.0f, 1.0f));
  CHECK(Quat::FromAxisAngle(Vec3::Zero(), 1.0f) == qIdentity);
  CHECK(Quat(0.0f, 0.0f, 0.0f, 0.0f).Normalize() == qIdentity);
  CHECK(Quat(0.0f, 0.0f, 0.0f, 0.0f).Inverse() == qIdentity);

  // 90 deg around +Y rotates +X -> -Z (Right -> Forward) and -Z -> -X.
  const Quat qRotY90 = Quat::FromAxisAngle(Vec3::UnitY(), kHalfPi);
  CHECK(NearlyEqual(qRotY90.Rotate(Vec3::UnitX()), -Vec3::UnitZ()));
  CHECK(NearlyEqual(qRotY90.Rotate(Vec3::UnitZ()), Vec3::UnitX()));

  // Composition consistency between Quat and Mat4.
  const Quat qA = Quat::FromAxisAngle(Vec3(1.0f, 0.5f, -0.25f), Radians(37.0f));
  const Quat qB = Quat::FromAxisAngle(Vec3(-0.3f, 1.0f, 0.8f), Radians(112.0f));
  const Quat qAB = qA * qB;
  const Vec3 v3Sample(3.0f, -2.0f, 5.0f);

  CHECK(NearlyEqual(qAB.Rotate(v3Sample), qA.Rotate(qB.Rotate(v3Sample))));
  CHECK(NearlyEqual(qAB.ToMat4(), qA.ToMat4() * qB.ToMat4()));
  CHECK(NearlyEqual(qAB.ToMat4().TransformPoint(v3Sample), qAB.Rotate(v3Sample)));

  // Conjugate & Inverse (including non-unit quaternion).
  CHECK(NearlyEqual(qA * qA.Conjugate(), qIdentity));
  const Quat qNonUnit = qA * 3.5f;
  CHECK(NearlyEqual(qNonUnit * qNonUnit.Inverse(), qIdentity));

  // Slerp constant angular velocity at t = 0, 0.25, 0.5, 1.0.
  const Quat qStart = Quat::Identity();
  const Quat qEnd = Quat::FromAxisAngle(Vec3::UnitZ(), Radians(120.0f));

  CHECK(NearlyEqual(Slerp(qStart, qEnd, 0.0f), qStart));
  CHECK(NearlyEqual(Slerp(qStart, qEnd, 0.25f), Quat::FromAxisAngle(Vec3::UnitZ(), Radians(30.0f))));
  CHECK(NearlyEqual(Slerp(qStart, qEnd, 0.5f), Quat::FromAxisAngle(Vec3::UnitZ(), Radians(60.0f))));
  CHECK(NearlyEqual(Slerp(qStart, qEnd, 1.0f), qEnd));

  // Shortest-path invariance when destination quaternion is negated (-q represents same rotation).
  const Quat qSlerpPos = Slerp(qA, qB, 0.35f);
  const Quat qSlerpNeg = Slerp(qA, -qB, 0.35f);
  CHECK(NearlyEqual(qSlerpPos.Rotate(v3Sample), qSlerpNeg.Rotate(v3Sample)));

  // Very small angle fallback to Nlerp (Dot > 0.9995f).
  const Quat qTiny = Quat::FromAxisAngle(Vec3::UnitX(), Radians(0.05f));
  const Quat qMidTiny = Slerp(qStart, qTiny, 0.5f);
  CHECK(NearlyEqual(qMidTiny.Length(), 1.0f));
  CHECK(NearlyEqual(qMidTiny, Quat::FromAxisAngle(Vec3::UnitX(), Radians(0.025f))));

  // FromMat4 / ToMat4 round-trip across all 4 Shepperd branches (including 180 deg rotations).
  const Quat aqTestRotations[6] = {
    Quat::Identity(),
    qAB,
    Quat::FromAxisAngle(Vec3::UnitX(), kPi),
    Quat::FromAxisAngle(Vec3::UnitY(), kPi),
    Quat::FromAxisAngle(Vec3::UnitZ(), kPi),
    Quat::FromAxisAngle(Vec3(-1.0f, 2.0f, -3.0f), Radians(175.0f))
  };

  for (uint32_t uIdx = 0u; uIdx < 6u; ++uIdx)
  {
    const Mat4 m4Rot = aqTestRotations[uIdx].ToMat4();
    const Quat qRecovered = Quat::FromMat4(m4Rot);
    CHECK(NearlyEqual(qRecovered.ToMat4(), m4Rot, 1.0e-4f));
    CHECK(NearlyEqual(qRecovered.Rotate(v3Sample), aqTestRotations[uIdx].Rotate(v3Sample), 1.0e-4f));
  }

  // FromEulerXYZ / ToEulerXYZ round-trip.
  const Vec3 v3Euler(Radians(25.0f), Radians(-40.0f), Radians(65.0f));
  const Quat qEuler = Quat::FromEulerXYZ(v3Euler);
  const Quat qExpectedEuler =
    Quat::FromAxisAngle(Vec3::UnitX(), v3Euler.m_fX) *
    Quat::FromAxisAngle(Vec3::UnitY(), v3Euler.m_fY) *
    Quat::FromAxisAngle(Vec3::UnitZ(), v3Euler.m_fZ);
  CHECK(NearlyEqual(qEuler, qExpectedEuler));
  CHECK(NearlyEqual(qEuler.ToEulerXYZ(), v3Euler, 1.0e-4f));

  // Gimbal lock round-trip (yaw = +-90 deg).
  const Quat qGimbalPos = Quat::FromEulerXYZ(Vec3(Radians(33.0f), kHalfPi, 0.0f));
  CHECK(NearlyEqual(Quat::FromEulerXYZ(qGimbalPos.ToEulerXYZ()).ToMat4(), qGimbalPos.ToMat4(), 1.0e-4f));

  const Quat qGimbalNeg = Quat::FromEulerXYZ(Vec3(Radians(-28.0f), -kHalfPi, 0.0f));
  CHECK(NearlyEqual(Quat::FromEulerXYZ(qGimbalNeg.ToEulerXYZ()).ToMat4(), qGimbalNeg.ToMat4(), 1.0e-4f));
}

TEST_CASE("AABB bounds, queries and affine Transform", "[core][math][aabb]")
{
  AABB oAccum = AABB::Empty();
  CHECK_FALSE(oAccum.IsValid());
  CHECK(oAccum.SurfaceArea() == 0.0f);

  oAccum.Expand(Vec3(-2.0f, 1.0f, -4.0f));
  oAccum.Expand(Vec3(4.0f, 5.0f, 2.0f));
  REQUIRE(oAccum.IsValid());
  CHECK(oAccum.m_v3Min == Vec3(-2.0f, 1.0f, -4.0f));
  CHECK(oAccum.m_v3Max == Vec3(4.0f, 5.0f, 2.0f));
  CHECK(NearlyEqual(oAccum.Center(), Vec3(1.0f, 3.0f, -1.0f)));
  CHECK(NearlyEqual(oAccum.Extents(), Vec3(3.0f, 2.0f, 3.0f)));
  CHECK(NearlyEqual(oAccum.Size(), Vec3(6.0f, 4.0f, 6.0f)));
  CHECK(NearlyEqual(oAccum.SurfaceArea(), 168.0f));

  CHECK(AABB::FromCenterExtents(Vec3(1.0f, 3.0f, -1.0f), Vec3(3.0f, 2.0f, 3.0f)) == oAccum);

  CHECK(oAccum.Contains(Vec3(1.0f, 3.0f, -1.0f)));
  CHECK(oAccum.Contains(Vec3(-2.0f, 5.0f, 2.0f)));
  CHECK_FALSE(oAccum.Contains(Vec3(4.1f, 3.0f, 0.0f)));

  const AABB oInner(Vec3(-1.0f, 2.0f, -2.0f), Vec3(2.0f, 4.0f, 1.0f));
  const AABB oOverlap(Vec3(3.0f, 4.0f, 1.0f), Vec3(8.0f, 9.0f, 6.0f));
  const AABB oDisjoint(Vec3(5.0f, 0.0f, 0.0f), Vec3(7.0f, 2.0f, 2.0f));

  CHECK(oAccum.Contains(oInner));
  CHECK_FALSE(oAccum.Contains(oOverlap));
  CHECK(oAccum.Intersects(oOverlap));
  CHECK_FALSE(oAccum.Intersects(oDisjoint));
  CHECK_FALSE(oAccum.Intersects(AABB::Empty()));

  // Verify AABB::Transform matches brute-force 8-corner transformation under TRS.
  const Mat4 m4TRS = Mat4::TRS(
    Vec3(-5.0f, 12.0f, 3.0f),
    Quat::FromAxisAngle(Vec3(1.0f, -2.0f, 0.5f), Radians(68.0f)),
    Vec3(1.5f, 2.5f, 0.75f));

  const AABB oTransformed = oAccum.Transform(m4TRS);
  AABB oBruteForce = AABB::Empty();
  for (uint32_t uCorner = 0u; uCorner < 8u; ++uCorner)
  {
    const Vec3 v3Corner(
      ((uCorner & 1u) != 0u) ? oAccum.m_v3Max.m_fX : oAccum.m_v3Min.m_fX,
      ((uCorner & 2u) != 0u) ? oAccum.m_v3Max.m_fY : oAccum.m_v3Min.m_fY,
      ((uCorner & 4u) != 0u) ? oAccum.m_v3Max.m_fZ : oAccum.m_v3Min.m_fZ);
    oBruteForce.Expand(m4TRS.TransformPoint(v3Corner));
  }

  CHECK(NearlyEqual(oTransformed, oBruteForce));
}

TEST_CASE("Plane construction and Frustum culling with Reverse-Z", "[core][math][frustum]")
{
  const Plane oPlane = Plane::FromPoints(
    Vec3(0.0f, 0.0f, 2.0f),
    Vec3(1.0f, 0.0f, 2.0f),
    Vec3(0.0f, 1.0f, 2.0f));
  CHECK(NearlyEqual(oPlane.m_v3Normal, Vec3::UnitZ()));
  CHECK(NearlyEqual(oPlane.m_fDistance, -2.0f));
  CHECK(NearlyEqual(oPlane.SignedDistance(Vec3(3.0f, -4.0f, 7.0f)), 5.0f));

  const Plane oFromPtNorm = Plane::FromPointNormal(Vec3(0.0f, 0.0f, 2.0f), Vec3(0.0f, 0.0f, 5.0f));
  CHECK(NearlyEqual(oPlane, oFromPtNorm));

  // Degenerate zero-normal plane preserves distance without dividing by zero.
  const Plane oDegenerate(Vec3::Zero(), 0.5f);
  const Plane oDegenerateNorm = oDegenerate.Normalize();
  CHECK(oDegenerateNorm.m_v3Normal == Vec3::Zero());
  CHECK(oDegenerateNorm.m_fDistance == 0.5f);

  // Build off-origin camera looking along +X (to test full View * Proj extraction, not just identity View).
  const Vec3 v3CamEye(10.0f, 5.0f, -3.0f);
  const Vec3 v3CamForward(1.0f, 0.0f, 0.0f);
  const Vec3 v3CamRight(0.0f, 0.0f, 1.0f);
  const Vec3 v3CamUp(0.0f, 1.0f, 0.0f);

  const float fNear = 1.0f;
  const float fFar = 100.0f;
  const float fFovY = Radians(90.0f);
  const float fAspect = 1.0f;

  const Mat4 m4View = Mat4::LookAt(v3CamEye, v3CamEye + v3CamForward, v3CamUp);
  const Mat4 m4Proj = Mat4::PerspectiveReverseZ(fFovY, fAspect, fNear, fFar);
  const Frustum oFrustum = Frustum::FromViewProj(m4Proj * m4View);

  // Center point 20m in front of camera (at 90 deg FOV, aspect 1, half-extent at d=20 is 20).
  const Vec3 v3InsideCenter = v3CamEye + v3CamForward * 20.0f;
  CHECK(oFrustum.ContainsPoint(v3InsideCenter));

  // Test points just inside and just outside all 6 planes.
  CHECK(oFrustum.ContainsPoint(v3CamEye + v3CamForward * (fNear + 0.05f)));
  CHECK_FALSE(oFrustum.ContainsPoint(v3CamEye + v3CamForward * (fNear - 0.05f)));
  CHECK_FALSE(oFrustum.ContainsPoint(v3CamEye - v3CamForward * 5.0f));

  CHECK(oFrustum.ContainsPoint(v3CamEye + v3CamForward * (fFar - 0.05f)));
  CHECK_FALSE(oFrustum.ContainsPoint(v3CamEye + v3CamForward * (fFar + 0.5f)));

  // Left (-v3CamRight) and Right (+v3CamRight) boundaries at distance 20 (limit is +-20).
  CHECK(oFrustum.ContainsPoint(v3InsideCenter - v3CamRight * 19.5f));
  CHECK_FALSE(oFrustum.ContainsPoint(v3InsideCenter - v3CamRight * 20.5f));
  CHECK(oFrustum.ContainsPoint(v3InsideCenter + v3CamRight * 19.5f));
  CHECK_FALSE(oFrustum.ContainsPoint(v3InsideCenter + v3CamRight * 20.5f));

  // Bottom (-v3CamUp) and Top (+v3CamUp) boundaries at distance 20 (limit is +-20).
  CHECK(oFrustum.ContainsPoint(v3InsideCenter - v3CamUp * 19.5f));
  CHECK_FALSE(oFrustum.ContainsPoint(v3InsideCenter - v3CamUp * 20.5f));
  CHECK(oFrustum.ContainsPoint(v3InsideCenter + v3CamUp * 19.5f));
  CHECK_FALSE(oFrustum.ContainsPoint(v3InsideCenter + v3CamUp * 20.5f));

  // Sphere intersection tests (secant and outside).
  const Vec3 v3BeyondFar = v3CamEye + v3CamForward * 102.0f;
  CHECK_FALSE(oFrustum.IntersectsSphere(v3BeyondFar, 1.5f));
  CHECK(oFrustum.IntersectsSphere(v3BeyondFar, 2.5f));

  const Vec3 v3BeforeNear = v3CamEye + v3CamForward * 0.5f;
  CHECK_FALSE(oFrustum.IntersectsSphere(v3BeforeNear, 0.3f));
  CHECK(oFrustum.IntersectsSphere(v3BeforeNear, 0.6f));

  // AABB intersection tests: inside, straddling Near, straddling Far, behind Near, beyond Far, outside Right.
  CHECK(oFrustum.IntersectsAABB(AABB::FromCenterExtents(v3InsideCenter, Vec3(2.0f))));
  CHECK(oFrustum.IntersectsAABB(AABB::FromCenterExtents(v3CamEye + v3CamForward * fNear, Vec3(0.25f))));
  CHECK(oFrustum.IntersectsAABB(AABB::FromCenterExtents(v3CamEye + v3CamForward * fFar, Vec3(0.5f))));
  CHECK_FALSE(oFrustum.IntersectsAABB(AABB::FromCenterExtents(v3CamEye + v3CamForward * 0.2f, Vec3(0.5f))));
  CHECK_FALSE(oFrustum.IntersectsAABB(AABB::FromCenterExtents(v3CamEye - v3CamForward * 10.0f, Vec3(2.0f))));
  CHECK_FALSE(oFrustum.IntersectsAABB(AABB::FromCenterExtents(v3CamEye + v3CamForward * 110.0f, Vec3(5.0f))));
  CHECK_FALSE(oFrustum.IntersectsAABB(AABB::FromCenterExtents(v3InsideCenter + v3CamRight * 30.0f, Vec3(2.0f))));
  CHECK_FALSE(oFrustum.IntersectsAABB(AABB::Empty()));

  // Infinite Reverse-Z frustum: never culls objects at arbitrarily large far distance, still culls Near & sides.
  const Mat4 m4ProjInf = Mat4::PerspectiveReverseZInfinite(fFovY, fAspect, fNear);
  const Frustum oFrustumInf = Frustum::FromViewProj(m4ProjInf * m4View);

  const Vec3 v3VeryFar = v3CamEye + v3CamForward * 100000.0f;
  CHECK(oFrustumInf.ContainsPoint(v3VeryFar));
  CHECK(oFrustumInf.IntersectsAABB(AABB::FromCenterExtents(v3VeryFar, Vec3(10.0f))));
  CHECK_FALSE(oFrustumInf.ContainsPoint(v3CamEye + v3CamForward * 0.5f));
  CHECK_FALSE(oFrustumInf.IntersectsAABB(AABB::FromCenterExtents(v3CamEye - v3CamForward * 5.0f, Vec3(2.0f))));
  CHECK_FALSE(oFrustumInf.ContainsPoint(v3InsideCenter + v3CamUp * 25.0f));
}
