#pragma once

#include "assets/AssetTypes.h"
#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/PsyCutout.h"
#include "psy/PsyTypes.h"
#include "render/PbrTypes.h"
#include "render/Types.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <type_traits>

namespace psy
{

// -----------------------------------------------------------------------------
// PSY GPU Storage Buffer & Vertex-Pulling Constants (F6-03a, PLAN_PSY.md §5.1)
// -----------------------------------------------------------------------------

// Storage buffer binding slot for SGpuParticleRenderData[] across backends:
//   Vulkan (GLSL): layout(std430, set = 0, binding = 0) readonly buffer ParticleRenderBuffer
//   Metal  (MSL) : const device GpuParticleRenderData* pParticles [[buffer(1)]]
inline constexpr uint32_t kPsyParticleStorageSlot = 0u;

// Storage buffer binding slot for SGpuParticleCutout[] across backends (F6-03c):
//   Vulkan (GLSL): layout(std430, set = 0, binding = 1) readonly buffer ParticleCutoutBuffer
//   Metal  (MSL) : const device GpuParticleCutout* pCutouts [[buffer(2)]]
inline constexpr uint32_t kPsyCutoutStorageSlot = 1u;

// Default per-frame particle budget for CPsyRenderPass's persistently-mapped ring SSBO
// (65536 * 80 bytes = 5 MiB per frame-in-flight region).
inline constexpr uint32_t kPsyDefaultMaxParticlesPerFrame = 65536u;
inline constexpr uint32_t kPsyDefaultMaxBatchesPerFrame = 512u;

// Default and maximum pulled vertex counts per sprite (TriangleList topology, no vertex buffer):
// - 6u  : Standard quad (2 CCW triangles: {0, 1, 2, 0, 2, 3}).
// - 18u : Up to an 8-vertex convex polygon cutout fan ((8 - 2) * 3 = 18) for F6-03c.
inline constexpr uint32_t kPsyQuadIndexCount = 6u;
inline constexpr uint32_t kPsyMaxCutoutIndexCount = 18u;

// Fixed inline capacity for normalized virtual texture paths inside SPsySpriteRenderModuleDesc.
inline constexpr size_t kMaxPsyRenderTexturePathLength = 128u;

// Safe denominator floor for Reverse-Z depth linearization and soft-particle fade divisions.
inline constexpr float kPsyMinDepthLinearizeDenominator = 1e-7f;
inline constexpr float kPsyMinSoftFadeDistance = 1e-5f;
inline constexpr float kPsyDefaultLightingWrap = 0.5f;

// -----------------------------------------------------------------------------
// Billboard Modes, Procedural Shapes, Blend Modes & Per-Particle Render Flags
// -----------------------------------------------------------------------------

// Sprite billboard orientation mode (F6-03b, PLAN_PSY.md §5.2).
// Packed into bits [8..9] of SGpuParticleRenderData::m_uRenderFlags.
enum class EPsyBillboardMode : uint8_t
{
  CameraFacing = 0u,    // Classic camera-aligned billboard (default).
  VelocityAligned = 1u, // Y-axis aligned with particle velocity, X-axis perpendicular to view.
  WorldAligned = 2u,    // Fixed world-space plane defined by alignmentAxis normal (default +Y / XZ plane).
  Axial = 3u            // Rotates around a fixed world spin axis (default +Y) to face the camera.
};

// Fragment-shader procedural shape mask (F6-03b, PLAN_PSY.md §5.2).
// Packed into bits [10..12] of SGpuParticleRenderData::m_uRenderFlags.
// Composable with Bindless textures (multiplies final alpha).
enum class EPsyProceduralShape : uint8_t
{
  None = 0u,          // No procedural mask (pure texture * color).
  SoftCircle = 1u,    // Smooth antialiased radial disc (param0 = softness, param1 = outerRadius).
  Ring = 2u,          // Smooth antialiased ring (param0 = innerRadius, param1 = edgeSoftness).
  Spark4Point = 3u,   // 4-point star/flare with soft core (param0 = sharpness, param1 = coreRadius).
  NoiseDissolve = 4u  // Seeded fBM procedural noise + alpha erosion (param0 = threshold, param1 = noiseScale).
};

// Authoring blend/pass routing mode for RenderModule:Sprite (F6-03a).
// - Opaque & AlphaTest route to the Opaque Particle Pass:
//     DepthTest = GreaterOrEqual (Reverse-Z), DepthWrite = ON, Blend = Opaque.
// - AlphaBlend, Additive & PremultipliedAlpha route to the Transparent Particle Pass:
//     DepthTest = GreaterOrEqual (Reverse-Z), DepthWrite = OFF, Cull = None.
enum class EPsyBlendMode : uint8_t
{
  Opaque = 0u,
  AlphaTest = 1u,
  AlphaBlend = 2u,
  Additive = 3u,
  PremultipliedAlpha = 4u
};

[[nodiscard]] constexpr bool IsOpaquePsyBlendMode(EPsyBlendMode _eMode) noexcept
{
  return (_eMode == EPsyBlendMode::Opaque) || (_eMode == EPsyBlendMode::AlphaTest);
}

[[nodiscard]] constexpr bool IsTransparentPsyBlendMode(EPsyBlendMode _eMode) noexcept
{
  return !IsOpaquePsyBlendMode(_eMode);
}

[[nodiscard]] constexpr render::BlendMode ToRhiBlendMode(EPsyBlendMode _eMode) noexcept
{
  switch (_eMode)
  {
    case EPsyBlendMode::Opaque:
    case EPsyBlendMode::AlphaTest:
      return render::BlendMode::Opaque;
    case EPsyBlendMode::AlphaBlend:
      return render::BlendMode::Alpha;
    case EPsyBlendMode::Additive:
      return render::BlendMode::Additive;
    case EPsyBlendMode::PremultipliedAlpha:
      return render::BlendMode::PremultipliedAlpha;
  }
  return render::BlendMode::Alpha;
}

// Bitmask packed into SGpuParticleRenderData::m_uRenderFlags (shared 1:1 with GLSL & MSL).
// Bits [0..2] : EPsyBlendMode (0..4).
// Bit  3      : AlphaTest discard enabled (discard fragment when finalAlpha < alphaCutoff).
// Bit  4      : Soft-particle depth fade enabled (when softFadeDistance > 0 and depth texture is valid).
// Bit  5      : Premultiplied RGB output convention in fragment shader (rgb *= finalAlpha when needed).
// Bit  6      : Lit mode enabled (samples global F3-02 Light SSBO at slot 2 with wrap diffuse shading).
// Bit  7      : Flipbook UV clamping & frame blending enabled (half-texel UV clamp per atlas cell).
// Bits [8..9] : EPsyBillboardMode (0..3).
// Bits [10..12]: EPsyProceduralShape (0..4).
inline constexpr uint32_t kGpuParticleBlendModeMask = 0x7u;
inline constexpr uint32_t kGpuParticleFlagAlphaTest = 1u << 3u;
inline constexpr uint32_t kGpuParticleFlagSoftParticles = 1u << 4u;
inline constexpr uint32_t kGpuParticleFlagPremultipliedRgb = 1u << 5u;
inline constexpr uint32_t kGpuParticleFlagLit = 1u << 6u;
inline constexpr uint32_t kGpuParticleFlagFlipbookBlend = 1u << 7u;
inline constexpr uint32_t kGpuParticleBillboardShift = 8u;
inline constexpr uint32_t kGpuParticleBillboardMask = 0x3u << kGpuParticleBillboardShift;
inline constexpr uint32_t kGpuParticleProcShapeShift = 10u;
inline constexpr uint32_t kGpuParticleProcShapeMask = 0x7u << kGpuParticleProcShapeShift;

[[nodiscard]] constexpr uint32_t PackGpuParticleRenderFlags(
    EPsyBlendMode _eBlendMode,
    bool _bSoftParticles,
    bool _bLit = false,
    bool _bFlipbookBlend = false,
    EPsyBillboardMode _eBillboardMode = EPsyBillboardMode::CameraFacing,
    EPsyProceduralShape _eProceduralShape = EPsyProceduralShape::None) noexcept
{
  uint32_t uFlags = static_cast<uint32_t>(_eBlendMode) & kGpuParticleBlendModeMask;
  if (_eBlendMode == EPsyBlendMode::AlphaTest)
  {
    uFlags |= kGpuParticleFlagAlphaTest;
  }
  if (_bSoftParticles && IsTransparentPsyBlendMode(_eBlendMode))
  {
    uFlags |= kGpuParticleFlagSoftParticles;
  }
  if (_eBlendMode == EPsyBlendMode::PremultipliedAlpha)
  {
    uFlags |= kGpuParticleFlagPremultipliedRgb;
  }
  if (_bLit)
  {
    uFlags |= kGpuParticleFlagLit;
  }
  if (_bFlipbookBlend)
  {
    uFlags |= kGpuParticleFlagFlipbookBlend;
  }
  uFlags |= (static_cast<uint32_t>(_eBillboardMode) & 0x3u) << kGpuParticleBillboardShift;
  uFlags |= (static_cast<uint32_t>(_eProceduralShape) & 0x7u) << kGpuParticleProcShapeShift;
  return uFlags;
}

[[nodiscard]] constexpr EPsyBillboardMode UnpackGpuParticleBillboardMode(uint32_t _uFlags) noexcept
{
  return static_cast<EPsyBillboardMode>((_uFlags & kGpuParticleBillboardMask) >> kGpuParticleBillboardShift);
}

[[nodiscard]] constexpr EPsyProceduralShape UnpackGpuParticleProceduralShape(uint32_t _uFlags) noexcept
{
  const uint32_t uShape = (_uFlags & kGpuParticleProcShapeMask) >> kGpuParticleProcShapeShift;
  return (uShape <= static_cast<uint32_t>(EPsyProceduralShape::NoiseDissolve))
             ? static_cast<EPsyProceduralShape>(uShape)
             : EPsyProceduralShape::None;
}

// Intra-set particle transparency sorting policy (F6-03c, PLAN_PSY.md §5.3).
// - Auto        : Sorts back-to-front for AlphaBlend & PremultipliedAlpha; skips Opaque, AlphaTest & Additive.
// - None        : Skips intra-set sorting (fastest path when order does not matter).
// - BackToFront : Forces back-to-front intra-set sorting for any transparent blend mode (including Additive).
enum class EPsySortMode : uint8_t
{
  Auto = 0u,
  None = 1u,
  BackToFront = 2u
};

[[nodiscard]] constexpr bool ShouldSortPsyParticles(
    EPsyBlendMode _eBlendMode,
    EPsySortMode _eSortMode) noexcept
{
  if (IsOpaquePsyBlendMode(_eBlendMode) || (_eSortMode == EPsySortMode::None))
  {
    return false;
  }
  if (_eSortMode == EPsySortMode::BackToFront)
  {
    return true;
  }
  // EPsySortMode::Auto: Additive is commutative (A + B == B + A), so skip intra-set sorting by default.
  return (_eBlendMode == EPsyBlendMode::AlphaBlend) ||
         (_eBlendMode == EPsyBlendMode::PremultipliedAlpha);
}

// Pre-allocated scratch element for zero-allocation intra-set sorting without mutating ChannelStore SoA.
struct SPsySortKey
{
  float m_fDistSq = 0.0f;
  uint32_t m_uSlotIndex = 0u;
};

static_assert(sizeof(SPsySortKey) == 8u, "SPsySortKey must be 8 bytes.");
static_assert(std::is_trivially_copyable_v<SPsySortKey>, "SPsySortKey must be trivially copyable.");

// Encodes lighting wrap factor in [0.0f, 1.0f] into the low 16 bits of m_uAuxData0 (1..65535; 0 = default 0.5f).
[[nodiscard]] inline uint32_t PackPsyLightingWrapAux(float _fWrap) noexcept
{
  const float fClamped = std::isfinite(_fWrap) ? std::clamp(_fWrap, 0.0f, 1.0f) : kPsyDefaultLightingWrap;
  return 1u + static_cast<uint32_t>(fClamped * 65534.0f + 0.5f);
}

[[nodiscard]] inline float UnpackPsyLightingWrapAux(uint32_t _uAuxData0) noexcept
{
  const uint32_t uEncoded = _uAuxData0 & 0xFFFFu;
  if (uEncoded == 0u)
  {
    return kPsyDefaultLightingWrap;
  }
  return static_cast<float>(uEncoded - 1u) / 65534.0f;
}

// Packs Lit wrap diffuse (low 16 bits) and Cutout table index (high 16 bits) into m_uAuxData0.
[[nodiscard]] inline uint32_t PackPsyAuxData0(
    bool _bLit,
    float _fLightingWrap,
    uint16_t _uCutoutIndex) noexcept
{
  const uint32_t uLow = _bLit ? (PackPsyLightingWrapAux(_fLightingWrap) & 0xFFFFu) : 0u;
  return uLow | (static_cast<uint32_t>(_uCutoutIndex) << 16u);
}

[[nodiscard]] constexpr uint16_t UnpackPsyCutoutIndexAux(uint32_t _uAuxData0) noexcept
{
  return static_cast<uint16_t>((_uAuxData0 >> 16u) & 0xFFFFu);
}

// GPU cutout polygon table entry uploaded to kPsyCutoutStorageSlot (slot 1, 80 bytes = 5 x 16B blocks).
// Strict 16-byte Vec4 blocks guarantee identical std430 (GLSL) and Metal MSL byte layout.
// Entry 0 in the table is always the standard 4-vertex unit quad {(0,1), (1,1), (1,0), (0,0)}.
struct alignas(16) SGpuParticleCutout
{
  // Blocks 0..3 (offset 0, 64B): Packed UV vertex pairs:
  //   m_av4PackedUvs[k] = (v[2k].u, v[2k].v, v[2k+1].u, v[2k+1].v) for k = 0..3.
  core::math::Vec4 m_av4PackedUvs[4]{};

