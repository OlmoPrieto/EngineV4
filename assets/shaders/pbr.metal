#include <metal_stdlib>
using namespace metal;

#ifndef ENGINEV4_BINDLESS
#define ENGINEV4_BINDLESS 1
#endif

// MSL twin of pbr.vert / pbr.frag (F3-01 + F3-02 + F3-03b: PBR Metallic-Roughness + Directional Shadows).
// Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (assets::MeshVertex: pos, normal, uv, tangent)
//   buffer(1) : storage buffer slot 0 (Instances : float4x4 model[])
//   buffer(2) : storage buffer slot 1 (Materials : GpuMaterialData[])
//   buffer(3) : storage buffer slot 2 (LightScene: GpuLightSceneData, F3-01 dir + F3-02 point lights)
//   buffer(4) : storage buffer slot 3 (Shadows   : GpuDirectionalShadowData, F3-03a/b PCF 3x3 + normal offset)
//   buffer(8) : push constants (PbrPush, 96 bytes <= 128 bytes)
//   buffer(9) : global bindless texture table (BindlessTextureEntry[])

constant float kPi = 3.14159265359f;
constant float kMinRoughness = 0.04f;
constant uint kMaxPointLights = 64u;
constant uint kMaterialAlphaModeMask = 3u;
constant uint kMaterialDoubleSidedBit = 4u;
constant uint kLightSceneDirEnabledBit = 1u;
constant uint kShadowEnabledBit = 1u;
constant uint kShadowPcf3x3Bit = 2u;
constant uint kInvalidBindlessIndex = 0xFFFFFFFFu;

struct PbrVertexIn
{
  float3 v3Position [[attribute(0)]];
  float3 v3Normal   [[attribute(1)]];
  float2 v2Uv       [[attribute(2)]];
  float4 v4Tangent  [[attribute(3)]];
};

struct GpuMaterialData
{
  float4 v4AlbedoFactor;
  packed_float3 v3EmissiveFactor;
  float fMetallicFactor;

  float fRoughnessFactor;
  float fNormalScale;
  float fAlphaCutoff;
  uint uFlags;

  uint uAlbedoTexIndex;
  uint uMetallicTexIndex;
  uint uRoughnessTexIndex;
  uint uNormalTexIndex;

