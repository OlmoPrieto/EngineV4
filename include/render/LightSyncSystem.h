#pragma once

#include "core/math/Vec3.h"
#include "ecs/Registry.h"
#include "render/PbrTypes.h"

#include <cstdint>

namespace render
{
  // Configuration for per-frame ECS -> GPU global lighting SSBO synchronization (F3-02).
  struct SLightSyncConfig
  {
    core::math::Vec3 m_v3AmbientColor = core::math::Vec3(0.18f, 0.22f, 0.30f);
    float m_fAmbientIntensity = 0.14f;
    // When more than kPbrMaxPointLights (64) active point lights exist in the registry,
    // enabling this flag keeps the 64 closest point lights to m_v3ReferencePosition (zero allocations).
    bool m_bPrioritizeNearestPointLights = false;
    core::math::Vec3 m_v3ReferencePosition = core::math::Vec3::Zero();
  };

  // Telemetry returned by CLightSyncSystem::SyncFromRegistry for diagnostics and unit tests.
  struct SLightSyncStats
  {
    std::uint32_t m_uActiveDirectionalLights = 0u; // 0 or 1 uploaded to GPU
    std::uint32_t m_uTotalDirectionalLights = 0u;  // total enabled directional lights found
    std::uint32_t m_uUploadedPointLights = 0u;     // 0..kPbrMaxPointLights uploaded to GPU
    std::uint32_t m_uTotalPointLights = 0u;        // total enabled point lights found
    std::uint32_t m_uDroppedPointLights = 0u;      // enabled point lights omitted beyond 64
  };

  // Synchronizes active scene::Light + scene::Transform entities from an ecs::CRegistry
  // into a per-frame SGpuLightSceneData payload (1 directional + up to 64 point lights)
  // ready for upload to the global PBR light SSBO (slot 2).
  // Performs zero dynamic allocations per call.
  class CLightSyncSystem
  {
  public:
    static SLightSyncStats SyncFromRegistry(const ecs::CRegistry &rRegistry,
                                            SGpuLightSceneData &rOutLightScene,
                                            const SLightSyncConfig &rConfig = {}) noexcept;
  };
} // namespace render
