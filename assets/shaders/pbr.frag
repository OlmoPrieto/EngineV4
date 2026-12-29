#version 450
#extension GL_EXT_nonuniform_qualifier : require

// PBR Metallic-Roughness fragment shader (F3-01 + F3-02 + F3-03b).
// Implements Cook-Torrance BRDF (GGX NDF, Schlick-Fresnel, Smith Schlick-GGX geometry)
// reading materials from SSBO slot 1, lighting from SSBO slot 2 (F3-01 directional + F3-02 point lights),
// directional shadow data from SSBO slot 3 (F3-03b PCF 3x3 + normal offset bias, Reverse-Z),
// and textures via Bindless descriptor indexing (set = 1, binding = 0).

layout(location = 0) in vec3 fragWorldPos;
layout(location = 1) in vec3 fragNormal;
layout(location = 2) in vec2 fragUv;
layout(location = 3) in vec4 fragTangent;

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265359;
const float MIN_ROUGHNESS = 0.04;
const uint MAX_POINT_LIGHTS = 64u;
const uint MATERIAL_ALPHA_MODE_MASK = 3u;
const uint MATERIAL_DOUBLE_SIDED_BIT = 4u;
const uint LIGHT_SCENE_DIR_ENABLED_BIT = 1u;
const uint SHADOW_ENABLED_BIT = 1u;
const uint SHADOW_PCF3X3_BIT = 2u;
const uint INVALID_BINDLESS_INDEX = 0xFFFFFFFFu;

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

struct GpuDirectionalLight
{
  vec4 directionIntensity; // xyz = normalized direction toward light (L), w = intensity
  vec4 colorFlags;         // xyz = linear RGB color, w = reserved
};

struct GpuPointLight
{
  vec4 positionRadius; // xyz = world position, w = attenuation radius
  vec4 colorIntensity; // xyz = linear RGB color, w = intensity
};

struct GpuLightSceneData
{
  GpuDirectionalLight directionalLight;
  vec4 ambientColorIntensity; // xyz = linear ambient RGB, w = intensity
  uint pointLightCount;
  uint flags;
  uint reserved0;
  uint reserved1;
  GpuPointLight pointLights[MAX_POINT_LIGHTS];
};

struct GpuDirectionalShadowData
{
  mat4 lightViewProj;
  vec4 biasAndTexelSize; // x = receiverDepthBias, y = normalOffsetBias, z = 1/W, w = 1/H
  uint shadowMapBindlessIndex;
  uint flags;
  uint shadowMapWidth;
  uint shadowMapHeight;
};

layout(std430, set = 0, binding = 1) readonly buffer Materials
{
  GpuMaterialData materials[];
} materialBuffer;

layout(std430, set = 0, binding = 2) readonly buffer Lights
{
  GpuLightSceneData lightScene;
} lightBuffer;

layout(std430, set = 0, binding = 3) readonly buffer Shadows
{
  GpuDirectionalShadowData shadowData;
} shadowBuffer;

layout(set = 1, binding = 0) uniform sampler2D uBindlessTextures[];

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

float DistributionGGX(float NdotH, float roughness)
{
  float alpha = roughness * roughness;
  float a2 = alpha * alpha;
  float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
  return a2 / max(PI * denom * denom, 1e-7);
}

float GeometrySchlickGGX(float NdotX, float roughness)
{
  float r = roughness + 1.0;
  float k = (r * r) * 0.125;
  return NdotX / max(NdotX * (1.0 - k) + k, 1e-7);
}

float GeometrySmith(float NdotV, float NdotL, float roughness)
{
  return GeometrySchlickGGX(NdotV, roughness) * GeometrySchlickGGX(NdotL, roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0)
{
  float oneMinusCos = clamp(1.0 - cosTheta, 0.0, 1.0);
  float factor = oneMinusCos * oneMinusCos;
  factor = factor * factor * oneMinusCos;
  return F0 + (vec3(1.0) - F0) * factor;
}

vec3 EvaluateCookTorrance(vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 albedo, float metallic, float roughness, vec3 F0)
{
  float NdotL = max(dot(N, L), 0.0);
  if (NdotL <= 0.0)
  {
    return vec3(0.0);
  }

  float NdotV = max(dot(N, V), 1e-4);
  vec3 H = normalize(V + L);
  float NdotH = max(dot(N, H), 0.0);
  float HdotV = max(dot(H, V), 0.0);

  float D = DistributionGGX(NdotH, roughness);
  float G = GeometrySmith(NdotV, NdotL, roughness);
  vec3 F = FresnelSchlick(HdotV, F0);

  vec3 specular = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-5);
  vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
  vec3 diffuse = kD * albedo / PI;

  return (diffuse + specular) * radiance * NdotL;
}

