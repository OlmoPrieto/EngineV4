#pragma once

#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/MaterialEditorContext.h"

namespace editor
{

// Dear ImGui live ".mat" selector and PBR material editor panel with disk persistence (F2-03b).
class CMaterialEditorPanel
{
public:
  CMaterialEditorPanel() = default;
  ~CMaterialEditorPanel() = default;

  // Draws the Material Editor ImGui window (must be called inside an active ImGui frame).
  // Optional _pRegistry and _pEditorState enable direct assignment to the currently selected entity.
  void Draw(
      CMaterialEditorContext& _rMaterialContext,
      ecs::CRegistry* _pRegistry = nullptr,
      CEditorState* _pEditorState = nullptr,
      const char* _szWindowTitle = "Material Editor");

private:
  void DrawMaterialSelector(
      CMaterialEditorContext& _rMaterialContext,
      ecs::CRegistry* _pRegistry,
      CEditorState* _pEditorState);

  void DrawTextureSlotRow(
      CMaterialEditorContext& _rMaterialContext,
      scene::MaterialHandle _hMaterial,
      const char* _szLabel,
      EMaterialTextureSlotKind _eSlot,
      const assets::MaterialTextureSlot& _rSlot);
};

} // namespace editor
