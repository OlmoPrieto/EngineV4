#pragma once

#include "assets/AssetTypes.h"
#include "assets/BinaryContainer.h"
#include "vfs/IVfsMountBackend.h"
#include "vfs/PakFormat.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

// ============================================================================
// F8-03a — CVirtualFileSystem (Priority-Layered Multi-Platform VFS)
// ============================================================================
// Transparently unifies:
// - Development workflows: loose engine/game asset directories with Hot-Reload
//   timestamp queries shadowing cooked directories or base .pak archives.
// - Production / `shipping` builds: single or patch-layered `.pak` archives
//   mounted over PC/console filesystems, iOS bundles, or Android/Meta Quest
//   `AAssetManager` (APK/OBB).
// - Concurrency invariant: all read/query operations (`Exists`, `QueryFileInfo`,
//   `ReadAllBytes`, `ReadAlignedBytes`, `OpenReadStream`) are 100% thread-safe
//   across `CJobSystem` worker threads (`CAssetManager::LoadAsync`) and the
//   real-time `miniaudio` streaming thread.
// ============================================================================

namespace vfs
{

using VfsMountId = uint32_t;
inline constexpr VfsMountId kInvalidVfsMountId = 0u;

// Standard priority tiers (higher integer priority overrides lower integer priority).
inline constexpr int32_t kVfsPriorityBasePak          = 100;
inline constexpr int32_t kVfsPriorityPatchPak         = 200;
inline constexpr int32_t kVfsPriorityCookedGenericDir = 300;
inline constexpr int32_t kVfsPriorityCookedTargetDir  = 400;
inline constexpr int32_t kVfsPriorityLooseEngineDev   = 500;
inline constexpr int32_t kVfsPriorityLooseGameDev     = 600;

struct SVfsMountRecord
{
  VfsMountId m_uMountId = kInvalidVfsMountId;
  int32_t m_iPriority = 0;
  std::string m_sAlias{};
  std::shared_ptr<IVfsMountBackend> m_pBackend{};
};

class CVirtualFileSystem
{
public:
  CVirtualFileSystem() = default;
  ~CVirtualFileSystem() noexcept = default;

  CVirtualFileSystem(const CVirtualFileSystem&) = delete;
  CVirtualFileSystem& operator=(const CVirtualFileSystem&) = delete;

  // Mount management (sorted descending by _iPriority; ties broken by most recently mounted first).
  VfsMountId MountBackend(
      std::shared_ptr<IVfsMountBackend> _pBackend,
      int32_t _iPriority = kVfsPriorityBasePak,
      std::string_view _svAlias = {});

  VfsMountId MountLooseDirectory(
      std::string_view _svDirectoryPath,
      int32_t _iPriority = kVfsPriorityLooseGameDev,
      bool _bEnableHotReloadTimestamps = true,
      std::string_view _svAlias = {});

  VfsMountId MountPakFile(
      std::string_view _svPakFilePath,
      int32_t _iPriority = kVfsPriorityBasePak,
      bool _bVerifyIndexChecksum = true,
      std::string* _pOutError = nullptr);

  VfsMountId MountPakStream(
      std::unique_ptr<IVfsReadStream> _pPakStream,
      std::string_view _svDebugName = "embedded.pak",
      int32_t _iPriority = kVfsPriorityBasePak,
      bool _bVerifyIndexChecksum = true,
      std::string* _pOutError = nullptr);

  VfsMountId MountIosBundle(
      std::string_view _svExplicitBundleResourceDir = {},
      int32_t _iPriority = kVfsPriorityBasePak);

  VfsMountId MountAndroidAssets(
      void* _pNativeAAssetManager,
      std::string_view _svAssetSubdirectoryPrefix = {},
      std::string_view _svOptionalObbDirectoryPath = {},
      int32_t _iPriority = kVfsPriorityBasePak);

  bool Unmount(VfsMountId _uMountId) noexcept;
  void UnmountAll() noexcept;

  [[nodiscard]] uint32_t GetMountCount() const noexcept;

  // Active target platform tag used to validate platform-specific containers when configured.
  void SetActivePlatformTag(assets::EPlatformTag _ePlatformTag) noexcept
  {
    m_eActivePlatformTag = _ePlatformTag;
  }

  [[nodiscard]] assets::EPlatformTag GetActivePlatformTag() const noexcept
  {
    return m_eActivePlatformTag;
  }

  // Thread-safe lookup and read APIs.
  [[nodiscard]] bool Exists(std::string_view _svVirtualPath) const;
  [[nodiscard]] bool ExistsByHash(assets::AssetID _uPathHash64) const noexcept;

  [[nodiscard]] bool QueryFileInfo(
      std::string_view _svVirtualPath,
      SVfsFileInfo& _rOutInfo) const;

  [[nodiscard]] bool QueryFileInfoByHash(
      assets::AssetID _uPathHash64,
      SVfsFileInfo& _rOutInfo) const noexcept;

  // Queries modification timestamp ticks on loose development mounts (returns 0 if inside .pak).
  [[nodiscard]] uint64_t QueryHotReloadTimestampTicks(std::string_view _svVirtualPath) const;

  // Resolves an OS filesystem path when the winning mount is a loose directory (empty for .pak / APK).
  [[nodiscard]] std::string ResolvePhysicalPathIfLoose(std::string_view _svVirtualPath) const;

  // Reads an entire virtual file into _rvctOutBytes or a 16/32/64B-aligned CAlignedByteBuffer.
  [[nodiscard]] bool ReadAllBytes(
      std::string_view _svVirtualPath,
      std::vector<uint8_t>& _rvctOutBytes,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] bool ReadAlignedBytes(
      std::string_view _svVirtualPath,
      assets::CAlignedByteBuffer& _rOutAlignedBuffer,
      size_t _uRequiredAlignment = assets::kSimdBinaryPayloadAlignment,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] bool ReadAlignedBytesByHash(
      assets::AssetID _uPathHash64,
      assets::CAlignedByteBuffer& _rOutAlignedBuffer,
      size_t _uRequiredAlignment = assets::kSimdBinaryPayloadAlignment,
      std::string* _pOutError = nullptr) const;

  // Opens an independent random-access read stream (supporting .pak compressed block seeking,
  // .audiob sub-range streaming, iOS bundle files, and Android/Quest AAsset streams).
  [[nodiscard]] std::unique_ptr<IVfsReadStream> OpenReadStream(
      std::string_view _svVirtualPath,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] std::unique_ptr<IVfsReadStream> OpenReadStreamByHash(
      assets::AssetID _uPathHash64,
      std::string* _pOutError = nullptr) const;

private:
  mutable std::shared_mutex m_oMountsMutex{};
  std::vector<SVfsMountRecord> m_vctMounts{};
  VfsMountId m_uNextMountId = 1u;
  assets::EPlatformTag m_eActivePlatformTag = assets::EPlatformTag::Generic;
};

} // namespace vfs
