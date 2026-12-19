#include <metal_stdlib>
using namespace metal;

struct VertexIn
{
  float2 position [[attribute(0)]];
  float2 uv       [[attribute(1)]];
  float4 color    [[attribute(2)]];
};

struct VertexOut
{
  float4 position [[position]];
  float2 uv;
  float4 color;
};

struct RendererPush
{
  float2 resolution;
  float renderTargetFlip;
  float time;
  float4 userData[7];
};

vertex VertexOut SpriteVertexMain(VertexIn in [[stage_in]],
                                  constant RendererPush &pushData [[buffer(1)]])
{
  float2 pos = in.position;
  if (pushData.renderTargetFlip > 0.5f)
    pos.y = pushData.resolution.y - pos.y;

  // Metal clip space has +Y pointing up while 2D coordinates and textures are top-down.
  float2 clip;
  clip.x = (pos.x / pushData.resolution.x) * 2.0f - 1.0f;
  clip.y = 1.0f - (pos.y / pushData.resolution.y) * 2.0f;

  VertexOut out;
  out.position = float4(clip, 0.0f, 1.0f);
  out.uv = in.uv;
  out.color = in.color;
  return out;
}

fragment float4 SpriteFragmentMain(VertexOut in [[stage_in]],
                                   texture2d<float> sourceTexture [[texture(0)]],
                                   sampler sourceSampler [[sampler(0)]],
                                   constant RendererPush &pushData [[buffer(1)]])
{
  (void)pushData;
  return sourceTexture.sample(sourceSampler, in.uv) * in.color;
}
