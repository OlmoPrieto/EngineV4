#include "editor/TransformGizmo.h"

#include "imgui.h"
#include "ImGuizmo.h"

namespace editor
{

namespace
{

[[nodiscard]] ImGuizmo::OPERATION ToImGuizmoOperation(EGizmoOperation _eOperation) noexcept
{
  switch (_eOperation)
  {
    case EGizmoOperation::Translate:
      return ImGuizmo::TRANSLATE;
    case EGizmoOperation::Rotate:
      return ImGuizmo::ROTATE;
    case EGizmoOperation::Scale:
      return ImGuizmo::SCALE;
  }
  return ImGuizmo::TRANSLATE;
}

[[nodiscard]] ImGuizmo::MODE ToImGuizmoMode(EGizmoSpace _eSpace) noexcept
{
  return (_eSpace == EGizmoSpace::Local) ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
}

bool DrawToggleButton(const char* _szLabel, bool _bActive)
{
  if (_bActive)
  {
    const ImVec4 v4Active = ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive);
    ImGui::PushStyleColor(ImGuiCol_Button, v4Active);
  }
  const bool bClicked = ImGui::SmallButton(_szLabel);
  if (_bActive)
  {
    ImGui::PopStyleColor();
  }
  return bClicked;
}

} // namespace

void CTransformGizmo::BeginFrame() noexcept
{
  ImGuizmo::BeginFrame();
  m_bIsUsing = false;
  m_bIsOver = false;
}

void CTransformGizmo::DrawToolbar(CTransformGizmoState& _rState, bool _bAllowShortcuts)
{
  const ImGuiIO& rIo = ImGui::GetIO();
  if (_bAllowShortcuts && !rIo.WantTextInput && !ImGuizmo::IsUsing())
  {
    if (ImGui::IsKeyPressed(ImGuiKey_W, false))
    {
      _rState.SetOperation(EGizmoOperation::Translate);
    }
    else if (ImGui::IsKeyPressed(ImGuiKey_E, false))
    {
      _rState.SetOperation(EGizmoOperation::Rotate);
    }
    else if (ImGui::IsKeyPressed(ImGuiKey_R, false))
    {
      _rState.SetOperation(EGizmoOperation::Scale);
    }
  }

  ImGui::PushID("TransformGizmoToolbar");
  ImGui::Indent(4.0f);
  ImGui::Dummy(ImVec2(0.0f, 2.0f));

  if (DrawToggleButton("Translate [W]", _rState.GetOperation() == EGizmoOperation::Translate))
  {
    _rState.SetOperation(EGizmoOperation::Translate);
  }
  ImGui::SameLine();
  if (DrawToggleButton("Rotate [E]", _rState.GetOperation() == EGizmoOperation::Rotate))
  {
    _rState.SetOperation(EGizmoOperation::Rotate);
  }
  ImGui::SameLine();
  if (DrawToggleButton("Scale [R]", _rState.GetOperation() == EGizmoOperation::Scale))
  {
    _rState.SetOperation(EGizmoOperation::Scale);
  }

  ImGui::SameLine();
  ImGui::TextDisabled("|");
  ImGui::SameLine();

  const bool bIsScale = (_rState.GetOperation() == EGizmoOperation::Scale);
  ImGui::BeginDisabled(bIsScale);
  const EGizmoSpace eEffectiveSpace = _rState.GetEffectiveSpace();
  if (DrawToggleButton("Local", eEffectiveSpace == EGizmoSpace::Local))
  {
    _rState.SetSpace(EGizmoSpace::Local);
  }
  ImGui::SameLine();
  if (DrawToggleButton("World", eEffectiveSpace == EGizmoSpace::World))
  {
    _rState.SetSpace(EGizmoSpace::World);
  }
  ImGui::EndDisabled();

  ImGui::SameLine();
  ImGui::TextDisabled("|");
  ImGui::SameLine();

  bool bSnap = _rState.IsSnapEnabled();
  if (ImGui::Checkbox("Snap", &bSnap))
  {
    _rState.SetSnapEnabled(bSnap);
  }

  ImGui::Unindent(4.0f);
  ImGui::Separator();
  ImGui::PopID();
}

bool CTransformGizmo::ManipulateSelectedEntity(
    ecs::CRegistry& _rRegistry,
    const CEditorState& _rEditorState,
    const CTransformGizmoState& _rState,
    const core::math::Mat4& _m4View,
    const core::math::Mat4& _m4GizmoProjection,
    const SGizmoViewportRect& _oViewportRect)
{
  m_bIsUsing = false;
  m_bIsOver = false;

  if (!_rEditorState.HasSelection() ||
      _oViewportRect.m_fWidth < 1.0f ||
      _oViewportRect.m_fHeight < 1.0f)
  {
    return false;
  }

  const ecs::Entity hSelected = _rEditorState.GetSelectedEntity();
  core::math::Mat4 m4World = core::math::Mat4::Identity();
  if (!ComputeEntityWorldMatrix(_rRegistry, hSelected, m4World))
  {
    return false;
  }

  ImGuizmo::SetOrthographic(false);
  ImGuizmo::SetDrawlist();
  ImGuizmo::SetRect(
      _oViewportRect.m_fX,
      _oViewportRect.m_fY,
      _oViewportRect.m_fWidth,
      _oViewportRect.m_fHeight);

  float afSnap[3] = {0.0f, 0.0f, 0.0f};
  const float* pSnap = nullptr;
  if (_rState.IsSnapEnabled())
  {
    _rState.GetSnapValues(afSnap);
    pSnap = afSnap;
  }

  const ImGuizmo::OPERATION eOp = ToImGuizmoOperation(_rState.GetOperation());
  const ImGuizmo::MODE eMode = ToImGuizmoMode(_rState.GetEffectiveSpace());

  const bool bManipulated = ImGuizmo::Manipulate(
      _m4View.Data(),
      _m4GizmoProjection.Data(),
      eOp,
      eMode,
      m4World.Data(),
      nullptr,
      pSnap);

  m_bIsOver = ImGuizmo::IsOver();
  m_bIsUsing = ImGuizmo::IsUsing();

  if (bManipulated)
  {
    return ApplyManipulatedWorldMatrix(_rRegistry, hSelected, m4World);
  }

  return false;
}

} // namespace editor
