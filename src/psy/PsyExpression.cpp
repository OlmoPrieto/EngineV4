#include "psy/PsyExpression.h"

#include "PsyExpressionMath.h"

#include <cmath>
#include <cstring>

namespace psy
{

namespace
{

static_assert((kMaxExprRegisters & (kMaxExprRegisters - 1u)) == 0u, "Register masking requires a power of two.");
static_assert((kMaxExprInputs & (kMaxExprInputs - 1u)) == 0u, "Input masking requires a power of two.");

constexpr uint32_t kRegMask = kMaxExprRegisters - 1u;
constexpr uint32_t kInputMask = kMaxExprInputs - 1u;

[[nodiscard]] size_t ComputeSerializedSize(
    uint32_t _uInstructions,
    uint32_t _uConstants,
    uint32_t _uInputs) noexcept
{
  return sizeof(SExprProgramHeader) + (static_cast<size_t>(_uInstructions) * sizeof(SExprInstruction)) +
         (static_cast<size_t>(_uConstants) * sizeof(float)) +
         (static_cast<size_t>(_uInputs) * sizeof(SExprInputBinding)) + sizeof(SExprOutputBinding);
}

[[nodiscard]] bool IsRegisterReadable(uint32_t _uReg, uint32_t _uRegCount, uint32_t _uWrittenMask) noexcept
{
  return (_uReg < _uRegCount) && (((_uWrittenMask >> _uReg) & 1u) != 0u);
}

template <typename TFn>
inline void RunUnary(float* _pfD, const float* _pfA, uint32_t _uN, TFn _fn) noexcept
{
  for (uint32_t uIdx = 0u; uIdx < _uN; ++uIdx)
  {
    _pfD[uIdx] = _fn(_pfA[uIdx]);
  }
}

template <typename TFn>
inline void RunBinary(float* _pfD, const float* _pfA, const float* _pfB, uint32_t _uN, TFn _fn) noexcept
{
  for (uint32_t uIdx = 0u; uIdx < _uN; ++uIdx)
  {
    _pfD[uIdx] = _fn(_pfA[uIdx], _pfB[uIdx]);
  }
}

template <typename TFn>
inline void RunTernary(
    float* _pfD,
    const float* _pfA,
    const float* _pfB,
    const float* _pfC,
    uint32_t _uN,
    TFn _fn) noexcept
{
  for (uint32_t uIdx = 0u; uIdx < _uN; ++uIdx)
  {
    _pfD[uIdx] = _fn(_pfA[uIdx], _pfB[uIdx], _pfC[uIdx]);
  }
}

[[nodiscard]] float ChannelDefaultAsFloat(const CChannelRegistry& _roRegistry, ChannelId _uId, EChannelScalarType _eType) noexcept
{
  const SChannelDescriptor* pDesc = _roRegistry.GetDescriptor(_uId);
  if (pDesc == nullptr)
  {
    return 0.0f;
  }
  const SChannelDefaultValue oDef{pDesc->m_uDefaultBits};
  switch (_eType)
  {
    case EChannelScalarType::UInt32: return static_cast<float>(oDef.AsUInt());
    case EChannelScalarType::Int32:  return static_cast<float>(oDef.AsInt());
    case EChannelScalarType::Float32:
    default:                         return oDef.AsFloat();
  }
}

// Shared by ExecuteExpressionModule and the sampler adapters. Runs the program over
// [_uFirst, _uFirst + _uCount) in kExprChunkSize slices; _pfnSlice(first, n, regs) consumes each slice.
template <typename TFn>
inline void RunProgramSlices(
    const SExpressionProgram& _roProgram,
    const SExprResolvedInputs& _roInputs,
    uint32_t _uFirst,
    uint32_t _uCount,
    TFn _fnSlice) noexcept
{
  SExprRegisterFile oRegs; // Intentionally uninitialized: Validate guarantees def-before-use.
  for (uint32_t uDone = 0u; uDone < _uCount; uDone += kExprChunkSize)
  {
    const uint32_t uRemaining = _uCount - uDone;
    const uint32_t uN = (uRemaining < kExprChunkSize) ? uRemaining : kExprChunkSize;
    ExecuteExpressionChunk(_roProgram, _roInputs, _uFirst + uDone, uN, oRegs);
    _fnSlice(uDone, uN, oRegs);
  }
}

} // namespace

// -----------------------------------------------------------------------------
// Validation & serialization
// -----------------------------------------------------------------------------

bool ValidateExpressionProgram(const SExpressionProgram& _roProgram) noexcept
{
  const SExprProgramHeader& roHdr = _roProgram.m_oHeader;
  if ((roHdr.m_uMagic != kExprProgramMagic) || (roHdr.m_uVersion != kExprProgramVersion))
  {
    return false;
  }
  if ((roHdr.m_uInstructionCount > kMaxExprInstructions) || (roHdr.m_uConstantCount > kMaxExprConstants) ||
      (roHdr.m_uInputCount > kMaxExprInputs) || (roHdr.m_uRegisterCount > kMaxExprRegisters))
  {
    return false;
  }

  const uint32_t uRegCount = roHdr.m_uRegisterCount;

  for (uint32_t uIdx = 0u; uIdx < roHdr.m_uConstantCount; ++uIdx)
  {
    if (!std::isfinite(_roProgram.m_afConstants[uIdx]))
    {
      return false;
    }
  }

  for (uint32_t uIdx = 0u; uIdx < roHdr.m_uInputCount; ++uIdx)
  {
    const SExprInputBinding& roIn = _roProgram.m_aoInputs[uIdx];
    if (static_cast<uint8_t>(roIn.m_eSource) > static_cast<uint8_t>(EExprInputSource::Blackboard))
    {
      return false;
    }
    switch (roIn.m_eSource)
    {
      case EExprInputSource::ParticleChannel:
      case EExprInputSource::UniformChannel:
        if ((roIn.m_uChannelId >= kMaxChannelIds) ||
            (static_cast<uint8_t>(roIn.m_eScalarType) > static_cast<uint8_t>(EChannelScalarType::Int32)))
        {
          return false;
        }
        break;
      case EExprInputSource::ContextScalar:
        if (static_cast<uint8_t>(roIn.m_eContextScalar) >= static_cast<uint8_t>(EExprContextScalar::Count))
        {
          return false;
        }
        break;
      case EExprInputSource::Blackboard:
        if ((static_cast<uint8_t>(roIn.m_eBlackboardType) > static_cast<uint8_t>(EBlackboardValueType::UInt32)) ||
            (roIn.m_uComponent >= 4u))
        {
          return false;
        }
        break;
      default:
        return false;
    }
  }

  uint32_t uWritten = 0u;
  for (uint32_t uIdx = 0u; uIdx < roHdr.m_uInstructionCount; ++uIdx)
  {
    const SExprInstruction& roIns = _roProgram.m_aoInstructions[uIdx];
    if (static_cast<uint8_t>(roIns.m_eOp) >= static_cast<uint8_t>(EExprOp::Count))
    {
      return false;
    }
    if (roIns.m_uDst >= uRegCount)
    {
      return false;
    }

    if (roIns.m_eOp == EExprOp::LoadConst)
    {
      if (roIns.m_uImm >= roHdr.m_uConstantCount)
      {
        return false;
      }
    }
    else if (roIns.m_eOp == EExprOp::LoadInput)
    {
      if (roIns.m_uImm >= roHdr.m_uInputCount)
      {
        return false;
      }
    }

    const uint32_t uSources = GetExprOpSourceCount(roIns.m_eOp);
    if ((uSources >= 1u) && !IsRegisterReadable(roIns.m_uSrcA, uRegCount, uWritten))
    {
      return false;
    }
    if ((uSources >= 2u) && !IsRegisterReadable(roIns.m_uSrcB, uRegCount, uWritten))
    {
      return false;
    }
    if ((uSources >= 3u) && !IsRegisterReadable(roIns.m_uSrcC, uRegCount, uWritten))
    {
      return false;
    }
    uWritten |= (1u << roIns.m_uDst);
  }

  const uint32_t uResultWidth = static_cast<uint32_t>(roHdr.m_eResultType);
  if ((uResultWidth < 1u) || (uResultWidth > kMaxExprResultWidth))
  {
    return false;
  }
  for (uint32_t uIdx = 0u; uIdx < uResultWidth; ++uIdx)
  {
    if (!IsRegisterReadable(roHdr.m_auResultRegs[uIdx], uRegCount, uWritten))
    {
      return false;
    }
  }

  const SExprOutputBinding& roOut = _roProgram.m_oOutput;
  if ((roOut.m_uComponentCount > kMaxExprResultWidth) ||
      (static_cast<uint8_t>(roOut.m_eWriteOp) > static_cast<uint8_t>(EChannelWriteOp::Multiply)))
  {
    return false;
  }
  for (uint32_t uIdx = 0u; uIdx < roOut.m_uComponentCount; ++uIdx)
  {
    if ((roOut.m_auChannels[uIdx] >= kMaxChannelIds) ||
        !IsRegisterReadable(roOut.m_auSrcRegs[uIdx], uRegCount, uWritten))
    {
      return false;
    }
  }

  return true;
}

size_t GetSerializedExpressionSize(const SExpressionProgram& _roProgram) noexcept
{
  return ComputeSerializedSize(
      _roProgram.m_oHeader.m_uInstructionCount,
      _roProgram.m_oHeader.m_uConstantCount,
      _roProgram.m_oHeader.m_uInputCount);
}

size_t SerializeExpressionProgram(
    const SExpressionProgram& _roProgram,
    uint8_t* _pOutBytes,
    size_t _uCapacity) noexcept
{
  if ((_pOutBytes == nullptr) || !ValidateExpressionProgram(_roProgram))
  {
    return 0u;
  }

  const SExprProgramHeader& roHdr = _roProgram.m_oHeader;
  const size_t uTotal = GetSerializedExpressionSize(_roProgram);
  if (_uCapacity < uTotal)
  {
    return 0u;
  }

  uint8_t* pCursor = _pOutBytes;
  const auto fnAppend = [&pCursor](const void* _pSrc, size_t _uBytes) noexcept
  {
    std::memcpy(pCursor, _pSrc, _uBytes);
    pCursor += _uBytes;
  };

  fnAppend(&roHdr, sizeof(SExprProgramHeader));
  fnAppend(_roProgram.m_aoInstructions, static_cast<size_t>(roHdr.m_uInstructionCount) * sizeof(SExprInstruction));
  fnAppend(_roProgram.m_afConstants, static_cast<size_t>(roHdr.m_uConstantCount) * sizeof(float));
  fnAppend(_roProgram.m_aoInputs, static_cast<size_t>(roHdr.m_uInputCount) * sizeof(SExprInputBinding));
  fnAppend(&_roProgram.m_oOutput, sizeof(SExprOutputBinding));
  return uTotal;
}

bool DeserializeExpressionProgram(
    const uint8_t* _pBytes,
    size_t _uByteCount,
    SExpressionProgram& _roOutProgram) noexcept
{
  if ((_pBytes == nullptr) || (_uByteCount < sizeof(SExprProgramHeader)))
  {
    return false;
  }

  SExprProgramHeader oHdr{};
  std::memcpy(&oHdr, _pBytes, sizeof(SExprProgramHeader));
  if ((oHdr.m_uMagic != kExprProgramMagic) || (oHdr.m_uVersion != kExprProgramVersion) ||
      (oHdr.m_uInstructionCount > kMaxExprInstructions) || (oHdr.m_uConstantCount > kMaxExprConstants) ||
      (oHdr.m_uInputCount > kMaxExprInputs))
  {
    return false;
  }

  const size_t uExpected = ComputeSerializedSize(oHdr.m_uInstructionCount, oHdr.m_uConstantCount, oHdr.m_uInputCount);
  if (uExpected != _uByteCount)
  {
    return false;
  }

  SExpressionProgram oLocal{};
  oLocal.m_oHeader = oHdr;

  const uint8_t* pCursor = _pBytes + sizeof(SExprProgramHeader);
  const auto fnRead = [&pCursor](void* _pDst, size_t _uBytes) noexcept
  {
    std::memcpy(_pDst, pCursor, _uBytes);
    pCursor += _uBytes;
  };

  fnRead(oLocal.m_aoInstructions, static_cast<size_t>(oHdr.m_uInstructionCount) * sizeof(SExprInstruction));
  fnRead(oLocal.m_afConstants, static_cast<size_t>(oHdr.m_uConstantCount) * sizeof(float));
  fnRead(oLocal.m_aoInputs, static_cast<size_t>(oHdr.m_uInputCount) * sizeof(SExprInputBinding));
  fnRead(&oLocal.m_oOutput, sizeof(SExprOutputBinding));

  if (!ValidateExpressionProgram(oLocal))
  {
    return false;
  }

  _roOutProgram = oLocal;
  return true;
}

// -----------------------------------------------------------------------------
// Input resolution
// -----------------------------------------------------------------------------

void ResolveExpressionInputs(
    const SExpressionProgram& _roProgram,
    const SParticleSimContext& _roCtx,
    SExprResolvedInputs& _roOutInputs) noexcept
{
  _roOutInputs = SExprResolvedInputs{};

  const CChannelRegistry& roRegistry =
      (_roCtx.m_pAsset != nullptr) ? _roCtx.m_pAsset->GetChannelRegistry() : CChannelRegistry::GetDefault();
  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();

  const uint32_t uInputCount = (_roProgram.m_oHeader.m_uInputCount < kMaxExprInputs)
                                   ? _roProgram.m_oHeader.m_uInputCount
                                   : kMaxExprInputs;
  for (uint32_t uIdx = 0u; uIdx < uInputCount; ++uIdx)
  {
    const SExprInputBinding& roIn = _roProgram.m_aoInputs[uIdx];
    switch (roIn.m_eSource)
    {
      case EExprInputSource::ParticleChannel:
      {
        const void* pStream = nullptr;
        switch (roIn.m_eScalarType)
        {
          case EChannelScalarType::Float32: pStream = roStore.GetFloat(roIn.m_uChannelId); break;
          case EChannelScalarType::UInt32:  pStream = roStore.GetUInt(roIn.m_uChannelId); break;
          case EChannelScalarType::Int32:   pStream = roStore.GetInt(roIn.m_uChannelId); break;
          default: break;
        }
        if (pStream != nullptr)
        {
          _roOutInputs.m_apStreams[uIdx] = pStream;
          _roOutInputs.m_uStreamMask |= (1u << uIdx);
        }
        else
        {
          _roOutInputs.m_afUniforms[uIdx] = ChannelDefaultAsFloat(roRegistry, roIn.m_uChannelId, roIn.m_eScalarType);
        }
        break;
      }

      case EExprInputSource::UniformChannel:
      {
        const float fDefault = ChannelDefaultAsFloat(roRegistry, roIn.m_uChannelId, roIn.m_eScalarType);
        float fValue = fDefault;
        switch (roIn.m_eScalarType)
        {
          case EChannelScalarType::Float32:
            fValue = roStore.GetUniformFloat(roIn.m_uChannelId, fDefault);
            break;
          case EChannelScalarType::UInt32:
          {
            const uint32_t* puValue = roStore.GetUInt(roIn.m_uChannelId);
            fValue = (puValue != nullptr) ? static_cast<float>(puValue[0u]) : fDefault;
            break;
          }
          case EChannelScalarType::Int32:
          {
            const int32_t* piValue = roStore.GetInt(roIn.m_uChannelId);
            fValue = (piValue != nullptr) ? static_cast<float>(piValue[0u]) : fDefault;
            break;
          }
          default:
            break;
        }
        _roOutInputs.m_afUniforms[uIdx] = fValue;
        break;
      }

      case EExprInputSource::ContextScalar:
      {
        float fValue = 0.0f;
        switch (roIn.m_eContextScalar)
        {
          case EExprContextScalar::SystemAge:      fValue = _roCtx.m_fSystemAge; break;
          case EExprContextScalar::SystemDuration: fValue = _roCtx.m_fSystemDuration; break;
          case EExprContextScalar::DeltaTime:      fValue = _roCtx.m_fStepDt; break;
          case EExprContextScalar::SetAge:         fValue = _roCtx.m_fSetAge; break;
          case EExprContextScalar::SetDuration:    fValue = _roCtx.m_fSetDuration; break;
          case EExprContextScalar::Count:
          default:                                 break;
        }
        _roOutInputs.m_afUniforms[uIdx] = fValue;
        break;
      }

      case EExprInputSource::Blackboard:
      {
        float fValue = 0.0f;
        const SBlackboardEntry* pEntry = _roCtx.m_roBlackboard.FindEntry(roIn.m_uParamId);
        if ((pEntry != nullptr) && (pEntry->m_eType == roIn.m_eBlackboardType))
        {
          const uint32_t uComp = roIn.m_uComponent & 3u;
          if (pEntry->m_eType == EBlackboardValueType::UInt32)
          {
            fValue = static_cast<float>(pEntry->m_auBits[0u]);
          }
          else
          {
            fValue = detail::BitCast<float>(pEntry->m_auBits[uComp]);
          }
        }
        _roOutInputs.m_afUniforms[uIdx] = fValue;
        break;
      }

      default:
        break;
    }
  }
}

// -----------------------------------------------------------------------------
// Chunked Register VM
// -----------------------------------------------------------------------------

void ExecuteExpressionChunk(
    const SExpressionProgram& _roProgram,
    const SExprResolvedInputs& _roInputs,
    uint32_t _uFirstIndex,
    uint32_t _uCount,
    SExprRegisterFile& _roRegs) noexcept
{
  const uint32_t uN = (_uCount < kExprChunkSize) ? _uCount : kExprChunkSize;
  if (uN == 0u)
  {
    return;
  }

  const uint32_t uInstructionCount = (_roProgram.m_oHeader.m_uInstructionCount < kMaxExprInstructions)
                                         ? _roProgram.m_oHeader.m_uInstructionCount
                                         : kMaxExprInstructions;

  for (uint32_t uPc = 0u; uPc < uInstructionCount; ++uPc)
  {
    const SExprInstruction& roIns = _roProgram.m_aoInstructions[uPc];
    float* pfD = _roRegs.m_aafRegs[roIns.m_uDst & kRegMask];
    const float* pfA = _roRegs.m_aafRegs[roIns.m_uSrcA & kRegMask];
    const float* pfB = _roRegs.m_aafRegs[roIns.m_uSrcB & kRegMask];
    const float* pfC = _roRegs.m_aafRegs[roIns.m_uSrcC & kRegMask];

    switch (roIns.m_eOp)
    {
      case EExprOp::LoadConst:
      {
        const float fValue = _roProgram.m_afConstants[roIns.m_uImm & (kMaxExprConstants - 1u)];
        for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
        {
          pfD[uIdx] = fValue;
        }
        break;
      }

      case EExprOp::LoadInput:
      {
        const uint32_t uInput = roIns.m_uImm & kInputMask;
        if (((_roInputs.m_uStreamMask >> uInput) & 1u) != 0u)
        {
          switch (_roProgram.m_aoInputs[uInput].m_eScalarType)
          {
            case EChannelScalarType::UInt32:
            {
              const uint32_t* puSrc = static_cast<const uint32_t*>(_roInputs.m_apStreams[uInput]) + _uFirstIndex;
              for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
              {
                pfD[uIdx] = static_cast<float>(puSrc[uIdx]);
              }
              break;
            }
            case EChannelScalarType::Int32:
            {
              const int32_t* piSrc = static_cast<const int32_t*>(_roInputs.m_apStreams[uInput]) + _uFirstIndex;
              for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
              {
                pfD[uIdx] = static_cast<float>(piSrc[uIdx]);
              }
              break;
            }
            case EChannelScalarType::Float32:
            default:
            {
              const float* pfSrc = static_cast<const float*>(_roInputs.m_apStreams[uInput]) + _uFirstIndex;
              for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
              {
                pfD[uIdx] = pfSrc[uIdx];
              }
              break;
            }
          }
        }
        else
        {
          const float fValue = _roInputs.m_afUniforms[uInput];
          for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
          {
            pfD[uIdx] = fValue;
          }
        }
        break;
      }

      case EExprOp::Move:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return _fA; });
        break;
      case EExprOp::Neg:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return -_fA; });
        break;
      case EExprOp::Add:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return _fA + _fB; });
        break;
      case EExprOp::Sub:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return _fA - _fB; });
        break;
      case EExprOp::Mul:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return _fA * _fB; });
        break;
      case EExprOp::Div:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprDiv(_fA, _fB); });
        break;
      case EExprOp::Mad:
        RunTernary(pfD, pfA, pfB, pfC, uN, [](float _fA, float _fB, float _fC) noexcept { return _fA * _fB + _fC; });
        break;

      case EExprOp::Abs:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return std::fabs(_fA); });
        break;
      case EExprOp::Floor:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return std::floor(_fA); });
        break;
      case EExprOp::Fract:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return detail::ExprFract(_fA); });
        break;
      case EExprOp::Sqrt:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return detail::ExprSqrt(_fA); });
        break;
      case EExprOp::InvSafe:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return detail::ExprInvSafe(_fA); });
        break;
      case EExprOp::Sin:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return std::sin(_fA); });
        break;
      case EExprOp::Cos:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return std::cos(_fA); });
        break;
      case EExprOp::Tan:
        RunUnary(pfD, pfA, uN, [](float _fA) noexcept { return detail::ExprTan(_fA); });
        break;

      case EExprOp::Pow:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprPow(_fA, _fB); });
        break;
      case EExprOp::Min:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprMin(_fA, _fB); });
        break;
      case EExprOp::Max:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprMax(_fA, _fB); });
        break;
      case EExprOp::Step:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprStep(_fA, _fB); });
        break;
      case EExprOp::Clamp:
        RunTernary(pfD, pfA, pfB, pfC, uN,
                   [](float _fA, float _fB, float _fC) noexcept { return detail::ExprClamp(_fA, _fB, _fC); });
        break;
      case EExprOp::Lerp:
        RunTernary(pfD, pfA, pfB, pfC, uN,
                   [](float _fA, float _fB, float _fC) noexcept { return detail::ExprLerp(_fA, _fB, _fC); });
        break;
      case EExprOp::SmoothStep:
        RunTernary(pfD, pfA, pfB, pfC, uN,
                   [](float _fA, float _fB, float _fC) noexcept { return detail::ExprSmoothStep(_fA, _fB, _fC); });
        break;

      case EExprOp::CmpLt:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprBool(_fA < _fB); });
        break;
      case EExprOp::CmpLe:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprBool(_fA <= _fB); });
        break;
      case EExprOp::CmpGt:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprBool(_fA > _fB); });
        break;
      case EExprOp::CmpGe:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprBool(_fA >= _fB); });
        break;
      case EExprOp::CmpEq:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprBool(_fA == _fB); });
        break;
      case EExprOp::CmpNe:
        RunBinary(pfD, pfA, pfB, uN, [](float _fA, float _fB) noexcept { return detail::ExprBool(_fA != _fB); });
        break;

      case EExprOp::Select:
        RunTernary(pfD, pfA, pfB, pfC, uN,
                   [](float _fA, float _fB, float _fC) noexcept { return detail::ExprSelect(_fA, _fB, _fC); });
        break;

      case EExprOp::Count:
      default:
        break;
    }
  }
}

