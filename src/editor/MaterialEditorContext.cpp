#include "editor/MaterialEditorContext.h"

#include "assets/AssetTypes.h"
#include "assets/MaterialLoader.h"
#include "scene/MeshRenderer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

namespace editor
{

namespace
{

[[nodiscard]] float ClampFinite(float _fValue, float _fMin, float _fMax) noexcept
{
  if (!std::isfinite(_fValue))
  {
    return _fMin;
  }
  if (_fValue < _fMin)
  {
    return _fMin;
  }
  if (_fValue > _fMax)
  {
    return _fMax;
  }
  return _fValue;
}

[[nodiscard]] float ClampFiniteNonNegative(float _fValue) noexcept
{
  if (!std::isfinite(_fValue) || _fValue < 0.0f)
  {
    return 0.0f;
  }
  return _fValue;
}

void WriteError(std::string* _pOutError, std::string_view _sMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_sMessage.data(), _sMessage.size());
  }
}

[[nodiscard]] std::string ExtractDisplayName(std::string_view _sVirtualPath)
{
  const size_t uLastSlash = _sVirtualPath.find_last_of('/');
  const std::string_view sFileName =
      (uLastSlash == std::string_view::npos) ? _sVirtualPath : _sVirtualPath.substr(uLastSlash + 1u);
  const size_t uDot = sFileName.find_last_of('.');
  if (uDot == std::string_view::npos || uDot == 0u)
  {
    return std::string(sFileName);
  }
  return std::string(sFileName.substr(0u, uDot));
}

} // namespace

CMaterialEditorContext::CMaterialEditorContext(assets::CAssetManager* _pAssetManager) noexcept
  : m_pAssetManager(_pAssetManager)
{
}

void CMaterialEditorContext::BindAssetManager(assets::CAssetManager* _pAssetManager) noexcept
{
  if (m_pAssetManager != _pAssetManager)
  {
    m_pAssetManager = _pAssetManager;
    m_vctCatalog.clear();
    m_dctDirtyByAssetId.clear();
    m_hSelectedMaterial = scene::MaterialHandle::Invalid();
    m_sLastStatusMessage.clear();
    m_bLastStatusError = false;
  }
}

assets::CAssetManager* CMaterialEditorContext::GetAssetManager() const noexcept
{
  return m_pAssetManager;
}

void CMaterialEditorContext::SetSearchSubDirectory(std::string_view _sRelativeSubDir)
{
  m_sSearchSubDir = assets::NormalizeAssetPath(_sRelativeSubDir);
}

std::string_view CMaterialEditorContext::GetSearchSubDirectory() const noexcept
{
  return m_sSearchSubDir;
}

uint32_t CMaterialEditorContext::RefreshCatalog()
{
  m_vctCatalog.clear();

  if (m_pAssetManager == nullptr)
  {
    return 0u;
  }

  const std::string_view sRootView = m_pAssetManager->GetAssetRoot();
  const std::filesystem::path oRootPath =
      sRootView.empty() ? std::filesystem::path(".") : std::filesystem::path(sRootView);
  const std::filesystem::path oScanPath =
      m_sSearchSubDir.empty() ? oRootPath : (oRootPath / std::filesystem::path(m_sSearchSubDir));

  std::error_code oEc;
  if (!std::filesystem::exists(oScanPath, oEc) || oEc ||
      !std::filesystem::is_directory(oScanPath, oEc) || oEc)
  {
    return 0u;
  }

  std::filesystem::recursive_directory_iterator itDir(
      oScanPath,
      std::filesystem::directory_options::skip_permission_denied,
      oEc);
  const std::filesystem::recursive_directory_iterator itEnd;

  while (!oEc && itDir != itEnd)
  {
    std::error_code oEntryEc;
    const bool bIsFile = itDir->is_regular_file(oEntryEc);
    if (!oEntryEc && bIsFile)
    {
      const std::filesystem::path oFilePath = itDir->path();
      const std::string sGenericPath = oFilePath.generic_string();
      if (assets::ExtractAssetExtension(sGenericPath) == assets::kExtMat)
      {
        std::error_code oRelEc;
        const std::filesystem::path oRelPath = std::filesystem::relative(oFilePath, oRootPath, oRelEc);
        const std::string sRawVirtual = (!oRelEc && !oRelPath.empty()) ? oRelPath.generic_string() : sGenericPath;
        const std::string sNormalized = assets::NormalizeAssetPath(sRawVirtual);
        const assets::AssetID uAssetId = assets::HashNormalizedAssetPath(sNormalized);

        if (uAssetId != assets::kInvalidAssetID)
        {
          SMaterialCatalogEntry oEntry{};
          oEntry.m_sVirtualPath = sNormalized;
          oEntry.m_sDisplayName = ExtractDisplayName(sNormalized);
          oEntry.m_uAssetId = uAssetId;
          oEntry.m_hMaterial = m_pAssetManager->FindHandle<assets::MaterialAsset>(uAssetId);

          const auto itDirty = m_dctDirtyByAssetId.find(uAssetId);
          oEntry.m_bDirty = (itDirty != m_dctDirtyByAssetId.end()) && itDirty->second;
          m_vctCatalog.push_back(std::move(oEntry));
        }
      }
    }

    itDir.increment(oEc);
  }

  std::sort(
      m_vctCatalog.begin(),
      m_vctCatalog.end(),
      [](const SMaterialCatalogEntry& _rA, const SMaterialCatalogEntry& _rB) {
        return _rA.m_sVirtualPath < _rB.m_sVirtualPath;
      });

  return static_cast<uint32_t>(m_vctCatalog.size());
}

