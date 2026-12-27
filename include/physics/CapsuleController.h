#pragma once

#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"
#include "physics/PhysicsQueries.h"

#include <cstdint>

namespace physics
{
  class CPhysicsWorld;

  struct SCapsuleControllerConfig
  {
    float m_fRadius = 0.35f;
    float m_fTotalHeight = 1.8f;
    float m_fSkinWidth = 0.02f;
    float m_fMaxSlopeAngleRadians = 0.80f; // ~45.8 degrees walkable slope limit.
    float m_fGravity = -18.0f;
    float m_fMoveSpeed = 4.0f;
    float m_fJumpSpeed = 6.5f;
    float m_fGroundSnapDistance = 0.30f;
    std::uint32_t m_uMaxSlideIterations = 4u;
  };

  struct SCapsuleMoveResult
  {
    bool m_bGrounded = false;
    bool m_bHitWall = false;
    bool m_bHitCeiling = false;
    std::uint32_t m_uSweepCount = 0u;
    core::math::Vec3 m_v3GroundNormal = core::math::Vec3::UnitY();
    core::math::Vec3 m_v3GroundPoint = core::math::Vec3::Zero();
    PhysicsBodyHandle m_hGroundBody = PhysicsBodyHandle::Invalid();
  };

  // Headless kinematic capsule character controller built on CPhysicsWorld::SweepCapsule (F4-05a/b).
  // Supports gravity, flat floors, walkable ramps (up and down with ground snapping), steep wall
  // sliding, and jumping with zero heap allocations.
  class CCapsuleCharacterController
  {
  public:
    explicit CCapsuleCharacterController(const SCapsuleControllerConfig &rConfig = SCapsuleControllerConfig{}) noexcept;

    void SetConfig(const SCapsuleControllerConfig &rConfig) noexcept;
    [[nodiscard]] const SCapsuleControllerConfig &GetConfig() const noexcept
    {
      return m_oConfig;
    }

    // Teleports the capsule's base (feet) position and resets velocity/ground state.
    void SetBasePosition(const core::math::Vec3 &v3BasePosition) noexcept;

    // Advances the controller by fDeltaTime using CPhysicsWorld::SweepCapsule queries.
    // v3DesiredHorizontalVel is in world space (m/s; Y component is ignored).
    SCapsuleMoveResult Move(const CPhysicsWorld &rWorld,
                            const core::math::Vec3 &v3DesiredHorizontalVel,
                            bool bJumpRequested,
                            float fDeltaTime,
                            const SQueryFilter &rFilter = SQueryFilter::Default()) noexcept;

    [[nodiscard]] SCapsule GetWorldCapsule() const noexcept;

    [[nodiscard]] const core::math::Vec3 &GetBasePosition() const noexcept
    {
      return m_v3BasePosition;
    }

    [[nodiscard]] core::math::Vec3 GetCenterPosition() const noexcept;

    [[nodiscard]] const core::math::Vec3 &GetVelocity() const noexcept
    {
      return m_v3Velocity;
    }

    [[nodiscard]] bool IsGrounded() const noexcept
    {
      return m_bGrounded;
    }

    [[nodiscard]] const core::math::Vec3 &GetGroundNormal() const noexcept
    {
      return m_v3GroundNormal;
    }

    [[nodiscard]] const core::math::Vec3 &GetGroundPoint() const noexcept
    {
      return m_v3GroundPoint;
    }

    [[nodiscard]] PhysicsBodyHandle GetGroundBody() const noexcept
    {
      return m_hGroundBody;
    }

  private:
    [[nodiscard]] bool IsWalkableNormal(const core::math::Vec3 &v3Normal) const noexcept;

    SCapsuleControllerConfig m_oConfig{};
    core::math::Vec3 m_v3BasePosition = core::math::Vec3::Zero();
    core::math::Vec3 m_v3Velocity = core::math::Vec3::Zero();
    core::math::Vec3 m_v3GroundNormal = core::math::Vec3::UnitY();
    core::math::Vec3 m_v3GroundPoint = core::math::Vec3::Zero();
    PhysicsBodyHandle m_hGroundBody = PhysicsBodyHandle::Invalid();
    bool m_bGrounded = false;
  };
} // namespace physics
