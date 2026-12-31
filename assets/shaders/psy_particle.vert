#version 450

// PSY Vertex-Pulling Particle Sprite Vertex Shader (F6-03a + F6-03b + F6-03c, PLAN_PSY.md §5.1-5.3).
// Pure Vertex Pulling: zero vertex buffer attributes (vertexStride == 0, attributeCount == 0).
// Pulls SGpuParticleRenderData (128B, 8 x 16B blocks) from SSBO set = 0, binding = 0 via gl_VertexIndex,
// and convex cutout polygon vertices (80B/entry) from SSBO set = 0, binding = 1 (entry 0 = unit quad).
// Supports 4 Billboard modes (CameraFacing, VelocityAligned, WorldAligned, Axial), local pivot + 2D roll,
// anti-NaN collinearity guards, Lit world position/normal output, Flipbook UV rects, and 3..8 vertex Cutouts.

struct GpuParticleRenderData
{
  vec4 positionAndRoll;    // xyz = world center (RH Y-Up, meters), w = 2D roll (radians CCW)
  vec4 color;              // rgb = linear HDR color, a = linear opacity [0, 1]
  vec4 sizeAndFade;        // x = width, y = height, z = softFadeDistance, w = alphaCutoff
  vec4 uvRect;             // Frame 0 UV rect (uOffset, vOffset, uScale, vScale)
  uint textureIndex;
  uint renderFlags;
  uint auxData0;           // Low 16 bits: encoded Lit wrap diffuse (0 = default 0.5); High 16 bits: cutout table index
  uint particleId;
  vec4 axisAndBlend;       // xyz = velocity / worldNormal / axialAxis, w = flipbook frameBlend [0..1]
  vec4 uvRectNext;         // Frame 1 UV rect (uOffset1, vOffset1, uScale1, vScale1)
  vec4 pivotAndProcParams; // xy = local pivot, z = procParam0, w = procParam1
};

struct GpuParticleCutout
{
  vec4 packedUvs[4];       // Each vec4 packs 2 UV vertices: xy = v[2k], zw = v[2k+1]
  uint vertexCount;        // 3..8
  uint indexCount;         // (vertexCount - 2) * 3
  uint reserved0;
  uint reserved1;
};

layout(std430, set = 0, binding = 0) readonly buffer ParticleRenderBuffer
{
  GpuParticleRenderData particles[];
} particleBuffer;

layout(std430, set = 0, binding = 1) readonly buffer ParticleCutoutBuffer
{
  GpuParticleCutout cutouts[];
} cutoutBuffer;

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
layout(location = 1) out vec2 fragLocalUv;
layout(location = 2) out vec2 fragFadeAndCutoff;
layout(location = 3) flat out uint fragTexIndex;
layout(location = 4) flat out uint fragRenderFlags;
layout(location = 5) out vec3 fragWorldPos;
layout(location = 6) out vec3 fragWorldNormal;
layout(location = 7) flat out vec4 fragUvRect0;
layout(location = 8) flat out vec4 fragUvRect1;
layout(location = 9) flat out vec4 fragProcAndBlend; // x=param0, y=param1, z=frameBlend, w=lightingWrap
layout(location = 10) flat out uint fragParticleId;

const uint kBillboardShift = 8u;
const uint kBillboardMask = 3u;
const uint kBillboardCameraFacing = 0u;
const uint kBillboardVelocityAligned = 1u;
const uint kBillboardWorldAligned = 2u;
const uint kBillboardAxial = 3u;

const uint kQuadIndices[6] = uint[6](0u, 1u, 2u, 0u, 2u, 3u);
const vec2 kQuadUvs[4] = vec2[4](
  vec2(0.0, 1.0),
  vec2(1.0, 1.0),
  vec2(1.0, 0.0),
  vec2(0.0, 0.0)
);

vec2 FetchCutoutUv(GpuParticleCutout cutout, uint polyVertexIndex)
{
  uint safeCount = clamp(cutout.vertexCount, 3u, 8u);
  uint clampedIdx = min(polyVertexIndex, safeCount - 1u);
  vec4 packed = cutout.packedUvs[clampedIdx >> 1u];
  return ((clampedIdx & 1u) == 0u) ? packed.xy : packed.zw;
}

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

