#pragma once

#include "ecs/Entity.h"
#include "ecs/Registry.h"

#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace editor
{

// POD fixed-capacity entity display name component (zero heap allocations, standard layout for ECS_FIELD).
struct SEntityName
{
  static constexpr uint32_t kMaxNameLength = 64u;

  char m_acName[kMaxNameLength]{};

  void SetName(const char* _szName) noexcept;
  [[nodiscard]] const char* GetName() const noexcept;
  [[nodiscard]] bool IsEmpty() const noexcept;
};

static_assert(sizeof(SEntityName) == 64,
              "editor::SEntityName must occupy 64 bytes (1 cache line).");
static_assert(std::is_trivially_copyable_v<SEntityName>,
              "editor::SEntityName must be trivially copyable.");
static_assert(std::is_standard_layout_v<SEntityName>,
              "editor::SEntityName must have standard layout for offsetof reflection.");

// Registers editor-specific ECS components (such as SEntityName) with RTTI-free reflection metadata.
void RegisterEditorComponents(ecs::CRegistry& _rRegistry);

// Shared editor selection state consumed by Hierarchy, Inspector, Viewport, and future Gizmo/Picking systems.
class CEditorState
{
public:
  CEditorState() noexcept = default;

  void SelectEntity(ecs::Entity _hEntity) noexcept;
  void ClearSelection() noexcept;
  [[nodiscard]] ecs::Entity GetSelectedEntity() const noexcept;
  [[nodiscard]] bool HasSelection() const noexcept;

  // Clears the current selection if it refers to a dead or stale entity in _rRegistry.
  // Returns true if a valid live entity remains selected.
  bool ValidateSelection(const ecs::CRegistry& _rRegistry) noexcept;

private:
  ecs::Entity m_hSelectedEntity = ecs::Entity::Invalid();
};

// Flattened DFS node representing one live entity in the scene hierarchy tree.
struct SHierarchyNode
{
  ecs::Entity m_hEntity = ecs::Entity::Invalid();
  ecs::Entity m_hParent = ecs::Entity::Invalid();
  uint16_t m_uDepth = 0u;
  bool m_bHasChildren = false;
  bool m_bHasTransform = false;
};

// Builds a deterministic, cycle-safe, DFS-ordered list of all live entities in _rRegistry.
// Respects scene::Transform parent-child links while also including entities without a Transform at depth 0.
void BuildHierarchyNodes(const ecs::CRegistry& _rRegistry, std::vector<SHierarchyNode>& _rOutNodes);

// Returns the entity's SEntityName if present and non-empty, or a deterministic fallback ("Entity #<slot>").
[[nodiscard]] std::string FormatEntityLabel(const ecs::CRegistry& _rRegistry, ecs::Entity _hEntity);

// Creates a new entity with scene::Transform and SEntityName, optionally parented under _hParent.
[[nodiscard]] ecs::Entity CreateSceneEntity(
    ecs::CRegistry& _rRegistry,
    const char* _szName = nullptr,
    ecs::Entity _hParent = ecs::Entity::Invalid());

// Assigns or updates SEntityName on a live entity. Returns false if _hEntity is not alive.
bool RenameEntity(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity, const char* _szNewName);

// Destroys _hEntity and all of its live scene::Transform descendants safely (iterative, cycle-safe).
bool DestroyEntityRecursive(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity);

} // namespace editor
