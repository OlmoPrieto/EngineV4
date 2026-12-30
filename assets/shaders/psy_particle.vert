#version 450

// PSY Vertex-Pulling Particle Sprite Vertex Shader (F6-03a, PLAN_PSY.md §5.1).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Pulls SGpuParticleRenderData (80B, 5 x 16B blocks) from SSBO set = 0, binding = 0 via gl_VertexIndex.

struct GpuParticleRenderData
{
  vec4 positionAndRoll; // xyz = world center (RH Y-Up, meters), w = 2D roll (radians CCW)
  vec4 color;           // rgb = linear HDR color, a = linear opacity [0, 1]
  vec4 sizeAndFade;     // x = width, y = height, z = softFadeDistance, w = alphaCutoff
  vec4 uvRect;          // (uOffset, vOffset, uScale, vScale)
  uint textureIndex;
  uint renderFlags;
  uint auxData0;
  uint particleId;
};

layout(std430, set = 0, binding = 0) readonly buffer ParticleRenderBuffer
{
  GpuParticleRenderData particles[];
} particleBuffer;

layout(push_constant) uniform PsyParticlePush
{
  mat4 viewProj;
  vec4 cameraRightAndProj22;    // xyz = normalized CameraRight, w = Reverse-Z proj22
  vec4 cameraUpAndProj32;       // xyz = normalized CameraUp, w = Reverse-Z proj32
  vec4 cameraPosAndAlphaCutoff; // xyz = CameraPos, w = batch alphaCutoff fallback
  uint particleOffset;
  uint particleCount;
  uint indexCountPerSprite;
  uint depthTextureIndex;
} pushData;

layout(location = 0) out vec4 fragColor;
layout(location = 1) out vec2 fragUv;
layout(location = 2) out vec2 fragFadeAndCutoff;
layout(location = 3) flat out uint fragTexIndex;
layout(location = 4) flat out uint fragRenderFlags;

const uint kQuadIndices[6] = uint[6](0u, 1u, 2u, 0u, 2u, 3u);
const vec2 kQuadPositions[4] = vec2[4](
  vec2(-0.5, -0.5),
  vec2( 0.5, -0.5),
  vec2( 0.5,  0.5),
  vec2(-0.5,  0.5)
);
const vec2 kQuadUvs[4] = vec2[4](
  vec2(0.0, 1.0),
  vec2(1.0, 1.0),
  vec2(1.0, 0.0),
  vec2(0.0, 0.0)
);

void main()
{
  uint stride = max(pushData.indexCountPerSprite, 3u);
  uint vertexId = uint(gl_VertexIndex);
  uint localSpriteIndex = vertexId / stride;
  uint localVertexIndex = vertexId % stride;

  if (localSpriteIndex >= pushData.particleCount)
  {
    fragColor = vec4(0.0);
    fragUv = vec2(0.0);
    fragFadeAndCutoff = vec2(0.0);
    fragTexIndex = 0xFFFFFFFFu;
    fragRenderFlags = 0u;
    gl_Position = vec4(0.0, 0.0, -2.0, 1.0);
    return;
  }

  uint particleIndex = pushData.particleOffset + localSpriteIndex;
  GpuParticleRenderData p = particleBuffer.particles[particleIndex];

  uint cornerIndex = (localVertexIndex < 6u) ? kQuadIndices[localVertexIndex] : 0u;
  vec2 localCorner = kQuadPositions[cornerIndex];
  vec2 localUv = kQuadUvs[cornerIndex];

  float roll = p.positionAndRoll.w;
  float c = cos(roll);
  float s = sin(roll);
  vec2 rotated = vec2(
    localCorner.x * c - localCorner.y * s,
    localCorner.x * s + localCorner.y * c
  );

  vec3 camRight = pushData.cameraRightAndProj22.xyz;
  vec3 camUp = pushData.cameraUpAndProj32.xyz;
  float width = max(p.sizeAndFade.x, 0.0);
  float height = max(p.sizeAndFade.y, 0.0);
  vec3 worldPos = p.positionAndRoll.xyz + camRight * (rotated.x * width) + camUp * (rotated.y * height);

  fragColor = p.color;
  fragUv = p.uvRect.xy + localUv * p.uvRect.zw;
  fragFadeAndCutoff = p.sizeAndFade.zw;
  fragTexIndex = p.textureIndex;
  fragRenderFlags = p.renderFlags;
  gl_Position = pushData.viewProj * vec4(worldPos, 1.0);
}
