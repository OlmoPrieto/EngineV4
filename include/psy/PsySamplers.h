#pragma once

#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/PsyLut.h"
#include "psy/PsyModules.h"
#include "psy/PsyTypes.h"
#include "psy/VfxBlackboard.h"

#include <cstdint>
#include <type_traits>

namespace psy
{

// -----------------------------------------------------------------------------
// Interpolation Modes (PLAN_PSY.md §4.2 — all 5 modes)
// -----------------------------------------------------------------------------

enum class EInterpolationMode : uint8_t
{
  DeltaTime = 0u,
  SystemLifetime = 1u,
  SetLifetime = 2u,
  ParticleLifetime = 3u,
  NormalizedAttribute = 4u
};

// Describes how a chunked sampler computes its per-particle input parameter t.
struct alignas(16) SInterpolationInput
{
  float m_fAttributeMin = 0.0f;
  float m_fAttributeMax = 1.0f;
  ChannelId m_uAttributeChannel = kInvalidChannelId;
  EInterpolationMode m_eMode = EInterpolationMode::ParticleLifetime;
  bool m_bClampOutput = true;
  uint8_t m_auPad[4]{};

  [[nodiscard]] static constexpr SInterpolationInput MakeDeltaTime() noexcept
  {
    SInterpolationInput oIn{};
    oIn.m_eMode = EInterpolationMode::DeltaTime;
    oIn.m_bClampOutput = false;
    return oIn;
  }

  [[nodiscard]] static constexpr SInterpolationInput MakeSystemLifetime() noexcept
  {
    SInterpolationInput oIn{};
    oIn.m_eMode = EInterpolationMode::SystemLifetime;
    oIn.m_bClampOutput = true;
    return oIn;
  }

  [[nodiscard]] static constexpr SInterpolationInput MakeSetLifetime() noexcept
  {
    SInterpolationInput oIn{};
    oIn.m_eMode = EInterpolationMode::SetLifetime;
    oIn.m_bClampOutput = true;
    return oIn;
  }

  [[nodiscard]] static constexpr SInterpolationInput MakeParticleLifetime() noexcept
  {
    SInterpolationInput oIn{};
    oIn.m_eMode = EInterpolationMode::ParticleLifetime;
    oIn.m_bClampOutput = true;
    return oIn;
  }

