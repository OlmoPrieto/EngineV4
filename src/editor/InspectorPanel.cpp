#include "editor/InspectorPanel.h"

#include "core/math/MathCommon.h"
#include "editor/MaterialEditorContext.h"
#include "editor/ReflectionInspector.h"
#include "scene/SceneComponents.h"

#include "imgui.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace editor
{

namespace
{

constexpr float kRadToDeg = 180.0f / core::math::kPi;
constexpr float kDegToRad = core::math::kPi / 180.0f;

} // namespace

void CInspectorPanel::Draw(
    ecs::CRegistry& _rRegistry,
    CEditorState& _rEditorState,
    const char* _szWindowTitle,
    CMaterialEditorContext* _pMaterialContext)
{
  if (!ImGui::Begin(_szWindowTitle != nullptr ? _szWindowTitle : "Inspector"))
  {
    ImGui::End();
    return;
  }

  if (!_rEditorState.ValidateSelection(_rRegistry))
  {
    ImGui::TextDisabled("No entity selected.");
    ImGui::End();
    return;
  }

  const ecs::Entity hSelected = _rEditorState.GetSelectedEntity();

  // Entity header: ID + inline editable display name.
  ImGui::TextDisabled("Entity #%u (gen %u)", hSelected.Index(), hSelected.Generation());

  char acNameBuf[SEntityName::kMaxNameLength]{};
  const std::string sCurrentLabel = FormatEntityLabel(_rRegistry, hSelected);
  {
    SEntityName oTmp{};
    oTmp.SetName(sCurrentLabel.c_str());
    std::memcpy(acNameBuf, oTmp.m_acName, sizeof(acNameBuf));
  }

  ImGui::SetNextItemWidth(-1.0f);
  if (ImGui::InputText("##EntityHeaderName", acNameBuf, sizeof(acNameBuf)))
  {
    RenameEntity(_rRegistry, hSelected, acNameBuf);
  }

  ImGui::Separator();

  // Automatic reflection loop over all registered components in the registry.
  const std::vector<ecs::ComponentDescriptor>& vctDescriptors = _rRegistry.GetRegisteredComponents();
  ecs::ComponentTypeId uPendingRemoveTypeId = ecs::kInvalidComponentTypeId;

  for (const ecs::ComponentDescriptor& rDesc : vctDescriptors)
  {
    if (!_rRegistry.HasById(hSelected, rDesc.m_uTypeId))
    {
      continue;
    }

    // SEntityName is already editable in the header above; skip duplicating it unless needed.
    if (rDesc.m_uTypeId == ecs::ComponentType<SEntityName>::Id())
    {
      continue;
    }

    void* pRawComponent = _rRegistry.TryGetRawById(hSelected, rDesc.m_uTypeId);
    if (pRawComponent == nullptr)
    {
      continue;
    }

    const char* szCompName = (rDesc.m_szName != nullptr && rDesc.m_szName[0] != '\0')
                                 ? rDesc.m_szName
                                 : "<Unnamed Component>";

    ImGui::PushID(static_cast<int>(rDesc.m_uTypeId));

    const bool bHeaderOpen = ImGui::CollapsingHeader(szCompName, ImGuiTreeNodeFlags_DefaultOpen);

    if (ImGui::BeginPopupContextItem("##ComponentContext"))
    {
      if (ImGui::MenuItem("Remove Component"))
      {
        uPendingRemoveTypeId = rDesc.m_uTypeId;
      }
      ImGui::EndPopup();
    }

    if (bHeaderOpen)
    {
      if (rDesc.m_vctFields.empty())
      {
        ImGui::TextDisabled("(No reflected fields)");
      }
      else
      {
        bool bComponentModified = false;
        for (size_t uFieldIdx = 0u; uFieldIdx < rDesc.m_vctFields.size(); ++uFieldIdx)
        {
          ImGui::PushID(static_cast<int>(uFieldIdx));
          if (DrawFieldWidget(
                  _rRegistry,
                  _rEditorState,
                  rDesc,
                  rDesc.m_vctFields[uFieldIdx],
                  pRawComponent,
                  _pMaterialContext))
          {
            bComponentModified = true;
          }
          ImGui::PopID();
        }

        if (bComponentModified)
        {
          reflection::OnComponentEdited(_rRegistry, hSelected, rDesc.m_uTypeId);
        }
      }
    }

    ImGui::PopID();
  }

  if (uPendingRemoveTypeId != ecs::kInvalidComponentTypeId)
  {
    _rRegistry.RemoveById(hSelected, uPendingRemoveTypeId);
  }

  ImGui::Separator();
  DrawAddComponentSection(_rRegistry, hSelected);

  ImGui::End();
}

bool CInspectorPanel::DrawFieldWidget(
    ecs::CRegistry& _rRegistry,
    CEditorState& _rEditorState,
    const ecs::ComponentDescriptor& _rCompDesc,
    const ecs::FieldDescriptor& _rField,
    void* _pComponentData,
    CMaterialEditorContext* _pMaterialContext)
{
  const std::string sLabel = reflection::FormatFieldLabel(_rField.m_szName);
  const uint32_t uCompSize = _rCompDesc.m_uSize;

  switch (_rField.m_eType)
  {
  case ecs::EFieldType::Bool:
  {
    bool bValue = false;
    if (!reflection::TryReadFieldBool(_pComponentData, uCompSize, _rField, bValue))
    {
      break;
    }
    if (ImGui::Checkbox(sLabel.c_str(), &bValue))
    {
      return reflection::TryWriteFieldBool(_pComponentData, uCompSize, _rField, bValue);
    }
    return false;
  }

  case ecs::EFieldType::Int32:
  {
    int32_t iValue = 0;
    if (!reflection::TryReadFieldInt32(_pComponentData, uCompSize, _rField, iValue))
    {
      break;
    }
    if (ImGui::DragInt(sLabel.c_str(), &iValue))
    {
      return reflection::TryWriteFieldInt32(_pComponentData, uCompSize, _rField, iValue);
    }
    return false;
  }

  case ecs::EFieldType::UInt32:
  {
    uint32_t uValue = 0u;
    if (!reflection::TryReadFieldUInt32(_pComponentData, uCompSize, _rField, uValue))
    {
      break;
    }
    if (ImGui::DragScalar(sLabel.c_str(), ImGuiDataType_U32, &uValue, 1.0f))
    {
      return reflection::TryWriteFieldUInt32(_pComponentData, uCompSize, _rField, uValue);
    }
    return false;
  }

  case ecs::EFieldType::Float:
  {
    float fValue = 0.0f;
    if (!reflection::TryReadFieldFloat(_pComponentData, uCompSize, _rField, fValue))
    {
      break;
    }
    if (ImGui::DragFloat(sLabel.c_str(), &fValue, 0.05f))
    {
      return reflection::TryWriteFieldFloat(_pComponentData, uCompSize, _rField, fValue);
    }
    return false;
  }

  case ecs::EFieldType::Vec2:
  {
    core::math::Vec2 v2Value{};
    if (!reflection::TryReadFieldVec2(_pComponentData, uCompSize, _rField, v2Value))
    {
      break;
    }
    float afValues[2] = { v2Value.m_fX, v2Value.m_fY };
    if (ImGui::DragFloat2(sLabel.c_str(), afValues, 0.05f))
    {
      return reflection::TryWriteFieldVec2(
          _pComponentData, uCompSize, _rField, core::math::Vec2(afValues[0], afValues[1]));
    }
    return false;
  }

  case ecs::EFieldType::Vec3:
  {
    core::math::Vec3 v3Value{};
    if (!reflection::TryReadFieldVec3(_pComponentData, uCompSize, _rField, v3Value))
    {
      break;
    }
    float afValues[3] = { v3Value.m_fX, v3Value.m_fY, v3Value.m_fZ };
    if (ImGui::DragFloat3(sLabel.c_str(), afValues, 0.05f))
    {
      return reflection::TryWriteFieldVec3(
          _pComponentData, uCompSize, _rField, core::math::Vec3(afValues[0], afValues[1], afValues[2]));
    }
    return false;
  }

  case ecs::EFieldType::Vec4:
  {
    core::math::Vec4 v4Value{};
    if (!reflection::TryReadFieldVec4(_pComponentData, uCompSize, _rField, v4Value))
    {
      break;
    }
    float afValues[4] = { v4Value.m_fX, v4Value.m_fY, v4Value.m_fZ, v4Value.m_fW };
    if (ImGui::DragFloat4(sLabel.c_str(), afValues, 0.05f))
    {
      return reflection::TryWriteFieldVec4(
          _pComponentData,
          uCompSize,
          _rField,
          core::math::Vec4(afValues[0], afValues[1], afValues[2], afValues[3]));
    }
    return false;
  }

  case ecs::EFieldType::Quat:
  {
    core::math::Quat qValue{};
    if (!reflection::TryReadFieldQuat(_pComponentData, uCompSize, _rField, qValue))
    {
      break;
    }
    const core::math::Vec3 v3EulerRad = qValue.ToEulerXYZ();
    float afEulerDeg[3] = {
        v3EulerRad.m_fX * kRadToDeg,
        v3EulerRad.m_fY * kRadToDeg,
        v3EulerRad.m_fZ * kRadToDeg
    };
    const bool bEdited = ImGui::DragFloat3(sLabel.c_str(), afEulerDeg, 0.5f, -360.0f, 360.0f, "%.1f deg");
    if (ImGui::IsItemHovered())
    {
      ImGui::SetTooltip("Quat (x=%.3f, y=%.3f, z=%.3f, w=%.3f)",
                        static_cast<double>(qValue.m_fX),
                        static_cast<double>(qValue.m_fY),
                        static_cast<double>(qValue.m_fZ),
                        static_cast<double>(qValue.m_fW));
    }
    if (bEdited)
    {
      const core::math::Quat qNew = core::math::Quat::FromEulerXYZ(
          core::math::Vec3(afEulerDeg[0] * kDegToRad, afEulerDeg[1] * kDegToRad, afEulerDeg[2] * kDegToRad));
      return reflection::TryWriteFieldQuat(_pComponentData, uCompSize, _rField, qNew);
    }
    return false;
  }

  case ecs::EFieldType::FixedString:
  case ecs::EFieldType::String:
  {
    std::string sValue;
    if (!reflection::TryReadFieldString(_pComponentData, uCompSize, _rField, sValue))
    {
      break;
    }
    char acBuf[256]{};
    const size_t uMaxCopy = (sValue.size() < sizeof(acBuf) - 1u) ? sValue.size() : (sizeof(acBuf) - 1u);
    if (uMaxCopy > 0u)
    {
      std::memcpy(acBuf, sValue.data(), uMaxCopy);
    }
    acBuf[uMaxCopy] = '\0';
    if (ImGui::InputText(sLabel.c_str(), acBuf, sizeof(acBuf)))
    {
      return reflection::TryWriteFieldString(_pComponentData, uCompSize, _rField, acBuf);
    }
    return false;
  }

  case ecs::EFieldType::Entity:
  {
    ecs::Entity hTarget = ecs::Entity::Invalid();
    if (!reflection::TryReadFieldEntity(_pComponentData, uCompSize, _rField, hTarget))
    {
      break;
    }
    const std::string sFormatted = reflection::FormatFieldValue(_pComponentData, uCompSize, _rField, &_rRegistry);
    ImGui::Text("%s: %s", sLabel.c_str(), sFormatted.c_str());
    if (hTarget.IsValid() && _rRegistry.IsAlive(hTarget))
    {
      ImGui::SameLine();
      if (ImGui::SmallButton("Select"))
      {
        _rEditorState.SelectEntity(hTarget);
      }
    }
    return false;
  }

  case ecs::EFieldType::Mat4:
  {
    core::math::Mat4 m4Val{};
    if (!reflection::TryReadFieldMat4(_pComponentData, uCompSize, _rField, m4Val))
    {
      break;
    }
    if (ImGui::TreeNode(sLabel.c_str()))
    {
      for (uint32_t uRow = 0u; uRow < 4u; ++uRow)
      {
        const core::math::Vec4 v4Row = m4Val.Row(uRow);
        ImGui::TextDisabled("[%6.2f, %6.2f, %6.2f, %6.2f]",
                            static_cast<double>(v4Row.m_fX),
                            static_cast<double>(v4Row.m_fY),
                            static_cast<double>(v4Row.m_fZ),
                            static_cast<double>(v4Row.m_fW));
      }
      ImGui::TreePop();
    }
    return false;
  }

  case ecs::EFieldType::Handle32:
  {
    if (_pMaterialContext != nullptr &&
        _rCompDesc.m_uTypeId == ecs::ComponentType<scene::MeshRenderer>::Id() &&
        _rField.m_szName != nullptr &&
        std::strcmp(_rField.m_szName, "m_hMaterial") == 0 &&
        _rField.m_uSize == sizeof(scene::MaterialHandle))
    {
      void* pFieldPtr = reflection::GetFieldPtr(_pComponentData, uCompSize, _rField);
      if (pFieldPtr != nullptr)
      {
        scene::MaterialHandle hCurrent = scene::MaterialHandle::Invalid();
        std::memcpy(&hCurrent, pFieldPtr, sizeof(scene::MaterialHandle));

        const std::string sPreview = _pMaterialContext->FormatMaterialLabel(hCurrent);
        bool bChanged = false;

        if (ImGui::BeginCombo(sLabel.c_str(), sPreview.c_str()))
        {
          if (ImGui::Selectable("<None>", !hCurrent.IsValid()))
          {
            const scene::MaterialHandle hNone = scene::MaterialHandle::Invalid();
            std::memcpy(pFieldPtr, &hNone, sizeof(scene::MaterialHandle));
            bChanged = true;
          }

          const std::vector<SMaterialCatalogEntry>& vctCatalog = _pMaterialContext->GetCatalog();
          for (const SMaterialCatalogEntry& rEntry : vctCatalog)
          {
            const bool bSelected = hCurrent.IsValid() && rEntry.m_hMaterial == hCurrent;
            const std::string sItemLabel =
                rEntry.m_bDirty ? (rEntry.m_sVirtualPath + " *") : rEntry.m_sVirtualPath;
            if (ImGui::Selectable(sItemLabel.c_str(), bSelected))
            {
              const scene::MaterialHandle hLoaded = _pMaterialContext->LoadOrSelectMaterial(rEntry.m_sVirtualPath);
              if (hLoaded.IsValid())
              {
                std::memcpy(pFieldPtr, &hLoaded, sizeof(scene::MaterialHandle));
                bChanged = true;
              }
            }
            if (bSelected)
            {
              ImGui::SetItemDefaultFocus();
            }
          }

          ImGui::Separator();
          if (ImGui::Selectable("Refresh .mat list..."))
          {
            (void)_pMaterialContext->RefreshCatalog();
          }

          ImGui::EndCombo();
        }

        if (hCurrent.IsValid())
        {
          ImGui::SameLine();
          if (ImGui::SmallButton("Edit"))
          {
            _pMaterialContext->SelectMaterial(hCurrent);
          }
        }

        return bChanged;
      }
    }

    const std::string sFormatted = reflection::FormatFieldValue(_pComponentData, uCompSize, _rField, &_rRegistry);
    ImGui::TextDisabled("%s: %s", sLabel.c_str(), sFormatted.c_str());
    return false;
  }

  case ecs::EFieldType::AssetId64:
  case ecs::EFieldType::Custom:
  {
    const std::string sFormatted = reflection::FormatFieldValue(_pComponentData, uCompSize, _rField, &_rRegistry);
    ImGui::TextDisabled("%s: %s", sLabel.c_str(), sFormatted.c_str());
    return false;
  }
  }

  ImGui::TextDisabled("%s: <unsupported>", sLabel.c_str());
  return false;
}

void CInspectorPanel::DrawAddComponentSection(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity)
{
  if (ImGui::Button("Add Component", ImVec2(-1.0f, 0.0f)))
  {
    ImGui::OpenPopup("##AddComponentPopup");
  }

  if (ImGui::BeginPopup("##AddComponentPopup"))
  {
    bool bAnyAvailable = false;

    if (!_rRegistry.Has<scene::Transform>(_hEntity))
    {
      bAnyAvailable = true;
      if (ImGui::MenuItem("Transform"))
      {
        _rRegistry.Emplace<scene::Transform>(_hEntity);
      }
    }
    if (!_rRegistry.Has<scene::MeshRenderer>(_hEntity))
    {
      bAnyAvailable = true;
      if (ImGui::MenuItem("MeshRenderer"))
      {
        _rRegistry.Emplace<scene::MeshRenderer>(_hEntity);
      }
    }
    if (!_rRegistry.Has<scene::ParticleEmitter>(_hEntity))
    {
      bAnyAvailable = true;
      if (ImGui::MenuItem("ParticleEmitter"))
      {
        _rRegistry.Emplace<scene::ParticleEmitter>(_hEntity);
      }
    }
    if (!_rRegistry.Has<scene::AudioSource>(_hEntity))
    {
      bAnyAvailable = true;
      if (ImGui::MenuItem("AudioSource"))
      {
        _rRegistry.Emplace<scene::AudioSource>(_hEntity);
      }
    }
    if (!_rRegistry.Has<scene::AudioListener>(_hEntity))
    {
      bAnyAvailable = true;
      if (ImGui::MenuItem("AudioListener"))
      {
        _rRegistry.Emplace<scene::AudioListener>(_hEntity);
      }
    }

    if (!bAnyAvailable)
    {
      ImGui::TextDisabled("All scene components attached.");
    }

    ImGui::EndPopup();
  }
}

} // namespace editor
