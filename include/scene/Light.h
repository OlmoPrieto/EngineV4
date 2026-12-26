#pragma once

#include "core/math/Vec3.h"

#include <algorithm>
#include <cstdint>
#include <type_traits>

namespace scene
{

// Supported real-time light types synchronized to the PBR global lighting SSBO (F3-02).
enum class ELightType : uint8_t
{
  Directional = 0u,
  Point = 1u
};

// ECS Light component (F3-02).
// Spatial position (Point) and emission direction (Directional, along Transform::WorldForward(),
// i.e. local -Z in Right-Handed Y-Up coordinates) are sourced from the entity's scene::Transform.
// Plain trivially-copyable standard-layout struct (24 bytes) for dense ECS storage and reflection.
struct Light
{
  core::math::Vec3 m_v3Color = core::math::Vec3::One();
  float m_fIntensity = 3.0f;
  float m_fRange = 10.0f;
  ELightType m_eType = ELightType::Point;
  bool m_bEnabled = true;
  bool m_bCastShadows = false;
  uint8_t m_uPadding = 0u;

  [[nodiscard]] static constexpr Light MakeDirectional(
      const core::math::Vec3& _v3Color = core::math::Vec3(1.0f, 0.98f, 0.94f),
      float _fIntensity = 3.2f,
      bool _bCastShadows = false) noexcept
  {
    Light oLight{};
    oLight.m_v3Color = _v3Color;
    oLight.m_fIntensity = _fIntensity;
    oLight.m_fRange = 0.0f;
    oLight.m_eType = ELightType::Directional;
    oLight.m_bEnabled = true;
    oLight.m_bCastShadows = _bCastShadows;
    return oLight;
  }

  [[nodiscard]] static constexpr Light MakePoint(
      const core::math::Vec3& _v3Color = core::math::Vec3::One(),
      float _fIntensity = 12.0f,
      float _fRange = 10.0f,
      bool _bCastShadows = false) noexcept
  {
    Light oLight{};
    oLight.m_v3Color = _v3Color;
    oLight.m_fIntensity = _fIntensity;
    oLight.m_fRange = _fRange;
    oLight.m_eType = ELightType::Point;
    oLight.m_bEnabled = true;
    oLight.m_bCastShadows = _bCastShadows;
    return oLight;
  }
};

static_assert(sizeof(Light) == 24,
              "scene::Light must remain compact (24 bytes).");
static_assert(alignof(Light) == 4,
              "scene::Light alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<Light>,
              "scene::Light must be trivially copyable.");
static_assert(std::is_standard_layout_v<Light>,
              "scene::Light must have standard layout for offsetof reflection.");

} // namespace scene
