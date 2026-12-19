#pragma once

#include <cstdint>

namespace core::math
{

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kHalfPi = 1.57079632679489661923f;
inline constexpr float kInvPi = 0.31830988618379067154f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr float kRadToDeg = 180.0f / kPi;
inline constexpr float kEpsilon = 1.0e-5f;
inline constexpr float kNormalizeEpsilon = 1.0e-8f;

[[nodiscard]] float Radians(float _fDegrees) noexcept;
[[nodiscard]] float Degrees(float _fRadians) noexcept;
[[nodiscard]] float Min(float _fA, float _fB) noexcept;
[[nodiscard]] float Max(float _fA, float _fB) noexcept;
[[nodiscard]] float Clamp(float _fValue, float _fMin, float _fMax) noexcept;
[[nodiscard]] float Lerp(float _fA, float _fB, float _fT) noexcept;
[[nodiscard]] bool NearlyEqual(float _fA, float _fB, float _fEpsilon = kEpsilon) noexcept;
[[nodiscard]] bool NearlyZero(float _fValue, float _fEpsilon = kEpsilon) noexcept;

} // namespace core::math