const std::vector<SMaterialCatalogEntry>& CMaterialEditorContext::GetCatalog() const noexcept
{
  return m_vctCatalog;
}

const SMaterialCatalogEntry* CMaterialEditorContext::FindEntry(scene::MaterialHandle _hMaterial) const noexcept
{
  if (!_hMaterial.IsValid() || m_pAssetManager == nullptr)
  {
    return nullptr;
  }

  const assets::AssetID uAssetId = m_pAssetManager->GetAssetId(_hMaterial);
  if (uAssetId == assets::kInvalidAssetID)
  {
    return nullptr;
  }

  for (const SMaterialCatalogEntry& rEntry : m_vctCatalog)
  {
    if (rEntry.m_uAssetId == uAssetId)
    {
      return &rEntry;
    }
  }

  return nullptr;
}

const SMaterialCatalogEntry* CMaterialEditorContext::FindEntryByPath(std::string_view _sVirtualPath) const
{
  const assets::AssetID uAssetId = assets::HashAssetPath(_sVirtualPath);
  if (uAssetId == assets::kInvalidAssetID)
  {
    return nullptr;
  }

  for (const SMaterialCatalogEntry& rEntry : m_vctCatalog)
  {
    if (rEntry.m_uAssetId == uAssetId)
    {
      return &rEntry;
    }
  }

  return nullptr;
}

std::string CMaterialEditorContext::FormatMaterialLabel(scene::MaterialHandle _hMaterial) const
{
  if (!_hMaterial.IsValid() || m_pAssetManager == nullptr)
  {
    return "None";
  }

  const assets::MaterialAsset* pMat = m_pAssetManager->Get(_hMaterial);
  if (pMat == nullptr)
  {
    return "None";
  }

  const std::string_view sVirtualPath = m_pAssetManager->GetVirtualPath(_hMaterial);
  if (!pMat->m_sName.empty())
  {
    if (!sVirtualPath.empty())
    {
      return pMat->m_sName + " (" + std::string(sVirtualPath) + ")";
    }
    return pMat->m_sName;
  }

  if (!sVirtualPath.empty())
  {
    return std::string(sVirtualPath);
  }

  return "Material #" + std::to_string(_hMaterial.Index());
}

