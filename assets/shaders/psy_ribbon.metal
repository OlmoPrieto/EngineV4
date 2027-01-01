#include <metal_stdlib>
using namespace metal;

#ifndef ENGINEV4_BINDLESS
#define ENGINEV4_BINDLESS 1
#endif

// MSL twin of psy_ribbon.vert / psy_ribbon.frag (F6-03d, PLAN_PSY.md §5.4).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Binding contract used by MetalDevice.mm:
//   buffer(1) : storage buffer slot 0 (const device GpuParticleRibbonNodeData* pNodes, 96B/node)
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
constant uint kRibbonFlagConnectNext = 1u;

constant float kMinDepthLinearizeDenom = 1e-7f;
constant float kMinSoftFadeDistance = 1e-5f;

constant uint kQuadIndices[6] = {0u, 1u, 2u, 0u, 2u, 3u};

struct GpuParticleRibbonNodeData
{
  float4 v4PositionAndWidth; // xyz = world node position (RH Y-Up), w = ribbon width (>= 0)
  float4 v4TangentAndU;      // xyz = unit smoothed world tangent, w = longitudinal UV (u)
  float4 v4Color;            // rgb = linear HDR color, a = linear opacity [0, 1]
  float4 v4FadeAndUvV;       // x = softFadeDistance, y = alphaCutoff, z = uvVOffset, w = uvVScale
  uint uRibbonId;            // Topological ribbon identifier
  uint uSegmentFlags;        // Bit 0 (1u): kRibbonFlagConnectNext
  uint uTextureIndex;
  uint uRenderFlags;
  uint uAuxData0;            // Low 16 bits: encoded Lit wrap diffuse (0 = default 0.5)
  uint uParticleId;
  uint uReserved0;
  uint uReserved1;
};

struct GpuDirectionalLight
{
  float4 v4DirectionIntensity;
  float4 v4ColorFlags;
};

struct GpuPointLight
{
  float4 v4PositionRadius;
  float4 v4ColorIntensity;
};

struct GpuLightSceneData
{
  GpuDirectionalLight oDirectionalLight;
  float4 v4AmbientColorIntensity;
  uint uPointLightCount;
  uint uFlags;
  uint uReserved0;
  uint uReserved1;
  GpuPointLight aPointLights[kMaxPointLights];
};

