#pragma once

#include "assets/AssetLoader.h"
#include "assets/AssetTypes.h"
#include "core/containers/ResourcePool.h"
#include "core/jobs/JobSystem.h"

#include <cstdint>
#include <deque>
#include <initializer_list>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace assets
{

// Optional main-thread upload hook invoked by FlushPendingUploads() after background CPU decoding.
template <typename TAsset>
using AssetUploadCallback = bool (*)(
    const AssetLoadContext& _rContext,
    TAsset& _rAsset,
    void* _pUserData);

// Modular, RTTI-free, exception-free AssetManager backed by 32-bit generational handles
// (core::containers::CResourcePool) and 64-bit deterministic virtual path AssetIDs.
//
// Architecture:
// - Each asset type TAsset owns a contiguous CResourcePool<AssetEntry<TAsset>, TagType>
//   managed through a non-virtual function-pointer table (AssetStorageOps).
// - Assets are deduplicated and cached by normalized virtual path AssetID.
// - Loaders are registered modularly by file extension (e.g. ".gltf"/".glb", ".fbx",
//   ".obj", ".mat", ".psy") and may be shared across multiple extensions.
// - Unloading an asset invokes its loader's Unload() hook and destroys the pool slot,
//   advancing the generational handle so stale handles are detected deterministically.
class CAssetManager
{
public:
  CAssetManager() noexcept = default;
  ~CAssetManager() noexcept;

  CAssetManager(const CAssetManager&) = delete;
  CAssetManager& operator=(const CAssetManager&) = delete;

  CAssetManager(CAssetManager&& _oOther) noexcept;
  CAssetManager& operator=(CAssetManager&& _oOther) noexcept;

  // Root directory configuration for resolving virtual paths to filesystem paths.
  // Supports both a primary asset root (SetAssetRoot) and an ordered multi-root search list
  // (F7-05c: e.g. game assets root + engine base assets root, bridging cleanly to F8-03a VFS).
  void SetAssetRoot(std::string_view _sRootPath);
  [[nodiscard]] std::string_view GetAssetRoot() const noexcept;
  void AddSearchRoot(std::string_view _svRootPath, bool _bHighPriority = false);
  bool RemoveSearchRoot(std::string_view _svRootPath);
  void ClearSearchRoots() noexcept;
  [[nodiscard]] const std::vector<std::string>& GetSearchRoots() const noexcept
  {
    return m_vctSearchRoots;
  }
  [[nodiscard]] uint32_t GetSearchRootCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctSearchRoots.size());
  }
  [[nodiscard]] std::string ResolvePath(std::string_view _sVirtualPath) const;

  // Optional thread-safe CVirtualFileSystem mount layer (F8-03a) enabling transparent loading
  // from .pak archives, iOS bundles, Android/Meta Quest AAssetManager, or loose dev directories.
  void SetVirtualFileSystem(const vfs::CVirtualFileSystem* _pVirtualFileSystem) noexcept
  {
    m_pVirtualFileSystem = _pVirtualFileSystem;
  }

  [[nodiscard]] const vfs::CVirtualFileSystem* GetVirtualFileSystem() const noexcept
  {
    return m_pVirtualFileSystem;
  }

  // When enabled (e.g. shipping / .pak mode), logical source paths such as "meshes/hero.glb" or
  // "textures/albedo.png" automatically canonicalize to their cooked binary counterparts
  // (".meshb", ".skelb", ".texb", etc.) whenever the cooked loader is registered.
  void SetPreferCookedAssets(bool _bPreferCooked) noexcept
  {
    m_bPreferCookedAssets = _bPreferCooked;
  }

  [[nodiscard]] bool IsPreferCookedAssetsEnabled() const noexcept
  {
    return m_bPreferCookedAssets;
  }

  // Optional CJobSystem used by LoadAsync() to dispatch CPU decoding onto worker threads.
  // If nullptr or uninitialized, LoadAsync() safely falls back to inline CPU decoding and
  // queues the result for FlushPendingUploads().
  void SetJobSystem(core::jobs::CJobSystem* _pJobSystem) noexcept;
  [[nodiscard]] core::jobs::CJobSystem* GetJobSystem() const noexcept;

  // Registers an optional main-thread upload hook (e.g. GPU/Bindless upload) for TAsset,
  // invoked during FlushPendingUploads() after CPU decoding succeeds.
  template <typename TAsset>
  void SetUploadCallback(AssetUploadCallback<TAsset> _pfncCallback, void* _pUserData = nullptr);

  // Registers a typed loader for a single extension (e.g. ".obj" or "obj").
  template <typename TAsset>
  bool RegisterLoader(std::string_view _sExtension, std::unique_ptr<IAssetLoader<TAsset>> _pLoader);

  // Registers a single typed loader instance for multiple extensions (e.g. {".gltf", ".glb"}).
  template <typename TAsset>
  bool RegisterLoader(
      std::initializer_list<std::string_view> _lstExtensions,
      std::unique_ptr<IAssetLoader<TAsset>> _pLoader);

  // Unregisters the loader binding for _sExtension (already-loaded assets keep a valid unload hook).
  bool UnregisterLoader(std::string_view _sExtension);

  [[nodiscard]] bool HasLoaderForExtension(std::string_view _sExtension) const;
  [[nodiscard]] AssetTypeId GetLoaderAssetType(std::string_view _sExtension) const;
  [[nodiscard]] uint32_t RegisteredLoaderExtensionCount() const noexcept;

  // Preallocates generational pool capacity for TAsset to avoid runtime reallocations.
  template <typename TAsset>
  void Reserve(uint32_t _uCapacity);

  // Loads an asset by virtual path or returns the cached generational handle if already loaded.
  template <typename TAsset>
  [[nodiscard]] AssetHandle<TAsset> Load(
      std::string_view _sVirtualPath,
      EAssetLoadStatus* _pOutStatus = nullptr);

  // Dispatches CPU decoding onto the configured CJobSystem (or inline fallback) and returns
  // a generational handle immediately in EAssetState::Loading without blocking the main thread.
  // Call FlushPendingUploads() on the main thread to finalize GPU/Bindless uploads and
  // transition completed handles to EAssetState::Loaded (or EAssetState::Failed).
  template <typename TAsset>
  [[nodiscard]] AssetHandle<TAsset> LoadAsync(
      std::string_view _sVirtualPath,
      EAssetLoadStatus* _pOutStatus = nullptr);

  // Dispatches a background CPU decode for an already-loaded asset handle without
  // invalidating its generational handle or leaving EAssetState::Loaded during decode.
  // On FlushPendingUploads() (main thread):
  // - If decode and FinalizeUpload/UploadCallback succeed, invokes loader->OnBeforeHotSwap(),
  //   swaps the new asset in-place, and calls loader->Unload() on the previous payload.
  // - If decode or finalization fails, rolls back cleanly keeping the previous valid asset intact.
  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] bool ReloadAsync(
      core::containers::Handle<TTag> _hAsset,
      EAssetLoadStatus* _pOutStatus = nullptr);

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] bool ReloadAsync(
      AssetHandle<TAsset> _hAsset,
      EAssetLoadStatus* _pOutStatus = nullptr);

  // Replaces the payload of an already-loaded asset handle in-place on the main thread
  // without invalidating its generational handle (index and generation remain identical).
  // Finalizes _rNewAsset first; on failure rolls back leaving the previous asset intact.
  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] bool TrySwapLoadedAsset(
      core::containers::Handle<TTag> _hAsset,
      TAsset&& _rNewAsset) noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] bool TrySwapLoadedAsset(
      AssetHandle<TAsset> _hAsset,
      TAsset&& _rNewAsset) noexcept;

  // Processes up to _uMaxUploads completed CPU decodes on the main thread, invoking
  // IAssetLoader::FinalizeUpload() and any registered AssetUploadCallback<TAsset>.
  // Returns the number of pending uploads processed.
  uint32_t FlushPendingUploads(
      uint32_t _uMaxUploads = (std::numeric_limits<uint32_t>::max)()) noexcept;

  // Blocks until all in-flight background decode jobs finish (helping drain CJobSystem).
  void WaitForAsyncLoads() noexcept;

  [[nodiscard]] uint32_t PendingUploadCount() const noexcept;
  [[nodiscard]] uint32_t InFlightDecodeCount() const noexcept;
  [[nodiscard]] uint32_t PendingAsyncCount() const noexcept;

  // Resolves a generational handle to the loaded asset payload (nullptr if invalid, stale,
  // still Loading, or Failed).
  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] TAsset* Get(core::containers::Handle<TTag> _hAsset) noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] TAsset* Get(AssetHandle<TAsset> _hAsset) noexcept;

  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] const TAsset* Get(core::containers::Handle<TTag> _hAsset) const noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] const TAsset* Get(AssetHandle<TAsset> _hAsset) const noexcept;

  // Handle and cache queries.
  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] EAssetState GetAssetState(core::containers::Handle<TTag> _hAsset) const noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] EAssetState GetAssetState(AssetHandle<TAsset> _hAsset) const noexcept;

  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] bool IsLoading(core::containers::Handle<TTag> _hAsset) const noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] bool IsLoading(AssetHandle<TAsset> _hAsset) const noexcept;

  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] bool IsFailed(core::containers::Handle<TTag> _hAsset) const noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] bool IsFailed(AssetHandle<TAsset> _hAsset) const noexcept;

  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] bool IsLoaded(core::containers::Handle<TTag> _hAsset) const noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] bool IsLoaded(AssetHandle<TAsset> _hAsset) const noexcept;

  [[nodiscard]] bool IsLoaded(AssetID _uAssetId) const noexcept;

  template <typename TAsset>
  [[nodiscard]] AssetHandle<TAsset> FindHandle(AssetID _uAssetId) const noexcept;

  template <typename TAsset>
  [[nodiscard]] AssetHandle<TAsset> FindHandle(std::string_view _sVirtualPath) const;

  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] AssetID GetAssetId(core::containers::Handle<TTag> _hAsset) const noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] AssetID GetAssetId(AssetHandle<TAsset> _hAsset) const noexcept;

  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  [[nodiscard]] std::string_view GetVirtualPath(core::containers::Handle<TTag> _hAsset) const noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  [[nodiscard]] std::string_view GetVirtualPath(AssetHandle<TAsset> _hAsset) const noexcept;

  // Unloads an asset by typed generational handle, invoking its loader Unload() hook and
  // advancing the slot generation to invalidate all stale copies of the handle.
  template <typename TTag, typename TAsset = typename AssetTagTraits<TTag>::AssetType>
  bool Unload(core::containers::Handle<TTag> _hAsset) noexcept;

  template <typename TAsset,
            std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int> = 0>
  bool Unload(AssetHandle<TAsset> _hAsset) noexcept;

  // Unloads a cached asset by its 64-bit AssetID regardless of concrete C++ type.
  bool UnloadById(AssetID _uAssetId) noexcept;

  // Unloads all loaded assets across all types and invalidates all outstanding handles.
  void UnloadAll() noexcept;

  template <typename TAsset>
  [[nodiscard]] uint32_t LoadedCount() const noexcept;

  [[nodiscard]] uint32_t TotalLoadedCount() const noexcept;
  [[nodiscard]] bool IsEmpty() const noexcept;

