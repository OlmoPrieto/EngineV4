#version 450
#extension GL_EXT_nonuniform_qualifier : require

// Bindless 3D fragment shader (F0-04).
// Global texture table bound by VulkanDevice at set = 1, binding = 0.
layout(location = 0) in vec2 fragUv;
layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 0) uniform sampler2D uBindlessTextures[];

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
  vec4 colorA = texture(uBindlessTextures[nonuniformEXT(pushData.texIndexA)], fragUv);
  vec4 colorB = texture(uBindlessTextures[nonuniformEXT(pushData.texIndexB)], fragUv);
  outColor = mix(colorA, colorB, clamp(pushData.blendFactor, 0.0, 1.0));
}
