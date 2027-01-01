#include <metal_stdlib>
using namespace metal;

#ifndef ENGINEV4_BINDLESS
#define ENGINEV4_BINDLESS 1
#endif

// MSL twin of ui_quad.vert / ui_quad.frag (F7-04a).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Binding contract used by MetalDevice.mm:
//   buffer(1) : storage buffer slot 0 (const device GpuUiQuad* pQuads, 64B/quad)
//   buffer(8) : push constants (UiPushConstants, 80 bytes)
//   buffer(9) : global bindless texture table (BindlessTextureEntry[])

constant uint kInvalidBindlessIndex = 0xFFFFFFFFu;
constant uint kModeSolidRoundedRect = 0u;
constant uint kModeTexturedRgba = 1u;
constant uint kModeSdfGlyph = 2u;
constant uint kModeMsdfGlyph = 3u;
constant uint kFlagSdfOutline = 4u;

struct GpuUiQuad
{
  float4 v4Rect;               // x, y, width, height in canvas virtual pixels
  float4 v4UvRect;             // u0, v0, u1, v1 in Bindless texture atlas
  float4 v4ClipRect;           // minX, minY, maxX, maxY scissor rect in canvas pixels
  uint uColorRgba8;
  uint uBorderColorRgba8;
  uint uTextureBindlessIndex;
  uint uPackedStyleAndFlags;   // low 16 bits: cornerRadiusFixed4, bits 16..23: borderWidthFixed2, bits 24..31: flags
};

struct UiPushConstants
{
  float4x4 m4CanvasToClip;
  float fSdfPixelRange;
  uint uQuadBaseOffset;
  uint uFallbackWhiteBindlessIndex;
  uint uCanvasFlags;
};

#if ENGINEV4_BINDLESS
struct BindlessTextureEntry
{
  texture2d<float> oTexture [[id(0)]];
  sampler oSampler          [[id(1)]];
};
#endif

struct UiVertexOut
{
  float4 v4Position [[position]];
  float2 v2CanvasPos;
  float2 v2LocalPx;
  float2 v2QuadSizePx;
  float2 v2Uv;
  float4 v4ClipRect [[flat]];
  float4 v4Color [[flat]];
  float4 v4BorderColor [[flat]];
  uint uTexIndex [[flat]];
  uint uShaderFlags [[flat]];
  float2 v2CornerAndBorderPx [[flat]];
};

inline float4 UnpackRgba8(uint uPacked)
{
  return float4(
      float(uPacked & 0xFFu),
      float((uPacked >> 8u) & 0xFFu),
      float((uPacked >> 16u) & 0xFFu),
      float((uPacked >> 24u) & 0xFFu)) * (1.0f / 255.0f);
}

inline float RoundedBoxSdf(float2 v2PointFromCenter, float2 v2HalfSize, float fRadius)
{
  const float fClampedRadius = clamp(fRadius, 0.0f, min(v2HalfSize.x, v2HalfSize.y));
  const float2 v2Q = abs(v2PointFromCenter) - (v2HalfSize - float2(fClampedRadius));
  return length(max(v2Q, float2(0.0f))) + min(max(v2Q.x, v2Q.y), 0.0f) - fClampedRadius;
}

inline float Median3(float fR, float fG, float fB)
{
  return max(min(fR, fG), min(max(fR, fG), fB));
}