private:
  template <typename TAsset>
  struct AssetEntry
  {
    AssetID m_uAssetId = kInvalidAssetID;
    std::string m_sVirtualPath;
    std::string m_sExtension;
    IAssetLoader<TAsset>* m_pLoader = nullptr;
    EAssetState m_eState = EAssetState::Loaded;
    TAsset m_oAsset{};
  };

  template <typename TAsset>
  struct TypedAssetStorage
  {
    using TagType = typename AssetHandleTraits<TAsset>::TagType;
    using PoolType = core::containers::CResourcePool<AssetEntry<TAsset>, TagType>;

    PoolType m_oPool;
    std::vector<std::unique_ptr<IAssetLoader<TAsset>>> m_vctOwnedLoaders;
    AssetUploadCallback<TAsset> m_pfncUploadCallback = nullptr;
    void* m_pUploadUserData = nullptr;
  };

  struct AssetStorageOps
  {
    void (*m_pfncDestroyStorage)(void*) noexcept = nullptr;
    bool (*m_pfncUnloadRaw)(void*, core::containers::RawHandle) noexcept = nullptr;
    void (*m_pfncUnloadAll)(void*) noexcept = nullptr;
    uint32_t (*m_pfncLoadedCount)(const void*) noexcept = nullptr;
    bool (*m_pfncIsRawLoaded)(const void*, core::containers::RawHandle) noexcept = nullptr;
  };

  struct StorageSlot
  {
    void* m_pStorage = nullptr;
    AssetStorageOps m_oOps{};
  };

  struct LoaderBinding
  {
    AssetTypeId m_uTypeId = kInvalidAssetTypeId;
    void* m_pLoader = nullptr;
  };

  struct CachedAssetRecord
  {
    AssetTypeId m_uTypeId = kInvalidAssetTypeId;
    core::containers::RawHandle m_hRawHandle = core::containers::RawHandle::Invalid();
  };

  struct SPendingUpload
  {
    AssetTypeId m_uTypeId = kInvalidAssetTypeId;
    AssetID m_uAssetId = kInvalidAssetID;
    core::containers::RawHandle m_hRawHandle = core::containers::RawHandle::Invalid();
    bool m_bDecodeSuccess = false;
    bool m_bIsReload = false;
    void* m_pPayload = nullptr;
    void (*m_pfncApply)(CAssetManager* _pManager, SPendingUpload& _rUpload) noexcept = nullptr;
    void (*m_pfncDestroyPayload)(void* _pPayload) noexcept = nullptr;
  };

  template <typename TAsset>
  struct SDecodeJob
  {
    CAssetManager* m_pManager = nullptr;
    AssetID m_uAssetId = kInvalidAssetID;
    core::containers::RawHandle m_hRawHandle = core::containers::RawHandle::Invalid();
    IAssetLoader<TAsset>* m_pLoader = nullptr;
    bool m_bIsReload = false;
    std::string m_sVirtualPath;
    std::string m_sResolvedPath;
    std::string m_sExtension;
  };

  template <typename TAsset>
  static void DestroyStorageFn(void* _pStorage) noexcept;

  template <typename TAsset>
  static bool UnloadRawFn(void* _pStorage, core::containers::RawHandle _hRawHandle) noexcept;

  template <typename TAsset>
  static void UnloadAllFn(void* _pStorage) noexcept;

  template <typename TAsset>
  static uint32_t LoadedCountFn(const void* _pStorage) noexcept;

  template <typename TAsset>
  static bool IsRawLoadedFn(const void* _pStorage, core::containers::RawHandle _hRawHandle) noexcept;

  template <typename TAsset>
  static void DecodeJobFn(void* _pData, uint32_t _uThreadSlot);

  template <typename TAsset>
  static void ApplyUploadFn(CAssetManager* _pManager, SPendingUpload& _rUpload) noexcept;

  template <typename TAsset>
  static void DestroyPayloadFn(void* _pPayload) noexcept;

  template <typename TAsset>
  [[nodiscard]] TypedAssetStorage<TAsset>& GetOrCreateStorage();

  template <typename TAsset>
  [[nodiscard]] TypedAssetStorage<TAsset>* TryGetStorage() noexcept;

  template <typename TAsset>
  [[nodiscard]] const TypedAssetStorage<TAsset>* TryGetStorage() const noexcept;

  template <typename TAsset>
  [[nodiscard]] std::string CanonicalizeVirtualPathForAsset(std::string_view _sVirtualPath) const
  {
    std::string sNormalized = NormalizeAssetPath(_sVirtualPath);
    if (sNormalized.empty())
    {
      return sNormalized;
    }

    constexpr std::string_view svCookedExt = CookedAssetTraits<TAsset>::kBinaryExtension;
    if (svCookedExt.empty())
    {
      return sNormalized;
    }

    const std::string sExt = ExtractAssetExtension(sNormalized);
    if (sExt == svCookedExt)
    {
      return sNormalized;
    }

    const bool bHasSourceLoader =
        !sExt.empty() && (m_dctExtensionLoaders.find(sExt) != m_dctExtensionLoaders.end());
    if (!m_bPreferCookedAssets && bHasSourceLoader)
    {
      return sNormalized;
    }

    const auto itCookedLoader = m_dctExtensionLoaders.find(std::string(svCookedExt));
    if (itCookedLoader != m_dctExtensionLoaders.end() &&
        itCookedLoader->second.m_uTypeId == AssetType<TAsset>::Id())
    {
      return ReplaceNormalizedAssetExtension(sNormalized, svCookedExt);
    }

    return sNormalized;
  }

  void EnqueuePendingUpload(SPendingUpload&& _rUpload);
  void DiscardPendingUploads() noexcept;
  void DestroyAllStorages() noexcept;

  std::string m_sAssetRoot;
  std::vector<std::string> m_vctSearchRoots;
  const vfs::CVirtualFileSystem* m_pVirtualFileSystem = nullptr;
  bool m_bPreferCookedAssets = false;
  core::jobs::CJobSystem* m_pJobSystem = nullptr;
  core::jobs::SJobCounter m_oAsyncCounter{};
  mutable std::mutex m_oUploadMutex;
  std::deque<SPendingUpload> m_dqPendingUploads;
  std::vector<StorageSlot> m_vctStorages;
  std::unordered_map<std::string, LoaderBinding> m_dctExtensionLoaders;
  std::unordered_map<AssetID, CachedAssetRecord> m_dctIdToRecord;
};

