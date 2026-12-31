#include <metal_stdlib>
using namespace metal;

#ifndef ENGINEV4_BINDLESS
#define ENGINEV4_BINDLESS 1
#endif

// MSL twin of psy_particle.vert / psy_particle.frag (F6-03a + F6-03b + F6-03c, PLAN_PSY.md §5.1-5.3).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Binding contract used by MetalDevice.mm:
//   buffer(1) : storage buffer slot 0 (const device GpuParticleRenderData* pParticles, 128B/particle)
//   buffer(2) : storage buffer slot 1 (const device GpuParticleCutout* pCutouts, 80B/cutout, entry 0 = quad)
//   buffer(3) : storage buffer slot 2 (const device GpuLightSceneData& oLightScene, F3-02 global lights)
//   buffer(8) : push constants (PsyParticlePush, 128 bytes)
//   buffer(9) : global bindless texture table (BindlessTextureEntry[])

constant uint kInvalidBindlessIndex = 0xFFFFFFFFu;
constant uint kMaxPointLights = 64u;
constant uint kLightSceneDirEnabledBit = 1u;

constant uint kFlagAlphaTest = 1u << 3u;
constant uint kFlagSoftParticles = 1u << 4u;
constant uint kFlagPremultipliedRgb = 1u << 5u;
constant uint kFlagLit = 1u << 6u;
constant uint kFlagFlipbookBlend = 1u << 7u;

constant uint kBillboardShift = 8u;
constant uint kBillboardMask = 3u;
constant uint kBillboardCameraFacing = 0u;
constant uint kBillboardVelocityAligned = 1u;
constant uint kBillboardWorldAligned = 2u;
constant uint kBillboardAxial = 3u;

constant uint kProcShapeShift = 10u;
constant uint kProcShapeMask = 7u;
constant uint kProcSoftCircle = 1u;
constant uint kProcRing = 2u;
constant uint kProcSpark4Point = 3u;
constant uint kProcNoiseDissolve = 4u;

constant float kMinDepthLinearizeDenom = 1e-7f;
constant float kMinSoftFadeDistance = 1e-5f;

struct GpuParticleRenderData
{
  float4 v4PositionAndRoll;    // xyz = world center (RH Y-Up, meters), w = 2D roll (radians CCW)
  float4 v4Color;              // rgb = linear HDR color, a = linear opacity [0, 1]
  float4 v4SizeAndFade;        // x = width, y = height, z = softFadeDistance, w = alphaCutoff
  float4 v4UvRect;             // Frame 0 UV rect (uOffset, vOffset, uScale, vScale)
  uint uTextureIndex;
  uint uRenderFlags;
  uint uAuxData0;              // Low 16 bits: encoded Lit wrap diffuse (0 = default 0.5); High 16 bits: cutout index
  uint uParticleId;
  float4 v4AxisAndBlend;       // xyz = velocity / worldNormal / axialAxis, w = flipbook frameBlend [0..1]
  float4 v4UvRectNext;         // Frame 1 UV rect (uOffset1, vOffset1, uScale1, vScale1)
  float4 v4PivotAndProcParams; // xy = local pivot, z = procParam0, w = procParam1
};

struct GpuParticleCutout
{
  float4 av4PackedUvs[4];      // Each float4 packs 2 UV vertices: xy = v[2k], zw = v[2k+1]
  uint uVertexCount;           // 3..8
  uint uIndexCount;            // (uVertexCount - 2) * 3
  uint uReserved0;
  uint uReserved1;
};

struct GpuDirectionalLight
{
  float4 v4DirectionIntensity; // xyz = normalized direction toward light (L), w = intensity
  float4 v4ColorFlags;         // xyz = linear RGB color, w = reserved
};

struct GpuPointLight
{
  float4 v4PositionRadius; // xyz = world position, w = attenuation radius
  float4 v4ColorIntensity; // xyz = linear RGB color, w = intensity
};

struct GpuLightSceneData
{
  GpuDirectionalLight oDirectionalLight;
  float4 v4AmbientColorIntensity; // xyz = linear ambient RGB, w = intensity
  uint uPointLightCount;
  uint uFlags;
  uint uReserved0;
  uint uReserved1;
  GpuPointLight aPointLights[kMaxPointLights];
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
  float2 v2LocalUv;
  float2 v2FadeAndCutoff;
  uint uTexIndex [[flat]];
  uint uRenderFlags [[flat]];
  float3 v3WorldPos;
  float3 v3WorldNormal;
  float4 v4UvRect0 [[flat]];
  float4 v4UvRect1 [[flat]];
  float4 v4ProcAndBlend [[flat]]; // x=param0, y=param1, z=frameBlend, w=lightingWrap
  uint uParticleId [[flat]];
};

