#pragma once

#include "core/math/AABB.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "physics/CollisionLayer.h"
#include "physics/ConvexHull.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <type_traits>

namespace physics
{

// Reuse the engine's 32-bit generational handle (20-bit index + 12-bit generation)
// so ECS components and PhysicsWorld share the exact same strongly-typed handle.
using PhysicsBodyHandle = scene::PhysicsBodyHandle;
using PhysicsBodyTag = scene::PhysicsBodyTag;

// Sentinel index indicating no registered convex hull in CPhysicsWorld's hull pool.
inline constexpr uint16_t kInvalidConvexHullIndex = 0xFFFFu;

// Default fixed simulation step (60 Hz) and safe upper bounds.
inline constexpr float kDefaultFixedTimeStep = 1.0f / 60.0f;
inline constexpr float kDefaultGravityY = -9.81f;

// Rigid body simulation classification (no virtual dispatch / no inheritance).
enum class EBodyType : uint8_t
{
  Static    = 0u, // Infinite mass; never integrated or moved by forces/impulses.
  Kinematic = 1u, // Infinite mass for solver; driven externally (e.g. ECS Transform -> PhysicsWorld).
  Dynamic   = 2u  // Finite mass & inertia; integrated under gravity/forces/impulses.
};

using BodyType = EBodyType;

// Collider shape kind attached to a rigid body.
enum class EBodyShapeType : uint8_t
{
  Sphere     = 0u,
  Box        = 1u,
  Capsule    = 2u,
  ConvexHull = 3u
};

using BodyShapeType = EBodyShapeType;

// Bitmask flags controlling per-body simulation behavior and rotational constraints.
enum class EBodyFlags : uint32_t
{
  None            = 0u,
  Enabled         = 1u << 0u,
  Sleeping        = 1u << 1u,
  UseGravity      = 1u << 2u,
  IsTrigger       = 1u << 3u,
  LockRotationX   = 1u << 4u,
  LockRotationY   = 1u << 5u,
  LockRotationZ   = 1u << 6u,
  LockRotationAll = (1u << 4u) | (1u << 5u) | (1u << 6u)
};

using BodyFlags = EBodyFlags;

[[nodiscard]] constexpr uint32_t ToBodyFlags(EBodyFlags _eFlags) noexcept
{
  return static_cast<uint32_t>(_eFlags);
}

[[nodiscard]] constexpr uint32_t operator|(EBodyFlags _eLhs, EBodyFlags _eRhs) noexcept
{
  return ToBodyFlags(_eLhs) | ToBodyFlags(_eRhs);
}

[[nodiscard]] constexpr uint32_t operator|(uint32_t _uLhs, EBodyFlags _eRhs) noexcept
{
  return _uLhs | ToBodyFlags(_eRhs);
}

[[nodiscard]] constexpr uint32_t operator|(EBodyFlags _eLhs, uint32_t _uRhs) noexcept
{
  return ToBodyFlags(_eLhs) | _uRhs;
}

[[nodiscard]] constexpr uint32_t operator&(uint32_t _uLhs, EBodyFlags _eRhs) noexcept
{
  return _uLhs & ToBodyFlags(_eRhs);
}

[[nodiscard]] constexpr uint32_t operator~(EBodyFlags _eFlags) noexcept
{
  return ~ToBodyFlags(_eFlags);
}

// Compact 32-byte local-space collider descriptor stored in the SoA rigid body pool.
// - Sphere: uses m_fRadius centered at m_v3LocalOffset.
// - Box: uses m_v3HalfExtents (x, y, z > 0) centered at m_v3LocalOffset.
// - Capsule: Y-Up local segment of length 2 * m_v3HalfExtents.m_fY and radius m_fRadius
//   centered at m_v3LocalOffset.
// - ConvexHull: references a shared SConvexHull in CPhysicsWorld via m_uConvexHullIndex
//   plus m_v3LocalOffset.
struct alignas(16) SBodyShape
{
  core::math::Vec3 m_v3LocalOffset = core::math::Vec3::Zero();
  float m_fRadius = 0.5f;