using AssetManager = CAssetManager;

// ============================================================================
// Template implementation
// ============================================================================

template <typename TAsset>
void CAssetManager::DestroyStorageFn(void* _pStorage) noexcept
{
  delete static_cast<TypedAssetStorage<TAsset>*>(_pStorage);
}

template <typename TAsset>
bool CAssetManager::UnloadRawFn(void* _pStorage, core::containers::RawHandle _hRawHandle) noexcept
{
  auto* pStorage = static_cast<TypedAssetStorage<TAsset>*>(_pStorage);
  if (pStorage == nullptr)
  {
    return false;
  }

  const AssetHandle<TAsset> hHandle = AssetHandle<TAsset>::FromRaw(_hRawHandle.Raw());
  AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(hHandle);
  if (pEntry == nullptr)
  {
    return false;
  }

  if (pEntry->m_eState == EAssetState::Loaded && pEntry->m_pLoader != nullptr)
  {
    pEntry->m_pLoader->Unload(pEntry->m_oAsset);
  }

  return pStorage->m_oPool.Destroy(hHandle);
}

template <typename TAsset>
void CAssetManager::UnloadAllFn(void* _pStorage) noexcept
{
  auto* pStorage = static_cast<TypedAssetStorage<TAsset>*>(_pStorage);
  if (pStorage == nullptr)
  {
    return;
  }

  const uint32_t uCount = pStorage->m_oPool.Size();
  AssetEntry<TAsset>* pDense = pStorage->m_oPool.DenseData();
  for (uint32_t uIndex = 0u; uIndex < uCount; ++uIndex)
  {
    if (pDense[uIndex].m_eState == EAssetState::Loaded && pDense[uIndex].m_pLoader != nullptr)
    {
      pDense[uIndex].m_pLoader->Unload(pDense[uIndex].m_oAsset);
    }
  }

  pStorage->m_oPool.Clear();
}

