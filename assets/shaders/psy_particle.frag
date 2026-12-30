#version 450
#extension GL_EXT_nonuniform_qualifier : require

// PSY Vertex-Pulling Particle Sprite Fragment Shader (F6-03a, PLAN_PSY.md §5.1).
// Supports HDR linear color, Bindless texture sampling (set = 1, binding = 0),
// AlphaTest discard, Reverse-Z Soft Particles fade, and PremultipliedAlpha output.

layout(location = 0) in vec4 fragColor;
layout(location = 1) in vec2 fragUv;
layout(location = 2) in vec2 fragFadeAndCutoff;
layout(location = 3) flat in uint fragTexIndex;
layout(location = 4) flat in uint fragRenderFlags;

layout(location = 0) out vec4 outColor;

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
const float kMinDepthLinearizeDenom = 1e-7;
const float kMinSoftFadeDistance = 1e-5;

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
