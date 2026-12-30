#pragma once

#include "assets/AssetManager.h"
#include "psy/ParticleSystemAsset.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace psy
{

// Default polling interval (50 ms) ensuring < 100 ms hot-reload turnaround on PC & macOS.
inline constexpr float kDefaultPsyHotReloadPollIntervalSeconds = 0.05f;

// Outcome of a completed hot-reload attempt for a watched .psy asset.
enum class EPsyHotReloadOutcome : uint8_t
{
  Succeeded = 0u,  // Valid .psy swapped in-place on main thread; m_uContentVersion incremented.
  RolledBack = 1u  // Parse/validation/compile failed; previous valid asset kept intact.
};

// Event emitted on the main thread when a watched .psy reload finishes.
struct SPsyHotReloadEvent
{
  ParticleSystemAssetHandle m_hAsset{};
  EPsyHotReloadOutcome m_eOutcome = EPsyHotReloadOutcome::RolledBack;
  uint32_t m_uPreviousVersion = 0u;
  uint32_t m_uCurrentVersion = 0u;
};

// RTTI-free notification callback invoked on the main thread after each completed reload attempt.
using PsyHotReloadCallbackFn = void (*)(
    const SPsyHotReloadEvent& _roEvent,
    void* _pUserData) noexcept;

// Configuration for CPsyHotReloader.
struct SPsyHotReloaderConfig
{
  // Minimum elapsed seconds between filesystem timestamp polls (0.0f polls every Poll() call).
  float m_fPollIntervalSeconds = kDefaultPsyHotReloadPollIntervalSeconds;

  // When true, Poll() automatically invokes CAssetManager::FlushPendingUploads() to commit
  // completed background reloads on the main thread.
  bool m_bFlushUploadsOnPoll = true;
};

// Cumulative telemetry counters for CPsyHotReloader.
struct SPsyHotReloadStats
{
  uint32_t m_uWatchedCount = 0u;
  uint32_t m_uReloadsTriggered = 0u;
  uint32_t m_uReloadsSucceeded = 0u;
  uint32_t m_uReloadsRolledBack = 0u;
};

// Cross-platform (Windows / macOS / Linux) file-watching hot-reloader for ".psy" particle assets.
//
// Ownership & thread-safety invariants:
// - Non-owning pointer to assets::CAssetManager (must outlive CPsyHotReloader or call Shutdown()).
// - Uses std::filesystem::last_write_time + file_size with std::error_code (zero exceptions,
//   zero Win32-only dependencies).
// - All public methods are called from the main thread. Background CPU parsing, LUT baking, and
//   expression compilation run on CAssetManager's configured CJobSystem (F5-00c) via ReloadAsync(),
//   constructing the candidate CParticleSystemAsset in a temporary buffer.
// - Main-thread swap occurs inside CAssetManager::FlushPendingUploads():
//   * On success: swaps in-place preserving ParticleSystemAssetHandle (index & generation unchanged)
//     and increments CParticleSystemAsset::m_uContentVersion.
//   * On failure: rolls back cleanly, leaving the last valid CParticleSystemAsset untouched.
class CPsyHotReloader
{
public:
  CPsyHotReloader() noexcept = default;
  ~CPsyHotReloader() noexcept = default;

  CPsyHotReloader(const CPsyHotReloader&) = delete;
  CPsyHotReloader& operator=(const CPsyHotReloader&) = delete;

  CPsyHotReloader(CPsyHotReloader&&) noexcept = default;
  CPsyHotReloader& operator=(CPsyHotReloader&&) noexcept = default;

  // Binds the hot-reloader to _pAssetManager (must be non-null). Resets previous watch entries.
  [[nodiscard]] bool Initialize(
      assets::CAssetManager* _pAssetManager,
      const SPsyHotReloaderConfig& _roConfig = {}) noexcept;

  // Clears all watched entries and detaches from CAssetManager.
  void Shutdown() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_pAssetManager != nullptr;
  }

  void SetConfig(const SPsyHotReloaderConfig& _roConfig) noexcept
  {
    m_oConfig = _roConfig;
  }

  [[nodiscard]] const SPsyHotReloaderConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  void SetReloadCallback(PsyHotReloadCallbackFn _pfncCallback, void* _pUserData = nullptr) noexcept
  {
    m_pfncCallback = _pfncCallback;
    m_pCallbackUserData = _pUserData;
  }

  // Starts watching a loaded ParticleSystemAssetHandle for on-disk modifications.
  // Returns false if not initialized, handle is not loaded, or already watched (idempotent update returns true).
  [[nodiscard]] bool Watch(ParticleSystemAssetHandle _hAsset);

  // Stops watching _hAsset (returns true if it was being watched).
  bool Unwatch(ParticleSystemAssetHandle _hAsset) noexcept;

  // Stops watching all assets.
  void ClearWatches() noexcept;

  [[nodiscard]] bool IsWatching(ParticleSystemAssetHandle _hAsset) const noexcept;

  // Polls watched files (respecting m_fPollIntervalSeconds unless _bForcePollNow is true),
  // dispatches CAssetManager::ReloadAsync() for modified files, flushes pending uploads if enabled,
  // and appends completed SPsyHotReloadEvents to _pOutEvents (if non-null) and m_pfncCallback.
  // Returns the number of reloads completed (succeeded + rolled back) during this Poll() call.
  uint32_t Poll(
      float _fDeltaSeconds = 0.0f,
      bool _bForcePollNow = false,
      std::vector<SPsyHotReloadEvent>* _pOutEvents = nullptr);

  // Immediately triggers an asynchronous reload for _hAsset regardless of file timestamp
  // (e.g. for an explicit "Reload .psy" editor button or deterministic unit tests).
  [[nodiscard]] bool TriggerReloadNow(ParticleSystemAssetHandle _hAsset);

  // Blocks until any in-flight reloads finish and commits them on the main thread.
  uint32_t WaitAndFlushPendingReloads(std::vector<SPsyHotReloadEvent>* _pOutEvents = nullptr);

  [[nodiscard]] SPsyHotReloadStats GetStats() const noexcept;

private:
  struct SWatchEntry
  {
    ParticleSystemAssetHandle m_hAsset{};
    std::string m_sResolvedPath;
    std::filesystem::file_time_type m_oLastWriteTime{};
    uint64_t m_uLastFileSize = 0ULL;
    uint32_t m_uLastObservedVersion = 0u;
    uint32_t m_uVersionBeforeReload = 0u;
    bool m_bHasFileMetadata = false;
    bool m_bReloadInFlight = false;
  };

  assets::CAssetManager* m_pAssetManager = nullptr;
  SPsyHotReloaderConfig m_oConfig{};
  PsyHotReloadCallbackFn m_pfncCallback = nullptr;
  void* m_pCallbackUserData = nullptr;

  std::vector<SWatchEntry> m_vctWatches{};
  float m_fPollAccumulator = 0.0f;
  uint32_t m_uReloadsTriggered = 0u;
  uint32_t m_uReloadsSucceeded = 0u;
  uint32_t m_uReloadsRolledBack = 0u;
};

using PsyHotReloader = CPsyHotReloader;

} // namespace psy