// Evaluates Reverse-Z directional shadow visibility with grazing-angle normal offset bias and optional PCF 3x3.
// Returns 1.0 when fully lit (or outside frustum / disabled), 0.0 when fully occluded.
float SampleDirectionalShadow(vec3 worldPos, vec3 geomNormal, vec3 lightDir)
{
  GpuDirectionalShadowData sd = shadowBuffer.shadowData;
  if ((sd.flags & SHADOW_ENABLED_BIT) == 0u ||
      sd.shadowMapBindlessIndex == INVALID_BINDLESS_INDEX ||
      sd.shadowMapWidth == 0u ||
      sd.shadowMapHeight == 0u)
  {
    return 1.0;
  }

  float NdotLGeom = clamp(dot(geomNormal, lightDir), 0.0, 1.0);
  float slopeFactor = 1.0 - NdotLGeom;
  float normalOffsetBias = max(sd.biasAndTexelSize.y, 0.0);
  vec3 biasedWorldPos = worldPos + geomNormal * (normalOffsetBias * slopeFactor);

  vec4 lightClip = sd.lightViewProj * vec4(biasedWorldPos, 1.0);
  float invW = (abs(lightClip.w) > 1e-6) ? (1.0 / lightClip.w) : 1.0;
  vec3 lightNdc = lightClip.xyz * invW;
  vec2 shadowUv = vec2(lightNdc.x * 0.5 + 0.5, 0.5 - lightNdc.y * 0.5);
  float receiverDepth = lightNdc.z;

  if (shadowUv.x < 0.0 || shadowUv.x > 1.0 ||
      shadowUv.y < 0.0 || shadowUv.y > 1.0 ||
      receiverDepth < 0.0 || receiverDepth > 1.0)
  {
    return 1.0;
  }

  float receiverDepthBias = max(sd.biasAndTexelSize.x, 0.0);
  float depthBias = receiverDepthBias * (1.0 + slopeFactor);
  float biasedReceiverDepth = receiverDepth + depthBias;

  if ((sd.flags & SHADOW_PCF3X3_BIT) != 0u)
  {
    vec2 texelSize = sd.biasAndTexelSize.zw;
    float visibility = 0.0;
    for (int y = -1; y <= 1; ++y)
    {
      for (int x = -1; x <= 1; ++x)
      {
        vec2 sampleUv = clamp(shadowUv + vec2(float(x), float(y)) * texelSize, vec2(0.0), vec2(1.0));
        float casterDepth = textureLod(uBindlessTextures[nonuniformEXT(sd.shadowMapBindlessIndex)], sampleUv, 0.0).r;
        visibility += (biasedReceiverDepth >= casterDepth) ? 1.0 : 0.0;
      }
    }
    return visibility * (1.0 / 9.0);
  }

  float casterDepth = textureLod(uBindlessTextures[nonuniformEXT(sd.shadowMapBindlessIndex)], shadowUv, 0.0).r;
  return (biasedReceiverDepth >= casterDepth) ? 1.0 : 0.0;
}

