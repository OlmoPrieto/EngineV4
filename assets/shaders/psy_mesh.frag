#version 450
#extension GL_EXT_nonuniform_qualifier : require

// PSY Hardware-Instanced Mesh Particle Fragment Shader (F6-03d, PLAN_PSY.md §5.4).
// Supports HDR linear color, Bindless albedo texture (set = 1, binding = 0),
// optional Lit wrap-diffuse shading from F3-02 Light SSBO (set = 0, binding = 2),
// AlphaTest discard, Reverse-Z Soft Particles fade, and PremultipliedAlpha output.

layout(location = 0) in vec4 fragColor;
layout(location = 1) in vec2 fragUv;
layout(location = 2) in vec2 fragFadeAndCutoff;
layout(location = 3) flat in uint fragTexIndex;
layout(location = 4) flat in uint fragRenderFlags;
layout(location = 5) in vec3 fragWorldPos;
layout(location = 6) in vec3 fragWorldNormal;
layout(location = 7) flat in float fragLightingWrap;

layout(location = 0) out vec4 outColor;

const uint kMaxPointLights = 64u;
const uint kLightSceneDirEnabledBit = 1u;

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
  GpuPointLight pointLights[kMaxPointLights];
};

layout(std430, set = 0, binding = 2) readonly buffer Lights
{
  GpuLightSceneData lightScene;
} lightBuffer;

layout(set = 1, binding = 0) uniform sampler2D uBindlessTextures[];

layout(push_constant) uniform PsyParticlePush
{
  mat4 viewProj;
  vec4 cameraRightAndProj22;
  vec4 cameraUpAndProj32;
  vec4 cameraPosAndAlphaCutoff;
  uint particleOffset;
  uint particleCount;
  uint indexCountPerSprite;
  uint depthTextureIndex;
} pushData;

const uint kInvalidBindlessIndex = 0xFFFFFFFFu;
const uint kFlagAlphaTest = 1u << 3u;
const uint kFlagSoftParticles = 1u << 4u;
const uint kFlagPremultipliedRgb = 1u << 5u;
const uint kFlagLit = 1u << 6u;
const float kMinDepthLinearizeDenom = 1e-7;
const float kMinSoftFadeDistance = 1e-5;

vec3 SafeNormalize(vec3 v, vec3 fallback)
{
  float lenSq = dot(v, v);
  if (lenSq > 1e-10)
  {
    return v * inversesqrt(lenSq);
  }
  return fallback;
}

float LinearizeReverseZDepth(float zNdc, float proj22, float proj32)
{
  float clampedNdc = clamp(zNdc, 0.0, 1.0);
  float safeNum = max(proj32, 0.0);
  float safeDen = max(clampedNdc + proj22, kMinDepthLinearizeDenom);
  return safeNum / safeDen;
}

float ComputeSoftParticleFade(float sceneLinearDepth, float particleLinearDepth, float softFadeDistance)
{
  if (softFadeDistance <= kMinSoftFadeDistance)
  {
    return 1.0;
  }
  float depthDelta = sceneLinearDepth - particleLinearDepth;
  if (depthDelta <= 0.0)
  {
    return 0.0;
  }
  float t = clamp(depthDelta / softFadeDistance, 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

vec3 EvaluateWrapLighting(vec3 worldPos, vec3 worldNormal, float wrap)
{
  vec3 N = SafeNormalize(worldNormal, vec3(0.0, 1.0, 0.0));
  float clampedWrap = clamp(wrap, 0.0, 1.0);
  float invOnePlusWrap = 1.0 / (1.0 + clampedWrap);

  float ambientIntensity = max(lightBuffer.lightScene.ambientColorIntensity.w, 0.0);
  vec3 lighting = lightBuffer.lightScene.ambientColorIntensity.rgb * ambientIntensity;

  if ((lightBuffer.lightScene.flags & kLightSceneDirEnabledBit) != 0u)
  {
    vec3 L = SafeNormalize(lightBuffer.lightScene.directionalLight.directionIntensity.xyz, vec3(0.0, 1.0, 0.0));
    float intensity = max(lightBuffer.lightScene.directionalLight.directionIntensity.w, 0.0);
    float wrapDiff = clamp((dot(N, L) + clampedWrap) * invOnePlusWrap, 0.0, 1.0);
    lighting += lightBuffer.lightScene.directionalLight.colorFlags.rgb * (intensity * wrapDiff);
  }

  uint pointCount = min(lightBuffer.lightScene.pointLightCount, kMaxPointLights);
  for (uint i = 0u; i < pointCount; ++i)
  {
    GpuPointLight pl = lightBuffer.lightScene.pointLights[i];
    vec3 toLight = pl.positionRadius.xyz - worldPos;
    float distSq = dot(toLight, toLight);
    float radius = max(pl.positionRadius.w, 1e-4);
    if (distSq < radius * radius)
    {
      float dist = sqrt(max(distSq, 1e-6));
      vec3 L = toLight / dist;
      float falloff = clamp(1.0 - (dist / radius), 0.0, 1.0);
      float attenuation = (falloff * falloff) / (distSq + 1.0);
      float wrapDiff = clamp((dot(N, L) + clampedWrap) * invOnePlusWrap, 0.0, 1.0);
      lighting += pl.colorIntensity.rgb * (max(pl.colorIntensity.w, 0.0) * attenuation * wrapDiff);
    }
  }

  return lighting;
}

void main()
{
  vec4 texSample = vec4(1.0);
  if (fragTexIndex != kInvalidBindlessIndex)
  {
    texSample = texture(uBindlessTextures[nonuniformEXT(fragTexIndex)], fragUv);
  }

  vec4 finalColor = texSample * fragColor;

  if ((fragRenderFlags & kFlagAlphaTest) != 0u)
  {
    float cutoff = (fragFadeAndCutoff.y > 0.0) ? fragFadeAndCutoff.y : pushData.cameraPosAndAlphaCutoff.w;
    if (finalColor.a < cutoff)
    {
      discard;
    }
  }

  if ((fragRenderFlags & kFlagLit) != 0u)
  {
    finalColor.rgb *= EvaluateWrapLighting(fragWorldPos, fragWorldNormal, fragLightingWrap);
  }

  float softFadeDistance = fragFadeAndCutoff.x;
  if (((fragRenderFlags & kFlagSoftParticles) != 0u) &&
      (softFadeDistance > kMinSoftFadeDistance) &&
      (pushData.depthTextureIndex != kInvalidBindlessIndex))
  {
    ivec2 depthSize = textureSize(uBindlessTextures[nonuniformEXT(pushData.depthTextureIndex)], 0);
    if (depthSize.x > 0 && depthSize.y > 0)
    {
      ivec2 pixelCoord = clamp(ivec2(gl_FragCoord.xy), ivec2(0), depthSize - ivec2(1));
      float sceneDepthNdc = texelFetch(uBindlessTextures[nonuniformEXT(pushData.depthTextureIndex)], pixelCoord, 0).r;
      float proj22 = pushData.cameraRightAndProj22.w;
      float proj32 = pushData.cameraUpAndProj32.w;
      float sceneLinear = LinearizeReverseZDepth(sceneDepthNdc, proj22, proj32);
      float particleLinear = LinearizeReverseZDepth(gl_FragCoord.z, proj22, proj32);
      finalColor.a *= ComputeSoftParticleFade(sceneLinear, particleLinear, softFadeDistance);
    }
  }

  if ((fragRenderFlags & kFlagPremultipliedRgb) != 0u)
  {
    finalColor.rgb *= finalColor.a;
  }

  outColor = finalColor;
}
