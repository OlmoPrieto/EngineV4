#include <metal_stdlib>
using namespace metal;

// MSL twin of material_mesh.vert / material_mesh.frag (F1-05b).
// Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (assets::MeshVertex: pos, normal, uv, tangent)
//   buffer(1) : storage buffer slot 0 (Instances: float4x4 model[])
//   buffer(2) : storage buffer slot 1 (Materials: GpuMaterialData[])
//   buffer(8) : push constants (MaterialMeshPush, 80 bytes <= 128 bytes)
//   buffer(9) : global bindless texture table (BindlessTextureEntry[])

struct MaterialMeshVertexIn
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

struct MaterialMeshPush
{
  float4x4 m4ViewProj;
  packed_float3 v3CameraPos;
  uint uMaterialIndex;
};

struct BindlessTextureEntry
{
  texture2d<float> oTexture [[id(0)]];
  sampler oSampler          [[id(1)]];
};

struct MaterialMeshOut
{
  float4 v4Position [[position]];
  float3 v3WorldPos;
  float3 v3Normal;
  float2 v2Uv;
  float4 v4Tangent;
};

vertex MaterialMeshOut MaterialMeshVertexMain(MaterialMeshVertexIn in [[stage_in]],
                                              uint uInstance [[instance_id]],
                                              const device float4x4 *pModels [[buffer(1)]],
                                              constant MaterialMeshPush &oPush [[buffer(8)]])
{
  float4x4 m4Model = pModels[uInstance];
  float4 v4WorldPos = m4Model * float4(in.v3Position, 1.0f);
  float3x3 m3Normal = float3x3(m4Model[0].xyz, m4Model[1].xyz, m4Model[2].xyz);

  MaterialMeshOut out;
  out.v3WorldPos = v4WorldPos.xyz;
  out.v3Normal = normalize(m3Normal * in.v3Normal);
  out.v2Uv = in.v2Uv;
  out.v4Tangent = float4(normalize(m3Normal * in.v4Tangent.xyz), in.v4Tangent.w);
  out.v4Position = oPush.m4ViewProj * v4WorldPos;
  return out;
}

fragment float4 MaterialMeshFragmentMain(MaterialMeshOut in [[stage_in]],
                                         const device GpuMaterialData *pMaterials [[buffer(2)]],
                                         constant MaterialMeshPush &oPush [[buffer(8)]],
                                         const device BindlessTextureEntry *pBindlessTextures [[buffer(9)]])
{
  const GpuMaterialData oMat = pMaterials[oPush.uMaterialIndex];

  const device BindlessTextureEntry &oAlbedoEntry = pBindlessTextures[oMat.uAlbedoTexIndex];
  const float4 v4AlbedoSample = oAlbedoEntry.oTexture.sample(oAlbedoEntry.oSampler, in.v2Uv);
  const float4 v4BaseColor = v4AlbedoSample * oMat.v4AlbedoFactor;

  const uint uAlphaMode = oMat.uFlags & 3u;
  if (uAlphaMode == 1u && v4BaseColor.a < oMat.fAlphaCutoff)
  {
    discard_fragment();
  }

  const device BindlessTextureEntry &oMetallicEntry = pBindlessTextures[oMat.uMetallicTexIndex];
  const device BindlessTextureEntry &oRoughnessEntry = pBindlessTextures[oMat.uRoughnessTexIndex];
  const device BindlessTextureEntry &oNormalEntry = pBindlessTextures[oMat.uNormalTexIndex];
  const device BindlessTextureEntry &oEmissiveEntry = pBindlessTextures[oMat.uEmissiveTexIndex];

  const float fMetallic = clamp(oMetallicEntry.oTexture.sample(oMetallicEntry.oSampler, in.v2Uv).b * oMat.fMetallicFactor, 0.0f, 1.0f);
  const float fRoughness = clamp(oRoughnessEntry.oTexture.sample(oRoughnessEntry.oSampler, in.v2Uv).g * oMat.fRoughnessFactor, 0.04f, 1.0f);
  const float3 v3Emissive = oEmissiveEntry.oTexture.sample(oEmissiveEntry.oSampler, in.v2Uv).rgb * float3(oMat.v3EmissiveFactor);

  const float3 v3N = normalize(in.v3Normal);
  const float3 v3T = normalize(in.v4Tangent.xyz - v3N * dot(in.v4Tangent.xyz, v3N));
  const float3 v3B = cross(v3N, v3T) * in.v4Tangent.w;
  float3 v3MapN = oNormalEntry.oTexture.sample(oNormalEntry.oSampler, in.v2Uv).xyz * 2.0f - 1.0f;
  v3MapN.xy *= oMat.fNormalScale;
  const float3 v3Normal = normalize(float3x3(v3T, v3B, v3N) * v3MapN);

  const float3 v3LightDir = normalize(float3(0.55f, 0.80f, 0.45f));
  const float3 v3ViewDir = normalize(float3(oPush.v3CameraPos) - in.v3WorldPos);
  const float3 v3HalfDir = normalize(v3LightDir + v3ViewDir);

  const float fNdotL = max(dot(v3Normal, v3LightDir), 0.0f);
  const float fNdotH = max(dot(v3Normal, v3HalfDir), 0.0f);
  const float fShininess = mix(128.0f, 8.0f, fRoughness);
  const float fSpecTerm = pow(fNdotH, fShininess) * mix(0.25f, 1.0f, fMetallic);

  const float3 v3DiffuseColor = v4BaseColor.rgb * (1.0f - fMetallic);
  const float3 v3SpecColor = mix(float3(0.04f), v4BaseColor.rgb, fMetallic);
  const float3 v3Ambient = v4BaseColor.rgb * 0.18f;
  const float3 v3LitColor = v3Ambient + v3DiffuseColor * fNdotL + v3SpecColor * fSpecTerm + v3Emissive;

  return float4(v3LitColor, (uAlphaMode == 2u) ? v4BaseColor.a : 1.0f);
}
