#include "core/math/Vec4.h"

#include <cassert>
#include <cmath>

namespace core::math
{

Vec3 Vec4::XYZ() const noexcept
{
  return Vec3(m_fX, m_fY, m_fZ);
}

float& Vec4::operator[](uint32_t _uIndex) noexcept
{
  assert(_uIndex < 4u);
  if (_uIndex == 0u)
  {
    return m_fX;
  }
  if (_uIndex == 1u)
  {
    return m_fY;
  }
  if (_uIndex == 2u)
  {
    return m_fZ;
  }
  return m_fW;
}

float Vec4::operator[](uint32_t _uIndex) const noexcept
{
  assert(_uIndex < 4u);
  if (_uIndex == 0u)
  {
    return m_fX;
  }
  if (_uIndex == 1u)
  {
    return m_fY;
  }
  if (_uIndex == 2u)
  {
    return m_fZ;
  }
  return m_fW;
}

float* Vec4::Data() noexcept
{
  return &m_fX;
}

const float* Vec4::Data() const noexcept
{
  return &m_fX;
}

Vec4 Vec4::operator-() const noexcept
{
  return Vec4(-m_fX, -m_fY, -m_fZ, -m_fW);
}

Vec4 Vec4::operator+(const Vec4& _v4Rhs) const noexcept
{
  return Vec4(m_fX + _v4Rhs.m_fX, m_fY + _v4Rhs.m_fY, m_fZ + _v4Rhs.m_fZ, m_fW + _v4Rhs.m_fW);
}

Vec4 Vec4::operator-(const Vec4& _v4Rhs) const noexcept
{
  return Vec4(m_fX - _v4Rhs.m_fX, m_fY - _v4Rhs.m_fY, m_fZ - _v4Rhs.m_fZ, m_fW - _v4Rhs.m_fW);
}

Vec4 Vec4::operator*(const Vec4& _v4Rhs) const noexcept
{
  return Vec4(m_fX * _v4Rhs.m_fX, m_fY * _v4Rhs.m_fY, m_fZ * _v4Rhs.m_fZ, m_fW * _v4Rhs.m_fW);
}

Vec4 Vec4::operator/(const Vec4& _v4Rhs) const noexcept
{
  return Vec4(m_fX / _v4Rhs.m_fX, m_fY / _v4Rhs.m_fY, m_fZ / _v4Rhs.m_fZ, m_fW / _v4Rhs.m_fW);
}

Vec4 Vec4::operator*(float _fScalar) const noexcept
{
  return Vec4(m_fX * _fScalar, m_fY * _fScalar, m_fZ * _fScalar, m_fW * _fScalar);
}

Vec4 Vec4::operator/(float _fScalar) const noexcept
{
  return Vec4(m_fX / _fScalar, m_fY / _fScalar, m_fZ / _fScalar, m_fW / _fScalar);
}

Vec4& Vec4::operator+=(const Vec4& _v4Rhs) noexcept
{
  m_fX += _v4Rhs.m_fX;
  m_fY += _v4Rhs.m_fY;
  m_fZ += _v4Rhs.m_fZ;
  m_fW += _v4Rhs.m_fW;
  return *this;
}

Vec4& Vec4::operator-=(const Vec4& _v4Rhs) noexcept
{
  m_fX -= _v4Rhs.m_fX;
  m_fY -= _v4Rhs.m_fY;
  m_fZ -= _v4Rhs.m_fZ;
  m_fW -= _v4Rhs.m_fW;
  return *this;
}

Vec4& Vec4::operator*=(const Vec4& _v4Rhs) noexcept
{
  m_fX *= _v4Rhs.m_fX;
  m_fY *= _v4Rhs.m_fY;
  m_fZ *= _v4Rhs.m_fZ;
  m_fW *= _v4Rhs.m_fW;
  return *this;
}

Vec4& Vec4::operator/=(const Vec4& _v4Rhs) noexcept
{
  m_fX /= _v4Rhs.m_fX;
  m_fY /= _v4Rhs.m_fY;
  m_fZ /= _v4Rhs.m_fZ;
  m_fW /= _v4Rhs.m_fW;
  return *this;
}

Vec4& Vec4::operator*=(float _fScalar) noexcept
{
  m_fX *= _fScalar;
  m_fY *= _fScalar;
  m_fZ *= _fScalar;
  m_fW *= _fScalar;
  return *this;
}

Vec4& Vec4::operator/=(float _fScalar) noexcept
{
  m_fX /= _fScalar;
  m_fY /= _fScalar;
  m_fZ /= _fScalar;
  m_fW /= _fScalar;
  return *this;
}

bool Vec4::operator==(const Vec4& _v4Rhs) const noexcept
{
  return (m_fX == _v4Rhs.m_fX) && (m_fY == _v4Rhs.m_fY) && (m_fZ == _v4Rhs.m_fZ) && (m_fW == _v4Rhs.m_fW);
}

bool Vec4::operator!=(const Vec4& _v4Rhs) const noexcept
{
  return !(*this == _v4Rhs);
}

float Vec4::Length() const noexcept
{
  return std::sqrt(LengthSquared());
}

float Vec4::LengthSquared() const noexcept
{
  return m_fX * m_fX + m_fY * m_fY + m_fZ * m_fZ + m_fW * m_fW;
}

Vec4 Vec4::Normalize() const noexcept
{
  const float fLenSq = LengthSquared();
  if (fLenSq <= kNormalizeEpsilon * kNormalizeEpsilon)
  {
    return Vec4::Zero();
  }
  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  return Vec4(m_fX * fInvLen, m_fY * fInvLen, m_fZ * fInvLen, m_fW * fInvLen);
}

Vec4 operator*(float _fScalar, const Vec4& _v4Rhs) noexcept
{
  return _v4Rhs * _fScalar;
}

bool NearlyEqual(const Vec4& _v4Lhs, const Vec4& _v4Rhs, float _fEpsilon) noexcept
{
  return NearlyEqual(_v4Lhs.m_fX, _v4Rhs.m_fX, _fEpsilon) &&
         NearlyEqual(_v4Lhs.m_fY, _v4Rhs.m_fY, _fEpsilon) &&
         NearlyEqual(_v4Lhs.m_fZ, _v4Rhs.m_fZ, _fEpsilon) &&
         NearlyEqual(_v4Lhs.m_fW, _v4Rhs.m_fW, _fEpsilon);
}

float Dot(const Vec4& _v4Lhs, const Vec4& _v4Rhs) noexcept
{
  return _v4Lhs.m_fX * _v4Rhs.m_fX +
         _v4Lhs.m_fY * _v4Rhs.m_fY +
         _v4Lhs.m_fZ * _v4Rhs.m_fZ +
         _v4Lhs.m_fW * _v4Rhs.m_fW;
}

float Length(const Vec4& _v4Vec) noexcept
{
  return _v4Vec.Length();
}

float LengthSquared(const Vec4& _v4Vec) noexcept
{
  return _v4Vec.LengthSquared();
}

Vec4 Normalize(const Vec4& _v4Vec) noexcept
{
  return _v4Vec.Normalize();
}

float Distance(const Vec4& _v4A, const Vec4& _v4B) noexcept
{
  return (_v4B - _v4A).Length();
}

float DistanceSquared(const Vec4& _v4A, const Vec4& _v4B) noexcept
{
  return (_v4B - _v4A).LengthSquared();
}

Vec4 Lerp(const Vec4& _v4A, const Vec4& _v4B, float _fT) noexcept
{
  return Vec4(
    Lerp(_v4A.m_fX, _v4B.m_fX, _fT),
    Lerp(_v4A.m_fY, _v4B.m_fY, _fT),
    Lerp(_v4A.m_fZ, _v4B.m_fZ, _fT),
    Lerp(_v4A.m_fW, _v4B.m_fW, _fT));
}

Vec4 Min(const Vec4& _v4A, const Vec4& _v4B) noexcept
{
  return Vec4(
    Min(_v4A.m_fX, _v4B.m_fX),
    Min(_v4A.m_fY, _v4B.m_fY),
    Min(_v4A.m_fZ, _v4B.m_fZ),
    Min(_v4A.m_fW, _v4B.m_fW));
}

Vec4 Max(const Vec4& _v4A, const Vec4& _v4B) noexcept
{
  return Vec4(
    Max(_v4A.m_fX, _v4B.m_fX),
    Max(_v4A.m_fY, _v4B.m_fY),
    Max(_v4A.m_fZ, _v4B.m_fZ),
    Max(_v4A.m_fW, _v4B.m_fW));
}

Vec4 Clamp(const Vec4& _v4Value, const Vec4& _v4Min, const Vec4& _v4Max) noexcept
{
  return Vec4(
    Clamp(_v4Value.m_fX, _v4Min.m_fX, _v4Max.m_fX),
    Clamp(_v4Value.m_fY, _v4Min.m_fY, _v4Max.m_fY),
    Clamp(_v4Value.m_fZ, _v4Min.m_fZ, _v4Max.m_fZ),
    Clamp(_v4Value.m_fW, _v4Min.m_fW, _v4Max.m_fW));
}

} // namespace core::math
