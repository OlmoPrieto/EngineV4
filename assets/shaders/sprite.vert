#version 450

layout(location = 0) in vec2 inPosition;
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec4 inColor;
layout(location = 0) out vec2 fragUV;
layout(location = 1) out vec4 fragColor;

layout(push_constant) uniform RendererPush
{
  vec2 resolution;
  float renderTargetFlip;
  float time;
  vec4 userData[7];
} pushData;

void main()
{
  vec2 position = inPosition;
  if (pushData.renderTargetFlip > 0.5)
    position.y = pushData.resolution.y - position.y;
  vec2 clip = position / pushData.resolution * 2.0 - 1.0;
  gl_Position = vec4(clip, 0.0, 1.0);
  fragUV = inUV;
  fragColor = inColor;
}
