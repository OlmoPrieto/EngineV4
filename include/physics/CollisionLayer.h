#pragma once

#include <cstdint>
#include <type_traits>

namespace physics
{

// 32-bit bitmask representing collision layers.
using CollisionMask = uint32_t;

inline constexpr CollisionMask kCollisionMaskNone = 0u;
inline constexpr CollisionMask kCollisionMaskAll = 0xFFFFFFFFu;

// Predefined engine collision layer bits (32 independent layers total).
// Bits 8..31 are reserved for game/application-defined layers.
enum class ECollisionLayer : uint32_t
{
  None       = 0u,
  Default    = 1u << 0u,
  Static     = 1u << 1u,
  Dynamic    = 1u << 2u,
  Character  = 1u << 3u,
  Trigger    = 1u << 4u,
  Debris     = 1u << 5u,
  Projectile = 1u << 6u,
  Terrain    = 1u << 7u,

  User0      = 1u << 8u,
  User1      = 1u << 9u,
  User2      = 1u << 10u,
  User3      = 1u << 11u,

  All        = kCollisionMaskAll
};

using CollisionLayer = ECollisionLayer;

[[nodiscard]] constexpr CollisionMask ToMask(ECollisionLayer _eLayer) noexcept
{
  return static_cast<CollisionMask>(_eLayer);
}

[[nodiscard]] constexpr CollisionMask operator|(ECollisionLayer _eLhs, ECollisionLayer _eRhs) noexcept
{
  return ToMask(_eLhs) | ToMask(_eRhs);
}

[[nodiscard]] constexpr CollisionMask operator|(CollisionMask _uLhs, ECollisionLayer _eRhs) noexcept
{
  return _uLhs | ToMask(_eRhs);
}

[[nodiscard]] constexpr CollisionMask operator|(ECollisionLayer _eLhs, CollisionMask _uRhs) noexcept
{
  return ToMask(_eLhs) | _uRhs;
}

[[nodiscard]] constexpr CollisionMask operator&(ECollisionLayer _eLhs, ECollisionLayer _eRhs) noexcept
{
  return ToMask(_eLhs) & ToMask(_eRhs);
}

[[nodiscard]] constexpr CollisionMask operator&(CollisionMask _uLhs, ECollisionLayer _eRhs) noexcept
{
  return _uLhs & ToMask(_eRhs);
}

[[nodiscard]] constexpr CollisionMask operator&(ECollisionLayer _eLhs, CollisionMask _uRhs) noexcept
{
  return ToMask(_eLhs) & _uRhs;
}

[[nodiscard]] constexpr CollisionMask operator~(ECollisionLayer _eLayer) noexcept
{
  return ~ToMask(_eLayer);
}

// Pair of 32-bit bitmasks controlling broadphase and query filtering.
// Two bodies/proxies are compatible iff both accept each other's category bits:
//   (a.m_uCategoryBits & b.m_uMaskBits) != 0 && (b.m_uCategoryBits & a.m_uMaskBits) != 0
struct CollisionFilter
{
  CollisionMask m_uCategoryBits = ToMask(ECollisionLayer::Default);
  CollisionMask m_uMaskBits = kCollisionMaskAll;

  constexpr CollisionFilter() noexcept = default;

  constexpr CollisionFilter(CollisionMask _uCategoryBits, CollisionMask _uMaskBits) noexcept
    : m_uCategoryBits(_uCategoryBits)
    , m_uMaskBits(_uMaskBits)
  {
  }

  constexpr CollisionFilter(
      ECollisionLayer _eCategory,
      CollisionMask _uMaskBits = kCollisionMaskAll) noexcept
    : m_uCategoryBits(ToMask(_eCategory))
    , m_uMaskBits(_uMaskBits)
  {
  }

  [[nodiscard]] static constexpr CollisionFilter Default() noexcept
  {
    return CollisionFilter(ToMask(ECollisionLayer::Default), kCollisionMaskAll);
  }

  [[nodiscard]] static constexpr CollisionFilter All() noexcept
  {
    return CollisionFilter(kCollisionMaskAll, kCollisionMaskAll);
  }

  [[nodiscard]] static constexpr CollisionFilter None() noexcept
  {
    return CollisionFilter(kCollisionMaskNone, kCollisionMaskNone);
  }

  [[nodiscard]] static constexpr CollisionFilter FromLayer(
      ECollisionLayer _eCategory,
      CollisionMask _uMaskBits = kCollisionMaskAll) noexcept
  {
    return CollisionFilter(ToMask(_eCategory), _uMaskBits);
  }

  // Symmetrical compatibility test between two filters.
  [[nodiscard]] constexpr bool Matches(const CollisionFilter& _oOther) const noexcept
  {
    return ((m_uCategoryBits & _oOther.m_uMaskBits) != 0u) &&
           ((_oOther.m_uCategoryBits & m_uMaskBits) != 0u);
  }

  // One-way query mask test (e.g. raycasts/sweeps specifying target layers).
  [[nodiscard]] constexpr bool MatchesMask(CollisionMask _uQueryMask) const noexcept
  {
    return (m_uCategoryBits & _uQueryMask) != 0u;
  }

  // Conservative union of two filters used by internal BVH nodes to prune subtrees
  // without false negatives.
  [[nodiscard]] static constexpr CollisionFilter Union(
      const CollisionFilter& _oLhs,
      const CollisionFilter& _oRhs) noexcept
  {
    return CollisionFilter(
        _oLhs.m_uCategoryBits | _oRhs.m_uCategoryBits,
        _oLhs.m_uMaskBits | _oRhs.m_uMaskBits);
  }

  [[nodiscard]] constexpr bool operator==(const CollisionFilter& _oRhs) const noexcept
  {
    return (m_uCategoryBits == _oRhs.m_uCategoryBits) &&
           (m_uMaskBits == _oRhs.m_uMaskBits);
  }

  [[nodiscard]] constexpr bool operator!=(const CollisionFilter& _oRhs) const noexcept
  {
    return !(*this == _oRhs);
  }
};

static_assert(sizeof(CollisionFilter) == 8, "CollisionFilter must be 8 bytes.");
static_assert(alignof(CollisionFilter) == 4, "CollisionFilter alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<CollisionFilter>,
              "CollisionFilter must be trivially copyable.");
static_assert(std::is_standard_layout_v<CollisionFilter>,
              "CollisionFilter must have standard layout.");

// Symmetrical broadphase/narrowphase compatibility helper.
[[nodiscard]] constexpr bool ShouldCollide(
    const CollisionFilter& _oLhs,
    const CollisionFilter& _oRhs) noexcept
{
  return _oLhs.Matches(_oRhs);
}

} // namespace physics
