#include "psy/PsyExpressionCompiler.h"

#include "PsyExpressionMath.h"

#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace psy
{

namespace
{

constexpr uint8_t kInvalidReg = kExprInvalidRegister;

[[nodiscard]] const char* GetErrorMessage(EExprCompileError _eError) noexcept
{
  switch (_eError)
  {
    case EExprCompileError::None:                 return "No error.";
    case EExprCompileError::EmptySource:          return "Expression source is empty.";
    case EExprCompileError::SourceTooLong:        return "Expression source exceeds the maximum length.";
    case EExprCompileError::UnexpectedCharacter:  return "Unexpected character.";
    case EExprCompileError::UnexpectedToken:      return "Unexpected token.";
    case EExprCompileError::UnexpectedEnd:        return "Unexpected end of expression.";
    case EExprCompileError::InvalidNumber:        return "Malformed or non-finite numeric literal.";
    case EExprCompileError::UnknownIdentifier:    return "Unknown identifier.";
    case EExprCompileError::UnknownAttribute:     return "Unknown attribute or unregistered channel.";
    case EExprCompileError::ChannelNotInSet:      return "Channel is not declared in the target ParticleSet.";
    case EExprCompileError::UnsupportedChannelType: return "Unsupported channel or blackboard value type.";
    case EExprCompileError::UnknownFunction:      return "Unknown function.";
    case EExprCompileError::WrongArgumentCount:   return "Wrong number of arguments.";
    case EExprCompileError::TypeMismatch:         return "Incompatible operand widths.";
    case EExprCompileError::InvalidSwizzle:       return "Invalid swizzle.";
    case EExprCompileError::NestingTooDeep:       return "Expression nesting is too deep.";
    case EExprCompileError::TooManyRegisters:     return "Expression needs more than the maximum number of registers.";
    case EExprCompileError::TooManyInstructions:  return "Expression exceeds the maximum instruction count.";
    case EExprCompileError::TooManyConstants:     return "Expression exceeds the maximum constant count.";
    case EExprCompileError::TooManyInputs:        return "Expression exceeds the maximum scalar input count.";
    case EExprCompileError::InvalidTarget:        return "Invalid target channel (must be a Particle.* Float32 channel).";
    case EExprCompileError::TargetWidthMismatch:  return "Result width does not match the target channel width.";
    case EExprCompileError::UnsupportedConstruct: return "Unsupported construct.";
    default:                                      return "Unknown error.";
  }
}

enum class ETokenType : uint8_t
{
  End,
  Number,
  Ident,
  Plus,
  Minus,
  Star,
  Slash,
  LParen,
  RParen,
  Comma,
  Dot,
  Lt,
  Le,
  Gt,
  Ge,
  EqEq,
  NotEq
};

struct SToken
{
  ETokenType m_eType = ETokenType::End;
  uint32_t m_uOffset = 0u;
  uint32_t m_uLength = 0u;
  float m_fNumber = 0.0f;
};

// One scalar lane of a value: either a literal (folded lazily) or a register.
struct SComp
{
  uint8_t m_uReg = kInvalidReg;
  bool m_bConst = false;
  float m_fValue = 0.0f;
};

struct SValue
{
  SComp m_aoComp[4]{};
  uint32_t m_uWidth = 0u;
};

enum class EFuncKind : uint8_t
{
  Componentwise,
  Dot,
  Cross,
  Length,
  Normalize,
  Ctor
};

struct SFuncInfo
{
  const char* m_pcName;
  EFuncKind m_eKind;
  EExprOp m_eOp;
  uint8_t m_uArity; // Componentwise/Dot/Cross/Length/Normalize arity, or ctor width.
};

constexpr SFuncInfo kFunctions[] = {
    {"sin", EFuncKind::Componentwise, EExprOp::Sin, 1u},
    {"cos", EFuncKind::Componentwise, EExprOp::Cos, 1u},
    {"tan", EFuncKind::Componentwise, EExprOp::Tan, 1u},
    {"abs", EFuncKind::Componentwise, EExprOp::Abs, 1u},
    {"sqrt", EFuncKind::Componentwise, EExprOp::Sqrt, 1u},
    {"floor", EFuncKind::Componentwise, EExprOp::Floor, 1u},
    {"fract", EFuncKind::Componentwise, EExprOp::Fract, 1u},
    {"pow", EFuncKind::Componentwise, EExprOp::Pow, 2u},
    {"min", EFuncKind::Componentwise, EExprOp::Min, 2u},
    {"max", EFuncKind::Componentwise, EExprOp::Max, 2u},
    {"step", EFuncKind::Componentwise, EExprOp::Step, 2u},
    {"clamp", EFuncKind::Componentwise, EExprOp::Clamp, 3u},
    {"lerp", EFuncKind::Componentwise, EExprOp::Lerp, 3u},
    {"smoothstep", EFuncKind::Componentwise, EExprOp::SmoothStep, 3u},
    {"select", EFuncKind::Componentwise, EExprOp::Select, 3u},
    {"dot", EFuncKind::Dot, EExprOp::Mad, 2u},
    {"cross", EFuncKind::Cross, EExprOp::Mad, 2u},
    {"length", EFuncKind::Length, EExprOp::Mad, 1u},
    {"normalize", EFuncKind::Normalize, EExprOp::Mad, 1u},
    {"float", EFuncKind::Ctor, EExprOp::Move, 1u},
    {"vec2", EFuncKind::Ctor, EExprOp::Move, 2u},
    {"vec3", EFuncKind::Ctor, EExprOp::Move, 3u},
    {"vec4", EFuncKind::Ctor, EExprOp::Move, 4u},
};

[[nodiscard]] bool IsIdentStart(char _cCh) noexcept
{
  return ((_cCh >= 'a') && (_cCh <= 'z')) || ((_cCh >= 'A') && (_cCh <= 'Z')) || (_cCh == '_');
}

[[nodiscard]] bool IsDigit(char _cCh) noexcept
{
  return (_cCh >= '0') && (_cCh <= '9');
}

[[nodiscard]] bool IsIdentChar(char _cCh) noexcept
{
  return IsIdentStart(_cCh) || IsDigit(_cCh);
}

[[nodiscard]] bool IsKeyword(std::string_view _svName) noexcept
{
  static constexpr std::string_view kKeywords[] = {
      "if", "else", "for", "while", "do", "return", "let", "var", "const", "break", "continue", "function"};
  for (std::string_view svKeyword : kKeywords)
  {
    if (svKeyword == _svName)
    {
      return true;
    }
  }
  return false;
}

class CExprCompiler
{
public:
  CExprCompiler(std::string_view _svSource, const SExprCompileOptions& _roOptions) noexcept
    : m_svSource(_svSource),
      m_roOptions(_roOptions),
      m_roRegistry((_roOptions.m_pRegistry != nullptr) ? *_roOptions.m_pRegistry : CChannelRegistry::GetDefault())
  {
    for (uint8_t& ruInput : m_auInputReg)
    {
      ruInput = kInvalidReg;
    }
  }

  [[nodiscard]] bool Run(SExpressionProgram& _roOutProgram, SExprCompileResult& _roOutResult) noexcept
  {
    _roOutResult = SExprCompileResult{};

    if (m_svSource.size() > kMaxExprSourceLength)
    {
      Fail(EExprCompileError::SourceTooLong, kMaxExprSourceLength);
    }
    else
    {
      Advance();
      if (!Failed() && (m_oTok.m_eType == ETokenType::End))
      {
        Fail(EExprCompileError::EmptySource, 0u);
      }
      if (!Failed())
      {
        CompileRoot();
      }
    }

    if (!Failed() && !ValidateExpressionProgram(m_oProgram))
    {
      Fail(EExprCompileError::UnsupportedConstruct, 0u);
    }

    if (Failed())
    {
      _roOutResult.m_eError = m_eError;
      _roOutResult.m_uErrorOffset = m_uErrorOffset;
      const char* pcMessage = GetErrorMessage(m_eError);
      uint32_t uLen = 0u;
      while ((pcMessage[uLen] != '\0') && (uLen + 1u < kExprErrorMessageCapacity))
      {
        _roOutResult.m_acErrorMessage[uLen] = pcMessage[uLen];
        ++uLen;
      }
      _roOutResult.m_acErrorMessage[uLen] = '\0';
      return false;
    }

    _roOutProgram = m_oProgram;
    return true;
  }

private:
  // ---- Error handling -------------------------------------------------------

  [[nodiscard]] bool Failed() const noexcept
  {
    return m_eError != EExprCompileError::None;
  }

  void Fail(EExprCompileError _eError, uint32_t _uOffset) noexcept
  {
    if (m_eError == EExprCompileError::None)
    {
      m_eError = _eError;
      m_uErrorOffset = _uOffset;
    }
  }

  // ---- Lexer ----------------------------------------------------------------

  void Advance() noexcept
  {
    if (Failed())
    {
      m_oTok = SToken{};
      m_oTok.m_uOffset = static_cast<uint32_t>(m_svSource.size());
      return;
    }

    const uint32_t uSize = static_cast<uint32_t>(m_svSource.size());
    while ((m_uPos < uSize) &&
           ((m_svSource[m_uPos] == ' ') || (m_svSource[m_uPos] == '\t') || (m_svSource[m_uPos] == '\r') ||
            (m_svSource[m_uPos] == '\n')))
    {
      ++m_uPos;
    }

    m_oTok = SToken{};
    m_oTok.m_uOffset = m_uPos;
    if (m_uPos >= uSize)
    {
      m_oTok.m_eType = ETokenType::End;
      return;
    }

    const char cCh = m_svSource[m_uPos];
    const char cNext = ((m_uPos + 1u) < uSize) ? m_svSource[m_uPos + 1u] : '\0';

    if (IsDigit(cCh) || ((cCh == '.') && IsDigit(cNext)))
    {
      LexNumber();
      return;
    }

    if (IsIdentStart(cCh))
    {
      uint32_t uEnd = m_uPos + 1u;
      while ((uEnd < uSize) && IsIdentChar(m_svSource[uEnd]))
      {
        ++uEnd;
      }
      m_oTok.m_eType = ETokenType::Ident;
      m_oTok.m_uLength = uEnd - m_uPos;
      m_uPos = uEnd;
      return;
    }

    m_oTok.m_uLength = 1u;
    ++m_uPos;
    switch (cCh)
    {
      case '+': m_oTok.m_eType = ETokenType::Plus; return;
      case '-': m_oTok.m_eType = ETokenType::Minus; return;
      case '*': m_oTok.m_eType = ETokenType::Star; return;
      case '/': m_oTok.m_eType = ETokenType::Slash; return;
      case '(': m_oTok.m_eType = ETokenType::LParen; return;
      case ')': m_oTok.m_eType = ETokenType::RParen; return;
      case ',': m_oTok.m_eType = ETokenType::Comma; return;
      case '.': m_oTok.m_eType = ETokenType::Dot; return;
      case '<':
        if (cNext == '=') { ++m_uPos; m_oTok.m_uLength = 2u; m_oTok.m_eType = ETokenType::Le; }
        else { m_oTok.m_eType = ETokenType::Lt; }
        return;
      case '>':
        if (cNext == '=') { ++m_uPos; m_oTok.m_uLength = 2u; m_oTok.m_eType = ETokenType::Ge; }
        else { m_oTok.m_eType = ETokenType::Gt; }
        return;
      case '=':
        if (cNext == '=') { ++m_uPos; m_oTok.m_uLength = 2u; m_oTok.m_eType = ETokenType::EqEq; return; }
        Fail(EExprCompileError::UnsupportedConstruct, m_oTok.m_uOffset);
        return;
      case '!':
        if (cNext == '=') { ++m_uPos; m_oTok.m_uLength = 2u; m_oTok.m_eType = ETokenType::NotEq; return; }
        Fail(EExprCompileError::UnexpectedCharacter, m_oTok.m_uOffset);
        return;
      case ';':
      case '{':
      case '}':
      case '[':
      case ']':
        Fail(EExprCompileError::UnsupportedConstruct, m_oTok.m_uOffset);
        return;
      default:
        Fail(EExprCompileError::UnexpectedCharacter, m_oTok.m_uOffset);
        return;
    }
  }

  void LexNumber() noexcept
  {
    const uint32_t uSize = static_cast<uint32_t>(m_svSource.size());
    uint32_t uEnd = m_uPos;
    while ((uEnd < uSize) && IsDigit(m_svSource[uEnd]))
    {
      ++uEnd;
    }
    if ((uEnd < uSize) && (m_svSource[uEnd] == '.'))
    {
      ++uEnd;
      while ((uEnd < uSize) && IsDigit(m_svSource[uEnd]))
      {
        ++uEnd;
      }
    }
    if ((uEnd < uSize) && ((m_svSource[uEnd] == 'e') || (m_svSource[uEnd] == 'E')))
    {
      uint32_t uExp = uEnd + 1u;
      if ((uExp < uSize) && ((m_svSource[uExp] == '+') || (m_svSource[uExp] == '-')))
      {
        ++uExp;
      }
      if ((uExp < uSize) && IsDigit(m_svSource[uExp]))
      {
        while ((uExp < uSize) && IsDigit(m_svSource[uExp]))
        {
          ++uExp;
        }
        uEnd = uExp;
      }
    }

    const uint32_t uLength = uEnd - m_uPos;
    constexpr uint32_t kMaxNumberChars = 63u;
    if ((uLength > kMaxNumberChars) || ((uEnd < uSize) && IsIdentChar(m_svSource[uEnd])))
    {
      Fail(EExprCompileError::InvalidNumber, m_uPos);
      return;
    }

    char acBuf[kMaxNumberChars + 1u];
    std::memcpy(acBuf, m_svSource.data() + m_uPos, uLength);
    acBuf[uLength] = '\0';
    const float fValue = std::strtof(acBuf, nullptr);
    if (!std::isfinite(fValue))
    {
      Fail(EExprCompileError::InvalidNumber, m_uPos);
      return;
    }

    m_oTok.m_eType = ETokenType::Number;
    m_oTok.m_uLength = uLength;
    m_oTok.m_fNumber = fValue;
    m_uPos = uEnd;
  }

  [[nodiscard]] std::string_view TokenText(const SToken& _roTok) const noexcept
  {
    return m_svSource.substr(_roTok.m_uOffset, _roTok.m_uLength);
  }

  void FailUnexpected() noexcept
  {
    Fail((m_oTok.m_eType == ETokenType::End) ? EExprCompileError::UnexpectedEnd : EExprCompileError::UnexpectedToken,
         m_oTok.m_uOffset);
  }

  // ---- Registers & emission -------------------------------------------------

  [[nodiscard]] uint8_t AllocReg() noexcept
  {
    for (uint32_t uIdx = 0u; uIdx < kMaxExprRegisters; ++uIdx)
    {
      if (m_auRefs[uIdx] == 0u)
      {
        m_auRefs[uIdx] = 1u;
        if ((uIdx + 1u) > m_uMaxReg)
        {
          m_uMaxReg = uIdx + 1u;
        }
        return static_cast<uint8_t>(uIdx);
      }
    }
    Fail(EExprCompileError::TooManyRegisters, m_oTok.m_uOffset);
    return 0u;
  }

  void Retain(const SComp& _roComp) noexcept
  {
    if (_roComp.m_uReg < kMaxExprRegisters)
    {
      ++m_auRefs[_roComp.m_uReg];
    }
  }

  void ReleaseComp(SComp& _roComp) noexcept
  {
    if ((_roComp.m_uReg < kMaxExprRegisters) && (m_auRefs[_roComp.m_uReg] > 0u))
    {
      --m_auRefs[_roComp.m_uReg];
    }
    _roComp.m_uReg = kInvalidReg;
  }

  void ReleaseValue(SValue& _roValue) noexcept
  {
    for (uint32_t uIdx = 0u; uIdx < _roValue.m_uWidth; ++uIdx)
    {
      ReleaseComp(_roValue.m_aoComp[uIdx]);
    }
    _roValue.m_uWidth = 0u;
  }

  void Emit(EExprOp _eOp, uint8_t _uDst, uint8_t _uA, uint8_t _uB, uint8_t _uC, uint16_t _uImm) noexcept
  {
    if (Failed())
    {
      return;
    }
    if (m_uInstructionCount >= kMaxExprInstructions)
    {
      Fail(EExprCompileError::TooManyInstructions, m_oTok.m_uOffset);
      return;
    }
    SExprInstruction& roIns = m_oProgram.m_aoInstructions[m_uInstructionCount++];
    roIns.m_eOp = _eOp;
    roIns.m_uDst = _uDst;
    roIns.m_uSrcA = _uA;
    roIns.m_uSrcB = _uB;
    roIns.m_uSrcC = _uC;
    roIns.m_uReserved = 0u;
    roIns.m_uImm = _uImm;
  }

  [[nodiscard]] uint16_t AddConstant(float _fValue) noexcept
  {
    const uint32_t uBits = detail::BitCast<uint32_t>(_fValue);
    for (uint32_t uIdx = 0u; uIdx < m_uConstantCount; ++uIdx)
    {
      if (detail::BitCast<uint32_t>(m_oProgram.m_afConstants[uIdx]) == uBits)
      {
        return static_cast<uint16_t>(uIdx);
      }
    }
    if (m_uConstantCount >= kMaxExprConstants)
    {
      Fail(EExprCompileError::TooManyConstants, m_oTok.m_uOffset);
      return 0u;
    }
    m_oProgram.m_afConstants[m_uConstantCount] = _fValue;
    return static_cast<uint16_t>(m_uConstantCount++);
  }

  // Ensures _roComp lives in a register (emits LoadConst for literals); the lane keeps its literal flag.
  uint8_t Materialize(SComp& _roComp) noexcept
  {
    if (_roComp.m_uReg != kInvalidReg)
    {
      return _roComp.m_uReg;
    }
    const uint16_t uConst = AddConstant(_roComp.m_fValue);
    const uint8_t uReg = AllocReg();
    Emit(EExprOp::LoadConst, uReg, 0u, 0u, 0u, uConst);
    _roComp.m_uReg = uReg;
    return uReg;
  }

  // _uStealMask bit0/1/2 = operand A/B/C is a dead temporary whose register may hold the result.
  [[nodiscard]] SComp ScalarOp(
      EExprOp _eOp,
      SComp& _roA,
      SComp& _roB,
      SComp& _roC,
      uint32_t _uStealMask) noexcept
  {
    SComp oResult{};
    if (Failed())
    {
      return oResult;
    }

    const uint32_t uSources = GetExprOpSourceCount(_eOp);
    const bool bAllConst =
        _roA.m_bConst && ((uSources < 2u) || _roB.m_bConst) && ((uSources < 3u) || _roC.m_bConst);
    if (bAllConst)
    {
      const float fFolded = detail::EvalExprOpScalar(_eOp, _roA.m_fValue, _roB.m_fValue, _roC.m_fValue);
      if (std::isfinite(fFolded))
      {
        oResult.m_bConst = true;
        oResult.m_fValue = fFolded;
        return oResult;
      }
    }

    const uint8_t uA = Materialize(_roA);
    const uint8_t uB = (uSources >= 2u) ? Materialize(_roB) : 0u;
    const uint8_t uC = (uSources >= 3u) ? Materialize(_roC) : 0u;

    uint8_t uDst = kInvalidReg;
    SComp* apOperands[3] = {&_roA, &_roB, &_roC};
    for (uint32_t uOp = 0u; (uOp < uSources) && (uDst == kInvalidReg); ++uOp)
    {
      SComp& roOperand = *apOperands[uOp];
      if ((((_uStealMask >> uOp) & 1u) != 0u) && (roOperand.m_uReg < kMaxExprRegisters) &&
          (m_auRefs[roOperand.m_uReg] == 1u))
      {
        uDst = roOperand.m_uReg;
        roOperand.m_uReg = kInvalidReg;
        roOperand.m_bConst = false;
      }
    }
    if (uDst == kInvalidReg)
    {
      uDst = AllocReg();
    }

    Emit(_eOp, uDst, uA, uB, uC, 0u);
    oResult.m_uReg = uDst;
    return oResult;
  }

  [[nodiscard]] SComp ScalarOp1(EExprOp _eOp, SComp& _roA, uint32_t _uStealMask) noexcept
  {
    SComp oNone{};
    return ScalarOp(_eOp, _roA, oNone, oNone, _uStealMask);
  }

  [[nodiscard]] SComp ScalarOp2(EExprOp _eOp, SComp& _roA, SComp& _roB, uint32_t _uStealMask) noexcept
  {
    SComp oNone{};
    return ScalarOp(_eOp, _roA, _roB, oNone, _uStealMask);
  }

  // ---- Inputs ---------------------------------------------------------------

  [[nodiscard]] SComp LoadInputComp(const SExprInputBinding& _roBinding) noexcept
  {
    SComp oResult{};
    if (Failed())
    {
      return oResult;
    }

    uint32_t uIndex = m_uInputCount;
    for (uint32_t uIdx = 0u; uIdx < m_uInputCount; ++uIdx)
    {
      const SExprInputBinding& roExisting = m_oProgram.m_aoInputs[uIdx];
      if ((roExisting.m_eSource == _roBinding.m_eSource) && (roExisting.m_uChannelId == _roBinding.m_uChannelId) &&
          (roExisting.m_uParamId == _roBinding.m_uParamId) &&
          (roExisting.m_eScalarType == _roBinding.m_eScalarType) &&
          (roExisting.m_eContextScalar == _roBinding.m_eContextScalar) &&
          (roExisting.m_eBlackboardType == _roBinding.m_eBlackboardType) &&
          (roExisting.m_uComponent == _roBinding.m_uComponent))
      {
        uIndex = uIdx;
        break;
      }
    }

    if (uIndex == m_uInputCount)
    {
      if (m_uInputCount >= kMaxExprInputs)
      {
        Fail(EExprCompileError::TooManyInputs, m_uAttributeOffset);
        return oResult;
      }
      m_oProgram.m_aoInputs[m_uInputCount++] = _roBinding;
    }

    if (m_auInputReg[uIndex] == kInvalidReg)
    {
      const uint8_t uReg = AllocReg();
      Emit(EExprOp::LoadInput, uReg, 0u, 0u, 0u, static_cast<uint16_t>(uIndex));
      m_auInputReg[uIndex] = uReg; // Table keeps its own reference forever (never stolen).
    }

    oResult.m_uReg = m_auInputReg[uIndex];
    Retain(oResult);
    return oResult;
  }

  [[nodiscard]] bool IsChannelAllowed(ChannelId _uId) const noexcept
  {
    if (m_roOptions.m_puAllowedChannels == nullptr)
    {
      return true;
    }
    for (uint32_t uIdx = 0u; uIdx < m_roOptions.m_uAllowedChannelCount; ++uIdx)
    {
      if (m_roOptions.m_puAllowedChannels[uIdx] == _uId)
      {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] SValue ResolveAttribute(std::string_view _svNamespace, std::string_view _svName, uint32_t _uOffset) noexcept
  {
    SValue oValue{};
    m_uAttributeOffset = _uOffset;

    if (_svNamespace == "Blackboard")
    {
      SExprInputBinding oBinding{};
      oBinding.m_eSource = EExprInputSource::Blackboard;
      oBinding.m_uParamId = HashParamName(_svName);
      oBinding.m_eBlackboardType = EBlackboardValueType::Float;
      for (uint32_t uIdx = 0u; uIdx < m_roOptions.m_uBlackboardDeclCount; ++uIdx)
      {
        if ((m_roOptions.m_poBlackboardDecls != nullptr) &&
            (m_roOptions.m_poBlackboardDecls[uIdx].m_uParamId == oBinding.m_uParamId))
        {
          oBinding.m_eBlackboardType = m_roOptions.m_poBlackboardDecls[uIdx].m_eType;
          break;
        }
      }

      uint32_t uWidth = 1u;
      switch (oBinding.m_eBlackboardType)
      {
        case EBlackboardValueType::Float: uWidth = 1u; break;
        case EBlackboardValueType::Vec2:  uWidth = 2u; break;
        case EBlackboardValueType::Vec3:  uWidth = 3u; break;
        case EBlackboardValueType::Vec4:  uWidth = 4u; break;
        case EBlackboardValueType::UInt32:
        default:
          Fail(EExprCompileError::UnsupportedChannelType, _uOffset);
          return oValue;
      }

      oValue.m_uWidth = uWidth;
      for (uint32_t uComp = 0u; uComp < uWidth; ++uComp)
      {
        oBinding.m_uComponent = static_cast<uint8_t>(uComp);
        oValue.m_aoComp[uComp] = LoadInputComp(oBinding);
      }
      return oValue;
    }

    char acFull[kMaxChannelNameCapacity + 16u];
    if ((_svNamespace.size() + 1u + _svName.size()) >= sizeof(acFull))
    {
      Fail(EExprCompileError::UnknownAttribute, _uOffset);
      return oValue;
    }
    std::memcpy(acFull, _svNamespace.data(), _svNamespace.size());
    acFull[_svNamespace.size()] = '.';
    std::memcpy(acFull + _svNamespace.size() + 1u, _svName.data(), _svName.size());
    const std::string_view svFull(acFull, _svNamespace.size() + 1u + _svName.size());

    const bool bParticle = (_svNamespace == "Particle");

    if (!bParticle)
    {
      const bool bSystem = (_svNamespace == "System");
      EExprContextScalar eContext = EExprContextScalar::Count;
      if (bSystem && (_svName == "Age")) { eContext = EExprContextScalar::SystemAge; }
      else if (bSystem && (_svName == "Duration")) { eContext = EExprContextScalar::SystemDuration; }
      else if (bSystem && (_svName == "DeltaTime")) { eContext = EExprContextScalar::DeltaTime; }
      else if (!bSystem && (_svName == "Age")) { eContext = EExprContextScalar::SetAge; }
      else if (!bSystem && (_svName == "Duration")) { eContext = EExprContextScalar::SetDuration; }

      if (eContext != EExprContextScalar::Count)
      {
        SExprInputBinding oBinding{};
        oBinding.m_eSource = EExprInputSource::ContextScalar;
        oBinding.m_eContextScalar = eContext;
        oValue.m_uWidth = 1u;
        oValue.m_aoComp[0u] = LoadInputComp(oBinding);
        return oValue;
      }
    }

    const EExprInputSource eSource = bParticle ? EExprInputSource::ParticleChannel : EExprInputSource::UniformChannel;

    ChannelId auChannels[4] = {kInvalidChannelId, kInvalidChannelId, kInvalidChannelId, kInvalidChannelId};
    uint32_t uWidth = 0u;
    EChannelScalarType eScalarType = EChannelScalarType::Float32;

    const ChannelId uScalar = m_roRegistry.FindChannel(svFull);
    if (uScalar != kInvalidChannelId)
    {
      const SChannelDescriptor* pDesc = m_roRegistry.GetDescriptor(uScalar);
      if ((pDesc == nullptr) || ((pDesc->m_eNamespace == EAttributeNamespace::Particle) != bParticle))
      {
        Fail(EExprCompileError::UnknownAttribute, _uOffset);
        return oValue;
      }
      auChannels[0u] = uScalar;
      uWidth = 1u;
      eScalarType = pDesc->m_eScalarType;
    }
    else
    {
      SVectorChannelGroup oGroup{};
      if (!m_roRegistry.ResolveVectorGroup(svFull, oGroup) || (oGroup.m_uComponentCount == 0u))
      {
        Fail(EExprCompileError::UnknownAttribute, _uOffset);
        return oValue;
      }
      uWidth = oGroup.m_uComponentCount;
      eScalarType = oGroup.m_eScalarType;
      for (uint32_t uComp = 0u; uComp < uWidth; ++uComp)
      {
        auChannels[uComp] = oGroup.m_auChannels[uComp];
      }
    }

    if (bParticle)
    {
      for (uint32_t uComp = 0u; uComp < uWidth; ++uComp)
      {
        if (!IsChannelAllowed(auChannels[uComp]))
        {
          Fail(EExprCompileError::ChannelNotInSet, _uOffset);
          return oValue;
        }
      }
    }

    oValue.m_uWidth = uWidth;
    for (uint32_t uComp = 0u; uComp < uWidth; ++uComp)
    {
      SExprInputBinding oBinding{};
      oBinding.m_eSource = eSource;
      oBinding.m_uChannelId = auChannels[uComp];
      oBinding.m_eScalarType = eScalarType;
      oValue.m_aoComp[uComp] = LoadInputComp(oBinding);
    }
    return oValue;
  }

  // ---- Value operations -----------------------------------------------------

  [[nodiscard]] static uint32_t SelectIndex(const SValue& _roValue, uint32_t _uLane) noexcept
  {
    return (_roValue.m_uWidth == 1u) ? 0u : _uLane;
  }

  // Resolves the common width of _uCount arguments (each must be 1 or the max width).
  [[nodiscard]] uint32_t CommonWidth(const SValue* _poArgs, uint32_t _uCount, uint32_t _uOffset) noexcept
  {
    uint32_t uWidth = 1u;
    for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
    {
      if (_poArgs[uIdx].m_uWidth > uWidth)
      {
        uWidth = _poArgs[uIdx].m_uWidth;
      }
    }
    for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
    {
      if ((_poArgs[uIdx].m_uWidth != 1u) && (_poArgs[uIdx].m_uWidth != uWidth))
      {
        Fail(EExprCompileError::TypeMismatch, _uOffset);
        return 0u;
      }
    }
    return uWidth;
  }

  // Component-wise op over 1..3 arguments (A, B, C) with float <-> vecN broadcasting. Consumes args.
  [[nodiscard]] SValue ApplyComponentwise(EExprOp _eOp, SValue* _poArgs, uint32_t _uArgCount, uint32_t _uOffset) noexcept
  {
    SValue oResult{};
    const uint32_t uWidth = CommonWidth(_poArgs, _uArgCount, _uOffset);
    if (Failed() || (uWidth == 0u))
    {
      return oResult;
    }

    SValue oNone{};
    oNone.m_uWidth = 1u;
    SValue* apArgs[3] = {&oNone, &oNone, &oNone};
    uint32_t uSteal = 0u;
    for (uint32_t uArg = 0u; uArg < _uArgCount; ++uArg)
    {
      apArgs[uArg] = &_poArgs[uArg];
      if (_poArgs[uArg].m_uWidth == uWidth)
      {
        uSteal |= (1u << uArg);
      }
    }

    oResult.m_uWidth = uWidth;
    for (uint32_t uLane = 0u; uLane < uWidth; ++uLane)
    {
      oResult.m_aoComp[uLane] = ScalarOp(
          _eOp,
          apArgs[0u]->m_aoComp[SelectIndex(*apArgs[0u], uLane)],
          apArgs[1u]->m_aoComp[SelectIndex(*apArgs[1u], uLane)],
          apArgs[2u]->m_aoComp[SelectIndex(*apArgs[2u], uLane)],
          uSteal);
    }

    for (uint32_t uArg = 0u; uArg < _uArgCount; ++uArg)
    {
      ReleaseValue(_poArgs[uArg]);
    }
    return oResult;
  }

  // Dot product of two equal-width values (does not consume them). Returns a scalar lane.
  [[nodiscard]] SComp DotComp(SValue& _roA, SValue& _roB) noexcept
  {
    SComp oAcc = ScalarOp2(EExprOp::Mul, _roA.m_aoComp[0u], _roB.m_aoComp[0u], 0u);
    for (uint32_t uLane = 1u; uLane < _roA.m_uWidth; ++uLane)
    {
      SComp oPrev = oAcc;
      oAcc = ScalarOp(EExprOp::Mad, _roA.m_aoComp[uLane], _roB.m_aoComp[uLane], oPrev, 4u);
      ReleaseComp(oPrev);
    }
    return oAcc;
  }

  [[nodiscard]] SValue ApplyDot(SValue* _poArgs, uint32_t _uOffset) noexcept
  {
    SValue oResult{};
    if (_poArgs[0u].m_uWidth != _poArgs[1u].m_uWidth)
    {
      Fail(EExprCompileError::TypeMismatch, _uOffset);
      return oResult;
    }
    oResult.m_uWidth = 1u;
    oResult.m_aoComp[0u] = DotComp(_poArgs[0u], _poArgs[1u]);
    ReleaseValue(_poArgs[0u]);
    ReleaseValue(_poArgs[1u]);
    return oResult;
  }

  [[nodiscard]] SValue ApplyLength(SValue* _poArgs) noexcept
  {
    SValue oResult{};
    oResult.m_uWidth = 1u;
    SComp oDot = DotComp(_poArgs[0u], _poArgs[0u]);
    oResult.m_aoComp[0u] = ScalarOp1(EExprOp::Sqrt, oDot, 1u);
    ReleaseComp(oDot);
    ReleaseValue(_poArgs[0u]);
    return oResult;
  }

  [[nodiscard]] SValue ApplyNormalize(SValue* _poArgs) noexcept
  {
    SValue oResult{};
    SValue& roV = _poArgs[0u];
    SComp oDot = DotComp(roV, roV);
    SComp oLen = ScalarOp1(EExprOp::Sqrt, oDot, 1u);
    ReleaseComp(oDot);
    SComp oInv = ScalarOp1(EExprOp::InvSafe, oLen, 1u);
    ReleaseComp(oLen);

    oResult.m_uWidth = roV.m_uWidth;
    for (uint32_t uLane = 0u; uLane < roV.m_uWidth; ++uLane)
    {
      oResult.m_aoComp[uLane] = ScalarOp2(EExprOp::Mul, roV.m_aoComp[uLane], oInv, 1u);
    }
    ReleaseComp(oInv);
    ReleaseValue(roV);
    return oResult;
  }

  [[nodiscard]] SValue ApplyCross(SValue* _poArgs, uint32_t _uOffset) noexcept
  {
    SValue oResult{};
    SValue& roA = _poArgs[0u];
    SValue& roB = _poArgs[1u];
    if ((roA.m_uWidth != 3u) || (roB.m_uWidth != 3u))
    {
      Fail(EExprCompileError::TypeMismatch, _uOffset);
      return oResult;
    }

    oResult.m_uWidth = 3u;
    for (uint32_t uLane = 0u; uLane < 3u; ++uLane)
    {
      const uint32_t uI = (uLane + 1u) % 3u;
      const uint32_t uJ = (uLane + 2u) % 3u;
      SComp oLeft = ScalarOp2(EExprOp::Mul, roA.m_aoComp[uI], roB.m_aoComp[uJ], 0u);
      SComp oRight = ScalarOp2(EExprOp::Mul, roA.m_aoComp[uJ], roB.m_aoComp[uI], 0u);
      oResult.m_aoComp[uLane] = ScalarOp2(EExprOp::Sub, oLeft, oRight, 3u);
      ReleaseComp(oLeft);
      ReleaseComp(oRight);
    }
    ReleaseValue(roA);
    ReleaseValue(roB);
    return oResult;
  }

  [[nodiscard]] SValue ApplyConstructor(uint32_t _uWidth, SValue* _poArgs, uint32_t _uArgCount, uint32_t _uOffset) noexcept
  {
    SValue oResult{};
    oResult.m_uWidth = _uWidth;

    if ((_uArgCount == 1u) && (_poArgs[0u].m_uWidth == 1u))
    {
      for (uint32_t uLane = 0u; uLane < _uWidth; ++uLane)
      {
        oResult.m_aoComp[uLane] = _poArgs[0u].m_aoComp[0u];
        if (uLane != 0u)
        {
          Retain(oResult.m_aoComp[uLane]);
        }
      }
      _poArgs[0u].m_uWidth = 0u; // Ownership moved (first lane) / retained (the rest).
      return oResult;
    }

    uint32_t uTotal = 0u;
    for (uint32_t uArg = 0u; uArg < _uArgCount; ++uArg)
    {
      uTotal += _poArgs[uArg].m_uWidth;
    }
    if (uTotal != _uWidth)
    {
      Fail(EExprCompileError::TypeMismatch, _uOffset);
      return SValue{};
    }

    uint32_t uLane = 0u;
    for (uint32_t uArg = 0u; uArg < _uArgCount; ++uArg)
    {
      for (uint32_t uSrc = 0u; uSrc < _poArgs[uArg].m_uWidth; ++uSrc)
      {
        oResult.m_aoComp[uLane++] = _poArgs[uArg].m_aoComp[uSrc];
      }
      _poArgs[uArg].m_uWidth = 0u; // Ownership moved.
    }
    return oResult;
  }

  [[nodiscard]] SValue ApplyUnaryMinus(SValue& _roValue) noexcept
  {
    SValue oResult{};
    oResult.m_uWidth = _roValue.m_uWidth;
    for (uint32_t uLane = 0u; uLane < _roValue.m_uWidth; ++uLane)
    {
      oResult.m_aoComp[uLane] = ScalarOp1(EExprOp::Neg, _roValue.m_aoComp[uLane], 1u);
    }
    ReleaseValue(_roValue);
    return oResult;
  }

  // ---- Parser ---------------------------------------------------------------

  struct SDepthGuard
  {
    explicit SDepthGuard(CExprCompiler& _roOwner) noexcept
      : m_roOwner(_roOwner)
    {
      ++m_roOwner.m_uDepth;
      if (m_roOwner.m_uDepth > kMaxExprNestingDepth)
      {
        m_roOwner.Fail(EExprCompileError::NestingTooDeep, m_roOwner.m_oTok.m_uOffset);
      }
    }

    ~SDepthGuard() noexcept
    {
      --m_roOwner.m_uDepth;
    }

    SDepthGuard(const SDepthGuard&) = delete;
    SDepthGuard& operator=(const SDepthGuard&) = delete;

    CExprCompiler& m_roOwner;
  };

  [[nodiscard]] SValue ParseExpr() noexcept
  {
    SDepthGuard oGuard(*this);
    if (Failed())
    {
      return SValue{};
    }

    SValue oLeft = ParseAdditive();
    if (Failed())
    {
      return SValue{};
    }

    EExprOp eOp = EExprOp::Count;
    switch (m_oTok.m_eType)
    {
      case ETokenType::Lt:    eOp = EExprOp::CmpLt; break;
      case ETokenType::Le:    eOp = EExprOp::CmpLe; break;
      case ETokenType::Gt:    eOp = EExprOp::CmpGt; break;
      case ETokenType::Ge:    eOp = EExprOp::CmpGe; break;
      case ETokenType::EqEq:  eOp = EExprOp::CmpEq; break;
      case ETokenType::NotEq: eOp = EExprOp::CmpNe; break;
      default: return oLeft;
    }

    const uint32_t uOpOffset = m_oTok.m_uOffset;
    Advance();
    SValue aoArgs[2] = {oLeft, ParseAdditive()};
    if (Failed())
    {
      return SValue{};
    }
    return ApplyComponentwise(eOp, aoArgs, 2u, uOpOffset);
  }

  [[nodiscard]] SValue ParseAdditive() noexcept
  {
    SValue oLeft = ParseTerm();
    while (!Failed() && ((m_oTok.m_eType == ETokenType::Plus) || (m_oTok.m_eType == ETokenType::Minus)))
    {
      const EExprOp eOp = (m_oTok.m_eType == ETokenType::Plus) ? EExprOp::Add : EExprOp::Sub;
      const uint32_t uOpOffset = m_oTok.m_uOffset;
      Advance();
      SValue aoArgs[2] = {oLeft, ParseTerm()};
      if (Failed())
      {
        return SValue{};
      }
      oLeft = ApplyComponentwise(eOp, aoArgs, 2u, uOpOffset);
    }
    return oLeft;
  }

  [[nodiscard]] SValue ParseTerm() noexcept
  {
    SValue oLeft = ParseUnary();
    while (!Failed() && ((m_oTok.m_eType == ETokenType::Star) || (m_oTok.m_eType == ETokenType::Slash)))
    {
      const EExprOp eOp = (m_oTok.m_eType == ETokenType::Star) ? EExprOp::Mul : EExprOp::Div;
      const uint32_t uOpOffset = m_oTok.m_uOffset;
      Advance();
      SValue aoArgs[2] = {oLeft, ParseUnary()};
      if (Failed())
      {
        return SValue{};
      }
      oLeft = ApplyComponentwise(eOp, aoArgs, 2u, uOpOffset);
    }
    return oLeft;
  }

  [[nodiscard]] SValue ParseUnary() noexcept
  {
    SDepthGuard oGuard(*this);
    if (Failed())
    {
      return SValue{};
    }

    if (m_oTok.m_eType == ETokenType::Minus)
    {
      Advance();
      SValue oOperand = ParseUnary();
      if (Failed())
      {
        return SValue{};
      }
      return ApplyUnaryMinus(oOperand);
    }
    return ParsePostfix();
  }

  [[nodiscard]] SValue ParsePostfix() noexcept
  {
    SValue oValue = ParsePrimary();
    while (!Failed() && (m_oTok.m_eType == ETokenType::Dot))
    {
      Advance();
      if (Failed())
      {
        return SValue{};
      }
      if (m_oTok.m_eType != ETokenType::Ident)
      {
        FailUnexpected();
        return SValue{};
      }

      const std::string_view svSwizzle = TokenText(m_oTok);
      const uint32_t uSwizzleOffset = m_oTok.m_uOffset;
      const int32_t iSet = ClassifySwizzle(svSwizzle);
      if ((svSwizzle.size() > 4u) || (iSet < 0))
      {
        Fail(EExprCompileError::InvalidSwizzle, uSwizzleOffset);
        return SValue{};
      }

      SValue oSwizzled{};
      oSwizzled.m_uWidth = static_cast<uint32_t>(svSwizzle.size());
      for (uint32_t uIdx = 0u; uIdx < oSwizzled.m_uWidth; ++uIdx)
      {
        const uint32_t uSrcLane = SwizzleLane(svSwizzle[uIdx]);
        if (uSrcLane >= oValue.m_uWidth)
        {
          Fail(EExprCompileError::InvalidSwizzle, uSwizzleOffset);
          return SValue{};
        }
        oSwizzled.m_aoComp[uIdx] = oValue.m_aoComp[uSrcLane];
        Retain(oSwizzled.m_aoComp[uIdx]);
      }
      ReleaseValue(oValue);
      oValue = oSwizzled;
      Advance();
    }
    return oValue;
  }

  // 0 = xyzw, 1 = rgba, -1 = invalid (mixed / unknown / empty).
  [[nodiscard]] static int32_t ClassifySwizzle(std::string_view _svText) noexcept
  {
    if (_svText.empty())
    {
      return -1;
    }
    int32_t iSet = -1;
    for (const char cCh : _svText)
    {
      int32_t iThis = -1;
      if ((cCh == 'x') || (cCh == 'y') || (cCh == 'z') || (cCh == 'w')) { iThis = 0; }
      else if ((cCh == 'r') || (cCh == 'g') || (cCh == 'b') || (cCh == 'a')) { iThis = 1; }
      if ((iThis < 0) || ((iSet >= 0) && (iSet != iThis)))
      {
        return -1;
      }
      iSet = iThis;
    }
    return iSet;
  }

  [[nodiscard]] static uint32_t SwizzleLane(char _cCh) noexcept
  {
    switch (_cCh)
    {
      case 'x': case 'r': return 0u;
      case 'y': case 'g': return 1u;
      case 'z': case 'b': return 2u;
      default:            return 3u;
    }
  }

  [[nodiscard]] SValue ParsePrimary() noexcept
  {
    SValue oValue{};
    if (Failed())
    {
      return oValue;
    }

    switch (m_oTok.m_eType)
    {
      case ETokenType::Number:
      {
        oValue.m_uWidth = 1u;
        oValue.m_aoComp[0u].m_bConst = true;
        oValue.m_aoComp[0u].m_fValue = m_oTok.m_fNumber;
        Advance();
        return oValue;
      }

      case ETokenType::LParen:
      {
        Advance();
        oValue = ParseExpr();
        if (Failed())
        {
          return SValue{};
        }
        if (m_oTok.m_eType != ETokenType::RParen)
        {
          FailUnexpected();
          return SValue{};
        }
        Advance();
        return oValue;
      }

      case ETokenType::Ident:
        return ParseIdentifier();

      default:
        FailUnexpected();
        return oValue;
    }
  }

  [[nodiscard]] SValue ParseIdentifier() noexcept
  {
    const SToken oIdent = m_oTok;
    const std::string_view svIdent = TokenText(oIdent);
    Advance();
    if (Failed())
    {
      return SValue{};
    }

    if (IsKeyword(svIdent))
    {
      Fail(EExprCompileError::UnsupportedConstruct, oIdent.m_uOffset);
      return SValue{};
    }

    const bool bNamespace =
        (svIdent == "Particle") || (svIdent == "Set") || (svIdent == "System") || (svIdent == "Blackboard");
    if (bNamespace && (m_oTok.m_eType == ETokenType::Dot))
    {
      Advance();
      if (Failed())
      {
        return SValue{};
      }
      if (m_oTok.m_eType != ETokenType::Ident)
      {
        FailUnexpected();
        return SValue{};
      }
      const std::string_view svName = TokenText(m_oTok);
      Advance();
      if (Failed())
      {
        return SValue{};
      }
      return ResolveAttribute(svIdent, svName, oIdent.m_uOffset);
    }

    if (m_oTok.m_eType == ETokenType::LParen)
    {
      return ParseCall(svIdent, oIdent.m_uOffset);
    }

    Fail(EExprCompileError::UnknownIdentifier, oIdent.m_uOffset);
    return SValue{};
  }

  [[nodiscard]] SValue ParseCall(std::string_view _svName, uint32_t _uNameOffset) noexcept
  {
    const SFuncInfo* pFunc = nullptr;
    for (const SFuncInfo& roInfo : kFunctions)
    {
      if (_svName == roInfo.m_pcName)
      {
        pFunc = &roInfo;
        break;
      }
    }
    if (pFunc == nullptr)
    {
      Fail(EExprCompileError::UnknownFunction, _uNameOffset);
      return SValue{};
    }

    Advance(); // '('
    SValue aoArgs[4]{};
    uint32_t uArgCount = 0u;
    if (!Failed() && (m_oTok.m_eType != ETokenType::RParen))
    {
      while (true)
      {
        SValue oArg = ParseExpr();
        if (Failed())
        {
          return SValue{};
        }
        if (uArgCount >= 4u)
        {
          Fail(EExprCompileError::WrongArgumentCount, _uNameOffset);
          return SValue{};
        }
        aoArgs[uArgCount++] = oArg;
        if (m_oTok.m_eType == ETokenType::Comma)
        {
          Advance();
          continue;
        }
        break;
      }
    }
    if (Failed())
    {
      return SValue{};
    }
    if (m_oTok.m_eType != ETokenType::RParen)
    {
      FailUnexpected();
      return SValue{};
    }
    Advance();
    if (Failed())
    {
      return SValue{};
    }

    if (pFunc->m_eKind == EFuncKind::Ctor)
    {
      if (uArgCount == 0u)
      {
        Fail(EExprCompileError::WrongArgumentCount, _uNameOffset);
        return SValue{};
      }
      return ApplyConstructor(pFunc->m_uArity, aoArgs, uArgCount, _uNameOffset);
    }

    if (uArgCount != pFunc->m_uArity)
    {
      Fail(EExprCompileError::WrongArgumentCount, _uNameOffset);
      return SValue{};
    }

    switch (pFunc->m_eKind)
    {
      case EFuncKind::Componentwise: return ApplyComponentwise(pFunc->m_eOp, aoArgs, uArgCount, _uNameOffset);
      case EFuncKind::Dot:           return ApplyDot(aoArgs, _uNameOffset);
      case EFuncKind::Cross:         return ApplyCross(aoArgs, _uNameOffset);
      case EFuncKind::Length:        return ApplyLength(aoArgs);
      case EFuncKind::Normalize:     return ApplyNormalize(aoArgs);
      case EFuncKind::Ctor:
      default:
        return SValue{};
    }
  }

  // ---- Root & target --------------------------------------------------------

  void CompileRoot() noexcept
  {
    SValue oResult = ParseExpr();
    if (Failed())
    {
      return;
    }
    if (m_oTok.m_eType != ETokenType::End)
    {
      FailUnexpected();
      return;
    }

    // Resolve the optional output target.
    SExprOutputBinding& roOut = m_oProgram.m_oOutput;
    if (!m_roOptions.m_svTargetChannel.empty())
    {
      if (!ResolveTarget(oResult.m_uWidth))
      {
        return;
      }
    }

    for (uint32_t uLane = 0u; uLane < oResult.m_uWidth; ++uLane)
    {
      (void)Materialize(oResult.m_aoComp[uLane]);
    }
    if (Failed())
    {
      return;
    }

    SExprProgramHeader& roHdr = m_oProgram.m_oHeader;
    roHdr.m_uMagic = kExprProgramMagic;
    roHdr.m_uVersion = kExprProgramVersion;
    roHdr.m_uInstructionCount = static_cast<uint16_t>(m_uInstructionCount);
    roHdr.m_uConstantCount = static_cast<uint16_t>(m_uConstantCount);
    roHdr.m_uInputCount = static_cast<uint8_t>(m_uInputCount);
    roHdr.m_uRegisterCount = static_cast<uint8_t>(m_uMaxReg);
    roHdr.m_eResultType = static_cast<EExprValueType>(oResult.m_uWidth);
    for (uint32_t uLane = 0u; uLane < oResult.m_uWidth; ++uLane)
    {
      roHdr.m_auResultRegs[uLane] = oResult.m_aoComp[uLane].m_uReg;
    }

    uint32_t uHash = 2166136261u;
    for (const char cCh : m_svSource)
    {
      uHash ^= static_cast<uint32_t>(static_cast<unsigned char>(cCh));
      uHash *= 16777619u;
    }
    roHdr.m_uSourceHash = uHash;

    for (uint32_t uComp = 0u; uComp < roOut.m_uComponentCount; ++uComp)
    {
      const uint32_t uSrcLane = (oResult.m_uWidth == 1u) ? 0u : uComp;
      roOut.m_auSrcRegs[uComp] = oResult.m_aoComp[uSrcLane].m_uReg;
    }
  }

  [[nodiscard]] bool ResolveTarget(uint32_t _uResultWidth) noexcept
  {
    const std::string_view svTarget = m_roOptions.m_svTargetChannel;
    SExprOutputBinding& roOut = m_oProgram.m_oOutput;

    EAttributeNamespace eNamespace = EAttributeNamespace::Particle;
    if (!CChannelRegistry::ParseAttributeName(svTarget, eNamespace) || (eNamespace != EAttributeNamespace::Particle))
    {
      Fail(EExprCompileError::InvalidTarget, 0u);
      return false;
    }

    ChannelId auChannels[4] = {kInvalidChannelId, kInvalidChannelId, kInvalidChannelId, kInvalidChannelId};
    uint32_t uCount = 0u;
    EChannelScalarType eType = EChannelScalarType::Float32;

    const ChannelId uScalar = m_roRegistry.FindChannel(svTarget);
    if (uScalar != kInvalidChannelId)
    {
      const SChannelDescriptor* pDesc = m_roRegistry.GetDescriptor(uScalar);
      auChannels[0u] = uScalar;
      uCount = 1u;
      eType = (pDesc != nullptr) ? pDesc->m_eScalarType : EChannelScalarType::UInt32;
    }
    else
    {
      SVectorChannelGroup oGroup{};
      if (!m_roRegistry.ResolveVectorGroup(svTarget, oGroup) || (oGroup.m_uComponentCount == 0u))
      {
        Fail(EExprCompileError::InvalidTarget, 0u);
        return false;
      }
      uCount = oGroup.m_uComponentCount;
      eType = oGroup.m_eScalarType;
      for (uint32_t uComp = 0u; uComp < uCount; ++uComp)
      {
        auChannels[uComp] = oGroup.m_auChannels[uComp];
      }
    }

    if (eType != EChannelScalarType::Float32)
    {
      Fail(EExprCompileError::InvalidTarget, 0u);
      return false;
    }
    for (uint32_t uComp = 0u; uComp < uCount; ++uComp)
    {
      if (!IsChannelAllowed(auChannels[uComp]))
      {
        Fail(EExprCompileError::ChannelNotInSet, 0u);
        return false;
      }
    }
    if ((_uResultWidth != 1u) && (_uResultWidth != uCount))
    {
      Fail(EExprCompileError::TargetWidthMismatch, 0u);
      return false;
    }

    roOut.m_uComponentCount = static_cast<uint8_t>(uCount);
    roOut.m_eWriteOp = m_roOptions.m_eWriteOp;
    for (uint32_t uComp = 0u; uComp < uCount; ++uComp)
    {
      roOut.m_auChannels[uComp] = auChannels[uComp];
    }
    return true;
  }

  // ---- State ----------------------------------------------------------------

  std::string_view m_svSource;
  const SExprCompileOptions& m_roOptions;
  const CChannelRegistry& m_roRegistry;

  SExpressionProgram m_oProgram{};
  SToken m_oTok{};
  uint32_t m_uPos = 0u;
  uint32_t m_uDepth = 0u;
  uint32_t m_uAttributeOffset = 0u;

  EExprCompileError m_eError = EExprCompileError::None;
  uint32_t m_uErrorOffset = kExprNoErrorOffset;

  uint8_t m_auRefs[kMaxExprRegisters]{};
  uint32_t m_uMaxReg = 0u;
  uint8_t m_auInputReg[kMaxExprInputs]{};
  uint32_t m_uInstructionCount = 0u;
  uint32_t m_uConstantCount = 0u;
  uint32_t m_uInputCount = 0u;
};

[[nodiscard]] const SPsyModuleParam* FindModuleParam(const SPsyModuleDesc& _roMod, std::string_view _svName) noexcept
{
  for (const SPsyModuleParam& roParam : _roMod.m_vctParams)
  {
    if (roParam.m_sName == _svName)
    {
      return &roParam;
    }
  }
  return nullptr;
}

[[nodiscard]] EChannelWriteOp ParseHookWriteOp(const SPsyModuleDesc& _roMod) noexcept
{
  const SPsyModuleParam* pParam = FindModuleParam(_roMod, "writeOp");
  if (pParam == nullptr)
  {
    pParam = FindModuleParam(_roMod, "operation");
  }
  if (pParam == nullptr)
  {
    return EChannelWriteOp::Set;
  }
  if (pParam->m_bIsString)
  {
    if (pParam->m_sStringValue == "Add") { return EChannelWriteOp::Add; }
    if (pParam->m_sStringValue == "Multiply") { return EChannelWriteOp::Multiply; }
    return EChannelWriteOp::Set;
  }
  const uint32_t uValue = static_cast<uint32_t>(pParam->m_v4Value.m_fX);
  if (uValue == 1u) { return EChannelWriteOp::Add; }
  if (uValue == 2u) { return EChannelWriteOp::Multiply; }
  return EChannelWriteOp::Set;
}

} // namespace

bool CompileExpression(
    std::string_view _svSource,
    const SExprCompileOptions& _roOptions,
    SExpressionProgram& _roOutProgram,
    SExprCompileResult& _roOutResult) noexcept
{
  CExprCompiler oCompiler(_svSource, _roOptions);
  return oCompiler.Run(_roOutProgram, _roOutResult);
}

bool CompileExpressionHook(
    const SPsyExpressionCompileContext& _roContext,
    SPsyExpressionCompileOutput& _roOutResult,
    void* _pUserData)
{
  const SExprCompilerHookConfig* pConfig = static_cast<const SExprCompilerHookConfig*>(_pUserData);

  SExprCompileOptions oOptions{};
  oOptions.m_pRegistry = _roContext.m_pChannelRegistry;
  oOptions.m_svTargetChannel = _roContext.m_svTargetChannel;
  if (pConfig != nullptr)
  {
    oOptions.m_poBlackboardDecls = pConfig->m_aoBlackboardDecls;
    oOptions.m_uBlackboardDeclCount = (pConfig->m_uBlackboardDeclCount < kMaxExprBlackboardDecls)
                                          ? pConfig->m_uBlackboardDeclCount
                                          : kMaxExprBlackboardDecls;
  }

  // ParticleStorage always allocates the identity / control channels in addition to the declared ones.
  ChannelId aAllowed[kMaxActiveChannelsPerStore + 3u]{};
  const SParticleSetAssetDesc* pSet =
      (_roContext.m_pAsset != nullptr) ? _roContext.m_pAsset->GetSet(_roContext.m_uSetIndex) : nullptr;
  if (pSet != nullptr)
  {
    uint32_t uCount = 0u;
    aAllowed[uCount++] = ToChannelId(EBuiltInChannel::ParticleId);
    aAllowed[uCount++] = ToChannelId(EBuiltInChannel::RibbonId);
    aAllowed[uCount++] = ToChannelId(EBuiltInChannel::Flags);
    for (uint32_t uIdx = 0u; (uIdx < pSet->m_uChannelCount) && (uIdx < kMaxActiveChannelsPerStore); ++uIdx)
    {
      aAllowed[uCount++] = pSet->m_aoChannels[uIdx];
    }
    oOptions.m_puAllowedChannels = aAllowed;
    oOptions.m_uAllowedChannelCount = uCount;

    if (_roContext.m_uModuleIndex < pSet->m_vctDeclarativeModules.size())
    {
      oOptions.m_eWriteOp = ParseHookWriteOp(pSet->m_vctDeclarativeModules[_roContext.m_uModuleIndex]);
    }
  }

  SExpressionProgram oProgram{};
  SExprCompileResult oResult{};
  if (!CompileExpression(_roContext.m_svExpressionSource, oOptions, oProgram, oResult))
  {
    _roOutResult.m_sErrorReason.assign(oResult.m_acErrorMessage);
    _roOutResult.m_uErrorOffset = oResult.m_uErrorOffset;
    return false;
  }

  _roOutResult.m_vctBytecode.resize(GetSerializedExpressionSize(oProgram));
  const size_t uWritten =
      SerializeExpressionProgram(oProgram, _roOutResult.m_vctBytecode.data(), _roOutResult.m_vctBytecode.size());
  if (uWritten != _roOutResult.m_vctBytecode.size())
  {
    _roOutResult.m_vctBytecode.clear();
    _roOutResult.m_sErrorReason = "Failed to serialize compiled expression.";
    return false;
  }
  return true;
}

} // namespace psy