  // Block 4 (offset 64, 16B): Vertex count in [3..8], triangle-fan index count ((N - 2) * 3), padding.
  uint32_t m_uVertexCount = kPsyDefaultCutoutQuadVertices;
  uint32_t m_uIndexCount = kPsyQuadIndexCount;
  uint32_t m_uReserved0 = 0u;
  uint32_t m_uReserved1 = 0u;
};

static_assert(sizeof(SGpuParticleCutout) == 80u,
              "SGpuParticleCutout must be exactly 80 bytes (5 x 16B blocks).");
static_assert(alignof(SGpuParticleCutout) == 16u,
              "SGpuParticleCutout must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGpuParticleCutout>,
              "SGpuParticleCutout must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGpuParticleCutout>,
              "SGpuParticleCutout must have standard layout.");
static_assert(offsetof(SGpuParticleCutout, m_av4PackedUvs) == 0u);
static_assert(offsetof(SGpuParticleCutout, m_uVertexCount) == 64u);
static_assert(offsetof(SGpuParticleCutout, m_uIndexCount) == 68u);

[[nodiscard]] inline SGpuParticleCutout MakeGpuParticleCutout(
    const SPsyCutoutPolygon& _roPolygon) noexcept
{
  SGpuParticleCutout oGpu{};
  const uint32_t uVertCount = _roPolygon.GetVertexCount();
  oGpu.m_uVertexCount = uVertCount;
  oGpu.m_uIndexCount = _roPolygon.GetIndexCount();
  for (uint32_t uPair = 0u; uPair < 4u; ++uPair)
  {
    const uint32_t uIdx0 = uPair * 2u;
    const uint32_t uIdx1 = uIdx0 + 1u;
    const core::math::Vec2 v2A = (uIdx0 < uVertCount) ? _roPolygon.m_av2Vertices[uIdx0] : core::math::Vec2::Zero();
    const core::math::Vec2 v2B = (uIdx1 < uVertCount) ? _roPolygon.m_av2Vertices[uIdx1] : core::math::Vec2::Zero();
    oGpu.m_av4PackedUvs[uPair] = core::math::Vec4(v2A.m_fX, v2A.m_fY, v2B.m_fX, v2B.m_fY);
  }
  return oGpu;
}

[[nodiscard]] inline SGpuParticleCutout MakeDefaultQuadGpuCutout() noexcept
{
  return MakeGpuParticleCutout(SPsyCutoutPolygon::MakeDefaultQuad());
}

// -----------------------------------------------------------------------------
// GPU SSBO & Push Constant Layouts (Strict 16-Byte Blocks: C++ / std430 / MSL)
// -----------------------------------------------------------------------------

// Per-particle GPU render payload (128 bytes = 8 x 16-byte Vec4/uvec4 blocks, alignas(16)).
//
// Binary parity & GPU-Driven invariants:
// - Strictly packed in 16-byte registers (zero loose vec3/float3 fields) so C++, GLSL std430,
//   and Metal MSL share exact byte-for-byte offsets without hidden compiler padding.
// - Uploaded via persistently-mapped ring SSBO (BufferDesc::ring = true, F0-03) on CPU,
//   and designed as the direct RWStructuredBuffer / storage output target of Compute Shaders +
//   SGpuParticleIndirectCommand (DrawIndirect) in F6-05b.
struct alignas(16) SGpuParticleRenderData
{
  // Block 0 (offset 0, 16B): xyz = world-space center position (Right-Handed, Y-Up, meters),
  //                          w   = 2D billboard rotation angle (roll, radians CCW).
  core::math::Vec4 m_v4PositionAndRoll = core::math::Vec4(0.0f, 0.0f, 0.0f, 0.0f);

  // Block 1 (offset 16, 16B): rgb = linear HDR color (>= 0.0f, admits > 1.0f emissive),
  //                           a   = linear opacity in [0.0f, 1.0f].
  core::math::Vec4 m_v4Color = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);

  // Block 2 (offset 32, 16B): x = world width (meters, >= 0.0f),
  //                           y = world height (meters, >= 0.0f),
  //                           z = softFadeDistance (meters; <= 0.0f disables soft fade),
  //                           w = alphaCutoff (threshold in [0.0f, 1.0f] for AlphaTest).
  core::math::Vec4 m_v4SizeAndFade = core::math::Vec4(1.0f, 1.0f, 0.0f, 0.0f);

  // Block 3 (offset 48, 16B): Frame 0 UV rect (uOffset, vOffset, uScale, vScale) mapping local [0, 1]^2
  //                           quad UV to texture UV = uvRect.xy + localUv * uvRect.zw.
  core::math::Vec4 m_v4UvRect = core::math::Vec4(0.0f, 0.0f, 1.0f, 1.0f);

  // Block 4 (offset 64, 16B — uvec4 / uint4):
  //   m_uTextureIndex : Global Bindless texture index (render::kInvalidBindlessIndex -> white fallback).
  //   m_uRenderFlags  : Packed EPsyBlendMode + kGpuParticleFlag* + EPsyBillboardMode + EPsyProceduralShape.
  //   m_uAuxData0     : Low 16 bits = packed lighting wrap factor (0 -> default 0.5f); high 16 bits reserved.
  //   m_uParticleId   : Stable monotonic ParticleID (deterministic shader hash & F6-05b GPU persistence).
  uint32_t m_uTextureIndex = render::kInvalidBindlessIndex;
  uint32_t m_uRenderFlags = 0u;
  uint32_t m_uAuxData0 = 0u;
  uint32_t m_uParticleId = 0u;

  // Block 5 (offset 80, 16B): xyz = world-space velocity (VelocityAligned) OR plane normal (WorldAligned)
  //                                 OR fixed spin axis (Axial),
  //                           w   = flipbook frame blend weight in [0.0f, 1.0f].
  core::math::Vec4 m_v4AxisAndBlend = core::math::Vec4(0.0f, 1.0f, 0.0f, 0.0f);

  // Block 6 (offset 96, 16B): Frame 1 UV rect (uOffset1, vOffset1, uScale1, vScale1) for Flipbook blending.
  core::math::Vec4 m_v4UvRectNext = core::math::Vec4(0.0f, 0.0f, 1.0f, 1.0f);

  // Block 7 (offset 112, 16B): xy = local quad pivot offset (default (0, 0), applied before roll & scale),
  //                            z  = procedural shape primary parameter (softness / innerRadius / sharpness / dissolve),
  //                            w  = procedural shape secondary parameter (outerRadius / edgeSoftness / coreRadius / noiseScale).
  core::math::Vec4 m_v4PivotAndProcParams = core::math::Vec4(0.0f, 0.0f, 0.5f, 1.0f);
};

using GpuParticleRenderData = SGpuParticleRenderData;

static_assert(sizeof(SGpuParticleRenderData) == 128u,
              "SGpuParticleRenderData must be exactly 128 bytes (8 x 16B blocks).");
static_assert(alignof(SGpuParticleRenderData) == 16u,
              "SGpuParticleRenderData must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGpuParticleRenderData>,
              "SGpuParticleRenderData must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGpuParticleRenderData>,
              "SGpuParticleRenderData must have standard layout.");
