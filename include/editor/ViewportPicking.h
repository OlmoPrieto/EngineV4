#pragma once

#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "editor/TransformGizmo.h"

namespace assets
{
class CAssetManager;
}

namespace editor
{

struct SRay
{
  core::math::Vec3 m_v3Origin = core::math::Vec3::Zero();
  core::math::Vec3 m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
};

struct SRaycastHit
{
  ecs::Entity m_hEntity = ecs::Entity::Invalid();
  float m_fDistance = 0.0f;
  core::math::Vec3 m_v3Point = core::math::Vec3::Zero();
  bool m_bHit = false;
};

// Slab ray-AABB intersection test.
// Handles parallel ray directions safely, returns 0.0f when the ray starts inside the box,
// and rejects invalid AABBs or boxes completely behind the ray origin.
[[nodiscard]] bool IntersectRayAABB(
    const SRay& _rRay,
    const core::math::AABB& _rBox,
    float& _rOutDistance) noexcept;

// Builds a world-space unit picking ray from screen-space mouse coordinates inside _oViewportRect
// using a Right-Handed Y-Up view matrix and Reverse-Z projection matrix (near = 1.0, far = 0.0).
[[nodiscard]] bool BuildViewportRay(
    float _fMouseX,
    float _fMouseY,
    const SGizmoViewportRect& _oViewportRect,
    const core::math::Mat4& _m4View,
    const core::math::Mat4& _m4Projection,
    SRay& _rOutRay) noexcept;

// Transforms _rLocalBox into world space using the entity's up-to-date world transform matrix.
[[nodiscard]] bool ComputeEntityWorldAABB(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::AABB& _rLocalBox,
    core::math::AABB& _rOutWorldBox) noexcept;

// Picks the closest visible entity (having scene::Transform and scene::MeshRenderer) hit by _rRay.
// Uses MeshAsset::m_oLocalBounds when _pAssetManager resolves a valid mesh with valid bounds,
// falling back to the unit cube [-0.5, 0.5]^3 otherwise.
[[nodiscard]] SRaycastHit PickEntityByRay(
    const ecs::CRegistry& _rRegistry,
    const SRay& _rRay,
    const assets::CAssetManager* _pAssetManager = nullptr) noexcept;

} // namespace editor