struct PsyParticlePush
{
  float4x4 m4ViewProj;
  float4 v4CameraRightAndProj22;
  float4 v4CameraUpAndProj32;
  float4 v4CameraPosAndAlphaCutoff;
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

struct PsyRibbonOut
{
  float4 v4Position [[position]];
  float4 v4Color;
  float2 v2Uv;
  float2 v2FadeAndCutoff;
  uint uTexIndex [[flat]];
  uint uRenderFlags [[flat]];
  float3 v3WorldPos;
  float3 v3WorldNormal;
  float fLightingWrap [[flat]];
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

static inline void ComputeRibbonSideAndNormal(
    float3 v3NodePos,
    float3 v3RawTangent,
    float3 v3RawCamRight,
    float3 v3RawCamUp,
    float3 v3CamPos,
    thread float3 &v3OutSide,
    thread float3 &v3OutNormal)
{
  const float3 v3CamRight = SafeNormalize(v3RawCamRight, float3(1.0f, 0.0f, 0.0f));
  const float3 v3CamUp = SafeNormalize(v3RawCamUp, float3(0.0f, 1.0f, 0.0f));
  const float3 v3CamBack = SafeNormalize(cross(v3CamRight, v3CamUp), float3(0.0f, 0.0f, 1.0f));
  const float3 v3ToCam = SafeNormalize(v3CamPos - v3NodePos, v3CamBack);
  const float3 v3Tangent = SafeNormalize(v3RawTangent, float3(0.0f, 1.0f, 0.0f));

  float3 v3RawSide = cross(v3Tangent, v3ToCam);
  if (dot(v3RawSide, v3RawSide) <= 1e-8f)
  {
    v3RawSide = cross(v3Tangent, v3CamUp);
  }
  if (dot(v3RawSide, v3RawSide) <= 1e-8f)
  {
    v3RawSide = cross(v3Tangent, v3CamRight);
  }
  if (dot(v3RawSide, v3RawSide) <= 1e-8f)
  {
    const float3 v3Ref = (abs(v3Tangent.y) < 0.99f) ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    v3RawSide = cross(v3Tangent, v3Ref);
  }

  v3OutSide = SafeNormalize(v3RawSide, v3CamRight);
  v3OutNormal = SafeNormalize(cross(v3OutSide, v3Tangent), v3ToCam);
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

static inline float3 EvaluateWrapLighting(float3 v3WorldPos,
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

static inline PsyRibbonOut MakeDegenerateRibbonOut()
{
  PsyRibbonOut out;
  out.v4Position = float4(0.0f, 0.0f, -2.0f, 1.0f);
  out.v4Color = float4(0.0f);
  out.v2Uv = float2(0.0f);
  out.v2FadeAndCutoff = float2(0.0f);
  out.uTexIndex = kInvalidBindlessIndex;
  out.uRenderFlags = 0u;
  out.v3WorldPos = float3(0.0f);
  out.v3WorldNormal = float3(0.0f, 1.0f, 0.0f);
  out.fLightingWrap = 0.5f;
  return out;
}

vertex PsyRibbonOut PsyRibbonVertexMain(
    uint uVertexId [[vertex_id]],
    const device GpuParticleRibbonNodeData *pNodes [[buffer(1)]],
    constant PsyParticlePush &oPush [[buffer(8)]])
{
  const uint uSegIndex = uVertexId / 6u;
  const uint uLocalVert = uVertexId % 6u;

  if (oPush.uParticleCount < 2u || uSegIndex >= (oPush.uParticleCount - 1u))
  {
    return MakeDegenerateRibbonOut();
  }

  const uint uIdxA = oPush.uParticleOffset + uSegIndex;
  const GpuParticleRibbonNodeData oNodeA = pNodes[uIdxA];
  const GpuParticleRibbonNodeData oNodeB = pNodes[uIdxA + 1u];

  // Strict ribbon cut guard: never connect across distinct ribbonIds or disconnected runs.
  if (((oNodeA.uSegmentFlags & kRibbonFlagConnectNext) == 0u) || (oNodeA.uRibbonId != oNodeB.uRibbonId))
  {
    return MakeDegenerateRibbonOut();
  }

  const uint uCorner = kQuadIndices[uLocalVert];
  const bool bIsEndB = (uCorner == 1u) || (uCorner == 2u);
  const bool bIsTop = (uCorner == 2u) || (uCorner == 3u);

  const GpuParticleRibbonNodeData oNode = pNodes[uIdxA + (bIsEndB ? 1u : 0u)];

  float3 v3Side;
  float3 v3Normal;
  ComputeRibbonSideAndNormal(
      oNode.v4PositionAndWidth.xyz,
      oNode.v4TangentAndU.xyz,
      oPush.v4CameraRightAndProj22.xyz,
      oPush.v4CameraUpAndProj32.xyz,
      oPush.v4CameraPosAndAlphaCutoff.xyz,
      v3Side,
      v3Normal);

  const float fHalfWidth = max(oNode.v4PositionAndWidth.w, 0.0f) * 0.5f;
  const float fSideSign = bIsTop ? 1.0f : -1.0f;
  const float3 v3WorldPos = oNode.v4PositionAndWidth.xyz + v3Side * (fSideSign * fHalfWidth);
  const float fVCoord = oNode.v4FadeAndUvV.z + (bIsTop ? 0.0f : 1.0f) * oNode.v4FadeAndUvV.w;

  PsyRibbonOut out;
  out.v4Position = oPush.m4ViewProj * float4(v3WorldPos, 1.0f);
  out.v4Color = oNode.v4Color;
  out.v2Uv = float2(oNode.v4TangentAndU.w, fVCoord);
  out.v2FadeAndCutoff = oNode.v4FadeAndUvV.xy;
  out.uTexIndex = oNode.uTextureIndex;
  out.uRenderFlags = oNode.uRenderFlags;
  out.v3WorldPos = v3WorldPos;
  out.v3WorldNormal = v3Normal;
  out.fLightingWrap = UnpackLightingWrap(oNode.uAuxData0);
  return out;
}

fragment float4 PsyRibbonFragmentMain(
    PsyRibbonOut in [[stage_in]],
    const device GpuLightSceneData &oLightScene [[buffer(3)]],
    constant PsyParticlePush &oPush [[buffer(8)]],
#if ENGINEV4_BINDLESS
    const device BindlessTextureEntry *pBindlessTextures [[buffer(9)]])
#else
    texture2d<float> tRibbon [[texture(0)]],
    sampler sRibbon [[sampler(0)]],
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
  v4TexSample = tRibbon.sample(sRibbon, in.v2Uv);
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

  if ((in.uRenderFlags & kFlagLit) != 0u)
  {
    v4FinalColor.rgb *= EvaluateWrapLighting(
        in.v3WorldPos,
        in.v3WorldNormal,
        in.fLightingWrap,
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
            clamp(uint(max(in.v4Position.y, 0.0f)), 0u, uDepthH - 1u));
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
          clamp(uint(max(in.v4Position.y, 0.0f)), 0u, uDepthH - 1u));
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