  core::math::Vec3 m_v3HalfExtents = core::math::Vec3(0.5f, 0.5f, 0.5f);
  uint16_t m_uConvexHullIndex = kInvalidConvexHullIndex;
  EBodyShapeType m_eType = EBodyShapeType::Sphere;
  uint8_t m_uReserved = 0u;

  constexpr SBodyShape() noexcept = default;

  [[nodiscard]] static constexpr SBodyShape MakeSphere(
      float _fRadius,
      const core::math::Vec3& _v3LocalOffset = core::math::Vec3::Zero()) noexcept
  {
    SBodyShape oShape;
    oShape.m_v3LocalOffset = _v3LocalOffset;
    oShape.m_fRadius = _fRadius;
    oShape.m_v3HalfExtents = core::math::Vec3(_fRadius, _fRadius, _fRadius);
    oShape.m_uConvexHullIndex = kInvalidConvexHullIndex;
    oShape.m_eType = EBodyShapeType::Sphere;
    oShape.m_uReserved = 0u;
    return oShape;
  }

  [[nodiscard]] static constexpr SBodyShape MakeBox(
      const core::math::Vec3& _v3HalfExtents,
      const core::math::Vec3& _v3LocalOffset = core::math::Vec3::Zero()) noexcept
  {
    SBodyShape oShape;
    oShape.m_v3LocalOffset = _v3LocalOffset;
    oShape.m_fRadius = 0.0f;
    oShape.m_v3HalfExtents = _v3HalfExtents;
    oShape.m_uConvexHullIndex = kInvalidConvexHullIndex;
    oShape.m_eType = EBodyShapeType::Box;
    oShape.m_uReserved = 0u;
    return oShape;
  }

  // Local Y-Up capsule with internal segment half-height _fHalfSegmentHeight and hemisphere
  // radius _fRadius (total height = 2 * _fHalfSegmentHeight + 2 * _fRadius).
  [[nodiscard]] static constexpr SBodyShape MakeCapsule(
      float _fHalfSegmentHeight,
      float _fRadius,
      const core::math::Vec3& _v3LocalOffset = core::math::Vec3::Zero()) noexcept
  {
    SBodyShape oShape;
    oShape.m_v3LocalOffset = _v3LocalOffset;
    oShape.m_fRadius = _fRadius;
    oShape.m_v3HalfExtents = core::math::Vec3(_fRadius, _fHalfSegmentHeight, _fRadius);
    oShape.m_uConvexHullIndex = kInvalidConvexHullIndex;
    oShape.m_eType = EBodyShapeType::Capsule;
    oShape.m_uReserved = 0u;
    return oShape;
  }

  [[nodiscard]] static constexpr SBodyShape MakeConvexHull(
      uint16_t _uConvexHullIndex,
      const core::math::Vec3& _v3LocalOffset = core::math::Vec3::Zero()) noexcept
  {
    SBodyShape oShape;
    oShape.m_v3LocalOffset = _v3LocalOffset;
    oShape.m_fRadius = 0.0f;
    oShape.m_v3HalfExtents = core::math::Vec3::Zero();
    oShape.m_uConvexHullIndex = _uConvexHullIndex;
    oShape.m_eType = EBodyShapeType::ConvexHull;
    oShape.m_uReserved = 0u;
    return oShape;
  }

  [[nodiscard]] constexpr float GetCapsuleHalfHeight() const noexcept
  {
    return m_v3HalfExtents.m_fY;
  }