template <typename TAsset>
uint32_t CAssetManager::LoadedCountFn(const void* _pStorage) noexcept
{
  const auto* pStorage = static_cast<const TypedAssetStorage<TAsset>*>(_pStorage);
  if (pStorage == nullptr)
  {
    return 0u;
  }

  uint32_t uLoaded = 0u;
  const uint32_t uCount = pStorage->m_oPool.Size();
  const AssetEntry<TAsset>* pDense = pStorage->m_oPool.DenseData();
  for (uint32_t uIndex = 0u; uIndex < uCount; ++uIndex)
  {
    if (pDense[uIndex].m_eState == EAssetState::Loaded)
    {
      ++uLoaded;
    }
  }
  return uLoaded;
}

template <typename TAsset>
bool CAssetManager::IsRawLoadedFn(const void* _pStorage, core::containers::RawHandle _hRawHandle) noexcept
{
  const auto* pStorage = static_cast<const TypedAssetStorage<TAsset>*>(_pStorage);
  if (pStorage == nullptr)
  {
    return false;
  }

  const AssetHandle<TAsset> hHandle = AssetHandle<TAsset>::FromRaw(_hRawHandle.Raw());
  const AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(hHandle);
  return (pEntry != nullptr) && (pEntry->m_eState == EAssetState::Loaded);
}

template <typename TAsset>
void CAssetManager::DestroyPayloadFn(void* _pPayload) noexcept
{
  delete static_cast<TAsset*>(_pPayload);
}

template <typename TAsset>
void CAssetManager::ApplyUploadFn(CAssetManager* _pManager, SPendingUpload& _rUpload) noexcept
{
  std::unique_ptr<TAsset> pDecoded(static_cast<TAsset*>(_rUpload.m_pPayload));
  _rUpload.m_pPayload = nullptr;

  if (_pManager == nullptr)
  {
    return;
  }

  TypedAssetStorage<TAsset>* pStorage = _pManager->TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return;
  }

  const AssetHandle<TAsset> hHandle = AssetHandle<TAsset>::FromRaw(_rUpload.m_hRawHandle.Raw());
  AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(hHandle);

  if (_rUpload.m_bIsReload)
  {
    // Hot-reload path: entry must remain valid and Loaded; failure rolls back cleanly without touching previous asset.
    if (pEntry == nullptr ||
        pEntry->m_uAssetId != _rUpload.m_uAssetId ||
        pEntry->m_eState != EAssetState::Loaded)
    {
      if (pDecoded != nullptr && pEntry != nullptr && pEntry->m_pLoader != nullptr)
      {
        pEntry->m_pLoader->Unload(*pDecoded);
      }
      return;
    }

    if (!_rUpload.m_bDecodeSuccess || pDecoded == nullptr)
    {
      return;
    }

    (void)_pManager->TrySwapLoadedAsset<typename AssetHandleTraits<TAsset>::TagType, TAsset>(
        hHandle,
        std::move(*pDecoded));
    return;
  }

  if (pEntry == nullptr ||
      pEntry->m_uAssetId != _rUpload.m_uAssetId ||
      pEntry->m_eState != EAssetState::Loading)
  {
    if (pDecoded != nullptr && pEntry != nullptr && pEntry->m_pLoader != nullptr)
    {
      pEntry->m_pLoader->Unload(*pDecoded);
    }
    return;
  }

  if (!_rUpload.m_bDecodeSuccess || pDecoded == nullptr)
  {
    pEntry->m_eState = EAssetState::Failed;
    return;
  }

  pEntry->m_oAsset = std::move(*pDecoded);
  pDecoded.reset();

  const std::string sResolvedPath = _pManager->ResolvePath(pEntry->m_sVirtualPath);
  AssetLoadContext oContext{};
  oContext.m_uAssetId = pEntry->m_uAssetId;
  oContext.m_sVirtualPath = pEntry->m_sVirtualPath;
  oContext.m_sResolvedPath = sResolvedPath;
  oContext.m_sExtension = pEntry->m_sExtension;
  oContext.m_pAssetManager = _pManager;
  oContext.m_pVirtualFileSystem = _pManager->GetVirtualFileSystem();

  bool bUploadOk = true;
  if (pEntry->m_pLoader != nullptr)
  {
    bUploadOk = pEntry->m_pLoader->FinalizeUpload(oContext, pEntry->m_oAsset);
  }

  if (bUploadOk && pStorage->m_pfncUploadCallback != nullptr)
  {
    bUploadOk = pStorage->m_pfncUploadCallback(oContext, pEntry->m_oAsset, pStorage->m_pUploadUserData);
  }

  if (bUploadOk)
  {
    pEntry->m_eState = EAssetState::Loaded;
  }
  else
  {
    if (pEntry->m_pLoader != nullptr)
    {
      pEntry->m_pLoader->Unload(pEntry->m_oAsset);
    }
    pEntry->m_oAsset = TAsset{};
    pEntry->m_eState = EAssetState::Failed;
  }
}

template <typename TAsset>
void CAssetManager::DecodeJobFn(void* _pData, uint32_t _uThreadSlot)
{
  (void)_uThreadSlot;
  std::unique_ptr<SDecodeJob<TAsset>> pJob(static_cast<SDecodeJob<TAsset>*>(_pData));
  if (pJob == nullptr || pJob->m_pManager == nullptr)
  {
    return;
  }

  auto pDecoded = std::make_unique<TAsset>();
  bool bOk = false;
  if (pJob->m_pLoader != nullptr)
  {
    AssetLoadContext oContext{};
    oContext.m_uAssetId = pJob->m_uAssetId;
    oContext.m_sVirtualPath = pJob->m_sVirtualPath;
    oContext.m_sResolvedPath = pJob->m_sResolvedPath;
    oContext.m_sExtension = pJob->m_sExtension;
    oContext.m_pAssetManager = nullptr;
    oContext.m_pVirtualFileSystem = pJob->m_pManager->GetVirtualFileSystem();

    bOk = pJob->m_pLoader->Load(oContext, *pDecoded);
    if (!bOk)
    {
      pJob->m_pLoader->Unload(*pDecoded);
      pDecoded.reset();
    }
  }
  else
  {
    pDecoded.reset();
  }

  SPendingUpload oUpload{};
  oUpload.m_uTypeId = AssetType<TAsset>::Id();
  oUpload.m_uAssetId = pJob->m_uAssetId;
  oUpload.m_hRawHandle = pJob->m_hRawHandle;
  oUpload.m_bDecodeSuccess = bOk;
  oUpload.m_bIsReload = pJob->m_bIsReload;
  oUpload.m_pPayload = pDecoded.release();
  oUpload.m_pfncApply = &ApplyUploadFn<TAsset>;
  oUpload.m_pfncDestroyPayload = &DestroyPayloadFn<TAsset>;

  pJob->m_pManager->EnqueuePendingUpload(std::move(oUpload));
}

