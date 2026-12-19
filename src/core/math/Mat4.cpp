#include "core/math/Mat4.h"

#include <cassert>
#include <cmath>

namespace core::math
{

Vec4& Mat4::operator[](uint32_t _uCol) noexcept
{
  assert(_uCol < 4u);
  return m_av4Columns[_uCol];
}

const Vec4& Mat4::operator[](uint32_t _uCol) const noexcept
{
  assert(_uCol < 4u);
  return m_av4Columns[_uCol];
}

Vec4& Mat4::Column(uint32_t _uCol) noexcept
{
  assert(_uCol < 4u);
  return m_av4Columns[_uCol];
}

const Vec4& Mat4::Column(uint32_t _uCol) const noexcept
{
  assert(_uCol < 4u);
  return m_av4Columns[_uCol];
}

Vec4 Mat4::Row(uint32_t _uRow) const noexcept
{
  assert(_uRow < 4u);
  return Vec4(
    m_av4Columns[0][_uRow],
    m_av4Columns[1][_uRow],
    m_av4Columns[2][_uRow],
    m_av4Columns[3][_uRow]);
}

float& Mat4::operator()(uint32_t _uCol, uint32_t _uRow) noexcept
{
  assert(_uCol < 4u && _uRow < 4u);
  return m_av4Columns[_uCol][_uRow];
}

float Mat4::operator()(uint32_t _uCol, uint32_t _uRow) const noexcept
{
  assert(_uCol < 4u && _uRow < 4u);
  return m_av4Columns[_uCol][_uRow];
}

float& Mat4::At(uint32_t _uCol, uint32_t _uRow) noexcept
{
  assert(_uCol < 4u && _uRow < 4u);
  return m_av4Columns[_uCol][_uRow];
}

float Mat4::At(uint32_t _uCol, uint32_t _uRow) const noexcept
{
  assert(_uCol < 4u && _uRow < 4u);
  return m_av4Columns[_uCol][_uRow];
}

float* Mat4::Data() noexcept
{
  return m_av4Columns[0].Data();
}

const float* Mat4::Data() const noexcept
{
  return m_av4Columns[0].Data();
}

Mat4 Mat4::operator*(const Mat4& _m4Rhs) const noexcept
{
  return Mat4(
    (*this) * _m4Rhs.m_av4Columns[0],
    (*this) * _m4Rhs.m_av4Columns[1],
    (*this) * _m4Rhs.m_av4Columns[2],
    (*this) * _m4Rhs.m_av4Columns[3]);
}

Vec4 Mat4::operator*(const Vec4& _v4Rhs) const noexcept
{
  return (m_av4Columns[0] * _v4Rhs.m_fX) +
         (m_av4Columns[1] * _v4Rhs.m_fY) +
         (m_av4Columns[2] * _v4Rhs.m_fZ) +
         (m_av4Columns[3] * _v4Rhs.m_fW);
}

Vec3 Mat4::TransformPoint(const Vec3& _v3Point) const noexcept
{
  const Vec4 v4Result = (*this) * Vec4(_v3Point, 1.0f);
  if ((v4Result.m_fW != 1.0f) && (std::fabs(v4Result.m_fW) > kNormalizeEpsilon))
  {
    const float fInvW = 1.0f / v4Result.m_fW;
    return Vec3(v4Result.m_fX * fInvW, v4Result.m_fY * fInvW, v4Result.m_fZ * fInvW);
  }
  return v4Result.XYZ();
}

Vec3 Mat4::TransformDirection(const Vec3& _v3Direction) const noexcept
{
  return (m_av4Columns[0].XYZ() * _v3Direction.m_fX) +
         (m_av4Columns[1].XYZ() * _v3Direction.m_fY) +
         (m_av4Columns[2].XYZ() * _v3Direction.m_fZ);
}

Mat4 Mat4::Transpose() const noexcept
{
  return Mat4(Row(0u), Row(1u), Row(2u), Row(3u));
}

float Mat4::Determinant() const noexcept
{
  const double dM00 = static_cast<double>(m_av4Columns[0].m_fX);
  const double dM10 = static_cast<double>(m_av4Columns[0].m_fY);
  const double dM20 = static_cast<double>(m_av4Columns[0].m_fZ);
  const double dM30 = static_cast<double>(m_av4Columns[0].m_fW);

  const double dM01 = static_cast<double>(m_av4Columns[1].m_fX);
  const double dM11 = static_cast<double>(m_av4Columns[1].m_fY);
  const double dM21 = static_cast<double>(m_av4Columns[1].m_fZ);
  const double dM31 = static_cast<double>(m_av4Columns[1].m_fW);

  const double dM02 = static_cast<double>(m_av4Columns[2].m_fX);
  const double dM12 = static_cast<double>(m_av4Columns[2].m_fY);
  const double dM22 = static_cast<double>(m_av4Columns[2].m_fZ);
  const double dM32 = static_cast<double>(m_av4Columns[2].m_fW);

  const double dM03 = static_cast<double>(m_av4Columns[3].m_fX);
  const double dM13 = static_cast<double>(m_av4Columns[3].m_fY);
  const double dM23 = static_cast<double>(m_av4Columns[3].m_fZ);
  const double dM33 = static_cast<double>(m_av4Columns[3].m_fW);

  const double dS0 = dM20 * dM31 - dM30 * dM21;
  const double dS1 = dM20 * dM32 - dM30 * dM22;
  const double dS2 = dM20 * dM33 - dM30 * dM23;
  const double dS3 = dM21 * dM32 - dM31 * dM22;
  const double dS4 = dM21 * dM33 - dM31 * dM23;
  const double dS5 = dM22 * dM33 - dM32 * dM23;

  const double dC5 = dM02 * dM13 - dM12 * dM03;
  const double dC4 = dM01 * dM13 - dM11 * dM03;
  const double dC3 = dM01 * dM12 - dM11 * dM02;
  const double dC2 = dM00 * dM13 - dM10 * dM03;
  const double dC1 = dM00 * dM12 - dM10 * dM02;
  const double dC0 = dM00 * dM11 - dM10 * dM01;

  const double dDet = dC0 * dS5 - dC1 * dS4 + dC2 * dS3 + dC3 * dS2 - dC4 * dS1 + dC5 * dS0;
  return static_cast<float>(dDet);
}

Mat4 Mat4::Inverse() const noexcept
{
  Mat4 m4OutInverse;
  if (!TryInverse(m4OutInverse))
  {
    return Mat4::Identity();
  }
  return m4OutInverse;
}

bool Mat4::TryInverse(Mat4& _m4OutInverse) const noexcept
{
  const double dM00 = static_cast<double>(m_av4Columns[0].m_fX);
  const double dM10 = static_cast<double>(m_av4Columns[0].m_fY);
  const double dM20 = static_cast<double>(m_av4Columns[0].m_fZ);
  const double dM30 = static_cast<double>(m_av4Columns[0].m_fW);

  const double dM01 = static_cast<double>(m_av4Columns[1].m_fX);
  const double dM11 = static_cast<double>(m_av4Columns[1].m_fY);
  const double dM21 = static_cast<double>(m_av4Columns[1].m_fZ);
  const double dM31 = static_cast<double>(m_av4Columns[1].m_fW);

  const double dM02 = static_cast<double>(m_av4Columns[2].m_fX);
  const double dM12 = static_cast<double>(m_av4Columns[2].m_fY);
  const double dM22 = static_cast<double>(m_av4Columns[2].m_fZ);
  const double dM32 = static_cast<double>(m_av4Columns[2].m_fW);

  const double dM03 = static_cast<double>(m_av4Columns[3].m_fX);
  const double dM13 = static_cast<double>(m_av4Columns[3].m_fY);
  const double dM23 = static_cast<double>(m_av4Columns[3].m_fZ);
  const double dM33 = static_cast<double>(m_av4Columns[3].m_fW);

  const double dS0 = dM20 * dM31 - dM30 * dM21;
  const double dS1 = dM20 * dM32 - dM30 * dM22;
  const double dS2 = dM20 * dM33 - dM30 * dM23;
  const double dS3 = dM21 * dM32 - dM31 * dM22;
  const double dS4 = dM21 * dM33 - dM31 * dM23;
  const double dS5 = dM22 * dM33 - dM32 * dM23;

  const double dC5 = dM02 * dM13 - dM12 * dM03;
  const double dC4 = dM01 * dM13 - dM11 * dM03;
  const double dC3 = dM01 * dM12 - dM11 * dM02;
  const double dC2 = dM00 * dM13 - dM10 * dM03;
  const double dC1 = dM00 * dM12 - dM10 * dM02;
  const double dC0 = dM00 * dM11 - dM10 * dM01;

  const double dDet = dC0 * dS5 - dC1 * dS4 + dC2 * dS3 + dC3 * dS2 - dC4 * dS1 + dC5 * dS0;
  if (std::fabs(dDet) <= static_cast<double>(kNormalizeEpsilon))
  {
    _m4OutInverse = Mat4::Identity();
    return false;
  }

  const double dInvDet = 1.0 / dDet;

  _m4OutInverse.m_av4Columns[0] = Vec4(
    static_cast<float>((dM11 * dS5 - dM12 * dS4 + dM13 * dS3) * dInvDet),
    static_cast<float>(-(dM10 * dS5 - dM12 * dS2 + dM13 * dS1) * dInvDet),
    static_cast<float>((dM10 * dS4 - dM11 * dS2 + dM13 * dS0) * dInvDet),
    static_cast<float>(-(dM10 * dS3 - dM11 * dS1 + dM12 * dS0) * dInvDet));

  _m4OutInverse.m_av4Columns[1] = Vec4(
    static_cast<float>(-(dM01 * dS5 - dM02 * dS4 + dM03 * dS3) * dInvDet),
    static_cast<float>((dM00 * dS5 - dM02 * dS2 + dM03 * dS1) * dInvDet),
    static_cast<float>(-(dM00 * dS4 - dM01 * dS2 + dM03 * dS0) * dInvDet),
    static_cast<float>((dM00 * dS3 - dM01 * dS1 + dM02 * dS0) * dInvDet));

  _m4OutInverse.m_av4Columns[2] = Vec4(
    static_cast<float>((dM31 * dC5 - dM32 * dC4 + dM33 * dC3) * dInvDet),
    static_cast<float>(-(dM30 * dC5 - dM32 * dC2 + dM33 * dC1) * dInvDet),
    static_cast<float>((dM30 * dC4 - dM31 * dC2 + dM33 * dC0) * dInvDet),
    static_cast<float>(-(dM30 * dC3 - dM31 * dC1 + dM32 * dC0) * dInvDet));

  _m4OutInverse.m_av4Columns[3] = Vec4(
    static_cast<float>(-(dM21 * dC5 - dM22 * dC4 + dM23 * dC3) * dInvDet),
    static_cast<float>((dM20 * dC5 - dM22 * dC2 + dM23 * dC1) * dInvDet),
    static_cast<float>(-(dM20 * dC4 - dM21 * dC2 + dM23 * dC0) * dInvDet),
    static_cast<float>((dM20 * dC3 - dM21 * dC1 + dM22 * dC0) * dInvDet));

  return true;
}

bool Mat4::operator==(const Mat4& _m4Rhs) const noexcept
{
  return (m_av4Columns[0] == _m4Rhs.m_av4Columns[0]) &&
         (m_av4Columns[1] == _m4Rhs.m_av4Columns[1]) &&
         (m_av4Columns[2] == _m4Rhs.m_av4Columns[2]) &&
         (m_av4Columns[3] == _m4Rhs.m_av4Columns[3]);
}

bool Mat4::operator!=(const Mat4& _m4Rhs) const noexcept
{
  return !(*this == _m4Rhs);
}

Mat4 Mat4::Translate(const Vec3& _v3Translation) noexcept
{
  return Mat4(
    Vec4(1.0f, 0.0f, 0.0f, 0.0f),
    Vec4(0.0f, 1.0f, 0.0f, 0.0f),
    Vec4(0.0f, 0.0f, 1.0f, 0.0f),
    Vec4(_v3Translation, 1.0f));
}

Mat4 Mat4::Scale(const Vec3& _v3Scale) noexcept
{
  return Mat4(
    Vec4(_v3Scale.m_fX, 0.0f, 0.0f, 0.0f),
    Vec4(0.0f, _v3Scale.m_fY, 0.0f, 0.0f),
    Vec4(0.0f, 0.0f, _v3Scale.m_fZ, 0.0f),
    Vec4(0.0f, 0.0f, 0.0f, 1.0f));
}

Mat4 Mat4::Scale(float _fUniformScale) noexcept
{
  return Scale(Vec3(_fUniformScale));
}

Mat4 Mat4::Rotate(const Vec3& _v3Axis, float _fRadians) noexcept
{
  return Quat::FromAxisAngle(_v3Axis, _fRadians).ToMat4();
}

Mat4 Mat4::FromQuat(const Quat& _qRotation) noexcept
{
  return _qRotation.ToMat4();
}

Mat4 Mat4::TRS(
  const Vec3& _v3Translation,
  const Quat& _qRotation,
  const Vec3& _v3Scale) noexcept
{
  Mat4 m4Result = _qRotation.ToMat4();
  m4Result.m_av4Columns[0] *= _v3Scale.m_fX;
  m4Result.m_av4Columns[1] *= _v3Scale.m_fY;
  m4Result.m_av4Columns[2] *= _v3Scale.m_fZ;
  m4Result.m_av4Columns[3] = Vec4(_v3Translation, 1.0f);
  return m4Result;
}

Mat4 Mat4::LookAt(
  const Vec3& _v3Eye,
  const Vec3& _v3Target,
  const Vec3& _v3Up) noexcept
{
  const Vec3 v3Forward = (_v3Target - _v3Eye).Normalize();
  const Vec3 v3Side = Cross(v3Forward, _v3Up).Normalize();
  const Vec3 v3UpOrtho = Cross(v3Side, v3Forward);

  return Mat4(
    Vec4(v3Side.m_fX, v3UpOrtho.m_fX, -v3Forward.m_fX, 0.0f),
    Vec4(v3Side.m_fY, v3UpOrtho.m_fY, -v3Forward.m_fY, 0.0f),
    Vec4(v3Side.m_fZ, v3UpOrtho.m_fZ, -v3Forward.m_fZ, 0.0f),
    Vec4(-Dot(v3Side, _v3Eye), -Dot(v3UpOrtho, _v3Eye), Dot(v3Forward, _v3Eye), 1.0f));
}

Mat4 Mat4::PerspectiveReverseZ(
  float _fFovYRadians,
  float _fAspectRatio,
  float _fNear,
  float _fFar) noexcept
{
  const float fTanHalfFov = std::tan(_fFovYRadians * 0.5f);
  const float fFocalLength = 1.0f / fTanHalfFov;
  const float fRangeInv = 1.0f / (_fFar - _fNear);

  return Mat4(
    Vec4(fFocalLength / _fAspectRatio, 0.0f, 0.0f, 0.0f),
    Vec4(0.0f, fFocalLength, 0.0f, 0.0f),
    Vec4(0.0f, 0.0f, _fNear * fRangeInv, -1.0f),
    Vec4(0.0f, 0.0f, (_fFar * _fNear) * fRangeInv, 0.0f));
}

Mat4 Mat4::PerspectiveReverseZInfinite(
  float _fFovYRadians,
  float _fAspectRatio,
  float _fNear) noexcept
{
  const float fTanHalfFov = std::tan(_fFovYRadians * 0.5f);
  const float fFocalLength = 1.0f / fTanHalfFov;

  return Mat4(
    Vec4(fFocalLength / _fAspectRatio, 0.0f, 0.0f, 0.0f),
    Vec4(0.0f, fFocalLength, 0.0f, 0.0f),
    Vec4(0.0f, 0.0f, 0.0f, -1.0f),
    Vec4(0.0f, 0.0f, _fNear, 0.0f));
}

Mat4 Mat4::OrthographicReverseZ(
  float _fLeft,
  float _fRight,
  float _fBottom,
  float _fTop,
  float _fNear,
  float _fFar) noexcept
{
  const float fInvWidth = 1.0f / (_fRight - _fLeft);
  const float fInvHeight = 1.0f / (_fTop - _fBottom);
  const float fInvDepth = 1.0f / (_fFar - _fNear);

  return Mat4(
    Vec4(2.0f * fInvWidth, 0.0f, 0.0f, 0.0f),
    Vec4(0.0f, 2.0f * fInvHeight, 0.0f, 0.0f),
    Vec4(0.0f, 0.0f, fInvDepth, 0.0f),
    Vec4(-(_fRight + _fLeft) * fInvWidth, -(_fTop + _fBottom) * fInvHeight, _fFar * fInvDepth, 1.0f));
}

bool NearlyEqual(const Mat4& _m4Lhs, const Mat4& _m4Rhs, float _fEpsilon) noexcept
{
  return NearlyEqual(_m4Lhs.m_av4Columns[0], _m4Rhs.m_av4Columns[0], _fEpsilon) &&
         NearlyEqual(_m4Lhs.m_av4Columns[1], _m4Rhs.m_av4Columns[1], _fEpsilon) &&
         NearlyEqual(_m4Lhs.m_av4Columns[2], _m4Rhs.m_av4Columns[2], _fEpsilon) &&
         NearlyEqual(_m4Lhs.m_av4Columns[3], _m4Rhs.m_av4Columns[3], _fEpsilon);
}

} // namespace core::math