void WriteExpressionOutputs(
    const SExpressionProgram& _roProgram,
    const SExprRegisterFile& _roRegs,
    CChannelStore& _roStore,
    uint32_t _uFirstIndex,
    uint32_t _uCount) noexcept
{
  const SExprOutputBinding& roOut = _roProgram.m_oOutput;
  const uint32_t uN = (_uCount < kExprChunkSize) ? _uCount : kExprChunkSize;
  const uint32_t uComponents = (roOut.m_uComponentCount < kMaxExprResultWidth) ? roOut.m_uComponentCount : kMaxExprResultWidth;

  for (uint32_t uComp = 0u; uComp < uComponents; ++uComp)
  {
    float* pfDst = _roStore.GetFloat(roOut.m_auChannels[uComp]);
    if (pfDst == nullptr)
    {
      continue;
    }
    pfDst += _uFirstIndex;
    const float* pfSrc = _roRegs.m_aafRegs[roOut.m_auSrcRegs[uComp] & kRegMask];

    switch (roOut.m_eWriteOp)
    {
      case EChannelWriteOp::Add:
        for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
        {
          pfDst[uIdx] = detail::ExprSanitize(pfDst[uIdx] + detail::ExprSanitize(pfSrc[uIdx]));
        }
        break;
      case EChannelWriteOp::Multiply:
        for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
        {
          pfDst[uIdx] = detail::ExprSanitize(pfDst[uIdx] * detail::ExprSanitize(pfSrc[uIdx]));
        }
        break;
      case EChannelWriteOp::Set:
      default:
        for (uint32_t uIdx = 0u; uIdx < uN; ++uIdx)
        {
          pfDst[uIdx] = detail::ExprSanitize(pfSrc[uIdx]);
        }
        break;
    }
  }
}