static inline float3 SafeNormalize(float3 v, float3 v3Fallback)
{
  const float fLenSq = dot(v, v);
  if (fLenSq > 1e-10f)
  {
    return v * rsqrt(fLenSq);
  }
  return v3Fallback;
}

static inline float UnpackLightingWrap(uint uAuxData0)
{
  const uint uEncoded = uAuxData0 & 0xFFFFu;
  if (uEncoded == 0u)
  {
    return 0.5f;
  }
  return float(uEncoded - 1u) / 65534.0f;
}

static inline void ComputeBillboardBasis(
    uint uMode,
    float3 v3WorldCenter,
    float3 v3AxisOrVel,
    float3 v3RawCamRight,
    float3 v3RawCamUp,
    float3 v3CamPos,
    thread float3 &v3BasisRight,
    thread float3 &v3BasisUp,
    thread float3 &v3BasisNormal)
{
  const float3 v3CamRight = SafeNormalize(v3RawCamRight, float3(1.0f, 0.0f, 0.0f));
  const float3 v3CamUp = SafeNormalize(v3RawCamUp, float3(0.0f, 1.0f, 0.0f));
  const float3 v3CamBack = SafeNormalize(cross(v3CamRight, v3CamUp), float3(0.0f, 0.0f, 1.0f));
  const float3 v3ToCam = SafeNormalize(v3CamPos - v3WorldCenter, v3CamBack);

  if (uMode == kBillboardVelocityAligned)
  {
    const float fVelLenSq = dot(v3AxisOrVel, v3AxisOrVel);
    if (fVelLenSq <= 1e-8f)
    {
      v3BasisRight = v3CamRight;
      v3BasisUp = v3CamUp;
      v3BasisNormal = v3CamBack;
      return;
    }

    const float3 v3Up = v3AxisOrVel * rsqrt(fVelLenSq);
    float3 v3RawRight = cross(v3Up, v3ToCam);
    if (dot(v3RawRight, v3RawRight) <= 1e-8f)
    {
      v3RawRight = cross(v3Up, v3CamUp);
    }
    if (dot(v3RawRight, v3RawRight) <= 1e-8f)
    {
      v3RawRight = cross(v3Up, v3CamRight);
    }
    if (dot(v3RawRight, v3RawRight) <= 1e-8f)
    {
      const float3 v3Ref = (abs(v3Up.y) < 0.99f) ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
      v3RawRight = cross(v3Up, v3Ref);
    }

    v3BasisRight = SafeNormalize(v3RawRight, v3CamRight);
    v3BasisUp = v3Up;
    v3BasisNormal = SafeNormalize(cross(v3BasisRight, v3BasisUp), v3ToCam);
    return;
  }

  if (uMode == kBillboardWorldAligned)
  {
    const float3 v3Normal = SafeNormalize(v3AxisOrVel, float3(0.0f, 1.0f, 0.0f));
    const float3 v3Ref = (abs(v3Normal.y) < 0.99f) ? float3(0.0f, 1.0f, 0.0f) : float3(0.0f, 0.0f, -1.0f);
    v3BasisRight = SafeNormalize(cross(v3Ref, v3Normal), float3(1.0f, 0.0f, 0.0f));
    v3BasisUp = SafeNormalize(cross(v3Normal, v3BasisRight), float3(0.0f, 0.0f, -1.0f));
    v3BasisNormal = v3Normal;
    return;
  }

  if (uMode == kBillboardAxial)
  {
    const float3 v3Up = SafeNormalize(v3AxisOrVel, float3(0.0f, 1.0f, 0.0f));
    float3 v3RawRight = cross(v3Up, v3ToCam);
    if (dot(v3RawRight, v3RawRight) <= 1e-8f)
    {
      v3RawRight = cross(v3Up, v3CamUp);
    }
    if (dot(v3RawRight, v3RawRight) <= 1e-8f)
    {
      v3RawRight = cross(v3Up, v3CamRight);
    }
    if (dot(v3RawRight, v3RawRight) <= 1e-8f)
    {
      const float3 v3Ref = (abs(v3Up.y) < 0.99f) ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
      v3RawRight = cross(v3Up, v3Ref);
    }

    v3BasisRight = SafeNormalize(v3RawRight, v3CamRight);
    v3BasisUp = v3Up;
    v3BasisNormal = SafeNormalize(cross(v3BasisRight, v3BasisUp), v3ToCam);
    return;
  }

  // Default: kBillboardCameraFacing
  v3BasisRight = v3CamRight;
  v3BasisUp = v3CamUp;
  v3BasisNormal = v3CamBack;
}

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