vertex UiVertexOut UiQuadVertexMain(
    uint uVertexId [[vertex_id]],
    const device GpuUiQuad* pQuads [[buffer(1)]],
    constant UiPushConstants& oPush [[buffer(8)]])
{
  constexpr uint kQuadIndices[6] = {0u, 1u, 2u, 0u, 2u, 3u};
  constexpr float2 kQuadCorners[4] = {
      float2(0.0f, 0.0f), // Top-left
      float2(0.0f, 1.0f), // Bottom-left
      float2(1.0f, 1.0f), // Bottom-right
      float2(1.0f, 0.0f)  // Top-right
  };

  const uint uLocalQuadIndex = uVertexId / 6u;
  const uint uCornerIndex = kQuadIndices[uVertexId % 6u];
  const GpuUiQuad oQuad = pQuads[oPush.uQuadBaseOffset + uLocalQuadIndex];

  const float2 v2Corner = kQuadCorners[uCornerIndex];
  const float2 v2LocalPx = v2Corner * oQuad.v4Rect.zw;
  const float2 v2CanvasPos = oQuad.v4Rect.xy + v2LocalPx;

  UiVertexOut oOut;
  oOut.v4Position = oPush.m4CanvasToClip * float4(v2CanvasPos, 0.0f, 1.0f);
  oOut.v2CanvasPos = v2CanvasPos;
  oOut.v2LocalPx = v2LocalPx;
  oOut.v2QuadSizePx = oQuad.v4Rect.zw;
  oOut.v2Uv = mix(oQuad.v4UvRect.xy, oQuad.v4UvRect.zw, v2Corner);
  oOut.v4ClipRect = oQuad.v4ClipRect;
  oOut.v4Color = UnpackRgba8(oQuad.uColorRgba8);
  oOut.v4BorderColor = UnpackRgba8(oQuad.uBorderColorRgba8);
  oOut.uTexIndex = oQuad.uTextureBindlessIndex;

  const float fCornerRadiusPx = float(oQuad.uPackedStyleAndFlags & 0xFFFFu) * (1.0f / 16.0f);
  const float fBorderWidthPx = float((oQuad.uPackedStyleAndFlags >> 16u) & 0xFFu) * (1.0f / 4.0f);
  oOut.uShaderFlags = (oQuad.uPackedStyleAndFlags >> 24u) & 0xFFu;
  oOut.v2CornerAndBorderPx = float2(fCornerRadiusPx, fBorderWidthPx);
  return oOut;
}

