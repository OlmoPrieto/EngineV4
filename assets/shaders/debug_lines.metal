#include <metal_stdlib>
using namespace metal;

// MSL twin of debug_lines.vert / debug_lines.frag (F4-05b).
// Binding contract used by MetalDevice.mm:
//   buffer(0) : vertex stream (SDebugLineVertex: float3 position + uchar4 normalized RGBA color)
//   buffer(8) : push constants (float4x4 m4ViewProj, 64 bytes <= 128)

struct DebugLineVertexIn
{
  float3 v3Position [[attribute(0)]];
  float4 v4Color    [[attribute(1)]];
};

struct DebugLinePush
{
  float4x4 m4ViewProj;
};

struct DebugLineOut
{
  float4 v4Position [[position]];
  float4 v4Color;
};

vertex DebugLineOut DebugLineVertexMain(DebugLineVertexIn in [[stage_in]],
                                        constant DebugLinePush &oPush [[buffer(8)]])
{
  DebugLineOut out;
  out.v4Position = oPush.m4ViewProj * float4(in.v3Position, 1.0f);
  out.v4Color = in.v4Color;
  return out;
}

fragment float4 DebugLineFragmentMain(DebugLineOut in [[stage_in]])
{
  return in.v4Color;
}
