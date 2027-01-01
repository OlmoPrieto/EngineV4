#pragma once

#include "assets/AssetTypes.h"

#include <string_view>

namespace vfs
{
class CVirtualFileSystem;
} // namespace vfs

namespace assets
{

class CAssetManager;

// Context passed to modular asset loaders during import.
// m_pAssetManager allows composite loaders (e.g. ".mat" or ".gltf") to load dependent sub-assets.
// m_pVirtualFileSystem provides thread-safe VFS / .pak read access on both main and worker threads (F8-03a).
struct AssetLoadContext
{
  AssetID m_uAssetId = kInvalidAssetID;
  std::string_view m_sVirtualPath;
  std::string_view m_sResolvedPath;
  std::string_view m_sExtension;
  CAssetManager* m_pAssetManager = nullptr;
  const vfs::CVirtualFileSystem* m_pVirtualFileSystem = nullptr;
};

// Typed, RTTI-free, exception-free asset importer contract registered by file extension.
template <typename TAsset>
class IAssetLoader
{
public:
  virtual ~IAssetLoader() noexcept = default;

  IAssetLoader(const IAssetLoader&) = delete;
  IAssetLoader& operator=(const IAssetLoader&) = delete;

  // Populates _rOutAsset from _rContext. Returning false reports EAssetLoadStatus::LoadFailed
  // without inserting anything into CAssetManager's handle cache.
  [[nodiscard]] virtual bool Load(const AssetLoadContext& _rContext, TAsset& _rOutAsset) = 0;

  // Optional main-thread finalization / GPU upload hook invoked during FlushPendingUploads()
  // after background CPU decoding completes. Returning false transitions the asset to Failed.
  [[nodiscard]] virtual bool FinalizeUpload(const AssetLoadContext& _rContext, TAsset& _rAsset)
  {
    (void)_rContext;
    (void)_rAsset;
    return true;
  }

  // Optional main-thread hook invoked right before an in-place hot-reload swap replaces _rOldAsset
  // with _rNewAsset (e.g. to carry over and increment monotonic content versions).
  virtual void OnBeforeHotSwap(TAsset& _rOldAsset, TAsset& _rNewAsset) noexcept
  {
    (void)_rOldAsset;
    (void)_rNewAsset;
  }

  // Optional deterministic cleanup hook invoked right before an asset is removed from its pool.
  virtual void Unload(TAsset& _rAsset) noexcept
  {
    (void)_rAsset;
  }

protected:
  IAssetLoader() noexcept = default;
  IAssetLoader(IAssetLoader&&) noexcept = default;
  IAssetLoader& operator=(IAssetLoader&&) noexcept = default;
};

} // namespace assets
