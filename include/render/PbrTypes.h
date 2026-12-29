#pragma once

#include "core/math/MathCommon.h"
#include "core/math/Vec3.h"
#include "render/MaterialBindlessSystem.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace render
{
  // ---- PBR Storage Buffer Slot Contract (shared by GLSL std430 & Metal MSL) -------------------
  // Vulkan (GLSL): set = 0, binding = <slot>
  // Metal  (MSL) : buffer(1 + <slot>)
  //
  //   Slot 0 -> Instances   (mat4 model[])
  //   Slot 1 -> Materials   (SGpuMaterialData[])
  //   Slot 2 -> LightScene  (SGpuLightSceneData: 1 directional + up to 64 point lights for F3-02)
  //   Slot 3 -> Shadows     (SGpuDirectionalShadowData for F3-03a/b; aliased by kPbrReservedStorageSlot)
  //   Slot 4 -> Skinning    (mat4 bones[] palette SSBO for F5-02 GPU skinning)
  inline constexpr std::uint32_t kPbrInstanceStorageSlot = 0u;
  inline constexpr std::uint32_t kPbrMaterialStorageSlot = 1u;
  inline constexpr std::uint32_t kPbrLightStorageSlot = 2u;
  inline constexpr std::uint32_t kPbrShadowStorageSlot = 3u;
  inline constexpr std::uint32_t kPbrSkinningStorageSlot = 4u;
  inline constexpr std::uint32_t kPbrReservedStorageSlot = kPbrShadowStorageSlot;

  // Maximum point lights reserved in SGpuLightSceneData (F3-02 contract: 1 directional + 64 point).
  inline constexpr std::uint32_t kPbrMaxPointLights = 64u;

  // Minimum perceptually-linear roughness to avoid GGX division-by-zero singularities.
  inline constexpr float kPbrMinRoughness = 0.04f;

  // Bitflags for SGpuLightSceneData::m_uFlags.
  inline constexpr std::uint32_t kGpuLightSceneDirectionalEnabledBit = 1u << 0u;

  // Bitflags for SGpuDirectionalShadowData::m_uFlags (F3-03a / F3-03b).
  inline constexpr std::uint32_t kGpuDirectionalShadowEnabledBit = 1u << 0u;
  inline constexpr std::uint32_t kGpuDirectionalShadowPcf3x3Bit = 1u << 1u;

  // Verify SGpuMaterialData std430 / MSL byte offsets explicitly.
  static_assert(offsetof(SGpuMaterialData, m_afAlbedoFactor) == 0u);
  static_assert(offsetof(SGpuMaterialData, m_afEmissiveFactor) == 16u);
  static_assert(offsetof(SGpuMaterialData, m_fMetallicFactor) == 28u);
  static_assert(offsetof(SGpuMaterialData, m_fRoughnessFactor) == 32u);
  static_assert(offsetof(SGpuMaterialData, m_fNormalScale) == 36u);
  static_assert(offsetof(SGpuMaterialData, m_fAlphaCutoff) == 40u);
  static_assert(offsetof(SGpuMaterialData, m_uFlags) == 44u);
  static_assert(offsetof(SGpuMaterialData, m_uAlbedoTexIndex) == 48u);
  static_assert(offsetof(SGpuMaterialData, m_uMetallicTexIndex) == 52u);
  static_assert(offsetof(SGpuMaterialData, m_uRoughnessTexIndex) == 56u);
  static_assert(offsetof(SGpuMaterialData, m_uNormalTexIndex) == 60u);
  static_assert(offsetof(SGpuMaterialData, m_uEmissiveTexIndex) == 64u);
  static_assert(offsetof(SGpuMaterialData, m_auPad) == 68u);

  // Per-draw push constants (96 bytes <= 128-byte RHI limit).
  // GLSL: layout(push_constant) uniform PbrPush
  // MSL : constant PbrPush &oPush [[buffer(8)]]
  // Shared by static and skinned PBR shaders; static shaders ignore m_uSkinningOffset/m_uSkinningJointCount.
  struct alignas(16) SPbrPushConstants
  {
    float m_afViewProj[16] = {};
    float m_afCameraPos[3] = {0.0f, 0.0f, 0.0f};
    std::uint32_t m_uMaterialIndex = 0u;
    std::uint32_t m_uSkinningOffset = 0u;     // Base mat4 index in slot 4 skinning palette SSBO (F5-02).
    std::uint32_t m_uSkinningJointCount = 0u; // Valid joint count for defensive shader-side clamping (F5-02).
    std::uint32_t m_auPad[2] = {0u, 0u};
  };

  static_assert(sizeof(SPbrPushConstants) == 96u, "SPbrPushConstants must be 96 bytes (<= 128).");
  static_assert(alignof(SPbrPushConstants) == 16u, "SPbrPushConstants must be 16-byte aligned.");
  static_assert(offsetof(SPbrPushConstants, m_afViewProj) == 0u);
  static_assert(offsetof(SPbrPushConstants, m_afCameraPos) == 64u);
  static_assert(offsetof(SPbrPushConstants, m_uMaterialIndex) == 76u);
  static_assert(offsetof(SPbrPushConstants, m_uSkinningOffset) == 80u);
  static_assert(offsetof(SPbrPushConstants, m_uSkinningJointCount) == 84u);
  static_assert(offsetof(SPbrPushConstants, m_auPad) == 88u);

  // Directional light payload (32 bytes, std430 / MSL 16-byte aligned).
  // m_afDirectionIntensity.xyz: normalized direction FROM surface TOWARD light source (L).
  // m_afDirectionIntensity.w  : radiance intensity (>= 0).
  // m_afColorFlags.xyz        : linear RGB color.
  // m_afColorFlags.w          : reserved (e.g. shadow casting flag in F3-03).
  struct alignas(16) SGpuDirectionalLight
  {
    float m_afDirectionIntensity[4] = {0.57735027f, 0.57735027f, 0.57735027f, 3.0f};
    float m_afColorFlags[4] = {1.0f, 0.98f, 0.95f, 0.0f};
  };

  static_assert(sizeof(SGpuDirectionalLight) == 32u, "SGpuDirectionalLight must be 32 bytes.");
  static_assert(alignof(SGpuDirectionalLight) == 16u, "SGpuDirectionalLight must be 16-byte aligned.");
  static_assert(offsetof(SGpuDirectionalLight, m_afDirectionIntensity) == 0u);
  static_assert(offsetof(SGpuDirectionalLight, m_afColorFlags) == 16u);

  // Point light payload (32 bytes, std430 / MSL 16-byte aligned, populated by F3-02).
  // m_afPositionRadius.xyz : world-space position.
  // m_afPositionRadius.w   : attenuation radius (> 0).
  // m_afColorIntensity.xyz : linear RGB color.
  // m_afColorIntensity.w   : luminous intensity (>= 0).
  struct alignas(16) SGpuPointLight
  {
    float m_afPositionRadius[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float m_afColorIntensity[4] = {1.0f, 1.0f, 1.0f, 0.0f};
  };

  static_assert(sizeof(SGpuPointLight) == 32u, "SGpuPointLight must be 32 bytes.");
  static_assert(alignof(SGpuPointLight) == 16u, "SGpuPointLight must be 16-byte aligned.");
  static_assert(offsetof(SGpuPointLight, m_afPositionRadius) == 0u);
  static_assert(offsetof(SGpuPointLight, m_afColorIntensity) == 16u);

  // Global per-frame lighting SSBO bound at kPbrLightStorageSlot (slot 2).
  // In F3-01, m_oDirectionalLight drives direct PBR shading while m_uPointLightCount == 0.
  // In F3-02, the ECS Light system populates m_oDirectionalLight + m_aPointLights[0..m_uPointLightCount-1].
  struct alignas(16) SGpuLightSceneData
  {
    SGpuDirectionalLight m_oDirectionalLight{};
    float m_afAmbientColorIntensity[4] = {0.18f, 0.22f, 0.30f, 0.14f};
    std::uint32_t m_uPointLightCount = 0u;
    std::uint32_t m_uFlags = kGpuLightSceneDirectionalEnabledBit;
    std::uint32_t m_uReserved0 = 0u;
    std::uint32_t m_uReserved1 = 0u;
    SGpuPointLight m_aPointLights[kPbrMaxPointLights]{};
  };

  static_assert(sizeof(SGpuLightSceneData) == 64u + kPbrMaxPointLights * sizeof(SGpuPointLight),
                "SGpuLightSceneData must be 2112 bytes (64B header + 64 * 32B point lights).");
  static_assert(alignof(SGpuLightSceneData) == 16u, "SGpuLightSceneData must be 16-byte aligned.");
  static_assert(offsetof(SGpuLightSceneData, m_oDirectionalLight) == 0u);
  static_assert(offsetof(SGpuLightSceneData, m_afAmbientColorIntensity) == 32u);
  static_assert(offsetof(SGpuLightSceneData, m_uPointLightCount) == 48u);
  static_assert(offsetof(SGpuLightSceneData, m_uFlags) == 52u);
  static_assert(offsetof(SGpuLightSceneData, m_uReserved0) == 56u);
  static_assert(offsetof(SGpuLightSceneData, m_uReserved1) == 60u);
  static_assert(offsetof(SGpuLightSceneData, m_aPointLights) == 64u);

  // Global per-frame directional shadow SSBO bound at kPbrShadowStorageSlot (slot 3, 96 bytes, std430 / MSL).
  // Populated by CShadowDepthPass (F3-03a) and sampled by PBR shaders in F3-03b (PCF 3x3 + normal offset bias).
  //
  // Coordinate & Reverse-Z invariants:
  //   - m_afLightViewProj: column-major OrthographicReverseZ * LookAt matrix mapping world space -> clip space
  //     (x, y in [-1, +1] with +Y up; z in [0, 1] with near = 1.0, far = 0.0).
  //   - Because Vulkan renders 3D/shadow passes with a negative-height viewport (y = H, h = -H) and Metal
  //     maps +Y-up NDC to top-left texture origin (0, 0), BOTH APIs share the exact same shadow UV transform:
  //       uv = vec2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5),  receiverDepth = ndc.z
  //   - Reverse-Z visibility test: a surface point is lit iff (receiverDepth + depthBias) >= closestCasterDepth.
  struct alignas(16) SGpuDirectionalShadowData
  {
    float m_afLightViewProj[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};
    // x = receiver depth bias (>= 0, in [0, 1] Reverse-Z NDC units)
    // y = world-space normal offset bias scale (>= 0, meters)
    // z = 1.0f / shadowMapWidth  (texel size U)
    // w = 1.0f / shadowMapHeight (texel size V)
    float m_afBiasAndTexelSize[4] = {0.0015f, 0.025f, 1.0f / 2048.0f, 1.0f / 2048.0f};
    std::uint32_t m_uShadowMapBindlessIndex = kInvalidBindlessIndex;
    std::uint32_t m_uFlags = 0u;
    std::uint32_t m_uShadowMapWidth = 0u;
    std::uint32_t m_uShadowMapHeight = 0u;
  };

  static_assert(sizeof(SGpuDirectionalShadowData) == 96u, "SGpuDirectionalShadowData must be 96 bytes.");
  static_assert(alignof(SGpuDirectionalShadowData) == 16u, "SGpuDirectionalShadowData must be 16-byte aligned.");
  static_assert(offsetof(SGpuDirectionalShadowData, m_afLightViewProj) == 0u);
  static_assert(offsetof(SGpuDirectionalShadowData, m_afBiasAndTexelSize) == 64u);
  static_assert(offsetof(SGpuDirectionalShadowData, m_uShadowMapBindlessIndex) == 80u);
  static_assert(offsetof(SGpuDirectionalShadowData, m_uFlags) == 84u);
  static_assert(offsetof(SGpuDirectionalShadowData, m_uShadowMapWidth) == 88u);
  static_assert(offsetof(SGpuDirectionalShadowData, m_uShadowMapHeight) == 92u);

  [[nodiscard]] inline constexpr SGpuDirectionalShadowData MakeDisabledDirectionalShadowData() noexcept
  {
    return SGpuDirectionalShadowData{};
  }

  // Sets the directional light fields safely (normalizes direction, clamps intensity >= 0).
  inline void SetDirectionalLight(SGpuLightSceneData &rScene,
                                  const core::math::Vec3 &v3DirectionToLight,
                                  const core::math::Vec3 &v3Color,
                                  float fIntensity,
                                  bool bEnabled = true) noexcept
  {
    const float fLenSq = v3DirectionToLight.LengthSquared();
    const core::math::Vec3 v3Dir =
        (fLenSq > 1e-8f) ? (v3DirectionToLight / std::sqrt(fLenSq)) : core::math::Vec3(0.0f, 1.0f, 0.0f);
    rScene.m_oDirectionalLight.m_afDirectionIntensity[0] = v3Dir.m_fX;
    rScene.m_oDirectionalLight.m_afDirectionIntensity[1] = v3Dir.m_fY;
    rScene.m_oDirectionalLight.m_afDirectionIntensity[2] = v3Dir.m_fZ;
    rScene.m_oDirectionalLight.m_afDirectionIntensity[3] = std::max(0.0f, fIntensity);

    rScene.m_oDirectionalLight.m_afColorFlags[0] = std::max(0.0f, v3Color.m_fX);
    rScene.m_oDirectionalLight.m_afColorFlags[1] = std::max(0.0f, v3Color.m_fY);
    rScene.m_oDirectionalLight.m_afColorFlags[2] = std::max(0.0f, v3Color.m_fZ);

    if (bEnabled)
      rScene.m_uFlags |= kGpuLightSceneDirectionalEnabledBit;
    else
      rScene.m_uFlags &= ~kGpuLightSceneDirectionalEnabledBit;
  }

  // Sets a single point light slot safely (clamps radius >= 1e-4, intensity >= 0, color >= 0).
  inline bool SetPointLight(SGpuLightSceneData &rScene,
                            std::uint32_t uIndex,
                            const core::math::Vec3 &v3Position,
                            float fRadius,
                            const core::math::Vec3 &v3Color,
                            float fIntensity) noexcept
  {
    if (uIndex >= kPbrMaxPointLights)
      return false;

    SGpuPointLight &rLight = rScene.m_aPointLights[uIndex];
    rLight.m_afPositionRadius[0] = std::isfinite(v3Position.m_fX) ? v3Position.m_fX : 0.0f;
    rLight.m_afPositionRadius[1] = std::isfinite(v3Position.m_fY) ? v3Position.m_fY : 0.0f;
    rLight.m_afPositionRadius[2] = std::isfinite(v3Position.m_fZ) ? v3Position.m_fZ : 0.0f;
    rLight.m_afPositionRadius[3] = std::isfinite(fRadius) ? std::max(fRadius, 1e-4f) : 1e-4f;

    rLight.m_afColorIntensity[0] = std::isfinite(v3Color.m_fX) ? std::max(0.0f, v3Color.m_fX) : 0.0f;
    rLight.m_afColorIntensity[1] = std::isfinite(v3Color.m_fY) ? std::max(0.0f, v3Color.m_fY) : 0.0f;
    rLight.m_afColorIntensity[2] = std::isfinite(v3Color.m_fZ) ? std::max(0.0f, v3Color.m_fZ) : 0.0f;
    rLight.m_afColorIntensity[3] = std::isfinite(fIntensity) ? std::max(0.0f, fIntensity) : 0.0f;
    return true;
  }

  // Appends a point light to rScene if below kPbrMaxPointLights, incrementing m_uPointLightCount.
  inline bool AddPointLight(SGpuLightSceneData &rScene,
                            const core::math::Vec3 &v3Position,
                            float fRadius,
                            const core::math::Vec3 &v3Color,
                            float fIntensity) noexcept
  {
    if (rScene.m_uPointLightCount >= kPbrMaxPointLights)
      return false;

    const std::uint32_t uIndex = rScene.m_uPointLightCount;
    (void)SetPointLight(rScene, uIndex, v3Position, fRadius, v3Color, fIntensity);
    ++rScene.m_uPointLightCount;
    return true;
  }

  // Returns a default directional-lit PBR scene (0 point lights, ready for F3-01).
  [[nodiscard]] inline SGpuLightSceneData MakeDefaultPbrLightScene() noexcept
  {
    SGpuLightSceneData oScene{};
    SetDirectionalLight(oScene, core::math::Vec3(0.55f, 0.80f, 0.45f), core::math::Vec3(1.0f, 0.98f, 0.94f), 3.2f,
                        true);
    oScene.m_afAmbientColorIntensity[0] = 0.18f;
    oScene.m_afAmbientColorIntensity[1] = 0.22f;
    oScene.m_afAmbientColorIntensity[2] = 0.30f;
    oScene.m_afAmbientColorIntensity[3] = 0.14f;
    oScene.m_uPointLightCount = 0u;
    return oScene;
  }

  // ---- CPU Reference Cook-Torrance BRDF Helpers (1:1 parity with pbr.frag / pbr.metal) --------
  // Used by headless unit tests to validate GGX, Schlick-Fresnel, Smith geometry, and energy
  // conservation without requiring a GPU window.

  // GGX / Trowbridge-Reitz Normal Distribution Function.
  [[nodiscard]] inline float DistributionGGX(float fNdotH, float fRoughness) noexcept
  {
    const float fClampedR = std::clamp(fRoughness, kPbrMinRoughness, 1.0f);
    const float fAlpha = fClampedR * fClampedR;
    const float fAlpha2 = fAlpha * fAlpha;
    const float fClampedNdotH = std::max(fNdotH, 0.0f);
    const float fNdotH2 = fClampedNdotH * fClampedNdotH;
    const float fDenom = fNdotH2 * (fAlpha2 - 1.0f) + 1.0f;
    return fAlpha2 / std::max(core::math::kPi * fDenom * fDenom, 1e-7f);
  }

  // Schlick-GGX geometry obstruction term for direct lighting (k = (r + 1)^2 / 8).
  [[nodiscard]] inline float GeometrySchlickGGX(float fNdotX, float fRoughness) noexcept
  {
    const float fClampedR = std::clamp(fRoughness, kPbrMinRoughness, 1.0f);
    const float fR = fClampedR + 1.0f;
    const float fK = (fR * fR) * 0.125f;
    const float fClampedNdotX = std::max(fNdotX, 0.0f);
    return fClampedNdotX / std::max(fClampedNdotX * (1.0f - fK) + fK, 1e-7f);
  }

  // Smith combined geometry shadowing-masking function.
  [[nodiscard]] inline float GeometrySmith(float fNdotV, float fNdotL, float fRoughness) noexcept
  {
    return GeometrySchlickGGX(fNdotV, fRoughness) * GeometrySchlickGGX(fNdotL, fRoughness);
  }

  // Schlick-Fresnel reflectance approximation.
  [[nodiscard]] inline core::math::Vec3 FresnelSchlick(float fCosTheta, const core::math::Vec3 &v3F0) noexcept
  {
    const float fOneMinusCos = std::clamp(1.0f - fCosTheta, 0.0f, 1.0f);
    const float fFactor = fOneMinusCos * fOneMinusCos * fOneMinusCos * fOneMinusCos * fOneMinusCos;
    return core::math::Vec3(v3F0.m_fX + (1.0f - v3F0.m_fX) * fFactor,
                            v3F0.m_fY + (1.0f - v3F0.m_fY) * fFactor,
                            v3F0.m_fZ + (1.0f - v3F0.m_fZ) * fFactor);
  }

  // Evaluates direct Cook-Torrance Metallic-Roughness radiance contribution Lo for a single light.
  [[nodiscard]] inline core::math::Vec3 EvaluatePbrDirectBRDF(const core::math::Vec3 &v3Normal,
                                                              const core::math::Vec3 &v3ViewDir,
                                                              const core::math::Vec3 &v3LightDir,
                                                              const core::math::Vec3 &v3LightRadiance,
                                                              const core::math::Vec3 &v3Albedo,
                                                              float fMetallic,
                                                              float fRoughness) noexcept
  {
    const float fNdotL = std::max(core::math::Dot(v3Normal, v3LightDir), 0.0f);
    if (fNdotL <= 0.0f)
      return core::math::Vec3::Zero();

    const float fNdotV = std::max(core::math::Dot(v3Normal, v3ViewDir), 1e-4f);
    const core::math::Vec3 v3Sum = v3ViewDir + v3LightDir;
    const float fSumLenSq = v3Sum.LengthSquared();
    const core::math::Vec3 v3Half = (fSumLenSq > 1e-8f) ? (v3Sum / std::sqrt(fSumLenSq)) : v3Normal;

    const float fNdotH = std::max(core::math::Dot(v3Normal, v3Half), 0.0f);
    const float fHdotV = std::max(core::math::Dot(v3Half, v3ViewDir), 0.0f);

    const float fM = std::clamp(fMetallic, 0.0f, 1.0f);
    const float fR = std::clamp(fRoughness, kPbrMinRoughness, 1.0f);

    const core::math::Vec3 v3F0(0.04f + (v3Albedo.m_fX - 0.04f) * fM,
                                0.04f + (v3Albedo.m_fY - 0.04f) * fM,
                                0.04f + (v3Albedo.m_fZ - 0.04f) * fM);

    const float fD = DistributionGGX(fNdotH, fR);
    const float fG = GeometrySmith(fNdotV, fNdotL, fR);
    const core::math::Vec3 v3F = FresnelSchlick(fHdotV, v3F0);

    const float fSpecDenom = std::max(4.0f * fNdotV * fNdotL, 1e-5f);
    const core::math::Vec3 v3Specular = v3F * ((fD * fG) / fSpecDenom);

    const core::math::Vec3 v3Kd((1.0f - v3F.m_fX) * (1.0f - fM),
                                (1.0f - v3F.m_fY) * (1.0f - fM),
                                (1.0f - v3F.m_fZ) * (1.0f - fM));
    const core::math::Vec3 v3Diffuse((v3Kd.m_fX * v3Albedo.m_fX) / core::math::kPi,
                                     (v3Kd.m_fY * v3Albedo.m_fY) / core::math::kPi,
                                     (v3Kd.m_fZ * v3Albedo.m_fZ) / core::math::kPi);

    return core::math::Vec3((v3Diffuse.m_fX + v3Specular.m_fX) * v3LightRadiance.m_fX * fNdotL,
                            (v3Diffuse.m_fY + v3Specular.m_fY) * v3LightRadiance.m_fY * fNdotL,
                            (v3Diffuse.m_fZ + v3Specular.m_fZ) * v3LightRadiance.m_fZ * fNdotL);
  }

  // Smooth windowed inverse-square point light attenuation, 1:1 parity with pbr.frag / pbr.metal.
  // Finite at dist == 0 (returns 1.0), smoothly reaches 0.0 at dist == radius, 0.0 beyond radius.
  [[nodiscard]] inline float ComputePointLightAttenuation(float fDistanceSq, float fRadius) noexcept
  {
    const float fSafeRadius = std::max(fRadius, 1e-4f);
    if (fDistanceSq >= fSafeRadius * fSafeRadius)
      return 0.0f;
    const float fSafeDistSq = std::max(fDistanceSq, 0.0f);
    const float fDist = std::sqrt(std::max(fSafeDistSq, 1e-6f));
    const float fFalloff = std::clamp(1.0f - (fDist / fSafeRadius), 0.0f, 1.0f);
    return (fFalloff * fFalloff) / (fSafeDistSq + 1.0f);
  }

  // Evaluates direct Cook-Torrance radiance contribution for a single SGpuPointLight at v3WorldPos.
  [[nodiscard]] inline core::math::Vec3 EvaluatePointLightBRDF(const SGpuPointLight &rLight,
                                                               const core::math::Vec3 &v3WorldPos,
                                                               const core::math::Vec3 &v3Normal,
                                                               const core::math::Vec3 &v3ViewDir,
                                                               const core::math::Vec3 &v3Albedo,
                                                               float fMetallic,
                                                               float fRoughness) noexcept
  {
    const core::math::Vec3 v3ToLight(rLight.m_afPositionRadius[0] - v3WorldPos.m_fX,
                                     rLight.m_afPositionRadius[1] - v3WorldPos.m_fY,
                                     rLight.m_afPositionRadius[2] - v3WorldPos.m_fZ);
    const float fDistSq = v3ToLight.LengthSquared();
    const float fRadius = std::max(rLight.m_afPositionRadius[3], 1e-4f);
    if (fDistSq >= fRadius * fRadius)
      return core::math::Vec3::Zero();

    const float fDist = std::sqrt(std::max(fDistSq, 1e-6f));
    const core::math::Vec3 v3L = v3ToLight / fDist;
    const float fAttenuation = ComputePointLightAttenuation(fDistSq, fRadius);
    const float fIntensity = std::max(rLight.m_afColorIntensity[3], 0.0f);
    const core::math::Vec3 v3Radiance(rLight.m_afColorIntensity[0] * fIntensity * fAttenuation,
                                      rLight.m_afColorIntensity[1] * fIntensity * fAttenuation,
                                      rLight.m_afColorIntensity[2] * fIntensity * fAttenuation);
    return EvaluatePbrDirectBRDF(v3Normal, v3ViewDir, v3L, v3Radiance, v3Albedo, fMetallic, fRoughness);
  }

  // Evaluates full linear PBR lighting (directional * shadowVisibility + active point lights + ambient)
  // for a surface point, matching pbr.frag and pbr.metal 1:1.
  [[nodiscard]] inline core::math::Vec3 EvaluatePbrSceneLighting(const SGpuLightSceneData &rScene,
                                                                 const core::math::Vec3 &v3WorldPos,
                                                                 const core::math::Vec3 &v3Normal,
                                                                 const core::math::Vec3 &v3ViewDir,
                                                                 const core::math::Vec3 &v3Albedo,
                                                                 float fMetallic,
                                                                 float fRoughness,
                                                                 float fDirectionalShadowVisibility = 1.0f) noexcept
  {
    core::math::Vec3 v3Lo = core::math::Vec3::Zero();

    if ((rScene.m_uFlags & kGpuLightSceneDirectionalEnabledBit) != 0u)
    {
      const core::math::Vec3 v3RawDir(rScene.m_oDirectionalLight.m_afDirectionIntensity[0],
                                      rScene.m_oDirectionalLight.m_afDirectionIntensity[1],
                                      rScene.m_oDirectionalLight.m_afDirectionIntensity[2]);
      const float fDirLenSq = v3RawDir.LengthSquared();
      const core::math::Vec3 v3L =
          (fDirLenSq > 1e-8f) ? (v3RawDir / std::sqrt(fDirLenSq)) : core::math::Vec3(0.0f, 1.0f, 0.0f);
      const float fIntensity = std::max(rScene.m_oDirectionalLight.m_afDirectionIntensity[3], 0.0f);
      const core::math::Vec3 v3Radiance(rScene.m_oDirectionalLight.m_afColorFlags[0] * fIntensity,
                                        rScene.m_oDirectionalLight.m_afColorFlags[1] * fIntensity,
                                        rScene.m_oDirectionalLight.m_afColorFlags[2] * fIntensity);
      const float fShadowVis = std::clamp(fDirectionalShadowVisibility, 0.0f, 1.0f);
      v3Lo += EvaluatePbrDirectBRDF(v3Normal, v3ViewDir, v3L, v3Radiance, v3Albedo, fMetallic, fRoughness) *
              fShadowVis;
    }

    const std::uint32_t uPointCount = std::min(rScene.m_uPointLightCount, kPbrMaxPointLights);
    for (std::uint32_t i = 0u; i < uPointCount; ++i)
    {
      v3Lo += EvaluatePointLightBRDF(rScene.m_aPointLights[i], v3WorldPos, v3Normal, v3ViewDir, v3Albedo, fMetallic,
                                     fRoughness);
    }

    const float fM = std::clamp(fMetallic, 0.0f, 1.0f);
    const float fAmbientIntensity = std::max(rScene.m_afAmbientColorIntensity[3], 0.0f);
    const float fAmbientScale = fAmbientIntensity * (1.0f - 0.5f * fM);
    const core::math::Vec3 v3Ambient(v3Albedo.m_fX * rScene.m_afAmbientColorIntensity[0] * fAmbientScale,
                                     v3Albedo.m_fY * rScene.m_afAmbientColorIntensity[1] * fAmbientScale,
                                     v3Albedo.m_fZ * rScene.m_afAmbientColorIntensity[2] * fAmbientScale);
    return v3Ambient + v3Lo;
  }

  // ACES Filmic tone mapping curve (Narkowicz 2015 fit), matching pbr.frag / pbr.metal.
  [[nodiscard]] inline core::math::Vec3 ToneMapACES(const core::math::Vec3 &v3Color) noexcept
  {
    auto ToneChannel = [](float fX) noexcept -> float {
      const float fClamped = std::max(fX, 0.0f);
      const float fNum = fClamped * (2.51f * fClamped + 0.03f);
      const float fDen = fClamped * (2.43f * fClamped + 0.59f) + 0.14f;
      return std::clamp(fNum / fDen, 0.0f, 1.0f);
    };
    return core::math::Vec3(ToneChannel(v3Color.m_fX), ToneChannel(v3Color.m_fY), ToneChannel(v3Color.m_fZ));
  }

  // Gamma 2.2 linear-to-sRGB encoding, matching pbr.frag / pbr.metal.
  [[nodiscard]] inline core::math::Vec3 LinearToSrgb(const core::math::Vec3 &v3Color) noexcept
  {
    constexpr float kInvGamma = 1.0f / 2.2f;
    return core::math::Vec3(std::pow(std::clamp(v3Color.m_fX, 0.0f, 1.0f), kInvGamma),
                            std::pow(std::clamp(v3Color.m_fY, 0.0f, 1.0f), kInvGamma),
                            std::pow(std::clamp(v3Color.m_fZ, 0.0f, 1.0f), kInvGamma));
  }
} // namespace render