static_assert(offsetof(SGpuParticleRenderData, m_v4PositionAndRoll) == 0u);
static_assert(offsetof(SGpuParticleRenderData, m_v4Color) == 16u);
static_assert(offsetof(SGpuParticleRenderData, m_v4SizeAndFade) == 32u);
static_assert(offsetof(SGpuParticleRenderData, m_v4UvRect) == 48u);
static_assert(offsetof(SGpuParticleRenderData, m_uTextureIndex) == 64u);
static_assert(offsetof(SGpuParticleRenderData, m_uRenderFlags) == 68u);
static_assert(offsetof(SGpuParticleRenderData, m_uAuxData0) == 72u);
static_assert(offsetof(SGpuParticleRenderData, m_uParticleId) == 76u);
static_assert(offsetof(SGpuParticleRenderData, m_v4AxisAndBlend) == 80u);
static_assert(offsetof(SGpuParticleRenderData, m_v4UvRectNext) == 96u);
static_assert(offsetof(SGpuParticleRenderData, m_v4PivotAndProcParams) == 112u);

// Cross-API indirect non-indexed draw argument block (16 bytes, alignas(16)).
// Bit-for-bit identical to VkDrawIndirectCommand (Vulkan) and MTLDrawPrimitivesIndirectArguments (Metal),
// sealing the F6-05b GPU-Driven contract where Compute Shaders populate SGpuParticleRenderData[] and
// atomically increment m_uVertexCount (+= indexCountPerSprite) for zero-readback DrawIndirect execution.
struct alignas(16) SGpuParticleIndirectCommand
{
  uint32_t m_uVertexCount = 0u;   // liveParticleCount * indexCountPerSprite
  uint32_t m_uInstanceCount = 1u; // 1 for vertex-pulled sprite batches
  uint32_t m_uFirstVertex = 0u;   // particleOffset * indexCountPerSprite
  uint32_t m_uFirstInstance = 0u; // 0
};

static_assert(sizeof(SGpuParticleIndirectCommand) == 16u,
              "SGpuParticleIndirectCommand must be 16 bytes.");
static_assert(alignof(SGpuParticleIndirectCommand) == 16u,
              "SGpuParticleIndirectCommand must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGpuParticleIndirectCommand>,
              "SGpuParticleIndirectCommand must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGpuParticleIndirectCommand>,
              "SGpuParticleIndirectCommand must have standard layout.");
static_assert(offsetof(SGpuParticleIndirectCommand, m_uVertexCount) == 0u);
static_assert(offsetof(SGpuParticleIndirectCommand, m_uInstanceCount) == 4u);
static_assert(offsetof(SGpuParticleIndirectCommand, m_uFirstVertex) == 8u);
static_assert(offsetof(SGpuParticleIndirectCommand, m_uFirstInstance) == 12u);

// Per-batch push constants for vertex-pulled PSY sprite shaders (128 bytes <= 128-byte RHI limit).
//   Vulkan (GLSL): layout(push_constant) uniform PsyParticlePush
//   Metal  (MSL) : constant PsyParticlePush& oPush [[buffer(8)]]
struct alignas(16) SPsyParticlePushConstants
{
  // Blocks 0..3 (offset 0, 64B): Column-major Proj * View matrix (Right-Handed, Y-Up, Reverse-Z [0, 1]).
  core::math::Mat4 m_m4ViewProj = core::math::Mat4::Identity();

  // Block 4 (offset 64, 16B): xyz = normalized world CameraRight, w = Reverse-Z proj22 (P[2][2]).
  core::math::Vec4 m_v4CameraRightAndProj22 = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);

  // Block 5 (offset 80, 16B): xyz = normalized world CameraUp, w = Reverse-Z proj32 (P[3][2]).
  core::math::Vec4 m_v4CameraUpAndProj32 = core::math::Vec4(0.0f, 1.0f, 0.0f, 0.1f);

  // Block 6 (offset 96, 16B): xyz = world CameraPos, w = batch alphaCutoff fallback/override in [0, 1].
  core::math::Vec4 m_v4CameraPosAndAlphaCutoff = core::math::Vec4(0.0f, 0.0f, 0.0f, 0.0f);

  // Block 7 (offset 112, 16B — uvec4 / uint4):
  //   m_uParticleOffset      : Base element index into SGpuParticleRenderData[] SSBO.
  //   m_uParticleCount       : Active sprite count in this draw batch (defensive bounds guard).
  //   m_uIndexCountPerSprite : Pulled vertices per sprite (default 6u for quad; variable for F6-03c).
  //   m_uDepthTextureIndex   : Bindless index of scene depth (or Metal depth copy) for Soft Particles;
  //                            render::kInvalidBindlessIndex when soft particles are disabled/unavailable.
  uint32_t m_uParticleOffset = 0u;
  uint32_t m_uParticleCount = 0u;
  uint32_t m_uIndexCountPerSprite = kPsyQuadIndexCount;
  uint32_t m_uDepthTextureIndex = render::kInvalidBindlessIndex;
};

static_assert(sizeof(core::math::Mat4) == 64u && std::is_standard_layout_v<core::math::Mat4>,
              "core::math::Mat4 must be a 64-byte standard-layout column-major matrix.");
static_assert(sizeof(SPsyParticlePushConstants) == 128u,
              "SPsyParticlePushConstants must be 128 bytes (<= 128-byte RHI push constant limit).");
static_assert(alignof(SPsyParticlePushConstants) == 16u,
              "SPsyParticlePushConstants must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyParticlePushConstants>,
              "SPsyParticlePushConstants must be trivially copyable.");
static_assert(std::is_standard_layout_v<SPsyParticlePushConstants>,
              "SPsyParticlePushConstants must have standard layout.");
static_assert(offsetof(SPsyParticlePushConstants, m_m4ViewProj) == 0u);
static_assert(offsetof(SPsyParticlePushConstants, m_v4CameraRightAndProj22) == 64u);
static_assert(offsetof(SPsyParticlePushConstants, m_v4CameraUpAndProj32) == 80u);
static_assert(offsetof(SPsyParticlePushConstants, m_v4CameraPosAndAlphaCutoff) == 96u);
static_assert(offsetof(SPsyParticlePushConstants, m_uParticleOffset) == 112u);
static_assert(offsetof(SPsyParticlePushConstants, m_uParticleCount) == 116u);
static_assert(offsetof(SPsyParticlePushConstants, m_uIndexCountPerSprite) == 120u);
static_assert(offsetof(SPsyParticlePushConstants, m_uDepthTextureIndex) == 124u);

// -----------------------------------------------------------------------------
// Reverse-Z Depth Linearization, Camera Basis & Soft-Particle Math (1:1 Shader Parity)
// -----------------------------------------------------------------------------

// Extracts orthonormal world-space Right (+X_cam), Up (+Y_cam), and Forward (-Z_cam) axes from a
// Right-Handed column-major LookAt View matrix (rows 0, 1, -2 of the upper-left 3x3 rotation block).
inline void ExtractCameraBasisFromViewMatrix(
    const core::math::Mat4& _rm4View,
    core::math::Vec3& _rv3OutRight,
    core::math::Vec3& _rv3OutUp,
    core::math::Vec3& _rv3OutForward) noexcept
{
  const core::math::Vec3 v3RawRight(
      _rm4View.m_av4Columns[0].m_fX,
      _rm4View.m_av4Columns[1].m_fX,
      _rm4View.m_av4Columns[2].m_fX);
  const core::math::Vec3 v3RawUp(
      _rm4View.m_av4Columns[0].m_fY,
      _rm4View.m_av4Columns[1].m_fY,
      _rm4View.m_av4Columns[2].m_fY);
  const core::math::Vec3 v3RawForward(
      -_rm4View.m_av4Columns[0].m_fZ,
      -_rm4View.m_av4Columns[1].m_fZ,
      -_rm4View.m_av4Columns[2].m_fZ);

  const float fRightLenSq = v3RawRight.LengthSquared();
  const float fUpLenSq = v3RawUp.LengthSquared();
  const float fFwdLenSq = v3RawForward.LengthSquared();

  _rv3OutRight = (fRightLenSq > 1e-8f)
                     ? (v3RawRight / std::sqrt(fRightLenSq))
                     : core::math::Vec3::UnitX();
  _rv3OutUp = (fUpLenSq > 1e-8f)
                  ? (v3RawUp / std::sqrt(fUpLenSq))
                  : core::math::Vec3::UnitY();
  _rv3OutForward = (fFwdLenSq > 1e-8f)
                       ? (v3RawForward / std::sqrt(fFwdLenSq))
                       : core::math::Vec3(0.0f, 0.0f, -1.0f);
}

// Extracts (proj22, proj32) from a Right-Handed Reverse-Z perspective projection matrix
// (supports both Mat4::PerspectiveReverseZ and Mat4::PerspectiveReverseZInfinite):
//   Finite Reverse-Z  : proj22 = near / (far - near),  proj32 = (far * near) / (far - near)
//   Infinite Reverse-Z: proj22 = 0.0f,                 proj32 = near
inline constexpr void ExtractReverseZLinearizationParams(
    const core::math::Mat4& _rm4Proj,
    float& _rfOutProj22,
    float& _rfOutProj32) noexcept
{
  _rfOutProj22 = _rm4Proj.m_av4Columns[2].m_fZ;
  _rfOutProj32 = _rm4Proj.m_av4Columns[3].m_fZ;
}

// Computes (proj22, proj32) directly from positive camera near/far planes (fFar <= 0 selects infinite far).
inline constexpr void MakeReverseZLinearizationParamsFromNearFar(
    float _fNear,
    float _fFar,
    float& _rfOutProj22,
    float& _rfOutProj32) noexcept
{
  const float fSafeNear = (_fNear > 1e-5f) ? _fNear : 0.1f;
  if (_fFar > fSafeNear)
  {
    const float fInvRange = 1.0f / (_fFar - fSafeNear);
    _rfOutProj22 = fSafeNear * fInvRange;
    _rfOutProj32 = (_fFar * fSafeNear) * fInvRange;
  }
  else
  {
    _rfOutProj22 = 0.0f;
    _rfOutProj32 = fSafeNear;
  }
}

// Converts a Reverse-Z NDC / depth-buffer sample z_ndc in [0.0f, 1.0f] (near = 1.0f, far = 0.0f)
// into positive view-space linear eye depth in meters (d = -z_view > 0), matching GLSL & MSL 1:1:
//   d = proj32 / max(z_ndc + proj22, kPsyMinDepthLinearizeDenominator)
// NaN-safe: non-finite inputs clamp deterministically without propagating NaN/Inf.
[[nodiscard]] inline float LinearizeReverseZDepth(
    float _fReverseZNdcDepth,
    float _fProj22,
    float _fProj32) noexcept
{
  if (!std::isfinite(_fReverseZNdcDepth) || !std::isfinite(_fProj22) || !std::isfinite(_fProj32))
  {
    return 0.0f;
  }
  const float fClampedNdc = std::clamp(_fReverseZNdcDepth, 0.0f, 1.0f);
  const float fSafeNum = (_fProj32 > 0.0f) ? _fProj32 : 0.0f;
  const float fSafeDen = std::max(fClampedNdc + _fProj22, kPsyMinDepthLinearizeDenominator);
  return fSafeNum / fSafeDen;
}

