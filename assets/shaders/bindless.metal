#include <metal_stdlib>
using namespace metal;

// MSL twin of bindless.vert/bindless.frag (F0-04). Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (position + uv)
//   buffer(8) : push constants (SetPushConstants -> setVertexBytes/setFragmentBytes, <= 128 bytes)
//   buffer(9) : global bindless texture table (Argument Buffer Tier 2 array of BindlessTextureEntry)

struct BindlessVertexIn
{
  float3 v3Position [[attribute(0)]];
  float2 v2Uv       [[attribute(1)]];
};

struct BindlessPush
{
  float4x4 m4ViewProj;
  uint uTexIndexA;
  uint uTexIndexB;
  float fBlendFactor;
  uint uPad0;
};

struct BindlessTextureEntry
{
  texture2d<float> oTexture [[id(0)]];
  sampler oSampler          [[id(1)]];
};

struct BindlessOut
{
  float4 v4Position [[position]];
  float2 v2Uv;
};

vertex BindlessOut BindlessVertexMain(BindlessVertexIn in [[stage_in]],
                                      constant BindlessPush &oPush [[buffer(8)]])
{
  BindlessOut out;
  out.v4Position = oPush.m4ViewProj * float4(in.v3Position, 1.0f);
  out.v2Uv = in.v2Uv;
  return out;
}

fragment float4 BindlessFragmentMain(BindlessOut in [[stage_in]],
                                     constant BindlessPush &oPush [[buffer(8)]],
                                     const device BindlessTextureEntry *pBindlessTextures [[buffer(9)]])
{
  const device BindlessTextureEntry &oEntryA = pBindlessTextures[oPush.uTexIndexA];
  const device BindlessTextureEntry &oEntryB = pBindlessTextures[oPush.uTexIndexB];
  const float4 v4ColorA = oEntryA.oTexture.sample(oEntryA.oSampler, in.v2Uv);
  const float4 v4ColorB = oEntryB.oTexture.sample(oEntryB.oSampler, in.v2Uv);
  return mix(v4ColorA, v4ColorB, clamp(oPush.fBlendFactor, 0.0f, 1.0f));
}
