#version 450

// PBR Metallic-Roughness GPU-skinned vertex shader (F5-02).
// Vertex layout matches assets::SkinnedMeshVertex (80 bytes, Right-Handed Y-Up, CCW front faces):
//   location 0 : position (vec3,  offset  0)
//   location 1 : normal   (vec3,  offset 12)
//   location 2 : uv       (vec2,  offset 24)
//   location 3 : tangent  (vec4,  offset 32)
//   location 4 : joints   (uvec4, offset 48, VK_FORMAT_R16G16B16A16_UINT)
//   location 5 : weights  (vec4,  offset 64)
//
// Storage buffer bindings:
//   set = 0, binding = 0 : Instances        (mat4 model[])
//   set = 0, binding = 4 : SkinningMatrices (mat4 bones[])
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inTangent;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

layout(location = 0) out vec3 fragWorldPos;
layout(location = 1) out vec3 fragNormal;
layout(location = 2) out vec2 fragUv;
layout(location = 3) out vec4 fragTangent;

layout(std430, set = 0, binding = 0) readonly buffer Instances
{
  mat4 model[];
} instances;

layout(std430, set = 0, binding = 4) readonly buffer SkinningMatrices
{
  mat4 bones[];
} skinning;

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

mat4 ComputeSkinMatrix()
{
  float weightSum = inWeights.x + inWeights.y + inWeights.z + inWeights.w;
  if (pushData.skinningJointCount == 0u || weightSum <= 1e-6)
  {
    return mat4(1.0);
  }

  uint maxJoint = pushData.skinningJointCount - 1u;
  uint j0 = pushData.skinningOffset + min(inJoints.x, maxJoint);
  uint j1 = pushData.skinningOffset + min(inJoints.y, maxJoint);
  uint j2 = pushData.skinningOffset + min(inJoints.z, maxJoint);
  uint j3 = pushData.skinningOffset + min(inJoints.w, maxJoint);

  return skinning.bones[j0] * inWeights.x +
         skinning.bones[j1] * inWeights.y +
         skinning.bones[j2] * inWeights.z +
         skinning.bones[j3] * inWeights.w;
}

void main()
{
  mat4 model = instances.model[gl_InstanceIndex];
  mat4 skinMat = ComputeSkinMatrix();
  mat4 worldSkin = model * skinMat;

  vec4 worldPos = worldSkin * vec4(inPosition, 1.0);
  mat3 linear3 = mat3(worldSkin);
  mat3 normalMat = transpose(inverse(linear3));

  vec3 rawNormal = normalMat * inNormal;
  float normalLen = length(rawNormal);
  vec3 worldNormal = (normalLen > 1e-5) ? (rawNormal / normalLen) : vec3(0.0, 1.0, 0.0);

  vec3 rawTangent = linear3 * inTangent.xyz;
  float tangentLen = length(rawTangent);
  vec3 worldTangent = (tangentLen > 1e-5) ? (rawTangent / tangentLen) : vec3(1.0, 0.0, 0.0);

  fragWorldPos = worldPos.xyz;
  fragNormal = worldNormal;
  fragUv = inUv;
  fragTangent = vec4(worldTangent, inTangent.w);
  gl_Position = pushData.viewProj * worldPos;
}