  uint uEmissiveTexIndex;
  uint uPad0;
  uint uPad1;
  uint uPad2;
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

struct GpuDirectionalShadowData
{
  float4x4 m4LightViewProj;
  float4 v4BiasAndTexelSize; // x = receiverDepthBias, y = normalOffsetBias, z = 1/W, w = 1/H
  uint uShadowMapBindlessIndex;
  uint uFlags;
  uint uShadowMapWidth;
  uint uShadowMapHeight;
};

struct PbrPush
{
  float4x4 m4ViewProj;
  packed_float3 v3CameraPos;
  uint uMaterialIndex;
  uint uSkinningOffset;
  uint uSkinningJointCount;
  uint uPad0;
  uint uPad1;
};

#if ENGINEV4_BINDLESS
struct BindlessTextureEntry
{
  texture2d<float> oTexture [[id(0)]];
  sampler oSampler          [[id(1)]];
};
#endif

struct PbrVertexOut
{
  float4 v4Position [[position]];
  float3 v3WorldPos;
  float3 v3Normal;
  float2 v2Uv;
  float4 v4Tangent;
};

static inline float3x3 InverseTranspose3x3(float3x3 m)
{
  const float3 c0 = cross(m[1], m[2]);
  const float3 c1 = cross(m[2], m[0]);
  const float3 c2 = cross(m[0], m[1]);
  const float fDet = dot(m[0], c0);
  if (abs(fDet) < 1e-6f)
  {
    return m;
  }
  const float fInvDet = 1.0f / fDet;
  return float3x3(c0 * fInvDet, c1 * fInvDet, c2 * fInvDet);
}

static inline float DistributionGGX(float fNdotH, float fRoughness)
{
  const float fAlpha = fRoughness * fRoughness;
  const float fA2 = fAlpha * fAlpha;
  const float fDenom = fNdotH * fNdotH * (fA2 - 1.0f) + 1.0f;
  return fA2 / max(kPi * fDenom * fDenom, 1e-7f);
}

static inline float GeometrySchlickGGX(float fNdotX, float fRoughness)
{
  const float fR = fRoughness + 1.0f;
  const float fK = (fR * fR) * 0.125f;
  return fNdotX / max(fNdotX * (1.0f - fK) + fK, 1e-7f);
}

static inline float GeometrySmith(float fNdotV, float fNdotL, float fRoughness)
{
  return GeometrySchlickGGX(fNdotV, fRoughness) * GeometrySchlickGGX(fNdotL, fRoughness);
}

static inline float3 FresnelSchlick(float fCosTheta, float3 v3F0)
{
  const float fOneMinusCos = clamp(1.0f - fCosTheta, 0.0f, 1.0f);
  float fFactor = fOneMinusCos * fOneMinusCos;
  fFactor = fFactor * fFactor * fOneMinusCos;
  return v3F0 + (float3(1.0f) - v3F0) * fFactor;
}

static inline float3 EvaluateCookTorrance(float3 v3N, float3 v3V, float3 v3L, float3 v3Radiance,
                                          float3 v3Albedo, float fMetallic, float fRoughness, float3 v3F0)
{
  const float fNdotL = max(dot(v3N, v3L), 0.0f);
  if (fNdotL <= 0.0f)
  {
    return float3(0.0f);
  }

  const float fNdotV = max(dot(v3N, v3V), 1e-4f);
  const float3 v3H = normalize(v3V + v3L);
  const float fNdotH = max(dot(v3N, v3H), 0.0f);
  const float fHdotV = max(dot(v3H, v3V), 0.0f);

  const float fD = DistributionGGX(fNdotH, fRoughness);
  const float fG = GeometrySmith(fNdotV, fNdotL, fRoughness);
  const float3 v3F = FresnelSchlick(fHdotV, v3F0);

  const float3 v3Specular = (fD * fG * v3F) / max(4.0f * fNdotV * fNdotL, 1e-5f);
  const float3 v3Kd = (float3(1.0f) - v3F) * (1.0f - fMetallic);
  const float3 v3Diffuse = v3Kd * v3Albedo / kPi;

  return (v3Diffuse + v3Specular) * v3Radiance * fNdotL;
}

static inline float EvaluateShadowTapReverseZ(float fBiasedReceiverDepth,
                                                float2 v2SampleUv,
#if ENGINEV4_BINDLESS
                                                const device BindlessTextureEntry &oShadowEntry)
#else
                                                texture2d<float> tShadowMap,
                                                sampler sShadowMap)
#endif
{
#if ENGINEV4_BINDLESS
  const float fCasterDepth = oShadowEntry.oTexture.sample(oShadowEntry.oSampler, v2SampleUv, level(0.0f)).r;
#else
  const float fCasterDepth = tShadowMap.sample(sShadowMap, v2SampleUv, level(0.0f)).r;
#endif
  return (fBiasedReceiverDepth >= fCasterDepth) ? 1.0f : 0.0f;
}

// Evaluates Reverse-Z directional shadow visibility with grazing-angle normal offset bias and optional PCF 3x3.
// Returns 1.0 when fully lit (or outside frustum / disabled), 0.0 when fully occluded.
static inline float SampleDirectionalShadow(const device GpuDirectionalShadowData *pShadowData,
                                            float3 v3WorldPos,
                                            float3 v3GeomNormal,
                                            float3 v3LightDir,
#if ENGINEV4_BINDLESS
                                            const device BindlessTextureEntry *pBindlessTextures)
#else
                                            texture2d<float> tShadowMap,
                                            sampler sShadowMap)
