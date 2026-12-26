#include "render/LightSyncSystem.h"

#include "scene/Light.h"
#include "scene/Transform.h"

#include <algorithm>
#include <cmath>

namespace render
{
  namespace
  {
    [[nodiscard]] float SanitizeNonNegative(float fValue) noexcept
    {
      return std::isfinite(fValue) ? std::max(0.0f, fValue) : 0.0f;
    }

    [[nodiscard]] core::math::Vec3 SanitizeColor(const core::math::Vec3 &v3Color) noexcept
    {
      return core::math::Vec3(SanitizeNonNegative(v3Color.m_fX),
                              SanitizeNonNegative(v3Color.m_fY),
                              SanitizeNonNegative(v3Color.m_fZ));
    }

    // Extracts world position from a Transform, falling back to local position for
    // un-propagated root transforms so standalone entities without UpdateWorldTransforms still work.
    [[nodiscard]] core::math::Vec3 ExtractWorldPosition(const scene::Transform &rTransform) noexcept
    {
      if (rTransform.IsWorldDirty() && !rTransform.HasParent())
        return rTransform.m_v3LocalPosition;
      return rTransform.WorldPosition();
    }

    // Extracts world forward (ray emission direction, local -Z in Right-Handed Y-Up).
    [[nodiscard]] core::math::Vec3 ExtractWorldForward(const scene::Transform &rTransform) noexcept
    {
      if (rTransform.IsWorldDirty() && !rTransform.HasParent())
      {
        const core::math::Vec3 v3LocalForward =
            rTransform.m_qLocalRotation.Normalize().Rotate(core::math::Vec3(0.0f, 0.0f, -1.0f));
        const float fLenSq = v3LocalForward.LengthSquared();
        return (fLenSq > 1e-8f) ? (v3LocalForward / std::sqrt(fLenSq)) : core::math::Vec3(0.0f, 0.0f, -1.0f);
      }

      const core::math::Vec3 v3Forward = rTransform.WorldForward();
      const float fLenSq = v3Forward.LengthSquared();
      return (fLenSq > 1e-8f) ? (v3Forward / std::sqrt(fLenSq)) : core::math::Vec3(0.0f, 0.0f, -1.0f);
    }
  } // namespace

  SLightSyncStats CLightSyncSystem::SyncFromRegistry(const ecs::CRegistry &rRegistry,
                                                     SGpuLightSceneData &rOutLightScene,
                                                     const SLightSyncConfig &rConfig) noexcept
  {
    SLightSyncStats oStats{};

    // Reset header and disable directional light until an enabled one is found.
    rOutLightScene.m_oDirectionalLight = SGpuDirectionalLight{};
    rOutLightScene.m_oDirectionalLight.m_afDirectionIntensity[3] = 0.0f;
    rOutLightScene.m_oDirectionalLight.m_afColorFlags[3] = 0.0f;

    const core::math::Vec3 v3Ambient = SanitizeColor(rConfig.m_v3AmbientColor);
    rOutLightScene.m_afAmbientColorIntensity[0] = v3Ambient.m_fX;
    rOutLightScene.m_afAmbientColorIntensity[1] = v3Ambient.m_fY;
    rOutLightScene.m_afAmbientColorIntensity[2] = v3Ambient.m_fZ;
    rOutLightScene.m_afAmbientColorIntensity[3] = SanitizeNonNegative(rConfig.m_fAmbientIntensity);

    rOutLightScene.m_uPointLightCount = 0u;
    rOutLightScene.m_uFlags = 0u;
    rOutLightScene.m_uReserved0 = 0u;
    rOutLightScene.m_uReserved1 = 0u;

    // Stack-only distance cache used only when nearest-64 prioritization is requested.
    float afPointDistSq[kPbrMaxPointLights]{};
    std::uint32_t uFarthestSlot = 0u;
    float fFarthestDistSq = -1.0f;

    auto RefreshFarthestSlot = [&afPointDistSq, &uFarthestSlot, &fFarthestDistSq]() noexcept {
      uFarthestSlot = 0u;
      fFarthestDistSq = afPointDistSq[0];
      for (std::uint32_t i = 1u; i < kPbrMaxPointLights; ++i)
      {
        if (afPointDistSq[i] > fFarthestDistSq)
        {
          fFarthestDistSq = afPointDistSq[i];
          uFarthestSlot = i;
        }
      }
    };

    rRegistry.View<const scene::Transform, const scene::Light>().Each(
        [&](ecs::Entity, const scene::Transform &rTransform, const scene::Light &rLight) noexcept {
          if (!rLight.m_bEnabled)
            return;

          const core::math::Vec3 v3Color = SanitizeColor(rLight.m_v3Color);
          const float fIntensity = SanitizeNonNegative(rLight.m_fIntensity);

          if (rLight.m_eType == scene::ELightType::Directional)
          {
            ++oStats.m_uTotalDirectionalLights;
            if (oStats.m_uActiveDirectionalLights == 0u)
            {
              // Transform::WorldForward() is the light ray emission direction (local -Z).
              // SGpuDirectionalLight stores L = direction FROM surface TOWARD light source = -WorldForward().
              const core::math::Vec3 v3DirToLight = -ExtractWorldForward(rTransform);
              SetDirectionalLight(rOutLightScene, v3DirToLight, v3Color, fIntensity, true);
              rOutLightScene.m_oDirectionalLight.m_afColorFlags[3] = rLight.m_bCastShadows ? 1.0f : 0.0f;
              oStats.m_uActiveDirectionalLights = 1u;
            }
            return;
          }

          if (rLight.m_eType == scene::ELightType::Point)
          {
            ++oStats.m_uTotalPointLights;
            const core::math::Vec3 v3WorldPos = ExtractWorldPosition(rTransform);
            const float fRange = std::isfinite(rLight.m_fRange) ? std::max(rLight.m_fRange, 1e-4f) : 1e-4f;

            if (rOutLightScene.m_uPointLightCount < kPbrMaxPointLights)
            {
              const std::uint32_t uSlot = rOutLightScene.m_uPointLightCount;
              (void)SetPointLight(rOutLightScene, uSlot, v3WorldPos, fRange, v3Color, fIntensity);
              ++rOutLightScene.m_uPointLightCount;

              if (rConfig.m_bPrioritizeNearestPointLights)
              {
                const float fDistSq = (v3WorldPos - rConfig.m_v3ReferencePosition).LengthSquared();
                afPointDistSq[uSlot] = fDistSq;
                if (fDistSq > fFarthestDistSq)
                {
                  fFarthestDistSq = fDistSq;
                  uFarthestSlot = uSlot;
                }
              }
            }
            else
            {
              ++oStats.m_uDroppedPointLights;
              if (rConfig.m_bPrioritizeNearestPointLights)
              {
                const float fDistSq = (v3WorldPos - rConfig.m_v3ReferencePosition).LengthSquared();
                if (fDistSq < fFarthestDistSq)
                {
                  (void)SetPointLight(rOutLightScene, uFarthestSlot, v3WorldPos, fRange, v3Color, fIntensity);
                  afPointDistSq[uFarthestSlot] = fDistSq;
                  RefreshFarthestSlot();
                }
              }
            }
          }
        });

    oStats.m_uUploadedPointLights = rOutLightScene.m_uPointLightCount;
    return oStats;
  }
} // namespace render