template <typename TAsset>
CAssetManager::TypedAssetStorage<TAsset>& CAssetManager::GetOrCreateStorage()
{
  static_assert(std::is_default_constructible_v<TAsset>,
                "CAssetManager requires default-constructible TAsset.");
  static_assert(std::is_move_constructible_v<TAsset> && std::is_move_assignable_v<TAsset>,
                "CAssetManager requires move-constructible and move-assignable TAsset.");
  static_assert(std::is_nothrow_destructible_v<TAsset>,
                "CAssetManager requires nothrow-destructible TAsset.");

  const AssetTypeId uTypeId = AssetType<TAsset>::Id();
  if (uTypeId >= m_vctStorages.size())
  {
    m_vctStorages.resize(static_cast<size_t>(uTypeId) + 1u);
  }

  StorageSlot& rSlot = m_vctStorages[uTypeId];
  if (rSlot.m_pStorage == nullptr)
  {
    rSlot.m_pStorage = new TypedAssetStorage<TAsset>();
    rSlot.m_oOps.m_pfncDestroyStorage = &DestroyStorageFn<TAsset>;
    rSlot.m_oOps.m_pfncUnloadRaw = &UnloadRawFn<TAsset>;
    rSlot.m_oOps.m_pfncUnloadAll = &UnloadAllFn<TAsset>;
    rSlot.m_oOps.m_pfncLoadedCount = &LoadedCountFn<TAsset>;
    rSlot.m_oOps.m_pfncIsRawLoaded = &IsRawLoadedFn<TAsset>;
  }

  return *static_cast<TypedAssetStorage<TAsset>*>(rSlot.m_pStorage);
}

template <typename TAsset>
CAssetManager::TypedAssetStorage<TAsset>* CAssetManager::TryGetStorage() noexcept
{
  const AssetTypeId uTypeId = AssetType<TAsset>::Id();
  if (uTypeId >= m_vctStorages.size())
  {
    return nullptr;
  }

  return static_cast<TypedAssetStorage<TAsset>*>(m_vctStorages[uTypeId].m_pStorage);
}

template <typename TAsset>
const CAssetManager::TypedAssetStorage<TAsset>* CAssetManager::TryGetStorage() const noexcept
{
  const AssetTypeId uTypeId = AssetType<TAsset>::Id();
  if (uTypeId >= m_vctStorages.size())
  {
    return nullptr;
  }

  return static_cast<const TypedAssetStorage<TAsset>*>(m_vctStorages[uTypeId].m_pStorage);
}

template <typename TAsset>
bool CAssetManager::RegisterLoader(
    std::string_view _sExtension,
    std::unique_ptr<IAssetLoader<TAsset>> _pLoader)
{
  return RegisterLoader<TAsset>({_sExtension}, std::move(_pLoader));
}

template <typename TAsset>
bool CAssetManager::RegisterLoader(
    std::initializer_list<std::string_view> _lstExtensions,
    std::unique_ptr<IAssetLoader<TAsset>> _pLoader)
{
  if (_pLoader == nullptr || _lstExtensions.size() == 0u)
  {
    return false;
  }

  std::vector<std::string> vctNormalizedExtensions;
  vctNormalizedExtensions.reserve(_lstExtensions.size());
  for (std::string_view sExt : _lstExtensions)
  {
    std::string sNormalized = NormalizeAssetExtension(sExt);
    if (sNormalized.empty())
    {
      return false;
    }
    vctNormalizedExtensions.push_back(std::move(sNormalized));
  }

  TypedAssetStorage<TAsset>& rStorage = GetOrCreateStorage<TAsset>();
  IAssetLoader<TAsset>* pRawLoader = _pLoader.get();
  rStorage.m_vctOwnedLoaders.push_back(std::move(_pLoader));

  const AssetTypeId uTypeId = AssetType<TAsset>::Id();
  for (const std::string& rExt : vctNormalizedExtensions)
  {
    m_dctExtensionLoaders[rExt] = LoaderBinding{uTypeId, pRawLoader};
  }

  return true;
}

template <typename TAsset>
void CAssetManager::Reserve(uint32_t _uCapacity)
{
  TypedAssetStorage<TAsset>& rStorage = GetOrCreateStorage<TAsset>();
  rStorage.m_oPool.Reserve(_uCapacity);
}

template <typename TAsset>
void CAssetManager::SetUploadCallback(AssetUploadCallback<TAsset> _pfncCallback, void* _pUserData)
{
  TypedAssetStorage<TAsset>& rStorage = GetOrCreateStorage<TAsset>();
  rStorage.m_pfncUploadCallback = _pfncCallback;
  rStorage.m_pUploadUserData = _pUserData;
}