vec3 ToneMapACES(vec3 x)
{
  x = max(x, vec3(0.0));
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main()
{
  GpuMaterialData mat = materialBuffer.materials[pushData.materialIndex];

  vec4 albedoSample = texture(uBindlessTextures[nonuniformEXT(mat.albedoTexIndex)], fragUv);
  vec4 baseColor = albedoSample * mat.albedoFactor;

  uint alphaMode = mat.flags & MATERIAL_ALPHA_MODE_MASK;
  if (alphaMode == 1u && baseColor.a < mat.alphaCutoff)
  {
    discard;
  }

  float metallic = clamp(texture(uBindlessTextures[nonuniformEXT(mat.metallicTexIndex)], fragUv).b * mat.metallicFactor,
                         0.0, 1.0);
  float roughness = clamp(texture(uBindlessTextures[nonuniformEXT(mat.roughnessTexIndex)], fragUv).g * mat.roughnessFactor,
                          MIN_ROUGHNESS, 1.0);
  vec3 emissive = texture(uBindlessTextures[nonuniformEXT(mat.emissiveTexIndex)], fragUv).rgb * mat.emissiveFactor;

  vec3 geomN = normalize(fragNormal);
  vec3 N = geomN;
  vec3 tangentProj = fragTangent.xyz - N * dot(fragTangent.xyz, N);
  float tangentLen = length(tangentProj);
  if (tangentLen > 1e-5)
  {
    vec3 T = tangentProj / tangentLen;
    vec3 B = cross(N, T) * fragTangent.w;
    vec3 mapN = texture(uBindlessTextures[nonuniformEXT(mat.normalTexIndex)], fragUv).xyz * 2.0 - 1.0;
    mapN.xy *= mat.normalScale;
    N = normalize(mat3(T, B, N) * mapN);
  }

  bool isDoubleSided = (mat.flags & MATERIAL_DOUBLE_SIDED_BIT) != 0u;
  if (isDoubleSided && !gl_FrontFacing)
  {
    geomN = -geomN;
    N = -N;
  }

  vec3 V = normalize(pushData.cameraPos - fragWorldPos);
  vec3 F0 = mix(vec3(0.04), baseColor.rgb, metallic);

  vec3 Lo = vec3(0.0);

  // Directional light contribution (F3-01 + F3-03b directional shadow PCF 3x3).
  if ((lightBuffer.lightScene.flags & LIGHT_SCENE_DIR_ENABLED_BIT) != 0u)
  {
    vec3 L = normalize(lightBuffer.lightScene.directionalLight.directionIntensity.xyz);
    if (dot(N, L) > 0.0)
    {
      float shadowVisibility = SampleDirectionalShadow(fragWorldPos, geomN, L);
      float intensity = max(lightBuffer.lightScene.directionalLight.directionIntensity.w, 0.0);
      vec3 radiance = lightBuffer.lightScene.directionalLight.colorFlags.rgb * intensity;
      Lo += EvaluateCookTorrance(N, V, L, radiance, baseColor.rgb, metallic, roughness, F0) * shadowVisibility;
    }
  }

  // Point lights contribution (F3-02: up to 64 active point lights synced from ECS).
  uint pointCount = min(lightBuffer.lightScene.pointLightCount, MAX_POINT_LIGHTS);
  for (uint i = 0u; i < pointCount; ++i)
  {
    GpuPointLight pl = lightBuffer.lightScene.pointLights[i];
    vec3 toLight = pl.positionRadius.xyz - fragWorldPos;
    float distSq = dot(toLight, toLight);
    float radius = max(pl.positionRadius.w, 1e-4);
    if (distSq < radius * radius)
    {
      float dist = sqrt(max(distSq, 1e-6));
      vec3 L = toLight / dist;
      float falloff = clamp(1.0 - (dist / radius), 0.0, 1.0);
      float attenuation = (falloff * falloff) / (distSq + 1.0);
      vec3 radiance = pl.colorIntensity.rgb * max(pl.colorIntensity.w, 0.0) * attenuation;
      Lo += EvaluateCookTorrance(N, V, L, radiance, baseColor.rgb, metallic, roughness, F0);
    }
  }

  vec3 ambientColor = lightBuffer.lightScene.ambientColorIntensity.rgb;
  float ambientIntensity = max(lightBuffer.lightScene.ambientColorIntensity.w, 0.0);
  vec3 ambient = baseColor.rgb * ambientColor * ambientIntensity * (1.0 - 0.5 * metallic);

  vec3 linearColor = ambient + Lo + emissive;
  vec3 mapped = ToneMapACES(linearColor);
  vec3 srgbColor = pow(mapped, vec3(1.0 / 2.2));

  outColor = vec4(srgbColor, (alphaMode == 2u) ? baseColor.a : 1.0);
}
