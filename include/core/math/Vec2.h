#pragma once

#include "core/math/MathCommon.h"

namespace core::math
{

struct Vec2
{
  float m_fX;
  float m_fY;

  constexpr Vec2() noexcept
    : m_fX(0.0f)
    , m_fY(0.0f)
  {
  }

  explicit constexpr Vec2(float _fScalar) noexcept
    : m_fX(_fScalar)
    , m_fY(_fScalar)
  {
  }

  constexpr Vec2(float _fX, float _fY) noexcept
    : m_fX(_fX)
    , m_fY(_fY)
  {
  }

  [[nodiscard]] static constexpr Vec2 Zero() noexcept
  {
    return Vec2(0.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec2 One() noexcept
  {
    return Vec2(1.0f, 1.0f);
  }

  [[nodiscard]] static constexpr Vec2 UnitX() noexcept
  {
    return Vec2(1.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec2 UnitY() noexcept
  {
    return Vec2(0.0f, 1.0f);
  }

  [[nodiscard]] float& operator[](uint32_t _uIndex) noexcept;
  [[nodiscard]] float operator[](uint32_t _uIndex) const noexcept;
  [[nodiscard]] float* Data() noexcept;
  [[nodiscard]] const float* Data() const noexcept;

  [[nodiscard]] Vec2 operator-() const noexcept;
  [[nodiscard]] Vec2 operator+(const Vec2& _v2Rhs) const noexcept;
  [[nodiscard]] Vec2 operator-(const Vec2& _v2Rhs) const noexcept;
  [[nodiscard]] Vec2 operator*(const Vec2& _v2Rhs) const noexcept;
  [[nodiscard]] Vec2 operator/(const Vec2& _v2Rhs) const noexcept;
  [[nodiscard]] Vec2 operator*(float _fScalar) const noexcept;
  [[nodiscard]] Vec2 operator/(float _fScalar) const noexcept;

  Vec2& operator+=(const Vec2& _v2Rhs) noexcept;
  Vec2& operator-=(const Vec2& _v2Rhs) noexcept;
  Vec2& operator*=(const Vec2& _v2Rhs) noexcept;
  Vec2& operator/=(const Vec2& _v2Rhs) noexcept;
  Vec2& operator*=(float _fScalar) noexcept;
  Vec2& operator/=(float _fScalar) noexcept;

  [[nodiscard]] bool operator==(const Vec2& _v2Rhs) const noexcept;
  [[nodiscard]] bool operator!=(const Vec2& _v2Rhs) const noexcept;

  [[nodiscard]] float Length() const noexcept;
  [[nodiscard]] float LengthSquared() const noexcept;
  [[nodiscard]] Vec2 Normalize() const noexcept;
};

static_assert(sizeof(Vec2) == 8, "Vec2 must be tightly packed to 8 bytes.");
static_assert(alignof(Vec2) == 4, "Vec2 alignment must be 4 bytes.");

[[nodiscard]] Vec2 operator*(float _fScalar, const Vec2& _v2Rhs) noexcept;
[[nodiscard]] bool NearlyEqual(const Vec2& _v2Lhs, const Vec2& _v2Rhs, float _fEpsilon = kEpsilon) noexcept;
[[nodiscard]] float Dot(const Vec2& _v2Lhs, const Vec2& _v2Rhs) noexcept;
[[nodiscard]] float Length(const Vec2& _v2Vec) noexcept;
[[nodiscard]] float LengthSquared(const Vec2& _v2Vec) noexcept;
[[nodiscard]] Vec2 Normalize(const Vec2& _v2Vec) noexcept;
[[nodiscard]] float Distance(const Vec2& _v2A, const Vec2& _v2B) noexcept;
[[nodiscard]] float DistanceSquared(const Vec2& _v2A, const Vec2& _v2B) noexcept;
[[nodiscard]] Vec2 Lerp(const Vec2& _v2A, const Vec2& _v2B, float _fT) noexcept;
[[nodiscard]] Vec2 Min(const Vec2& _v2A, const Vec2& _v2B) noexcept;
[[nodiscard]] Vec2 Max(const Vec2& _v2A, const Vec2& _v2B) noexcept;
[[nodiscard]] Vec2 Clamp(const Vec2& _v2Value, const Vec2& _v2Min, const Vec2& _v2Max) noexcept;

} // namespace core::math
