#version 450
#extension GL_EXT_nonuniform_qualifier : require

// PSY Vertex-Pulling Particle Sprite Fragment Shader (F6-03a + F6-03b, PLAN_PSY.md §5.1-5.2).
// Supports HDR linear color, Bindless texture sampling (set = 1, binding = 0),
// Flipbook frame blending with strict half-texel UV clamping (0.5 / texSize),
// Procedural primitives (SoftCircle, Ring, Spark4Point, NoiseDissolve),
// Optional Lit mode reading F3-02 global Light SSBO (set = 0, binding = 2),
// AlphaTest discard, Reverse-Z Soft Particles fade, and PremultipliedAlpha output.

layout(location = 0) in vec4 fragColor;
layout(location = 1) in vec2 fragLocalUv;
layout(location = 2) in vec2 fragFadeAndCutoff;
layout(location = 3) flat in uint fragTexIndex;
layout(location = 4) flat in uint fragRenderFlags;
layout(location = 5) in vec3 fragWorldPos;
layout(location = 6) in vec3 fragWorldNormal;
layout(location = 7) flat in vec4 fragUvRect0;
layout(location = 8) flat in vec4 fragUvRect1;
layout(location = 9) flat in vec4 fragProcAndBlend; // x=param0, y=param1, z=frameBlend, w=lightingWrap
layout(location = 10) flat in uint fragParticleId;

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
const uint kFlagFlipbookBlend = 1u << 7u;
const uint kProcShapeShift = 10u;
const uint kProcShapeMask = 7u;
const uint kProcSoftCircle = 1u;
const uint kProcRing = 2u;
const uint kProcSpark4Point = 3u;
const uint kProcNoiseDissolve = 4u;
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

vec2 ClampFlipbookCellUv(vec2 localUv, vec4 uvRect, vec2 texSize)
{
  vec2 rawUv = uvRect.xy + localUv * uvRect.zw;
  if (texSize.x <= 0.0 || texSize.y <= 0.0)
  {
    return rawUv;
  }
  vec2 p0 = uvRect.xy;
  vec2 p1 = uvRect.xy + uvRect.zw;
  vec2 rMin = min(p0, p1);
  vec2 rMax = max(p0, p1);
  vec2 halfTexel = vec2(0.5) / texSize;
  vec2 inset = min(halfTexel, (rMax - rMin) * 0.5);
  return clamp(rawUv, rMin + inset, rMax - inset);
}

float Hash21(vec2 p)
{
  vec3 p3 = fract(vec3(p.xyx) * 0.1031);
  p3 += dot(p3, p3.yzx + 33.33);
  return fract((p3.x + p3.y) * p3.z);
}

float ValueNoise2D(vec2 p)
{
  vec2 i = floor(p);
  vec2 f = fract(p);
  vec2 u = f * f * (3.0 - 2.0 * f);
  float a = Hash21(i);
  float b = Hash21(i + vec2(1.0, 0.0));
  float c = Hash21(i + vec2(0.0, 1.0));
  float d = Hash21(i + vec2(1.0, 1.0));
  return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float EvaluateProceduralShape(uint shape, vec2 localUv, float param0, float param1, uint particleId)
{
  vec2 centered = (localUv - vec2(0.5)) * 2.0;
  float r = length(centered);
  float aa = max(fwidth(r), 1e-4);

  if (shape == kProcSoftCircle)
  {
    float softness = clamp(param0, 0.01, 1.0);
    float outerRadius = clamp(param1, 0.05, 1.0);
    float inner = max(outerRadius - softness, 0.0);
    float edge0 = min(inner, outerRadius - aa);
    return clamp(1.0 - smoothstep(edge0, outerRadius, r), 0.0, 1.0);
  }

  if (shape == kProcRing)
  {
    float innerRadius = clamp(param0, 0.0, 0.95);
    float edgeSoftness = max(clamp(param1, 0.01, 0.5), aa);
    float outerStart = max(1.0 - edgeSoftness, innerRadius);
    float outerEdge = 1.0 - smoothstep(outerStart, 1.0, r);
    float innerEdge = smoothstep(max(innerRadius - edgeSoftness, 0.0), min(innerRadius + edgeSoftness, 1.0), r);
    return clamp(outerEdge * innerEdge, 0.0, 1.0);
  }

  if (shape == kProcSpark4Point)
  {
    float sharpness = clamp(param0, 1.0, 32.0);
    float coreRadius = max(clamp(param1, 0.05, 0.8), aa);
    vec2 a = abs(centered);
    float radialFade = 1.0 - smoothstep(0.65, 1.0, r);
    float spikeX = exp(-a.y * sharpness) * (1.0 - smoothstep(0.0, 1.0, a.x));
    float spikeY = exp(-a.x * sharpness) * (1.0 - smoothstep(0.0, 1.0, a.y));
    float core = 1.0 - smoothstep(0.0, coreRadius, r);
    return clamp(max(core, max(spikeX, spikeY)) * radialFade, 0.0, 1.0);
  }

  if (shape == kProcNoiseDissolve)
  {
    float threshold = clamp(param0, 0.0, 1.0);
    float noiseScale = clamp(param1, 0.5, 32.0);
    vec2 seedOffset = vec2(
        float(particleId & 255u) * 0.37,
        float((particleId >> 8u) & 255u) * 0.73);
    vec2 np = localUv * noiseScale + seedOffset;
    float n = ValueNoise2D(np) * 0.6667 + ValueNoise2D(np * 2.03 + vec2(17.1, 31.7)) * 0.3333;
    float radial = 1.0 - smoothstep(0.55, 1.0, r);
    float edgeWidth = max(0.08, aa * 2.0);
    return clamp(smoothstep(threshold - edgeWidth, threshold + edgeWidth, n * radial), 0.0, 1.0);
  }

  return 1.0;
}

vec3 EvaluateSpriteWrapLighting(vec3 worldPos, vec3 worldNormal, float wrap)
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
    if ((fragRenderFlags & kFlagFlipbookBlend) != 0u)
    {
      vec2 texSize = vec2(textureSize(uBindlessTextures[nonuniformEXT(fragTexIndex)], 0));
      vec2 uv0 = ClampFlipbookCellUv(fragLocalUv, fragUvRect0, texSize);
      vec4 sample0 = texture(uBindlessTextures[nonuniformEXT(fragTexIndex)], uv0);
      float frameBlend = clamp(fragProcAndBlend.z, 0.0, 1.0);
      if (frameBlend > 1e-4)
      {
        vec2 uv1 = ClampFlipbookCellUv(fragLocalUv, fragUvRect1, texSize);
        vec4 sample1 = texture(uBindlessTextures[nonuniformEXT(fragTexIndex)], uv1);
        texSample = mix(sample0, sample1, frameBlend);
      }
      else
      {
        texSample = sample0;
      }
    }
    else
    {
      vec2 uv = fragUvRect0.xy + fragLocalUv * fragUvRect0.zw;
      texSample = texture(uBindlessTextures[nonuniformEXT(fragTexIndex)], uv);
    }
  }

  vec4 finalColor = texSample * fragColor;

  uint procShape = (fragRenderFlags >> kProcShapeShift) & kProcShapeMask;
  if (procShape != 0u)
  {
    float procMask = EvaluateProceduralShape(
        procShape,
        fragLocalUv,
        fragProcAndBlend.x,
        fragProcAndBlend.y,
        fragParticleId);
    finalColor.a *= procMask;
  }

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
    finalColor.rgb *= EvaluateSpriteWrapLighting(fragWorldPos, fragWorldNormal, fragProcAndBlend.w);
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
