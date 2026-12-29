#include <metal_stdlib>
using namespace metal;

// MSL twin of pbr_skinned.vert (F5-02: PBR Metallic-Roughness GPU skinning vertex stage).
// Paired with PbrFragmentMain from assets/shaders/pbr.metal via MetalDevice::LoadShader.
// Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (assets::SkinnedMeshVertex, 80-byte stride)
//   buffer(1) : storage buffer slot 0 (Instances        : float4x4 model[])
//   buffer(5) : storage buffer slot 4 (SkinningMatrices : float4x4 bones[])
//   buffer(8) : push constants (PbrPush, 96 bytes <= 128 bytes)

struct PbrSkinnedVertexIn
{
  float3 v3Position [[attribute(0)]];
  float3 v3Normal   [[attribute(1)]];
  float2 v2Uv       [[attribute(2)]];
  float4 v4Tangent  [[attribute(3)]];
  ushort4 u4Joints  [[attribute(4)]];
  float4 v4Weights  [[attribute(5)]];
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

// Must match PbrVertexOut in assets/shaders/pbr.metal identically.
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

vertex PbrVertexOut VertexMain(PbrSkinnedVertexIn oIn [[stage_in]],
                               uint uInstance [[instance_id]],
                               const device float4x4 *pModels [[buffer(1)]],
                               const device float4x4 *pSkinningMatrices [[buffer(5)]],
                               constant PbrPush &oPush [[buffer(8)]])
{
  const float4x4 m4Model = pModels[uInstance];
  const float4x4 m4Skin = ComputeSkinMatrix(oIn.u4Joints,
                                            oIn.v4Weights,
                                            pSkinningMatrices,
                                            oPush.uSkinningOffset,
                                            oPush.uSkinningJointCount);
  const float4x4 m4WorldSkin = m4Model * m4Skin;

  const float4 v4WorldPos = m4WorldSkin * float4(oIn.v3Position, 1.0f);
  const float3x3 m3Linear = float3x3(m4WorldSkin[0].xyz, m4WorldSkin[1].xyz, m4WorldSkin[2].xyz);
  const float3x3 m3Normal = InverseTranspose3x3(m3Linear);

  const float3 v3RawNormal = m3Normal * oIn.v3Normal;
  const float fNormalLen = length(v3RawNormal);
  const float3 v3WorldNormal = (fNormalLen > 1e-5f) ? (v3RawNormal / fNormalLen) : float3(0.0f, 1.0f, 0.0f);

  const float3 v3RawTangent = m3Linear * oIn.v4Tangent.xyz;
  const float fTangentLen = length(v3RawTangent);
  const float3 v3WorldTangent = (fTangentLen > 1e-5f) ? (v3RawTangent / fTangentLen) : float3(1.0f, 0.0f, 0.0f);

  PbrVertexOut oOut;
  oOut.v3WorldPos = v4WorldPos.xyz;
  oOut.v3Normal = v3WorldNormal;
  oOut.v2Uv = oIn.v2Uv;
  oOut.v4Tangent = float4(v3WorldTangent, oIn.v4Tangent.w);
  oOut.v4Position = oPush.m4ViewProj * v4WorldPos;
  return oOut;
}
