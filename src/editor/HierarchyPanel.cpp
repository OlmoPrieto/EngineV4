#include "editor/HierarchyPanel.h"

#include "scene/Transform.h"

#include "imgui.h"

#include <cctype>
#include <cstring>
#include <string>

namespace editor
{

namespace
{

constexpr const char* kHierarchyDragDropPayloadType = "ENGINEV4_ENTITY_HANDLE";

bool ContainsCaseInsensitive(const std::string& _rsHaystack, const char* _szNeedle) noexcept
{
  if (_szNeedle == nullptr || _szNeedle[0] == '\0')
  {
    return true;
  }

  const size_t uNeedleLen = std::strlen(_szNeedle);
  if (uNeedleLen > _rsHaystack.size())
  {
    return false;
  }

  for (size_t uStart = 0u; uStart + uNeedleLen <= _rsHaystack.size(); ++uStart)
  {
    bool bMatch = true;
    for (size_t uOffset = 0u; uOffset < uNeedleLen; ++uOffset)
    {
      const unsigned char uA = static_cast<unsigned char>(_rsHaystack[uStart + uOffset]);
      const unsigned char uB = static_cast<unsigned char>(_szNeedle[uOffset]);
      if (std::tolower(uA) != std::tolower(uB))
      {
        bMatch = false;
        break;
      }
    }
    if (bMatch)
    {
      return true;
    }
  }
  return false;
}

} // namespace

void CHierarchyPanel::Draw(
    ecs::CRegistry& _rRegistry,
    CEditorState& _rEditorState,
    const char* _szWindowTitle)
{
  _rEditorState.ValidateSelection(_rRegistry);

  if (m_hRenamingEntity.IsValid() && !_rRegistry.IsAlive(m_hRenamingEntity))
  {
    m_hRenamingEntity = ecs::Entity::Invalid();
  }

  if (!ImGui::Begin(_szWindowTitle != nullptr ? _szWindowTitle : "Hierarchy"))
  {
    ImGui::End();
    return;
  }

  const ecs::Entity hSelected = _rEditorState.GetSelectedEntity();

  // Top toolbar: Create root entity, Create child entity, Delete selected entity.
  if (ImGui::Button("+ Entity"))
  {
    const ecs::Entity hNew = CreateSceneEntity(_rRegistry);
    if (hNew.IsValid())
    {
      _rEditorState.SelectEntity(hNew);
    }
  }

  ImGui::SameLine();
  const bool bCanCreateChild = hSelected.IsValid() && _rRegistry.Has<scene::Transform>(hSelected);
  ImGui::BeginDisabled(!bCanCreateChild);
  if (ImGui::Button("+ Child"))
  {
    const ecs::Entity hChild = CreateSceneEntity(_rRegistry, nullptr, hSelected);
    if (hChild.IsValid())
    {
      _rEditorState.SelectEntity(hChild);
    }
  }
  ImGui::EndDisabled();

  ImGui::SameLine();
  ImGui::BeginDisabled(!hSelected.IsValid());
  if (ImGui::Button("Delete"))
  {
    DestroyEntityRecursive(_rRegistry, hSelected);
    _rEditorState.ClearSelection();
  }
  ImGui::EndDisabled();

  ImGui::SetNextItemWidth(-1.0f);
  ImGui::InputTextWithHint("##HierarchySearch", "Filter entities...", m_acSearchFilter, sizeof(m_acSearchFilter));
  ImGui::Separator();

  BuildHierarchyNodes(_rRegistry, m_vctNodes);

  const bool bFiltering = (m_acSearchFilter[0] != '\0');
  ecs::Entity hPendingDelete = ecs::Entity::Invalid();
  ecs::Entity hPendingCreateChildParent = ecs::Entity::Invalid();
  ecs::Entity hPendingDetach = ecs::Entity::Invalid();
  ecs::Entity hPendingReparentChild = ecs::Entity::Invalid();
  ecs::Entity hPendingReparentTarget = ecs::Entity::Invalid();

  // Track open tree pushes by depth so we pop cleanly when depth decreases.
  std::vector<uint16_t> vctOpenDepths;
  vctOpenDepths.reserve(16u);
  uint16_t uSkipSubtreeAboveDepth = 0xFFFFu;

  for (size_t uIdx = 0u; uIdx < m_vctNodes.size(); ++uIdx)
  {
    const SHierarchyNode& rNode = m_vctNodes[uIdx];

    if (!bFiltering)
    {
      if (uSkipSubtreeAboveDepth != 0xFFFFu)
      {
        if (rNode.m_uDepth > uSkipSubtreeAboveDepth)
        {
          continue;
        }
        uSkipSubtreeAboveDepth = 0xFFFFu;
      }

      while (!vctOpenDepths.empty() && vctOpenDepths.back() >= rNode.m_uDepth)
      {
        ImGui::TreePop();
        vctOpenDepths.pop_back();
      }
    }

    const std::string sLabel = FormatEntityLabel(_rRegistry, rNode.m_hEntity);
    if (bFiltering && !ContainsCaseInsensitive(sLabel, m_acSearchFilter))
    {
      continue;
    }

    ImGui::PushID(static_cast<int>(rNode.m_hEntity.Raw()));

    if (m_hRenamingEntity == rNode.m_hEntity)
    {
      if (m_bFocusRenameInput)
      {
        ImGui::SetKeyboardFocusHere();
        m_bFocusRenameInput = false;
      }
      ImGui::SetNextItemWidth(-1.0f);
      const bool bSubmitted = ImGui::InputText(
          "##InlineRename",
          m_acRenameBuffer,
          sizeof(m_acRenameBuffer),
          ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
      if (bSubmitted || (!ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))
      {
        RenameEntity(_rRegistry, rNode.m_hEntity, m_acRenameBuffer);
        m_hRenamingEntity = ecs::Entity::Invalid();
      }
      else if (ImGui::IsKeyPressed(ImGuiKey_Escape))
      {
        m_hRenamingEntity = ecs::Entity::Invalid();
      }

      ImGui::PopID();
      continue;
    }

    ImGuiTreeNodeFlags uFlags =
        ImGuiTreeNodeFlags_OpenOnArrow |
        ImGuiTreeNodeFlags_OpenOnDoubleClick |
        ImGuiTreeNodeFlags_SpanAvailWidth |
        ImGuiTreeNodeFlags_DefaultOpen;

    const bool bIsLeaf = bFiltering || !rNode.m_bHasChildren;
    if (bIsLeaf)
    {
      uFlags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (rNode.m_hEntity == _rEditorState.GetSelectedEntity())
    {
      uFlags |= ImGuiTreeNodeFlags_Selected;
    }

    const bool bNodeOpen = ImGui::TreeNodeEx(sLabel.c_str(), uFlags);

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen())
    {
      _rEditorState.SelectEntity(rNode.m_hEntity);
    }

    // Drag source for reparenting transforms.
    if (rNode.m_bHasTransform && ImGui::BeginDragDropSource())
    {
      const uint32_t uRawHandle = rNode.m_hEntity.Raw();
      ImGui::SetDragDropPayload(kHierarchyDragDropPayloadType, &uRawHandle, sizeof(uRawHandle));
      ImGui::TextUnformatted(sLabel.c_str());
      ImGui::EndDragDropSource();
    }

    // Drop target to parent dragged entity under this entity.
    if (rNode.m_bHasTransform && ImGui::BeginDragDropTarget())
    {
      if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload(kHierarchyDragDropPayloadType))
      {
        if (pPayload->DataSize == static_cast<int>(sizeof(uint32_t)))
        {
          uint32_t uRawDragged = 0u;
          std::memcpy(&uRawDragged, pPayload->Data, sizeof(uRawDragged));
          hPendingReparentChild = ecs::Entity::FromRaw(uRawDragged);
          hPendingReparentTarget = rNode.m_hEntity;
        }
      }
      ImGui::EndDragDropTarget();
    }

    // Per-entity context menu.
    if (ImGui::BeginPopupContextItem("##EntityContextMenu"))
    {
      _rEditorState.SelectEntity(rNode.m_hEntity);

      if (rNode.m_bHasTransform && ImGui::MenuItem("Create Child"))
      {
        hPendingCreateChildParent = rNode.m_hEntity;
      }
      if (ImGui::MenuItem("Rename"))
      {
        m_hRenamingEntity = rNode.m_hEntity;
        SEntityName oTmp{};
        oTmp.SetName(sLabel.c_str());
        std::memcpy(m_acRenameBuffer, oTmp.m_acName, sizeof(m_acRenameBuffer));
        m_bFocusRenameInput = true;
      }
      if (rNode.m_hParent.IsValid() && ImGui::MenuItem("Detach from Parent"))
      {
        hPendingDetach = rNode.m_hEntity;
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Delete"))
      {
        hPendingDelete = rNode.m_hEntity;
      }
      ImGui::EndPopup();
    }

    if (!bIsLeaf)
    {
      if (bNodeOpen)
      {
        vctOpenDepths.push_back(rNode.m_uDepth);
      }
      else
      {
        uSkipSubtreeAboveDepth = rNode.m_uDepth;
      }
    }

    ImGui::PopID();
  }

  while (!vctOpenDepths.empty())
  {
    ImGui::TreePop();
    vctOpenDepths.pop_back();
  }

  // Empty area drop target to detach a dragged entity back to root level.
  const ImVec2 v2Remaining = ImGui::GetContentRegionAvail();
  if (v2Remaining.x > 1.0f && v2Remaining.y > 1.0f)
  {
    ImGui::Dummy(v2Remaining);
    if (ImGui::BeginDragDropTarget())
    {
      if (const ImGuiPayload* pPayload = ImGui::AcceptDragDropPayload(kHierarchyDragDropPayloadType))
      {
        if (pPayload->DataSize == static_cast<int>(sizeof(uint32_t)))
        {
          uint32_t uRawDragged = 0u;
          std::memcpy(&uRawDragged, pPayload->Data, sizeof(uRawDragged));
          hPendingDetach = ecs::Entity::FromRaw(uRawDragged);
        }
      }
      ImGui::EndDragDropTarget();
    }
    if (ImGui::BeginPopupContextItem("##HierarchyEmptyMenu"))
    {
      if (ImGui::MenuItem("Create Entity"))
      {
        const ecs::Entity hNew = CreateSceneEntity(_rRegistry);
        if (hNew.IsValid())
        {
          _rEditorState.SelectEntity(hNew);
        }
      }
      ImGui::EndPopup();
    }
  }

  // Apply deferred structural mutations outside the node traversal loop.
  if (hPendingCreateChildParent.IsValid())
  {
    const ecs::Entity hChild = CreateSceneEntity(_rRegistry, nullptr, hPendingCreateChildParent);
    if (hChild.IsValid())
    {
      _rEditorState.SelectEntity(hChild);
    }
  }
  if (hPendingDetach.IsValid())
  {
    scene::CTransformHierarchy::DetachFromParent(_rRegistry, hPendingDetach, false);
  }
  if (hPendingReparentChild.IsValid() && hPendingReparentTarget.IsValid())
  {
    scene::CTransformHierarchy::SetParent(_rRegistry, hPendingReparentChild, hPendingReparentTarget, false);
  }
  if (hPendingDelete.IsValid())
  {
    DestroyEntityRecursive(_rRegistry, hPendingDelete);
    _rEditorState.ValidateSelection(_rRegistry);
  }

  ImGui::End();
}

} // namespace editor