template <typename TAsset>
AssetHandle<TAsset> CAssetManager::Load(
    std::string_view _sVirtualPath,
    EAssetLoadStatus* _pOutStatus)
{
  const auto SetStatus = [_pOutStatus](EAssetLoadStatus _eStatus) noexcept
  {
    if (_pOutStatus != nullptr)
    {
      *_pOutStatus = _eStatus;
    }
  };

  const std::string sNormalizedPath = CanonicalizeVirtualPathForAsset<TAsset>(_sVirtualPath);
  const AssetID uAssetId = HashNormalizedAssetPath(sNormalizedPath);
  if (uAssetId == kInvalidAssetID)
  {
    SetStatus(EAssetLoadStatus::InvalidPath);
    return AssetHandle<TAsset>::Invalid();
  }

  const AssetTypeId uRequestedTypeId = AssetType<TAsset>::Id();

  // Cache hit check.
  const auto itCached = m_dctIdToRecord.find(uAssetId);
  if (itCached != m_dctIdToRecord.end())
  {
    if (itCached->second.m_uTypeId != uRequestedTypeId)
    {
      SetStatus(EAssetLoadStatus::TypeMismatch);
      return AssetHandle<TAsset>::Invalid();
    }

    const AssetHandle<TAsset> hCached = AssetHandle<TAsset>::FromRaw(itCached->second.m_hRawHandle.Raw());
    TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
    AssetEntry<TAsset>* pEntry = (pStorage != nullptr) ? pStorage->m_oPool.TryGet(hCached) : nullptr;
    if (pEntry != nullptr)
    {
      if (pEntry->m_eState == EAssetState::Loading)
      {
        WaitForAsyncLoads();
        FlushPendingUploads();
        pEntry = pStorage->m_oPool.TryGet(hCached);
      }

      if (pEntry != nullptr && pEntry->m_eState == EAssetState::Loaded)
      {
        SetStatus(EAssetLoadStatus::Success);
        return hCached;
      }

      if (pEntry != nullptr && pEntry->m_eState == EAssetState::Failed)
      {
        pStorage->m_oPool.Destroy(hCached);
        m_dctIdToRecord.erase(itCached);
      }
      else if (pEntry == nullptr)
      {
        m_dctIdToRecord.erase(itCached);
      }
      else
      {
        SetStatus(EAssetLoadStatus::LoadFailed);
        return AssetHandle<TAsset>::Invalid();
      }
    }
    else
    {
      // Defensive cleanup if cache entry was ever desynchronized.
      m_dctIdToRecord.erase(itCached);
    }
  }

  // Resolve loader by normalized extension.
  const std::string sExtension = ExtractAssetExtension(sNormalizedPath);
  if (sExtension.empty())
  {
    SetStatus(EAssetLoadStatus::LoaderNotFound);
    return AssetHandle<TAsset>::Invalid();
  }

  const auto itLoader = m_dctExtensionLoaders.find(sExtension);
  if (itLoader == m_dctExtensionLoaders.end())
  {
    SetStatus(EAssetLoadStatus::LoaderNotFound);
    return AssetHandle<TAsset>::Invalid();
  }

  if (itLoader->second.m_uTypeId != uRequestedTypeId || itLoader->second.m_pLoader == nullptr)
  {
    SetStatus(EAssetLoadStatus::TypeMismatch);
    return AssetHandle<TAsset>::Invalid();
  }

  // Keep only a stable pointer to the heap-owned loader across Load() so re-entrant
  // sub-asset Load() calls inside pLoader->Load() cannot invalidate any references.
  auto* pLoader = static_cast<IAssetLoader<TAsset>*>(itLoader->second.m_pLoader);
  const std::string sResolvedPath = ResolvePath(sNormalizedPath);

  AssetLoadContext oContext{};
  oContext.m_uAssetId = uAssetId;
  oContext.m_sVirtualPath = sNormalizedPath;
  oContext.m_sResolvedPath = sResolvedPath;
  oContext.m_sExtension = sExtension;
  oContext.m_pAssetManager = this;
  oContext.m_pVirtualFileSystem = m_pVirtualFileSystem;

  TAsset oLoadedAsset{};
  if (!pLoader->Load(oContext, oLoadedAsset))
  {
    SetStatus(EAssetLoadStatus::LoadFailed);
    return AssetHandle<TAsset>::Invalid();
  }

  // Re-check cache in case a re-entrant load populated the same AssetID.
  const auto itReCheck = m_dctIdToRecord.find(uAssetId);
  if (itReCheck != m_dctIdToRecord.end())
  {
    pLoader->Unload(oLoadedAsset);
    if (itReCheck->second.m_uTypeId != uRequestedTypeId)
    {
      SetStatus(EAssetLoadStatus::TypeMismatch);
      return AssetHandle<TAsset>::Invalid();
    }
    SetStatus(EAssetLoadStatus::Success);
    return AssetHandle<TAsset>::FromRaw(itReCheck->second.m_hRawHandle.Raw());
  }

  TypedAssetStorage<TAsset>& rStorage = GetOrCreateStorage<TAsset>();
  if (!pLoader->FinalizeUpload(oContext, oLoadedAsset) ||
      (rStorage.m_pfncUploadCallback != nullptr &&
       !rStorage.m_pfncUploadCallback(oContext, oLoadedAsset, rStorage.m_pUploadUserData)))
  {
    pLoader->Unload(oLoadedAsset);
    SetStatus(EAssetLoadStatus::LoadFailed);
    return AssetHandle<TAsset>::Invalid();
  }

  AssetEntry<TAsset> oEntry{};
  oEntry.m_uAssetId = uAssetId;
  oEntry.m_sVirtualPath = sNormalizedPath;
  oEntry.m_sExtension = sExtension;
  oEntry.m_pLoader = pLoader;
  oEntry.m_eState = EAssetState::Loaded;
  oEntry.m_oAsset = std::move(oLoadedAsset);

  const AssetHandle<TAsset> hHandle = rStorage.m_oPool.Create(std::move(oEntry));
  if (!hHandle.IsValid())
  {
    pLoader->Unload(oEntry.m_oAsset);
    SetStatus(EAssetLoadStatus::PoolFull);
    return AssetHandle<TAsset>::Invalid();
  }

  m_dctIdToRecord.emplace(uAssetId, CachedAssetRecord{uRequestedTypeId, hHandle.ToRawHandle()});
  SetStatus(EAssetLoadStatus::Success);
  return hHandle;
}

