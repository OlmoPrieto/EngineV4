#pragma once

#include "core/math/Vec3.h"
#include "physics/CollisionShapes.h"
#include "physics/ContactManifold.h"

#include <type_traits>

namespace physics
{

// Result of closest-points computation between two line segments [A0, A1] and [B0, B1].
struct SSegmentClosestResult
{
  core::math::Vec3 m_v3PointOnA = core::math::Vec3::Zero();
  core::math::Vec3 m_v3PointOnB = core::math::Vec3::Zero();
  float m_fParamA = 0.0f; // Clamped parameter s in [0, 1] along segment A.
  float m_fParamB = 0.0f; // Clamped parameter t in [0, 1] along segment B.
  float m_fDistanceSquared = 0.0f;
};

static_assert(std::is_trivially_copyable_v<SSegmentClosestResult>,
              "SSegmentClosestResult must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSegmentClosestResult>,
              "SSegmentClosestResult must have standard layout.");

// Result of closest-points computation between a line segment [SegA, SegB] and an AABB.
struct SSegmentAABBClosestResult
{
  core::math::Vec3 m_v3PointOnSegment = core::math::Vec3::Zero();
  core::math::Vec3 m_v3PointOnAABB = core::math::Vec3::Zero();
  float m_fSegmentParam = 0.0f; // Clamped parameter t in [0, 1] along the segment.
  float m_fDistanceSquared = 0.0f;
};

static_assert(std::is_trivially_copyable_v<SSegmentAABBClosestResult>,
              "SSegmentAABBClosestResult must be trivially copyable.");
static_assert(std::is_standard_layout_v<SSegmentAABBClosestResult>,
              "SSegmentAABBClosestResult must have standard layout.");

// ============================================================================
// Reusable Closest-Point & Distance Primitives
// ============================================================================

// Clamps _v3Point component-wise onto [_oBox.m_v3Min, _oBox.m_v3Max].
[[nodiscard]] core::math::Vec3 ClosestPointOnAABB(
    const core::math::Vec3& _v3Point,
    const SAABB& _oBox) noexcept;

// Projects _v3Point onto the closed segment [_v3SegA, _v3SegB].
// Degenerate zero-length segments (LengthSquared <= kDegenerateAxisEpsilonSq) return _v3SegA
// with *_pfOutParam = 0.0f without division by zero.
[[nodiscard]] core::math::Vec3 ClosestPointOnSegment(
    const core::math::Vec3& _v3Point,
    const core::math::Vec3& _v3SegA,
    const core::math::Vec3& _v3SegB,
    float* _pfOutParam = nullptr) noexcept;

// Computes the closest pair of points between closed segments [_v3SegA0, _v3SegA1] and
// [_v3SegB0, _v3SegB1] (Ericson's robust clamped segment-segment algorithm).
// Handles zero-length segments, parallel segments, and collinear/overlapping segments
// deterministically without NaNs or divisions by zero.
[[nodiscard]] SSegmentClosestResult ClosestSegmentSegment(
    const core::math::Vec3& _v3SegA0,
    const core::math::Vec3& _v3SegA1,
    const core::math::Vec3& _v3SegB0,
    const core::math::Vec3& _v3SegB1) noexcept;

// Computes the closest pair of points between closed segment [_v3SegA, _v3SegB] and _oBox.
// Handles segments wholly inside _oBox (returning m_fDistanceSquared == 0.0f), segments parallel
// to AABB faces/edges, and zero-length degenerate segments without NaNs.
[[nodiscard]] SSegmentAABBClosestResult ClosestSegmentAABB(
    const core::math::Vec3& _v3SegA,
    const core::math::Vec3& _v3SegB,
    const SAABB& _oBox) noexcept;

[[nodiscard]] float DistanceSquaredPointAABB(
    const core::math::Vec3& _v3Point,
    const SAABB& _oBox) noexcept;

[[nodiscard]] float DistanceSquaredPointSegment(
    const core::math::Vec3& _v3Point,
    const core::math::Vec3& _v3SegA,
    const core::math::Vec3& _v3SegB) noexcept;

// ============================================================================
// Primitive Narrowphase Intersection Tests (6 Canonical Pairs + Reversed Helpers)
// ============================================================================
//
// Unified Contract for ALL Test* functions:
// 1. Return value & output clearing:
//    - Always clears _oOutManifold at entry.
//    - Returns false (with _oOutManifold.m_uPointCount == 0) if primitives do not touch or if
//      either primitive fails IsValid() (NaN/Inf, negative radius, inverted AABB).
//    - Returns true (with 1 <= _oOutManifold.m_uPointCount <= kMaxManifoldPoints) on overlap
//      or exact tangent/grazing contact.
// 2. Normal & penetration convention (A -> B):
//    - _oOutManifold.m_v3Normal is ALWAYS a unit vector pointing from A -> B.
//    - Separating B from A moves B by +(m_v3Normal * m_fPenetration) and A by -(m_v3Normal * m_fPenetration).
//    - m_fPenetration >= 0.0f always (> 0.0f on overlap, == 0.0f on exact tangent contact).
// 3. Tangent / grazing contact policy (inclusive boundary):
//    - Sphere/Capsule pairs use inclusive dist <= (rA + rB) (distSq <= (rA + rB)^2).
//    - AABB-AABB uses inclusive overlap on all 3 axes (minA <= maxB && maxA >= minB),
//      matching core::math::AABB::Intersects().
//    - On exact boundary touch, returns true with m_fPenetration == 0.0f and valid unit normal.
// 4. Degenerate & edge cases:
//    - Coincident centers (Sphere-Sphere, concentric AABBs with tied minimum penetration,
//      coincident Capsules) resolve deterministically along kDefaultSeparationNormal (+Y).
//    - Sphere center inside AABB: no division by zero; selects the AABB face with minimum
//      penetration distance and outputs unit normal pointing A -> B (continuous across the face).
//    - Zero-length capsules degrade cleanly to sphere tests without division by zero.
//    - Parallel/collinear capsules and face-parallel capsule-AABB contacts produce finite
//      unit normals and clamped contact points (up to 2 endpoints when overlap forms a segment).

[[nodiscard]] bool TestSphereSphere(
    const SSphere& _oSphereA,
    const SSphere& _oSphereB,
    SContactManifold& _oOutManifold) noexcept;

[[nodiscard]] bool TestSphereAABB(
    const SSphere& _oSphereA,
    const SAABB& _oBoxB,
    SContactManifold& _oOutManifold) noexcept;

[[nodiscard]] bool TestAABBAABB(
    const SAABB& _oBoxA,
    const SAABB& _oBoxB,
    SContactManifold& _oOutManifold) noexcept;

[[nodiscard]] bool TestCapsuleSphere(
    const SCapsule& _oCapsuleA,
    const SSphere& _oSphereB,
    SContactManifold& _oOutManifold) noexcept;

[[nodiscard]] bool TestCapsuleAABB(
    const SCapsule& _oCapsuleA,
    const SAABB& _oBoxB,
    SContactManifold& _oOutManifold) noexcept;

[[nodiscard]] bool TestCapsuleCapsule(
    const SCapsule& _oCapsuleA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _oOutManifold) noexcept;

// Symmetric reversed-order helpers preserving the A -> B normal convention (via Flip()).
[[nodiscard]] bool TestAABBSphere(
    const SAABB& _oBoxA,
    const SSphere& _oSphereB,
    SContactManifold& _oOutManifold) noexcept;

[[nodiscard]] bool TestSphereCapsule(
    const SSphere& _oSphereA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _oOutManifold) noexcept;

[[nodiscard]] bool TestAABBCapsule(
    const SAABB& _oBoxA,
    const SCapsule& _oCapsuleB,
    SContactManifold& _oOutManifold) noexcept;

// Non-virtual dispatch for any pair of SCollisionPrimitive (A -> B normal guaranteed).
[[nodiscard]] bool TestPrimitivePair(
    const SCollisionPrimitive& _oPrimitiveA,
    const SCollisionPrimitive& _oPrimitiveB,
    SContactManifold& _oOutManifold) noexcept;

} // namespace physics
