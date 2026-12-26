#pragma once

#include "editor/EditorContext.h"
#include "ecs/Registry.h"

namespace editor
{

class CMaterialEditorContext;

// Dear ImGui automatic reflection-driven Inspector panel.
// Inspects and edits all registered ECS components attached to the currently selected entity
// using ecs::ComponentDescriptor and ecs::FieldDescriptor metadata (no RTTI, no exceptions).
class CInspectorPanel
{
public:
  CInspectorPanel() = default;
  ~CInspectorPanel() = default;

  // Draws the Inspector ImGui window (must be called inside an active ImGui frame).
  // When _pMaterialContext is non-null, scene::MeshRenderer::m_hMaterial renders a live ".mat" selector.
  void Draw(
      ecs::CRegistry& _rRegistry,
      CEditorState& _rEditorState,
      const char* _szWindowTitle = "Inspector",
      CMaterialEditorContext* _pMaterialContext = nullptr);

private:
  bool DrawFieldWidget(
      ecs::CRegistry& _rRegistry,
      CEditorState& _rEditorState,
      const ecs::ComponentDescriptor& _rCompDesc,
      const ecs::FieldDescriptor& _rField,
      void* _pComponentData,
      CMaterialEditorContext* _pMaterialContext);

  void DrawAddComponentSection(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity);
};

} // namespace editor
