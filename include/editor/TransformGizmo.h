#pragma once

#include "core/math/Mat4.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/TransformGizmoContext.h"

namespace editor
{

struct SGizmoViewportRect
{
  float m_fX = 0.0f;
  float m_fY = 0.0f;
  float m_fWidth = 0.0f;
  float m_fHeight = 0.0f;
};

// Dear ImGui + ImGuizmo viewport transform manipulator (F2-03c).
class CTransformGizmo
{
public:
  CTransformGizmo() noexcept = default;
  ~CTransformGizmo() noexcept = default;

  // Must be called once per ImGui frame right after ImGui::NewFrame().
  void BeginFrame() noexcept;

  // Draws the gizmo operation/space/snap toolbar inside the active ImGui window
  // and handles W/E/R hotkeys when shortcuts are allowed and ImGui is not capturing text input.
  void DrawToolbar(CTransformGizmoState& _rState, bool _bAllowShortcuts = true);

  // Renders and updates the ImGuizmo manipulator over the given viewport rect for the selected entity.
  // Returns true if the selected entity's scene::Transform was modified during this frame.
  bool ManipulateSelectedEntity(
      ecs::CRegistry& _rRegistry,
      const CEditorState& _rEditorState,
      const CTransformGizmoState& _rState,
      const core::math::Mat4& _m4View,
      const core::math::Mat4& _m4GizmoProjection,
      const SGizmoViewportRect& _oViewportRect);

  [[nodiscard]] bool IsUsing() const noexcept
  {
    return m_bIsUsing;
  }

  [[nodiscard]] bool IsOver() const noexcept
  {
    return m_bIsOver;
  }

private:
  bool m_bIsUsing = false;
  bool m_bIsOver = false;
};

} // namespace editor
