#include "ecs/Entity.h"

namespace ecs::detail
{

static_assert(!Entity::Invalid().IsValid(),
              "Invalid Entity handle must evaluate as invalid at compile time.");
static_assert(Entity::FromParts(0u, 1u).IsValid(),
              "Entity at slot 0 with generation 1 must be valid at compile time.");
static_assert(!DeferredEntity::Invalid().IsValid(),
              "Invalid DeferredEntity handle must evaluate as invalid at compile time.");
static_assert(DeferredEntity(0u).IsValid(),
              "DeferredEntity(0) must evaluate as valid at compile time.");

} // namespace ecs::detail

namespace std
{

size_t hash<ecs::DeferredEntity>::operator()(const ecs::DeferredEntity& _hDeferred) const noexcept
{
  return hash<uint32_t>{}(_hDeferred.TempIndex());
}

} // namespace std