#endif
{
  const GpuDirectionalShadowData oSd = *pShadowData;
  if ((oSd.uFlags & kShadowEnabledBit) == 0u ||
      oSd.uShadowMapWidth == 0u ||
      oSd.uShadowMapHeight == 0u)
  {
    return 1.0f;
  }
#if ENGINEV4_BINDLESS
  if (oSd.uShadowMapBindlessIndex == kInvalidBindlessIndex)
  {
    return 1.0f;
  }
#endif

  const float fNdotLGeom = clamp(dot(v3GeomNormal, v3LightDir), 0.0f, 1.0f);
  const float fSlopeFactor = 1.0f - fNdotLGeom;
  const float fNormalOffsetBias = max(oSd.v4BiasAndTexelSize.y, 0.0f);
  const float3 v3BiasedWorldPos = v3WorldPos + v3GeomNormal * (fNormalOffsetBias * fSlopeFactor);

  const float4 v4LightClip = oSd.m4LightViewProj * float4(v3BiasedWorldPos, 1.0f);
  const float fInvW = (abs(v4LightClip.w) > 1e-6f) ? (1.0f / v4LightClip.w) : 1.0f;
  const float3 v3LightNdc = v4LightClip.xyz * fInvW;
  const float2 v2ShadowUv = float2(v3LightNdc.x * 0.5f + 0.5f, 0.5f - v3LightNdc.y * 0.5f);
  const float fReceiverDepth = v3LightNdc.z;

  if (v2ShadowUv.x < 0.0f || v2ShadowUv.x > 1.0f ||
      v2ShadowUv.y < 0.0f || v2ShadowUv.y > 1.0f ||
      fReceiverDepth < 0.0f || fReceiverDepth > 1.0f)
  {
    return 1.0f;
  }

  const float fReceiverDepthBias = max(oSd.v4BiasAndTexelSize.x, 0.0f);
  const float fDepthBias = fReceiverDepthBias * (1.0f + fSlopeFactor);
  const float fBiasedReceiverDepth = fReceiverDepth + fDepthBias;

#if ENGINEV4_BINDLESS
  const device BindlessTextureEntry &oShadowEntry = pBindlessTextures[oSd.uShadowMapBindlessIndex];
#endif

  if ((oSd.uFlags & kShadowPcf3x3Bit) != 0u)
  {
    const float2 v2TexelSize = oSd.v4BiasAndTexelSize.zw;
    float fVisibility = 0.0f;
    for (int iY = -1; iY <= 1; ++iY)
    {
      for (int iX = -1; iX <= 1; ++iX)
      {
        const float2 v2SampleUv =
            clamp(v2ShadowUv + float2(float(iX), float(iY)) * v2TexelSize, float2(0.0f), float2(1.0f));
#if ENGINEV4_BINDLESS
        fVisibility += EvaluateShadowTapReverseZ(fBiasedReceiverDepth, v2SampleUv, oShadowEntry);
#else
        fVisibility += EvaluateShadowTapReverseZ(fBiasedReceiverDepth, v2SampleUv, tShadowMap, sShadowMap);
#endif
      }
    }
    return fVisibility * (1.0f / 9.0f);
  }

#if ENGINEV4_BINDLESS
  return EvaluateShadowTapReverseZ(fBiasedReceiverDepth, v2ShadowUv, oShadowEntry);
#else
  return EvaluateShadowTapReverseZ(fBiasedReceiverDepth, v2ShadowUv, tShadowMap, sShadowMap);
#endif
}

static inline float3 ToneMapACES(float3 v3X)
{
  v3X = max(v3X, float3(0.0f));
  return clamp((v3X * (2.51f * v3X + 0.03f)) / (v3X * (2.43f * v3X + 0.59f) + 0.14f), 0.0f, 1.0f);
}

vertex PbrVertexOut PbrVertexMain(PbrVertexIn in [[stage_in]],
                                  uint uInstance [[instance_id]],
                                  const device float4x4 *pModels [[buffer(1)]],
                                  constant PbrPush &oPush [[buffer(8)]])
{
  const float4x4 m4Model = pModels[uInstance];
  const float4 v4WorldPos = m4Model * float4(in.v3Position, 1.0f);
  const float3x3 m3Model = float3x3(m4Model[0].xyz, m4Model[1].xyz, m4Model[2].xyz);
  const float3x3 m3Normal = InverseTranspose3x3(m3Model);

  const float3 v3WorldNormal = normalize(m3Normal * in.v3Normal);
  const float3 v3RawTangent = m3Model * in.v4Tangent.xyz;
  const float fTangentLen = length(v3RawTangent);
  const float3 v3WorldTangent = (fTangentLen > 1e-5f) ? (v3RawTangent / fTangentLen) : float3(1.0f, 0.0f, 0.0f);

  PbrVertexOut out;
  out.v3WorldPos = v4WorldPos.xyz;
  out.v3Normal = v3WorldNormal;
  out.v2Uv = in.v2Uv;
  out.v4Tangent = float4(v3WorldTangent, in.v4Tangent.w);
  out.v4Position = oPush.m4ViewProj * v4WorldPos;
  return out;
}