// Evaluates C1-continuous SmoothStep soft-particle opacity fade in [0.0f, 1.0f] (1:1 GLSL/MSL parity):
// - When _fSoftFadeDistance <= kPsyMinSoftFadeDistance: returns 1.0f (hard particle, fade disabled).
// - When _fSceneLinearDepth <= _fParticleLinearDepth:   returns 0.0f (occluded / touching opaque surface).
// - Otherwise t = clamp((sceneDepth - particleDepth) / softFadeDistance, 0, 1), returns t * t * (3 - 2*t).
[[nodiscard]] inline float ComputeSoftParticleFade(
    float _fSceneLinearDepth,
    float _fParticleLinearDepth,
    float _fSoftFadeDistance) noexcept
{
  if (!std::isfinite(_fSoftFadeDistance) || (_fSoftFadeDistance <= kPsyMinSoftFadeDistance))
  {
    return 1.0f;
  }
  if (!std::isfinite(_fSceneLinearDepth) || !std::isfinite(_fParticleLinearDepth))
  {
    return 1.0f;
  }
  const float fDepthDelta = _fSceneLinearDepth - _fParticleLinearDepth;
  if (fDepthDelta <= 0.0f)
  {
    return 0.0f;
  }
  const float fT = std::clamp(fDepthDelta / _fSoftFadeDistance, 0.0f, 1.0f);
  return fT * fT * (3.0f - (2.0f * fT));
}

// -----------------------------------------------------------------------------
// Billboard Basis, Pivot/Roll, Flipbook UV Clamp & Lit Wrap Math (F6-03b, 1:1 Shader Parity)
// -----------------------------------------------------------------------------

struct SPsyBillboardBasis
{
  core::math::Vec3 m_v3Right = core::math::Vec3::UnitX();
  core::math::Vec3 m_v3Up = core::math::Vec3::UnitY();
  core::math::Vec3 m_v3Normal = core::math::Vec3(0.0f, 0.0f, 1.0f);
};

[[nodiscard]] inline core::math::Vec3 SafeNormalizeVec3(
    const core::math::Vec3& _rv3Vec,
    const core::math::Vec3& _rv3Fallback) noexcept
{
  if (!std::isfinite(_rv3Vec.m_fX) || !std::isfinite(_rv3Vec.m_fY) || !std::isfinite(_rv3Vec.m_fZ))
  {
    return _rv3Fallback;
  }
  const float fLenSq = _rv3Vec.LengthSquared();
  if (fLenSq > 1e-10f)
  {
    return _rv3Vec / std::sqrt(fLenSq);
  }
  return _rv3Fallback;
}

// Computes an orthonormal Right-Handed billboard basis (Right, Up, Normal) matching psy_particle.vert &
// psy_particle.metal 1:1, with anti-NaN fallback guards for zero velocity and collinear view/axis cases.
[[nodiscard]] inline SPsyBillboardBasis ComputePsyBillboardBasis(
    EPsyBillboardMode _eMode,
    const core::math::Vec3& _rv3WorldCenter,
    const core::math::Vec3& _rv3AxisOrVel,
    const core::math::Vec3& _rv3CamRight,
    const core::math::Vec3& _rv3CamUp,
    const core::math::Vec3& _rv3CamPos) noexcept
{
  const core::math::Vec3 v3CamRight = SafeNormalizeVec3(_rv3CamRight, core::math::Vec3::UnitX());
  const core::math::Vec3 v3CamUp = SafeNormalizeVec3(_rv3CamUp, core::math::Vec3::UnitY());
  const core::math::Vec3 v3CamBack =
      SafeNormalizeVec3(core::math::Cross(v3CamRight, v3CamUp), core::math::Vec3(0.0f, 0.0f, 1.0f));
  const core::math::Vec3 v3ToCam = SafeNormalizeVec3(_rv3CamPos - _rv3WorldCenter, v3CamBack);

  SPsyBillboardBasis oBasis{};
  switch (_eMode)
  {
    case EPsyBillboardMode::CameraFacing:
    {
      oBasis.m_v3Right = v3CamRight;
      oBasis.m_v3Up = v3CamUp;
      oBasis.m_v3Normal = v3CamBack;
      return oBasis;
    }

    case EPsyBillboardMode::VelocityAligned:
    {
      const bool bFiniteVel = std::isfinite(_rv3AxisOrVel.m_fX) &&
                              std::isfinite(_rv3AxisOrVel.m_fY) &&
                              std::isfinite(_rv3AxisOrVel.m_fZ);
      const float fVelLenSq = bFiniteVel ? _rv3AxisOrVel.LengthSquared() : 0.0f;
      if (fVelLenSq <= 1e-8f)
      {
        oBasis.m_v3Right = v3CamRight;
        oBasis.m_v3Up = v3CamUp;
        oBasis.m_v3Normal = v3CamBack;
        return oBasis;
      }

      const core::math::Vec3 v3Up = _rv3AxisOrVel / std::sqrt(fVelLenSq);
      core::math::Vec3 v3RawRight = core::math::Cross(v3Up, v3ToCam);
      if (v3RawRight.LengthSquared() <= 1e-8f)
      {
        v3RawRight = core::math::Cross(v3Up, v3CamUp);
      }
      if (v3RawRight.LengthSquared() <= 1e-8f)
      {
        v3RawRight = core::math::Cross(v3Up, v3CamRight);
      }
      if (v3RawRight.LengthSquared() <= 1e-8f)
      {
        const core::math::Vec3 v3Ref =
            (std::fabs(v3Up.m_fY) < 0.99f) ? core::math::Vec3::UnitY() : core::math::Vec3::UnitX();
        v3RawRight = core::math::Cross(v3Up, v3Ref);
      }

      oBasis.m_v3Right = SafeNormalizeVec3(v3RawRight, v3CamRight);
      oBasis.m_v3Up = v3Up;
      oBasis.m_v3Normal = SafeNormalizeVec3(core::math::Cross(oBasis.m_v3Right, oBasis.m_v3Up), v3ToCam);
      return oBasis;
    }

    case EPsyBillboardMode::WorldAligned:
    {
      const core::math::Vec3 v3Normal = SafeNormalizeVec3(_rv3AxisOrVel, core::math::Vec3::UnitY());
      const core::math::Vec3 v3Ref =
          (std::fabs(v3Normal.m_fY) < 0.99f)
              ? core::math::Vec3::UnitY()
              : core::math::Vec3(0.0f, 0.0f, -1.0f);
      oBasis.m_v3Right = SafeNormalizeVec3(core::math::Cross(v3Ref, v3Normal), core::math::Vec3::UnitX());
      oBasis.m_v3Up = SafeNormalizeVec3(core::math::Cross(v3Normal, oBasis.m_v3Right), core::math::Vec3(0.0f, 0.0f, -1.0f));
      oBasis.m_v3Normal = v3Normal;
      return oBasis;
    }

    case EPsyBillboardMode::Axial:
    {
      const core::math::Vec3 v3Up = SafeNormalizeVec3(_rv3AxisOrVel, core::math::Vec3::UnitY());
      core::math::Vec3 v3RawRight = core::math::Cross(v3Up, v3ToCam);
      if (v3RawRight.LengthSquared() <= 1e-8f)
      {
        v3RawRight = core::math::Cross(v3Up, v3CamUp);
      }
      if (v3RawRight.LengthSquared() <= 1e-8f)
      {
        v3RawRight = core::math::Cross(v3Up, v3CamRight);
      }
      if (v3RawRight.LengthSquared() <= 1e-8f)
      {
        const core::math::Vec3 v3Ref =
            (std::fabs(v3Up.m_fY) < 0.99f) ? core::math::Vec3::UnitY() : core::math::Vec3::UnitX();
        v3RawRight = core::math::Cross(v3Up, v3Ref);
      }

      oBasis.m_v3Right = SafeNormalizeVec3(v3RawRight, v3CamRight);
      oBasis.m_v3Up = v3Up;
      oBasis.m_v3Normal = SafeNormalizeVec3(core::math::Cross(oBasis.m_v3Right, oBasis.m_v3Up), v3ToCam);
      return oBasis;
    }
  }

  oBasis.m_v3Right = v3CamRight;
  oBasis.m_v3Up = v3CamUp;
  oBasis.m_v3Normal = v3CamBack;
  return oBasis;
}

// Applies local pivot shift BEFORE 2D roll rotation and (width, height) scaling along _roBasis
// (1:1 parity with psy_particle.vert & psy_particle.metal).
[[nodiscard]] inline core::math::Vec3 ComputePsyBillboardVertexPosition(
    const core::math::Vec3& _rv3WorldCenter,
    const SPsyBillboardBasis& _roBasis,
    const core::math::Vec2& _rv2LocalCorner,
    const core::math::Vec2& _rv2Pivot,
    float _fRollRadians,
    float _fWidth,
    float _fHeight) noexcept
{
  const float fPivotX = std::isfinite(_rv2Pivot.m_fX) ? _rv2Pivot.m_fX : 0.0f;
  const float fPivotY = std::isfinite(_rv2Pivot.m_fY) ? _rv2Pivot.m_fY : 0.0f;
  const float fRoll = std::isfinite(_fRollRadians) ? _fRollRadians : 0.0f;
  const float fW = (std::isfinite(_fWidth) && (_fWidth > 0.0f)) ? _fWidth : 0.0f;
  const float fH = (std::isfinite(_fHeight) && (_fHeight > 0.0f)) ? _fHeight : 0.0f;

  const float fShiftedX = _rv2LocalCorner.m_fX - fPivotX;
  const float fShiftedY = _rv2LocalCorner.m_fY - fPivotY;
  const float fCos = std::cos(fRoll);
  const float fSin = std::sin(fRoll);
  const float fRotX = (fShiftedX * fCos) - (fShiftedY * fSin);
  const float fRotY = (fShiftedX * fSin) + (fShiftedY * fCos);

  return _rv3WorldCenter +
         (_roBasis.m_v3Right * (fRotX * fW)) +
         (_roBasis.m_v3Up * (fRotY * fH));
}

