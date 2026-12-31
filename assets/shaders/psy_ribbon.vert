#version 450

// PSY Vertex-Pulling Ribbon (Trail) Vertex Shader (F6-03d, PLAN_PSY.md §5.4).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Pulls SGpuParticleRibbonNodeData (96B = 6 x 16B blocks) from SSBO set = 0, binding = 0
// via gl_VertexIndex (6 vertices per potential segment: (nodeCount - 1) * 6).
// Enforces strict ribbonId cuts and kGpuRibbonFlagConnectNext so distinct ribbons or
// 1-point ribbons emit degenerate clipped triangles with zero cross-ribbon webs.

struct GpuParticleRibbonNodeData
{
  vec4 positionAndWidth; // xyz = world node position (RH Y-Up), w = ribbon width (>= 0)
  vec4 tangentAndU;      // xyz = unit smoothed world tangent, w = longitudinal UV (u)
  vec4 color;            // rgb = linear HDR color, a = linear opacity [0, 1]
  vec4 fadeAndUvV;       // x = softFadeDistance, y = alphaCutoff, z = uvVOffset, w = uvVScale
  uint ribbonId;         // Topological ribbon identifier
  uint segmentFlags;     // Bit 0 (1u): kGpuRibbonFlagConnectNext
  uint textureIndex;
  uint renderFlags;
  uint auxData0;         // Low 16 bits: encoded Lit wrap diffuse (0 = default 0.5)
  uint particleId;
  uint reserved0;
  uint reserved1;
};

layout(std430, set = 0, binding = 0) readonly buffer ParticleRibbonNodeBuffer
{
  GpuParticleRibbonNodeData nodes[];
} ribbonBuffer;

layout(push_constant) uniform PsyParticlePush
{
  mat4 viewProj;
  vec4 cameraRightAndProj22;    // xyz = normalized CameraRight, w = Reverse-Z proj22
  vec4 cameraUpAndProj32;       // xyz = normalized CameraUp, w = Reverse-Z proj32
  vec4 cameraPosAndAlphaCutoff; // xyz = CameraPos, w = batch alphaCutoff fallback
  uint particleOffset;          // Base node offset into ribbonBuffer
  uint particleCount;           // Total node count in this ribbon batch
  uint indexCountPerSprite;     // 6u (vertices per ribbon segment quad)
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

const uint kRibbonFlagConnectNext = 1u;
const uint kQuadIndices[6] = uint[6](0u, 1u, 2u, 0u, 2u, 3u);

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

void ComputeRibbonSideAndNormal(
    vec3 nodePos,
    vec3 rawTangent,
    vec3 rawCamRight,
    vec3 rawCamUp,
    vec3 camPos,
    out vec3 outSide,
    out vec3 outNormal)
{
  vec3 camRight = SafeNormalize(rawCamRight, vec3(1.0, 0.0, 0.0));
  vec3 camUp = SafeNormalize(rawCamUp, vec3(0.0, 1.0, 0.0));
  vec3 camBack = SafeNormalize(cross(camRight, camUp), vec3(0.0, 0.0, 1.0));
  vec3 toCam = SafeNormalize(camPos - nodePos, camBack);
  vec3 tangent = SafeNormalize(rawTangent, vec3(0.0, 1.0, 0.0));

  vec3 rawSide = cross(tangent, toCam);
  if (dot(rawSide, rawSide) <= 1e-8)
  {
    rawSide = cross(tangent, camUp);
  }
  if (dot(rawSide, rawSide) <= 1e-8)
  {
    rawSide = cross(tangent, camRight);
  }
  if (dot(rawSide, rawSide) <= 1e-8)
  {
    vec3 refAxis = (abs(tangent.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    rawSide = cross(tangent, refAxis);
  }

  outSide = SafeNormalize(rawSide, camRight);
  outNormal = SafeNormalize(cross(outSide, tangent), toCam);
}

void EmitDegenerate()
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
}

void main()
{
  uint vertexId = uint(gl_VertexIndex);
  uint segIndex = vertexId / 6u;
  uint localVert = vertexId % 6u;

  if (pushData.particleCount < 2u || segIndex >= (pushData.particleCount - 1u))
  {
    EmitDegenerate();
    return;
  }

  uint idxA = pushData.particleOffset + segIndex;
  GpuParticleRibbonNodeData nodeA = ribbonBuffer.nodes[idxA];
  GpuParticleRibbonNodeData nodeB = ribbonBuffer.nodes[idxA + 1u];

  // Strict ribbon cut guard: never connect across distinct ribbonIds or disconnected runs.
  if (((nodeA.segmentFlags & kRibbonFlagConnectNext) == 0u) || (nodeA.ribbonId != nodeB.ribbonId))
  {
    EmitDegenerate();
    return;
  }

  uint corner = kQuadIndices[localVert];
  bool isEndB = (corner == 1u) || (corner == 2u);
  bool isTop = (corner == 2u) || (corner == 3u);

  GpuParticleRibbonNodeData node = isEndB ? nodeB : nodeA;

  vec3 side;
  vec3 normal;
  ComputeRibbonSideAndNormal(
      node.positionAndWidth.xyz,
      node.tangentAndU.xyz,
      pushData.cameraRightAndProj22.xyz,
      pushData.cameraUpAndProj32.xyz,
      pushData.cameraPosAndAlphaCutoff.xyz,
      side,
      normal);

  float halfWidth = max(node.positionAndWidth.w, 0.0) * 0.5;
  float sideSign = isTop ? 1.0 : -1.0;
  vec3 worldPos = node.positionAndWidth.xyz + side * (sideSign * halfWidth);

  float vCoord = node.fadeAndUvV.z + (isTop ? 0.0 : 1.0) * node.fadeAndUvV.w;

  fragColor = node.color;
  fragUv = vec2(node.tangentAndU.w, vCoord);
  fragFadeAndCutoff = node.fadeAndUvV.xy;
  fragTexIndex = node.textureIndex;
  fragRenderFlags = node.renderFlags;
  fragWorldPos = worldPos;
  fragWorldNormal = normal;
  fragLightingWrap = UnpackLightingWrap(node.auxData0);
  gl_Position = pushData.viewProj * vec4(worldPos, 1.0);
}
