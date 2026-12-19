#include "core/math/Vec2.h"

#include <cassert>
#include <cmath>

namespace core::math
{

float& Vec2::operator[](uint32_t _uIndex) noexcept
{
  assert(_uIndex < 2u);
  return (_uIndex == 0u) ? m_fX : m_fY;
}

float Vec2::operator[](uint32_t _uIndex) const noexcept
{
  assert(_uIndex < 2u);
  return (_uIndex == 0u) ? m_fX : m_fY;
}

float* Vec2::Data() noexcept
{
  return &m_fX;
}

const float* Vec2::Data() const noexcept
{
  return &m_fX;
}

Vec2 Vec2::operator-() const noexcept
{
  return Vec2(-m_fX, -m_fY);
}

Vec2 Vec2::operator+(const Vec2& _v2Rhs) const noexcept
{
  return Vec2(m_fX + _v2Rhs.m_fX, m_fY + _v2Rhs.m_fY);
}

Vec2 Vec2::operator-(const Vec2& _v2Rhs) const noexcept
{
  return Vec2(m_fX - _v2Rhs.m_fX, m_fY - _v2Rhs.m_fY);
}

Vec2 Vec2::operator*(const Vec2& _v2Rhs) const noexcept
{
  return Vec2(m_fX * _v2Rhs.m_fX, m_fY * _v2Rhs.m_fY);
}

Vec2 Vec2::operator/(const Vec2& _v2Rhs) const noexcept
{
  return Vec2(m_fX / _v2Rhs.m_fX, m_fY / _v2Rhs.m_fY);
}

Vec2 Vec2::operator*(float _fScalar) const noexcept
{
  return Vec2(m_fX * _fScalar, m_fY * _fScalar);
}

Vec2 Vec2::operator/(float _fScalar) const noexcept
{
  return Vec2(m_fX / _fScalar, m_fY / _fScalar);
}

Vec2& Vec2::operator+=(const Vec2& _v2Rhs) noexcept
{
  m_fX += _v2Rhs.m_fX;
  m_fY += _v2Rhs.m_fY;
  return *this;
}

Vec2& Vec2::operator-=(const Vec2& _v2Rhs) noexcept
{
  m_fX -= _v2Rhs.m_fX;
  m_fY -= _v2Rhs.m_fY;
  return *this;
}

Vec2& Vec2::operator*=(const Vec2& _v2Rhs) noexcept
{
  m_fX *= _v2Rhs.m_fX;
  m_fY *= _v2Rhs.m_fY;
  return *this;
}

Vec2& Vec2::operator/=(const Vec2& _v2Rhs) noexcept
{
  m_fX /= _v2Rhs.m_fX;
  m_fY /= _v2Rhs.m_fY;
  return *this;
}

Vec2& Vec2::operator*=(float _fScalar) noexcept
{
  m_fX *= _fScalar;
  m_fY *= _fScalar;
  return *this;
}

Vec2& Vec2::operator/=(float _fScalar) noexcept
{
  m_fX /= _fScalar;
  m_fY /= _fScalar;
  return *this;
}

bool Vec2::operator==(const Vec2& _v2Rhs) const noexcept
{
  return (m_fX == _v2Rhs.m_fX) && (m_fY == _v2Rhs.m_fY);
}

bool Vec2::operator!=(const Vec2& _v2Rhs) const noexcept
{
  return !(*this == _v2Rhs);
}

float Vec2::Length() const noexcept
{
  return std::sqrt(LengthSquared());
}

float Vec2::LengthSquared() const noexcept
{
  return m_fX * m_fX + m_fY * m_fY;
}

Vec2 Vec2::Normalize() const noexcept
{
  const float fLenSq = LengthSquared();
  if (fLenSq <= kNormalizeEpsilon * kNormalizeEpsilon)
  {
    return Vec2::Zero();
  }
  const float fInvLen = 1.0f / std::sqrt(fLenSq);
  return Vec2(m_fX * fInvLen, m_fY * fInvLen);
}

Vec2 operator*(float _fScalar, const Vec2& _v2Rhs) noexcept
{
  return _v2Rhs * _fScalar;
}

bool NearlyEqual(const Vec2& _v2Lhs, const Vec2& _v2Rhs, float _fEpsilon) noexcept
{
  return NearlyEqual(_v2Lhs.m_fX, _v2Rhs.m_fX, _fEpsilon) &&
         NearlyEqual(_v2Lhs.m_fY, _v2Rhs.m_fY, _fEpsilon);
}

float Dot(const Vec2& _v2Lhs, const Vec2& _v2Rhs) noexcept
{
  return _v2Lhs.m_fX * _v2Rhs.m_fX + _v2Lhs.m_fY * _v2Rhs.m_fY;
}

float Length(const Vec2& _v2Vec) noexcept
{
  return _v2Vec.Length();
}

float LengthSquared(const Vec2& _v2Vec) noexcept
{
  return _v2Vec.LengthSquared();
}

Vec2 Normalize(const Vec2& _v2Vec) noexcept
{
  return _v2Vec.Normalize();
}

float Distance(const Vec2& _v2A, const Vec2& _v2B) noexcept
{
  return (_v2B - _v2A).Length();
}

float DistanceSquared(const Vec2& _v2A, const Vec2& _v2B) noexcept
{
  return (_v2B - _v2A).LengthSquared();
}

Vec2 Lerp(const Vec2& _v2A, const Vec2& _v2B, float _fT) noexcept
{
  return Vec2(
    Lerp(_v2A.m_fX, _v2B.m_fX, _fT),
    Lerp(_v2A.m_fY, _v2B.m_fY, _fT));
}

Vec2 Min(const Vec2& _v2A, const Vec2& _v2B) noexcept
{
  return Vec2(
    Min(_v2A.m_fX, _v2B.m_fX),
    Min(_v2A.m_fY, _v2B.m_fY));
}

Vec2 Max(const Vec2& _v2A, const Vec2& _v2B) noexcept
{
  return Vec2(
    Max(_v2A.m_fX, _v2B.m_fX),
    Max(_v2A.m_fY, _v2B.m_fY));
}

Vec2 Clamp(const Vec2& _v2Value, const Vec2& _v2Min, const Vec2& _v2Max) noexcept
{
  return Vec2(
    Clamp(_v2Value.m_fX, _v2Min.m_fX, _v2Max.m_fX),
    Clamp(_v2Value.m_fY, _v2Min.m_fY, _v2Max.m_fY));
}

} // namespace core::math