scene::MaterialHandle CMaterialEditorContext::LoadOrSelectMaterial(
    std::string_view _sVirtualPath,
    std::string* _pOutError)
{
  if (m_pAssetManager == nullptr)
  {
    WriteError(_pOutError, "AssetManager is not bound.");
    SetStatus("AssetManager is not bound.", true);
    return scene::MaterialHandle::Invalid();
  }

  const std::string sNormalized = assets::NormalizeAssetPath(_sVirtualPath);
  if (sNormalized.empty())
  {
    WriteError(_pOutError, "Material path is empty.");
    SetStatus("Material path is empty.", true);
    return scene::MaterialHandle::Invalid();
  }

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const scene::MaterialHandle hMat = m_pAssetManager->Load<assets::MaterialAsset>(sNormalized, &eStatus);
  if (!hMat.IsValid() || eStatus != assets::EAssetLoadStatus::Success)
  {
    const std::string sErr = "Failed to load material: " + sNormalized;
    WriteError(_pOutError, sErr);
    SetStatus(sErr, true);
    return scene::MaterialHandle::Invalid();
  }

  const assets::AssetID uAssetId = m_pAssetManager->GetAssetId(hMat);
  bool bFoundInCatalog = false;
  for (SMaterialCatalogEntry& rEntry : m_vctCatalog)
  {
    if (rEntry.m_uAssetId == uAssetId)
    {
      rEntry.m_hMaterial = hMat;
      bFoundInCatalog = true;
      break;
    }
  }

  if (!bFoundInCatalog)
  {
    SMaterialCatalogEntry oEntry{};
    oEntry.m_sVirtualPath = sNormalized;
    oEntry.m_sDisplayName = ExtractDisplayName(sNormalized);
    oEntry.m_uAssetId = uAssetId;
    oEntry.m_hMaterial = hMat;
    const auto itDirty = m_dctDirtyByAssetId.find(uAssetId);
    oEntry.m_bDirty = (itDirty != m_dctDirtyByAssetId.end()) && itDirty->second;
    m_vctCatalog.push_back(std::move(oEntry));
    std::sort(
        m_vctCatalog.begin(),
        m_vctCatalog.end(),
        [](const SMaterialCatalogEntry& _rA, const SMaterialCatalogEntry& _rB) {
          return _rA.m_sVirtualPath < _rB.m_sVirtualPath;
        });
  }

  m_hSelectedMaterial = hMat;
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  return hMat;
}

void CMaterialEditorContext::SelectMaterial(scene::MaterialHandle _hMaterial) noexcept
{
  if (!_hMaterial.IsValid() || m_pAssetManager == nullptr || !m_pAssetManager->IsLoaded(_hMaterial))
  {
    m_hSelectedMaterial = scene::MaterialHandle::Invalid();
    return;
  }

  m_hSelectedMaterial = _hMaterial;
}

void CMaterialEditorContext::ClearSelection() noexcept
{
  m_hSelectedMaterial = scene::MaterialHandle::Invalid();
}

scene::MaterialHandle CMaterialEditorContext::GetSelectedMaterial() const noexcept
{
  if (m_pAssetManager == nullptr || !m_pAssetManager->IsLoaded(m_hSelectedMaterial))
  {
    return scene::MaterialHandle::Invalid();
  }
  return m_hSelectedMaterial;
}

bool CMaterialEditorContext::HasSelectedMaterial() const noexcept
{
  return GetSelectedMaterial().IsValid();
}

assets::MaterialAsset* CMaterialEditorContext::GetMaterialAsset(scene::MaterialHandle _hMaterial) noexcept
{
  if (m_pAssetManager == nullptr || !_hMaterial.IsValid())
  {
    return nullptr;
  }
  return m_pAssetManager->Get(_hMaterial);
}

const assets::MaterialAsset* CMaterialEditorContext::GetMaterialAsset(scene::MaterialHandle _hMaterial) const noexcept
{
  if (m_pAssetManager == nullptr || !_hMaterial.IsValid())
  {
    return nullptr;
  }
  return m_pAssetManager->Get(_hMaterial);
}

assets::MaterialAsset* CMaterialEditorContext::GetSelectedMaterialAsset() noexcept
{
  return GetMaterialAsset(GetSelectedMaterial());
}

const assets::MaterialAsset* CMaterialEditorContext::GetSelectedMaterialAsset() const noexcept
{
  return GetMaterialAsset(GetSelectedMaterial());
}

bool CMaterialEditorContext::AssignMaterialToEntity(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    scene::MaterialHandle _hMaterial,
    bool _bSelectMaterial) noexcept
{
  if (!_rRegistry.IsAlive(_hEntity))
  {
    return false;
  }

  scene::MeshRenderer* pMesh = _rRegistry.TryGet<scene::MeshRenderer>(_hEntity);
  if (pMesh == nullptr)
  {
    return false;
  }

  if (_hMaterial.IsValid() && (m_pAssetManager == nullptr || !m_pAssetManager->IsLoaded(_hMaterial)))
  {
    return false;
  }

  pMesh->m_hMaterial = _hMaterial;
  if (_bSelectMaterial && _hMaterial.IsValid())
  {
    m_hSelectedMaterial = _hMaterial;
  }
  ++m_uEditRevision;
  return true;
}

