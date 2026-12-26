#pragma once

#include "editor/EditorContext.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"

#include <vector>

namespace editor
{

// Dear ImGui Scene Hierarchy panel displaying all live entities in an ecs::CRegistry
// respecting scene::Transform parent-child relationships, with selection, creation,
// renaming, reparenting (drag-and-drop), and deletion.
class CHierarchyPanel
{
public:
  CHierarchyPanel() = default;
  ~CHierarchyPanel() = default;

  // Draws the Hierarchy ImGui window (must be called inside an active ImGui frame).
  void Draw(
      ecs::CRegistry& _rRegistry,
      CEditorState& _rEditorState,
      const char* _szWindowTitle = "Hierarchy");

  [[nodiscard]] const std::vector<SHierarchyNode>& GetLastBuiltNodes() const noexcept
  {
    return m_vctNodes;
  }

private:
  std::vector<SHierarchyNode> m_vctNodes;
  char m_acSearchFilter[64]{};
  char m_acRenameBuffer[SEntityName::kMaxNameLength]{};
  ecs::Entity m_hRenamingEntity = ecs::Entity::Invalid();
  bool m_bFocusRenameInput = false;
};

} // namespace editor
