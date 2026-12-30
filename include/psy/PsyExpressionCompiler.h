#pragma once

#include "psy/ChannelStore.h"
#include "psy/PsyExpression.h"
#include "psy/PsyLoader.h"
#include "psy/PsySamplers.h"
#include "psy/VfxBlackboard.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace psy
{

// =============================================================================
// F6-02c Expression Compiler (cold path, load / hot-reload time only).
//
// Grammar (single expression, no statements):
//   expr       := compare
//   compare    := additive (('<' | '<=' | '>' | '>=' | '==' | '!=') additive)?
//   additive   := term (('+' | '-') term)*
//   term       := unary (('*' | '/') unary)*
//   unary      := '-' unary | postfix
//   postfix    := primary ('.' swizzle)*
//   primary    := number | attribute | call | '(' expr ')'
//   call       := ident '(' (expr (',' expr)*)? ')'
//   attribute  := ('Particle' | 'Set' | 'System' | 'Blackboard') '.' ident
//   swizzle    := 1..4 chars all from {x,y,z,w} or all from {r,g,b,a}
//
// Types: float, vec2, vec3, vec4. Constructors float(..)/vec2(..)/vec3(..)/vec4(..) accept a
// single scalar (broadcast) or any argument list whose widths sum exactly to N. Binary operators,
// comparisons and component-wise functions broadcast float <-> vecN; vecN vs vecM (N != M) is an
// error. Comparisons yield 0.0/1.0 per component.
//
// Built-ins: sin cos tan abs sqrt floor fract pow min max clamp lerp step smoothstep select
//            (component-wise) | dot(vN,vN)->float | cross(v3,v3)->v3 | length(vN)->float |
//            normalize(vN)->vN (len < kExprSafeEpsilon -> 0 vector).
//
// Attributes:
//   Particle.<Name>  -> CChannelRegistry::FindChannel, else ResolveVectorGroup ("Particle.Vel" ->
//                       vec3). Must be one of the set's declared channels when an allow-list is given.
//   Set./System.Age|Duration, System.DeltaTime -> EExprContextScalar (SParticleSimContext).
//   Other Set.* / System.*                     -> uniform channel (scalar or vector group).
//   Blackboard.<Name>                          -> HashParamName(<Name>), float unless declared wider.
//   Swizzles then apply on any value: Particle.Vel.xy, Particle.Color.rgb, (a + b).x, ...
//
// Explicitly unsupported (error): assignments, loops, recursion, user functions, statements,
// RHI/GPU bindings (F6-03), ECS / Sub-Emitter access (F6-04).
//
// Compilation strategy (invariants for the .cpp):
// - Single-pass recursive descent emitting directly into SExpressionProgram (no AST is kept; the
//   compile-time recursion is bounded by kMaxExprNestingDepth and reported as an error).
// - Constant folding when all operands are literals; constant pool deduplicated bitwise.
// - Each distinct scalar input binding is loaded at most once (CSE on LoadInput).
// - Registers are released as soon as temporaries are consumed; exceeding kMaxExprRegisters,
//   kMaxExprInstructions, kMaxExprConstants or kMaxExprInputs is a compile error (never truncation).
// - Zero heap allocations, zero exceptions, zero globals/statics: CompileExpression is reentrant
//   and safe to call concurrently from CAssetManager::LoadAsync / ReloadAsync workers.
// =============================================================================

inline constexpr uint32_t kMaxExprSourceLength = 1024u;
inline constexpr uint32_t kMaxExprNestingDepth = 32u;
inline constexpr uint32_t kExprErrorMessageCapacity = 96u;
inline constexpr uint32_t kExprNoErrorOffset = 0xFFFFFFFFu;
inline constexpr uint32_t kMaxExprBlackboardDecls = 16u;

// Machine-readable error category (tests assert on this, not on message text).
enum class EExprCompileError : uint8_t
{
  None = 0u,
  EmptySource,
  SourceTooLong,
  UnexpectedCharacter,
  UnexpectedToken,
  UnexpectedEnd,
  InvalidNumber,           // Malformed or non-finite literal.
  UnknownIdentifier,
  UnknownAttribute,        // Bad namespace or unregistered channel.
  ChannelNotInSet,         // Registered but not declared in the target ParticleSet.
  UnsupportedChannelType,
  UnknownFunction,
  WrongArgumentCount,
  TypeMismatch,            // Incompatible vector widths / constructor width sum.
  InvalidSwizzle,
  NestingTooDeep,
  TooManyRegisters,
  TooManyInstructions,
  TooManyConstants,
  TooManyInputs,
  InvalidTarget,           // Target missing, not Particle.*, not Float32.
  TargetWidthMismatch,
  UnsupportedConstruct     // '=', loops, keywords, statements, ...
};

// Fixed POD compile diagnostic (no std::string): byte offset into the source + short message.
struct SExprCompileResult
{
  EExprCompileError m_eError = EExprCompileError::None;
  uint32_t m_uErrorOffset = kExprNoErrorOffset;
  char m_acErrorMessage[kExprErrorMessageCapacity]{};

  [[nodiscard]] bool IsSuccess() const noexcept
  {
    return m_eError == EExprCompileError::None;
  }
};

static_assert(std::is_trivially_copyable_v<SExprCompileResult>, "SExprCompileResult must be trivially copyable.");

// Optional width declaration for a blackboard parameter (default: Float).
struct SExprBlackboardDecl
{
  ParamId m_uParamId = kInvalidParamId;
  EBlackboardValueType m_eType = EBlackboardValueType::Float; // Float/Vec2/Vec3/Vec4 only.
  uint8_t m_auPad[3]{};
};

static_assert(sizeof(SExprBlackboardDecl) == 8u, "SExprBlackboardDecl must be 8 bytes.");

// Inputs of a single compilation. All pointers are borrowed for the duration of the call only.
struct SExprCompileOptions
{
  const CChannelRegistry* m_pRegistry = nullptr;      // nullptr -> CChannelRegistry::GetDefault().

  // Allow-list of ChannelIds present in the target ParticleSet (nullptr -> any registered channel).
  const ChannelId* m_puAllowedChannels = nullptr;
  uint32_t m_uAllowedChannelCount = 0u;

  // Output target ("Particle.SizeX", "Particle.Color", ...). Empty -> sampler-only program.
  std::string_view m_svTargetChannel{};
  EChannelWriteOp m_eWriteOp = EChannelWriteOp::Set;

  const SExprBlackboardDecl* m_poBlackboardDecls = nullptr;
  uint32_t m_uBlackboardDeclCount = 0u;
};

// Compiles _svSource into _roOutProgram. Returns true on success.
// On failure returns false, fills _roOutResult (error kind, byte offset, message) and leaves
// _roOutProgram untouched, so callers keep the last valid program (Hot-Reload rollback).
[[nodiscard]] bool CompileExpression(
    std::string_view _svSource,
    const SExprCompileOptions& _roOptions,
    SExpressionProgram& _roOutProgram,
    SExprCompileResult& _roOutResult) noexcept;

// Configuration optionally passed as SPsyExpressionCompilerHook::m_pUserData.
struct SExprCompilerHookConfig
{
  SExprBlackboardDecl m_aoBlackboardDecls[kMaxExprBlackboardDecls]{};
  uint32_t m_uBlackboardDeclCount = 0u;
};

// PsyExpressionCompileFn adapter for CPsyLoader (F6-01c hook):
// - Derives the channel allow-list from _roContext.m_pAsset set m_uSetIndex (channel names,
//   expanding vector groups) and the write op from the module params ("writeOp", default Set).
// - Success: _roOutResult.m_vctBytecode = SerializeExpressionProgram(...) (cold-path vector).
// - Failure: returns false, m_uErrorOffset = byte offset, m_sErrorReason = message; the loader
//   rejects the asset and CPsyHotReloader keeps the previous valid version (rollback).
// _pUserData: nullptr or const SExprCompilerHookConfig*. Stateless and thread-safe.
[[nodiscard]] bool CompileExpressionHook(
    const SPsyExpressionCompileContext& _roContext,
    SPsyExpressionCompileOutput& _roOutResult,
    void* _pUserData);

[[nodiscard]] inline SPsyExpressionCompilerHook MakeExpressionCompilerHook(
    const SExprCompilerHookConfig* _poConfig = nullptr) noexcept
{
  SPsyExpressionCompilerHook oHook{};
  oHook.m_pfncCompile = &CompileExpressionHook;
  oHook.m_pUserData = const_cast<SExprCompilerHookConfig*>(_poConfig); // Read-only by contract.
  return oHook;
}

} // namespace psy
