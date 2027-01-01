#version 450
#extension GL_EXT_nonuniform_qualifier : require

// In-Game UI Fragment Shader (F7-04a).
// Supports SolidRoundedRect (analytical SDF + border), TexturedRgba, SdfGlyph, and MsdfGlyph
// via the global Bindless texture table at set = 1, binding = 0.

layout(set = 1, binding = 0) uniform sampler2D uBindlessTextures[];

layout(push_constant) uniform UiPushConstants
{
  mat4 canvasToClip;
  float sdfPixelRange;
  uint quadBaseOffset;
  uint fallbackWhiteBindlessIndex;
  uint canvasFlags;
} pushData;

layout(location = 0) in vec2 fragCanvasPos;
layout(location = 1) in vec2 fragLocalPx;
layout(location = 2) in vec2 fragQuadSizePx;
layout(location = 3) in vec2 fragUv;
layout(location = 4) flat in vec4 fragClipRect;
layout(location = 5) flat in vec4 fragColor;
layout(location = 6) flat in vec4 fragBorderColor;
layout(location = 7) flat in uint fragTexIndex;
layout(location = 8) flat in uint fragShaderFlags;
layout(location = 9) flat in vec2 fragCornerAndBorderPx;

layout(location = 0) out vec4 outColor;

const uint kInvalidBindlessIndex = 0xFFFFFFFFu;
const uint kModeSolidRoundedRect = 0u;
const uint kModeTexturedRgba = 1u;
const uint kModeSdfGlyph = 2u;
const uint kModeMsdfGlyph = 3u;
const uint kFlagSdfOutline = 4u;

float RoundedBoxSdf(vec2 v2PointFromCenter, vec2 v2HalfSize, float fRadius)
{
  const float fClampedRadius = clamp(fRadius, 0.0, min(v2HalfSize.x, v2HalfSize.y));
  const vec2 v2Q = abs(v2PointFromCenter) - (v2HalfSize - vec2(fClampedRadius));
  return length(max(v2Q, vec2(0.0))) + min(max(v2Q.x, v2Q.y), 0.0) - fClampedRadius;
}

float Median3(float fR, float fG, float fB)
{
  return max(min(fR, fG), min(max(fR, fG), fB));
}

void main()
{
  if (fragCanvasPos.x < fragClipRect.x || fragCanvasPos.y < fragClipRect.y ||
      fragCanvasPos.x > fragClipRect.z || fragCanvasPos.y > fragClipRect.w)
  {
    discard;
  }

  const uint uMode = fragShaderFlags & 3u;
  const float fCornerRadiusPx = fragCornerAndBorderPx.x;
  const float fBorderWidthPx = fragCornerAndBorderPx.y;

  vec4 v4Result = fragColor;

  if (uMode == kModeSolidRoundedRect)
  {
    const vec2 v2HalfSize = max(fragQuadSizePx * 0.5, vec2(0.5));
    const vec2 v2CenterOffset = fragLocalPx - v2HalfSize;
    const float fDist = RoundedBoxSdf(v2CenterOffset, v2HalfSize, fCornerRadiusPx);
    const float fAa = max(fwidth(fDist), 0.75);
    const float fOuterAlpha = 1.0 - smoothstep(-fAa, fAa, fDist);

    if (fBorderWidthPx > 0.0 && fragBorderColor.a > 0.0)
    {
      const float fInnerAlpha = 1.0 - smoothstep(-fAa, fAa, fDist + fBorderWidthPx);
      const vec3 v3Rgb = mix(fragBorderColor.rgb, fragColor.rgb, fInnerAlpha);
      const float fAlpha = mix(fragBorderColor.a, fragColor.a, fInnerAlpha) * fOuterAlpha;
      v4Result = vec4(v3Rgb, fAlpha);
    }
    else
    {
      v4Result = vec4(fragColor.rgb, fragColor.a * fOuterAlpha);
    }
  }
  else if (uMode == kModeTexturedRgba)
  {
    const uint uResolvedTex = (fragTexIndex != kInvalidBindlessIndex)
        ? fragTexIndex
        : pushData.fallbackWhiteBindlessIndex;
    vec4 v4Texel = vec4(1.0);
    if (uResolvedTex != kInvalidBindlessIndex)
    {
      v4Texel = texture(uBindlessTextures[nonuniformEXT(uResolvedTex)], fragUv);
    }
    v4Result = v4Texel * fragColor;

    if (fCornerRadiusPx > 0.0)
    {
      const vec2 v2HalfSize = max(fragQuadSizePx * 0.5, vec2(0.5));
      const float fDist = RoundedBoxSdf(fragLocalPx - v2HalfSize, v2HalfSize, fCornerRadiusPx);
      const float fAa = max(fwidth(fDist), 0.75);
      v4Result.a *= (1.0 - smoothstep(-fAa, fAa, fDist));
    }
  }
  else
  {
    // SdfGlyph (2) or MsdfGlyph (3)
    const uint uResolvedTex = (fragTexIndex != kInvalidBindlessIndex)
        ? fragTexIndex
        : pushData.fallbackWhiteBindlessIndex;
    vec4 v4Sample = vec4(1.0);
    if (uResolvedTex != kInvalidBindlessIndex)
    {
      v4Sample = texture(uBindlessTextures[nonuniformEXT(uResolvedTex)], fragUv);
    }

    const float fSignedDist = (uMode == kModeMsdfGlyph)
        ? Median3(v4Sample.r, v4Sample.g, v4Sample.b)
        : v4Sample.r;

    const float fPxRange = max(pushData.sdfPixelRange, 1.0);
    const float fDeriv = max(fwidth(fSignedDist), 0.001);
    const float fScreenPxDist = (fSignedDist - 0.5) / fDeriv;
    const float fFillAlpha = clamp(fScreenPxDist + 0.5, 0.0, 1.0);

    if (((fragShaderFlags & kFlagSdfOutline) != 0u) && fBorderWidthPx > 0.0 && fragBorderColor.a > 0.0)
    {
      const float fOutlineShift = min(fBorderWidthPx / fPxRange, 0.45);
      const float fOutlineDist = (fSignedDist - (0.5 - fOutlineShift)) / fDeriv;
      const float fOutlineAlpha = clamp(fOutlineDist + 0.5, 0.0, 1.0);
      const vec3 v3Rgb = mix(fragBorderColor.rgb, fragColor.rgb, fFillAlpha);
      const float fAlpha = mix(fragBorderColor.a * fOutlineAlpha, fragColor.a, fFillAlpha) * fOutlineAlpha;
      v4Result = vec4(v3Rgb, fAlpha);
    }
    else
    {
      v4Result = vec4(fragColor.rgb, fragColor.a * fFillAlpha);
    }
  }

  if (v4Result.a <= 0.001)
  {
    discard;
  }

  outColor = v4Result;
}