fragment float4 UiQuadFragmentMain(
    UiVertexOut oIn [[stage_in]],
    constant UiPushConstants& oPush [[buffer(8)]]
#if ENGINEV4_BINDLESS
    , const device BindlessTextureEntry* pBindlessTextures [[buffer(9)]]
#else
    , texture2d<float> oFallbackTexture [[texture(0)]],
    sampler oFallbackSampler [[sampler(0)]]
#endif
)
{
  if (oIn.v2CanvasPos.x < oIn.v4ClipRect.x || oIn.v2CanvasPos.y < oIn.v4ClipRect.y ||
      oIn.v2CanvasPos.x > oIn.v4ClipRect.z || oIn.v2CanvasPos.y > oIn.v4ClipRect.w)
  {
    discard_fragment();
  }

  const uint uMode = oIn.uShaderFlags & 3u;
  const float fCornerRadiusPx = oIn.v2CornerAndBorderPx.x;
  const float fBorderWidthPx = oIn.v2CornerAndBorderPx.y;

  float4 v4Result = oIn.v4Color;

  if (uMode == kModeSolidRoundedRect)
  {
    const float2 v2HalfSize = max(oIn.v2QuadSizePx * 0.5f, float2(0.5f));
    const float2 v2CenterOffset = oIn.v2LocalPx - v2HalfSize;
    const float fDist = RoundedBoxSdf(v2CenterOffset, v2HalfSize, fCornerRadiusPx);
    const float fAa = max(fwidth(fDist), 0.75f);
    const float fOuterAlpha = 1.0f - smoothstep(-fAa, fAa, fDist);

    if (fBorderWidthPx > 0.0f && oIn.v4BorderColor.a > 0.0f)
    {
      const float fInnerAlpha = 1.0f - smoothstep(-fAa, fAa, fDist + fBorderWidthPx);
      const float3 v3Rgb = mix(oIn.v4BorderColor.rgb, oIn.v4Color.rgb, fInnerAlpha);
      const float fAlpha = mix(oIn.v4BorderColor.a, oIn.v4Color.a, fInnerAlpha) * fOuterAlpha;
      v4Result = float4(v3Rgb, fAlpha);
    }
    else
    {
      v4Result = float4(oIn.v4Color.rgb, oIn.v4Color.a * fOuterAlpha);
    }
  }
  else if (uMode == kModeTexturedRgba)
  {
    float4 v4Texel = float4(1.0f);
#if ENGINEV4_BINDLESS
    const uint uResolvedTex = (oIn.uTexIndex != kInvalidBindlessIndex)
        ? oIn.uTexIndex
        : oPush.uFallbackWhiteBindlessIndex;
    if (uResolvedTex != kInvalidBindlessIndex)
    {
      const device BindlessTextureEntry& oEntry = pBindlessTextures[uResolvedTex];
      v4Texel = oEntry.oTexture.sample(oEntry.oSampler, oIn.v2Uv);
    }
#else
    v4Texel = oFallbackTexture.sample(oFallbackSampler, oIn.v2Uv);
#endif
    v4Result = v4Texel * oIn.v4Color;

    if (fCornerRadiusPx > 0.0f)
    {
      const float2 v2HalfSize = max(oIn.v2QuadSizePx * 0.5f, float2(0.5f));
      const float fDist = RoundedBoxSdf(oIn.v2LocalPx - v2HalfSize, v2HalfSize, fCornerRadiusPx);
      const float fAa = max(fwidth(fDist), 0.75f);
      v4Result.a *= (1.0f - smoothstep(-fAa, fAa, fDist));
    }
  }
  else
  {
    float4 v4Sample = float4(1.0f);
#if ENGINEV4_BINDLESS
    const uint uResolvedTex = (oIn.uTexIndex != kInvalidBindlessIndex)
        ? oIn.uTexIndex
        : oPush.uFallbackWhiteBindlessIndex;
    if (uResolvedTex != kInvalidBindlessIndex)
    {
      const device BindlessTextureEntry& oEntry = pBindlessTextures[uResolvedTex];
      v4Sample = oEntry.oTexture.sample(oEntry.oSampler, oIn.v2Uv);
    }
#else
    v4Sample = oFallbackTexture.sample(oFallbackSampler, oIn.v2Uv);
#endif

    const float fSignedDist = (uMode == kModeMsdfGlyph)
        ? Median3(v4Sample.r, v4Sample.g, v4Sample.b)
        : v4Sample.r;

    const float fPxRange = max(oPush.fSdfPixelRange, 1.0f);
    const float fDeriv = max(fwidth(fSignedDist), 0.001f);
    const float fScreenPxDist = (fSignedDist - 0.5f) / fDeriv;
    const float fFillAlpha = clamp(fScreenPxDist + 0.5f, 0.0f, 1.0f);

    if (((oIn.uShaderFlags & kFlagSdfOutline) != 0u) && fBorderWidthPx > 0.0f && oIn.v4BorderColor.a > 0.0f)
    {
      const float fOutlineShift = min(fBorderWidthPx / fPxRange, 0.45f);
      const float fOutlineDist = (fSignedDist - (0.5f - fOutlineShift)) / fDeriv;
      const float fOutlineAlpha = clamp(fOutlineDist + 0.5f, 0.0f, 1.0f);
      const float3 v3Rgb = mix(oIn.v4BorderColor.rgb, oIn.v4Color.rgb, fFillAlpha);
      const float fAlpha = mix(oIn.v4BorderColor.a * fOutlineAlpha, oIn.v4Color.a, fFillAlpha) * fOutlineAlpha;
      v4Result = float4(v3Rgb, fAlpha);
    }
    else
    {
      v4Result = float4(oIn.v4Color.rgb, oIn.v4Color.a * fFillAlpha);
    }
  }

  if (v4Result.a <= 0.001f)
  {
    discard_fragment();
  }

  return v4Result;
}