  [[nodiscard]] static constexpr SInterpolationInput MakeNormalizedAttribute(
      ChannelId _uChannelId,
      float _fMin,
      float _fMax,
      bool _bClamp = true) noexcept
  {
    SInterpolationInput oIn{};
    oIn.m_eMode = EInterpolationMode::NormalizedAttribute;
    oIn.m_uAttributeChannel = _uChannelId;
    oIn.m_fAttributeMin = _fMin;
    oIn.m_fAttributeMax = _fMax;
    oIn.m_bClampOutput = _bClamp;
    return oIn;
  }
};

static_assert(sizeof(SInterpolationInput) == 16u, "SInterpolationInput must be 16 bytes.");
static_assert(alignof(SInterpolationInput) == 16u, "SInterpolationInput must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SInterpolationInput>, "SInterpolationInput must be trivially copyable.");

// Evaluates the selected EInterpolationMode across _roChunk into _pfOutT[0 .. _roChunk.m_uCount - 1].
void EvaluateInterpolationInputChunk(
    const SInterpolationInput& _roInput,
    const SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutT) noexcept;

// Channel write operation for generic sampler modules.
enum class EChannelWriteOp : uint8_t
{
  Set = 0u,
  Add = 1u,
  Multiply = 2u
};

// Target channel binding (1..4 decomposed scalar ChannelIds).
struct STargetChannelBinding
{
  ChannelId m_auChannels[4]{kInvalidChannelId, kInvalidChannelId, kInvalidChannelId, kInvalidChannelId};
  uint8_t m_uComponentCount = 0u;
  EChannelWriteOp m_eWriteOp = EChannelWriteOp::Set;
  uint8_t m_auPad[2]{};

  [[nodiscard]] static constexpr STargetChannelBinding MakeScalar(
      ChannelId _uCh,
      EChannelWriteOp _eOp = EChannelWriteOp::Set) noexcept
  {
    STargetChannelBinding oTarget{};
    oTarget.m_auChannels[0u] = _uCh;
    oTarget.m_uComponentCount = 1u;
    oTarget.m_eWriteOp = _eOp;
    return oTarget;
  }

  [[nodiscard]] static constexpr STargetChannelBinding MakeScalar(
      EBuiltInChannel _eCh,
      EChannelWriteOp _eOp = EChannelWriteOp::Set) noexcept
  {
    return MakeScalar(ToChannelId(_eCh), _eOp);
  }

  [[nodiscard]] static constexpr STargetChannelBinding MakeVec3(
      ChannelId _uX,
      ChannelId _uY,
      ChannelId _uZ,
      EChannelWriteOp _eOp = EChannelWriteOp::Set) noexcept
  {
    STargetChannelBinding oTarget{};
    oTarget.m_auChannels[0u] = _uX;
    oTarget.m_auChannels[1u] = _uY;
    oTarget.m_auChannels[2u] = _uZ;
    oTarget.m_uComponentCount = 3u;
    oTarget.m_eWriteOp = _eOp;
    return oTarget;
  }

  [[nodiscard]] static constexpr STargetChannelBinding MakeVec4(
      ChannelId _uX,
      ChannelId _uY,
      ChannelId _uZ,
      ChannelId _uW,
      EChannelWriteOp _eOp = EChannelWriteOp::Set) noexcept
  {
    STargetChannelBinding oTarget{};
    oTarget.m_auChannels[0u] = _uX;
    oTarget.m_auChannels[1u] = _uY;
    oTarget.m_auChannels[2u] = _uZ;
    oTarget.m_auChannels[3u] = _uW;
    oTarget.m_uComponentCount = 4u;
    oTarget.m_eWriteOp = _eOp;
    return oTarget;
  }
};

static_assert(sizeof(STargetChannelBinding) == 12u, "STargetChannelBinding must be 12 bytes.");
static_assert(std::is_trivially_copyable_v<STargetChannelBinding>, "STargetChannelBinding must be trivially copyable.");

// -----------------------------------------------------------------------------
// Stateless Deterministic Math & Noise Utilities (Thread-Safe, Zero Global State)
// -----------------------------------------------------------------------------

enum class EEasingMode : uint8_t
{
  Linear = 0u,
  SmoothStep = 1u,
  EaseIn = 2u,
  EaseOut = 3u
};

enum class EOscillatorWaveform : uint8_t
{
  Sin = 0u,
  Triangle = 1u,
  Sawtooth = 2u
};

// Evaluates easing on _fT (NaN-safe clamped to [0, 1]).
[[nodiscard]] float EvaluateEasing(float _fT, EEasingMode _eEasing) noexcept;

// Evaluates stateless deterministic 1D Simplex Noise in [-1, 1].
[[nodiscard]] float SimplexNoise1D(float _fX, uint32_t _uSeed = 0u) noexcept;

// Evaluates stateless deterministic 3D Simplex Noise in [-1, 1].
[[nodiscard]] float SimplexNoise3D(float _fX, float _fY, float _fZ, uint32_t _uSeed = 0u) noexcept;

// Evaluates real divergence-free 3D Curl Noise via central finite differences of 3 independent
// 3D Simplex Noise potential fields. _fEpsilon is safely clamped >= 1e-4f.
[[nodiscard]] core::math::Vec3 CurlNoise3D(
    const core::math::Vec3& _rv3Pos,
    float _fEpsilon = 0.01f,
    uint32_t _uSeed = 0u) noexcept;

// Anti-bleeding clamped UV cell rectangle inside a flipbook texture atlas.
struct SFlipbookCellUv
{
  float m_fU0 = 0.0f;
  float m_fV0 = 0.0f;
  float m_fU1 = 1.0f;
  float m_fV1 = 1.0f;
};

struct SFlipbookSample
{
  uint32_t m_uFrame0 = 0u;
  uint32_t m_uFrame1 = 0u;
  float m_fBlend = 0.0f;
  SFlipbookCellUv m_oUv0{};
  SFlipbookCellUv m_oUv1{};
};

// Computes clamped UV bounds for a single flipbook cell with anti-bleeding half-texel inset.
[[nodiscard]] SFlipbookCellUv ComputeFlipbookCellUv(
    uint32_t _uFrameIndex,
    uint32_t _uColumns,
    uint32_t _uRows,
    float _fHalfTexelInsetU = 0.0f,
    float _fHalfTexelInsetV = 0.0f) noexcept;

// Evaluates flipbook frame0, frame1, blend factor, and clamped per-cell UVs.
[[nodiscard]] SFlipbookSample EvaluateFlipbookSample(
    float _fNormalizedT,
    uint32_t _uColumns,
    uint32_t _uRows,
    uint32_t _uFrameCount,
    uint32_t _uStartFrame,
    float _fCycles,
    bool _bLoop,
    bool _bFrameBlending,
    float _fHalfTexelInsetU = 0.0f,
    float _fHalfTexelInsetV = 0.0f) noexcept;

// -----------------------------------------------------------------------------
// 1. Generation DataSamplers (Constant, UniformRandom, GaussianRandom, WeightedChoice, ParticleHash)
// -----------------------------------------------------------------------------

// Box-Muller Gaussian random sampler (guards u1 >= 1e-7f to prevent log(0) / NaN).
struct alignas(16) SGaussianRandomSamplerDesc
{
  float m_fMean = 0.0f;
  float m_fStdDev = 1.0f;
  float m_fMinClamp = -1.0e6f;
  float m_fMaxClamp = 1.0e6f;
  bool m_bClamp = false;
  uint8_t m_auPad[15]{};
};

static_assert(alignof(SGaussianRandomSamplerDesc) == 16u, "SGaussianRandomSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SGaussianRandomSamplerDesc>, "SGaussianRandomSamplerDesc must be POD.");

// Fixed-capacity weighted discrete choice sampler (up to 8 choices, zero heap).
struct alignas(16) SWeightedChoiceSamplerDesc
{
  static constexpr uint32_t kMaxChoices = 8u;

  float m_afValues[kMaxChoices]{};
  float m_afWeights[kMaxChoices]{};
  uint32_t m_uCount = 0u;
  uint32_t m_uSalt = 0u;
  bool m_bUseParticleHash = false;
  uint8_t m_auPad[7]{};
};

static_assert(alignof(SWeightedChoiceSamplerDesc) == 16u, "SWeightedChoiceSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SWeightedChoiceSamplerDesc>, "SWeightedChoiceSamplerDesc must be POD.");

// Stateless deterministic hash sampler keyed by monotonic Particle.ParticleID.
struct alignas(16) SParticleHashSamplerDesc
{
  float m_fMin = 0.0f;
  float m_fMax = 1.0f;
  uint32_t m_uSalt = 0u;
  uint32_t m_uPad = 0u;
};

static_assert(alignof(SParticleHashSamplerDesc) == 16u, "SParticleHashSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SParticleHashSamplerDesc>, "SParticleHashSamplerDesc must be POD.");

// -----------------------------------------------------------------------------
// 2. Curves & Remap DataSamplers (Linear + Easing, CurveLUT, ColorGradientLUT HDR, Remap)
// -----------------------------------------------------------------------------

struct alignas(16) SLinearSamplerDesc
{
  SInterpolationInput m_oInput{};
  float m_fStart = 0.0f;
  float m_fEnd = 1.0f;
  EEasingMode m_eEasing = EEasingMode::Linear;
  uint8_t m_auPad[7]{};
};

static_assert(alignof(SLinearSamplerDesc) == 16u, "SLinearSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SLinearSamplerDesc>, "SLinearSamplerDesc must be POD.");

struct alignas(16) SCurveLutSamplerDesc
{
  SInterpolationInput m_oInput{};
  const CCurveLut* m_pLut = nullptr;
  uint32_t m_uLutIndex = CParticleSystemAsset::kInvalidLutIndex;
  float m_fScale = 1.0f;
  float m_fBias = 0.0f;
  uint32_t m_uPad = 0u;
};

static_assert(alignof(SCurveLutSamplerDesc) == 16u, "SCurveLutSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SCurveLutSamplerDesc>, "SCurveLutSamplerDesc must be POD.");

struct alignas(16) SColorGradientLutSamplerDesc
{
  SInterpolationInput m_oInput{};
  const CColorGradientLut* m_pLut = nullptr;
  uint32_t m_uLutIndex = CParticleSystemAsset::kInvalidLutIndex;
  float m_fIntensityScale = 1.0f;
  uint32_t m_auPad[2]{};
};

static_assert(alignof(SColorGradientLutSamplerDesc) == 16u, "SColorGradientLutSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SColorGradientLutSamplerDesc>, "SColorGradientLutSamplerDesc must be POD.");

struct alignas(16) SRemapSamplerDesc
{
  SInterpolationInput m_oInput{};
  float m_fInMin = 0.0f;
  float m_fInMax = 1.0f;
  float m_fOutMin = 0.0f;
  float m_fOutMax = 1.0f;
  bool m_bClamp = true;
  uint8_t m_auPad[15]{};
};

static_assert(alignof(SRemapSamplerDesc) == 16u, "SRemapSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SRemapSamplerDesc>, "SRemapSamplerDesc must be POD.");

// -----------------------------------------------------------------------------
// 3. Noise & Organic Motion DataSamplers (CurlNoise3D, SimplexNoise 1D/3D, Oscillator)
// -----------------------------------------------------------------------------

struct alignas(16) SSimplexNoise1DSamplerDesc
{
  SInterpolationInput m_oInput{};
  float m_fFrequency = 1.0f;
  float m_fAmplitude = 1.0f;
  float m_fPhase = 0.0f;
  float m_fBias = 0.0f;
  uint32_t m_uSeed = 0u;
  uint32_t m_auPad[3]{};
};

static_assert(alignof(SSimplexNoise1DSamplerDesc) == 16u, "SSimplexNoise1DSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SSimplexNoise1DSamplerDesc>, "SSimplexNoise1DSamplerDesc must be POD.");

struct alignas(16) SSimplexNoise3DSamplerDesc
{
  core::math::Vec3 m_v3Offset = core::math::Vec3::Zero();
  float m_fFrequency = 1.0f;
  core::math::Vec3 m_v3ScrollVelocity = core::math::Vec3::Zero();
  float m_fAmplitude = 1.0f;
  float m_fBias = 0.0f;
  uint32_t m_uSeed = 0u;
  bool m_bUseSystemAge = true;
  uint8_t m_auPad[7]{};
};

static_assert(alignof(SSimplexNoise3DSamplerDesc) == 16u, "SSimplexNoise3DSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SSimplexNoise3DSamplerDesc>, "SSimplexNoise3DSamplerDesc must be POD.");

struct alignas(16) SCurlNoise3DSamplerDesc
{
  core::math::Vec3 m_v3Offset = core::math::Vec3::Zero();
  float m_fFrequency = 1.0f;
  core::math::Vec3 m_v3ScrollVelocity = core::math::Vec3::Zero();
  float m_fStrength = 1.0f;
  float m_fEpsilon = 0.01f;
  uint32_t m_uSeed = 0u;
  ESimulationSpace m_eForceSpace = ESimulationSpace::World;
  bool m_bUseSystemAge = true;
  uint8_t m_auPad[6]{};
};

static_assert(alignof(SCurlNoise3DSamplerDesc) == 16u, "SCurlNoise3DSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SCurlNoise3DSamplerDesc>, "SCurlNoise3DSamplerDesc must be POD.");

struct alignas(16) SOscillatorSamplerDesc
{
  SInterpolationInput m_oInput{};
  float m_fFrequency = 1.0f;
  float m_fAmplitude = 1.0f;
  float m_fPhase = 0.0f;
  float m_fBias = 0.0f;
  EOscillatorWaveform m_eWaveform = EOscillatorWaveform::Sin;
  uint8_t m_auPad[15]{};
};

static_assert(alignof(SOscillatorSamplerDesc) == 16u, "SOscillatorSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SOscillatorSamplerDesc>, "SOscillatorSamplerDesc must be POD.");

// -----------------------------------------------------------------------------
// 4. Textures & External DataSamplers (Flipbook, RandomSubUV, BlackboardParam)
// -----------------------------------------------------------------------------

struct alignas(16) SFlipbookSamplerDesc
{
  SInterpolationInput m_oInput{};
  uint32_t m_uColumns = 1u;
  uint32_t m_uRows = 1u;
  uint32_t m_uFrameCount = 1u;
  uint32_t m_uStartFrame = 0u;
  float m_fCycles = 1.0f;
  float m_fHalfTexelInsetU = 0.0f;
  float m_fHalfTexelInsetV = 0.0f;
  bool m_bLoop = false;
  bool m_bFrameBlending = true;
  uint8_t m_auPad[2]{};
};

static_assert(alignof(SFlipbookSamplerDesc) == 16u, "SFlipbookSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SFlipbookSamplerDesc>, "SFlipbookSamplerDesc must be POD.");

struct alignas(16) SRandomSubUvSamplerDesc
{
  uint32_t m_uColumns = 1u;
  uint32_t m_uRows = 1u;
  uint32_t m_uFrameCount = 1u;
  uint32_t m_uStartFrame = 0u;
  uint32_t m_uSalt = 0u;
  uint32_t m_auPad[3]{};
};

static_assert(alignof(SRandomSubUvSamplerDesc) == 16u, "SRandomSubUvSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SRandomSubUvSamplerDesc>, "SRandomSubUvSamplerDesc must be POD.");

struct alignas(16) SBlackboardParamSamplerDesc
{
  core::math::Vec4 m_v4Fallback = core::math::Vec4::Zero();
  ParamId m_uParamId = kInvalidParamId;
  uint32_t m_auPad[3]{};
};

static_assert(alignof(SBlackboardParamSamplerDesc) == 16u, "SBlackboardParamSamplerDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SBlackboardParamSamplerDesc>, "SBlackboardParamSamplerDesc must be POD.");

// -----------------------------------------------------------------------------
// Chunked DataSampler Evaluation Functions (Plug into SSampler*Desc::MakeCustom)
// -----------------------------------------------------------------------------

void SampleGaussianRandomFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleWeightedChoiceFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleParticleHashFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleLinearFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleCurveLutFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleColorGradientLutVec4Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutR,
    float* _pfOutG,
    float* _pfOutB,
    float* _pfOutA) noexcept;

void SampleRemapFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleSimplexNoise1DFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleSimplexNoise3DFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleCurlNoise3DVec3Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept;

void SampleOscillatorFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleFlipbookFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleRandomSubUvFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleBlackboardFloatChunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutValues) noexcept;

void SampleBlackboardVec3Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ) noexcept;

void SampleBlackboardVec4Chunk(
    const void* _pPayload,
    SParticleSimContext& _roCtx,
    const SSpanChunk& _roChunk,
    float* _pfOutX,
    float* _pfOutY,
    float* _pfOutZ,
    float* _pfOutW) noexcept;

// -----------------------------------------------------------------------------
// 5. Kinematics, Forces & Orientation Modules (Local / World, Anti-NaN)
// -----------------------------------------------------------------------------

// Sets or adds to Particle.AngVelX/Y/Z.
struct alignas(16) SAngularVelocityModuleDesc
{
  SSamplerVec3Desc m_oAngularVelocity = SSamplerVec3Desc::MakeConstant(core::math::Vec3::Zero());
  bool m_bAdditive = false;
  uint8_t m_auPad[15]{};
};

static_assert(alignof(SAngularVelocityModuleDesc) == 16u, "SAngularVelocityModuleDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SAngularVelocityModuleDesc>, "SAngularVelocityModuleDesc must be POD.");

// Exponential angular velocity damping: angVel *= exp(-drag * dt) (never reverses angular velocity).
struct alignas(16) SUpdateAngularDragModuleDesc
{
  float m_fDrag = 0.0f;
  float m_fMinAngularSpeed = 0.0f;
  uint32_t m_auPad[2]{};
};

static_assert(alignof(SUpdateAngularDragModuleDesc) == 16u, "SUpdateAngularDragModuleDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SUpdateAngularDragModuleDesc>, "SUpdateAngularDragModuleDesc must be POD.");

// PointForce (Attractor when m_fStrength > 0, Repulsor when m_fStrength < 0) with attenuation & epsilon guard.
struct alignas(16) SUpdatePointForceModuleDesc
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  float m_fStrength = 10.0f;
  float m_fRadius = 0.0f;          // <= 0 means infinite range
  float m_fFalloffExponent = 2.0f; // 0 = constant, 1 = linear, 2 = inverse-square
  float m_fEpsilon = 0.05f;        // Clamped >= 1e-4f to prevent singularity at distance 0
  ESimulationSpace m_eForceSpace = ESimulationSpace::World;
  uint8_t m_auPad[3]{};
};

static_assert(alignof(SUpdatePointForceModuleDesc) == 16u, "SUpdatePointForceModuleDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SUpdatePointForceModuleDesc>, "SUpdatePointForceModuleDesc must be POD.");

// Vortex force around an axis with epsilon guard (supports Local/World space).
struct alignas(16) SUpdateVortexModuleDesc
{
  core::math::Vec3 m_v3Center = core::math::Vec3::Zero();
  float m_fTangentialStrength = 5.0f;
  core::math::Vec3 m_v3Axis = core::math::Vec3::Up();
  float m_fRadialPull = 0.0f;
  float m_fAxialForce = 0.0f;
  float m_fRadius = 0.0f;   // <= 0 means infinite range
  float m_fEpsilon = 0.05f; // Clamped >= 1e-4f to prevent division by zero at axis
  ESimulationSpace m_eForceSpace = ESimulationSpace::World;
  uint8_t m_auPad[3]{};
};

static_assert(alignof(SUpdateVortexModuleDesc) == 16u, "SUpdateVortexModuleDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SUpdateVortexModuleDesc>, "SUpdateVortexModuleDesc must be POD.");

// Aligns 3D quaternion (RotX/Y/Z/W) to face Particle.Vel with zero-velocity & collinear-up guards.
struct alignas(16) SUpdateRotationFacingVelocityModuleDesc
{
  core::math::Vec3 m_v3ReferenceUp = core::math::Vec3::Up();
  float m_fMinSpeed = 1.0e-4f;
  bool m_bAlignRoll2D = false;
  uint8_t m_auPad[15]{};
};

static_assert(alignof(SUpdateRotationFacingVelocityModuleDesc) == 16u,
              "SUpdateRotationFacingVelocityModuleDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SUpdateRotationFacingVelocityModuleDesc>,
              "SUpdateRotationFacingVelocityModuleDesc must be POD.");

// Stretches particle Size along m_uStretchAxis proportional to velocity magnitude (clamped [min, max]).
struct alignas(16) SUpdateStretchByVelocityModuleDesc
{
  core::math::Vec3 m_v3BaseSize = core::math::Vec3::One();
  float m_fVelocityScale = 0.1f;
  float m_fMinStretch = 1.0f;
  float m_fMaxStretch = 5.0f;
  uint8_t m_uStretchAxis = 1u; // 0 = X, 1 = Y, 2 = Z
  uint8_t m_auPad[7]{};
};

static_assert(alignof(SUpdateStretchByVelocityModuleDesc) == 16u,
              "SUpdateStretchByVelocityModuleDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SUpdateStretchByVelocityModuleDesc>,
              "SUpdateStretchByVelocityModuleDesc must be POD.");

// Accumulates 3D Curl Noise force into Particle.AccX/Y/Z (or writes to custom target Vec3 channel).
struct alignas(16) SUpdateCurlNoise3DModuleDesc
{
  SCurlNoise3DSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget = STargetChannelBinding::MakeVec3(
      ToChannelId(EBuiltInChannel::AccX),
      ToChannelId(EBuiltInChannel::AccY),
      ToChannelId(EBuiltInChannel::AccZ),
      EChannelWriteOp::Add);
  uint32_t m_uPad = 0u;
};

static_assert(alignof(SUpdateCurlNoise3DModuleDesc) == 16u, "SUpdateCurlNoise3DModuleDesc must be 16B aligned.");
static_assert(std::is_trivially_copyable_v<SUpdateCurlNoise3DModuleDesc>, "SUpdateCurlNoise3DModuleDesc must be POD.");

// -----------------------------------------------------------------------------
// Self-Contained Channel-Writing Sampler Module Descriptors (Zero Nested Pointers)
// -----------------------------------------------------------------------------

struct alignas(16) SConstantChannelModuleDesc
{
  core::math::Vec4 m_v4Value = core::math::Vec4::Zero();
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SUniformRandomChannelModuleDesc
{
  core::math::Vec4 m_v4Min = core::math::Vec4::Zero();
  core::math::Vec4 m_v4Max = core::math::Vec4::One();
  STargetChannelBinding m_oTarget{};
  bool m_bUniformComponents = false;
  uint8_t m_auPad[3]{};
};

struct alignas(16) SGaussianRandomChannelModuleDesc
{
  SGaussianRandomSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SWeightedChoiceChannelModuleDesc
{
  SWeightedChoiceSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SParticleHashChannelModuleDesc
{
  SParticleHashSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SLinearChannelModuleDesc
{
  SLinearSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SCurveLutChannelModuleDesc
{
  SCurveLutSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SColorGradientLutChannelModuleDesc
{
  SColorGradientLutSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget = STargetChannelBinding::MakeVec4(
      ToChannelId(EBuiltInChannel::ColorR),
      ToChannelId(EBuiltInChannel::ColorG),
      ToChannelId(EBuiltInChannel::ColorB),
      ToChannelId(EBuiltInChannel::ColorA),
      EChannelWriteOp::Set);
  uint32_t m_uPad = 0u;
};

struct alignas(16) SRemapChannelModuleDesc
{
  SRemapSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SSimplexNoise1DChannelModuleDesc
{
  SSimplexNoise1DSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SSimplexNoise3DChannelModuleDesc
{
  SSimplexNoise3DSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SOscillatorChannelModuleDesc
{
  SOscillatorSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

struct alignas(16) SFlipbookChannelModuleDesc
{
  SFlipbookSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget = STargetChannelBinding::MakeScalar(EBuiltInChannel::SubUvFrame);
  uint32_t m_uPad = 0u;
};

struct alignas(16) SRandomSubUvChannelModuleDesc
{
  SRandomSubUvSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget = STargetChannelBinding::MakeScalar(EBuiltInChannel::SubUvFrame);
  uint32_t m_uPad = 0u;
};

struct alignas(16) SBlackboardParamChannelModuleDesc
{
  SBlackboardParamSamplerDesc m_oSampler{};
  STargetChannelBinding m_oTarget{};
  uint32_t m_uPad = 0u;
};

// -----------------------------------------------------------------------------
// Unified ParticleModuleExecuteFn Entry Points & Binding Factories
// -----------------------------------------------------------------------------

void ExecuteAngularVelocity(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteUpdateAngularDrag(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteUpdatePointForce(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteUpdateVortex(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteUpdateRotationFacingVelocity(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteUpdateStretchByVelocity(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteUpdateCurlNoise3D(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;

void ExecuteConstantChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteUniformRandomChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteGaussianRandomChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteWeightedChoiceChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteParticleHashChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteLinearChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteCurveLutChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteColorGradientLutChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteRemapChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteSimplexNoise1DChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteSimplexNoise3DChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteOscillatorChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteFlipbookChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteRandomSubUvChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;
void ExecuteBlackboardParamChannel(const void* _pPayload, SParticleSimContext& _roCtx, const SSpanChunk& _roChunk) noexcept;

[[nodiscard]] inline SParticleModuleBinding MakeAngularVelocityBinding(const SAngularVelocityModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteAngularVelocity, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeUpdateAngularDragBinding(const SUpdateAngularDragModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdateAngularDrag, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeUpdatePointForceBinding(const SUpdatePointForceModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdatePointForce, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeUpdateVortexBinding(const SUpdateVortexModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdateVortex, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeUpdateRotationFacingVelocityBinding(const SUpdateRotationFacingVelocityModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdateRotationFacingVelocity, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeUpdateStretchByVelocityBinding(const SUpdateStretchByVelocityModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdateStretchByVelocity, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeUpdateCurlNoise3DBinding(const SUpdateCurlNoise3DModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUpdateCurlNoise3D, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeConstantChannelBinding(const SConstantChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteConstantChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeUniformRandomChannelBinding(const SUniformRandomChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteUniformRandomChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeGaussianRandomChannelBinding(const SGaussianRandomChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteGaussianRandomChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeWeightedChoiceChannelBinding(const SWeightedChoiceChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteWeightedChoiceChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeParticleHashChannelBinding(const SParticleHashChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteParticleHashChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeLinearChannelBinding(const SLinearChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteLinearChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeCurveLutChannelBinding(const SCurveLutChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteCurveLutChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeColorGradientLutChannelBinding(const SColorGradientLutChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteColorGradientLutChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeRemapChannelBinding(const SRemapChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteRemapChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeSimplexNoise1DChannelBinding(const SSimplexNoise1DChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteSimplexNoise1DChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeSimplexNoise3DChannelBinding(const SSimplexNoise3DChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteSimplexNoise3DChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeOscillatorChannelBinding(const SOscillatorChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteOscillatorChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeFlipbookChannelBinding(const SFlipbookChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteFlipbookChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeRandomSubUvChannelBinding(const SRandomSubUvChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteRandomSubUvChannel, _pDesc};
}
[[nodiscard]] inline SParticleModuleBinding MakeBlackboardParamChannelBinding(const SBlackboardParamChannelModuleDesc* _pDesc) noexcept
{
  return SParticleModuleBinding{&ExecuteBlackboardParamChannel, _pDesc};
}

// -----------------------------------------------------------------------------
// Cold-Path Declarative Module Binding Helpers (Invoked by BindDeclarativeModules)
// -----------------------------------------------------------------------------

namespace detail
{

[[nodiscard]] size_t EstimateSamplerModulePayloadBytes(const SPsyModuleDesc& _roMod) noexcept;

// Compiles a recognized F6-02b declarative module into _roAsset's payload arena and appends
// the resulting binding to _roSet's Initializers or Updaters according to _roMod.m_eStage.
// Sets _rbOutRecognized = true if _roMod.m_sType matched an F6-02b module.
[[nodiscard]] bool BindSamplerModule(
    CParticleSystemAsset& _roAsset,
    SParticleSetAssetDesc& _roSet,
    const SPsyModuleDesc& _roMod,
    bool& _rbOutRecognized) noexcept;

} // namespace detail

} // namespace psy
