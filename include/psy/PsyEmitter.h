#pragma once

#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/Pcg32.h"
#include "psy/PsyTypes.h"

#include <cstdint>
#include <type_traits>

namespace psy
{

// -----------------------------------------------------------------------------
// Emitter Shape & Parent Transform Policies (PLAN_PSY.md §4.1)
// -----------------------------------------------------------------------------

// Geometric emission volumes in Right-Handed Y-Up emitter-local space.
// - Point:  origin + m_v3LocalOffset.
// - Sphere: centered at m_v3LocalOffset, radius m_fRadius (uniform volume uses cube root u^(1/3)).
// - Box:    centered at m_v3LocalOffset, half-extents m_v3BoxHalfExtents.
// - Cone:   apex/base disk along +Y (base at Y=0 with radius m_fRadius, length m_fConeLength,
//           half-angle m_fConeAngleRad in [0, pi/2]); uniform disk cross-section uses sqrt(u).
// - Ring:   XZ plane centered at m_v3LocalOffset (normal +Y), outer radius m_fRadius,
//           inner radius m_fInnerRadius; uniform annulus uses sqrt(lerp(rIn^2, rOut^2, u)).
enum class EEmitterShapeType : uint8_t
{
  Point = 0u,
  Sphere = 1u,
  Box = 2u,
  Cone = 3u,
  Ring = 4u
};

// Controls how the parent Transform's non-uniform/uniform scale propagates to emitted particles.
enum class EParentScalePolicy : uint8_t
{
  // Ignores parent scale completely (applies translation + orthonormal rotation only).
  None = 0u,

  // Scales emitter shape position and m_v3LocalOffset only; particle Size and Vel stay unscaled.
  ShapeOnly = 1u,

  // Scales emitter shape position/offset AND multiplies particle SizeX/Y/Z by parent scale.
  ShapeAndSize = 2u,