static inline float2 ClampFlipbookCellUv(float2 v2LocalUv, float4 v4UvRect, float2 v2TexSize)
{
  const float2 v2RawUv = v4UvRect.xy + v2LocalUv * v4UvRect.zw;
  if (v2TexSize.x <= 0.0f || v2TexSize.y <= 0.0f)
  {
    return v2RawUv;
  }
  const float2 v2P0 = v4UvRect.xy;
  const float2 v2P1 = v4UvRect.xy + v4UvRect.zw;
  const float2 v2Min = min(v2P0, v2P1);
  const float2 v2Max = max(v2P0, v2P1);
  const float2 v2HalfTexel = float2(0.5f) / v2TexSize;
  const float2 v2Inset = min(v2HalfTexel, (v2Max - v2Min) * 0.5f);
  return clamp(v2RawUv, v2Min + v2Inset, v2Max - v2Inset);
}

static inline float Hash21(float2 p)
{
  float3 p3 = fract(float3(p.x, p.y, p.x) * 0.1031f);
  p3 += dot(p3, p3.yzx + 33.33f);
  return fract((p3.x + p3.y) * p3.z);
}

static inline float ValueNoise2D(float2 p)
{
  const float2 i = floor(p);
  const float2 f = fract(p);
  const float2 u = f * f * (3.0f - 2.0f * f);
  const float a = Hash21(i);
  const float b = Hash21(i + float2(1.0f, 0.0f));
  const float c = Hash21(i + float2(0.0f, 1.0f));
  const float d = Hash21(i + float2(1.0f, 1.0f));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

static inline float EvaluateProceduralShape(uint uShape,
                                            float2 v2LocalUv,
                                            float fParam0,
                                            float fParam1,
                                            uint uParticleId)
{
  const float2 v2Centered = (v2LocalUv - float2(0.5f)) * 2.0f;
  const float fR = length(v2Centered);
  const float fAa = max(fwidth(fR), 1e-4f);

  if (uShape == kProcSoftCircle)
  {
    const float fSoftness = clamp(fParam0, 0.01f, 1.0f);
    const float fOuterRadius = clamp(fParam1, 0.05f, 1.0f);
    const float fInner = max(fOuterRadius - fSoftness, 0.0f);
    const float fEdge0 = min(fInner, fOuterRadius - fAa);
    return clamp(1.0f - smoothstep(fEdge0, fOuterRadius, fR), 0.0f, 1.0f);
  }

  if (uShape == kProcRing)
  {
    const float fInnerRadius = clamp(fParam0, 0.0f, 0.95f);
    const float fEdgeSoftness = max(clamp(fParam1, 0.01f, 0.5f), fAa);
    const float fOuterStart = max(1.0f - fEdgeSoftness, fInnerRadius);
    const float fOuterEdge = 1.0f - smoothstep(fOuterStart, 1.0f, fR);
    const float fInnerEdge = smoothstep(max(fInnerRadius - fEdgeSoftness, 0.0f),
                                        min(fInnerRadius + fEdgeSoftness, 1.0f),
                                        fR);
    return clamp(fOuterEdge * fInnerEdge, 0.0f, 1.0f);
  }

  if (uShape == kProcSpark4Point)
  {
    const float fSharpness = clamp(fParam0, 1.0f, 32.0f);
    const float fCoreRadius = max(clamp(fParam1, 0.05f, 0.8f), fAa);
    const float2 v2A = abs(v2Centered);
    const float fRadialFade = 1.0f - smoothstep(0.65f, 1.0f, fR);
    const float fSpikeX = exp(-v2A.y * fSharpness) * (1.0f - smoothstep(0.0f, 1.0f, v2A.x));
    const float fSpikeY = exp(-v2A.x * fSharpness) * (1.0f - smoothstep(0.0f, 1.0f, v2A.y));
    const float fCore = 1.0f - smoothstep(0.0f, fCoreRadius, fR);
    return clamp(max(fCore, max(fSpikeX, fSpikeY)) * fRadialFade, 0.0f, 1.0f);
  }

  if (uShape == kProcNoiseDissolve)
  {
    const float fThreshold = clamp(fParam0, 0.0f, 1.0f);
    const float fNoiseScale = clamp(fParam1, 0.5f, 32.0f);
    const float2 v2SeedOffset = float2(
        float(uParticleId & 255u) * 0.37f,
        float((uParticleId >> 8u) & 255u) * 0.73f);
    const float2 v2Np = v2LocalUv * fNoiseScale + v2SeedOffset;
    const float fN = ValueNoise2D(v2Np) * 0.6667f +
                     ValueNoise2D(v2Np * 2.03f + float2(17.1f, 31.7f)) * 0.3333f;
    const float fRadial = 1.0f - smoothstep(0.55f, 1.0f, fR);
    const float fEdgeWidth = max(0.08f, fAa * 2.0f);
    return clamp(smoothstep(fThreshold - fEdgeWidth, fThreshold + fEdgeWidth, fN * fRadial), 0.0f, 1.0f);
  }

  return 1.0f;
}

static inline float3 EvaluateSpriteWrapLighting(float3 v3WorldPos,
                                                float3 v3WorldNormal,
                                                float fWrap,
                                                const device GpuLightSceneData &oLightScene)
{
  const float3 v3N = SafeNormalize(v3WorldNormal, float3(0.0f, 1.0f, 0.0f));
  const float fClampedWrap = clamp(fWrap, 0.0f, 1.0f);
  const float fInvOnePlusWrap = 1.0f / (1.0f + fClampedWrap);

  const float fAmbientIntensity = max(oLightScene.v4AmbientColorIntensity.w, 0.0f);
  float3 v3Lighting = oLightScene.v4AmbientColorIntensity.rgb * fAmbientIntensity;

  if ((oLightScene.uFlags & kLightSceneDirEnabledBit) != 0u)
  {
    const float3 v3L = SafeNormalize(oLightScene.oDirectionalLight.v4DirectionIntensity.xyz,
                                     float3(0.0f, 1.0f, 0.0f));
    const float fIntensity = max(oLightScene.oDirectionalLight.v4DirectionIntensity.w, 0.0f);
    const float fWrapDiff = clamp((dot(v3N, v3L) + fClampedWrap) * fInvOnePlusWrap, 0.0f, 1.0f);
    v3Lighting += oLightScene.oDirectionalLight.v4ColorFlags.rgb * (fIntensity * fWrapDiff);
  }

  const uint uPointCount = min(oLightScene.uPointLightCount, kMaxPointLights);
  for (uint i = 0u; i < uPointCount; ++i)
  {
    const GpuPointLight oPl = oLightScene.aPointLights[i];
    const float3 v3ToLight = oPl.v4PositionRadius.xyz - v3WorldPos;
    const float fDistSq = dot(v3ToLight, v3ToLight);
    const float fRadius = max(oPl.v4PositionRadius.w, 1e-4f);
    if (fDistSq < fRadius * fRadius)
    {
      const float fDist = sqrt(max(fDistSq, 1e-6f));
      const float3 v3L = v3ToLight / fDist;
      const float fFalloff = clamp(1.0f - (fDist / fRadius), 0.0f, 1.0f);
      const float fAttenuation = (fFalloff * fFalloff) / (fDistSq + 1.0f);
      const float fWrapDiff = clamp((dot(v3N, v3L) + fClampedWrap) * fInvOnePlusWrap, 0.0f, 1.0f);
      v3Lighting += oPl.v4ColorIntensity.rgb * (max(oPl.v4ColorIntensity.w, 0.0f) * fAttenuation * fWrapDiff);
    }
  }

  return v3Lighting;
}

constant uint kQuadIndices[6] = {0u, 1u, 2u, 0u, 2u, 3u};
constant float2 kQuadUvs[4] = {
  float2(0.0f, 1.0f),
  float2(1.0f, 1.0f),
  float2(1.0f, 0.0f),
  float2(0.0f, 0.0f)
};

static inline float2 FetchCutoutUv(const GpuParticleCutout oCutout, uint uPolyVertexIndex)
{
  const uint uSafeCount = clamp(oCutout.uVertexCount, 3u, 8u);
  const uint uClampedIdx = min(uPolyVertexIndex, uSafeCount - 1u);
  const float4 v4Packed = oCutout.av4PackedUvs[uClampedIdx >> 1u];
  return ((uClampedIdx & 1u) == 0u) ? v4Packed.xy : v4Packed.zw;
}

vertex PsyParticleOut PsyParticleVertexMain(
    uint uVertexId [[vertex_id]],
    const device GpuParticleRenderData *pParticles [[buffer(1)]],
    const device GpuParticleCutout *pCutouts [[buffer(2)]],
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
    out.v2LocalUv = float2(0.0f);
    out.v2FadeAndCutoff = float2(0.0f);
    out.uTexIndex = kInvalidBindlessIndex;
    out.uRenderFlags = 0u;
    out.v3WorldPos = float3(0.0f);
    out.v3WorldNormal = float3(0.0f, 1.0f, 0.0f);
    out.v4UvRect0 = float4(0.0f, 0.0f, 1.0f, 1.0f);
    out.v4UvRect1 = float4(0.0f, 0.0f, 1.0f, 1.0f);
    out.v4ProcAndBlend = float4(0.5f, 1.0f, 0.0f, 0.5f);
    out.uParticleId = 0u;
    return out;
  }

  const GpuParticleRenderData oP = pParticles[oPush.uParticleOffset + uLocalSpriteIndex];
  const uint uCutoutIndex = (oP.uAuxData0 >> 16u) & 0xFFFFu;
  float2 v2LocalUv;
  if (uCutoutIndex == 0u && uStride == 6u)
  {
    const uint uCornerIndex = (uLocalVertexIndex < 6u) ? kQuadIndices[uLocalVertexIndex] : 0u;
    v2LocalUv = kQuadUvs[uCornerIndex];
  }
  else
  {
    const GpuParticleCutout oCutout = pCutouts[uCutoutIndex];
    const uint uTriIndex = uLocalVertexIndex / 3u;
    const uint uTriCorner = uLocalVertexIndex % 3u;
    const uint uPolyVertexIndex = (uTriCorner == 0u) ? 0u : (uTriIndex + uTriCorner);
    v2LocalUv = FetchCutoutUv(oCutout, uPolyVertexIndex);
  }
  const float2 v2LocalCorner = float2(v2LocalUv.x - 0.5f, 0.5f - v2LocalUv.y);

  const uint uBillboardMode = (oP.uRenderFlags >> kBillboardShift) & kBillboardMask;
  float3 v3BasisRight;
  float3 v3BasisUp;
  float3 v3BasisNormal;
  ComputeBillboardBasis(
      uBillboardMode,
      oP.v4PositionAndRoll.xyz,
      oP.v4AxisAndBlend.xyz,
      oPush.v4CameraRightAndProj22.xyz,
      oPush.v4CameraUpAndProj32.xyz,
      oPush.v4CameraPosAndAlphaCutoff.xyz,
      v3BasisRight,
      v3BasisUp,
      v3BasisNormal);

  // Apply local pivot offset BEFORE 2D roll rotation and (width, height) scaling.
  const float2 v2Shifted = v2LocalCorner - oP.v4PivotAndProcParams.xy;
  const float fRoll = oP.v4PositionAndRoll.w;
  const float fCos = cos(fRoll);
  const float fSin = sin(fRoll);
  const float2 v2Rotated = float2(
    v2Shifted.x * fCos - v2Shifted.y * fSin,
    v2Shifted.x * fSin + v2Shifted.y * fCos
  );

  const float fWidth = max(oP.v4SizeAndFade.x, 0.0f);
  const float fHeight = max(oP.v4SizeAndFade.y, 0.0f);
  const float3 v3WorldPos =
      oP.v4PositionAndRoll.xyz + v3BasisRight * (v2Rotated.x * fWidth) + v3BasisUp * (v2Rotated.y * fHeight);

  out.v4Position = oPush.m4ViewProj * float4(v3WorldPos, 1.0f);
  out.v4Color = oP.v4Color;
  out.v2LocalUv = v2LocalUv;
  out.v2FadeAndCutoff = oP.v4SizeAndFade.zw;
  out.uTexIndex = oP.uTextureIndex;
  out.uRenderFlags = oP.uRenderFlags;
  out.v3WorldPos = v3WorldPos;
  out.v3WorldNormal = v3BasisNormal;
  out.v4UvRect0 = oP.v4UvRect;
  out.v4UvRect1 = oP.v4UvRectNext;
  out.v4ProcAndBlend = float4(
      oP.v4PivotAndProcParams.z,
      oP.v4PivotAndProcParams.w,
      clamp(oP.v4AxisAndBlend.w, 0.0f, 1.0f),
      UnpackLightingWrap(oP.uAuxData0));
  out.uParticleId = oP.uParticleId;
  return out;
}

