#pragma once

#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

namespace core::math
{

// 4x4 single-precision matrix stored in Column-Major order (m_av4Columns[col][row]).
// Directly binary-compatible with GLSL mat4 and MSL float4x4 uniform/storage buffers.
struct alignas(16) Mat4
{
  Vec4 m_av4Columns[4];

  constexpr Mat4() noexcept
    : m_av4Columns{
        Vec4(1.0f, 0.0f, 0.0f, 0.0f),
        Vec4(0.0f, 1.0f, 0.0f, 0.0f),
        Vec4(0.0f, 0.0f, 1.0f, 0.0f),
        Vec4(0.0f, 0.0f, 0.0f, 1.0f)}
  {
  }

  explicit constexpr Mat4(float _fDiagonal) noexcept
    : m_av4Columns{
        Vec4(_fDiagonal, 0.0f, 0.0f, 0.0f),
        Vec4(0.0f, _fDiagonal, 0.0f, 0.0f),
        Vec4(0.0f, 0.0f, _fDiagonal, 0.0f),
        Vec4(0.0f, 0.0f, 0.0f, _fDiagonal)}
  {
  }

  constexpr Mat4(
    const Vec4& _v4Col0,
    const Vec4& _v4Col1,
    const Vec4& _v4Col2,
    const Vec4& _v4Col3) noexcept
    : m_av4Columns{_v4Col0, _v4Col1, _v4Col2, _v4Col3}
  {
  }

  [[nodiscard]] static constexpr Mat4 Identity() noexcept
  {
    return Mat4(1.0f);
  }

  [[nodiscard]] static constexpr Mat4 Zero() noexcept
  {
    return Mat4(0.0f);
  }

  // Column and element (col, row) accessors.
  [[nodiscard]] Vec4& operator[](uint32_t _uCol) noexcept;
  [[nodiscard]] const Vec4& operator[](uint32_t _uCol) const noexcept;
  [[nodiscard]] Vec4& Column(uint32_t _uCol) noexcept;
  [[nodiscard]] const Vec4& Column(uint32_t _uCol) const noexcept;
  [[nodiscard]] Vec4 Row(uint32_t _uRow) const noexcept;

  [[nodiscard]] float& operator()(uint32_t _uCol, uint32_t _uRow) noexcept;
  [[nodiscard]] float operator()(uint32_t _uCol, uint32_t _uRow) const noexcept;
  [[nodiscard]] float& At(uint32_t _uCol, uint32_t _uRow) noexcept;
  [[nodiscard]] float At(uint32_t _uCol, uint32_t _uRow) const noexcept;

  [[nodiscard]] float* Data() noexcept;
  [[nodiscard]] const float* Data() const noexcept;

  // Algebraic products and 3D spatial transforms.
  [[nodiscard]] Mat4 operator*(const Mat4& _m4Rhs) const noexcept;
  [[nodiscard]] Vec4 operator*(const Vec4& _v4Rhs) const noexcept;

  // Transforms a 3D point (w = 1.0f) performing perspective division when w != 1.0f and w != 0.0f.
  [[nodiscard]] Vec3 TransformPoint(const Vec3& _v3Point) const noexcept;

  // Transforms a 3D direction vector (w = 0.0f, ignoring translation).
  [[nodiscard]] Vec3 TransformDirection(const Vec3& _v3Direction) const noexcept;

  [[nodiscard]] Mat4 Transpose() const noexcept;
  [[nodiscard]] float Determinant() const noexcept;

  // Returns Identity() if the matrix is singular; use TryInverse when explicit failure detection is needed.
  [[nodiscard]] Mat4 Inverse() const noexcept;
  [[nodiscard]] bool TryInverse(Mat4& _m4OutInverse) const noexcept;

  [[nodiscard]] bool operator==(const Mat4& _m4Rhs) const noexcept;
  [[nodiscard]] bool operator!=(const Mat4& _m4Rhs) const noexcept;

  // Affine transform builders (Right-Handed).
  [[nodiscard]] static Mat4 Translate(const Vec3& _v3Translation) noexcept;
  [[nodiscard]] static Mat4 Scale(const Vec3& _v3Scale) noexcept;
  [[nodiscard]] static Mat4 Scale(float _fUniformScale) noexcept;
  [[nodiscard]] static Mat4 Rotate(const Vec3& _v3Axis, float _fRadians) noexcept;
  [[nodiscard]] static Mat4 FromQuat(const Quat& _qRotation) noexcept;
  [[nodiscard]] static Mat4 TRS(
    const Vec3& _v3Translation,
    const Quat& _qRotation,
    const Vec3& _v3Scale) noexcept;

  // Camera view and Reverse-Z clip-space [0, 1] projections (Right-Handed, Y-Up, near -> 1.0f, far -> 0.0f).
  [[nodiscard]] static Mat4 LookAt(
    const Vec3& _v3Eye,
    const Vec3& _v3Target,
    const Vec3& _v3Up) noexcept;

  [[nodiscard]] static Mat4 PerspectiveReverseZ(
    float _fFovYRadians,
    float _fAspectRatio,
    float _fNear,
    float _fFar) noexcept;

  [[nodiscard]] static Mat4 PerspectiveReverseZInfinite(
    float _fFovYRadians,
    float _fAspectRatio,
    float _fNear) noexcept;

  [[nodiscard]] static Mat4 OrthographicReverseZ(
    float _fLeft,
    float _fRight,
    float _fBottom,
    float _fTop,
    float _fNear,
    float _fFar) noexcept;
};

static_assert(sizeof(Mat4) == 64, "Mat4 must be 64 bytes (4 x Vec4).");
static_assert(alignof(Mat4) == 16, "Mat4 must be 16-byte aligned.");

[[nodiscard]] bool NearlyEqual(const Mat4& _m4Lhs, const Mat4& _m4Rhs, float _fEpsilon = kEpsilon) noexcept;

} // namespace core::math
