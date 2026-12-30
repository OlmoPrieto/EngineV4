#pragma once

#include "assets/AssetTypes.h"
#include "core/math/Mat4.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/PsyTypes.h"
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

// -----------------------------------------------------------------------------
// Blend Modes & Per-Particle Render Flags
// -----------------------------------------------------------------------------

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
// Bits [0..2]: EPsyBlendMode (0..4).
// Bit 3      : AlphaTest discard enabled (discard fragment when finalAlpha < alphaCutoff).
// Bit 4      : Soft-particle depth fade enabled (when softFadeDistance > 0 and depth texture is valid).
// Bit 5      : Premultiplied RGB output convention in fragment shader (rgb *= finalAlpha when needed).
inline constexpr uint32_t kGpuParticleBlendModeMask = 0x7u;
inline constexpr uint32_t kGpuParticleFlagAlphaTest = 1u << 3u;
inline constexpr uint32_t kGpuParticleFlagSoftParticles = 1u << 4u;
inline constexpr uint32_t kGpuParticleFlagPremultipliedRgb = 1u << 5u;

[[nodiscard]] constexpr uint32_t PackGpuParticleRenderFlags(
    EPsyBlendMode _eBlendMode,
    bool _bSoftParticles) noexcept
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
  return uFlags;
}

// -----------------------------------------------------------------------------
// GPU SSBO & Push Constant Layouts (Strict 16-Byte Blocks: C++ / std430 / MSL)
// -----------------------------------------------------------------------------

// Per-particle GPU render payload (80 bytes = 5 x 16-byte Vec4/uvec4 blocks, alignas(16)).
//
// Binary parity & GPU-Driven invariants:
// - Strictly packed in 16-byte registers (zero loose vec3/float3 fields) so C++, GLSL std430,
//   and Metal MSL share exact byte-for-byte offsets without hidden compiler padding.
// - Uploaded via persistently-mapped ring SSBO (BufferDesc::ring = true, F0-03) on CPU in F6-03a,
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

  // Block 3 (offset 48, 16B): (uOffset, vOffset, uScale, vScale) mapping local [0, 1]^2 quad UV
  //                           to final texture UV = uvRect.xy + localUv * uvRect.zw.
  core::math::Vec4 m_v4UvRect = core::math::Vec4(0.0f, 0.0f, 1.0f, 1.0f);

  // Block 4 (offset 64, 16B — uvec4 / uint4):
  //   m_uTextureIndex : Global Bindless texture index (render::kInvalidBindlessIndex -> white fallback).
  //   m_uRenderFlags  : Packed EPsyBlendMode + kGpuParticleFlag* bits.
  //   m_uAuxData0     : Reserved 32-bit topology/geometry slot for GPU pipeline / F6-05b (0 in F6-03a).
  //   m_uParticleId   : Stable monotonic ParticleID (deterministic shader hash & F6-05b GPU persistence).
  uint32_t m_uTextureIndex = render::kInvalidBindlessIndex;
  uint32_t m_uRenderFlags = 0u;
  uint32_t m_uAuxData0 = 0u;
  uint32_t m_uParticleId = 0u;
};

using GpuParticleRenderData = SGpuParticleRenderData;

static_assert(sizeof(SGpuParticleRenderData) == 80u,
              "SGpuParticleRenderData must be exactly 80 bytes (5 x 16B blocks).");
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
// RenderModule:Sprite Compiled Descriptor & Multi-Module SoA Packing Contract
// -----------------------------------------------------------------------------

// Self-contained, trivially copyable RenderModule:Sprite payload (208 bytes, alignas(16)) allocated
// inside CParticleSystemAsset's 16B-aligned compiled payload arena (m_vctCompiledPayloads).
//
// Multiple RenderModules per ParticleSet:
// - A single SParticleSetAssetDesc may bind 1..N SPsySpriteRenderModuleDesc entries in m_vctRenderPackers
//   (for example: an AlphaTest core sprite + an Additive glow halo reading the same CParticleStorage).
// - Each module independently selects its blend mode (routing to Opaque/AlphaTest or Transparent pass),
//   culling mode, Bindless texture, UV rect, color/size multipliers, alphaCutoff, softFadeDistance, and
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

  // Offset 64 (16B): Pass routing, culling, soft-fade toggle, and texture color space + explicit padding.
  EPsyBlendMode m_eBlendMode = EPsyBlendMode::AlphaBlend;
  bool m_bDoubleSided = true;
  bool m_bEnableSoftParticles = false;
  bool m_bSrgbTexture = true;
  uint8_t m_auPad[12]{};

  // Offset 80 (128B): Null-terminated normalized virtual texture path ("" when untextured / procedural white).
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

static_assert(sizeof(SPsySpriteRenderModuleDesc) == 208u,
              "SPsySpriteRenderModuleDesc must be 208 bytes (13 x 16B blocks).");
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
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_auPad) == 68u);
static_assert(offsetof(SPsySpriteRenderModuleDesc, m_acTexturePath) == 80u);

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
    uint32_t _uMaxOutParticles) noexcept;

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

// Compiles declarative EPsyModuleStage::Render ("Sprite" / "RenderSprite") SPsyModuleDesc entries
// across all ParticleSets of _roAsset into _roAsset's 16B-aligned compiled payload arena and appends
// MakePsySpriteRenderBinding entries to each set's m_vctRenderPackers (supporting multiple RenderModules
// per ParticleSet). Also invoked automatically by BindDeclarativeModules().
[[nodiscard]] bool BindPsyRenderModules(CParticleSystemAsset& _roAsset) noexcept;

} // namespace psy
