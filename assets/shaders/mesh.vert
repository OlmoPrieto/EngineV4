#version 450

// 3D RHI test/base shader (F0-03). Conventions: Right-Handed, Y-Up, Reverse-Z, CCW front faces.
// Y is flipped by a negative viewport height on the C++ side, so the projection is GL style.
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 0) out vec3 fragNormal;

// Storage buffer slot 0: one model matrix per instance (BindStorageBuffer(0, ...)).
layout(std430, set = 0, binding = 0) readonly buffer Instances
{
  mat4 model[];
} instances;

// SetPushConstants (<= 128 bytes).
layout(push_constant) uniform MeshPush
{
  mat4 viewProj;
} pushData;

void main()
{
  mat4 model = instances.model[gl_InstanceIndex];
  fragNormal = mat3(model) * inNormal;
  gl_Position = pushData.viewProj * model * vec4(inPosition, 1.0);
}
