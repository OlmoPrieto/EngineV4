#include "psy/PsyHotReloader.h"

#include <cmath>
#include <filesystem>
#include <system_error>

namespace psy
{

namespace
{

[[nodiscard]] bool ReadFileMetadata(
    const std::string& _rsPath,
    std::filesystem::file_time_type& _roOutWriteTime,
    uint64_t& _ruOutFileSize) noexcept
{
  if (_rsPath.empty())
  {
    return false;
  }

  const std::filesystem::path oPath(_rsPath);
  std::error_code oTimeEc{};
  const std::filesystem::file_time_type oWriteTime = std::filesystem::last_write_time(oPath, oTimeEc);
  if (oTimeEc)
  {
    return false;
  }

  std::error_code oSizeEc{};
  const uintmax_t uFileSize = std::filesystem::file_size(oPath, oSizeEc);
  if (oSizeEc)
  {
    return false;
  }

  _roOutWriteTime = oWriteTime;
  _ruOutFileSize = static_cast<uint64_t>(uFileSize);
  return true;
}

} // namespace

bool CPsyHotReloader::Initialize(
    assets::CAssetManager* _pAssetManager,
    const SPsyHotReloaderConfig& _roConfig) noexcept
{
  Shutdown();

  if (_pAssetManager == nullptr)
  {
    return false;
  }

  m_pAssetManager = _pAssetManager;
  m_oConfig = _roConfig;
  return true;
}

void CPsyHotReloader::Shutdown() noexcept
{
  m_vctWatches.clear();
  m_pAssetManager = nullptr;
  m_fPollAccumulator = 0.0f;
  m_uReloadsTriggered = 0u;
  m_uReloadsSucceeded = 0u;
  m_uReloadsRolledBack = 0u;
}

bool CPsyHotReloader::Watch(ParticleSystemAssetHandle _hAsset)
{
  if ((m_pAssetManager == nullptr) || !_hAsset.IsValid() || !m_pAssetManager->IsLoaded(_hAsset))
  {
    return false;
  }

  const CParticleSystemAsset* pAsset = m_pAssetManager->Get(_hAsset);
  if (pAsset == nullptr)
  {
    return false;
  }

  const std::string_view svVirtualPath = m_pAssetManager->GetVirtualPath(_hAsset);
  const std::string sResolvedPath = m_pAssetManager->ResolvePath(svVirtualPath);

  std::filesystem::file_time_type oWriteTime{};
  uint64_t uFileSize = 0ULL;
  const bool bHasMetadata = ReadFileMetadata(sResolvedPath, oWriteTime, uFileSize);

  for (SWatchEntry& roEntry : m_vctWatches)
  {
    if (roEntry.m_hAsset == _hAsset)
    {
      roEntry.m_sResolvedPath = sResolvedPath;
      roEntry.m_oLastWriteTime = oWriteTime;
      roEntry.m_uLastFileSize = uFileSize;
      roEntry.m_bHasFileMetadata = bHasMetadata;
      roEntry.m_uLastObservedVersion = pAsset->GetContentVersion();
      return true;
    }
  }

  SWatchEntry oEntry{};
  oEntry.m_hAsset = _hAsset;
  oEntry.m_sResolvedPath = sResolvedPath;
  oEntry.m_oLastWriteTime = oWriteTime;
  oEntry.m_uLastFileSize = uFileSize;
  oEntry.m_uLastObservedVersion = pAsset->GetContentVersion();
  oEntry.m_uVersionBeforeReload = oEntry.m_uLastObservedVersion;
  oEntry.m_bHasFileMetadata = bHasMetadata;
  oEntry.m_bReloadInFlight = false;
  m_vctWatches.push_back(std::move(oEntry));
  return true;
}

bool CPsyHotReloader::Unwatch(ParticleSystemAssetHandle _hAsset) noexcept
{
  for (auto it = m_vctWatches.begin(); it != m_vctWatches.end(); ++it)
  {
    if (it->m_hAsset == _hAsset)
    {
      m_vctWatches.erase(it);
      return true;
    }
  }
  return false;
}

void CPsyHotReloader::ClearWatches() noexcept
{
  m_vctWatches.clear();
}

bool CPsyHotReloader::IsWatching(ParticleSystemAssetHandle _hAsset) const noexcept
{
  for (const SWatchEntry& roEntry : m_vctWatches)
  {
    if (roEntry.m_hAsset == _hAsset)
    {
      return true;
    }
  }
  return false;
}

bool CPsyHotReloader::TriggerReloadNow(ParticleSystemAssetHandle _hAsset)
{
  if ((m_pAssetManager == nullptr) || !_hAsset.IsValid() || !m_pAssetManager->IsLoaded(_hAsset))
  {
    return false;
  }

  SWatchEntry* pTargetEntry = nullptr;
  for (SWatchEntry& roEntry : m_vctWatches)
  {
    if (roEntry.m_hAsset == _hAsset)
    {
      pTargetEntry = &roEntry;
      break;
    }
  }

  if (pTargetEntry == nullptr)
  {
    if (!Watch(_hAsset))
    {
      return false;
    }
    pTargetEntry = &m_vctWatches.back();
  }

  if (pTargetEntry->m_bReloadInFlight)
  {
    return false;
  }

  const CParticleSystemAsset* pAsset = m_pAssetManager->Get(_hAsset);
  if (pAsset == nullptr)
  {
    return false;
  }

  std::filesystem::file_time_type oWriteTime{};
  uint64_t uFileSize = 0ULL;
  if (ReadFileMetadata(pTargetEntry->m_sResolvedPath, oWriteTime, uFileSize))
  {
    pTargetEntry->m_oLastWriteTime = oWriteTime;
    pTargetEntry->m_uLastFileSize = uFileSize;
    pTargetEntry->m_bHasFileMetadata = true;
  }

  pTargetEntry->m_uVersionBeforeReload = pAsset->GetContentVersion();
  if (!m_pAssetManager->ReloadAsync(_hAsset))
  {
    return false;
  }

  pTargetEntry->m_bReloadInFlight = true;
  ++m_uReloadsTriggered;
  return true;
}

uint32_t CPsyHotReloader::Poll(
    float _fDeltaSeconds,
    bool _bForcePollNow,
    std::vector<SPsyHotReloadEvent>* _pOutEvents)
{
  if (m_pAssetManager == nullptr)
  {
    return 0u;
  }

  if (std::isfinite(_fDeltaSeconds) && (_fDeltaSeconds > 0.0f))
  {
    m_fPollAccumulator += _fDeltaSeconds;
  }

  const bool bShouldScanFiles =
      _bForcePollNow ||
      (m_oConfig.m_fPollIntervalSeconds <= 0.0f) ||
      (m_fPollAccumulator >= m_oConfig.m_fPollIntervalSeconds);

  if (bShouldScanFiles)
  {
    m_fPollAccumulator = 0.0f;

    for (SWatchEntry& roEntry : m_vctWatches)
    {
      if (roEntry.m_bReloadInFlight || !m_pAssetManager->IsLoaded(roEntry.m_hAsset))
      {
        continue;
      }

      std::filesystem::file_time_type oWriteTime{};
      uint64_t uFileSize = 0ULL;
      if (!ReadFileMetadata(roEntry.m_sResolvedPath, oWriteTime, uFileSize))
      {
        continue;
      }

      const bool bModified =
          !roEntry.m_bHasFileMetadata ||
          (oWriteTime != roEntry.m_oLastWriteTime) ||
          (uFileSize != roEntry.m_uLastFileSize);

      if (!bModified)
      {
        continue;
      }

      roEntry.m_oLastWriteTime = oWriteTime;
      roEntry.m_uLastFileSize = uFileSize;
      roEntry.m_bHasFileMetadata = true;

      const CParticleSystemAsset* pAsset = m_pAssetManager->Get(roEntry.m_hAsset);
      roEntry.m_uVersionBeforeReload =
          (pAsset != nullptr) ? pAsset->GetContentVersion() : roEntry.m_uLastObservedVersion;

      if (m_pAssetManager->ReloadAsync(roEntry.m_hAsset))
      {
        roEntry.m_bReloadInFlight = true;
        ++m_uReloadsTriggered;
      }
    }
  }

  if (m_oConfig.m_bFlushUploadsOnPoll)
  {
    (void)m_pAssetManager->FlushPendingUploads();
  }

  const bool bAllAsyncSettled = (m_pAssetManager->PendingAsyncCount() == 0u);
  uint32_t uCompletedCount = 0u;

  for (SWatchEntry& roEntry : m_vctWatches)
  {
    if (!roEntry.m_bReloadInFlight)
    {
      continue;
    }

    const CParticleSystemAsset* pAsset = m_pAssetManager->Get(roEntry.m_hAsset);
    if (pAsset == nullptr)
    {
      roEntry.m_bReloadInFlight = false;
      continue;
    }

    const uint32_t uCurrentVersion = pAsset->GetContentVersion();
    const bool bVersionAdvanced = (uCurrentVersion != roEntry.m_uVersionBeforeReload);

    if (!bVersionAdvanced && !bAllAsyncSettled)
    {
      continue;
    }

    roEntry.m_bReloadInFlight = false;
    roEntry.m_uLastObservedVersion = uCurrentVersion;

    SPsyHotReloadEvent oEvent{};
    oEvent.m_hAsset = roEntry.m_hAsset;
    oEvent.m_uPreviousVersion = roEntry.m_uVersionBeforeReload;
    oEvent.m_uCurrentVersion = uCurrentVersion;
    if (bVersionAdvanced)
    {
      oEvent.m_eOutcome = EPsyHotReloadOutcome::Succeeded;
      ++m_uReloadsSucceeded;
    }
    else
    {
      oEvent.m_eOutcome = EPsyHotReloadOutcome::RolledBack;
      ++m_uReloadsRolledBack;
    }

    if (_pOutEvents != nullptr)
    {
      _pOutEvents->push_back(oEvent);
    }
    if (m_pfncCallback != nullptr)
    {
      m_pfncCallback(oEvent, m_pCallbackUserData);
    }
    ++uCompletedCount;
  }

  return uCompletedCount;
}

uint32_t CPsyHotReloader::WaitAndFlushPendingReloads(
    std::vector<SPsyHotReloadEvent>* _pOutEvents)
{
  if (m_pAssetManager == nullptr)
  {
    return 0u;
  }

  m_pAssetManager->WaitForAsyncLoads();
  (void)m_pAssetManager->FlushPendingUploads();

  uint32_t uCompletedCount = 0u;
  for (SWatchEntry& roEntry : m_vctWatches)
  {
    if (!roEntry.m_bReloadInFlight)
    {
      continue;
    }

    roEntry.m_bReloadInFlight = false;

    const CParticleSystemAsset* pAsset = m_pAssetManager->Get(roEntry.m_hAsset);
    if (pAsset == nullptr)
    {
      continue;
    }

    const uint32_t uCurrentVersion = pAsset->GetContentVersion();
    roEntry.m_uLastObservedVersion = uCurrentVersion;

    SPsyHotReloadEvent oEvent{};
    oEvent.m_hAsset = roEntry.m_hAsset;
    oEvent.m_uPreviousVersion = roEntry.m_uVersionBeforeReload;
    oEvent.m_uCurrentVersion = uCurrentVersion;

    if (uCurrentVersion != roEntry.m_uVersionBeforeReload)
    {
      oEvent.m_eOutcome = EPsyHotReloadOutcome::Succeeded;
      ++m_uReloadsSucceeded;
    }
    else
    {
      oEvent.m_eOutcome = EPsyHotReloadOutcome::RolledBack;
      ++m_uReloadsRolledBack;
    }

    if (_pOutEvents != nullptr)
    {
      _pOutEvents->push_back(oEvent);
    }
    if (m_pfncCallback != nullptr)
    {
      m_pfncCallback(oEvent, m_pCallbackUserData);
    }
    ++uCompletedCount;
  }

  return uCompletedCount;
}

SPsyHotReloadStats CPsyHotReloader::GetStats() const noexcept
{
  SPsyHotReloadStats oStats{};
  oStats.m_uWatchedCount = static_cast<uint32_t>(m_vctWatches.size());
  oStats.m_uReloadsTriggered = m_uReloadsTriggered;
  oStats.m_uReloadsSucceeded = m_uReloadsSucceeded;
  oStats.m_uReloadsRolledBack = m_uReloadsRolledBack;
  return oStats;
}

} // namespace psy
