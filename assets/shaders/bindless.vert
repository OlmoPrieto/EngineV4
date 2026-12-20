#version 450

// Bindless 3D shader (F0-04). Samples two distinct textures in a single draw call using only
// their integer bindless indices from push constants.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inUv;
layout(location = 0) out vec2 fragUv;

layout(push_constant) uniform BindlessPush
{
  mat4 viewProj;
  uint texIndexA;
  uint texIndexB;
  float blendFactor;
  uint pad0;
} pushData;

void main()
{
  fragUv = inUv;
  gl_Position = pushData.viewProj * vec4(inPosition, 1.0);
}
