#version 450

// PBR Metallic-Roughness vertex shader (F3-01).
// Vertex layout matches assets::MeshVertex (48 bytes, Right-Handed Y-Up, CCW front faces).
// Storage buffer bindings:
//   set = 0, binding = 0 : Instances  (mat4 model[])
//   set = 0, binding = 1 : Materials  (GpuMaterialData[])
//   set = 0, binding = 2 : LightScene (GpuLightSceneData: 1 directional + up to 64 point lights)
//   set = 0, binding = 3 : Shadows    (GpuDirectionalShadowData: F3-03a/b directional shadow map)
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

layout(push_constant) uniform PbrPush
{
  mat4 viewProj;
  vec3 cameraPos;
  uint materialIndex;
  uint skinningOffset;
  uint skinningJointCount;
  uint pad0;
  uint pad1;
} pushData;

void main()
{
  mat4 model = instances.model[gl_InstanceIndex];
  vec4 worldPos = model * vec4(inPosition, 1.0);
  mat3 model3 = mat3(model);
  mat3 normalMat = transpose(inverse(model3));

  vec3 worldNormal = normalize(normalMat * inNormal);
  vec3 rawTangent = model3 * inTangent.xyz;
  float tangentLen = length(rawTangent);
  vec3 worldTangent = (tangentLen > 1e-5) ? (rawTangent / tangentLen) : vec3(1.0, 0.0, 0.0);

  fragWorldPos = worldPos.xyz;
  fragNormal = worldNormal;
  fragUv = inUv;
  fragTangent = vec4(worldTangent, inTangent.w);
  gl_Position = pushData.viewProj * worldPos;
}
