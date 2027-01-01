#pragma once

#include "ecs/Registry.h"
#include "psy/ParticleSystemComponent.h"
#include "psy/ParticleSystemInstance.h"
#include "render/DebugDraw.h"
#include "render/Types.h"

#include <cstdint>

namespace psy
{

// Configuration for PSY debug visualization routed into render::CDebugDraw (F4-05b + F6-04b).
struct SPsyDebugDrawOptions
{
  bool m_bDrawSystemBounds = true;
  bool m_bDrawSetBounds = true;
  bool m_bDrawEmitterOrigins = true;
  bool m_bDrawEmitterShapes = true;
  uint32_t m_uCircleSegments = 16u;
  float m_fOriginAxisLength = 0.35f;

  render::Color m_oFixedBoundsColor{70u, 220u, 255u, 255u};
  render::Color m_oDynamicBoundsColor{100u, 255u, 130u, 255u};
  render::Color m_oCulledBoundsColor{255u, 90u, 90u, 200u};
  render::Color m_oSetBoundsColor{190u, 235u, 120u, 180u};
  render::Color m_oEmitterShapeColor{255u, 200u, 60u, 255u};
};

// Appends AABB bounds (Fixed/Dynamic) and emitter origins/shapes for a single CParticleSystemInstance
// into _rDebugDraw with zero heap allocations.
void DrawParticleSystemDebug(
    render::CDebugDraw& _rDebugDraw,
    const CParticleSystemInstance& _roInstance,
    const SPsyDebugDrawOptions& _roOptions = {}) noexcept;

// Iterates all entities with psy::ParticleSystemComponent and draws bounds/emitter shapes for any
// component with m_bDebugDrawBounds or m_bDebugDrawEmitters enabled.
void DrawParticleSystemsDebug(
    render::CDebugDraw& _rDebugDraw,
    const ecs::CRegistry& _rRegistry,
    const CParticleSystemEcsSystem& _rPsySystem,
    const SPsyDebugDrawOptions& _roOptions = {}) noexcept;

} // namespace psy