fragment float4 PbrFragmentMain(PbrVertexOut in [[stage_in]],
                                bool bFrontFacing [[front_facing]],
                                const device GpuMaterialData *pMaterials [[buffer(2)]],
                                const device GpuLightSceneData *pLightScene [[buffer(3)]],
                                const device GpuDirectionalShadowData *pShadowData [[buffer(4)]],
                                constant PbrPush &oPush [[buffer(8)]],
#if ENGINEV4_BINDLESS
                                const device BindlessTextureEntry *pBindlessTextures [[buffer(9)]])
#else
                                texture2d<float> tAlbedo [[texture(0)]],
                                sampler sAlbedo [[sampler(0)]],
                                texture2d<float> tMetallic [[texture(1)]],
                                sampler sMetallic [[sampler(1)]],
                                texture2d<float> tRoughness [[texture(2)]],
                                sampler sRoughness [[sampler(2)]],
                                texture2d<float> tNormal [[texture(3)]],
                                sampler sNormal [[sampler(3)]],
                                texture2d<float> tEmissive [[texture(4)]],
                                sampler sEmissive [[sampler(4)]],
                                texture2d<float> tShadowMap [[texture(5)]],
                                sampler sShadowMap [[sampler(5)]])
#endif
{
  const GpuMaterialData oMat = pMaterials[oPush.uMaterialIndex];

#if ENGINEV4_BINDLESS
  const device BindlessTextureEntry &oAlbedoEntry = pBindlessTextures[oMat.uAlbedoTexIndex];
  const float4 v4AlbedoSample = oAlbedoEntry.oTexture.sample(oAlbedoEntry.oSampler, in.v2Uv);
#else
  const float4 v4AlbedoSample = tAlbedo.sample(sAlbedo, in.v2Uv);
#endif
  const float4 v4BaseColor = v4AlbedoSample * oMat.v4AlbedoFactor;

  const uint uAlphaMode = oMat.uFlags & kMaterialAlphaModeMask;
  if (uAlphaMode == 1u && v4BaseColor.a < oMat.fAlphaCutoff)
  {
    discard_fragment();
  }

#if ENGINEV4_BINDLESS
  const device BindlessTextureEntry &oMetallicEntry = pBindlessTextures[oMat.uMetallicTexIndex];
  const device BindlessTextureEntry &oRoughnessEntry = pBindlessTextures[oMat.uRoughnessTexIndex];
  const device BindlessTextureEntry &oNormalEntry = pBindlessTextures[oMat.uNormalTexIndex];
  const device BindlessTextureEntry &oEmissiveEntry = pBindlessTextures[oMat.uEmissiveTexIndex];

  const float fMetallicSample = oMetallicEntry.oTexture.sample(oMetallicEntry.oSampler, in.v2Uv).b;
  const float fRoughnessSample = oRoughnessEntry.oTexture.sample(oRoughnessEntry.oSampler, in.v2Uv).g;
  const float3 v3NormalSample = oNormalEntry.oTexture.sample(oNormalEntry.oSampler, in.v2Uv).xyz;
  const float3 v3EmissiveSample = oEmissiveEntry.oTexture.sample(oEmissiveEntry.oSampler, in.v2Uv).rgb;
#else
  const float fMetallicSample = tMetallic.sample(sMetallic, in.v2Uv).b;
  const float fRoughnessSample = tRoughness.sample(sRoughness, in.v2Uv).g;
  const float3 v3NormalSample = tNormal.sample(sNormal, in.v2Uv).xyz;
  const float3 v3EmissiveSample = tEmissive.sample(sEmissive, in.v2Uv).rgb;
#endif

  const float fMetallic = clamp(fMetallicSample * oMat.fMetallicFactor, 0.0f, 1.0f);
  const float fRoughness = clamp(fRoughnessSample * oMat.fRoughnessFactor, kMinRoughness, 1.0f);
  const float3 v3Emissive = v3EmissiveSample * float3(oMat.v3EmissiveFactor);

  float3 v3GeomN = normalize(in.v3Normal);
  float3 v3N = v3GeomN;
  const float3 v3TangentProj = in.v4Tangent.xyz - v3N * dot(in.v4Tangent.xyz, v3N);
  const float fTangentLen = length(v3TangentProj);
  if (fTangentLen > 1e-5f)
  {
    const float3 v3T = v3TangentProj / fTangentLen;
    const float3 v3B = cross(v3N, v3T) * in.v4Tangent.w;
    float3 v3MapN = v3NormalSample * 2.0f - 1.0f;
    v3MapN.xy *= oMat.fNormalScale;
    v3N = normalize(float3x3(v3T, v3B, v3N) * v3MapN);
  }

  const bool bDoubleSided = (oMat.uFlags & kMaterialDoubleSidedBit) != 0u;
  if (bDoubleSided && !bFrontFacing)
  {
    v3GeomN = -v3GeomN;
    v3N = -v3N;
  }

  const float3 v3V = normalize(float3(oPush.v3CameraPos) - in.v3WorldPos);
  const float3 v3F0 = mix(float3(0.04f), v4BaseColor.rgb, fMetallic);

  float3 v3Lo = float3(0.0f);

  // Directional light contribution (F3-01 + F3-03b directional shadow PCF 3x3).
  if ((pLightScene->uFlags & kLightSceneDirEnabledBit) != 0u)
  {
    const float3 v3L = normalize(pLightScene->oDirectionalLight.v4DirectionIntensity.xyz);
    if (dot(v3N, v3L) > 0.0f)
    {
#if ENGINEV4_BINDLESS
      const float fShadowVisibility =
          SampleDirectionalShadow(pShadowData, in.v3WorldPos, v3GeomN, v3L, pBindlessTextures);
#else
      const float fShadowVisibility =
          SampleDirectionalShadow(pShadowData, in.v3WorldPos, v3GeomN, v3L, tShadowMap, sShadowMap);
#endif
      const float fIntensity = max(pLightScene->oDirectionalLight.v4DirectionIntensity.w, 0.0f);
      const float3 v3Radiance = pLightScene->oDirectionalLight.v4ColorFlags.rgb * fIntensity;
      v3Lo += EvaluateCookTorrance(v3N, v3V, v3L, v3Radiance, v4BaseColor.rgb, fMetallic, fRoughness, v3F0) *
              fShadowVisibility;
    }
  }

  // Point lights contribution (F3-02: up to 64 active point lights synced from ECS).
  const uint uPointCount = min(pLightScene->uPointLightCount, kMaxPointLights);
  for (uint i = 0u; i < uPointCount; ++i)
  {
    const GpuPointLight oPl = pLightScene->aPointLights[i];
    const float3 v3ToLight = oPl.v4PositionRadius.xyz - in.v3WorldPos;
    const float fDistSq = dot(v3ToLight, v3ToLight);
    const float fRadius = max(oPl.v4PositionRadius.w, 1e-4f);
    if (fDistSq < fRadius * fRadius)
    {
      const float fDist = sqrt(max(fDistSq, 1e-6f));
      const float3 v3L = v3ToLight / fDist;
      const float fFalloff = clamp(1.0f - (fDist / fRadius), 0.0f, 1.0f);
      const float fAttenuation = (fFalloff * fFalloff) / (fDistSq + 1.0f);
      const float3 v3Radiance = oPl.v4ColorIntensity.rgb * max(oPl.v4ColorIntensity.w, 0.0f) * fAttenuation;
      v3Lo += EvaluateCookTorrance(v3N, v3V, v3L, v3Radiance, v4BaseColor.rgb, fMetallic, fRoughness, v3F0);
    }
  }

  const float3 v3AmbientColor = pLightScene->v4AmbientColorIntensity.rgb;
  const float fAmbientIntensity = max(pLightScene->v4AmbientColorIntensity.w, 0.0f);
  const float3 v3Ambient = v4BaseColor.rgb * v3AmbientColor * fAmbientIntensity * (1.0f - 0.5f * fMetallic);

  const float3 v3LinearColor = v3Ambient + v3Lo + v3Emissive;
  const float3 v3Mapped = ToneMapACES(v3LinearColor);
  const float3 v3SrgbColor = pow(v3Mapped, float3(1.0f / 2.2f));

  return float4(v3SrgbColor, (uAlphaMode == 2u) ? v4BaseColor.a : 1.0f);
}
