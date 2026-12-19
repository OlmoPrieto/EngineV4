#include "core/math/Quat.h"

#include "core/math/Mat4.h"

#include <cmath>

namespace core::math
{

Quat Quat::FromAxisAngle(const Vec3& _v3Axis, float _fRadians) noexcept
{
  const Vec3 v3NormAxis = _v3Axis.Normalize();
  if (v3NormAxis == Vec3::Zero())
  {
    return Quat::Identity();
  }

  const float fHalfAngle = _fRadians * 0.5f;
  const float fSinHalf = std::sin(fHalfAngle);
  const float fCosHalf = std::cos(fHalfAngle);
  return Quat(
    v3NormAxis.m_fX * fSinHalf,
    v3NormAxis.m_fY * fSinHalf,
    v3NormAxis.m_fZ * fSinHalf,
    fCosHalf);
}

Quat Quat::FromEulerXYZ(const Vec3& _v3EulerRadians) noexcept
{
  // Intrinsic XYZ / extrinsic ZYX: q = q_x * q_y * q_z.
  const float fHalfX = _v3EulerRadians.m_fX * 0.5f;
  const float fHalfY = _v3EulerRadians.m_fY * 0.5f;
  const float fHalfZ = _v3EulerRadians.m_fZ * 0.5f;

  const float fCx = std::cos(fHalfX);
  const float fSx = std::sin(fHalfX);
  const float fCy = std::cos(fHalfY);
  const float fSy = std::sin(fHalfY);
  const float fCz = std::cos(fHalfZ);
  const float fSz = std::sin(fHalfZ);

  return Quat(
    fSx * fCy * fCz + fCx * fSy * fSz,
    fCx * fSy * fCz - fSx * fCy * fSz,
    fCx * fCy * fSz + fSx * fSy * fCz,
    fCx * fCy * fCz - fSx * fSy * fSz);
}

Vec3 Quat::ToEulerXYZ() const noexcept
{
  const Quat qNorm = Normalize();
  const float fX = qNorm.m_fX;
  const float fY = qNorm.m_fY;
  const float fZ = qNorm.m_fZ;
  const float fW = qNorm.m_fW;

  const float fSinY = 2.0f * (fX * fZ + fW * fY);
  if (std::fabs(fSinY) >= 1.0f - kEpsilon)
  {
    const float fSign = (fSinY >= 0.0f) ? 1.0f : -1.0f;
    const float fPitch = std::atan2(
      fSign * 2.0f * (fX * fY + fW * fZ),
      1.0f - 2.0f * (fX * fX + fZ * fZ));
    const float fYaw = fSign * kHalfPi;
    return Vec3(fPitch, fYaw, 0.0f);
  }

  const float fPitch = std::atan2(
    2.0f * (fW * fX - fY * fZ),
    1.0f - 2.0f * (fX * fX + fY * fY));
  const float fYaw = std::asin(Clamp(fSinY, -1.0f, 1.0f));
  const float fRoll = std::atan2(
    2.0f * (fW * fZ - fX * fY),
    1.0f - 2.0f * (fY * fY + fZ * fZ));
  return Vec3(fPitch, fYaw, fRoll);
}

Quat Quat::FromMat4(const Mat4& _m4Rotation) noexcept
{
  // Matrix elements m_{row, col} extracted from column-major _m4Rotation(col, row).
  const float fM00 = _m4Rotation(0u, 0u);
  const float fM10 = _m4Rotation(0u, 1u);
  const float fM20 = _m4Rotation(0u, 2u);

  const float fM01 = _m4Rotation(1u, 0u);
  const float fM11 = _m4Rotation(1u, 1u);
  const float fM21 = _m4Rotation(1u, 2u);

  const float fM02 = _m4Rotation(2u, 0u);
  const float fM12 = _m4Rotation(2u, 1u);
  const float fM22 = _m4Rotation(2u, 2u);

  const float fTrace = fM00 + fM11 + fM22;
  float fX = 0.0f;
  float fY = 0.0f;
  float fZ = 0.0f;
  float fW = 1.0f;

  if (fTrace > 0.0f)
  {
    const float fS = std::sqrt(fTrace + 1.0f) * 2.0f;
    const float fInvS = 1.0f / fS;
    fX = (fM21 - fM12) * fInvS;
    fY = (fM02 - fM20) * fInvS;
    fZ = (fM10 - fM01) * fInvS;
    fW = 0.25f * fS;
  }
  else if ((fM00 > fM11) && (fM00 > fM22))
  {
    const float fS = std::sqrt(1.0f + fM00 - fM11 - fM22) * 2.0f;
    const float fInvS = 1.0f / fS;
    fX = 0.25f * fS;
    fY = (fM01 + fM10) * fInvS;
    fZ = (fM02 + fM20) * fInvS;
    fW = (fM21 - fM12) * fInvS;
  }
  else if (fM11 > fM22)
  {
    const float fS = std::sqrt(1.0f + fM11 - fM00 - fM22) * 2.0f;
    const float fInvS = 1.0f / fS;
    fX = (fM01 + fM10) * fInvS;
    fY = 0.25f * fS;
    fZ = (fM12 + fM21) * fInvS;
    fW = (fM02 - fM20) * fInvS;
  }
  else
  {
    const float fS = std::sqrt(1.0f + fM22 - fM00 - fM11) * 2.0f;
    const float fInvS = 1.0f / fS;
    fX = (fM02 + fM20) * fInvS;
    fY = (fM12 + fM21) * fInvS;
    fZ = 0.25f * fS;
    fW = (fM10 - fM01) * fInvS;
  }

  return Quat(fX, fY, fZ, fW).Normalize();
}

Mat4 Quat::ToMat4() const noexcept
{
  const Quat qNorm = Normalize();
  const float fX = qNorm.m_fX;
  const float fY = qNorm.m_fY;
  const float fZ = qNorm.m_fZ;
  const float fW = qNorm.m_fW;

  const float fXX = fX * fX;
  const float fYY = fY * fY;
  const float fZZ = fZ * fZ;
  const float fXY = fX * fY;
  const float fXZ = fX * fZ;
  const float fYZ = fY * fZ;
  const float fWX = fW * fX;
  const float fWY = fW * fY;
  const float fWZ = fW * fZ;

  return Mat4(
    Vec4(1.0f - 2.0f * (fYY + fZZ), 2.0f * (fXY + fWZ), 2.0f * (fXZ - fWY), 0.0f),
    Vec4(2.0f * (fXY - fWZ), 1.0f - 2.0f * (fXX + fZZ), 2.0f * (fYZ + fWX), 0.0f),
    Vec4(2.0f * (fXZ + fWY), 2.0f * (fYZ - fWX), 1.0f - 2.0f * (fXX + fYY), 0.0f),
    Vec4(0.0f, 0.0f, 0.0f, 1.0f));
}

Quat Quat::Conjugate() const noexcept
{
  return Quat(-m_fX, -m_fY, -m_fZ, m_fW);
}

Quat Quat::Inverse() const noexcept
{
  const float fLenSq = LengthSquared();
  if (fLenSq <= kNormalizeEpsilon * kNormalizeEpsilon)
  {
    return Quat::Identity();
  }
  const float fInvLenSq = 1.0f / fLenSq;
  return Quat(-m_fX * fInvLenSq, -m_fY * fInvLenSq, -m_fZ * fInvLenSq, m_fW * fInvLenSq);
}

float Quat::Length() const noexcept
{
  return std::sqrt(LengthSquared());
}

float Quat::LengthSquared() const noexcept
{
  return m_fX * m_fX + m_fY * m_fY + m_fZ * m_fZ + m_fW * m_fW;
}

Quat Quat::Normalize() const noexcept
{
  const float fLenSq = LengthSquared();
  if (fLenSq <= kNormalizeEpsilon * kNormalizeEpsilon)
  {
    return Quat::Identity();
  }
  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  return Quat(m_fX * fInvLen, m_fY * fInvLen, m_fZ * fInvLen, m_fW * fInvLen);
}

Vec3 Quat::Rotate(const Vec3& _v3Vector) const noexcept
{
  const Vec3 v3QuatVec(m_fX, m_fY, m_fZ);
  const Vec3 v3Cross1 = Cross(v3QuatVec, _v3Vector);
  const Vec3 v3Cross2 = Cross(v3QuatVec, v3Cross1);
  return _v3Vector + (v3Cross1 * (2.0f * m_fW)) + (v3Cross2 * 2.0f);
}

Quat Quat::operator-() const noexcept
{
  return Quat(-m_fX, -m_fY, -m_fZ, -m_fW);
}

Quat Quat::operator+(const Quat& _qRhs) const noexcept
{
  return Quat(m_fX + _qRhs.m_fX, m_fY + _qRhs.m_fY, m_fZ + _qRhs.m_fZ, m_fW + _qRhs.m_fW);
}

Quat Quat::operator-(const Quat& _qRhs) const noexcept
{
  return Quat(m_fX - _qRhs.m_fX, m_fY - _qRhs.m_fY, m_fZ - _qRhs.m_fZ, m_fW - _qRhs.m_fW);
}

Quat Quat::operator*(const Quat& _qRhs) const noexcept
{
  return Quat(
    m_fW * _qRhs.m_fX + m_fX * _qRhs.m_fW + m_fY * _qRhs.m_fZ - m_fZ * _qRhs.m_fY,
    m_fW * _qRhs.m_fY - m_fX * _qRhs.m_fZ + m_fY * _qRhs.m_fW + m_fZ * _qRhs.m_fX,
    m_fW * _qRhs.m_fZ + m_fX * _qRhs.m_fY - m_fY * _qRhs.m_fX + m_fZ * _qRhs.m_fW,
    m_fW * _qRhs.m_fW - m_fX * _qRhs.m_fX - m_fY * _qRhs.m_fY - m_fZ * _qRhs.m_fZ);
}

Quat Quat::operator*(float _fScalar) const noexcept
{
  return Quat(m_fX * _fScalar, m_fY * _fScalar, m_fZ * _fScalar, m_fW * _fScalar);
}

bool Quat::operator==(const Quat& _qRhs) const noexcept
{
  return (m_fX == _qRhs.m_fX) && (m_fY == _qRhs.m_fY) && (m_fZ == _qRhs.m_fZ) && (m_fW == _qRhs.m_fW);
}

bool Quat::operator!=(const Quat& _qRhs) const noexcept
{
  return !(*this == _qRhs);
}

Quat operator*(float _fScalar, const Quat& _qRhs) noexcept
{
  return _qRhs * _fScalar;
}

bool NearlyEqual(const Quat& _qLhs, const Quat& _qRhs, float _fEpsilon) noexcept
{
  return NearlyEqual(_qLhs.m_fX, _qRhs.m_fX, _fEpsilon) &&
         NearlyEqual(_qLhs.m_fY, _qRhs.m_fY, _fEpsilon) &&
         NearlyEqual(_qLhs.m_fZ, _qRhs.m_fZ, _fEpsilon) &&
         NearlyEqual(_qLhs.m_fW, _qRhs.m_fW, _fEpsilon);
}

float Dot(const Quat& _qLhs, const Quat& _qRhs) noexcept
{
  return _qLhs.m_fX * _qRhs.m_fX +
         _qLhs.m_fY * _qRhs.m_fY +
         _qLhs.m_fZ * _qRhs.m_fZ +
         _qLhs.m_fW * _qRhs.m_fW;
}

float Length(const Quat& _qQuat) noexcept
{
  return _qQuat.Length();
}

float LengthSquared(const Quat& _qQuat) noexcept
{
  return _qQuat.LengthSquared();
}

Quat Normalize(const Quat& _qQuat) noexcept
{
  return _qQuat.Normalize();
}

Quat Lerp(const Quat& _qA, const Quat& _qB, float _fT) noexcept
{
  return _qA + (_qB - _qA) * _fT;
}

Quat Nlerp(const Quat& _qA, const Quat& _qB, float _fT) noexcept
{
  const Quat qTarget = (Dot(_qA, _qB) < 0.0f) ? -_qB : _qB;
  return Lerp(_qA, qTarget, _fT).Normalize();
}

Quat Slerp(const Quat& _qA, const Quat& _qB, float _fT) noexcept
{
  const Quat qStart = _qA.Normalize();
  Quat qEnd = _qB.Normalize();

  float fCosTheta = Dot(qStart, qEnd);
  if (fCosTheta < 0.0f)
  {
    qEnd = -qEnd;
    fCosTheta = -fCosTheta;
  }

  if (fCosTheta > 0.9995f)
  {
    return Nlerp(qStart, qEnd, _fT);
  }

  const float fClampedCos = Clamp(fCosTheta, -1.0f, 1.0f);
  const float fTheta = std::acos(fClampedCos);
  const float fSinTheta = std::sin(fTheta);
  const float fWeightA = std::sin((1.0f - _fT) * fTheta) / fSinTheta;
  const float fWeightB = std::sin(_fT * fTheta) / fSinTheta;
  return (qStart * fWeightA + qEnd * fWeightB).Normalize();
}

} // namespace core::math
