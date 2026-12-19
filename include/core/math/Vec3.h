#pragma once

#include "core/math/MathCommon.h"
#include "core/math/Vec2.h"

namespace core::math
{

struct Vec3
{
  float m_fX;
  float m_fY;
  float m_fZ;

  constexpr Vec3() noexcept
    : m_fX(0.0f)
    , m_fY(0.0f)
    , m_fZ(0.0f)
  {
  }

  explicit constexpr Vec3(float _fScalar) noexcept
    : m_fX(_fScalar)
    , m_fY(_fScalar)
    , m_fZ(_fScalar)
  {
  }

  constexpr Vec3(float _fX, float _fY, float _fZ) noexcept
    : m_fX(_fX)
    , m_fY(_fY)
    , m_fZ(_fZ)
  {
  }

  constexpr Vec3(const Vec2& _v2XY, float _fZ) noexcept
    : m_fX(_v2XY.m_fX)
    , m_fY(_v2XY.m_fY)
    , m_fZ(_fZ)
  {
  }

  [[nodiscard]] static constexpr Vec3 Zero() noexcept
  {
    return Vec3(0.0f, 0.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec3 One() noexcept
  {
    return Vec3(1.0f, 1.0f, 1.0f);
  }

  [[nodiscard]] static constexpr Vec3 UnitX() noexcept
  {
    return Vec3(1.0f, 0.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec3 UnitY() noexcept
  {
    return Vec3(0.0f, 1.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec3 UnitZ() noexcept
  {
    return Vec3(0.0f, 0.0f, 1.0f);
  }

  // Right-Handed Y-Up basis helpers (+X right, +Y up, -Z forward).
  [[nodiscard]] static constexpr Vec3 Right() noexcept
  {
    return Vec3(1.0f, 0.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec3 Up() noexcept
  {
    return Vec3(0.0f, 1.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec3 Forward() noexcept
  {
    return Vec3(0.0f, 0.0f, -1.0f);
  }

  [[nodiscard]] float& operator[](uint32_t _uIndex) noexcept;
  [[nodiscard]] float operator[](uint32_t _uIndex) const noexcept;
  [[nodiscard]] float* Data() noexcept;
  [[nodiscard]] const float* Data() const noexcept;

  [[nodiscard]] Vec3 operator-() const noexcept;
  [[nodiscard]] Vec3 operator+(const Vec3& _v3Rhs) const noexcept;
  [[nodiscard]] Vec3 operator-(const Vec3& _v3Rhs) const noexcept;
  [[nodiscard]] Vec3 operator*(const Vec3& _v3Rhs) const noexcept;
  [[nodiscard]] Vec3 operator/(const Vec3& _v3Rhs) const noexcept;
  [[nodiscard]] Vec3 operator*(float _fScalar) const noexcept;
  [[nodiscard]] Vec3 operator/(float _fScalar) const noexcept;

  Vec3& operator+=(const Vec3& _v3Rhs) noexcept;
  Vec3& operator-=(const Vec3& _v3Rhs) noexcept;
  Vec3& operator*=(const Vec3& _v3Rhs) noexcept;
  Vec3& operator/=(const Vec3& _v3Rhs) noexcept;
  Vec3& operator*=(float _fScalar) noexcept;
  Vec3& operator/=(float _fScalar) noexcept;

  [[nodiscard]] bool operator==(const Vec3& _v3Rhs) const noexcept;
  [[nodiscard]] bool operator!=(const Vec3& _v3Rhs) const noexcept;

  [[nodiscard]] float Length() const noexcept;
  [[nodiscard]] float LengthSquared() const noexcept;
  [[nodiscard]] Vec3 Normalize() const noexcept;
};

static_assert(sizeof(Vec3) == 12, "Vec3 must be tightly packed to 12 bytes.");
static_assert(alignof(Vec3) == 4, "Vec3 alignment must be 4 bytes.");

[[nodiscard]] Vec3 operator*(float _fScalar, const Vec3& _v3Rhs) noexcept;
[[nodiscard]] bool NearlyEqual(const Vec3& _v3Lhs, const Vec3& _v3Rhs, float _fEpsilon = kEpsilon) noexcept;
[[nodiscard]] float Dot(const Vec3& _v3Lhs, const Vec3& _v3Rhs) noexcept;
[[nodiscard]] Vec3 Cross(const Vec3& _v3Lhs, const Vec3& _v3Rhs) noexcept;
[[nodiscard]] float Length(const Vec3& _v3Vec) noexcept;
[[nodiscard]] float LengthSquared(const Vec3& _v3Vec) noexcept;
[[nodiscard]] Vec3 Normalize(const Vec3& _v3Vec) noexcept;
[[nodiscard]] float Distance(const Vec3& _v3A, const Vec3& _v3B) noexcept;
[[nodiscard]] float DistanceSquared(const Vec3& _v3A, const Vec3& _v3B) noexcept;
[[nodiscard]] Vec3 Lerp(const Vec3& _v3A, const Vec3& _v3B, float _fT) noexcept;
[[nodiscard]] Vec3 Min(const Vec3& _v3A, const Vec3& _v3B) noexcept;
[[nodiscard]] Vec3 Max(const Vec3& _v3A, const Vec3& _v3B) noexcept;
[[nodiscard]] Vec3 Clamp(const Vec3& _v3Value, const Vec3& _v3Min, const Vec3& _v3Max) noexcept;

} // namespace core::math
