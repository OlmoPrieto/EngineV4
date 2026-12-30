#include <metal_stdlib>
using namespace metal;

#ifndef ENGINEV4_BINDLESS
#define ENGINEV4_BINDLESS 1
#endif

// MSL twin of psy_particle.vert / psy_particle.frag (F6-03a, PLAN_PSY.md §5.1).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Binding contract used by MetalDevice.mm:
//   buffer(1) : storage buffer slot 0 (const device GpuParticleRenderData* pParticles)
//   buffer(8) : push constants (PsyParticlePush, 128 bytes)
//   buffer(9) : global bindless texture table (BindlessTextureEntry[])

constant uint kInvalidBindlessIndex = 0xFFFFFFFFu;
constant uint kFlagAlphaTest = 1u << 3u;
constant uint kFlagSoftParticles = 1u << 4u;
constant uint kFlagPremultipliedRgb = 1u << 5u;
constant float kMinDepthLinearizeDenom = 1e-7f;
constant float kMinSoftFadeDistance = 1e-5f;

struct GpuParticleRenderData
{
  float4 v4PositionAndRoll; // xyz = world center (RH Y-Up, meters), w = 2D roll (radians CCW)
  float4 v4Color;           // rgb = linear HDR color, a = linear opacity [0, 1]
  float4 v4SizeAndFade;     // x = width, y = height, z = softFadeDistance, w = alphaCutoff
  float4 v4UvRect;          // (uOffset, vOffset, uScale, vScale)
  uint uTextureIndex;
  uint uRenderFlags;
  uint uAuxData0;
  uint uParticleId;
};

struct PsyParticlePush
{
  float4x4 m4ViewProj;
  float4 v4CameraRightAndProj22;    // xyz = normalized CameraRight, w = Reverse-Z proj22
  float4 v4CameraUpAndProj32;       // xyz = normalized CameraUp, w = Reverse-Z proj32
  float4 v4CameraPosAndAlphaCutoff; // xyz = CameraPos, w = batch alphaCutoff fallback
  uint uParticleOffset;
  uint uParticleCount;
  uint uIndexCountPerSprite;
  uint uDepthTextureIndex;
};

#if ENGINEV4_BINDLESS
struct BindlessTextureEntry
{
  texture2d<float> oTexture [[id(0)]];
  sampler oSampler          [[id(1)]];
};
#endif

struct PsyParticleOut
{
  float4 v4Position [[position]];
  float4 v4Color;
  float2 v2Uv;
  float2 v2FadeAndCutoff;
  uint uTexIndex [[flat]];
  uint uRenderFlags [[flat]];
};

static inline float LinearizeReverseZDepth(float fZNdc, float fProj22, float fProj32)
{
  const float fClampedNdc = clamp(fZNdc, 0.0f, 1.0f);
  const float fSafeNum = max(fProj32, 0.0f);
  const float fSafeDen = max(fClampedNdc + fProj22, kMinDepthLinearizeDenom);
  return fSafeNum / fSafeDen;
}

static inline float ComputeSoftParticleFade(float fSceneLinearDepth,
                                            float fParticleLinearDepth,
                                            float fSoftFadeDistance)
{
  if (fSoftFadeDistance <= kMinSoftFadeDistance)
  {
    return 1.0f;
  }
  const float fDepthDelta = fSceneLinearDepth - fParticleLinearDepth;
  if (fDepthDelta <= 0.0f)
  {
    return 0.0f;
  }
  const float fT = clamp(fDepthDelta / fSoftFadeDistance, 0.0f, 1.0f);
  return fT * fT * (3.0f - 2.0f * fT);
}

constant uint kQuadIndices[6] = {0u, 1u, 2u, 0u, 2u, 3u};
constant float2 kQuadPositions[4] = {
  float2(-0.5f, -0.5f),
  float2( 0.5f, -0.5f),
  float2( 0.5f,  0.5f),
  float2(-0.5f,  0.5f)
};
constant float2 kQuadUvs[4] = {
  float2(0.0f, 1.0f),
  float2(1.0f, 1.0f),
  float2(1.0f, 0.0f),
  float2(0.0f, 0.0f)
};

vertex PsyParticleOut PsyParticleVertexMain(
    uint uVertexId [[vertex_id]],
    const device GpuParticleRenderData *pParticles [[buffer(1)]],
    constant PsyParticlePush &oPush [[buffer(8)]])
{
  const uint uStride = max(oPush.uIndexCountPerSprite, 3u);
  const uint uLocalSpriteIndex = uVertexId / uStride;
  const uint uLocalVertexIndex = uVertexId % uStride;

  PsyParticleOut out;
  if (uLocalSpriteIndex >= oPush.uParticleCount)
  {
    out.v4Position = float4(0.0f, 0.0f, -2.0f, 1.0f);
    out.v4Color = float4(0.0f);
    out.v2Uv = float2(0.0f);
    out.v2FadeAndCutoff = float2(0.0f);
    out.uTexIndex = kInvalidBindlessIndex;
    out.uRenderFlags = 0u;
    return out;
  }

  const GpuParticleRenderData oP = pParticles[oPush.uParticleOffset + uLocalSpriteIndex];
  const uint uCornerIndex = (uLocalVertexIndex < 6u) ? kQuadIndices[uLocalVertexIndex] : 0u;
  const float2 v2LocalCorner = kQuadPositions[uCornerIndex];
  const float2 v2LocalUv = kQuadUvs[uCornerIndex];

  const float fRoll = oP.v4PositionAndRoll.w;
  const float fCos = cos(fRoll);
  const float fSin = sin(fRoll);
  const float2 v2Rotated = float2(
    v2LocalCorner.x * fCos - v2LocalCorner.y * fSin,
    v2LocalCorner.x * fSin + v2LocalCorner.y * fCos
  );

  const float3 v3CamRight = oPush.v4CameraRightAndProj22.xyz;
  const float3 v3CamUp = oPush.v4CameraUpAndProj32.xyz;
  const float fWidth = max(oP.v4SizeAndFade.x, 0.0f);
  const float fHeight = max(oP.v4SizeAndFade.y, 0.0f);
  const float3 v3WorldPos =
      oP.v4PositionAndRoll.xyz + v3CamRight * (v2Rotated.x * fWidth) + v3CamUp * (v2Rotated.y * fHeight);

  out.v4Position = oPush.m4ViewProj * float4(v3WorldPos, 1.0f);
  out.v4Color = oP.v4Color;
  out.v2Uv = oP.v4UvRect.xy + v2LocalUv * oP.v4UvRect.zw;
  out.v2FadeAndCutoff = oP.v4SizeAndFade.zw;
  out.uTexIndex = oP.uTextureIndex;
  out.uRenderFlags = oP.uRenderFlags;
  return out;
}

