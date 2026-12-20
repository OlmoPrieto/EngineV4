#version 450

// Material mesh vertex shader (F1-05b).
// Vertex layout matches assets::MeshVertex (48 bytes, Right-Handed Y-Up, CCW front faces).
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inTangent;

layout(location = 0) out vec3 fragWorldPos;
layout(location = 1) out vec3 fragNormal;
layout(location = 2) out vec2 fragUv;
layout(location = 3) out vec4 fragTangent;

layout(std430, set = 0, binding = 0) readonly buffer Instances
{
  mat4 model[];
} instances;

layout(push_constant) uniform MaterialMeshPush
{
  mat4 viewProj;
  vec3 cameraPos;
  uint materialIndex;
} pushData;

void main()
{
  mat4 model = instances.model[gl_InstanceIndex];
  vec4 worldPos = model * vec4(inPosition, 1.0);
  mat3 normalMat = mat3(model);

  fragWorldPos = worldPos.xyz;
  fragNormal = normalize(normalMat * inNormal);
  fragUv = inUv;
  fragTangent = vec4(normalize(normalMat * inTangent.xyz), inTangent.w);
  gl_Position = pushData.viewProj * worldPos;
}
