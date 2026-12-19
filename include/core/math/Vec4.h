#pragma once

#include "core/math/MathCommon.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"

namespace core::math
{

struct alignas(16) Vec4
{
  float m_fX;
  float m_fY;
  float m_fZ;
  float m_fW;

  constexpr Vec4() noexcept
    : m_fX(0.0f)
    , m_fY(0.0f)
    , m_fZ(0.0f)
    , m_fW(0.0f)
  {
  }

  explicit constexpr Vec4(float _fScalar) noexcept
    : m_fX(_fScalar)
    , m_fY(_fScalar)
    , m_fZ(_fScalar)
    , m_fW(_fScalar)
  {
  }

  constexpr Vec4(float _fX, float _fY, float _fZ, float _fW) noexcept
    : m_fX(_fX)
    , m_fY(_fY)
    , m_fZ(_fZ)
    , m_fW(_fW)
  {
  }

  constexpr Vec4(const Vec3& _v3XYZ, float _fW) noexcept
    : m_fX(_v3XYZ.m_fX)
    , m_fY(_v3XYZ.m_fY)
    , m_fZ(_v3XYZ.m_fZ)
    , m_fW(_fW)
  {
  }

  constexpr Vec4(const Vec2& _v2XY, float _fZ, float _fW) noexcept
    : m_fX(_v2XY.m_fX)
    , m_fY(_v2XY.m_fY)
    , m_fZ(_fZ)
    , m_fW(_fW)
  {
  }

  [[nodiscard]] static constexpr Vec4 Zero() noexcept
  {
    return Vec4(0.0f, 0.0f, 0.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec4 One() noexcept
  {
    return Vec4(1.0f, 1.0f, 1.0f, 1.0f);
  }

  [[nodiscard]] static constexpr Vec4 UnitX() noexcept
  {
    return Vec4(1.0f, 0.0f, 0.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec4 UnitY() noexcept
  {
    return Vec4(0.0f, 1.0f, 0.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec4 UnitZ() noexcept
  {
    return Vec4(0.0f, 0.0f, 1.0f, 0.0f);
  }

  [[nodiscard]] static constexpr Vec4 UnitW() noexcept
  {
    return Vec4(0.0f, 0.0f, 0.0f, 1.0f);
  }

  [[nodiscard]] Vec3 XYZ() const noexcept;

  [[nodiscard]] float& operator[](uint32_t _uIndex) noexcept;
  [[nodiscard]] float operator[](uint32_t _uIndex) const noexcept;
  [[nodiscard]] float* Data() noexcept;
  [[nodiscard]] const float* Data() const noexcept;

  [[nodiscard]] Vec4 operator-() const noexcept;
  [[nodiscard]] Vec4 operator+(const Vec4& _v4Rhs) const noexcept;
  [[nodiscard]] Vec4 operator-(const Vec4& _v4Rhs) const noexcept;
  [[nodiscard]] Vec4 operator*(const Vec4& _v4Rhs) const noexcept;
  [[nodiscard]] Vec4 operator/(const Vec4& _v4Rhs) const noexcept;
  [[nodiscard]] Vec4 operator*(float _fScalar) const noexcept;
  [[nodiscard]] Vec4 operator/(float _fScalar) const noexcept;

  Vec4& operator+=(const Vec4& _v4Rhs) noexcept;
  Vec4& operator-=(const Vec4& _v4Rhs) noexcept;
  Vec4& operator*=(const Vec4& _v4Rhs) noexcept;
  Vec4& operator/=(const Vec4& _v4Rhs) noexcept;
  Vec4& operator*=(float _fScalar) noexcept;
  Vec4& operator/=(float _fScalar) noexcept;

  [[nodiscard]] bool operator==(const Vec4& _v4Rhs) const noexcept;
  [[nodiscard]] bool operator!=(const Vec4& _v4Rhs) const noexcept;

  [[nodiscard]] float Length() const noexcept;
  [[nodiscard]] float LengthSquared() const noexcept;
  [[nodiscard]] Vec4 Normalize() const noexcept;
};

static_assert(sizeof(Vec4) == 16, "Vec4 must be 16 bytes for SIMD/GPU layout.");
static_assert(alignof(Vec4) == 16, "Vec4 must be 16-byte aligned.");

[[nodiscard]] Vec4 operator*(float _fScalar, const Vec4& _v4Rhs) noexcept;
[[nodiscard]] bool NearlyEqual(const Vec4& _v4Lhs, const Vec4& _v4Rhs, float _fEpsilon = kEpsilon) noexcept;
[[nodiscard]] float Dot(const Vec4& _v4Lhs, const Vec4& _v4Rhs) noexcept;
[[nodiscard]] float Length(const Vec4& _v4Vec) noexcept;
[[nodiscard]] float LengthSquared(const Vec4& _v4Vec) noexcept;
[[nodiscard]] Vec4 Normalize(const Vec4& _v4Vec) noexcept;
[[nodiscard]] float Distance(const Vec4& _v4A, const Vec4& _v4B) noexcept;
[[nodiscard]] float DistanceSquared(const Vec4& _v4A, const Vec4& _v4B) noexcept;
[[nodiscard]] Vec4 Lerp(const Vec4& _v4A, const Vec4& _v4B, float _fT) noexcept;
[[nodiscard]] Vec4 Min(const Vec4& _v4A, const Vec4& _v4B) noexcept;
[[nodiscard]] Vec4 Max(const Vec4& _v4A, const Vec4& _v4B) noexcept;
[[nodiscard]] Vec4 Clamp(const Vec4& _v4Value, const Vec4& _v4Min, const Vec4& _v4Max) noexcept;

} // namespace core::math