fragment float4 PsyParticleFragmentMain(
    PsyParticleOut in [[stage_in]],
    const device GpuLightSceneData &oLightScene [[buffer(3)]],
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
    if ((in.uRenderFlags & kFlagFlipbookBlend) != 0u)
    {
      const float2 v2TexSize = float2(float(oEntry.oTexture.get_width()),
                                      float(oEntry.oTexture.get_height()));
      const float2 v2Uv0 = ClampFlipbookCellUv(in.v2LocalUv, in.v4UvRect0, v2TexSize);
      const float4 v4Sample0 = oEntry.oTexture.sample(oEntry.oSampler, v2Uv0);
      const float fFrameBlend = clamp(in.v4ProcAndBlend.z, 0.0f, 1.0f);
      if (fFrameBlend > 1e-4f)
      {
        const float2 v2Uv1 = ClampFlipbookCellUv(in.v2LocalUv, in.v4UvRect1, v2TexSize);
        const float4 v4Sample1 = oEntry.oTexture.sample(oEntry.oSampler, v2Uv1);
        v4TexSample = mix(v4Sample0, v4Sample1, fFrameBlend);
      }
      else
      {
        v4TexSample = v4Sample0;
      }
    }
    else
    {
      const float2 v2Uv = in.v4UvRect0.xy + in.v2LocalUv * in.v4UvRect0.zw;
      v4TexSample = oEntry.oTexture.sample(oEntry.oSampler, v2Uv);
    }
  }
