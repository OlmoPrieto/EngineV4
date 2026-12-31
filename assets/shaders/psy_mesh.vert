#version 450

// PSY Hardware-Instanced Mesh Particle Vertex Shader (F6-03d, PLAN_PSY.md §5.4).
// Vertex layout matches assets::MeshVertex (48 bytes, Right-Handed Y-Up, CCW front faces).
// Reads SGpuParticleMeshInstanceData (96B = 6 x 16B blocks) from SSBO set = 0, binding = 0
// indexed via pushData.particleOffset + uint(gl_InstanceIndex).

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inTangent;

struct GpuParticleMeshInstanceData
{
  vec4 modelRow0;      // Row 0 of 3x4 affine world transform
  vec4 modelRow1;      // Row 1 of 3x4 affine world transform
  vec4 modelRow2;      // Row 2 of 3x4 affine world transform
  vec4 color;          // rgb = linear HDR color, a = linear opacity [0, 1]
  vec4 materialParams; // x = softFadeDistance, y = alphaCutoff, z = metallic, w = roughness
  uint textureIndex;
  uint renderFlags;
  uint auxData0;       // Low 16 bits: encoded Lit wrap diffuse (0 = default 0.5)
  uint particleId;
};

layout(std430, set = 0, binding = 0) readonly buffer ParticleMeshInstanceBuffer
{
  GpuParticleMeshInstanceData instances[];
} instanceBuffer;

layout(push_constant) uniform PsyParticlePush
{
  mat4 viewProj;
  vec4 cameraRightAndProj22;    // xyz = normalized CameraRight, w = Reverse-Z proj22
  vec4 cameraUpAndProj32;       // xyz = normalized CameraUp, w = Reverse-Z proj32
  vec4 cameraPosAndAlphaCutoff; // xyz = CameraPos, w = batch alphaCutoff fallback
  uint particleOffset;          // Base instance offset into instanceBuffer
  uint particleCount;           // Instance count in this batch (bounds guard)
  uint indexCountPerSprite;     // Unused for Mesh (reserved)
  uint depthTextureIndex;       // Bindless scene depth index for Soft Particles
} pushData;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec2 fragUv;
layout(location = 2) out vec2 fragFadeAndCutoff;
layout(location = 3) flat out uint fragTexIndex;
layout(location = 4) flat out uint fragRenderFlags;
layout(location = 5) out vec3 fragWorldPos;
layout(location = 6) out vec3 fragWorldNormal;
layout(location = 7) flat out float fragLightingWrap;

vec3 SafeNormalize(vec3 v, vec3 fallback)
{
  float lenSq = dot(v, v);
  if (lenSq > 1e-10)
  {
    return v * inversesqrt(lenSq);
  }
  return fallback;
}

float UnpackLightingWrap(uint auxData0)
{
  uint encoded = auxData0 & 0xFFFFu;
  if (encoded == 0u)
  {
    return 0.5;
  }
  return float(encoded - 1u) / 65534.0;
}

mat3 SafeInverseTranspose3x3(mat3 m)
{
  vec3 c0 = cross(m[1], m[2]);
  vec3 c1 = cross(m[2], m[0]);
  vec3 c2 = cross(m[0], m[1]);
  float det = dot(m[0], c0);
  if (abs(det) <= 1e-8)
  {
    return mat3(1.0);
  }
  float invDet = 1.0 / det;
  return mat3(c0 * invDet, c1 * invDet, c2 * invDet);
}

void main()
{
  uint localInstance = uint(gl_InstanceIndex);
  if (localInstance >= pushData.particleCount)
  {
    fragColor = vec4(0.0);
    fragUv = vec2(0.0);
    fragFadeAndCutoff = vec2(0.0);
    fragTexIndex = 0xFFFFFFFFu;
    fragRenderFlags = 0u;
    fragWorldPos = vec3(0.0);
    fragWorldNormal = vec3(0.0, 1.0, 0.0);
    fragLightingWrap = 0.5;
    gl_Position = vec4(0.0, 0.0, -2.0, 1.0);
    return;
  }

  GpuParticleMeshInstanceData inst = instanceBuffer.instances[pushData.particleOffset + localInstance];

  vec4 localPos4 = vec4(inPosition, 1.0);
  vec3 worldPos = vec3(
      dot(inst.modelRow0, localPos4),
      dot(inst.modelRow1, localPos4),
      dot(inst.modelRow2, localPos4));

  mat3 model3 = mat3(
      vec3(inst.modelRow0.x, inst.modelRow1.x, inst.modelRow2.x),
      vec3(inst.modelRow0.y, inst.modelRow1.y, inst.modelRow2.y),
      vec3(inst.modelRow0.z, inst.modelRow1.z, inst.modelRow2.z));
  mat3 normalMat = SafeInverseTranspose3x3(model3);
  vec3 worldNormal = SafeNormalize(normalMat * inNormal, vec3(0.0, 1.0, 0.0));

  fragColor = inst.color;
  fragUv = inUv;
  fragFadeAndCutoff = inst.materialParams.xy;
  fragTexIndex = inst.textureIndex;
  fragRenderFlags = inst.renderFlags;
  fragWorldPos = worldPos;
  fragWorldNormal = worldNormal;
  fragLightingWrap = UnpackLightingWrap(inst.auxData0);
  gl_Position = pushData.viewProj * vec4(worldPos, 1.0);
}
