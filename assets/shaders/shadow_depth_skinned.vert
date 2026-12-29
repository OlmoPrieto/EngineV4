#version 450

// Directional shadow depth-only GPU-skinned vertex shader (F5-02).
// Vertex layout matches assets::SkinnedMeshVertex (80-byte stride):
//   location 0 : position (vec3,  offset  0)
//   location 4 : joints   (uvec4, offset 48, VK_FORMAT_R16G16B16A16_UINT)
//   location 5 : weights  (vec4,  offset 64)
//
// Storage buffer bindings:
//   set = 0, binding = 0 : Instances        (mat4 model[])
//   set = 0, binding = 4 : SkinningMatrices (mat4 bones[])
layout(location = 0) in vec3 inPosition;
layout(location = 4) in uvec4 inJoints;
layout(location = 5) in vec4 inWeights;

layout(std430, set = 0, binding = 0) readonly buffer Instances
{
  mat4 model[];
} instances;

layout(std430, set = 0, binding = 4) readonly buffer SkinningMatrices
{
  mat4 bones[];
} skinning;

layout(push_constant) uniform ShadowPush
{
  mat4 lightViewProj;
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
  vec4 worldPos = (model * skinMat) * vec4(inPosition, 1.0);
  gl_Position = pushData.lightViewProj * worldPos;
}
