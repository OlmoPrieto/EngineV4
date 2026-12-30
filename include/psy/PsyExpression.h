#pragma once

#include "psy/ChannelStore.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/PsySamplers.h"
#include "psy/PsyTypes.h"
#include "psy/VfxBlackboard.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>
#if __has_include(<bit>)
#include <bit>
#endif

namespace psy
{

// =============================================================================
// F6-02c ExpressionBytecode — flat serializable program format + Chunked Register VM
// (PLAN_PSY.md §4.3). Runtime half only: zero std::string, zero JSON, zero heap, zero RTTI,
// zero exceptions, zero raw pointers inside the serialized program.
//
// Execution model ("Chunked Register VM"):
// - Every register is a full SoA lane `alignas(64) float[kExprChunkSize]` living in an
//   SExprRegisterFile on the calling worker's stack (16 KiB, L1-resident).
// - The VM walks the instruction list ONCE per chunk; each instruction runs a flat, branch-free,
//   auto-vectorizable loop over the chunk lanes. The opcode switch happens per instruction,
//   NEVER per particle. There is no AST, no tree walk and no recursion at runtime.
// - All instructions are scalar. vec2/vec3/vec4 values, constructors, broadcasting and swizzles
//   are fully resolved by the compiler into scalar register indices (vector values are allocated
//   as contiguous register ranges; swizzles are zero-instruction register index remaps).
// =============================================================================

// -----------------------------------------------------------------------------
// Hard limits (fixed-size POD program, bounded stack usage)
// -----------------------------------------------------------------------------

inline constexpr uint32_t kExprChunkSize = kDefaultTransientChunkSize; // 128 lanes per register.
inline constexpr uint32_t kMaxExprRegisters = 32u;
inline constexpr uint32_t kMaxExprInstructions = 256u;
inline constexpr uint32_t kMaxExprConstants = 64u;
inline constexpr uint32_t kMaxExprInputs = 16u;          // Scalar input bindings (vec3 = 3 inputs).
inline constexpr uint32_t kMaxExprResultWidth = 4u;

// Magnitude below which normalize() / InvSafe yield 0 instead of Inf/NaN.
inline constexpr float kExprSafeEpsilon = 1.0e-8f;

inline constexpr uint32_t kExprProgramMagic = 0x58595350u; // 'PSYX' little-endian.
inline constexpr uint16_t kExprProgramVersion = 1u;
inline constexpr uint8_t kExprInvalidRegister = 0xFFu;

static_assert(kExprChunkSize == kTransientChunkSize128, "ExpressionBytecode registers match the 128-lane sim chunk.");
static_assert(kMaxExprRegisters >= 16u && kMaxExprRegisters <= 32u, "Register budget must stay in [16, 32].");
static_assert(kMaxExprInputs <= 32u, "Stream mask is a uint32_t.");
#if defined(__cpp_lib_endian) && (__cpp_lib_endian >= 201907L)
static_assert(std::endian::native == std::endian::little,
              "Serialized .psyb expression bytecode is defined as little-endian.");
#endif

// -----------------------------------------------------------------------------
// Opcodes (scalar, lane-wise). Operand naming: D = m_uDst, A/B/C = m_uSrcA/B/C, I = m_uImm.
// Anti-NaN guarantees are part of the contract (validated by headless tests).
// -----------------------------------------------------------------------------

enum class EExprOp : uint8_t
{
  // Loads
  LoadConst = 0u,  // D = broadcast(m_afConstants[I])
  LoadInput = 1u,  // D = input I (per-particle stream copy or uniform broadcast; decided at resolve)
  Move = 2u,       // D = A

  // Arithmetic
  Neg = 3u,        // D = -A
  Add = 4u,        // D = A + B
  Sub = 5u,        // D = A - B
  Mul = 6u,        // D = A * B
  Div = 7u,        // D = (B != 0) ? A / B : 0                       (anti-NaN, branchless)
  Mad = 8u,        // D = A * B + C                                  (dot/length/lerp lowering)

