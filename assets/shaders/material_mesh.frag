#version 450
#extension GL_EXT_nonuniform_qualifier : require

// Material mesh fragment shader (F1-05b).
// Reads SGpuMaterialData from SSBO slot 1 and samples all PBR texture slots via Bindless indices.
layout(location = 0) in vec3 fragWorldPos;
layout(location = 1) in vec3 fragNormal;
layout(location = 2) in vec2 fragUv;
layout(location = 3) in vec4 fragTangent;

layout(location = 0) out vec4 outColor;

struct GpuMaterialData
{
  vec4 albedoFactor;
  vec3 emissiveFactor;
  float metallicFactor;

  float roughnessFactor;
  float normalScale;
  float alphaCutoff;
  uint flags;

  uint albedoTexIndex;
  uint metallicTexIndex;
  uint roughnessTexIndex;
  uint normalTexIndex;

  uint emissiveTexIndex;
  uint pad0;
  uint pad1;
  uint pad2;
};

layout(std430, set = 0, binding = 1) readonly buffer Materials
{
  GpuMaterialData materials[];
} materialBuffer;

layout(set = 1, binding = 0) uniform sampler2D uBindlessTextures[];

layout(push_constant) uniform MaterialMeshPush
{
  mat4 viewProj;
  vec3 cameraPos;
  uint materialIndex;
} pushData;

void main()
{
  GpuMaterialData mat = materialBuffer.materials[pushData.materialIndex];

  vec4 albedoSample = texture(uBindlessTextures[nonuniformEXT(mat.albedoTexIndex)], fragUv);
  vec4 baseColor = albedoSample * mat.albedoFactor;

  uint alphaMode = mat.flags & 3u;
  if (alphaMode == 1u && baseColor.a < mat.alphaCutoff)
  {
    discard;
  }

  float metallic = clamp(texture(uBindlessTextures[nonuniformEXT(mat.metallicTexIndex)], fragUv).b * mat.metallicFactor, 0.0, 1.0);
  float roughness = clamp(texture(uBindlessTextures[nonuniformEXT(mat.roughnessTexIndex)], fragUv).g * mat.roughnessFactor, 0.04, 1.0);
  vec3 emissive = texture(uBindlessTextures[nonuniformEXT(mat.emissiveTexIndex)], fragUv).rgb * mat.emissiveFactor;

  vec3 n = normalize(fragNormal);
  vec3 t = normalize(fragTangent.xyz - n * dot(fragTangent.xyz, n));
  vec3 b = cross(n, t) * fragTangent.w;
  vec3 mapN = texture(uBindlessTextures[nonuniformEXT(mat.normalTexIndex)], fragUv).xyz * 2.0 - 1.0;
  mapN.xy *= mat.normalScale;
  vec3 normal = normalize(mat3(t, b, n) * mapN);

  vec3 lightDir = normalize(vec3(0.55, 0.80, 0.45));
  vec3 viewDir = normalize(pushData.cameraPos - fragWorldPos);
  vec3 halfDir = normalize(lightDir + viewDir);

  float ndotl = max(dot(normal, lightDir), 0.0);
  float ndoth = max(dot(normal, halfDir), 0.0);
  float shininess = mix(128.0, 8.0, roughness);
  float specTerm = pow(ndoth, shininess) * mix(0.25, 1.0, metallic);

  vec3 diffuseColor = baseColor.rgb * (1.0 - metallic);
  vec3 specColor = mix(vec3(0.04), baseColor.rgb, metallic);
  vec3 ambient = baseColor.rgb * 0.18;
  vec3 litColor = ambient + diffuseColor * ndotl + specColor * specTerm + emissive;

  outColor = vec4(litColor, (alphaMode == 2u) ? baseColor.a : 1.0);
}
