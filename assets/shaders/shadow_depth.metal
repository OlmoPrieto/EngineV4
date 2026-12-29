#include <metal_stdlib>
using namespace metal;

// MSL twin of shadow_depth.vert (F3-03a: directional shadow depth-only pass).
// Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (assets::MeshVertex, attribute(0) = position)
//   buffer(1) : storage buffer slot 0 (Instances : float4x4 model[])
//   buffer(8) : push constants (ShadowPush, 80 bytes <= 128 bytes)

struct ShadowVertexIn
{
  float3 v3Position [[attribute(0)]];
};

struct ShadowPush
{
  float4x4 m4LightViewProj;
  uint uSkinningOffset;
  uint uSkinningJointCount;
  uint uPad0;
  uint uPad1;
};

struct ShadowVertexOut
{
  float4 v4Position [[position]];
};

vertex ShadowVertexOut VertexMain(ShadowVertexIn oIn [[stage_in]],
                                  const device float4x4 *pModels [[buffer(1)]],
                                  constant ShadowPush &oPush [[buffer(8)]],
                                  uint uInstanceId [[instance_id]])
{
  ShadowVertexOut oOut;
  const float4 v4WorldPos = pModels[uInstanceId] * float4(oIn.v3Position, 1.0f);
  oOut.v4Position = oPush.m4LightViewProj * v4WorldPos;
  return oOut;
}