bool CMaterialEditorContext::AssignMaterialPathToEntity(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    std::string_view _sVirtualPath,
    std::string* _pOutError)
{
  if (!_rRegistry.IsAlive(_hEntity) || !_rRegistry.Has<scene::MeshRenderer>(_hEntity))
  {
    WriteError(_pOutError, "Target entity is invalid or lacks MeshRenderer.");
    SetStatus("Target entity is invalid or lacks MeshRenderer.", true);
    return false;
  }

  const scene::MaterialHandle hMat = LoadOrSelectMaterial(_sVirtualPath, _pOutError);
  if (!hMat.IsValid())
  {
    return false;
  }

  return AssignMaterialToEntity(_rRegistry, _hEntity, hMat, true);
}

bool CMaterialEditorContext::SetMaterialName(scene::MaterialHandle _hMaterial, std::string_view _sName)
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_sName.assign(_sName.data(), _sName.size());
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetAlbedoFactor(
    scene::MaterialHandle _hMaterial,
    const core::math::Vec4& _v4Albedo) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_v4AlbedoFactor = core::math::Vec4(
      ClampFiniteNonNegative(_v4Albedo.m_fX),
      ClampFiniteNonNegative(_v4Albedo.m_fY),
      ClampFiniteNonNegative(_v4Albedo.m_fZ),
      ClampFinite(_v4Albedo.m_fW, 0.0f, 1.0f));
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetMetallicFactor(scene::MaterialHandle _hMaterial, float _fMetallic) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_fMetallicFactor = ClampFinite(_fMetallic, 0.0f, 1.0f);
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetRoughnessFactor(scene::MaterialHandle _hMaterial, float _fRoughness) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_fRoughnessFactor = ClampFinite(_fRoughness, 0.0f, 1.0f);
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetNormalScale(scene::MaterialHandle _hMaterial, float _fNormalScale) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_fNormalScale = ClampFiniteNonNegative(_fNormalScale);
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetEmissiveFactor(
    scene::MaterialHandle _hMaterial,
    const core::math::Vec3& _v3Emissive) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_v3EmissiveFactor = core::math::Vec3(
      ClampFiniteNonNegative(_v3Emissive.m_fX),
      ClampFiniteNonNegative(_v3Emissive.m_fY),
      ClampFiniteNonNegative(_v3Emissive.m_fZ));
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetAlphaMode(
    scene::MaterialHandle _hMaterial,
    assets::EMaterialAlphaMode _eMode) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  if (_eMode != assets::EMaterialAlphaMode::Opaque &&
      _eMode != assets::EMaterialAlphaMode::Mask &&
      _eMode != assets::EMaterialAlphaMode::Blend)
  {
    return false;
  }

  pMat->m_eAlphaMode = _eMode;
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetAlphaCutoff(scene::MaterialHandle _hMaterial, float _fCutoff) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_fAlphaCutoff = ClampFinite(_fCutoff, 0.0f, 1.0f);
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetDoubleSided(scene::MaterialHandle _hMaterial, bool _bDoubleSided) noexcept
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  pMat->m_bDoubleSided = _bDoubleSided;
  MarkMaterialDirty(_hMaterial);
  return true;
}

bool CMaterialEditorContext::SetTextureSlotPath(
    scene::MaterialHandle _hMaterial,
    EMaterialTextureSlotKind _eSlot,
    std::string_view _sVirtualPath)
{
  assets::MaterialAsset* pMat = GetMaterialAsset(_hMaterial);
  if (pMat == nullptr)
  {
    return false;
  }

  assets::MaterialTextureSlot* pSlot = GetTextureSlotPtr(*pMat, _eSlot);
  if (pSlot == nullptr)
  {
    return false;
  }

  if (_sVirtualPath.empty())
  {
    pSlot->Clear();
  }
  else
  {
    pSlot->SetPath(_sVirtualPath);
  }

  MarkMaterialDirty(_hMaterial);
  return true;
}