// Clamps local UV in [0, 1]^2 mapped into _rv4UvRect = (uOffset, vOffset, uScale, vScale) to the
// cell interior with a strict half-texel inset (0.5 / texSize) to prevent atlas bleeding (1:1 GLSL/MSL).
[[nodiscard]] inline core::math::Vec2 ClampFlipbookCellUv(
    const core::math::Vec2& _rv2LocalUv,
    const core::math::Vec4& _rv4UvRect,
    uint32_t _uTexWidth,
    uint32_t _uTexHeight) noexcept
{
  const float fRawU = _rv4UvRect.m_fX + (_rv2LocalUv.m_fX * _rv4UvRect.m_fZ);
  const float fRawV = _rv4UvRect.m_fY + (_rv2LocalUv.m_fY * _rv4UvRect.m_fW);
  if ((_uTexWidth == 0u) || (_uTexHeight == 0u))
  {
    return core::math::Vec2(fRawU, fRawV);
  }

  const float fP0U = _rv4UvRect.m_fX;
  const float fP0V = _rv4UvRect.m_fY;
  const float fP1U = _rv4UvRect.m_fX + _rv4UvRect.m_fZ;
  const float fP1V = _rv4UvRect.m_fY + _rv4UvRect.m_fW;

  const float fMinU = std::min(fP0U, fP1U);
  const float fMaxU = std::max(fP0U, fP1U);
  const float fMinV = std::min(fP0V, fP1V);
  const float fMaxV = std::max(fP0V, fP1V);

  const float fHalfTexelU = 0.5f / static_cast<float>(_uTexWidth);
  const float fHalfTexelV = 0.5f / static_cast<float>(_uTexHeight);
  const float fInsetU = std::min(fHalfTexelU, (fMaxU - fMinU) * 0.5f);
  const float fInsetV = std::min(fHalfTexelV, (fMaxV - fMinV) * 0.5f);

  return core::math::Vec2(
      std::clamp(fRawU, fMinU + fInsetU, fMaxU - fInsetU),
      std::clamp(fRawV, fMinV + fInsetV, fMaxV - fInsetV));
}

// Evaluates lightweight sprite wrap-diffuse lighting from F3-02 SGpuLightSceneData (1 directional +
// up to 64 point lights + ambient), matching psy_particle.frag & psy_particle.metal 1:1.
[[nodiscard]] inline core::math::Vec3 EvaluatePsySpriteWrapLighting(
    const core::math::Vec3& _rv3WorldPos,
    const core::math::Vec3& _rv3Normal,
    const render::SGpuLightSceneData& _roLightScene,
    float _fWrap = kPsyDefaultLightingWrap) noexcept
{
  const core::math::Vec3 v3N = SafeNormalizeVec3(_rv3Normal, core::math::Vec3::UnitY());
  const float fWrap = std::isfinite(_fWrap) ? std::clamp(_fWrap, 0.0f, 1.0f) : kPsyDefaultLightingWrap;
  const float fInvOnePlusWrap = 1.0f / (1.0f + fWrap);

  const float fAmbientIntensity = std::max(_roLightScene.m_afAmbientColorIntensity[3], 0.0f);
  core::math::Vec3 v3Lighting(
      _roLightScene.m_afAmbientColorIntensity[0] * fAmbientIntensity,
      _roLightScene.m_afAmbientColorIntensity[1] * fAmbientIntensity,
      _roLightScene.m_afAmbientColorIntensity[2] * fAmbientIntensity);

  if ((_roLightScene.m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) != 0u)
  {
    const core::math::Vec3 v3L = SafeNormalizeVec3(
        core::math::Vec3(
            _roLightScene.m_oDirectionalLight.m_afDirectionIntensity[0],
            _roLightScene.m_oDirectionalLight.m_afDirectionIntensity[1],
            _roLightScene.m_oDirectionalLight.m_afDirectionIntensity[2]),
        core::math::Vec3::UnitY());
    const float fIntensity = std::max(_roLightScene.m_oDirectionalLight.m_afDirectionIntensity[3], 0.0f);
    const float fWrapDiff = std::clamp((core::math::Dot(v3N, v3L) + fWrap) * fInvOnePlusWrap, 0.0f, 1.0f);
    v3Lighting.m_fX += _roLightScene.m_oDirectionalLight.m_afColorFlags[0] * fIntensity * fWrapDiff;
    v3Lighting.m_fY += _roLightScene.m_oDirectionalLight.m_afColorFlags[1] * fIntensity * fWrapDiff;
    v3Lighting.m_fZ += _roLightScene.m_oDirectionalLight.m_afColorFlags[2] * fIntensity * fWrapDiff;
  }

  const uint32_t uPointCount = std::min(_roLightScene.m_uPointLightCount, render::kPbrMaxPointLights);
  for (uint32_t uIdx = 0u; uIdx < uPointCount; ++uIdx)
  {
    const render::SGpuPointLight& roPl = _roLightScene.m_aPointLights[uIdx];
    const core::math::Vec3 v3ToLight(
        roPl.m_afPositionRadius[0] - _rv3WorldPos.m_fX,
        roPl.m_afPositionRadius[1] - _rv3WorldPos.m_fY,
        roPl.m_afPositionRadius[2] - _rv3WorldPos.m_fZ);
    const float fDistSq = v3ToLight.LengthSquared();
    const float fRadius = std::max(roPl.m_afPositionRadius[3], 1e-4f);
    if (fDistSq < (fRadius * fRadius))
    {
      const float fDist = std::sqrt(std::max(fDistSq, 1e-6f));
      const core::math::Vec3 v3L = v3ToLight / fDist;
      const float fFalloff = std::clamp(1.0f - (fDist / fRadius), 0.0f, 1.0f);
      const float fAttenuation = (fFalloff * fFalloff) / (fDistSq + 1.0f);
      const float fWrapDiff = std::clamp((core::math::Dot(v3N, v3L) + fWrap) * fInvOnePlusWrap, 0.0f, 1.0f);
      const float fIntensity = std::max(roPl.m_afColorIntensity[3], 0.0f) * fAttenuation * fWrapDiff;
      v3Lighting.m_fX += roPl.m_afColorIntensity[0] * fIntensity;
      v3Lighting.m_fY += roPl.m_afColorIntensity[1] * fIntensity;
      v3Lighting.m_fZ += roPl.m_afColorIntensity[2] * fIntensity;
    }
  }

  return v3Lighting;
}

// -----------------------------------------------------------------------------
// RenderModule:Sprite Compiled Descriptor & Multi-Module SoA Packing Contract
// -----------------------------------------------------------------------------

// Self-contained, trivially copyable RenderModule:Sprite payload (256 bytes, alignas(16)) allocated
// inside CParticleSystemAsset's 16B-aligned compiled payload arena (m_vctCompiledPayloads).
//
// Multiple RenderModules per ParticleSet:
// - A single SParticleSetAssetDesc may bind 1..N SPsySpriteRenderModuleDesc entries in m_vctRenderPackers
//   (for example: an AlphaTest core sprite + an Additive glow halo reading the same CParticleStorage).
// - Each module independently selects its blend mode (routing to Opaque/AlphaTest or Transparent pass),
//   billboard mode, pivot, procedural shape, Lit/Unlit shading, flipbook grid & blending, culling mode,
//   Bindless texture, UV rect, color/size multipliers, alphaCutoff, softFadeDistance, and
//   indexCountPerSprite without duplicating or mutating the set's simulation SoA channels.
struct alignas(16) SPsySpriteRenderModuleDesc
{
  // Offset 0 (16B): Linear HDR RGBA tint multiplied against Particle.Color (or used directly if absent).
  core::math::Vec4 m_v4ColorTint = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);

  // Offset 16 (16B): Base sprite UV rect (uOffset, vOffset, uScale, vScale).
  core::math::Vec4 m_v4UvRect = core::math::Vec4(0.0f, 0.0f, 1.0f, 1.0f);

  // Offset 32 (16B): xy = width/height scale applied to Particle.SizeX/Y, z = softFadeDistance, w = alphaCutoff.
  core::math::Vec2 m_v2SizeScale = core::math::Vec2(1.0f, 1.0f);
  float m_fSoftFadeDistance = 0.0f;
  float m_fAlphaCutoff = 0.5f;

  // Offset 48 (16B): Pre-hashed 64-bit virtual texture AssetID, optional explicit Bindless index override,
  //                  and pulled vertex count per sprite (default 6u for quad).
  assets::AssetID m_uTextureAssetId = assets::kInvalidAssetID;
  uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  uint32_t m_uIndexCountPerSprite = kPsyQuadIndexCount;

  // Offset 64 (16B): Pass routing, culling, soft-fade, billboard mode, procedural shape, Lit flag, sort mode, flipbook grid.
  EPsyBlendMode m_eBlendMode = EPsyBlendMode::AlphaBlend;
  bool m_bDoubleSided = true;
  bool m_bEnableSoftParticles = false;
  bool m_bSrgbTexture = true;
  EPsyBillboardMode m_eBillboardMode = EPsyBillboardMode::CameraFacing;
  EPsyProceduralShape m_eProceduralShape = EPsyProceduralShape::None;
  bool m_bLit = false;
  EPsySortMode m_eSortMode = EPsySortMode::Auto;
  uint32_t m_uFlipbookColumns = 1u;
  uint32_t m_uFlipbookRows = 1u;

  // Offset 80 (16B): Local pivot offset, flipbook frameBlending [0..1], and optional velocity length stretch.
  core::math::Vec2 m_v2Pivot = core::math::Vec2(0.0f, 0.0f);
  float m_fFrameBlending = 0.0f;
  float m_fVelocityStretch = 0.0f;

  // Offset 96 (16B): Fixed world alignment axis/normal (WorldAligned / Axial) + procedural primary param.
  core::math::Vec3 m_v3AlignmentAxis = core::math::Vec3(0.0f, 1.0f, 0.0f);
  float m_fProceduralParam0 = 0.5f;

  // Offset 112 (16B): Procedural secondary param, Lit wrap diffuse factor, and global transparency sort controls.
  float m_fProceduralParam1 = 1.0f;
  float m_fLightingWrap = kPsyDefaultLightingWrap;
  int32_t m_iSortPriority = 0;
  float m_fSortBias = 0.0f;

  // Offset 128 (128B): Null-terminated normalized virtual texture path ("" when untextured / procedural white).
  char m_acTexturePath[kMaxPsyRenderTexturePathLength]{};

  // Offset 256 (80B): Convex cutout polygon in normalized UV space [0, 1]^2 (default 4-vertex unit quad).
  SPsyCutoutPolygon m_oCutout{};

  void SetTexturePath(std::string_view _svVirtualPath) noexcept
  {
    std::memset(m_acTexturePath, 0, sizeof(m_acTexturePath));
    if (_svVirtualPath.empty())
    {
      m_uTextureAssetId = assets::kInvalidAssetID;
      return;
    }
    const std::string sNormalized = assets::NormalizeAssetPath(_svVirtualPath);
    if (sNormalized.empty())
    {
      m_uTextureAssetId = assets::kInvalidAssetID;
      return;
    }
    const size_t uCopyLen = std::min(sNormalized.size(), kMaxPsyRenderTexturePathLength - 1u);
    std::memcpy(m_acTexturePath, sNormalized.data(), uCopyLen);
    m_acTexturePath[uCopyLen] = '\0';
    m_uTextureAssetId = assets::HashAssetPath(std::string_view(m_acTexturePath, uCopyLen));
  }

  [[nodiscard]] std::string_view GetTexturePath() const noexcept
  {
    return std::string_view(m_acTexturePath);
  }

  [[nodiscard]] constexpr bool IsSoftParticlesActive() const noexcept
  {
    return IsTransparentPsyBlendMode(m_eBlendMode) &&
           (m_bEnableSoftParticles || (m_fSoftFadeDistance > kPsyMinSoftFadeDistance));
  }

  [[nodiscard]] constexpr bool IsFlipbookActive() const noexcept
  {
    return (m_uFlipbookColumns > 1u) || (m_uFlipbookRows > 1u);
  }
};