  [[nodiscard]] bool IsValid() const noexcept;
};

using BodyShape = SBodyShape;

static_assert(sizeof(SBodyShape) == 32, "SBodyShape must be 32 bytes (half cache line).");
static_assert(alignof(SBodyShape) == 16, "SBodyShape must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SBodyShape>, "SBodyShape must be trivially copyable.");
static_assert(std::is_standard_layout_v<SBodyShape>, "SBodyShape must have standard layout.");

// Surface and damping parameters per rigid body (used by integration in F4-04a and the
// sequential impulse solver in F4-04b for restitution and Coulomb friction).
struct alignas(16) SPhysicsMaterial
{
  float m_fFriction = 0.5f;
  float m_fRestitution = 0.0f;
  float m_fLinearDamping = 0.01f;
  float m_fAngularDamping = 0.05f;

  constexpr SPhysicsMaterial() noexcept = default;

  constexpr SPhysicsMaterial(
      float _fFriction,
      float _fRestitution,
      float _fLinearDamping = 0.01f,
      float _fAngularDamping = 0.05f) noexcept
    : m_fFriction(_fFriction)
    , m_fRestitution(_fRestitution)
    , m_fLinearDamping(_fLinearDamping)
    , m_fAngularDamping(_fAngularDamping)
  {
  }

  [[nodiscard]] bool IsValid() const noexcept;
};

using PhysicsMaterial = SPhysicsMaterial;

static_assert(sizeof(SPhysicsMaterial) == 16, "SPhysicsMaterial must be 16 bytes.");
static_assert(alignof(SPhysicsMaterial) == 16, "SPhysicsMaterial must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPhysicsMaterial>,
              "SPhysicsMaterial must be trivially copyable.");
static_assert(std::is_standard_layout_v<SPhysicsMaterial>,
              "SPhysicsMaterial must have standard layout.");

// Creation descriptor passed to CPhysicsWorld::CreateBody().
struct SPhysicsBodyDesc
{
  EBodyType m_eType = EBodyType::Dynamic;
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  core::math::Quat m_qRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3LinearVelocity = core::math::Vec3::Zero();
  core::math::Vec3 m_v3AngularVelocity = core::math::Vec3::Zero();

  SBodyShape m_oShape = SBodyShape::MakeSphere(0.5f);
  SPhysicsMaterial m_oMaterial = SPhysicsMaterial{};
  CollisionFilter m_oFilter = CollisionFilter::Default();

  float m_fMass = 1.0f;
  float m_fGravityScale = 1.0f;
  uint32_t m_uFlags = ToBodyFlags(EBodyFlags::Enabled) | ToBodyFlags(EBodyFlags::UseGravity);

  // Optional ECS entity back-reference for reverse lookup in raycasts/contact events.
  ecs::Entity m_hEntity = ecs::Entity::Invalid();
};

using PhysicsBodyDesc = SPhysicsBodyDesc;

// Computes the diagonal of the local-space inertia tensor for _oShape and _fMass (> 0).
// Returns Vec3::Zero() for invalid shapes or non-positive mass.
[[nodiscard]] core::math::Vec3 ComputeLocalInertiaDiagonal(
    const SBodyShape& _oShape,
    float _fMass,
    const SConvexHull* _pConvexHull = nullptr) noexcept;

// Computes the local-space inverse inertia diagonal respecting rotational lock bits in _uFlags.
// Returns Vec3::Zero() for Static/Kinematic bodies or non-positive mass.
[[nodiscard]] core::math::Vec3 ComputeLocalInverseInertiaDiagonal(
    EBodyType _eType,
    const SBodyShape& _oShape,
    float _fMass,
    uint32_t _uFlags,
    const SConvexHull* _pConvexHull = nullptr) noexcept;

// Computes the tight world-space AABB enclosing _oShape placed at (_v3Position, _qRotation).
// Right-Handed Y-Up. If _oShape is ConvexHull and _pConvexHull is null, falls back to a unit
// point AABB at the transformed offset.
[[nodiscard]] core::math::AABB ComputeBodyWorldBounds(
    const SBodyShape& _oShape,
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation,
    const SConvexHull* _pConvexHull = nullptr) noexcept;

} // namespace physics
