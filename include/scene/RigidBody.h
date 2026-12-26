#pragma once

#include "scene/SceneHandles.h"

#include <cstdint>
#include <type_traits>

namespace scene
{

// Lightweight POD ECS component linking an entity's scene::Transform to a rigid body
// owned by physics::CPhysicsWorld via a 32-bit generational PhysicsBodyHandle.
// Heavy kinematic/collider data lives exclusively in physics::CRigidBodyPool (SoA).
struct RigidBody
{
  PhysicsBodyHandle m_hBody = PhysicsBodyHandle::Invalid();
  bool m_bSyncToTransform = true;
  bool m_bSyncFromTransform = false;
  bool m_bInterpolate = false;
  uint8_t m_uReserved = 0u;
};

static_assert(sizeof(RigidBody) == 8,
              "scene::RigidBody must remain compact (8 bytes).");
static_assert(alignof(RigidBody) == 4,
              "scene::RigidBody alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<RigidBody>,
              "scene::RigidBody must be trivially copyable.");
static_assert(std::is_standard_layout_v<RigidBody>,
              "scene::RigidBody must have standard layout for offsetof reflection.");

} // namespace scene