static_assert(sizeof(SPsySpriteRenderModuleDesc) == 336u,
              "SPsySpriteRenderModuleDesc must be 336 bytes (21 x 16B blocks).");
static_assert(alignof(SPsySpriteRenderModuleDesc) == 16u,
              "SPsySpriteRenderModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsySpriteRenderModuleDesc>,
              "SPsySpriteRenderModuleDesc must be trivially copyable for CParticleSystemAsset payload arena.");
static_assert(std::is_trivially_destructible_v<SPsySpriteRenderModuleDesc>,
              "SPsySpriteRenderModuleDesc must be trivially destructible for CParticleSystemAsset payload arena.");
static_assert(std::is_standard_layout_v<SPsySpriteRenderModuleDesc>,
              "SPsySpriteRenderModuleDesc must have standard layout.");
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_v4ColorTint) == 0u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_v4UvRect) == 16u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_v2SizeScale) == 32u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fSoftFadeDistance) == 40u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fAlphaCutoff) == 44u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_uTextureAssetId) == 48u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_uTextureBindlessIndex) == 56u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_uIndexCountPerSprite) == 60u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_eBlendMode) == 64u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_bDoubleSided) == 65u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_bEnableSoftParticles) == 66u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_bSrgbTexture) == 67u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_eBillboardMode) == 68u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_eProceduralShape) == 69u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_bLit) == 70u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_eSortMode) == 71u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_uFlipbookColumns) == 72u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_uFlipbookRows) == 76u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_v2Pivot) == 80u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fFrameBlending) == 88u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fVelocityStretch) == 92u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_v3AlignmentAxis) == 96u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fProceduralParam0) == 108u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fProceduralParam1) == 112u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fLightingWrap) == 116u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_iSortPriority) == 120u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_fSortBias) == 124u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_acTexturePath) == 128u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_oCutout) == 256u);

// Packs visible live particles from _roStorage across _roActiveSpans (1 or 2 spans for OverwriteAndPop
// and RingBufferFIFO, automatically skipping kParticleFlagHiddenDead interior slots) into _pOutBuffer
// (capacity _uMaxOutParticles elements), applying _roModuleDesc and transforming ESimulationSpace::Local
// positions into Right-Handed Y-Up world space via _rm4WorldTransform.
// Performs zero dynamic allocations. Returns the exact number of SGpuParticleRenderData elements written.
[[nodiscard]] uint32_t PackPsySpriteParticles(
    const SPsySpriteRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    SGpuParticleRenderData* _pOutBuffer,
    uint32_t _uMaxOutParticles,
    uint16_t _uCutoutIndex = 0u) noexcept;

// Back-to-front sorted gather variant of PackPsySpriteParticles (F6-03c, PLAN_PSY.md §5.3).
// Never reorders or mutates _roStorage's ChannelStore SoA: populates caller-owned pre-allocated
// _pSortScratch with {distSq, slotIndex} pairs (no sqrt), sorts descending by distSq (deterministic
// slotIndex tie-breaker, zero heap allocations), and gathers sorted particles into _pOutBuffer.
[[nodiscard]] uint32_t PackPsySpriteParticlesSorted(
    const SPsySpriteRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    const core::math::Vec3& _rv3CameraPos,
    uint32_t _uResolvedBindlessTexIndex,
    SPsySortKey* _pSortScratch,
    uint32_t _uSortScratchCapacity,
    SGpuParticleRenderData* _pOutBuffer,
    uint32_t _uMaxOutParticles,
    uint16_t _uCutoutIndex = 0u) noexcept;

// ParticleRenderPackFn adapter compatible with SParticleRenderBinding (Tick Step 7 & CPsyRenderPass).
// Expects _pRenderPayload to point to an SPsySpriteRenderModuleDesc.
uint32_t PackPsySpriteRenderData(
    const void* _pRenderPayload,
    const SParticleRenderPackContext& _roCtx) noexcept;

[[nodiscard]] inline SParticleRenderBinding MakePsySpriteRenderBinding(
    const SPsySpriteRenderModuleDesc* _pDesc) noexcept
{
  return SParticleRenderBinding{&PackPsySpriteRenderData, _pDesc};
}

// Returns the typed SPsySpriteRenderModuleDesc pointer when _roBinding is a RenderModule:Sprite binding,
// or nullptr for custom/non-sprite render bindings.
[[nodiscard]] inline const SPsySpriteRenderModuleDesc* TryGetSpriteRenderModuleDesc(
    const SParticleRenderBinding& _roBinding) noexcept
{
  if ((_roBinding.m_pfncPack == &PackPsySpriteRenderData) && (_roBinding.m_pPayload != nullptr))
  {
    return static_cast<const SPsySpriteRenderModuleDesc*>(_roBinding.m_pPayload);
  }
  return nullptr;
}

// Compiles declarative EPsyModuleStage::Render ("Sprite" / "RenderSprite", "Mesh" / "RenderMesh",
// "Ribbon" / "RenderRibbon") SPsyModuleDesc entries across all ParticleSets of _roAsset into
// _roAsset's 16B-aligned compiled payload arena and appends their bindings to each set's
// m_vctRenderPackers (supporting multiple RenderModules of any kind per ParticleSet).
// Also invoked automatically by BindDeclarativeModules().
[[nodiscard]] size_t EstimatePsyRenderModulePayloadBytes(const SPsyModuleDesc& _roMod) noexcept;
[[nodiscard]] bool BindPsyRenderModules(CParticleSystemAsset& _roAsset) noexcept;

// -----------------------------------------------------------------------------
// RenderModule:Mesh GPU SSBO Layout & Compiled Descriptor (F6-03d, PLAN_PSY.md §5.4)
// -----------------------------------------------------------------------------

// Per-instance GPU payload for hardware-instanced RenderModule:Mesh (96 bytes = 6 x 16B blocks).
// Strict 16-byte Vec4/uvec4 blocks guarantee identical C++, GLSL std430, and Metal MSL offsets.
// Bound at kPsyParticleStorageSlot (slot 0: set=0, binding=0 in GLSL; buffer(1) in MSL) and
// indexed via pushData.particleOffset + gl_InstanceIndex / [[instance_id]].
struct alignas(16) SGpuParticleMeshInstanceData
{
  // Blocks 0..2 (offset 0, 48B): Row-major 3x4 affine world transform (Right-Handed Y-Up, meters):
  //   worldPos = (dot(row0, vec4(p, 1)), dot(row1, vec4(p, 1)), dot(row2, vec4(p, 1)))
  core::math::Vec4 m_v4ModelRow0 = core::math::Vec4(1.0f, 0.0f, 0.0f, 0.0f);
  core::math::Vec4 m_v4ModelRow1 = core::math::Vec4(0.0f, 1.0f, 0.0f, 0.0f);
  core::math::Vec4 m_v4ModelRow2 = core::math::Vec4(0.0f, 0.0f, 1.0f, 0.0f);

  // Block 3 (offset 48, 16B): rgb = linear HDR color (>= 0.0f), a = linear opacity in [0.0f, 1.0f].
  core::math::Vec4 m_v4Color = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);

  // Block 4 (offset 64, 16B): x = softFadeDistance, y = alphaCutoff, z = metallic [0..1], w = roughness [0.04..1].
  core::math::Vec4 m_v4MaterialParams = core::math::Vec4(0.0f, 0.5f, 0.0f, 0.5f);

  // Block 5 (offset 80, 16B — uvec4 / uint4):
  //   m_uTextureIndex : Global Bindless albedo texture index (kInvalidBindlessIndex -> white fallback).
  //   m_uRenderFlags  : Packed EPsyBlendMode + kGpuParticleFlag* (AlphaTest, SoftParticles, PremultipliedRgb, Lit).
  //   m_uAuxData0     : Low 16 bits = packed lighting wrap factor (0 -> default 0.5f).
  //   m_uParticleId   : Stable monotonic ParticleID.
  uint32_t m_uTextureIndex = render::kInvalidBindlessIndex;
  uint32_t m_uRenderFlags = 0u;
  uint32_t m_uAuxData0 = 0u;
  uint32_t m_uParticleId = 0u;
};

using GpuParticleMeshInstanceData = SGpuParticleMeshInstanceData;

static_assert(sizeof(SGpuParticleMeshInstanceData) == 96u,
              "SGpuParticleMeshInstanceData must be exactly 96 bytes (6 x 16B blocks).");
static_assert(alignof(SGpuParticleMeshInstanceData) == 16u,
              "SGpuParticleMeshInstanceData must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGpuParticleMeshInstanceData>,
              "SGpuParticleMeshInstanceData must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGpuParticleMeshInstanceData>,
              "SGpuParticleMeshInstanceData must have standard layout.");
static_assert(offsetof(SGpuParticleMeshInstanceData, m_v4ModelRow0) == 0u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_v4ModelRow1) == 16u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_v4ModelRow2) == 32u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_v4Color) == 48u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_v4MaterialParams) == 64u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_uTextureIndex) == 80u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_uRenderFlags) == 84u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_uAuxData0) == 88u);
static_assert(offsetof(SGpuParticleMeshInstanceData, m_uParticleId) == 92u);

