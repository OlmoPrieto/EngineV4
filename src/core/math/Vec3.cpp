#include "core/math/Vec3.h"

#include <cassert>
#include <cmath>

namespace core::math
{

float& Vec3::operator[](uint32_t _uIndex) noexcept
{
  assert(_uIndex < 3u);
  if (_uIndex == 0u)
  {
    return m_fX;
  }
  if (_uIndex == 1u)
  {
    return m_fY;
  }
  return m_fZ;
}

float Vec3::operator[](uint32_t _uIndex) const noexcept
{
  assert(_uIndex < 3u);
  if (_uIndex == 0u)
  {
    return m_fX;
  }
  if (_uIndex == 1u)
  {
    return m_fY;
  }
  return m_fZ;
}

float* Vec3::Data() noexcept
{
  return &m_fX;
}

const float* Vec3::Data() const noexcept
{
  return &m_fX;
}

Vec3 Vec3::operator-() const noexcept
{
  return Vec3(-m_fX, -m_fY, -m_fZ);
}

Vec3 Vec3::operator+(const Vec3& _v3Rhs) const noexcept
{
  return Vec3(m_fX + _v3Rhs.m_fX, m_fY + _v3Rhs.m_fY, m_fZ + _v3Rhs.m_fZ);
}

Vec3 Vec3::operator-(const Vec3& _v3Rhs) const noexcept
{
  return Vec3(m_fX - _v3Rhs.m_fX, m_fY - _v3Rhs.m_fY, m_fZ - _v3Rhs.m_fZ);
}

Vec3 Vec3::operator*(const Vec3& _v3Rhs) const noexcept
{
  return Vec3(m_fX * _v3Rhs.m_fX, m_fY * _v3Rhs.m_fY, m_fZ * _v3Rhs.m_fZ);
}

Vec3 Vec3::operator/(const Vec3& _v3Rhs) const noexcept
{
  return Vec3(m_fX / _v3Rhs.m_fX, m_fY / _v3Rhs.m_fY, m_fZ / _v3Rhs.m_fZ);
}

Vec3 Vec3::operator*(float _fScalar) const noexcept
{
  return Vec3(m_fX * _fScalar, m_fY * _fScalar, m_fZ * _fScalar);
}

Vec3 Vec3::operator/(float _fScalar) const noexcept
{
  return Vec3(m_fX / _fScalar, m_fY / _fScalar, m_fZ / _fScalar);
}

Vec3& Vec3::operator+=(const Vec3& _v3Rhs) noexcept
{
  m_fX += _v3Rhs.m_fX;
  m_fY += _v3Rhs.m_fY;
  m_fZ += _v3Rhs.m_fZ;
  return *this;
}

Vec3& Vec3::operator-=(const Vec3& _v3Rhs) noexcept
{
  m_fX -= _v3Rhs.m_fX;
  m_fY -= _v3Rhs.m_fY;
  m_fZ -= _v3Rhs.m_fZ;
  return *this;
}

Vec3& Vec3::operator*=(const Vec3& _v3Rhs) noexcept
{
  m_fX *= _v3Rhs.m_fX;
  m_fY *= _v3Rhs.m_fY;
  m_fZ *= _v3Rhs.m_fZ;
  return *this;
}

Vec3& Vec3::operator/=(const Vec3& _v3Rhs) noexcept
{
  m_fX /= _v3Rhs.m_fX;
  m_fY /= _v3Rhs.m_fY;
  m_fZ /= _v3Rhs.m_fZ;
  return *this;
}

Vec3& Vec3::operator*=(float _fScalar) noexcept
{
  m_fX *= _fScalar;
  m_fY *= _fScalar;
  m_fZ *= _fScalar;
  return *this;
}

Vec3& Vec3::operator/=(float _fScalar) noexcept
{
  m_fX /= _fScalar;
  m_fY /= _fScalar;
  m_fZ /= _fScalar;
  return *this;
}

bool Vec3::operator==(const Vec3& _v3Rhs) const noexcept
{
  return (m_fX == _v3Rhs.m_fX) && (m_fY == _v3Rhs.m_fY) && (m_fZ == _v3Rhs.m_fZ);
}

bool Vec3::operator!=(const Vec3& _v3Rhs) const noexcept
{
  return !(*this == _v3Rhs);
}

float Vec3::Length() const noexcept
{
  return std::sqrt(LengthSquared());
}

float Vec3::LengthSquared() const noexcept
{
  return m_fX * m_fX + m_fY * m_fY + m_fZ * m_fZ;
}

Vec3 Vec3::Normalize() const noexcept
{
  const float fLenSq = LengthSquared();
  if (fLenSq <= kNormalizeEpsilon * kNormalizeEpsilon)
  {
    return Vec3::Zero();
  }
  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  return Vec3(m_fX * fInvLen, m_fY * fInvLen, m_fZ * fInvLen);
}

Vec3 operator*(float _fScalar, const Vec3& _v3Rhs) noexcept
{
  return _v3Rhs * _fScalar;
}

bool NearlyEqual(const Vec3& _v3Lhs, const Vec3& _v3Rhs, float _fEpsilon) noexcept
{
  return NearlyEqual(_v3Lhs.m_fX, _v3Rhs.m_fX, _fEpsilon) &&
         NearlyEqual(_v3Lhs.m_fY, _v3Rhs.m_fY, _fEpsilon) &&
         NearlyEqual(_v3Lhs.m_fZ, _v3Rhs.m_fZ, _fEpsilon);
}

float Dot(const Vec3& _v3Lhs, const Vec3& _v3Rhs) noexcept
{
  return _v3Lhs.m_fX * _v3Rhs.m_fX + _v3Lhs.m_fY * _v3Rhs.m_fY + _v3Lhs.m_fZ * _v3Rhs.m_fZ;
}

Vec3 Cross(const Vec3& _v3Lhs, const Vec3& _v3Rhs) noexcept
{
  return Vec3(
    _v3Lhs.m_fY * _v3Rhs.m_fZ - _v3Lhs.m_fZ * _v3Rhs.m_fY,
    _v3Lhs.m_fZ * _v3Rhs.m_fX - _v3Lhs.m_fX * _v3Rhs.m_fZ,
    _v3Lhs.m_fX * _v3Rhs.m_fY - _v3Lhs.m_fY * _v3Rhs.m_fX);
}

float Length(const Vec3& _v3Vec) noexcept
{
  return _v3Vec.Length();
}

float LengthSquared(const Vec3& _v3Vec) noexcept
{
  return _v3Vec.LengthSquared();
}

Vec3 Normalize(const Vec3& _v3Vec) noexcept
{
  return _v3Vec.Normalize();
}

float Distance(const Vec3& _v3A, const Vec3& _v3B) noexcept
{
  return (_v3B - _v3A).Length();
}

float DistanceSquared(const Vec3& _v3A, const Vec3& _v3B) noexcept
{
  return (_v3B - _v3A).LengthSquared();
}

Vec3 Lerp(const Vec3& _v3A, const Vec3& _v3B, float _fT) noexcept
{
  return Vec3(
    Lerp(_v3A.m_fX, _v3B.m_fX, _fT),
    Lerp(_v3A.m_fY, _v3B.m_fY, _fT),
    Lerp(_v3A.m_fZ, _v3B.m_fZ, _fT));
}

Vec3 Min(const Vec3& _v3A, const Vec3& _v3B) noexcept
{
  return Vec3(
    Min(_v3A.m_fX, _v3B.m_fX),
    Min(_v3A.m_fY, _v3B.m_fY),
    Min(_v3A.m_fZ, _v3B.m_fZ));
}

Vec3 Max(const Vec3& _v3A, const Vec3& _v3B) noexcept
{
  return Vec3(
    Max(_v3A.m_fX, _v3B.m_fX),
    Max(_v3A.m_fY, _v3B.m_fY),
    Max(_v3A.m_fZ, _v3B.m_fZ));
}

Vec3 Clamp(const Vec3& _v3Value, const Vec3& _v3Min, const Vec3& _v3Max) noexcept
{
  return Vec3(
    Clamp(_v3Value.m_fX, _v3Min.m_fX, _v3Max.m_fX),
    Clamp(_v3Value.m_fY, _v3Min.m_fY, _v3Max.m_fY),
    Clamp(_v3Value.m_fZ, _v3Min.m_fZ, _v3Max.m_fZ));
}

} // namespace core::math