#else
  if ((in.uRenderFlags & kFlagFlipbookBlend) != 0u)
  {
    const float2 v2TexSize = float2(float(tSprite.get_width()), float(tSprite.get_height()));
    const float2 v2Uv0 = ClampFlipbookCellUv(in.v2LocalUv, in.v4UvRect0, v2TexSize);
    const float4 v4Sample0 = tSprite.sample(sSprite, v2Uv0);
    const float fFrameBlend = clamp(in.v4ProcAndBlend.z, 0.0f, 1.0f);
    if (fFrameBlend > 1e-4f)
    {
      const float2 v2Uv1 = ClampFlipbookCellUv(in.v2LocalUv, in.v4UvRect1, v2TexSize);
      const float4 v4Sample1 = tSprite.sample(sSprite, v2Uv1);
      v4TexSample = mix(v4Sample0, v4Sample1, fFrameBlend);
    }
    else
    {
      v4TexSample = v4Sample0;
    }
  }
  else
  {
    const float2 v2Uv = in.v4UvRect0.xy + in.v2LocalUv * in.v4UvRect0.zw;
    v4TexSample = tSprite.sample(sSprite, v2Uv);
  }
#endif

  float4 v4FinalColor = v4TexSample * in.v4Color;

  const uint uProcShape = (in.uRenderFlags >> kProcShapeShift) & kProcShapeMask;
  if (uProcShape != 0u)
  {
    const float fProcMask = EvaluateProceduralShape(
        uProcShape,
        in.v2LocalUv,
        in.v4ProcAndBlend.x,
        in.v4ProcAndBlend.y,
        in.uParticleId);
    v4FinalColor.a *= fProcMask;
  }

  if ((in.uRenderFlags & kFlagAlphaTest) != 0u)
  {
    const float fCutoff =
        (in.v2FadeAndCutoff.y > 0.0f) ? in.v2FadeAndCutoff.y : oPush.v4CameraPosAndAlphaCutoff.w;
    if (v4FinalColor.a < fCutoff)
    {
      discard_fragment();
    }
  }

  if ((in.uRenderFlags & kFlagLit) != 0u)
  {
    v4FinalColor.rgb *= EvaluateSpriteWrapLighting(
        in.v3WorldPos,
        in.v3WorldNormal,
        in.v4ProcAndBlend.w,
        oLightScene);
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