  // Unary math
  Abs = 9u,
  Floor = 10u,
  Fract = 11u,     // D = A - floor(A)
  Sqrt = 12u,      // D = sqrt(max(A, 0))
  InvSafe = 13u,   // D = (A > kExprSafeEpsilon) ? 1 / A : 0          (normalize guard)
  Sin = 14u,
  Cos = 15u,
  Tan = 16u,

  // Binary / ternary math
  Pow = 17u,       // D = (A > 0) ? pow(A, B) : ((A == 0 && B == 0) ? 1 : 0)   (anti-NaN)
  Min = 18u,
  Max = 19u,
  Step = 20u,      // D = (B >= A) ? 1 : 0          step(edge = A, x = B)
  Clamp = 21u,     // D = min(max(A, B), C)
  Lerp = 22u,      // D = A + (B - A) * C           (unclamped t)
  SmoothStep = 23u,// t = clamp((C - A) / (B - A), 0, 1); D = t*t*(3 - 2t); (B == A) -> step(A, C)

  // Comparisons -> exactly 0.0f / 1.0f
  CmpLt = 24u,
  CmpLe = 25u,
  CmpGt = 26u,
  CmpGe = 27u,
  CmpEq = 28u,
  CmpNe = 29u,

  // Branchless select: D = (A != 0) ? B : C via bitwise mask blend (no arithmetic blend,
  // so a NaN in the discarded operand never leaks). Both operands are always evaluated.
  Select = 30u,

