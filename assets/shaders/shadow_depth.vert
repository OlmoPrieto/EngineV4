#version 450

// Directional shadow depth-only vertex shader (F3-03a).
// Vertex layout matches assets::MeshVertex (location 0 = position, 48-byte stride).
// Storage buffer bindings:
//   set = 0, binding = 0 : Instances (mat4 model[])
layout(location = 0) in vec3 inPosition;

layout(std430, set = 0, binding = 0) readonly buffer Instances
{
  mat4 model[];
} instances;

layout(push_constant) uniform ShadowPush
{
  mat4 lightViewProj;
  uint skinningOffset;
  uint skinningJointCount;
  uint pad0;
  uint pad1;
} pushData;

void main()
{
  mat4 model = instances.model[gl_InstanceIndex];
  gl_Position = pushData.lightViewProj * (model * vec4(inPosition, 1.0));
}