void CMaterialEditorContext::MarkMaterialDirty(scene::MaterialHandle _hMaterial) noexcept
{
  if (m_pAssetManager == nullptr || !_hMaterial.IsValid())
  {
    return;
  }

  const assets::AssetID uAssetId = m_pAssetManager->GetAssetId(_hMaterial);
  if (uAssetId == assets::kInvalidAssetID)
  {
    return;
  }

  SyncCatalogEntryState(uAssetId, _hMaterial, true);
  ++m_uEditRevision;
}

bool CMaterialEditorContext::IsMaterialDirty(scene::MaterialHandle _hMaterial) const noexcept
{
  if (m_pAssetManager == nullptr || !_hMaterial.IsValid())
  {
    return false;
  }

  const assets::AssetID uAssetId = m_pAssetManager->GetAssetId(_hMaterial);
  if (uAssetId == assets::kInvalidAssetID)
  {
    return false;
  }

  const auto it = m_dctDirtyByAssetId.find(uAssetId);
  return (it != m_dctDirtyByAssetId.end()) && it->second;
}

bool CMaterialEditorContext::IsSelectedMaterialDirty() const noexcept
{
  return IsMaterialDirty(GetSelectedMaterial());
}

uint64_t CMaterialEditorContext::GetEditRevision() const noexcept
{
  return m_uEditRevision;
}

bool CMaterialEditorContext::SaveMaterial(scene::MaterialHandle _hMaterial, std::string* _pOutError)
{
  if (m_pAssetManager == nullptr || !_hMaterial.IsValid())
  {
    WriteError(_pOutError, "No valid material selected to save.");
    SetStatus("No valid material selected to save.", true);
    return false;
  }

  const assets::MaterialAsset* pMat = m_pAssetManager->Get(_hMaterial);
  if (pMat == nullptr || !pMat->IsValid())
  {
    WriteError(_pOutError, "Material asset is invalid and cannot be saved.");
    SetStatus("Material asset is invalid and cannot be saved.", true);
    return false;
  }

  const std::string_view sVirtualPath = m_pAssetManager->GetVirtualPath(_hMaterial);
  if (sVirtualPath.empty())
  {
    WriteError(_pOutError, "Material has no virtual path.");
    SetStatus("Material has no virtual path.", true);
    return false;
  }

  const std::string sResolvedPath = m_pAssetManager->ResolvePath(sVirtualPath);
  std::string sSaveError;
  if (!assets::CMaterialLoader::SaveToFile(sResolvedPath, *pMat, &sSaveError))
  {
    WriteError(_pOutError, sSaveError);
    SetStatus(sSaveError, true);
    return false;
  }

  const assets::AssetID uAssetId = m_pAssetManager->GetAssetId(_hMaterial);
  SyncCatalogEntryState(uAssetId, _hMaterial, false);
  SetStatus("Saved " + std::string(sVirtualPath), false);
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  return true;
}

bool CMaterialEditorContext::SaveSelectedMaterial(std::string* _pOutError)
{
  return SaveMaterial(GetSelectedMaterial(), _pOutError);
}

bool CMaterialEditorContext::ReloadMaterial(scene::MaterialHandle _hMaterial, std::string* _pOutError)
{
  if (m_pAssetManager == nullptr || !_hMaterial.IsValid())
  {
    WriteError(_pOutError, "No valid material selected to reload.");
    SetStatus("No valid material selected to reload.", true);
    return false;
  }

  assets::MaterialAsset* pMat = m_pAssetManager->Get(_hMaterial);
  if (pMat == nullptr)
  {
    WriteError(_pOutError, "Material handle is stale.");
    SetStatus("Material handle is stale.", true);
    return false;
  }

  const std::string_view sVirtualPath = m_pAssetManager->GetVirtualPath(_hMaterial);
  if (sVirtualPath.empty())
  {
    WriteError(_pOutError, "Material has no virtual path.");
    SetStatus("Material has no virtual path.", true);
    return false;
  }

  const std::string sResolvedPath = m_pAssetManager->ResolvePath(sVirtualPath);
  assets::MaterialAsset oReloaded{};
  std::string sLoadError;
  if (!assets::CMaterialLoader::LoadFromFile(sResolvedPath, oReloaded, &sLoadError))
  {
    WriteError(_pOutError, sLoadError);
    SetStatus(sLoadError, true);
    return false;
  }

  *pMat = std::move(oReloaded);
  const assets::AssetID uAssetId = m_pAssetManager->GetAssetId(_hMaterial);
  SyncCatalogEntryState(uAssetId, _hMaterial, false);
  ++m_uEditRevision;
  SetStatus("Reloaded " + std::string(sVirtualPath), false);
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  return true;
}