  // Scales emitter shape position/offset, particle SizeX/Y/Z, AND local/shape initial velocity.
  All = 3u
};

// Emitter shape authoring descriptor (48 bytes, 16B-aligned, trivially copyable POD).
//
// Surface distribution parameter m_fSurfaceRatio in [0.0f, 1.0f]:
// - 0.0f: true uniform volume distribution (cube-root radial sampling in Sphere, square-root
//         radial sampling in Ring/Cone cross-sections, uniform interior in Box).
// - 1.0f: strictly on the boundary/surface/shell/perimeter of the shape.
// - (0.0f, 1.0f): interpolates the inner exclusion ratio smoothly toward the surface.
struct alignas(16) SEmitterShapeDesc
{
  core::math::Vec3 m_v3BoxHalfExtents = core::math::Vec3(0.5f, 0.5f, 0.5f);
  float m_fRadius = 1.0f;
  core::math::Vec3 m_v3LocalOffset = core::math::Vec3::Zero();
  float m_fInnerRadius = 0.0f;
  float m_fSurfaceRatio = 0.0f;
  float m_fConeAngleRad = 0.43633231f; // ~25 deg half-angle
  float m_fConeLength = 1.0f;
  EEmitterShapeType m_eType = EEmitterShapeType::Point;
  uint8_t m_auPad[3]{};
};

static_assert(sizeof(SEmitterShapeDesc) == 48u, "SEmitterShapeDesc must be 48 bytes.");
static_assert(alignof(SEmitterShapeDesc) == 16u, "SEmitterShapeDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SEmitterShapeDesc>, "SEmitterShapeDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SEmitterShapeDesc>, "SEmitterShapeDesc must be trivially destructible.");

// Output of SampleEmitterShape (32 bytes, 16B-aligned, trivially copyable POD).
struct alignas(16) SEmitterShapeSample
{
  core::math::Vec3 m_v3LocalPosition = core::math::Vec3::Zero();
  float m_fPad0 = 0.0f;
  core::math::Vec3 m_v3LocalDirection = core::math::Vec3::UnitY();
  float m_fPad1 = 0.0f;
};

static_assert(sizeof(SEmitterShapeSample) == 32u, "SEmitterShapeSample must be 32 bytes.");
static_assert(alignof(SEmitterShapeSample) == 16u, "SEmitterShapeSample must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SEmitterShapeSample>, "SEmitterShapeSample must be trivially copyable.");

// -----------------------------------------------------------------------------
// Scheduled Bursts & Emitter Descriptor (Zero Heap Allocations)
// -----------------------------------------------------------------------------

// Time/cycle scheduled emission burst (16 bytes, trivially copyable POD).
// Runtime cycle progress lives in SParticleSetRuntimeState::m_oBurstState (0 per-frame allocations).
struct SPsyBurstDesc
{
  float m_fTime = 0.0f;      // First burst trigger time in set-local seconds (>= 0.0f).
  uint32_t m_uCount = 0u;    // Number of particles emitted per triggered cycle.
  uint32_t m_uCycles = 1u;   // Total cycles per set loop (0 = infinite while emitting; 1 = one-shot).
  float m_fInterval = 0.0f;  // Delay in seconds between consecutive cycles when m_uCycles != 1 (>= 0.0f).
};

static_assert(sizeof(SPsyBurstDesc) == 16u, "SPsyBurstDesc must be 16 bytes.");
static_assert(std::is_trivially_copyable_v<SPsyBurstDesc>, "SPsyBurstDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SPsyBurstDesc>, "SPsyBurstDesc must be trivially destructible.");

// Complete ParticleModule:Emitter descriptor (16B-aligned, trivially copyable POD, zero heap).
//
// Execution semantics inside Step 2 (ExecutePsyEmitter):
// 1. Continuous spawn rate (m_fSpawnRate * Set.SpawnRateScale * dt) accumulates into
//    SEmissionContext::m_rfSpawnAccumulator (persisted per set, reset on Restart/Kill).
// 2. Scheduled bursts (m_aoBursts[0 .. m_uBurstCount - 1]) evaluate against [prevSetAge, currSetAge]
//    using SEmissionContext::m_pBurstState with zero heap allocations.
// 3. Spawns via SEmissionContext::EmitBatchImmediate (which handles both OverwriteAndPop and
//    RingBufferFIFO wrap-around of 1 or 2 newborn spans and runs Step 3 Initializers).
// 4. For each newborn across the 1–2 spawned spans:
//    - Samples m_oShape deterministically with the set's CPcg32 PRNG.
//    - When m_bSubStepping is enabled on continuous spawns (N particles), interpolates
//      T(alpha_k) = InterpolateTransform(prev, curr, alpha_k) with alpha_k = (k + 0.5) / N
//      and stamps coherent fractional initial age Age = (1 - alpha_k) * dt (compatible with Step 4,
//      which only adds full dt to pre-existing particles).
//    - Applies m_eParentScalePolicy (None / ShapeOnly / ShapeAndSize / All) and transforms position
//      and velocity according to SEmissionContext::m_eEffectiveSimSpace (Local vs World).
//    - Adds m_fShapeSpeed along sampled shape direction and m_fInheritVelocityFactor * emitterVelocity
//      computed from (currOrigin - prevOrigin) / dt (guarded by dt > kMinSafeParticleLifetime, and
//      strictly zero on frame 0, teleport, or Restart where prevTransform == currTransform).
struct alignas(16) SPsyEmitterDesc
{
  SEmitterShapeDesc m_oShape{};
  SPsyBurstDesc m_aoBursts[kMaxBurstsPerEmitter]{};
  uint32_t m_uBurstCount = 0u;
  float m_fSpawnRate = 0.0f;
  float m_fShapeSpeed = 0.0f;
  float m_fInheritVelocityFactor = 0.0f;
  EParentScalePolicy m_eParentScalePolicy = EParentScalePolicy::None;
  bool m_bSubStepping = false;
  bool m_bSubStepBursts = false;
  uint8_t m_uPad = 0u;

  bool AddBurst(const SPsyBurstDesc& _roBurst) noexcept
  {
    if (m_uBurstCount >= kMaxBurstsPerEmitter)
    {
      return false;
    }
    m_aoBursts[m_uBurstCount++] = _roBurst;
    return true;
  }
};

static_assert(alignof(SPsyEmitterDesc) == 16u, "SPsyEmitterDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyEmitterDesc>, "SPsyEmitterDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SPsyEmitterDesc>, "SPsyEmitterDesc must be trivially destructible.");

// -----------------------------------------------------------------------------
// Pure Deterministic Shape, Transform & Burst Helpers (Noexcept, Zero Heap)
// -----------------------------------------------------------------------------

// Deterministically samples a local-space position and outward unit direction from _roShape using _roRng.
[[nodiscard]] SEmitterShapeSample SampleEmitterShape(
    const SEmitterShapeDesc& _roShape,
    CPcg32& _roRng) noexcept;

// Extracts positive basis axis lengths (|col0|, |col1|, |col2|) from a column-major Mat4.
[[nodiscard]] core::math::Vec3 ExtractTransformScale(
    const core::math::Mat4& _rm4Transform) noexcept;

// Returns a column-major Mat4 with identical translation and orthonormal rotation basis (unit scale).
// Degenerate zero-scale axes fall back safely to the identity basis without NaNs.
[[nodiscard]] core::math::Mat4 RemoveTransformScale(
    const core::math::Mat4& _rm4Transform) noexcept;

// Smoothly interpolates translation (lerp), rotation (shortest-path slerp/nlerp), and scale (lerp)
// between _rm4Prev and _rm4Curr for _fAlpha clamped to [0.0f, 1.0f].
[[nodiscard]] core::math::Mat4 InterpolateTransform(
    const core::math::Mat4& _rm4Prev,
    const core::math::Mat4& _rm4Curr,
    float _fAlpha) noexcept;

// Computes emitter linear world velocity = (currOrigin - prevOrigin) / _fStepDt.
// Returns Vec3::Zero() when _fStepDt <= kMinSafeParticleLifetime or non-finite.
[[nodiscard]] core::math::Vec3 ComputeEmitterStepVelocity(
    const core::math::Mat4& _rm4Prev,
    const core::math::Mat4& _rm4Curr,
    float _fStepDt) noexcept;

// Evaluates all scheduled bursts over [_fPrevSetAge, _fCurrSetAge] and advances _roBurstState.
// Automatically resets _roBurstState when _uSetLoopCount differs from m_uLastObservedLoopCount.
// Returns total burst particle count to emit during the current step (0 heap allocations).
[[nodiscard]] uint32_t EvaluateScheduledBursts(
    const SPsyBurstDesc* _pBursts,
    uint32_t _uBurstCount,
    float _fPrevSetAge,
    float _fCurrSetAge,
    uint32_t _uSetLoopCount,
    SPsyBurstRuntimeState& _roBurstState) noexcept;

// -----------------------------------------------------------------------------
// ParticleEmitterFn Entry Point & Declarative Module Binding Utility
// -----------------------------------------------------------------------------

// ParticleEmitterFn compatible with SParticleEmitterBinding.
// Expects _pEmitterPayload to point to a valid SPsyEmitterDesc.
void ExecutePsyEmitter(
    const void* _pEmitterPayload,
    SEmissionContext& _roCtx) noexcept;

[[nodiscard]] inline SParticleEmitterBinding MakePsyEmitterBinding(
    const SPsyEmitterDesc* _pDesc) noexcept
{
  return SParticleEmitterBinding{&ExecutePsyEmitter, _pDesc};
}

// Compiles recognized declarative SPsyModuleDesc entries (Emitter, InitLifetime, InitColor,
// InitSize, InitVelocity, UpdateGravity, UpdateDrag, F6-02b DataSamplers, F6-02c Expression, and
// F6-03a Render stage "Sprite" / "RenderSprite" modules) across all sets of _roAsset into
// _roAsset's 16B-aligned compiled payload arena (single reservation, zero leaks, pointer-stable
// across CParticleSystemAsset moves) and binds m_vctEmitters / m_vctInitializers / m_vctUpdaters /
// m_vctRenderPackers. Unrecognized/future module types are safely skipped without error.
[[nodiscard]] bool BindDeclarativeModules(CParticleSystemAsset& _roAsset) noexcept;

} // namespace psy
