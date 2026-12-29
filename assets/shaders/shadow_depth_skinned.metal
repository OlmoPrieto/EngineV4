#include <metal_stdlib>
using namespace metal;

// MSL twin of shadow_depth_skinned.vert (F5-02: directional shadow depth-only GPU skinning pass).
// Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (assets::SkinnedMeshVertex, 80-byte stride)
//   buffer(1) : storage buffer slot 0 (Instances        : float4x4 model[])
//   buffer(5) : storage buffer slot 4 (SkinningMatrices : float4x4 bones[])
//   buffer(8) : push constants (ShadowPush, 80 bytes <= 128 bytes)

struct ShadowSkinnedVertexIn
{
  float3 v3Position [[attribute(0)]];
  ushort4 u4Joints  [[attribute(4)]];
  float4 v4Weights  [[attribute(5)]];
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

static inline float4x4 ComputeSkinMatrix(ushort4 u4Joints,
                                         float4 v4Weights,
                                         const device float4x4 *pSkinningMatrices,
                                         uint uSkinningOffset,
                                         uint uSkinningJointCount)
{
  const float fWeightSum = v4Weights.x + v4Weights.y + v4Weights.z + v4Weights.w;
  if (uSkinningJointCount == 0u || fWeightSum <= 1e-6f)
  {
    return float4x4(1.0f);
  }

  const uint uMaxJoint = uSkinningJointCount - 1u;
  const uint uJ0 = uSkinningOffset + min(uint(u4Joints.x), uMaxJoint);
  const uint uJ1 = uSkinningOffset + min(uint(u4Joints.y), uMaxJoint);
  const uint uJ2 = uSkinningOffset + min(uint(u4Joints.z), uMaxJoint);
  const uint uJ3 = uSkinningOffset + min(uint(u4Joints.w), uMaxJoint);

  return pSkinningMatrices[uJ0] * v4Weights.x +
         pSkinningMatrices[uJ1] * v4Weights.y +
         pSkinningMatrices[uJ2] * v4Weights.z +
         pSkinningMatrices[uJ3] * v4Weights.w;
}

vertex ShadowVertexOut VertexMain(ShadowSkinnedVertexIn oIn [[stage_in]],
                                  const device float4x4 *pModels [[buffer(1)]],
                                  const device float4x4 *pSkinningMatrices [[buffer(5)]],
                                  constant ShadowPush &oPush [[buffer(8)]],
                                  uint uInstanceId [[instance_id]])
{
  const float4x4 m4Skin = ComputeSkinMatrix(oIn.u4Joints,
                                            oIn.v4Weights,
                                            pSkinningMatrices,
                                            oPush.uSkinningOffset,
                                            oPush.uSkinningJointCount);
  const float4 v4WorldPos = (pModels[uInstanceId] * m4Skin) * float4(oIn.v3Position, 1.0f);

  ShadowVertexOut oOut;
  oOut.v4Position = oPush.m4LightViewProj * v4WorldPos;
  return oOut;
}
