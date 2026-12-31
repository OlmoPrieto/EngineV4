#include <metal_stdlib>
using namespace metal;

#ifndef ENGINEV4_BINDLESS
#define ENGINEV4_BINDLESS 1
#endif

// MSL twin of psy_mesh.vert / psy_mesh.frag (F6-03d, PLAN_PSY.md §5.4).
// Hardware-instanced Mesh Particle shader reading SGpuParticleMeshInstanceData via [[instance_id]].
// Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (assets::MeshVertex: pos, normal, uv, tangent)
//   buffer(1) : storage buffer slot 0 (const device GpuParticleMeshInstanceData* pInstances, 96B/instance)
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

constant float kMinDepthLinearizeDenom = 1e-7f;
constant float kMinSoftFadeDistance = 1e-5f;

struct PsyMeshVertexIn
{
  float3 v3Position [[attribute(0)]];
  float3 v3Normal   [[attribute(1)]];
  float2 v2Uv       [[attribute(2)]];
  float4 v4Tangent  [[attribute(3)]];
};

struct GpuParticleMeshInstanceData
{
  float4 v4ModelRow0;      // Row 0 of 3x4 affine world transform
  float4 v4ModelRow1;      // Row 1 of 3x4 affine world transform
  float4 v4ModelRow2;      // Row 2 of 3x4 affine world transform
  float4 v4Color;          // rgb = linear HDR color, a = linear opacity [0, 1]
  float4 v4MaterialParams; // x = softFadeDistance, y = alphaCutoff, z = metallic, w = roughness
  uint uTextureIndex;
  uint uRenderFlags;
  uint uAuxData0;          // Low 16 bits: encoded Lit wrap diffuse (0 = default 0.5)
  uint uParticleId;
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

struct PsyMeshOut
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

static inline float3x3 SafeInverseTranspose3x3(float3x3 m)
{
  const float3 c0 = cross(m[1], m[2]);
  const float3 c1 = cross(m[2], m[0]);
  const float3 c2 = cross(m[0], m[1]);
  const float fDet = dot(m[0], c0);
  if (abs(fDet) <= 1e-8f)
  {
    return float3x3(1.0f);
  }
  const float fInvDet = 1.0f / fDet;
  return float3x3(c0 * fInvDet, c1 * fInvDet, c2 * fInvDet);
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

vertex PsyMeshOut PsyMeshVertexMain(
    PsyMeshVertexIn in [[stage_in]],
    uint uInstanceId [[instance_id]],
    const device GpuParticleMeshInstanceData *pInstances [[buffer(1)]],
    constant PsyParticlePush &oPush [[buffer(8)]])
{
  PsyMeshOut out;
  if (uInstanceId >= oPush.uParticleCount)
  {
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

  const GpuParticleMeshInstanceData oInst = pInstances[oPush.uParticleOffset + uInstanceId];

  const float4 v4LocalPos = float4(in.v3Position, 1.0f);
  const float3 v3WorldPos = float3(
      dot(oInst.v4ModelRow0, v4LocalPos),
      dot(oInst.v4ModelRow1, v4LocalPos),
      dot(oInst.v4ModelRow2, v4LocalPos));

  const float3x3 m3Model = float3x3(
      float3(oInst.v4ModelRow0.x, oInst.v4ModelRow1.x, oInst.v4ModelRow2.x),
      float3(oInst.v4ModelRow0.y, oInst.v4ModelRow1.y, oInst.v4ModelRow2.y),
      float3(oInst.v4ModelRow0.z, oInst.v4ModelRow1.z, oInst.v4ModelRow2.z));
  const float3x3 m3Normal = SafeInverseTranspose3x3(m3Model);
  const float3 v3WorldNormal = SafeNormalize(m3Normal * in.v3Normal, float3(0.0f, 1.0f, 0.0f));

  out.v4Position = oPush.m4ViewProj * float4(v3WorldPos, 1.0f);
  out.v4Color = oInst.v4Color;
  out.v2Uv = in.v2Uv;
  out.v2FadeAndCutoff = oInst.v4MaterialParams.xy;
  out.uTexIndex = oInst.uTextureIndex;
  out.uRenderFlags = oInst.uRenderFlags;
  out.v3WorldPos = v3WorldPos;
  out.v3WorldNormal = v3WorldNormal;
  out.fLightingWrap = UnpackLightingWrap(oInst.uAuxData0);
  return out;
}

fragment float4 PsyMeshFragmentMain(
    PsyMeshOut in [[stage_in]],
    const device GpuLightSceneData &oLightScene [[buffer(3)]],
    constant PsyParticlePush &oPush [[buffer(8)]],
#if ENGINEV4_BINDLESS
    const device BindlessTextureEntry *pBindlessTextures [[buffer(9)]])
#else
    texture2d<float> tAlbedo [[texture(0)]],
    sampler sAlbedo [[sampler(0)]],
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
  v4TexSample = tAlbedo.sample(sAlbedo, in.v2Uv);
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
