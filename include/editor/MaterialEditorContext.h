#pragma once

#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace editor
{

// Identifies one of the five PBR texture map slots inside assets::MaterialAsset.
enum class EMaterialTextureSlotKind : uint8_t
{
  Albedo = 0u,
  Metallic,
  Roughness,
  Normal,
  Emissive
};

// One discovered ".mat" file entry in the asset directory catalog.
struct SMaterialCatalogEntry
{
  std::string m_sVirtualPath;
  std::string m_sDisplayName;
  assets::AssetID m_uAssetId = assets::kInvalidAssetID;
  scene::MaterialHandle m_hMaterial = scene::MaterialHandle::Invalid();
  bool m_bDirty = false;
};

// Headless-first material catalog, live-editing service, and disk persistence controller (F2-03b).
// Zero ImGui or GPU dependencies so it can be unit-tested standalone in engine_core.
class CMaterialEditorContext
{
public:
  CMaterialEditorContext() noexcept = default;
  explicit CMaterialEditorContext(assets::CAssetManager* _pAssetManager) noexcept;

  void BindAssetManager(assets::CAssetManager* _pAssetManager) noexcept;
  [[nodiscard]] assets::CAssetManager* GetAssetManager() const noexcept;

  // Optional subdirectory relative to CAssetManager::GetAssetRoot() to restrict .mat discovery.
  // Empty string (default) recursively scans the entire asset root for ".mat" files.
  void SetSearchSubDirectory(std::string_view _sRelativeSubDir);
  [[nodiscard]] std::string_view GetSearchSubDirectory() const noexcept;

  // Recursively discovers ".mat" files under the configured asset directory (exception-free).
  // Preserves loaded handles and dirty flags for previously known entries.
  // Returns the number of discovered ".mat" entries.
  uint32_t RefreshCatalog();

  [[nodiscard]] const std::vector<SMaterialCatalogEntry>& GetCatalog() const noexcept;
  [[nodiscard]] const SMaterialCatalogEntry* FindEntry(scene::MaterialHandle _hMaterial) const noexcept;
  [[nodiscard]] const SMaterialCatalogEntry* FindEntryByPath(std::string_view _sVirtualPath) const;

  // Formats a human-readable label for a material handle (material name, virtual path, or "None").
  [[nodiscard]] std::string FormatMaterialLabel(scene::MaterialHandle _hMaterial) const;

  // Loads (or retrieves from CAssetManager cache) a ".mat" file by virtual path and selects it.
  [[nodiscard]] scene::MaterialHandle LoadOrSelectMaterial(
      std::string_view _sVirtualPath,
      std::string* _pOutError = nullptr);

  void SelectMaterial(scene::MaterialHandle _hMaterial) noexcept;
  void ClearSelection() noexcept;
  [[nodiscard]] scene::MaterialHandle GetSelectedMaterial() const noexcept;
  [[nodiscard]] bool HasSelectedMaterial() const noexcept;

  [[nodiscard]] assets::MaterialAsset* GetMaterialAsset(scene::MaterialHandle _hMaterial) noexcept;
  [[nodiscard]] const assets::MaterialAsset* GetMaterialAsset(scene::MaterialHandle _hMaterial) const noexcept;
  [[nodiscard]] assets::MaterialAsset* GetSelectedMaterialAsset() noexcept;
  [[nodiscard]] const assets::MaterialAsset* GetSelectedMaterialAsset() const noexcept;

  // Assigns a material handle to a live entity's scene::MeshRenderer component.
  bool AssignMaterialToEntity(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      scene::MaterialHandle _hMaterial,
      bool _bSelectMaterial = true) noexcept;

  // Loads a ".mat" by virtual path and assigns it to a live entity's scene::MeshRenderer component.
  bool AssignMaterialPathToEntity(
      ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity,
      std::string_view _sVirtualPath,
      std::string* _pOutError = nullptr);

  // Live editing mutators (validate/clamp, mutate cached MaterialAsset in-place, mark dirty, bump revision).
  bool SetMaterialName(scene::MaterialHandle _hMaterial, std::string_view _sName);
  bool SetAlbedoFactor(scene::MaterialHandle _hMaterial, const core::math::Vec4& _v4Albedo) noexcept;
  bool SetMetallicFactor(scene::MaterialHandle _hMaterial, float _fMetallic) noexcept;
  bool SetRoughnessFactor(scene::MaterialHandle _hMaterial, float _fRoughness) noexcept;
  bool SetNormalScale(scene::MaterialHandle _hMaterial, float _fNormalScale) noexcept;
  bool SetEmissiveFactor(scene::MaterialHandle _hMaterial, const core::math::Vec3& _v3Emissive) noexcept;
  bool SetAlphaMode(scene::MaterialHandle _hMaterial, assets::EMaterialAlphaMode _eMode) noexcept;
  bool SetAlphaCutoff(scene::MaterialHandle _hMaterial, float _fCutoff) noexcept;
  bool SetDoubleSided(scene::MaterialHandle _hMaterial, bool _bDoubleSided) noexcept;
  bool SetTextureSlotPath(
      scene::MaterialHandle _hMaterial,
      EMaterialTextureSlotKind _eSlot,
      std::string_view _sVirtualPath);

  // Marks a loaded material as modified in-memory and bumps the monotonic edit revision counter.
  void MarkMaterialDirty(scene::MaterialHandle _hMaterial) noexcept;
  [[nodiscard]] bool IsMaterialDirty(scene::MaterialHandle _hMaterial) const noexcept;
  [[nodiscard]] bool IsSelectedMaterialDirty() const noexcept;
  [[nodiscard]] uint64_t GetEditRevision() const noexcept;

  // Serializes a loaded MaterialAsset to JSON (schema v1) and writes it to its resolved disk path.
  bool SaveMaterial(scene::MaterialHandle _hMaterial, std::string* _pOutError = nullptr);
  bool SaveSelectedMaterial(std::string* _pOutError = nullptr);

  // Reloads a MaterialAsset from disk in-place (preserving existing generational handles) and clears dirty state.
  bool ReloadMaterial(scene::MaterialHandle _hMaterial, std::string* _pOutError = nullptr);
  bool ReloadSelectedMaterial(std::string* _pOutError = nullptr);

  // Creates and saves a new ".mat" file on disk (creating parent directories if needed),
  // refreshes the catalog, loads it into CAssetManager, and selects it.
  [[nodiscard]] scene::MaterialHandle CreateNewMaterial(
      std::string_view _sVirtualPath,
      const assets::MaterialAsset& _rInitial,
      std::string* _pOutError = nullptr);

  [[nodiscard]] const std::string& GetLastStatusMessage() const noexcept;
  [[nodiscard]] bool WasLastStatusError() const noexcept;

private:
  void SetStatus(std::string _sMessage, bool _bIsError);
  void SyncCatalogEntryState(assets::AssetID _uAssetId, scene::MaterialHandle _hMaterial, bool _bDirty);
  [[nodiscard]] assets::MaterialTextureSlot* GetTextureSlotPtr(
      assets::MaterialAsset& _rMaterial,
      EMaterialTextureSlotKind _eSlot) noexcept;

  assets::CAssetManager* m_pAssetManager = nullptr;
  std::string m_sSearchSubDir;
  std::vector<SMaterialCatalogEntry> m_vctCatalog;
  std::unordered_map<assets::AssetID, bool> m_dctDirtyByAssetId;
  scene::MaterialHandle m_hSelectedMaterial = scene::MaterialHandle::Invalid();
  uint64_t m_uEditRevision = 0ull;
  std::string m_sLastStatusMessage;
  bool m_bLastStatusError = false;
};

} // namespace editor
