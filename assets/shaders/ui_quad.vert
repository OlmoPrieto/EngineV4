#version 450

// In-Game UI Vertex-Pulling Vertex Shader (F7-04a).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Pulls SGpuUiQuad (64B, 1 cache line) from SSBO set = 0, binding = 0 via gl_VertexIndex.
// Supports both 2D Screen-Space HUD and 3D World-Space (Reverse-Z) canvases via canvasToClip.

struct GpuUiQuad
{
  vec4 rect;                 // x, y, width, height in canvas virtual pixels
  vec4 uvRect;               // u0, v0, u1, v1 in Bindless texture atlas
  vec4 clipRect;             // minX, minY, maxX, maxY scissor rect in canvas pixels
  uint colorRgba8;
  uint borderColorRgba8;
  uint textureBindlessIndex;
  uint packedStyleAndFlags;  // low 16 bits: cornerRadiusFixed4, bits 16..23: borderWidthFixed2, bits 24..31: shaderFlags
};

layout(std430, set = 0, binding = 0) readonly buffer UiQuadBuffer
{
  GpuUiQuad quads[];
} quadBuffer;

layout(push_constant) uniform UiPushConstants
{
  mat4 canvasToClip;
  float sdfPixelRange;
  uint quadBaseOffset;
  uint fallbackWhiteBindlessIndex;
  uint canvasFlags;
} pushData;

layout(location = 0) out vec2 fragCanvasPos;
layout(location = 1) out vec2 fragLocalPx;
layout(location = 2) out vec2 fragQuadSizePx;
layout(location = 3) out vec2 fragUv;
layout(location = 4) flat out vec4 fragClipRect;
layout(location = 5) flat out vec4 fragColor;
layout(location = 6) flat out vec4 fragBorderColor;
layout(location = 7) flat out uint fragTexIndex;
layout(location = 8) flat out uint fragShaderFlags;
layout(location = 9) flat out vec2 fragCornerAndBorderPx;

// CCW quad indices matching Right-Handed Y-Up (+Z normal) and top-left virtual canvas coordinates.
const uint kQuadIndices[6] = uint[6](0u, 1u, 2u, 0u, 2u, 3u);
const vec2 kQuadCorners[4] = vec2[4](
  vec2(0.0, 0.0), // Top-left
  vec2(0.0, 1.0), // Bottom-left
  vec2(1.0, 1.0), // Bottom-right
  vec2(1.0, 0.0)  // Top-right
);

vec4 UnpackRgba8(uint uPacked)
{
  return vec4(
    float(uPacked & 0xFFu),
    float((uPacked >> 8u) & 0xFFu),
    float((uPacked >> 16u) & 0xFFu),
    float((uPacked >> 24u) & 0xFFu)) * (1.0 / 255.0);
}

void main()
{
  const uint uLocalQuadIndex = uint(gl_VertexIndex) / 6u;
  const uint uCornerIndex = kQuadIndices[uint(gl_VertexIndex) % 6u];
  const GpuUiQuad oQuad = quadBuffer.quads[pushData.quadBaseOffset + uLocalQuadIndex];

  const vec2 v2Corner = kQuadCorners[uCornerIndex];
  const vec2 v2LocalPx = v2Corner * oQuad.rect.zw;
  const vec2 v2CanvasPos = oQuad.rect.xy + v2LocalPx;

  gl_Position = pushData.canvasToClip * vec4(v2CanvasPos, 0.0, 1.0);

  fragCanvasPos = v2CanvasPos;
  fragLocalPx = v2LocalPx;
  fragQuadSizePx = oQuad.rect.zw;
  fragUv = mix(oQuad.uvRect.xy, oQuad.uvRect.zw, v2Corner);
  fragClipRect = oQuad.clipRect;
  fragColor = UnpackRgba8(oQuad.colorRgba8);
  fragBorderColor = UnpackRgba8(oQuad.borderColorRgba8);
  fragTexIndex = oQuad.textureBindlessIndex;

  const float fCornerRadiusPx = float(oQuad.packedStyleAndFlags & 0xFFFFu) * (1.0 / 16.0);
  const float fBorderWidthPx = float((oQuad.packedStyleAndFlags >> 16u) & 0xFFu) * (1.0 / 4.0);
  fragShaderFlags = (oQuad.packedStyleAndFlags >> 24u) & 0xFFu;
  fragCornerAndBorderPx = vec2(fCornerRadiusPx, fBorderWidthPx);
}