bool CMaterialEditorContext::ReloadSelectedMaterial(std::string* _pOutError)
{
  return ReloadMaterial(GetSelectedMaterial(), _pOutError);
}

scene::MaterialHandle CMaterialEditorContext::CreateNewMaterial(
    std::string_view _sVirtualPath,
    const assets::MaterialAsset& _rInitial,
    std::string* _pOutError)
{
  if (m_pAssetManager == nullptr)
  {
    WriteError(_pOutError, "AssetManager is not bound.");
    SetStatus("AssetManager is not bound.", true);
    return scene::MaterialHandle::Invalid();
  }

  if (!_rInitial.IsValid())
  {
    WriteError(_pOutError, "Initial material data is invalid.");
    SetStatus("Initial material data is invalid.", true);
    return scene::MaterialHandle::Invalid();
  }

  std::string sNormalized = assets::NormalizeAssetPath(_sVirtualPath);
  if (sNormalized.empty())
  {
    WriteError(_pOutError, "New material path is empty.");
    SetStatus("New material path is empty.", true);
    return scene::MaterialHandle::Invalid();
  }

  if (assets::ExtractAssetExtension(sNormalized) != assets::kExtMat)
  {
    sNormalized += ".mat";
  }

  const std::string sResolvedPath = m_pAssetManager->ResolvePath(sNormalized);
  const std::filesystem::path oFsPath(sResolvedPath);
  if (oFsPath.has_parent_path())
  {
    std::error_code oEc;
    std::filesystem::create_directories(oFsPath.parent_path(), oEc);
  }

  std::string sSaveError;
  if (!assets::CMaterialLoader::SaveToFile(sResolvedPath, _rInitial, &sSaveError))
  {
    WriteError(_pOutError, sSaveError);
    SetStatus(sSaveError, true);
    return scene::MaterialHandle::Invalid();
  }

  RefreshCatalog();
  const scene::MaterialHandle hMat = LoadOrSelectMaterial(sNormalized, _pOutError);
  if (hMat.IsValid())
  {
    SetStatus("Created " + sNormalized, false);
  }
  return hMat;
}

const std::string& CMaterialEditorContext::GetLastStatusMessage() const noexcept
{
  return m_sLastStatusMessage;
}

bool CMaterialEditorContext::WasLastStatusError() const noexcept
{
  return m_bLastStatusError;
}

void CMaterialEditorContext::SetStatus(std::string _sMessage, bool _bIsError)
{
  m_sLastStatusMessage = std::move(_sMessage);
  m_bLastStatusError = _bIsError;
}

void CMaterialEditorContext::SyncCatalogEntryState(
    assets::AssetID _uAssetId,
    scene::MaterialHandle _hMaterial,
    bool _bDirty)
{
  m_dctDirtyByAssetId[_uAssetId] = _bDirty;
  for (SMaterialCatalogEntry& rEntry : m_vctCatalog)
  {
    if (rEntry.m_uAssetId == _uAssetId)
    {
      rEntry.m_hMaterial = _hMaterial;
      rEntry.m_bDirty = _bDirty;
      break;
    }
  }
}

assets::MaterialTextureSlot* CMaterialEditorContext::GetTextureSlotPtr(
    assets::MaterialAsset& _rMaterial,
    EMaterialTextureSlotKind _eSlot) noexcept
{
  switch (_eSlot)
  {
  case EMaterialTextureSlotKind::Albedo:
    return &_rMaterial.m_oAlbedoMap;
  case EMaterialTextureSlotKind::Metallic:
    return &_rMaterial.m_oMetallicMap;
  case EMaterialTextureSlotKind::Roughness:
    return &_rMaterial.m_oRoughnessMap;
  case EMaterialTextureSlotKind::Normal:
    return &_rMaterial.m_oNormalMap;
  case EMaterialTextureSlotKind::Emissive:
    return &_rMaterial.m_oEmissiveMap;
  }
  return nullptr;
}

} // namespace editor
