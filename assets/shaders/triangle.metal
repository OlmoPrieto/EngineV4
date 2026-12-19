#include <metal_stdlib>
using namespace metal;

struct TriangleOut
{
  float4 position [[position]];
  float3 color;
};

vertex TriangleOut TriangleVertexMain(uint uVertexId [[vertex_id]])
{
  // Metal clip space has +Y up; coordinates mirror triangle.vert in Vulkan (-Y up).
  constexpr float2 av2Positions[3] =
  {
    float2( 0.0f,  0.65f),
    float2( 0.65f, -0.55f),
    float2(-0.65f, -0.55f)
  };
  constexpr float3 av3Colors[3] =
  {
    float3(1.0f, 0.20f, 0.15f),
    float3(0.15f, 0.85f, 0.35f),
    float3(0.20f, 0.40f, 1.0f)
  };

  TriangleOut out;
  out.position = float4(av2Positions[uVertexId], 0.0f, 1.0f);
  out.color = av3Colors[uVertexId];
  return out;
}

fragment float4 TriangleFragmentMain(TriangleOut in [[stage_in]])
{
  return float4(in.color, 1.0f);
}
