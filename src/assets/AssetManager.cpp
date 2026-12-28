#include "assets/AssetManager.h"

namespace assets
{

CAssetManager::~CAssetManager() noexcept
{
  WaitForAsyncLoads();
  DiscardPendingUploads();
  UnloadAll();
  DestroyAllStorages();
}

CAssetManager::CAssetManager(CAssetManager&& _oOther) noexcept
{
  _oOther.WaitForAsyncLoads();

  m_sAssetRoot = std::move(_oOther.m_sAssetRoot);
  m_pJobSystem = _oOther.m_pJobSystem;
  {
    std::lock_guard<std::mutex> oLock(_oOther.m_oUploadMutex);
    m_dqPendingUploads = std::move(_oOther.m_dqPendingUploads);
    _oOther.m_dqPendingUploads.clear();
  }
  m_vctStorages = std::move(_oOther.m_vctStorages);
  m_dctExtensionLoaders = std::move(_oOther.m_dctExtensionLoaders);
  m_dctIdToRecord = std::move(_oOther.m_dctIdToRecord);

  _oOther.m_pJobSystem = nullptr;
  _oOther.m_vctStorages.clear();
  _oOther.m_dctExtensionLoaders.clear();
  _oOther.m_dctIdToRecord.clear();
}

CAssetManager& CAssetManager::operator=(CAssetManager&& _oOther) noexcept
{
  if (this != &_oOther)
  {
    WaitForAsyncLoads();
    DiscardPendingUploads();
    UnloadAll();
    DestroyAllStorages();

    _oOther.WaitForAsyncLoads();

    m_sAssetRoot = std::move(_oOther.m_sAssetRoot);
    m_pJobSystem = _oOther.m_pJobSystem;
    {
      std::lock_guard<std::mutex> oLock(_oOther.m_oUploadMutex);
      m_dqPendingUploads = std::move(_oOther.m_dqPendingUploads);
      _oOther.m_dqPendingUploads.clear();
    }
    m_vctStorages = std::move(_oOther.m_vctStorages);
    m_dctExtensionLoaders = std::move(_oOther.m_dctExtensionLoaders);
    m_dctIdToRecord = std::move(_oOther.m_dctIdToRecord);

    _oOther.m_pJobSystem = nullptr;
    _oOther.m_vctStorages.clear();
    _oOther.m_dctExtensionLoaders.clear();
    _oOther.m_dctIdToRecord.clear();
  }
  return *this;
}

void CAssetManager::SetAssetRoot(std::string_view _sRootPath)
{
  m_sAssetRoot.assign(_sRootPath.begin(), _sRootPath.end());
  for (char& rCh : m_sAssetRoot)
  {
    if (rCh == '\\')
    {
      rCh = '/';
    }
  }

  while (!m_sAssetRoot.empty() && m_sAssetRoot.back() == '/')
  {
    m_sAssetRoot.pop_back();
  }
}

std::string_view CAssetManager::GetAssetRoot() const noexcept
{
  return m_sAssetRoot;
}

std::string CAssetManager::ResolvePath(std::string_view _sVirtualPath) const
{
  const std::string sNormalized = NormalizeAssetPath(_sVirtualPath);
  if (sNormalized.empty())
  {
    return {};
  }

  if (m_sAssetRoot.empty())
  {
    return sNormalized;
  }

  std::string sResolved;
  sResolved.reserve(m_sAssetRoot.size() + 1u + sNormalized.size());
  sResolved.append(m_sAssetRoot);
  sResolved.push_back('/');
  sResolved.append(sNormalized);
  return sResolved;
}

void CAssetManager::SetJobSystem(core::jobs::CJobSystem* _pJobSystem) noexcept
{
  m_pJobSystem = _pJobSystem;
}

core::jobs::CJobSystem* CAssetManager::GetJobSystem() const noexcept
{
  return m_pJobSystem;
}

uint32_t CAssetManager::FlushPendingUploads(uint32_t _uMaxUploads) noexcept
{
  if (_uMaxUploads == 0u)
  {
    return 0u;
  }

  std::vector<SPendingUpload> vctBatch;
  {
    std::lock_guard<std::mutex> oLock(m_oUploadMutex);
    const size_t uAvailable = m_dqPendingUploads.size();
    const size_t uCount = (static_cast<size_t>(_uMaxUploads) < uAvailable)
                              ? static_cast<size_t>(_uMaxUploads)
                              : uAvailable;
    vctBatch.reserve(uCount);
    for (size_t uIndex = 0u; uIndex < uCount; ++uIndex)
    {
      vctBatch.push_back(std::move(m_dqPendingUploads.front()));
      m_dqPendingUploads.pop_front();
    }
  }

  for (SPendingUpload& rUpload : vctBatch)
  {
    if (rUpload.m_pfncApply != nullptr)
    {
      rUpload.m_pfncApply(this, rUpload);
    }
    if (rUpload.m_pPayload != nullptr && rUpload.m_pfncDestroyPayload != nullptr)
    {
      rUpload.m_pfncDestroyPayload(rUpload.m_pPayload);
      rUpload.m_pPayload = nullptr;
    }
  }

  return static_cast<uint32_t>(vctBatch.size());
}

void CAssetManager::WaitForAsyncLoads() noexcept
{
  if (m_pJobSystem != nullptr && m_pJobSystem->IsInitialized())
  {
    m_pJobSystem->Wait(m_oAsyncCounter);
  }
}

uint32_t CAssetManager::PendingUploadCount() const noexcept
{
  std::lock_guard<std::mutex> oLock(m_oUploadMutex);
  return static_cast<uint32_t>(m_dqPendingUploads.size());
}

uint32_t CAssetManager::InFlightDecodeCount() const noexcept
{
  const int32_t iPending = m_oAsyncCounter.m_iPending.load(std::memory_order_acquire);
  return (iPending > 0) ? static_cast<uint32_t>(iPending) : 0u;
}

uint32_t CAssetManager::PendingAsyncCount() const noexcept
{
  return InFlightDecodeCount() + PendingUploadCount();
}

void CAssetManager::EnqueuePendingUpload(SPendingUpload&& _rUpload)
{
  std::lock_guard<std::mutex> oLock(m_oUploadMutex);
  m_dqPendingUploads.push_back(std::move(_rUpload));
}

void CAssetManager::DiscardPendingUploads() noexcept
{
  std::deque<SPendingUpload> dqLocal;
  {
    std::lock_guard<std::mutex> oLock(m_oUploadMutex);
    dqLocal.swap(m_dqPendingUploads);
  }

  for (SPendingUpload& rUpload : dqLocal)
  {
    if (rUpload.m_pPayload != nullptr && rUpload.m_pfncDestroyPayload != nullptr)
    {
      rUpload.m_pfncDestroyPayload(rUpload.m_pPayload);
      rUpload.m_pPayload = nullptr;
    }
  }
}

bool CAssetManager::UnregisterLoader(std::string_view _sExtension)
{
  const std::string sNormalized = NormalizeAssetExtension(_sExtension);
  if (sNormalized.empty())
  {
    return false;
  }

  return m_dctExtensionLoaders.erase(sNormalized) > 0u;
}

bool CAssetManager::HasLoaderForExtension(std::string_view _sExtension) const
{
  const std::string sNormalized = NormalizeAssetExtension(_sExtension);
  if (sNormalized.empty())
  {
    return false;
  }

  return m_dctExtensionLoaders.find(sNormalized) != m_dctExtensionLoaders.end();
}

AssetTypeId CAssetManager::GetLoaderAssetType(std::string_view _sExtension) const
{
  const std::string sNormalized = NormalizeAssetExtension(_sExtension);
  if (sNormalized.empty())
  {
    return kInvalidAssetTypeId;
  }

  const auto itLoader = m_dctExtensionLoaders.find(sNormalized);
  return (itLoader != m_dctExtensionLoaders.end()) ? itLoader->second.m_uTypeId : kInvalidAssetTypeId;
}

uint32_t CAssetManager::RegisteredLoaderExtensionCount() const noexcept
{
  return static_cast<uint32_t>(m_dctExtensionLoaders.size());
}

bool CAssetManager::IsLoaded(AssetID _uAssetId) const noexcept
{
  if (_uAssetId == kInvalidAssetID)
  {
    return false;
  }

  const auto itRecord = m_dctIdToRecord.find(_uAssetId);
  if (itRecord == m_dctIdToRecord.end())
  {
    return false;
  }

  const CachedAssetRecord& rRecord = itRecord->second;
  if (rRecord.m_uTypeId >= m_vctStorages.size())
  {
    return false;
  }

  const StorageSlot& rSlot = m_vctStorages[rRecord.m_uTypeId];
  if (rSlot.m_pStorage == nullptr || rSlot.m_oOps.m_pfncIsRawLoaded == nullptr)
  {
    return false;
  }

  return rSlot.m_oOps.m_pfncIsRawLoaded(rSlot.m_pStorage, rRecord.m_hRawHandle);
}

bool CAssetManager::UnloadById(AssetID _uAssetId) noexcept
{
  if (_uAssetId == kInvalidAssetID)
  {
    return false;
  }

  const auto itRecord = m_dctIdToRecord.find(_uAssetId);
  if (itRecord == m_dctIdToRecord.end())
  {
    return false;
  }

  const CachedAssetRecord oRecord = itRecord->second;
  m_dctIdToRecord.erase(itRecord);

  if (oRecord.m_uTypeId >= m_vctStorages.size())
  {
    return false;
  }

  StorageSlot& rSlot = m_vctStorages[oRecord.m_uTypeId];
  if (rSlot.m_pStorage == nullptr || rSlot.m_oOps.m_pfncUnloadRaw == nullptr)
  {
    return false;
  }

  return rSlot.m_oOps.m_pfncUnloadRaw(rSlot.m_pStorage, oRecord.m_hRawHandle);
}

void CAssetManager::UnloadAll() noexcept
{
  WaitForAsyncLoads();
  DiscardPendingUploads();

  for (StorageSlot& rSlot : m_vctStorages)
  {
    if (rSlot.m_pStorage != nullptr && rSlot.m_oOps.m_pfncUnloadAll != nullptr)
    {
      rSlot.m_oOps.m_pfncUnloadAll(rSlot.m_pStorage);
    }
  }

  m_dctIdToRecord.clear();
}

uint32_t CAssetManager::TotalLoadedCount() const noexcept
{
  uint32_t uTotal = 0u;
  for (const StorageSlot& rSlot : m_vctStorages)
  {
    if (rSlot.m_pStorage != nullptr && rSlot.m_oOps.m_pfncLoadedCount != nullptr)
    {
      uTotal += rSlot.m_oOps.m_pfncLoadedCount(rSlot.m_pStorage);
    }
  }
  return uTotal;
}

bool CAssetManager::IsEmpty() const noexcept
{
  return TotalLoadedCount() == 0u;
}

void CAssetManager::DestroyAllStorages() noexcept
{
  for (StorageSlot& rSlot : m_vctStorages)
  {
    if (rSlot.m_pStorage != nullptr && rSlot.m_oOps.m_pfncDestroyStorage != nullptr)
    {
      rSlot.m_oOps.m_pfncDestroyStorage(rSlot.m_pStorage);
      rSlot.m_pStorage = nullptr;
    }
  }

  m_vctStorages.clear();
  m_dctExtensionLoaders.clear();
}

} // namespace assets
