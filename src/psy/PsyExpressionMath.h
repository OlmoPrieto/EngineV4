#pragma once

// Private to src/psy: scalar semantics of every EExprOp, shared by the Chunked Register VM
// (PsyExpression.cpp) and the compiler's constant folder (PsyExpressionCompiler.cpp), so folded
// literals and runtime lanes are guaranteed to be bitwise identical.
//
// Anti-NaN contract: no function below can turn finite inputs into NaN. All guards are ternaries /
// bit masks (never arithmetic blends), so they stay branch-free and auto-vectorizable.

#include "psy/PsyExpression.h"

#include <cmath>
#include <cstdint>

namespace psy::detail
{

inline constexpr float kExprTanLimit = 1.0e6f;

[[nodiscard]] inline float ExprDiv(float _fA, float _fB) noexcept
{
  return (_fB != 0.0f) ? (_fA / _fB) : 0.0f;
}

[[nodiscard]] inline float ExprSqrt(float _fA) noexcept
{
  return (_fA > 0.0f) ? std::sqrt(_fA) : 0.0f;
}

[[nodiscard]] inline float ExprInvSafe(float _fA) noexcept
{
  return (_fA > kExprSafeEpsilon) ? (1.0f / _fA) : 0.0f;
}

[[nodiscard]] inline float ExprFract(float _fA) noexcept
{
  return _fA - std::floor(_fA);
}

[[nodiscard]] inline float ExprTan(float _fA) noexcept
{
  float fT = std::tan(_fA);
  fT = (fT > kExprTanLimit) ? kExprTanLimit : fT;
  fT = (fT < -kExprTanLimit) ? -kExprTanLimit : fT;
  return (fT == fT) ? fT : 0.0f;
}

[[nodiscard]] inline float ExprPow(float _fA, float _fB) noexcept
{
  const float fSafeBase = (_fA > 0.0f) ? _fA : 1.0f;
  const float fPow = std::pow(fSafeBase, _fB);
  const float fFallback = ((_fA == 0.0f) && (_fB == 0.0f)) ? 1.0f : 0.0f;
  return (_fA > 0.0f) ? fPow : fFallback;
}

[[nodiscard]] inline float ExprMin(float _fA, float _fB) noexcept
{
  return (_fB < _fA) ? _fB : _fA;
}

[[nodiscard]] inline float ExprMax(float _fA, float _fB) noexcept
{
  return (_fB > _fA) ? _fB : _fA;
}

[[nodiscard]] inline float ExprStep(float _fEdge, float _fX) noexcept
{
  return (_fX >= _fEdge) ? 1.0f : 0.0f;
}

[[nodiscard]] inline float ExprClamp(float _fX, float _fLo, float _fHi) noexcept
{
  return ExprMin(ExprMax(_fX, _fLo), _fHi);
}

[[nodiscard]] inline float ExprLerp(float _fA, float _fB, float _fT) noexcept
{
  return _fA + (_fB - _fA) * _fT;
}

[[nodiscard]] inline float ExprSmoothStep(float _fA, float _fB, float _fX) noexcept
{
  const float fDen = _fB - _fA;
  float fT = (fDen != 0.0f) ? ((_fX - _fA) / fDen) : ((_fX >= _fA) ? 1.0f : 0.0f);
  fT = (fT == fT) ? fT : 0.0f;
  fT = (fT < 0.0f) ? 0.0f : fT;
  fT = (fT > 1.0f) ? 1.0f : fT;
  return fT * fT * (3.0f - 2.0f * fT);
}

[[nodiscard]] inline float ExprBool(bool _bValue) noexcept
{
  return _bValue ? 1.0f : 0.0f;
}

// Bitwise mask blend: D = (cond != 0 && !NaN) ? B : C. A NaN in the discarded operand never leaks.
[[nodiscard]] inline float ExprSelect(float _fCond, float _fB, float _fC) noexcept
{
  const uint32_t uMask = 0u - static_cast<uint32_t>((_fCond != 0.0f) & (_fCond == _fCond));
  const uint32_t uBits = (BitCast<uint32_t>(_fB) & uMask) | (BitCast<uint32_t>(_fC) & ~uMask);
  return BitCast<float>(uBits);
}

[[nodiscard]] inline float ExprSanitize(float _fValue) noexcept
{
  return std::isfinite(_fValue) ? _fValue : 0.0f;
}

// Scalar reference evaluation of every opcode except the Load* family (used by the constant folder).
[[nodiscard]] inline float EvalExprOpScalar(EExprOp _eOp, float _fA, float _fB, float _fC) noexcept
{
  switch (_eOp)
  {
    case EExprOp::Move:       return _fA;
    case EExprOp::Neg:        return -_fA;
    case EExprOp::Add:        return _fA + _fB;
    case EExprOp::Sub:        return _fA - _fB;
    case EExprOp::Mul:        return _fA * _fB;
    case EExprOp::Div:        return ExprDiv(_fA, _fB);
    case EExprOp::Mad:        return _fA * _fB + _fC;
    case EExprOp::Abs:        return std::fabs(_fA);
    case EExprOp::Floor:      return std::floor(_fA);
    case EExprOp::Fract:      return ExprFract(_fA);
    case EExprOp::Sqrt:       return ExprSqrt(_fA);
    case EExprOp::InvSafe:    return ExprInvSafe(_fA);
    case EExprOp::Sin:        return std::sin(_fA);
    case EExprOp::Cos:        return std::cos(_fA);
    case EExprOp::Tan:        return ExprTan(_fA);
    case EExprOp::Pow:        return ExprPow(_fA, _fB);
    case EExprOp::Min:        return ExprMin(_fA, _fB);
    case EExprOp::Max:        return ExprMax(_fA, _fB);
    case EExprOp::Step:       return ExprStep(_fA, _fB);
    case EExprOp::Clamp:      return ExprClamp(_fA, _fB, _fC);
    case EExprOp::Lerp:       return ExprLerp(_fA, _fB, _fC);
    case EExprOp::SmoothStep: return ExprSmoothStep(_fA, _fB, _fC);
    case EExprOp::CmpLt:      return ExprBool(_fA < _fB);
    case EExprOp::CmpLe:      return ExprBool(_fA <= _fB);
    case EExprOp::CmpGt:      return ExprBool(_fA > _fB);
    case EExprOp::CmpGe:      return ExprBool(_fA >= _fB);
    case EExprOp::CmpEq:      return ExprBool(_fA == _fB);
    case EExprOp::CmpNe:      return ExprBool(_fA != _fB);
    case EExprOp::Select:     return ExprSelect(_fA, _fB, _fC);
    case EExprOp::LoadConst:
    case EExprOp::LoadInput:
    case EExprOp::Count:
    default:
      return 0.0f;
  }
}

} // namespace psy::detail