void ComputeBillboardBasis(
    uint mode,
    vec3 worldCenter,
    vec3 axisOrVel,
    vec3 rawCamRight,
    vec3 rawCamUp,
    vec3 camPos,
    out vec3 basisRight,
    out vec3 basisUp,
    out vec3 basisNormal)
{
  vec3 camRight = SafeNormalize(rawCamRight, vec3(1.0, 0.0, 0.0));
  vec3 camUp = SafeNormalize(rawCamUp, vec3(0.0, 1.0, 0.0));
  vec3 camBack = SafeNormalize(cross(camRight, camUp), vec3(0.0, 0.0, 1.0));
  vec3 toCam = SafeNormalize(camPos - worldCenter, camBack);

  if (mode == kBillboardVelocityAligned)
  {
    float velLenSq = dot(axisOrVel, axisOrVel);
    if (velLenSq <= 1e-8)
    {
      basisRight = camRight;
      basisUp = camUp;
      basisNormal = camBack;
      return;
    }

    vec3 up = axisOrVel * inversesqrt(velLenSq);
    vec3 rawRight = cross(up, toCam);
    if (dot(rawRight, rawRight) <= 1e-8)
    {
      rawRight = cross(up, camUp);
    }
    if (dot(rawRight, rawRight) <= 1e-8)
    {
      rawRight = cross(up, camRight);
    }
    if (dot(rawRight, rawRight) <= 1e-8)
    {
      vec3 refAxis = (abs(up.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
      rawRight = cross(up, refAxis);
    }

    basisRight = SafeNormalize(rawRight, camRight);
    basisUp = up;
    basisNormal = SafeNormalize(cross(basisRight, basisUp), toCam);
    return;
  }

  if (mode == kBillboardWorldAligned)
  {
    vec3 normal = SafeNormalize(axisOrVel, vec3(0.0, 1.0, 0.0));
    vec3 refAxis = (abs(normal.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, -1.0);
    basisRight = SafeNormalize(cross(refAxis, normal), vec3(1.0, 0.0, 0.0));
    basisUp = SafeNormalize(cross(normal, basisRight), vec3(0.0, 0.0, -1.0));
    basisNormal = normal;
    return;
  }

  if (mode == kBillboardAxial)
  {
    vec3 up = SafeNormalize(axisOrVel, vec3(0.0, 1.0, 0.0));
    vec3 rawRight = cross(up, toCam);
    if (dot(rawRight, rawRight) <= 1e-8)
    {
      rawRight = cross(up, camUp);
    }
    if (dot(rawRight, rawRight) <= 1e-8)
    {
      rawRight = cross(up, camRight);
    }
    if (dot(rawRight, rawRight) <= 1e-8)
    {
      vec3 refAxis = (abs(up.y) < 0.99) ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
      rawRight = cross(up, refAxis);
    }

    basisRight = SafeNormalize(rawRight, camRight);
    basisUp = up;
    basisNormal = SafeNormalize(cross(basisRight, basisUp), toCam);
    return;
  }

  // Default: kBillboardCameraFacing
  basisRight = camRight;
  basisUp = camUp;
  basisNormal = camBack;
}

void main()
{
  uint stride = max(pushData.indexCountPerSprite, 3u);
  uint vertexId = uint(gl_VertexIndex);
  uint localSpriteIndex = vertexId / stride;
  uint localVertexIndex = vertexId % stride;

  if (localSpriteIndex >= pushData.particleCount)
  {
    fragColor = vec4(0.0);
    fragLocalUv = vec2(0.0);
    fragFadeAndCutoff = vec2(0.0);
    fragTexIndex = 0xFFFFFFFFu;
    fragRenderFlags = 0u;
    fragWorldPos = vec3(0.0);
    fragWorldNormal = vec3(0.0, 1.0, 0.0);
    fragUvRect0 = vec4(0.0, 0.0, 1.0, 1.0);
    fragUvRect1 = vec4(0.0, 0.0, 1.0, 1.0);
    fragProcAndBlend = vec4(0.5, 1.0, 0.0, 0.5);
    fragParticleId = 0u;
    gl_Position = vec4(0.0, 0.0, -2.0, 1.0);
    return;
  }

  uint particleIndex = pushData.particleOffset + localSpriteIndex;
  GpuParticleRenderData p = particleBuffer.particles[particleIndex];

  uint cutoutIndex = (p.auxData0 >> 16u) & 0xFFFFu;
  vec2 localUv;
  if (cutoutIndex == 0u && stride == 6u)
  {
    uint cornerIndex = (localVertexIndex < 6u) ? kQuadIndices[localVertexIndex] : 0u;
    localUv = kQuadUvs[cornerIndex];
  }
  else
  {
    GpuParticleCutout cutout = cutoutBuffer.cutouts[cutoutIndex];
    uint triIndex = localVertexIndex / 3u;
    uint triCorner = localVertexIndex % 3u;
    uint polyVertexIndex = (triCorner == 0u) ? 0u : (triIndex + triCorner);
    localUv = FetchCutoutUv(cutout, polyVertexIndex);
  }
  vec2 localCorner = vec2(localUv.x - 0.5, 0.5 - localUv.y);

  uint billboardMode = (p.renderFlags >> kBillboardShift) & kBillboardMask;
  vec3 basisRight;
  vec3 basisUp;
  vec3 basisNormal;
  ComputeBillboardBasis(
      billboardMode,
      p.positionAndRoll.xyz,
      p.axisAndBlend.xyz,
      pushData.cameraRightAndProj22.xyz,
      pushData.cameraUpAndProj32.xyz,
      pushData.cameraPosAndAlphaCutoff.xyz,
      basisRight,
      basisUp,
      basisNormal);

  // Apply local pivot offset BEFORE 2D roll rotation and (width, height) scaling.
  vec2 shifted = localCorner - p.pivotAndProcParams.xy;
  float roll = p.positionAndRoll.w;
  float c = cos(roll);
  float s = sin(roll);
  vec2 rotated = vec2(
    shifted.x * c - shifted.y * s,
    shifted.x * s + shifted.y * c
  );

  float width = max(p.sizeAndFade.x, 0.0);
  float height = max(p.sizeAndFade.y, 0.0);
  vec3 worldPos = p.positionAndRoll.xyz + basisRight * (rotated.x * width) + basisUp * (rotated.y * height);

  fragColor = p.color;
  fragLocalUv = localUv;
  fragFadeAndCutoff = p.sizeAndFade.zw;
  fragTexIndex = p.textureIndex;
  fragRenderFlags = p.renderFlags;
  fragWorldPos = worldPos;
  fragWorldNormal = basisNormal;
  fragUvRect0 = p.uvRect;
  fragUvRect1 = p.uvRectNext;
  fragProcAndBlend = vec4(
      p.pivotAndProcParams.z,
      p.pivotAndProcParams.w,
      clamp(p.axisAndBlend.w, 0.0, 1.0),
      UnpackLightingWrap(p.auxData0));
  fragParticleId = p.particleId;
  gl_Position = pushData.viewProj * vec4(worldPos, 1.0);
}