// -----------------------------------------------------------------------------
// Module + sampler integration
// -----------------------------------------------------------------------------

void ExecuteExpressionModule(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept
{
  if ((_pPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const SExpressionProgram& roProgram = static_cast<const SExpressionModuleDesc*>(_pPayload)->m_oProgram;
  SExprResolvedInputs oInputs{};
  ResolveExpressionInputs(roProgram, _roCtx, oInputs);

  CChannelStore& roStore = _roCtx.m_roStorage.GetStore();
  RunProgramSlices(
      roProgram,
      oInputs,
      _roChunk.m_uOffset,
      _roChunk.m_uCount,
      [&](uint32_t _uDone, uint32_t _uN, const SExprRegisterFile& _roRegs) noexcept
      {
        WriteExpressionOutputs(roProgram, _roRegs, roStore, _roChunk.m_uOffset + _uDone, _uN);
      });
}

void SampleExpressionFloatChunk(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept
{
  if ((_pSamplerPayload == nullptr) || (_pfOutValues == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const SExpressionProgram& roProgram = *static_cast<const SExpressionProgram*>(_pSamplerPayload);
  if (roProgram.m_oHeader.m_eResultType != EExprValueType::Float)
  {
    for (uint32_t uIdx = 0u; uIdx < _roChunk.m_uCount; ++uIdx)
    {
      _pfOutValues[uIdx] = 0.0f;
    }
    return;
  }

  SExprResolvedInputs oInputs{};
  ResolveExpressionInputs(roProgram, _roCtx, oInputs);
  RunProgramSlices(
      roProgram,
      oInputs,
      _roChunk.m_uOffset,
      _roChunk.m_uCount,
      [&](uint32_t _uDone, uint32_t _uN, const SExprRegisterFile& _roRegs) noexcept
      {
        const float* pfSrc = _roRegs.m_aafRegs[roProgram.m_oHeader.m_auResultRegs[0u] & kRegMask];
        for (uint32_t uIdx = 0u; uIdx < _uN; ++uIdx)
        {
          _pfOutValues[_uDone + uIdx] = detail::ExprSanitize(pfSrc[uIdx]);
        }
      });
}

namespace
{

// Writes result component _uComp (0..3) of a slice into _pfOut; missing components use _fMissing.
inline void StoreResultComponent(
    const SExpressionProgram& _roProgram,
    const SExprRegisterFile& _roRegs,
    uint32_t _uComp,
    float _fMissing,
    uint32_t _uDone,
    uint32_t _uN,
    float* _pfOut) noexcept
{
  if (_pfOut == nullptr)
  {
    return;
  }

  const uint32_t uWidth = static_cast<uint32_t>(_roProgram.m_oHeader.m_eResultType);
  if (uWidth == 1u)
  {
    const float* pfSrc = _roRegs.m_aafRegs[_roProgram.m_oHeader.m_auResultRegs[0u] & kRegMask];
    for (uint32_t uIdx = 0u; uIdx < _uN; ++uIdx)
    {
      _pfOut[_uDone + uIdx] = detail::ExprSanitize(pfSrc[uIdx]);
    }
  }
  else if (_uComp < uWidth)
  {
    const float* pfSrc = _roRegs.m_aafRegs[_roProgram.m_oHeader.m_auResultRegs[_uComp] & kRegMask];
    for (uint32_t uIdx = 0u; uIdx < _uN; ++uIdx)
    {
      _pfOut[_uDone + uIdx] = detail::ExprSanitize(pfSrc[uIdx]);
    }
  }
  else
  {
    for (uint32_t uIdx = 0u; uIdx < _uN; ++uIdx)
    {
      _pfOut[_uDone + uIdx] = _fMissing;
    }
  }
}

} // namespace

void SampleExpressionVec3Chunk(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept
{
  if ((_pSamplerPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const SExpressionProgram& roProgram = *static_cast<const SExpressionProgram*>(_pSamplerPayload);
  SExprResolvedInputs oInputs{};
  ResolveExpressionInputs(roProgram, _roCtx, oInputs);
  RunProgramSlices(
      roProgram,
      oInputs,
      _roChunk.m_uOffset,
      _roChunk.m_uCount,
      [&](uint32_t _uDone, uint32_t _uN, const SExprRegisterFile& _roRegs) noexcept
      {
        StoreResultComponent(roProgram, _roRegs, 0u, 0.0f, _uDone, _uN, _pfOutX);
        StoreResultComponent(roProgram, _roRegs, 1u, 0.0f, _uDone, _uN, _pfOutY);
        StoreResultComponent(roProgram, _roRegs, 2u, 0.0f, _uDone, _uN, _pfOutZ);
      });
}

void SampleExpressionVec4Chunk(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ,
    float* _pfOutW) noexcept
{
  if ((_pSamplerPayload == nullptr) || (_roChunk.m_uCount == 0u))
  {
    return;
  }

  const SExpressionProgram& roProgram = *static_cast<const SExpressionProgram*>(_pSamplerPayload);
  SExprResolvedInputs oInputs{};
  ResolveExpressionInputs(roProgram, _roCtx, oInputs);
  RunProgramSlices(
      roProgram,
      oInputs,
      _roChunk.m_uOffset,
      _roChunk.m_uCount,
      [&](uint32_t _uDone, uint32_t _uN, const SExprRegisterFile& _roRegs) noexcept
      {
        StoreResultComponent(roProgram, _roRegs, 0u, 0.0f, _uDone, _uN, _pfOutX);
        StoreResultComponent(roProgram, _roRegs, 1u, 0.0f, _uDone, _uN, _pfOutY);
        StoreResultComponent(roProgram, _roRegs, 2u, 0.0f, _uDone, _uN, _pfOutZ);
        StoreResultComponent(roProgram, _roRegs, 3u, 1.0f, _uDone, _uN, _pfOutW);
      });
}

// -----------------------------------------------------------------------------
// Declarative module binding (PsyEmitter -> BindDeclarativeModules)
// -----------------------------------------------------------------------------

namespace detail
{

size_t EstimateExpressionModulePayloadBytes(const SPsyModuleDesc& _roMod) noexcept
{
  if (_roMod.m_sType != "Expression")
  {
    return 0u;
  }
  constexpr size_t kBlock = sizeof(SPsyPayloadBlock16);
  return ((sizeof(SExpressionModuleDesc) + kBlock - 1u) / kBlock) * kBlock;
}

bool BindExpressionModule(
    CParticleSystemAsset& _roAsset,
    SParticleSetAssetDesc& _roSet,
    uint16_t _uSetIndex,
    uint16_t _uModuleIndex,
    const SPsyModuleDesc& _roMod,
    bool& _rbOutRecognized) noexcept
{
  if (_roMod.m_sType != "Expression")
  {
    _rbOutRecognized = false;
    return true;
  }
  _rbOutRecognized = true;

  if ((_roMod.m_eStage != EPsyModuleStage::Initializer) && (_roMod.m_eStage != EPsyModuleStage::Updater))
  {
    return false;
  }

  const SPsyExpressionRecord* pRecord = nullptr;
  for (const SPsyExpressionRecord& roRecord : _roAsset.GetExpressions())
  {
    if ((roRecord.m_uSetIndex == _uSetIndex) && (roRecord.m_uModuleIndex == _uModuleIndex))
    {
      pRecord = &roRecord;
      break;
    }
  }
  if (pRecord == nullptr)
  {
    return false;
  }

  // No expression compiler hook bound at load time: the source is kept uncompiled (F6-01c contract)
  // and the module is inert instead of failing the whole asset.
  if (!pRecord->m_bCompiled)
  {
    return true;
  }

  SExpressionModuleDesc oDesc{};
  if (!DeserializeExpressionProgram(pRecord->m_vctBytecode.data(), pRecord->m_vctBytecode.size(), oDesc.m_oProgram))
  {
    return false;
  }

  const SExpressionModuleDesc* pCompiled = _roAsset.AllocateCompiledPayload(oDesc);
  if (pCompiled == nullptr)
  {
    return false;
  }

  if (_roMod.m_eStage == EPsyModuleStage::Initializer)
  {
    _roSet.m_vctInitializers.push_back(MakeExpressionModuleBinding(pCompiled));
  }
  else
  {
    _roSet.m_vctUpdaters.push_back(MakeExpressionModuleBinding(pCompiled));
  }
  return true;
}

} // namespace detail

} // namespace psy
