#include "assets/AssetManager.h"

namespace assets
{

CAssetManager::~CAssetManager() noexcept
{
  UnloadAll();
  DestroyAllStorages();
}

CAssetManager::CAssetManager(CAssetManager&& _oOther) noexcept
  : m_sAssetRoot(std::move(_oOther.m_sAssetRoot))
  , m_vctStorages(std::move(_oOther.m_vctStorages))
  , m_dctExtensionLoaders(std::move(_oOther.m_dctExtensionLoaders))
  , m_dctIdToRecord(std::move(_oOther.m_dctIdToRecord))
{
  _oOther.m_vctStorages.clear();
  _oOther.m_dctExtensionLoaders.clear();
  _oOther.m_dctIdToRecord.clear();
}

CAssetManager& CAssetManager::operator=(CAssetManager&& _oOther) noexcept
{
  if (this != &_oOther)
  {
    UnloadAll();
    DestroyAllStorages();

    m_sAssetRoot = std::move(_oOther.m_sAssetRoot);
    m_vctStorages = std::move(_oOther.m_vctStorages);
    m_dctExtensionLoaders = std::move(_oOther.m_dctExtensionLoaders);
    m_dctIdToRecord = std::move(_oOther.m_dctIdToRecord);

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

  return m_dctIdToRecord.find(_uAssetId) != m_dctIdToRecord.end();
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
