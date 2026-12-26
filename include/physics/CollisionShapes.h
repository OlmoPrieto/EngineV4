#pragma once

#include "core/math/AABB.h"
#include "core/math/MathCommon.h"
#include "core/math/Vec3.h"

#include <cstdint>
#include <type_traits>

namespace physics
{

// Supported narrowphase primitive collider types (no RTTI / no virtuals).
enum class EColliderType : uint8_t
{
  Sphere  = 0u,
  AABB    = 1u,
  Capsule = 2u
};

using ColliderType = EColliderType;

// Reuse the engine's tightly packed 24-byte AABB directly to avoid duplication with CDynamicBVH.
using SAABB = core::math::AABB;
using AABB = core::math::AABB;

// World-space sphere primitive (Right-Handed Y-Up).
// 16-byte aligned for SIMD-friendly packing in contiguous collider arrays.
struct alignas(16) SSphere
{
  core::math::Vec3 m_v3Center = core::math::Vec3::Zero();
  float m_fRadius = 0.5f;

  constexpr SSphere() noexcept = default;

  constexpr SSphere(const core::math::Vec3& _v3Center, float _fRadius) noexcept
    : m_v3Center(_v3Center)
    , m_fRadius(_fRadius)
  {
  }

  // Returns true iff center components are finite and radius is finite and >= 0.0f.
  // A zero-radius sphere is valid and represents a degenerate point-sphere.
  [[nodiscard]] bool IsValid() const noexcept;

  // Returns the tight world-space AABB enclosing this sphere.
  [[nodiscard]] SAABB ComputeBounds() const noexcept;

  [[nodiscard]] bool operator==(const SSphere& _oRhs) const noexcept;
  [[nodiscard]] bool operator!=(const SSphere& _oRhs) const noexcept;
};

using Sphere = SSphere;

static_assert(sizeof(SSphere) == 16, "SSphere must be 16 bytes.");
static_assert(alignof(SSphere) == 16, "SSphere must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SSphere>, "SSphere must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSphere>, "SSphere must have standard layout.");

// World-space capsule primitive defined by an internal line segment [PointA, PointB] and radius.
// Right-Handed Y-Up: default orientation is vertical along +Y with total height 2.0m.
// When PointA == PointB (LengthSquared <= eps^2), the capsule degenerates cleanly to a sphere.
struct alignas(16) SCapsule
{
  core::math::Vec3 m_v3PointA = core::math::Vec3(0.0f, -0.5f, 0.0f);
  core::math::Vec3 m_v3PointB = core::math::Vec3(0.0f, 0.5f, 0.0f);
  float m_fRadius = 0.5f;
  uint32_t m_uReserved = 0u;

  constexpr SCapsule() noexcept = default;

  constexpr SCapsule(
      const core::math::Vec3& _v3PointA,
      const core::math::Vec3& _v3PointB,
      float _fRadius) noexcept
    : m_v3PointA(_v3PointA)
    , m_v3PointB(_v3PointB)
    , m_fRadius(_fRadius)
    , m_uReserved(0u)
  {
  }

  // Builds a vertical Y-Up capsule from center, internal segment height (distance between
  // hemisphere centers), and radius. Total height = max(0, _fSegmentHeight) + 2 * _fRadius.
  [[nodiscard]] static SCapsule FromCenterSegmentHeight(
      const core::math::Vec3& _v3Center,
      float _fSegmentHeight,
      float _fRadius) noexcept;

  // Builds a vertical Y-Up capsule whose lowest surface point rests at _v3BasePoint.
  // If _fTotalHeight <= 2 * _fRadius, the internal segment collapses to a point (sphere).
  [[nodiscard]] static SCapsule FromBaseTotalHeight(
      const core::math::Vec3& _v3BasePoint,
      float _fTotalHeight,
      float _fRadius) noexcept;

  [[nodiscard]] core::math::Vec3 Center() const noexcept;
  [[nodiscard]] float SegmentLength() const noexcept;
  [[nodiscard]] float SegmentLengthSquared() const noexcept;

  // Returns true iff the internal segment has near-zero length (degenerates to a sphere).
  [[nodiscard]] bool IsDegenerate(float _fEpsilon = core::math::kEpsilon) const noexcept;

  // Returns true iff both endpoints are finite and radius is finite and >= 0.0f.
  [[nodiscard]] bool IsValid() const noexcept;

  // Returns the tight world-space AABB enclosing both hemisphere caps.
  [[nodiscard]] SAABB ComputeBounds() const noexcept;

  [[nodiscard]] bool operator==(const SCapsule& _oRhs) const noexcept;
  [[nodiscard]] bool operator!=(const SCapsule& _oRhs) const noexcept;
};

using Capsule = SCapsule;

static_assert(sizeof(SCapsule) == 32, "SCapsule must be 32 bytes.");
static_assert(alignof(SCapsule) == 16, "SCapsule must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SCapsule>, "SCapsule must be trivially copyable.");
static_assert(std::is_standard_layout_v<SCapsule>, "SCapsule must have standard layout.");

// Non-virtual, trivially copyable tagged union wrapping any narrowphase primitive.
// Enables generic pair dispatch without inheritance, virtual calls, or heap allocation.
struct alignas(16) SCollisionPrimitive
{
  union UShapeData
  {
    SSphere m_oSphere;
    SAABB m_oAABB;
    SCapsule m_oCapsule;

    constexpr UShapeData() noexcept
      : m_oSphere()
    {
    }
  };

  UShapeData m_uData;
  EColliderType m_eType = EColliderType::Sphere;
  uint8_t m_auReserved[15] = {};

  constexpr SCollisionPrimitive() noexcept = default;

  [[nodiscard]] static constexpr SCollisionPrimitive FromSphere(const SSphere& _oSphere) noexcept
  {
    SCollisionPrimitive oPrimitive;
    oPrimitive.m_uData.m_oSphere = _oSphere;
    oPrimitive.m_eType = EColliderType::Sphere;
    return oPrimitive;
  }

  [[nodiscard]] static constexpr SCollisionPrimitive FromAABB(const SAABB& _oBox) noexcept
  {
    SCollisionPrimitive oPrimitive;
    oPrimitive.m_uData.m_oAABB = _oBox;
    oPrimitive.m_eType = EColliderType::AABB;
    return oPrimitive;
  }

  [[nodiscard]] static constexpr SCollisionPrimitive FromCapsule(const SCapsule& _oCapsule) noexcept
  {
    SCollisionPrimitive oPrimitive;
    oPrimitive.m_uData.m_oCapsule = _oCapsule;
    oPrimitive.m_eType = EColliderType::Capsule;
    return oPrimitive;
  }

  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] SAABB ComputeBounds() const noexcept;
};

using CollisionPrimitive = SCollisionPrimitive;

static_assert(sizeof(SCollisionPrimitive) == 48, "SCollisionPrimitive must be 48 bytes.");
static_assert(alignof(SCollisionPrimitive) == 16, "SCollisionPrimitive must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SCollisionPrimitive>,
              "SCollisionPrimitive must be trivially copyable.");
static_assert(std::is_standard_layout_v<SCollisionPrimitive>,
              "SCollisionPrimitive must have standard layout.");

// Uniform bounds/validity helpers for SAABB alongside SSphere and SCapsule.
[[nodiscard]] bool IsValidAABB(const SAABB& _oBox) noexcept;
[[nodiscard]] SAABB ComputeBounds(const SAABB& _oBox) noexcept;

} // namespace physics
