#include "core/math/MathCommon.h"

#include <cmath>

namespace core::math
{

float Radians(float _fDegrees) noexcept
{
  return _fDegrees * kDegToRad;
}

float Degrees(float _fRadians) noexcept
{
  return _fRadians * kRadToDeg;
}

float Min(float _fA, float _fB) noexcept
{
  return (_fA < _fB) ? _fA : _fB;
}

float Max(float _fA, float _fB) noexcept
{
  return (_fA > _fB) ? _fA : _fB;
}

float Clamp(float _fValue, float _fMin, float _fMax) noexcept
{
  if (_fValue < _fMin)
  {
    return _fMin;
  }
  if (_fValue > _fMax)
  {
    return _fMax;
  }
  return _fValue;
}

float Lerp(float _fA, float _fB, float _fT) noexcept
{
  return _fA + (_fB - _fA) * _fT;
}

bool NearlyEqual(float _fA, float _fB, float _fEpsilon) noexcept
{
  return std::fabs(_fA - _fB) <= _fEpsilon;
}

bool NearlyZero(float _fValue, float _fEpsilon) noexcept
{
  return std::fabs(_fValue) <= _fEpsilon;
}

} // namespace core::math