template <typename TAsset>
AssetHandle<TAsset> CAssetManager::LoadAsync(
    std::string_view _sVirtualPath,
    EAssetLoadStatus* _pOutStatus)
{
  const auto SetStatus = [_pOutStatus](EAssetLoadStatus _eStatus) noexcept
  {
    if (_pOutStatus != nullptr)
    {
      *_pOutStatus = _eStatus;
    }
  };

  const std::string sNormalizedPath = CanonicalizeVirtualPathForAsset<TAsset>(_sVirtualPath);
  const AssetID uAssetId = HashNormalizedAssetPath(sNormalizedPath);
  if (uAssetId == kInvalidAssetID)
  {
    SetStatus(EAssetLoadStatus::InvalidPath);
    return AssetHandle<TAsset>::Invalid();
  }

  const AssetTypeId uRequestedTypeId = AssetType<TAsset>::Id();

  // Cache hit check (Loaded or already Loading).
  const auto itCached = m_dctIdToRecord.find(uAssetId);
  if (itCached != m_dctIdToRecord.end())
  {
    if (itCached->second.m_uTypeId != uRequestedTypeId)
    {
      SetStatus(EAssetLoadStatus::TypeMismatch);
      return AssetHandle<TAsset>::Invalid();
    }

    const AssetHandle<TAsset> hCached = AssetHandle<TAsset>::FromRaw(itCached->second.m_hRawHandle.Raw());
    TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
    const AssetEntry<TAsset>* pEntry = (pStorage != nullptr) ? pStorage->m_oPool.TryGet(hCached) : nullptr;
    if (pEntry != nullptr)
    {
      if (pEntry->m_eState == EAssetState::Loading || pEntry->m_eState == EAssetState::Loaded)
      {
        SetStatus(EAssetLoadStatus::Success);
        return hCached;
      }

      // Previous attempt failed: remove stale failed entry and allow retry.
      pStorage->m_oPool.Destroy(hCached);
    }

    m_dctIdToRecord.erase(itCached);
  }

  // Resolve loader by normalized extension.
  const std::string sExtension = ExtractAssetExtension(sNormalizedPath);
  if (sExtension.empty())
  {
    SetStatus(EAssetLoadStatus::LoaderNotFound);
    return AssetHandle<TAsset>::Invalid();
  }

  const auto itLoader = m_dctExtensionLoaders.find(sExtension);
  if (itLoader == m_dctExtensionLoaders.end())
  {
    SetStatus(EAssetLoadStatus::LoaderNotFound);
    return AssetHandle<TAsset>::Invalid();
  }

  if (itLoader->second.m_uTypeId != uRequestedTypeId || itLoader->second.m_pLoader == nullptr)
  {
    SetStatus(EAssetLoadStatus::TypeMismatch);
    return AssetHandle<TAsset>::Invalid();
  }

  auto* pLoader = static_cast<IAssetLoader<TAsset>*>(itLoader->second.m_pLoader);
  const std::string sResolvedPath = ResolvePath(sNormalizedPath);

  TypedAssetStorage<TAsset>& rStorage = GetOrCreateStorage<TAsset>();
  AssetEntry<TAsset> oEntry{};
  oEntry.m_uAssetId = uAssetId;
  oEntry.m_sVirtualPath = sNormalizedPath;
  oEntry.m_sExtension = sExtension;
  oEntry.m_pLoader = pLoader;
  oEntry.m_eState = EAssetState::Loading;

  const AssetHandle<TAsset> hHandle = rStorage.m_oPool.Create(std::move(oEntry));
  if (!hHandle.IsValid())
  {
    SetStatus(EAssetLoadStatus::PoolFull);
    return AssetHandle<TAsset>::Invalid();
  }

  m_dctIdToRecord.emplace(uAssetId, CachedAssetRecord{uRequestedTypeId, hHandle.ToRawHandle()});

  auto pJob = std::make_unique<SDecodeJob<TAsset>>();
  pJob->m_pManager = this;
  pJob->m_uAssetId = uAssetId;
  pJob->m_hRawHandle = hHandle.ToRawHandle();
  pJob->m_pLoader = pLoader;
  pJob->m_sVirtualPath = sNormalizedPath;
  pJob->m_sResolvedPath = sResolvedPath;
  pJob->m_sExtension = sExtension;

  if (m_pJobSystem != nullptr && m_pJobSystem->IsInitialized())
  {
    m_pJobSystem->Submit(&DecodeJobFn<TAsset>, pJob.release(), &m_oAsyncCounter);
  }
  else
  {
    // Safe fallback when no initialized CJobSystem is attached: decode inline and queue
    // for main-thread FlushPendingUploads().
    DecodeJobFn<TAsset>(pJob.release(), 0u);
  }

  SetStatus(EAssetLoadStatus::Success);
  return hHandle;
}

template <typename TTag, typename TAsset>
bool CAssetManager::ReloadAsync(
    core::containers::Handle<TTag> _hAsset,
    EAssetLoadStatus* _pOutStatus)
{
  const auto SetStatus = [_pOutStatus](EAssetLoadStatus _eStatus) noexcept
  {
    if (_pOutStatus != nullptr)
    {
      *_pOutStatus = _eStatus;
    }
  };

  TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    SetStatus(EAssetLoadStatus::LoadFailed);
    return false;
  }

  AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  if (pEntry == nullptr || pEntry->m_eState != EAssetState::Loaded)
  {
    SetStatus(EAssetLoadStatus::LoadFailed);
    return false;
  }

  if (pEntry->m_pLoader == nullptr)
  {
    SetStatus(EAssetLoadStatus::LoaderNotFound);
    return false;
  }

  const std::string sResolvedPath = ResolvePath(pEntry->m_sVirtualPath);
  auto pJob = std::make_unique<SDecodeJob<TAsset>>();
  pJob->m_pManager = this;
  pJob->m_uAssetId = pEntry->m_uAssetId;
  pJob->m_hRawHandle = _hAsset.ToRawHandle();
  pJob->m_pLoader = pEntry->m_pLoader;
  pJob->m_bIsReload = true;
  pJob->m_sVirtualPath = pEntry->m_sVirtualPath;
  pJob->m_sResolvedPath = sResolvedPath;
  pJob->m_sExtension = pEntry->m_sExtension;

  if (m_pJobSystem != nullptr && m_pJobSystem->IsInitialized())
  {
    m_pJobSystem->Submit(&DecodeJobFn<TAsset>, pJob.release(), &m_oAsyncCounter);
  }
  else
  {
    DecodeJobFn<TAsset>(pJob.release(), 0u);
  }

  SetStatus(EAssetLoadStatus::Success);
  return true;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
bool CAssetManager::ReloadAsync(
    AssetHandle<TAsset> _hAsset,
    EAssetLoadStatus* _pOutStatus)
{
  return ReloadAsync<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset, _pOutStatus);
}

template <typename TTag, typename TAsset>
bool CAssetManager::TrySwapLoadedAsset(
    core::containers::Handle<TTag> _hAsset,
    TAsset&& _rNewAsset) noexcept
{
  TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return false;
  }

  AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  if (pEntry == nullptr || pEntry->m_eState != EAssetState::Loaded)
  {
    return false;
  }

  const std::string sResolvedPath = ResolvePath(pEntry->m_sVirtualPath);
  AssetLoadContext oContext{};
  oContext.m_uAssetId = pEntry->m_uAssetId;
  oContext.m_sVirtualPath = pEntry->m_sVirtualPath;
  oContext.m_sResolvedPath = sResolvedPath;
  oContext.m_sExtension = pEntry->m_sExtension;
  oContext.m_pAssetManager = this;
  oContext.m_pVirtualFileSystem = m_pVirtualFileSystem;

  bool bUploadOk = true;
  if (pEntry->m_pLoader != nullptr)
  {
    bUploadOk = pEntry->m_pLoader->FinalizeUpload(oContext, _rNewAsset);
  }

  if (bUploadOk && pStorage->m_pfncUploadCallback != nullptr)
  {
    bUploadOk = pStorage->m_pfncUploadCallback(oContext, _rNewAsset, pStorage->m_pUploadUserData);
  }

  if (!bUploadOk)
  {
    if (pEntry->m_pLoader != nullptr)
    {
      pEntry->m_pLoader->Unload(_rNewAsset);
    }
    return false;
  }

  if (pEntry->m_pLoader != nullptr)
  {
    pEntry->m_pLoader->OnBeforeHotSwap(pEntry->m_oAsset, _rNewAsset);
  }

  TAsset oPreviousAsset = std::move(pEntry->m_oAsset);
  pEntry->m_oAsset = std::move(_rNewAsset);

  if (pEntry->m_pLoader != nullptr)
  {
    pEntry->m_pLoader->Unload(oPreviousAsset);
  }

  return true;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
