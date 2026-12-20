#include <metal_stdlib>
using namespace metal;

// MSL twin of mesh.vert/mesh.frag (F0-03). Binding contract used by MetalDevice.mm:
//   buffer(0)      : vertex stream (described by an MTLVertexDescriptor built from PipelineDesc3D)
//   buffer(1 + n)  : storage buffer slot n (BindStorageBuffer), n in [0, 3]
//   buffer(8)      : push constants (SetPushConstants -> setVertexBytes/setFragmentBytes, <= 128 bytes)
// Metal NDC has +Y up and z in [0,1], so no viewport flip is needed (Vulkan flips via negative height).

struct MeshVertexIn
{
  float3 v3Position [[attribute(0)]];
  float3 v3Normal   [[attribute(1)]];
};

struct MeshPush
{
  float4x4 m4ViewProj;
};

struct MeshOut
{
  float4 v4Position [[position]];
  float3 v3Normal;
};

vertex MeshOut MeshVertexMain(MeshVertexIn in [[stage_in]],
                              uint uInstance [[instance_id]],
                              const device float4x4 *pModels [[buffer(1)]],
                              constant MeshPush &oPush [[buffer(8)]])
{
  float4x4 m4Model = pModels[uInstance];
  MeshOut out;
  out.v3Normal = float3x3(m4Model[0].xyz, m4Model[1].xyz, m4Model[2].xyz) * in.v3Normal;
  out.v4Position = oPush.m4ViewProj * m4Model * float4(in.v3Position, 1.0f);
  return out;
}

fragment float4 MeshFragmentMain(MeshOut in [[stage_in]])
{
  return float4(normalize(in.v3Normal) * 0.5f + 0.5f, 1.0f);
}