fragment float4 PsyParticleFragmentMain(
    PsyParticleOut in [[stage_in]],
    constant PsyParticlePush &oPush [[buffer(8)]],
#if ENGINEV4_BINDLESS
    const device BindlessTextureEntry *pBindlessTextures [[buffer(9)]])
#else
    texture2d<float> tSprite [[texture(0)]],
    sampler sSprite [[sampler(0)]],
    texture2d<float> tDepth [[texture(1)]],
    sampler sDepth [[sampler(1)]])
#endif
{
  float4 v4TexSample = float4(1.0f);
#if ENGINEV4_BINDLESS
  if (in.uTexIndex != kInvalidBindlessIndex)
  {
    const device BindlessTextureEntry &oEntry = pBindlessTextures[in.uTexIndex];
    v4TexSample = oEntry.oTexture.sample(oEntry.oSampler, in.v2Uv);
  }
#else
  v4TexSample = tSprite.sample(sSprite, in.v2Uv);
#endif

  float4 v4FinalColor = v4TexSample * in.v4Color;

  if ((in.uRenderFlags & kFlagAlphaTest) != 0u)
  {
    const float fCutoff =
        (in.v2FadeAndCutoff.y > 0.0f) ? in.v2FadeAndCutoff.y : oPush.v4CameraPosAndAlphaCutoff.w;
    if (v4FinalColor.a < fCutoff)
    {
      discard_fragment();
    }
  }

  const float fSoftFadeDistance = in.v2FadeAndCutoff.x;
  if (((in.uRenderFlags & kFlagSoftParticles) != 0u) &&
      (fSoftFadeDistance > kMinSoftFadeDistance))
  {
#if ENGINEV4_BINDLESS
    if (oPush.uDepthTextureIndex != kInvalidBindlessIndex)
    {
      const device BindlessTextureEntry &oDepthEntry = pBindlessTextures[oPush.uDepthTextureIndex];
      const uint uDepthW = oDepthEntry.oTexture.get_width();
      const uint uDepthH = oDepthEntry.oTexture.get_height();
      if (uDepthW > 0u && uDepthH > 0u)
      {
        const uint2 v2Pixel = uint2(
          clamp(uint(max(in.v4Position.x, 0.0f)), 0u, uDepthW - 1u),
          clamp(uint(max(in.v4Position.y, 0.0f)), 0u, uDepthH - 1u)
        );
        const float fSceneDepthNdc = oDepthEntry.oTexture.read(v2Pixel, 0u).r;
        const float fProj22 = oPush.v4CameraRightAndProj22.w;
        const float fProj32 = oPush.v4CameraUpAndProj32.w;
        const float fSceneLinear = LinearizeReverseZDepth(fSceneDepthNdc, fProj22, fProj32);
        const float fParticleLinear = LinearizeReverseZDepth(in.v4Position.z, fProj22, fProj32);
        v4FinalColor.a *= ComputeSoftParticleFade(fSceneLinear, fParticleLinear, fSoftFadeDistance);
      }
    }
#else
    const uint uDepthW = tDepth.get_width();
    const uint uDepthH = tDepth.get_height();
    if (uDepthW > 0u && uDepthH > 0u)
    {
      const uint2 v2Pixel = uint2(
        clamp(uint(max(in.v4Position.x, 0.0f)), 0u, uDepthW - 1u),
        clamp(uint(max(in.v4Position.y, 0.0f)), 0u, uDepthH - 1u)
      );
      const float fSceneDepthNdc = tDepth.read(v2Pixel, 0u).r;
      const float fProj22 = oPush.v4CameraRightAndProj22.w;
      const float fProj32 = oPush.v4CameraUpAndProj32.w;
      const float fSceneLinear = LinearizeReverseZDepth(fSceneDepthNdc, fProj22, fProj32);
      const float fParticleLinear = LinearizeReverseZDepth(in.v4Position.z, fProj22, fProj32);
      v4FinalColor.a *= ComputeSoftParticleFade(fSceneLinear, fParticleLinear, fSoftFadeDistance);
    }
#endif
  }

  if ((in.uRenderFlags & kFlagPremultipliedRgb) != 0u)
  {
    v4FinalColor.rgb *= v4FinalColor.a;
  }

  return v4FinalColor;
}
