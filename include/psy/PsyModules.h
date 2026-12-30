#pragma once

#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/PsyClock.h"
#include "psy/PsyTypes.h"

#include <cstdint>
#include <type_traits>

namespace psy
{

// -----------------------------------------------------------------------------
// Chunked DataSampler Contract (F6-02a baseline + F6-02b zero-churn extension)
// -----------------------------------------------------------------------------

// Baseline value-sampling modes for F6-02a Initializers and Updaters.
// ESamplerMode::Custom dispatches to a zero-virtual chunk function pointer, allowing
// F6-02b DataSamplers (CurveLUT, ColorGradientLUT, CurlNoise3D, SimplexNoise,
// GaussianRandom, ParticleHash, BlackboardParam, etc.) and F6-02c ExpressionBytecode
// to plug into any existing module descriptor without altering module signatures.
enum class ESamplerMode : uint8_t
{
  Constant = 0u,
  UniformRandom = 1u,
  Custom = 2u
};

// SoA chunk-evaluation signatures (zero virtuals, zero std::function).
// Output pointers point to 64B-aligned STransientScratchPad128 lanes or CChannelStore slices
// with at least _roChunk.m_uCount writable elements starting at index 0.
using PsySampleFloatChunkFn = void (*)(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

using PsySampleVec3ChunkFn = void (*)(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept;

using PsySampleVec4ChunkFn = void (*)(
    const void* _pSamplerPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ,
    float* _pfOutW) noexcept;

// Scalar float sampler descriptor (32 bytes, 16B-aligned, trivially copyable POD).
struct alignas(16) SSamplerFloatDesc
{
  PsySampleFloatChunkFn m_pfncCustomEval = nullptr;
  const void* m_pCustomPayload = nullptr;
  float m_fMin = 0.0f;
  float m_fMax = 0.0f;
  ESamplerMode m_eMode = ESamplerMode::Constant;
  uint8_t m_auPad[7]{};

  [[nodiscard]] static constexpr SSamplerFloatDesc MakeConstant(float _fValue) noexcept
  {
    SSamplerFloatDesc oDesc{};
    oDesc.m_fMin = _fValue;
    oDesc.m_fMax = _fValue;
    oDesc.m_eMode = ESamplerMode::Constant;
    return oDesc;
  }

  [[nodiscard]] static constexpr SSamplerFloatDesc MakeUniformRandom(float _fMin, float _fMax) noexcept
  {
    SSamplerFloatDesc oDesc{};
    oDesc.m_fMin = _fMin;
    oDesc.m_fMax = _fMax;
    oDesc.m_eMode = ESamplerMode::UniformRandom;
    return oDesc;
  }

  [[nodiscard]] static constexpr SSamplerFloatDesc MakeCustom(
      PsySampleFloatChunkFn _pfncEval,
      const void* _pPayload) noexcept
  {
    SSamplerFloatDesc oDesc{};
    oDesc.m_pfncCustomEval = _pfncEval;
    oDesc.m_pCustomPayload = _pPayload;
    oDesc.m_eMode = ESamplerMode::Custom;
    return oDesc;
  }
};

static_assert(sizeof(SSamplerFloatDesc) == 32u, "SSamplerFloatDesc must be 32 bytes.");
static_assert(alignof(SSamplerFloatDesc) == 16u, "SSamplerFloatDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSamplerFloatDesc>, "SSamplerFloatDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SSamplerFloatDesc>, "SSamplerFloatDesc must be trivially destructible.");

// Vec3 sampler descriptor (48 bytes, 16B-aligned, trivially copyable POD).
// When m_bUniformComponents is true in UniformRandom mode, a single t in [0, 1) interpolates
// all 3 axes together (preserving aspect ratio for InitSize).
struct alignas(16) SSamplerVec3Desc
{
  PsySampleVec3ChunkFn m_pfncCustomEval = nullptr;
  const void* m_pCustomPayload = nullptr;
  core::math::Vec3 m_v3Min = core::math::Vec3::Zero();
  ESamplerMode m_eMode = ESamplerMode::Constant;
  bool m_bUniformComponents = false;
  uint8_t m_auPad0[2]{};
  core::math::Vec3 m_v3Max = core::math::Vec3::Zero();
  uint32_t m_uPad1 = 0u;

  [[nodiscard]] static constexpr SSamplerVec3Desc MakeConstant(const core::math::Vec3& _rv3Value) noexcept
  {
    SSamplerVec3Desc oDesc{};
    oDesc.m_v3Min = _rv3Value;
    oDesc.m_v3Max = _rv3Value;
    oDesc.m_eMode = ESamplerMode::Constant;
    return oDesc;
  }

  [[nodiscard]] static constexpr SSamplerVec3Desc MakeUniformRandom(
      const core::math::Vec3& _rv3Min,
      const core::math::Vec3& _rv3Max,
      bool _bUniformComponents = false) noexcept
  {
    SSamplerVec3Desc oDesc{};
    oDesc.m_v3Min = _rv3Min;
    oDesc.m_v3Max = _rv3Max;
    oDesc.m_eMode = ESamplerMode::UniformRandom;
    oDesc.m_bUniformComponents = _bUniformComponents;
    return oDesc;
  }

  [[nodiscard]] static constexpr SSamplerVec3Desc MakeCustom(
      PsySampleVec3ChunkFn _pfncEval,
      const void* _pPayload) noexcept
  {
    SSamplerVec3Desc oDesc{};
    oDesc.m_pfncCustomEval = _pfncEval;
    oDesc.m_pCustomPayload = _pPayload;
    oDesc.m_eMode = ESamplerMode::Custom;
    return oDesc;
  }
};

static_assert(sizeof(SSamplerVec3Desc) == 48u, "SSamplerVec3Desc must be 48 bytes.");
static_assert(alignof(SSamplerVec3Desc) == 16u, "SSamplerVec3Desc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSamplerVec3Desc>, "SSamplerVec3Desc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SSamplerVec3Desc>, "SSamplerVec3Desc must be trivially destructible.");

// Vec4 / linear HDR RGBA sampler descriptor (64 bytes, 16B-aligned, trivially copyable POD).
struct alignas(16) SSamplerVec4Desc
{
  core::math::Vec4 m_v4Min = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
  core::math::Vec4 m_v4Max = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
  PsySampleVec4ChunkFn m_pfncCustomEval = nullptr;
  const void* m_pCustomPayload = nullptr;
  ESamplerMode m_eMode = ESamplerMode::Constant;
  bool m_bUniformComponents = false;
  uint8_t m_auPad[14]{};

  [[nodiscard]] static constexpr SSamplerVec4Desc MakeConstant(const core::math::Vec4& _rv4Value) noexcept
  {
    SSamplerVec4Desc oDesc{};
    oDesc.m_v4Min = _rv4Value;
    oDesc.m_v4Max = _rv4Value;
    oDesc.m_eMode = ESamplerMode::Constant;
    return oDesc;
  }

  [[nodiscard]] static constexpr SSamplerVec4Desc MakeUniformRandom(
      const core::math::Vec4& _rv4Min,
      const core::math::Vec4& _rv4Max,
      bool _bUniformComponents = false) noexcept
  {
    SSamplerVec4Desc oDesc{};
    oDesc.m_v4Min = _rv4Min;
    oDesc.m_v4Max = _rv4Max;
    oDesc.m_eMode = ESamplerMode::UniformRandom;
    oDesc.m_bUniformComponents = _bUniformComponents;
    return oDesc;
  }

  [[nodiscard]] static constexpr SSamplerVec4Desc MakeCustom(
      PsySampleVec4ChunkFn _pfncEval,
      const void* _pPayload) noexcept
  {
    SSamplerVec4Desc oDesc{};
    oDesc.m_pfncCustomEval = _pfncEval;
    oDesc.m_pCustomPayload = _pPayload;
    oDesc.m_eMode = ESamplerMode::Custom;
    return oDesc;
  }
};

static_assert(sizeof(SSamplerVec4Desc) == 64u, "SSamplerVec4Desc must be 64 bytes.");
static_assert(alignof(SSamplerVec4Desc) == 16u, "SSamplerVec4Desc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSamplerVec4Desc>, "SSamplerVec4Desc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SSamplerVec4Desc>, "SSamplerVec4Desc must be trivially destructible.");

// Chunked sampler evaluation helpers (SIMD-friendly loops over [0 .. _roChunk.m_uCount - 1]).
// Any null output component pointer is safely ignored.
void EvaluateSamplerFloatChunk(
    const SSamplerFloatDesc& _roDesc,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void EvaluateSamplerVec3Chunk(
    const SSamplerVec3Desc& _roDesc,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept;

void EvaluateSamplerVec4Chunk(
    const SSamplerVec4Desc& _roDesc,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ,
    float* _pfOutW) noexcept;

// -----------------------------------------------------------------------------
// Unified Chunked Initializer / Updater Execution Contract (Zero Virtuals)
// -----------------------------------------------------------------------------

// Returns true when the particle at _uStorageSlot is visible/live (i.e. not a RingBufferFIFO HiddenDead hole).
[[nodiscard]] inline bool IsParticleVisibleAt(
    const uint32_t* _puFlags,
    uint32_t _uStorageSlot) noexcept
{
  return (_puFlags == nullptr) || ((_puFlags[_uStorageSlot] & kParticleFlagHiddenDead) == 0u);
}

// Executes an ordered slice of SParticleModuleBinding (either Initializers on newborn spans
// or Updaters on active spans) across _roCtx.m_oTargetSpans (1 or 2 spans for OverwriteAndPop
// and RingBufferFIFO) in L1-resident chunks of _roCtx.m_uChunkSize (64 or 128).
// Resets _roCtx.m_roScratchPad lanes before each chunk. Returns the number of chunks executed.
uint32_t ExecuteModulePipeline(
    const SParticleModuleBinding* _pModules,
    uint32_t _uModuleCount,
    SParticleSimContext& _roCtx) noexcept;

// -----------------------------------------------------------------------------
// Built-in F6-02a Initializer & Updater Module Descriptors (Trivially Copyable)
// -----------------------------------------------------------------------------

// Initializer: writes Particle.Lifetime clamped to >= m_fMinLifetime (guarding against <= 0 / NaN).
struct alignas(16) SInitLifetimeModuleDesc
{
  SSamplerFloatDesc m_oLifetime = SSamplerFloatDesc::MakeConstant(1.0f);
  float m_fMinLifetime = kMinSafeParticleLifetime;
  uint32_t m_auPad[3]{};
};

static_assert(alignof(SInitLifetimeModuleDesc) == 16u, "SInitLifetimeModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SInitLifetimeModuleDesc>, "SInitLifetimeModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SInitLifetimeModuleDesc>, "SInitLifetimeModuleDesc must be trivially destructible.");

// Initializer: writes linear HDR Particle.ColorR/G/B/A.
struct alignas(16) SInitColorModuleDesc
{
  SSamplerVec4Desc m_oColor = SSamplerVec4Desc::MakeConstant(core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f));
};

static_assert(alignof(SInitColorModuleDesc) == 16u, "SInitColorModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SInitColorModuleDesc>, "SInitColorModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SInitColorModuleDesc>, "SInitColorModuleDesc must be trivially destructible.");

// Initializer: writes (or multiplies when m_bMultiplyExisting == true) Particle.SizeX/Y/Z.
struct alignas(16) SInitSizeModuleDesc
{
  SSamplerVec3Desc m_oSize = SSamplerVec3Desc::MakeConstant(core::math::Vec3(1.0f, 1.0f, 1.0f));
  bool m_bMultiplyExisting = false;
  uint8_t m_auPad[15]{};
};

static_assert(alignof(SInitSizeModuleDesc) == 16u, "SInitSizeModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SInitSizeModuleDesc>, "SInitSizeModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SInitSizeModuleDesc>, "SInitSizeModuleDesc must be trivially destructible.");

// Initializer: sets or adds to Particle.VelX/Y/Z.
// When m_eVelocitySpace == Local and the set simulates in World space, the sampled direction is
// rotated by the emitter's orthonormal world orientation (parent scale is applied by EParentScalePolicy).
struct alignas(16) SInitVelocityModuleDesc
{
  SSamplerVec3Desc m_oVelocity = SSamplerVec3Desc::MakeConstant(core::math::Vec3::Zero());
  ESimulationSpace m_eVelocitySpace = ESimulationSpace::Local;
  bool m_bAdditive = true;
  uint8_t m_auPad[14]{};
};

static_assert(alignof(SInitVelocityModuleDesc) == 16u, "SInitVelocityModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SInitVelocityModuleDesc>, "SInitVelocityModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SInitVelocityModuleDesc>, "SInitVelocityModuleDesc must be trivially destructible.");

// Updater: accumulates constant directional acceleration (m_v3Gravity) into Particle.AccX/Y/Z.
// Respects m_eForceSpace vs _roCtx.m_eEffectiveSimSpace (transforming direction when spaces differ).
struct alignas(16) SUpdateGravityModuleDesc
{
  core::math::Vec3 m_v3Gravity = core::math::Vec3(0.0f, -9.81f, 0.0f);
  ESimulationSpace m_eForceSpace = ESimulationSpace::World;
  uint8_t m_auPad[3]{};
};

static_assert(sizeof(SUpdateGravityModuleDesc) == 16u, "SUpdateGravityModuleDesc must be 16 bytes.");
static_assert(alignof(SUpdateGravityModuleDesc) == 16u, "SUpdateGravityModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SUpdateGravityModuleDesc>, "SUpdateGravityModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SUpdateGravityModuleDesc>, "SUpdateGravityModuleDesc must be trivially destructible.");

// Updater: applies linear velocity drag (m_fDrag >= 0, units 1/s) into Particle.AccX/Y/Z.
// Clamps effective damping factor to <= 1 / max(dt, kMinSafeParticleLifetime) so Step 6 Euler
// integration never overshoots or reverses particle velocity direction.
struct alignas(16) SUpdateDragModuleDesc
{
  float m_fDrag = 0.0f;
  float m_fMinSpeed = 0.0f;
  uint32_t m_auPad[2]{};
};

static_assert(sizeof(SUpdateDragModuleDesc) == 16u, "SUpdateDragModuleDesc must be 16 bytes.");
static_assert(alignof(SUpdateDragModuleDesc) == 16u, "SUpdateDragModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SUpdateDragModuleDesc>, "SUpdateDragModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SUpdateDragModuleDesc>, "SUpdateDragModuleDesc must be trivially destructible.");

// -----------------------------------------------------------------------------
// Unified ParticleModuleExecuteFn Entry Points & Binding Factories
// -----------------------------------------------------------------------------

void ExecuteInitLifetime(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

void ExecuteInitColor(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

void ExecuteInitSize(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

void ExecuteInitVelocity(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

void ExecuteUpdateGravity(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

void ExecuteUpdateDrag(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk) noexcept;

[[nodiscard]] inline SParticleModuleBinding MakeInitLifetimeBinding(
    const SInitLifetimeModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteInitLifetime, _pDesc};
}

[[nodiscard]] inline SParticleModuleBinding MakeInitColorBinding(
    const SInitColorModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteInitColor, _pDesc};
}

[[nodiscard]] inline SParticleModuleBinding MakeInitSizeBinding(
    const SInitSizeModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteInitSize, _pDesc};
}

[[nodiscard]] inline SParticleModuleBinding MakeInitVelocityBinding(
    const SInitVelocityModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteInitVelocity, _pDesc};
}

[[nodiscard]] inline SParticleModuleBinding MakeUpdateGravityBinding(
    const SUpdateGravityModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdateGravity, _pDesc};
}

[[nodiscard]] inline SParticleModuleBinding MakeUpdateDragBinding(
    const SUpdateDragModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdateDrag, _pDesc};
}

} // namespace psy
