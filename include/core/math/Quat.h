#pragma once

#include "core/math/MathCommon.h"
#include "core/math/Vec3.h"

namespace core::math
{

struct Mat4;

// Quaternion with (x, y, z) imaginary vector part and w real scalar part.
// Identity is (0, 0, 0, 1), matching glTF 2.0 convention.
struct alignas(16) Quat
{
  float m_fX;
  float m_fY;
  float m_fZ;
  float m_fW;

  constexpr Quat() noexcept
    : m_fX(0.0f)
    , m_fY(0.0f)
    , m_fZ(0.0f)
    , m_fW(1.0f)
  {
  }

  constexpr Quat(float _fX, float _fY, float _fZ, float _fW) noexcept
    : m_fX(_fX)
    , m_fY(_fY)
    , m_fZ(_fZ)
    , m_fW(_fW)
  {
  }

  [[nodiscard]] static constexpr Quat Identity() noexcept
  {
    return Quat(0.0f, 0.0f, 0.0f, 1.0f);
  }

  // Creates a unit quaternion from a Right-Handed axis and angle in radians.
  [[nodiscard]] static Quat FromAxisAngle(const Vec3& _v3Axis, float _fRadians) noexcept;

  // Intrinsic XYZ / extrinsic ZYX Euler angles in radians (pitch X, yaw Y, roll Z).
  [[nodiscard]] static Quat FromEulerXYZ(const Vec3& _v3EulerRadians) noexcept;
  [[nodiscard]] Vec3 ToEulerXYZ() const noexcept;

  [[nodiscard]] static Quat FromMat4(const Mat4& _m4Rotation) noexcept;
  [[nodiscard]] Mat4 ToMat4() const noexcept;

  [[nodiscard]] Quat Conjugate() const noexcept;
  [[nodiscard]] Quat Inverse() const noexcept;
  [[nodiscard]] float Length() const noexcept;
  [[nodiscard]] float LengthSquared() const noexcept;
  [[nodiscard]] Quat Normalize() const noexcept;

  [[nodiscard]] Vec3 Rotate(const Vec3& _v3Vector) const noexcept;

  [[nodiscard]] Quat operator-() const noexcept;
  [[nodiscard]] Quat operator+(const Quat& _qRhs) const noexcept;
  [[nodiscard]] Quat operator-(const Quat& _qRhs) const noexcept;
  [[nodiscard]] Quat operator*(const Quat& _qRhs) const noexcept;
  [[nodiscard]] Quat operator*(float _fScalar) const noexcept;

  [[nodiscard]] bool operator==(const Quat& _qRhs) const noexcept;
  [[nodiscard]] bool operator!=(const Quat& _qRhs) const noexcept;
};

static_assert(sizeof(Quat) == 16, "Quat must be 16 bytes for SIMD layout.");
static_assert(alignof(Quat) == 16, "Quat must be 16-byte aligned.");

[[nodiscard]] Quat operator*(float _fScalar, const Quat& _qRhs) noexcept;
[[nodiscard]] bool NearlyEqual(const Quat& _qLhs, const Quat& _qRhs, float _fEpsilon = kEpsilon) noexcept;
[[nodiscard]] float Dot(const Quat& _qLhs, const Quat& _qRhs) noexcept;
[[nodiscard]] float Length(const Quat& _qQuat) noexcept;
[[nodiscard]] float LengthSquared(const Quat& _qQuat) noexcept;
[[nodiscard]] Quat Normalize(const Quat& _qQuat) noexcept;
[[nodiscard]] Quat Lerp(const Quat& _qA, const Quat& _qB, float _fT) noexcept;
[[nodiscard]] Quat Nlerp(const Quat& _qA, const Quat& _qB, float _fT) noexcept;
[[nodiscard]] Quat Slerp(const Quat& _qA, const Quat& _qB, float _fT) noexcept;

} // namespace core::math