// Self-contained, trivially copyable RenderModule:Mesh payload (352 bytes = 22 x 16B blocks, alignas(16)).
struct alignas(16) SPsyMeshRenderModuleDesc
{
  // Offset 0 (16B): Linear HDR RGBA tint multiplied against Particle.Color.
  core::math::Vec4 m_v4ColorTint = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);

  // Offset 16 (16B): 3D scale multiplier applied to Particle.SizeX/Y/Z + softFadeDistance.
  core::math::Vec3 m_v3ScaleMultiplier = core::math::Vec3(1.0f, 1.0f, 1.0f);
  float m_fSoftFadeDistance = 0.0f;

  // Offset 32 (16B): alphaCutoff, metallic, roughness, lightingWrap.
  float m_fAlphaCutoff = 0.5f;
  float m_fMetallic = 0.0f;
  float m_fRoughness = 0.5f;
  float m_fLightingWrap = kPsyDefaultLightingWrap;

  // Offset 48 (16B): Pre-hashed 64-bit mesh & albedo texture AssetIDs.
  assets::AssetID m_uMeshAssetId = assets::kInvalidAssetID;
  assets::AssetID m_uTextureAssetId = assets::kInvalidAssetID;

  // Offset 64 (16B): Optional Bindless texture override, submesh index (0xFFFFFFFF = all), sort priority & bias.
  uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  uint32_t m_uSubmeshIndex = 0xFFFFFFFFu;
  int32_t m_iSortPriority = 0;
  float m_fSortBias = 0.0f;

  // Offset 80 (16B): Pass routing, culling, soft fade, sRGB, Lit, velocity orientation, sort mode, padding.
  EPsyBlendMode m_eBlendMode = EPsyBlendMode::Opaque;
  bool m_bDoubleSided = false;
  bool m_bEnableSoftParticles = false;
  bool m_bSrgbTexture = true;
  bool m_bLit = true;
  bool m_bOrientToVelocity = false;
  EPsySortMode m_eSortMode = EPsySortMode::Auto;
  uint8_t m_uPad0 = 0u;
  uint32_t m_uReserved0 = 0u;
  uint32_t m_uReserved1 = 0u;

  // Offset 96 (128B): Null-terminated normalized virtual mesh asset path.
  char m_acMeshPath[kMaxPsyRenderTexturePathLength]{};

  // Offset 224 (128B): Null-terminated normalized virtual albedo texture path.
  char m_acTexturePath[kMaxPsyRenderTexturePathLength]{};

  void SetMeshPath(std::string_view _svVirtualPath) noexcept
  {
    std::memset(m_acMeshPath, 0, sizeof(m_acMeshPath));
    if (_svVirtualPath.empty())
    {
      m_uMeshAssetId = assets::kInvalidAssetID;
      return;
    }
    const std::string sNormalized = assets::NormalizeAssetPath(_svVirtualPath);
    if (sNormalized.empty())
    {
      m_uMeshAssetId = assets::kInvalidAssetID;
      return;
    }
    const size_t uCopyLen = std::min(sNormalized.size(), kMaxPsyRenderTexturePathLength - 1u);
    std::memcpy(m_acMeshPath, sNormalized.data(), uCopyLen);
    m_acMeshPath[uCopyLen] = '\0';
    m_uMeshAssetId = assets::HashAssetPath(std::string_view(m_acMeshPath, uCopyLen));
  }

  [[nodiscard]] std::string_view GetMeshPath() const noexcept
  {
    return std::string_view(m_acMeshPath);
  }

  void SetTexturePath(std::string_view _svVirtualPath) noexcept
  {
    std::memset(m_acTexturePath, 0, sizeof(m_acTexturePath));
    if (_svVirtualPath.empty())
    {
      m_uTextureAssetId = assets::kInvalidAssetID;
      return;
    }
    const std::string sNormalized = assets::NormalizeAssetPath(_svVirtualPath);
    if (sNormalized.empty())
    {
      m_uTextureAssetId = assets::kInvalidAssetID;
      return;
    }
    const size_t uCopyLen = std::min(sNormalized.size(), kMaxPsyRenderTexturePathLength - 1u);
    std::memcpy(m_acTexturePath, sNormalized.data(), uCopyLen);
    m_acTexturePath[uCopyLen] = '\0';
    m_uTextureAssetId = assets::HashAssetPath(std::string_view(m_acTexturePath, uCopyLen));
  }

  [[nodiscard]] std::string_view GetTexturePath() const noexcept
  {
    return std::string_view(m_acTexturePath);
  }

  [[nodiscard]] constexpr bool IsSoftParticlesActive() const noexcept
  {
    return IsTransparentPsyBlendMode(m_eBlendMode) &&
           (m_bEnableSoftParticles || (m_fSoftFadeDistance > kPsyMinSoftFadeDistance));
  }
};

static_assert(sizeof(SPsyMeshRenderModuleDesc) == 352u,
              "SPsyMeshRenderModuleDesc must be 352 bytes (22 x 16B blocks).");
static_assert(alignof(SPsyMeshRenderModuleDesc) == 16u,
              "SPsyMeshRenderModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyMeshRenderModuleDesc>,
              "SPsyMeshRenderModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SPsyMeshRenderModuleDesc>,
              "SPsyMeshRenderModuleDesc must be trivially destructible.");
static_assert(std::is_standard_layout_v<SPsyMeshRenderModuleDesc>,
              "SPsyMeshRenderModuleDesc must have standard layout.");
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_v4ColorTint) == 0u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_v3ScaleMultiplier) == 16u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_fSoftFadeDistance) == 28u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_fAlphaCutoff) == 32u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_uMeshAssetId) == 48u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_uTextureAssetId) == 56u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_uTextureBindlessIndex) == 64u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_eBlendMode) == 80u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_acMeshPath) == 96u);
static_assert(offsetof(SPsyMeshRenderModuleDesc, m_acTexturePath) == 224u);

// -----------------------------------------------------------------------------
// RenderModule:Ribbon GPU SSBO Layout & Compiled Descriptor (F6-03d, PLAN_PSY.md §5.4)
// -----------------------------------------------------------------------------

// Segment connectivity flag stored in SGpuParticleRibbonNodeData::m_uSegmentFlags.
// Bit 0 is set ONLY when node (i + 1) exists in the same batch, shares the exact same m_uRibbonId,
// and belongs to a continuous visible ribbon run of >= 2 nodes (never bridging across ribbonId cuts
// or dead/hidden interior gaps).
inline constexpr uint32_t kGpuRibbonFlagConnectNext = 1u << 0u;

// Per-node GPU payload for Vertex-Pulling RenderModule:Ribbon (96 bytes = 6 x 16B blocks).
// Strict 16-byte Vec4/uvec4 blocks guarantee identical C++, GLSL std430, and Metal MSL offsets.
// Bound at kPsyParticleStorageSlot (slot 0: set=0, binding=0 in GLSL; buffer(1) in MSL) and
// pulled via gl_VertexIndex / [[vertex_id]] (6 vertices per potential segment: (nodeCount - 1) * 6).
struct alignas(16) SGpuParticleRibbonNodeData
{
  // Block 0 (offset 0, 16B): xyz = world-space node position (RH Y-Up, meters), w = ribbon width (>= 0).
  core::math::Vec4 m_v4PositionAndWidth = core::math::Vec4(0.0f, 0.0f, 0.0f, 0.25f);

  // Block 1 (offset 16, 16B): xyz = unit smoothed world tangent along the ribbon, w = longitudinal UV (u).
  core::math::Vec4 m_v4TangentAndU = core::math::Vec4(0.0f, 1.0f, 0.0f, 0.0f);

  // Block 2 (offset 32, 16B): rgb = linear HDR color (>= 0.0f), a = linear opacity in [0.0f, 1.0f].
  core::math::Vec4 m_v4Color = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);

  // Block 3 (offset 48, 16B): x = softFadeDistance, y = alphaCutoff, z = uvVOffset, w = uvVScale.
  core::math::Vec4 m_v4FadeAndUvV = core::math::Vec4(0.0f, 0.5f, 0.0f, 1.0f);

  // Block 4 (offset 64, 16B — uvec4 / uint4):
  //   m_uRibbonId     : Topological ribbon identifier (strict cuts when node[i].ribbonId != node[i+1].ribbonId).
  //   m_uSegmentFlags : kGpuRibbonFlagConnectNext iff segment (i -> i+1) is valid and connected.
  //   m_uTextureIndex : Global Bindless texture index (kInvalidBindlessIndex -> white fallback).
  //   m_uRenderFlags  : Packed EPsyBlendMode + kGpuParticleFlag* (AlphaTest, SoftParticles, PremultipliedRgb, Lit).
  uint32_t m_uRibbonId = kDefaultRibbonId;
  uint32_t m_uSegmentFlags = 0u;
  uint32_t m_uTextureIndex = render::kInvalidBindlessIndex;
  uint32_t m_uRenderFlags = 0u;

  // Block 5 (offset 80, 16B — uvec4 / uint4):
  //   m_uAuxData0   : Low 16 bits = packed lighting wrap factor (0 -> default 0.5f).
  //   m_uParticleId : Stable monotonic ParticleID.
  //   m_uReserved0/1: Explicit zero padding.
  uint32_t m_uAuxData0 = 0u;
  uint32_t m_uParticleId = 0u;
  uint32_t m_uReserved0 = 0u;
  uint32_t m_uReserved1 = 0u;
};

using GpuParticleRibbonNodeData = SGpuParticleRibbonNodeData;

static_assert(sizeof(SGpuParticleRibbonNodeData) == 96u,
              "SGpuParticleRibbonNodeData must be exactly 96 bytes (6 x 16B blocks).");
static_assert(alignof(SGpuParticleRibbonNodeData) == 16u,
              "SGpuParticleRibbonNodeData must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SGpuParticleRibbonNodeData>,
              "SGpuParticleRibbonNodeData must be trivially copyable.");
static_assert(std::is_standard_layout_v<SGpuParticleRibbonNodeData>,
              "SGpuParticleRibbonNodeData must have standard layout.");
static_assert(offsetof(SGpuParticleRibbonNodeData, m_v4PositionAndWidth) == 0u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_v4TangentAndU) == 16u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_v4Color) == 32u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_v4FadeAndUvV) == 48u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uRibbonId) == 64u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uSegmentFlags) == 68u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uTextureIndex) == 72u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uRenderFlags) == 76u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uAuxData0) == 80u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uParticleId) == 84u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uReserved0) == 88u);
static_assert(offsetof(SGpuParticleRibbonNodeData, m_uReserved1) == 92u);