bool CAssetManager::TrySwapLoadedAsset(
    AssetHandle<TAsset> _hAsset,
    TAsset&& _rNewAsset) noexcept
{
  return TrySwapLoadedAsset<typename AssetHandleTraits<TAsset>::TagType, TAsset>(
      _hAsset,
      std::move(_rNewAsset));
}

template <typename TTag, typename TAsset>
TAsset* CAssetManager::Get(core::containers::Handle<TTag> _hAsset) noexcept
{
  TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return nullptr;
  }

  AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  return (pEntry != nullptr && pEntry->m_eState == EAssetState::Loaded) ? &pEntry->m_oAsset : nullptr;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
TAsset* CAssetManager::Get(AssetHandle<TAsset> _hAsset) noexcept
{
  return Get<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TTag, typename TAsset>
const TAsset* CAssetManager::Get(core::containers::Handle<TTag> _hAsset) const noexcept
{
  const TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return nullptr;
  }

  const AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  return (pEntry != nullptr && pEntry->m_eState == EAssetState::Loaded) ? &pEntry->m_oAsset : nullptr;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
const TAsset* CAssetManager::Get(AssetHandle<TAsset> _hAsset) const noexcept
{
  return Get<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TTag, typename TAsset>
EAssetState CAssetManager::GetAssetState(core::containers::Handle<TTag> _hAsset) const noexcept
{
  const TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return EAssetState::Unloaded;
  }

  const AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  return (pEntry != nullptr) ? pEntry->m_eState : EAssetState::Unloaded;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
EAssetState CAssetManager::GetAssetState(AssetHandle<TAsset> _hAsset) const noexcept
{
  return GetAssetState<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TTag, typename TAsset>
bool CAssetManager::IsLoading(core::containers::Handle<TTag> _hAsset) const noexcept
{
  return GetAssetState<TTag, TAsset>(_hAsset) == EAssetState::Loading;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
bool CAssetManager::IsLoading(AssetHandle<TAsset> _hAsset) const noexcept
{
  return IsLoading<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TTag, typename TAsset>
bool CAssetManager::IsFailed(core::containers::Handle<TTag> _hAsset) const noexcept
{
  return GetAssetState<TTag, TAsset>(_hAsset) == EAssetState::Failed;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
bool CAssetManager::IsFailed(AssetHandle<TAsset> _hAsset) const noexcept
{
  return IsFailed<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TTag, typename TAsset>
bool CAssetManager::IsLoaded(core::containers::Handle<TTag> _hAsset) const noexcept
{
  return GetAssetState<TTag, TAsset>(_hAsset) == EAssetState::Loaded;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
bool CAssetManager::IsLoaded(AssetHandle<TAsset> _hAsset) const noexcept
{
  return IsLoaded<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TAsset>
AssetHandle<TAsset> CAssetManager::FindHandle(AssetID _uAssetId) const noexcept
{
  if (_uAssetId == kInvalidAssetID)
  {
    return AssetHandle<TAsset>::Invalid();
  }

  const auto itCached = m_dctIdToRecord.find(_uAssetId);
  if (itCached == m_dctIdToRecord.end() || itCached->second.m_uTypeId != AssetType<TAsset>::Id())
  {
    return AssetHandle<TAsset>::Invalid();
  }

  const AssetHandle<TAsset> hHandle = AssetHandle<TAsset>::FromRaw(itCached->second.m_hRawHandle.Raw());
  const EAssetState eState = GetAssetState<TAsset>(hHandle);
  return (eState == EAssetState::Loaded || eState == EAssetState::Loading)
             ? hHandle
             : AssetHandle<TAsset>::Invalid();
}

template <typename TAsset>
AssetHandle<TAsset> CAssetManager::FindHandle(std::string_view _sVirtualPath) const
{
  return FindHandle<TAsset>(HashNormalizedAssetPath(CanonicalizeVirtualPathForAsset<TAsset>(_sVirtualPath)));
}

template <typename TTag, typename TAsset>
AssetID CAssetManager::GetAssetId(core::containers::Handle<TTag> _hAsset) const noexcept
{
  const TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return kInvalidAssetID;
  }

  const AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  return (pEntry != nullptr) ? pEntry->m_uAssetId : kInvalidAssetID;
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
AssetID CAssetManager::GetAssetId(AssetHandle<TAsset> _hAsset) const noexcept
{
  return GetAssetId<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TTag, typename TAsset>
std::string_view CAssetManager::GetVirtualPath(core::containers::Handle<TTag> _hAsset) const noexcept
{
  const TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return {};
  }

  const AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  return (pEntry != nullptr) ? std::string_view{pEntry->m_sVirtualPath} : std::string_view{};
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
std::string_view CAssetManager::GetVirtualPath(AssetHandle<TAsset> _hAsset) const noexcept
{
  return GetVirtualPath<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TTag, typename TAsset>
bool CAssetManager::Unload(core::containers::Handle<TTag> _hAsset) noexcept
{
  TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  if (pStorage == nullptr)
  {
    return false;
  }

  AssetEntry<TAsset>* pEntry = pStorage->m_oPool.TryGet(_hAsset);
  if (pEntry == nullptr)
  {
    return false;
  }

  const AssetID uAssetId = pEntry->m_uAssetId;
  if (pEntry->m_eState == EAssetState::Loaded && pEntry->m_pLoader != nullptr)
  {
    pEntry->m_pLoader->Unload(pEntry->m_oAsset);
  }

  m_dctIdToRecord.erase(uAssetId);
  return pStorage->m_oPool.Destroy(_hAsset);
}

template <typename TAsset,
          std::enable_if_t<!std::is_same_v<TAsset, typename AssetHandleTraits<TAsset>::TagType>, int>>
bool CAssetManager::Unload(AssetHandle<TAsset> _hAsset) noexcept
{
  return Unload<typename AssetHandleTraits<TAsset>::TagType, TAsset>(_hAsset);
}

template <typename TAsset>
uint32_t CAssetManager::LoadedCount() const noexcept
{
  const TypedAssetStorage<TAsset>* pStorage = TryGetStorage<TAsset>();
  return LoadedCountFn<TAsset>(pStorage);
}

} // namespace assets
