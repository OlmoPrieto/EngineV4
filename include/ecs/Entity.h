#pragma once

#include "core/containers/Handle.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <type_traits>

namespace ecs
{

// Tag type for strongly-typed 32-bit generational ECS entity handles.
struct EntityTag
{
};

// 32-bit generational entity identifier (20-bit slot index + 12-bit generation).
// Default-constructed Entity handles have generation 0 and are always invalid.
using Entity = core::containers::Handle<EntityTag>;

inline constexpr uint32_t kMaxEntities = core::containers::kMaxHandleSlots;
inline constexpr uint32_t kInvalidDeferredEntityIndex = 0xFFFFFFFFu;

static_assert(sizeof(Entity) == 4,
              "ecs::Entity must occupy exactly 4 bytes (20-bit index + 12-bit generation).");
static_assert(alignof(Entity) == 4,
              "ecs::Entity alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<Entity>,
              "ecs::Entity must be trivially copyable.");
static_assert(std::is_standard_layout_v<Entity>,
              "ecs::Entity must have standard layout.");

// Temporary placeholder handle representing an entity whose creation has been
// queued into a CCommandBuffer and has not yet been materialized via Flush().
struct DeferredEntity
{
  uint32_t m_uTempIndex = kInvalidDeferredEntityIndex;

  constexpr DeferredEntity() noexcept = default;
  explicit constexpr DeferredEntity(uint32_t _uTempIndex) noexcept;

  [[nodiscard]] static constexpr DeferredEntity Invalid() noexcept;

  [[nodiscard]] constexpr uint32_t TempIndex() const noexcept;
  [[nodiscard]] constexpr bool IsValid() const noexcept;

  [[nodiscard]] explicit constexpr operator bool() const noexcept;

  [[nodiscard]] constexpr bool operator==(const DeferredEntity& _hRhs) const noexcept;
  [[nodiscard]] constexpr bool operator!=(const DeferredEntity& _hRhs) const noexcept;
  [[nodiscard]] constexpr bool operator<(const DeferredEntity& _hRhs) const noexcept;
};

static_assert(sizeof(DeferredEntity) == 4,
              "ecs::DeferredEntity must occupy exactly 4 bytes.");
static_assert(alignof(DeferredEntity) == 4,
              "ecs::DeferredEntity alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<DeferredEntity>,
              "ecs::DeferredEntity must be trivially copyable.");
static_assert(std::is_standard_layout_v<DeferredEntity>,
              "ecs::DeferredEntity must have standard layout.");

} // namespace ecs

namespace std
{

template <>
struct hash<ecs::DeferredEntity>
{
  [[nodiscard]] size_t operator()(const ecs::DeferredEntity& _hDeferred) const noexcept;
};

} // namespace std

#include "ecs/Entity.inl"
