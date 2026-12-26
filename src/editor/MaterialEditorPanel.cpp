#include "editor/MaterialEditorPanel.h"

#include "scene/MeshRenderer.h"

#include "imgui.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace editor
{

namespace
{

constexpr size_t kPathBufferSize = 256u;
constexpr size_t kNameBufferSize = 128u;

void CopyStringToBuffer(std::string_view _sSource, char* _pDest, size_t _uDestSize) noexcept
{
  if (_pDest == nullptr || _uDestSize == 0u)
  {
    return;
  }

  const size_t uMaxCopy = (_sSource.size() < _uDestSize - 1u) ? _sSource.size() : (_uDestSize - 1u);
  if (uMaxCopy > 0u)
  {
    std::memcpy(_pDest, _sSource.data(), uMaxCopy);
  }
  _pDest[uMaxCopy] = '\0';
}

} // namespace

void CMaterialEditorPanel::Draw(
    CMaterialEditorContext& _rMaterialContext,
    ecs::CRegistry* _pRegistry,
    CEditorState* _pEditorState,
    const char* _szWindowTitle)
{
  if (!ImGui::Begin(_szWindowTitle != nullptr ? _szWindowTitle : "Material Editor"))
  {
    ImGui::End();
    return;
  }

  if (_rMaterialContext.GetAssetManager() == nullptr)
  {
    ImGui::TextDisabled("MaterialEditorContext has no bound AssetManager.");
    ImGui::End();
    return;
  }

  DrawMaterialSelector(_rMaterialContext, _pRegistry, _pEditorState);
  ImGui::Separator();

  const scene::MaterialHandle hSelected = _rMaterialContext.GetSelectedMaterial();
  assets::MaterialAsset* pMaterial = _rMaterialContext.GetSelectedMaterialAsset();
  if (!hSelected.IsValid() || pMaterial == nullptr)
  {
    ImGui::TextDisabled("No .mat asset selected.");
    ImGui::End();
    return;
  }

  const bool bDirty = _rMaterialContext.IsMaterialDirty(hSelected);
  const std::string_view sVirtualPath = _rMaterialContext.GetAssetManager()->GetVirtualPath(hSelected);
  const std::string sPathDisplay = sVirtualPath.empty() ? "<memory>" : std::string(sVirtualPath);

  ImGui::Text("Asset: %s%s", sPathDisplay.c_str(), bDirty ? " *" : "");

  // Persistence toolbar: Save to disk + Reload from disk.
  if (ImGui::Button("Save (.mat)"))
  {
    (void)_rMaterialContext.SaveMaterial(hSelected);
  }
  ImGui::SameLine();
  if (ImGui::Button("Reload"))
  {
    (void)_rMaterialContext.ReloadMaterial(hSelected);
    pMaterial = _rMaterialContext.GetSelectedMaterialAsset();
    if (pMaterial == nullptr)
    {
      ImGui::End();
      return;
    }
  }

  const std::string& rStatus = _rMaterialContext.GetLastStatusMessage();
  if (!rStatus.empty())
  {
    const ImVec4 v4Color = _rMaterialContext.WasLastStatusError()
                               ? ImVec4(0.95f, 0.35f, 0.35f, 1.0f)
                               : ImVec4(0.35f, 0.85f, 0.45f, 1.0f);
    ImGui::TextColored(v4Color, "%s", rStatus.c_str());
  }

  ImGui::Separator();

  // Material Display Name.
  char acNameBuf[kNameBufferSize]{};
  CopyStringToBuffer(pMaterial->m_sName, acNameBuf, sizeof(acNameBuf));
  if (ImGui::InputText("Name", acNameBuf, sizeof(acNameBuf)))
  {
    _rMaterialContext.SetMaterialName(hSelected, acNameBuf);
  }

  // PBR Metallic-Roughness Parameters.
  if (ImGui::CollapsingHeader("PBR Parameters", ImGuiTreeNodeFlags_DefaultOpen))
  {
    float afAlbedo[4] = {
        pMaterial->m_v4AlbedoFactor.m_fX,
        pMaterial->m_v4AlbedoFactor.m_fY,
        pMaterial->m_v4AlbedoFactor.m_fZ,
        pMaterial->m_v4AlbedoFactor.m_fW
    };
    if (ImGui::ColorEdit4("Albedo Factor", afAlbedo, ImGuiColorEditFlags_Float))
    {
      _rMaterialContext.SetAlbedoFactor(
          hSelected, core::math::Vec4(afAlbedo[0], afAlbedo[1], afAlbedo[2], afAlbedo[3]));
    }

    float fMetallic = pMaterial->m_fMetallicFactor;
    if (ImGui::SliderFloat("Metallic Factor", &fMetallic, 0.0f, 1.0f))
    {
      _rMaterialContext.SetMetallicFactor(hSelected, fMetallic);
    }

    float fRoughness = pMaterial->m_fRoughnessFactor;
    if (ImGui::SliderFloat("Roughness Factor", &fRoughness, 0.0f, 1.0f))
    {
      _rMaterialContext.SetRoughnessFactor(hSelected, fRoughness);
    }

    float fNormalScale = pMaterial->m_fNormalScale;
    if (ImGui::DragFloat("Normal Scale", &fNormalScale, 0.02f, 0.0f, 4.0f))
    {
      _rMaterialContext.SetNormalScale(hSelected, fNormalScale);
    }

    float afEmissive[3] = {
        pMaterial->m_v3EmissiveFactor.m_fX,
        pMaterial->m_v3EmissiveFactor.m_fY,
        pMaterial->m_v3EmissiveFactor.m_fZ
    };
    if (ImGui::ColorEdit3("Emissive Factor", afEmissive, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
    {
      _rMaterialContext.SetEmissiveFactor(
          hSelected, core::math::Vec3(afEmissive[0], afEmissive[1], afEmissive[2]));
    }
  }

  // Surface / Alpha State.
  if (ImGui::CollapsingHeader("Surface State", ImGuiTreeNodeFlags_DefaultOpen))
  {
    static constexpr const char* kAlphaModes[3] = { "Opaque", "Mask", "Blend" };
    int iAlphaMode = static_cast<int>(pMaterial->m_eAlphaMode);
    if (iAlphaMode < 0 || iAlphaMode > 2)
    {
      iAlphaMode = 0;
    }
    if (ImGui::Combo("Alpha Mode", &iAlphaMode, kAlphaModes, 3))
    {
      _rMaterialContext.SetAlphaMode(hSelected, static_cast<assets::EMaterialAlphaMode>(iAlphaMode));
    }

    if (pMaterial->m_eAlphaMode == assets::EMaterialAlphaMode::Mask)
    {
      float fCutoff = pMaterial->m_fAlphaCutoff;
      if (ImGui::SliderFloat("Alpha Cutoff", &fCutoff, 0.0f, 1.0f))
      {
        _rMaterialContext.SetAlphaCutoff(hSelected, fCutoff);
      }
    }

    bool bDoubleSided = pMaterial->m_bDoubleSided;
    if (ImGui::Checkbox("Double Sided", &bDoubleSided))
    {
      _rMaterialContext.SetDoubleSided(hSelected, bDoubleSided);
    }
  }

  // Texture Map Virtual Paths + Bindless Slot Readout.
  if (ImGui::CollapsingHeader("Texture Maps", ImGuiTreeNodeFlags_DefaultOpen))
  {
    DrawTextureSlotRow(_rMaterialContext, hSelected, "Albedo", EMaterialTextureSlotKind::Albedo, pMaterial->m_oAlbedoMap);
    DrawTextureSlotRow(_rMaterialContext, hSelected, "Metallic", EMaterialTextureSlotKind::Metallic, pMaterial->m_oMetallicMap);
    DrawTextureSlotRow(_rMaterialContext, hSelected, "Roughness", EMaterialTextureSlotKind::Roughness, pMaterial->m_oRoughnessMap);
    DrawTextureSlotRow(_rMaterialContext, hSelected, "Normal", EMaterialTextureSlotKind::Normal, pMaterial->m_oNormalMap);
    DrawTextureSlotRow(_rMaterialContext, hSelected, "Emissive", EMaterialTextureSlotKind::Emissive, pMaterial->m_oEmissiveMap);
  }

  ImGui::End();
}

void CMaterialEditorPanel::DrawMaterialSelector(
    CMaterialEditorContext& _rMaterialContext,
    ecs::CRegistry* _pRegistry,
    CEditorState* _pEditorState)
{
  const scene::MaterialHandle hSelected = _rMaterialContext.GetSelectedMaterial();
  const std::string sPreview = _rMaterialContext.FormatMaterialLabel(hSelected);

  if (ImGui::Button("Refresh"))
  {
    (void)_rMaterialContext.RefreshCatalog();
  }
  ImGui::SameLine();

  ImGui::SetNextItemWidth(-1.0f);
  if (ImGui::BeginCombo("##MaterialCatalogCombo", sPreview.c_str()))
  {
    const std::vector<SMaterialCatalogEntry>& vctCatalog = _rMaterialContext.GetCatalog();
    if (vctCatalog.empty())
    {
      ImGui::TextDisabled("No .mat files discovered.");
    }
    else
    {
      for (const SMaterialCatalogEntry& rEntry : vctCatalog)
      {
        const bool bIsSelected = hSelected.IsValid() && rEntry.m_hMaterial == hSelected;
        const std::string sItemLabel =
            rEntry.m_bDirty ? (rEntry.m_sVirtualPath + " *") : rEntry.m_sVirtualPath;
        if (ImGui::Selectable(sItemLabel.c_str(), bIsSelected))
        {
          (void)_rMaterialContext.LoadOrSelectMaterial(rEntry.m_sVirtualPath);
        }
        if (bIsSelected)
        {
          ImGui::SetItemDefaultFocus();
        }
      }
    }
    ImGui::EndCombo();
  }

  // Optional quick link with the selected ECS entity's MeshRenderer.
  if (_pRegistry != nullptr && _pEditorState != nullptr && _pEditorState->ValidateSelection(*_pRegistry))
  {
    const ecs::Entity hEntity = _pEditorState->GetSelectedEntity();
    const scene::MeshRenderer* pMesh = _pRegistry->TryGet<scene::MeshRenderer>(hEntity);
    if (pMesh != nullptr)
    {
      if (hSelected.IsValid())
      {
        if (ImGui::SmallButton("Assign to Selected Entity"))
        {
          (void)_rMaterialContext.AssignMaterialToEntity(*_pRegistry, hEntity, hSelected, false);
        }
      }
      if (pMesh->m_hMaterial.IsValid() && pMesh->m_hMaterial != hSelected)
      {
        if (hSelected.IsValid())
        {
          ImGui::SameLine();
        }
        if (ImGui::SmallButton("Edit Entity Material"))
        {
          _rMaterialContext.SelectMaterial(pMesh->m_hMaterial);
        }
      }
    }
  }
}

void CMaterialEditorPanel::DrawTextureSlotRow(
    CMaterialEditorContext& _rMaterialContext,
    scene::MaterialHandle _hMaterial,
    const char* _szLabel,
    EMaterialTextureSlotKind _eSlot,
    const assets::MaterialTextureSlot& _rSlot)
{
  ImGui::PushID(static_cast<int>(_eSlot));

  char acPathBuf[kPathBufferSize]{};
  CopyStringToBuffer(_rSlot.m_sPath, acPathBuf, sizeof(acPathBuf));

  const float fClearWidth = 48.0f;
  ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - fClearWidth - 8.0f);
  if (ImGui::InputText(_szLabel, acPathBuf, sizeof(acPathBuf), ImGuiInputTextFlags_EnterReturnsTrue))
  {
    (void)_rMaterialContext.SetTextureSlotPath(_hMaterial, _eSlot, acPathBuf);
  }
  ImGui::SameLine();
  if (ImGui::SmallButton("Clear"))
  {
    (void)_rMaterialContext.SetTextureSlotPath(_hMaterial, _eSlot, {});
  }

  if (_rSlot.HasBindlessIndex())
  {
    ImGui::TextDisabled("  Bindless #%u", _rSlot.m_uBindlessIndex);
  }
  else if (_rSlot.HasTexturePath())
  {
    ImGui::TextDisabled("  Bindless: pending upload");
  }
  else
  {
    ImGui::TextDisabled("  Bindless: 1x1 fallback");
  }

  ImGui::PopID();
}

} // namespace editor