// Computes camera-facing ribbon side vector & surface normal at a ribbon node (1:1 parity with
// psy_ribbon.vert & psy_ribbon.metal), with anti-NaN guards when tangent is collinear with view.
inline void ComputePsyRibbonSideAndNormal(
    const core::math::Vec3& _rv3NodePos,
    const core::math::Vec3& _rv3Tangent,
    const core::math::Vec3& _rv3CamRight,
    const core::math::Vec3& _rv3CamUp,
    const core::math::Vec3& _rv3CamPos,
    core::math::Vec3& _rv3OutSide,
    core::math::Vec3& _rv3OutNormal) noexcept
{
  const core::math::Vec3 v3CamRight = SafeNormalizeVec3(_rv3CamRight, core::math::Vec3::UnitX());
  const core::math::Vec3 v3CamUp = SafeNormalizeVec3(_rv3CamUp, core::math::Vec3::UnitY());
  const core::math::Vec3 v3CamBack =
      SafeNormalizeVec3(core::math::Cross(v3CamRight, v3CamUp), core::math::Vec3(0.0f, 0.0f, 1.0f));
  const core::math::Vec3 v3ToCam = SafeNormalizeVec3(_rv3CamPos - _rv3NodePos, v3CamBack);
  const core::math::Vec3 v3T = SafeNormalizeVec3(_rv3Tangent, core::math::Vec3::UnitY());

  core::math::Vec3 v3RawSide = core::math::Cross(v3T, v3ToCam);
  if (v3RawSide.LengthSquared() <= 1e-8f)
  {
    v3RawSide = core::math::Cross(v3T, v3CamUp);
  }
  if (v3RawSide.LengthSquared() <= 1e-8f)
  {
    v3RawSide = core::math::Cross(v3T, v3CamRight);
  }
  if (v3RawSide.LengthSquared() <= 1e-8f)
  {
    const core::math::Vec3 v3Ref =
        (std::fabs(v3T.m_fY) < 0.99f) ? core::math::Vec3::UnitY() : core::math::Vec3::UnitX();
    v3RawSide = core::math::Cross(v3T, v3Ref);
  }

  _rv3OutSide = SafeNormalizeVec3(v3RawSide, v3CamRight);
  _rv3OutNormal = SafeNormalizeVec3(core::math::Cross(_rv3OutSide, v3T), v3ToCam);
}

// Self-contained, trivially copyable RenderModule:Ribbon payload (224 bytes = 14 x 16B blocks, alignas(16)).
struct alignas(16) SPsyRibbonRenderModuleDesc
{
  // Offset 0 (16B): Linear HDR RGBA tint multiplied against Particle.Color.
  core::math::Vec4 m_v4ColorTint = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);

  // Offset 16 (16B): Ribbon width scale, minimum width clamp, softFadeDistance, alphaCutoff.
  float m_fWidthScale = 1.0f;
  float m_fMinWidth = 0.0f;
  float m_fSoftFadeDistance = 0.0f;
  float m_fAlphaCutoff = 0.5f;

  // Offset 32 (16B): Longitudinal (U) & transverse (V) UV scale and offset.
  float m_fUvScaleU = 1.0f;
  float m_fUvOffsetU = 0.0f;
  float m_fUvScaleV = 1.0f;
  float m_fUvOffsetV = 0.0f;

  // Offset 48 (16B): Pre-hashed texture AssetID, optional Bindless override, lightingWrap.
  assets::AssetID m_uTextureAssetId = assets::kInvalidAssetID;
  uint32_t m_uTextureBindlessIndex = render::kInvalidBindlessIndex;
  float m_fLightingWrap = kPsyDefaultLightingWrap;

  // Offset 64 (16B): Blend mode, culling, soft particles, sRGB, Lit, UV tiling mode, sort controls.
  EPsyBlendMode m_eBlendMode = EPsyBlendMode::AlphaBlend;
  bool m_bDoubleSided = true;
  bool m_bEnableSoftParticles = false;
  bool m_bSrgbTexture = true;
  bool m_bLit = false;
  bool m_bTileUvByDistance = false;
  uint8_t m_uPad0 = 0u;
  uint8_t m_uPad1 = 0u;
  int32_t m_iSortPriority = 0;
  float m_fSortBias = 0.0f;

  // Offset 80 (16B): Reserved for future ribbon tapering / face modes.
  uint32_t m_uReserved0 = 0u;
  uint32_t m_uReserved1 = 0u;
  uint32_t m_uReserved2 = 0u;
  uint32_t m_uReserved3 = 0u;

  // Offset 96 (128B): Null-terminated normalized virtual texture path.
  char m_acTexturePath[kMaxPsyRenderTexturePathLength]{};

  void SetTexturePath(std::string_view _svVirtualPath) noexcept
  {
    std::memset(m_acTexturePath, 0, sizeof(m_acTexturePath));
    if (_svVirtualPath.empty())
    {
      m_uTextureAssetId = assets::kInvalidAssetID;
      return;
    }
    const std::string sNormalized = assets::NormalizeAssetPath(_svVirtualPath);
    if (sNormalized.empty())
    {
      m_uTextureAssetId = assets::kInvalidAssetID;
      return;
    }
    const size_t uCopyLen = std::min(sNormalized.size(), kMaxPsyRenderTexturePathLength - 1u);
    std::memcpy(m_acTexturePath, sNormalized.data(), uCopyLen);
    m_acTexturePath[uCopyLen] = '\0';
    m_uTextureAssetId = assets::HashAssetPath(std::string_view(m_acTexturePath, uCopyLen));
  }

  [[nodiscard]] std::string_view GetTexturePath() const noexcept
  {
    return std::string_view(m_acTexturePath);
  }

  [[nodiscard]] constexpr bool IsSoftParticlesActive() const noexcept
  {
    return IsTransparentPsyBlendMode(m_eBlendMode) &&
           (m_bEnableSoftParticles || (m_fSoftFadeDistance > kPsyMinSoftFadeDistance));
  }
};

static_assert(sizeof(SPsyRibbonRenderModuleDesc) == 224u,
              "SPsyRibbonRenderModuleDesc must be 224 bytes (14 x 16B blocks).");
static_assert(alignof(SPsyRibbonRenderModuleDesc) == 16u,
              "SPsyRibbonRenderModuleDesc must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyRibbonRenderModuleDesc>,
              "SPsyRibbonRenderModuleDesc must be trivially copyable.");
static_assert(std::is_trivially_destructible_v<SPsyRibbonRenderModuleDesc>,
              "SPsyRibbonRenderModuleDesc must be trivially destructible.");
static_assert(std::is_standard_layout_v<SPsyRibbonRenderModuleDesc>,
              "SPsyRibbonRenderModuleDesc must have standard layout.");
static_assert(offsetof(SPsyRibbonRenderModuleDesc, m_v4ColorTint) == 0u);
static_assert(offsetof(SPsyRibbonRenderModuleDesc, m_fWidthScale) == 16u);
static_assert(offsetof(SPsyRibbonRenderModuleDesc, m_fUvScaleU) == 32u);
static_assert(offsetof(SPsyRibbonRenderModuleDesc, m_uTextureAssetId) == 48u);
static_assert(offsetof(SPsyRibbonRenderModuleDesc, m_eBlendMode) == 64u);
static_assert(offsetof(SPsyRibbonRenderModuleDesc, m_acTexturePath) == 96u);

// -----------------------------------------------------------------------------
// Mesh & Ribbon Packing and Binding Adapters (Zero Per-Frame Allocations)
// -----------------------------------------------------------------------------

[[nodiscard]] uint32_t PackPsyMeshParticles(
    const SPsyMeshRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    SGpuParticleMeshInstanceData* _pOutBuffer,
    uint32_t _uMaxOutInstances) noexcept;

[[nodiscard]] uint32_t PackPsyMeshParticlesSorted(
    const SPsyMeshRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    const core::math::Vec3& _rv3CameraPos,
    uint32_t _uResolvedBindlessTexIndex,
    SPsySortKey* _pSortScratch,
    uint32_t _uSortScratchCapacity,
    SGpuParticleMeshInstanceData* _pOutBuffer,
    uint32_t _uMaxOutInstances) noexcept;

// Packs chronological ribbon nodes across _roActiveSpans (1-2 spans from RingBufferFIFO),
// computing smoothed tangents, per-ribbon UVs, and strict kGpuRibbonFlagConnectNext cuts by ribbonId
// and dead/hidden gaps. Zero heap allocations, zero NaNs.
[[nodiscard]] uint32_t PackPsyRibbonNodes(
    const SPsyRibbonRenderModuleDesc& _roModuleDesc,
    const CParticleStorage& _roStorage,
    const SActiveSpans& _roActiveSpans,
    ESimulationSpace _eEffectiveSimSpace,
    const core::math::Mat4& _rm4WorldTransform,
    uint32_t _uResolvedBindlessTexIndex,
    SGpuParticleRibbonNodeData* _pOutBuffer,
    uint32_t _uMaxOutNodes,
    uint32_t* _pOutConnectedSegmentCount = nullptr) noexcept;

uint32_t PackPsyMeshRenderData(
    const void* _pRenderPayload,
    const SParticleRenderPackContext& _roCtx) noexcept;

[[nodiscard]] inline SParticleRenderBinding MakePsyMeshRenderBinding(
    const SPsyMeshRenderModuleDesc* _pDesc) noexcept
{
  return SParticleRenderBinding{&PackPsyMeshRenderData, _pDesc};
}

[[nodiscard]] inline const SPsyMeshRenderModuleDesc* TryGetMeshRenderModuleDesc(
    const SParticleRenderBinding& _roBinding) noexcept
{
  if ((_roBinding.m_pfncPack == &PackPsyMeshRenderData) && (_roBinding.m_pPayload != nullptr))
  {
    return static_cast<const SPsyMeshRenderModuleDesc*>(_roBinding.m_pPayload);
  }
  return nullptr;
}

uint32_t PackPsyRibbonRenderData(
    const void* _pRenderPayload,
    const SParticleRenderPackContext& _roCtx) noexcept;

[[nodiscard]] inline SParticleRenderBinding MakePsyRibbonRenderBinding(
    const SPsyRibbonRenderModuleDesc* _pDesc) noexcept
{
  return SParticleRenderBinding{&PackPsyRibbonRenderData, _pDesc};
}

[[nodiscard]] inline const SPsyRibbonRenderModuleDesc* TryGetRibbonRenderModuleDesc(
    const SParticleRenderBinding& _roBinding) noexcept
{
  if ((_roBinding.m_pfncPack == &PackPsyRibbonRenderData) && (_roBinding.m_pPayload != nullptr))
  {
    return static_cast<const SPsyRibbonRenderModuleDesc*>(_roBinding.m_pPayload);
  }
  return nullptr;
}

} // namespace psy