  Count = 31u
};

// Number of register source operands consumed by each opcode (0..3). LoadConst/LoadInput use m_uImm.
[[nodiscard]] constexpr uint32_t GetExprOpSourceCount(EExprOp _eOp) noexcept
{
  switch (_eOp)
  {
    case EExprOp::LoadConst:
    case EExprOp::LoadInput:
      return 0u;
    case EExprOp::Move:
    case EExprOp::Neg:
    case EExprOp::Abs:
    case EExprOp::Floor:
    case EExprOp::Fract:
    case EExprOp::Sqrt:
    case EExprOp::InvSafe:
    case EExprOp::Sin:
    case EExprOp::Cos:
    case EExprOp::Tan:
      return 1u;
    case EExprOp::Mad:
    case EExprOp::Clamp:
    case EExprOp::Lerp:
    case EExprOp::SmoothStep:
    case EExprOp::Select:
      return 3u;
    case EExprOp::Count:
      return 0u;
    default:
      return 2u;
  }
}

// Fixed 8-byte instruction.
struct SExprInstruction
{
  EExprOp m_eOp = EExprOp::Move;
  uint8_t m_uDst = 0u;
  uint8_t m_uSrcA = 0u;
  uint8_t m_uSrcB = 0u;
  uint8_t m_uSrcC = 0u;
  uint8_t m_uReserved = 0u;
  uint16_t m_uImm = 0u; // Constant index (LoadConst) or input index (LoadInput).
};

static_assert(sizeof(SExprInstruction) == 8u, "SExprInstruction must be 8 bytes.");
static_assert(std::is_trivially_copyable_v<SExprInstruction>, "SExprInstruction must be trivially copyable.");
static_assert(std::is_standard_layout_v<SExprInstruction>, "SExprInstruction must have standard layout.");

// -----------------------------------------------------------------------------
// Input bindings (one per scalar component; resolved at compile time to ChannelId / ParamId)
// -----------------------------------------------------------------------------

enum class EExprInputSource : uint8_t
{
  ParticleChannel = 0u, // "Particle.*" SoA stream (Float32 / UInt32 / Int32 -> float).
  UniformChannel = 1u,  // Custom "Set.*" / "System.*" 1-element channel in the set's CChannelStore.
  ContextScalar = 2u,   // Built-in clock values read from SParticleSimContext (always available).
  Blackboard = 3u       // CVfxBlackboard ParamId (+ component for Vec2/3/4 params).
};

// Built-in "System.*" / "Set.*" scalars sourced from SParticleSimContext (never from the store).
enum class EExprContextScalar : uint8_t
{
  SystemAge = 0u,       // "System.Age"       -> m_fSystemAge
  SystemDuration = 1u,  // "System.Duration"  -> m_fSystemDuration
  DeltaTime = 2u,       // "System.DeltaTime" -> m_fStepDt
  SetAge = 3u,          // "Set.Age"          -> m_fSetAge
  SetDuration = 4u,     // "Set.Duration"     -> m_fSetDuration
  Count = 5u
};

// 16-byte scalar input binding. Missing channels/params resolve to the channel descriptor default
// (or 0.0f for blackboard misses / type mismatches) as a uniform: no per-particle branches.
struct SExprInputBinding
{
  ParamId m_uParamId = kInvalidParamId;                       // Blackboard only.
  ChannelId m_uChannelId = kInvalidChannelId;                 // ParticleChannel / UniformChannel.
  EExprInputSource m_eSource = EExprInputSource::ParticleChannel;
  EChannelScalarType m_eScalarType = EChannelScalarType::Float32;
  EExprContextScalar m_eContextScalar = EExprContextScalar::Count;
  EBlackboardValueType m_eBlackboardType = EBlackboardValueType::Float;
  uint8_t m_uComponent = 0u;                                  // Blackboard vector component 0..3.
  uint8_t m_auPad[5]{};
};

static_assert(sizeof(SExprInputBinding) == 16u, "SExprInputBinding must be 16 bytes.");
static_assert(std::is_trivially_copyable_v<SExprInputBinding>, "SExprInputBinding must be trivially copyable.");
static_assert(std::is_standard_layout_v<SExprInputBinding>, "SExprInputBinding must have standard layout.");

// Output: result registers written into 1..4 decomposed "Particle.*" Float32 channels.
// Scalar results targeting a vector channel are broadcast at compile time (same register repeated).
// Every written value is sanitized (non-finite -> 0.0f) before the write op is applied.
struct SExprOutputBinding
{
  ChannelId m_auChannels[kMaxExprResultWidth]{kInvalidChannelId, kInvalidChannelId, kInvalidChannelId, kInvalidChannelId};
  uint8_t m_auSrcRegs[kMaxExprResultWidth]{kExprInvalidRegister, kExprInvalidRegister, kExprInvalidRegister, kExprInvalidRegister};
  uint8_t m_uComponentCount = 0u; // 0 = sampler-only program (no channel writes).
  EChannelWriteOp m_eWriteOp = EChannelWriteOp::Set;
  uint8_t m_auPad[2]{};
};

static_assert(sizeof(SExprOutputBinding) == 16u, "SExprOutputBinding must be 16 bytes.");
static_assert(std::is_trivially_copyable_v<SExprOutputBinding>, "SExprOutputBinding must be trivially copyable.");

// Result type of the root expression (after swizzles).
enum class EExprValueType : uint8_t
{
  Float = 1u,
  Vec2 = 2u,
  Vec3 = 3u,
  Vec4 = 4u
};

struct SExprProgramHeader
{
  uint32_t m_uMagic = kExprProgramMagic;
  uint16_t m_uVersion = kExprProgramVersion;
  uint16_t m_uInstructionCount = 0u;
  uint16_t m_uConstantCount = 0u;
  uint8_t m_uInputCount = 0u;
  uint8_t m_uRegisterCount = 0u;                 // Highest used register + 1 (<= kMaxExprRegisters).
  EExprValueType m_eResultType = EExprValueType::Float;
  uint8_t m_auResultRegs[kMaxExprResultWidth]{kExprInvalidRegister, kExprInvalidRegister, kExprInvalidRegister, kExprInvalidRegister};
  uint8_t m_auReserved0[3]{};                    // Explicit padding (serialized bytes are deterministic).
  uint32_t m_uSourceHash = 0u;                   // FNV-1a of the source text (hot-reload change detection).
  uint32_t m_auReserved1[2]{};
};

static_assert(sizeof(SExprProgramHeader) == 32u, "SExprProgramHeader must be 32 bytes.");
static_assert(std::is_trivially_copyable_v<SExprProgramHeader>, "SExprProgramHeader must be trivially copyable.");

// Complete fixed-size compiled program (2608 B, alignas(16), trivially copyable, pointer-free).
// Lives inside CParticleSystemAsset's 16B payload arena (via SExpressionModuleDesc) and is shared
// read-only by all CJobSystem workers. Swapped atomically with the asset on Hot-Reload.
struct alignas(16) SExpressionProgram
{
  SExprProgramHeader m_oHeader{};
  SExprInstruction m_aoInstructions[kMaxExprInstructions]{};
  float m_afConstants[kMaxExprConstants]{};
  SExprInputBinding m_aoInputs[kMaxExprInputs]{};
  SExprOutputBinding m_oOutput{};
};

static_assert(sizeof(SExpressionProgram) == 2608u, "SExpressionProgram must be 2608 bytes.");
static_assert(alignof(SExpressionProgram) == 16u, "SExpressionProgram must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SExpressionProgram>, "SExpressionProgram must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SExpressionProgram>, "SExpressionProgram must be trivially destructible.");

// -----------------------------------------------------------------------------
// Validation & compact serialization (.psyb / SPsyExpressionRecord::m_vctBytecode)
//
// Compact little-endian layout (no padding between sections):
//   SExprProgramHeader (32 B)
//   SExprInstruction   [m_uInstructionCount]   (8 B each)
//   float              [m_uConstantCount]      (4 B each)
//   SExprInputBinding  [m_uInputCount]         (16 B each)
//   SExprOutputBinding                          (16 B)
// -----------------------------------------------------------------------------

// Rejects any program that could make the VM read/write out of bounds: bad magic/version, counts
// over limits, opcode >= Count, register index >= m_uRegisterCount, constant/input index out of
// range, non-finite constants, invalid enums, or output component count / registers out of range.
// Must be called on every deserialized blob before execution (corrupt .psyb safety).
[[nodiscard]] bool ValidateExpressionProgram(const SExpressionProgram& _roProgram) noexcept;

[[nodiscard]] size_t GetSerializedExpressionSize(const SExpressionProgram& _roProgram) noexcept;

// Writes the compact layout into _pOutBytes. Returns bytes written, or 0 if _uCapacity is too small
// or the program fails ValidateExpressionProgram.
[[nodiscard]] size_t SerializeExpressionProgram(
    const SExpressionProgram& _roProgram,
    uint8_t* _pOutBytes,
    size_t _uCapacity) noexcept;

// Parses the compact layout into _roOutProgram (zero-filling unused slots) and validates it.
// On failure returns false and leaves _roOutProgram unchanged.
[[nodiscard]] bool DeserializeExpressionProgram(
    const uint8_t* _pBytes,
    size_t _uByteCount,
    SExpressionProgram& _roOutProgram) noexcept;

// -----------------------------------------------------------------------------
// Chunked Register VM (hot path)
// -----------------------------------------------------------------------------

// 32 x 128 floats = 16 KiB, every register on its own 64-byte boundary. Always a stack local of
// the executing worker (never shared, never heap-allocated, never static/thread_local).
struct alignas(kPsyCacheLineBytes) SExprRegisterFile
{
  alignas(kPsyCacheLineBytes) float m_aafRegs[kMaxExprRegisters][kExprChunkSize];
};

static_assert(sizeof(SExprRegisterFile) == kMaxExprRegisters * kExprChunkSize * sizeof(float),
              "SExprRegisterFile must be exactly 16 KiB with no padding.");
static_assert((kExprChunkSize * sizeof(float)) % kPsyCacheLineBytes == 0u,
              "Each register lane must start on a cache-line boundary.");

// Per-invocation resolved inputs (stack POD). Built once per module chunk from the program's
// bindings: ChannelId -> 64B-aligned store pointer, ParamId -> blackboard value, context scalars.
struct SExprResolvedInputs
{
  const void* m_apStreams[kMaxExprInputs]{};  // Base pointers of per-particle channels (index 0).
  float m_afUniforms[kMaxExprInputs]{};       // Broadcast value for non-stream inputs.
  uint32_t m_uStreamMask = 0u;                // Bit i set -> input i is a per-particle stream.
};

// Resolves every binding against the set's CChannelStore, CVfxBlackboard and clock fields of _roCtx.
// Particle channels absent from the store degrade to a uniform of the descriptor default.
// Read-only on _roCtx; O(m_uInputCount); zero allocations.
void ResolveExpressionInputs(
    const SExpressionProgram& _roProgram,
    const SParticleSimContext& _roCtx,
    SExprResolvedInputs& _roOutInputs) noexcept;

// Runs the full instruction list over particles [_uFirstIndex, _uFirstIndex + _uCount).
// Precondition: _uCount <= kExprChunkSize and the program passed ValidateExpressionProgram.
// Lanes >= _uCount are left untouched. Deterministic: same inputs -> bitwise-identical results
// regardless of chunk partitioning or worker thread.
void ExecuteExpressionChunk(
    const SExpressionProgram& _roProgram,
    const SExprResolvedInputs& _roInputs,
    uint32_t _uFirstIndex,
    uint32_t _uCount,
    SExprRegisterFile& _roRegs) noexcept;

// Applies m_oOutput (sanitize non-finite -> 0, then Set/Add/Multiply) into the store channels for
// [_uFirstIndex, _uFirstIndex + _uCount). Missing output channels are skipped silently.
void WriteExpressionOutputs(
    const SExpressionProgram& _roProgram,
    const SExprRegisterFile& _roRegs,
    CChannelStore& _roStore,
    uint32_t _uFirstIndex,
    uint32_t _uCount) noexcept;

// -----------------------------------------------------------------------------
// Module + sampler integration (F6-02a unified chunk interface / F6-02b Custom samplers)
// -----------------------------------------------------------------------------

// Declarative "Expression" Initializer/Updater payload stored in the asset's compiled payload arena.
struct alignas(16) SExpressionModuleDesc
{
  SExpressionProgram m_oProgram{};
};

static_assert(alignof(SExpressionModuleDesc) <= 16u, "Payload arena supports alignment <= 16.");
static_assert(std::is_trivially_copyable_v<SExpressionModuleDesc>, "SExpressionModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SExpressionModuleDesc>, "SExpressionModuleDesc must be trivially destructible.");

// ParticleModuleExecuteFn: resolve inputs -> execute (sub-chunking by kExprChunkSize if
// _roChunk.m_uCount is larger) -> write outputs. Iterates the 1–2 SActiveSpans produced by
// ExecuteModulePipeline. Thread-safety: the program is const and shared; the register file is a
// stack local; writes touch only [chunk) of the owning ParticleSet's store -> safe when each
// ParticleSet is ticked by a single CJobSystem job (F6-02b dispatch contract).
void ExecuteExpressionModule(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

[[nodiscard]] inline SParticleModuleBinding MakeExpressionModuleBinding(const SExpressionModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteExpressionModule, _pDesc};
}

// ESamplerMode::Custom adapters (payload = const SExpressionProgram*). Results are sanitized.
// Float: requires m_eResultType == Float (else writes 0). Vec3/Vec4: scalar results broadcast,
// narrower vectors zero-fill the missing components (Vec4 W defaults to 1).
void SampleExpressionFloatChunk(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleExpressionVec3Chunk(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept;

void SampleExpressionVec4Chunk(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ,
    float* _pfOutW) noexcept;

namespace detail
{

[[nodiscard]] size_t EstimateExpressionModulePayloadBytes(const SPsyModuleDesc& _roMod) noexcept;

// Binds a declarative module with m_sType == "Expression": locates the SPsyExpressionRecord with
// matching (set, module) indices, requires m_bCompiled, deserializes + validates m_vctBytecode into
// a SExpressionModuleDesc allocated in _roAsset's payload arena and appends the binding to the
// set's Initializers/Updaters. Sets _rbOutRecognized = true for "Expression" modules.
// Returns false (asset rejected -> rollback) on missing/uncompiled/corrupt bytecode.
[[nodiscard]] bool BindExpressionModule(
    CParticleSystemAsset& _roAsset,
    SParticleSetAssetDesc& _roSet,
    uint16_t _uSetIndex,
    uint16_t _uModuleIndex,
    const SPsyModuleDesc& _roMod,
    bool& _rbOutRecognized) noexcept;

} // namespace detail

} // namespace psy
