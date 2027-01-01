#pragma once

#include "assets/AssetTypes.h"
#include "assets/BinaryContainer.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

// ============================================================================
// F8-03a — Platform-Abstracted VFS Streams & Mount Backends
// ============================================================================
// Decouples CVirtualFileSystem from OS-specific I/O APIs across:
// - PC & Consoles: standard POSIX / Win32 / SDK file descriptors (pread/seek).
// - iOS / macOS:   read-only application bundle resource directories.
// - Android & Meta Quest (XR): AAssetManager* (APK / Play Asset Delivery) and OBB
//   expansion packages, passed via opaque void* so NDK headers never leak into .h.
// - Production .pak archives: mounted either over native files or over an
//   underlying bundle / AAsset IVfsReadStream.
// ============================================================================

namespace vfs
{

class CPakArchiveReader;

enum class EVfsSeekOrigin : uint8_t
{
  Begin   = 0u,
  Current = 1u,
  End     = 2u
};

enum class EVfsMountKind : uint8_t
{
  LooseFilesystem     = 0u, // Development / PC / Console loose directory tree
  PakArchive          = 1u, // Cooked .pak archive (production / shipping)
  IosBundle           = 2u, // iOS / macOS .app bundle resource root
  AndroidAssetManager = 3u, // Android / Meta Quest AAssetManager (APK / OBB)
  MemoryOverlay       = 4u, // In-memory virtual files for headless unit tests
  Custom              = 5u
};

struct SVfsFileInfo
{
  assets::AssetID m_uPathHash64 = assets::kInvalidAssetID;
  uint64_t m_uUncompressedSize = 0ull;
  uint64_t m_uCompressedSize = 0ull;
  uint64_t m_uModTimeTicks = 0ull; // Non-zero on loose dev mounts for Hot-Reload; 0 on .pak
  uint32_t m_uAlignment = 1u;
  EVfsMountKind m_eMountKind = EVfsMountKind::LooseFilesystem;
  bool m_bIsCompressed = false;
  bool m_bSupportsHotReload = false;
};

// ============================================================================
// IVfsReadStream — Independent-Cursor Random-Access Binary Read Stream
// ============================================================================
// Ownership & concurrency invariant:
// Each opened or cloned IVfsReadStream instance owns an independent read cursor
// so N background CAssetManager worker threads and miniaudio's real-time audio
// streaming thread may read and seek concurrently without external locking.
class IVfsReadStream
{
public:
  virtual ~IVfsReadStream() noexcept = default;

  IVfsReadStream(const IVfsReadStream&) = delete;
  IVfsReadStream& operator=(const IVfsReadStream&) = delete;

  [[nodiscard]] virtual bool Read(
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) noexcept = 0;

  [[nodiscard]] virtual bool Seek(
      int64_t _iByteOffset,
      EVfsSeekOrigin _eOrigin) noexcept = 0;

  [[nodiscard]] virtual bool Tell(uint64_t& _ruOutCursor) const noexcept = 0;
  [[nodiscard]] virtual bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept = 0;

  // Clones an independent stream handle positioned at offset 0 over the same backing entry.
  [[nodiscard]] virtual std::unique_ptr<IVfsReadStream> Clone() const noexcept = 0;

protected:
  IVfsReadStream() noexcept = default;
};

// Zero-copy bounded sub-range view [m_uBaseOffset .. m_uBaseOffset + m_uSubSize) over any
// IVfsReadStream (e.g. exposing only the "DATA" chunk inside a .audiob or .pak entry to miniaudio).
class CVfsSubRangeStream final : public IVfsReadStream
{
public:
  CVfsSubRangeStream(
      std::unique_ptr<IVfsReadStream> _pInnerStream,
      uint64_t _uBaseOffset,
      uint64_t _uSubSize) noexcept;
  ~CVfsSubRangeStream() noexcept override = default;

  [[nodiscard]] bool Read(
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) noexcept override;
  [[nodiscard]] bool Seek(int64_t _iByteOffset, EVfsSeekOrigin _eOrigin) noexcept override;
  [[nodiscard]] bool Tell(uint64_t& _ruOutCursor) const noexcept override;
  [[nodiscard]] bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept override;
  [[nodiscard]] std::unique_ptr<IVfsReadStream> Clone() const noexcept override;

  [[nodiscard]] bool IsValid() const noexcept
  {
    return m_pInnerStream != nullptr;
  }

private:
  std::unique_ptr<IVfsReadStream> m_pInnerStream{};
  uint64_t m_uBaseOffset = 0ull;
  uint64_t m_uSubSize = 0ull;
  uint64_t m_uLocalCursor = 0ull;
};

// ============================================================================
// IVfsMountBackend — Thread-Safe Mount Point Backend Contract
// ============================================================================
class IVfsMountBackend
{
public:
  virtual ~IVfsMountBackend() noexcept = default;

  IVfsMountBackend(const IVfsMountBackend&) = delete;
  IVfsMountBackend& operator=(const IVfsMountBackend&) = delete;

  [[nodiscard]] virtual EVfsMountKind GetMountKind() const noexcept = 0;
  [[nodiscard]] virtual std::string_view GetMountDebugName() const noexcept = 0;
  [[nodiscard]] virtual bool SupportsHotReload() const noexcept
  {
    return false;
  }

  // Queries existence by 64-bit normalized path hash and optional normalized path string
  // (.pak backends resolve in O(log N) purely by _uPathHash64; loose directory backends use _svNormalizedPath).
  [[nodiscard]] virtual bool Exists(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath) const noexcept = 0;

  [[nodiscard]] virtual bool QueryFileInfo(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      SVfsFileInfo& _rOutInfo) const noexcept = 0;

  // Resolves a physical filesystem path when backed by a loose OS file (returns empty string for .pak / APK).
  [[nodiscard]] virtual std::string ResolvePhysicalPath(
      std::string_view _svNormalizedPath) const
  {
    (void)_svNormalizedPath;
    return {};
  }

  [[nodiscard]] virtual bool ReadAllBytes(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::vector<uint8_t>& _rvctOutBytes,
      std::string* _pOutError = nullptr) const = 0;

  [[nodiscard]] virtual bool ReadAlignedBytes(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      assets::CAlignedByteBuffer& _rOutBuffer,
      size_t _uRequiredAlignment = assets::kSimdBinaryPayloadAlignment,
      std::string* _pOutError = nullptr) const;

  [[nodiscard]] virtual std::unique_ptr<IVfsReadStream> OpenReadStream(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::string* _pOutError = nullptr) const = 0;

protected:
  IVfsMountBackend() noexcept = default;
};

// 1. Standard OS filesystem directory mount (PC, Consoles, Development loose assets with Hot-Reload mtimes).
class CStdFilesystemMountBackend final : public IVfsMountBackend
{
public:
  explicit CStdFilesystemMountBackend(
      std::string _sRootDirectoryPath,
      bool _bEnableHotReloadTimestamps = true);
  ~CStdFilesystemMountBackend() noexcept override = default;

  [[nodiscard]] EVfsMountKind GetMountKind() const noexcept override
  {
    return EVfsMountKind::LooseFilesystem;
  }

  [[nodiscard]] std::string_view GetMountDebugName() const noexcept override
  {
    return m_sRootDirectoryPath;
  }

  [[nodiscard]] bool SupportsHotReload() const noexcept override
  {
    return m_bEnableHotReload;
  }

  [[nodiscard]] const std::string& GetRootDirectory() const noexcept
  {
    return m_sRootDirectoryPath;
  }

  [[nodiscard]] bool Exists(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath) const noexcept override;
  [[nodiscard]] bool QueryFileInfo(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      SVfsFileInfo& _rOutInfo) const noexcept override;
  [[nodiscard]] std::string ResolvePhysicalPath(
      std::string_view _svNormalizedPath) const override;
  [[nodiscard]] bool ReadAllBytes(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::vector<uint8_t>& _rvctOutBytes,
      std::string* _pOutError = nullptr) const override;
  [[nodiscard]] std::unique_ptr<IVfsReadStream> OpenReadStream(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::string* _pOutError = nullptr) const override;

private:
  std::string m_sRootDirectoryPath{};
  bool m_bEnableHotReload = true;
};

// 2. iOS / macOS application bundle read-only resource mount (zero Objective-C headers in .h).
class CIosBundleMountBackend final : public IVfsMountBackend
{
public:
  // If _sExplicitBundleResourceDir is empty, resolves CFBundleCopyResourcesDirectoryURL on Apple targets.
  explicit CIosBundleMountBackend(std::string _sExplicitBundleResourceDir = {});
  ~CIosBundleMountBackend() noexcept override = default;

  [[nodiscard]] EVfsMountKind GetMountKind() const noexcept override
  {
    return EVfsMountKind::IosBundle;
  }

  [[nodiscard]] std::string_view GetMountDebugName() const noexcept override
  {
    return m_sBundleResourceDir;
  }

  [[nodiscard]] bool Exists(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath) const noexcept override;
  [[nodiscard]] bool QueryFileInfo(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      SVfsFileInfo& _rOutInfo) const noexcept override;
  [[nodiscard]] std::string ResolvePhysicalPath(
      std::string_view _svNormalizedPath) const override;
  [[nodiscard]] bool ReadAllBytes(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::vector<uint8_t>& _rvctOutBytes,
      std::string* _pOutError = nullptr) const override;
  [[nodiscard]] std::unique_ptr<IVfsReadStream> OpenReadStream(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::string* _pOutError = nullptr) const override;

private:
  std::string m_sBundleResourceDir{};
};

// 3. Android & Meta Quest APK / OBB mount wrapping native AAssetManager* (passed as void* to isolate NDK).
class CAndroidAssetMountBackend final : public IVfsMountBackend
{
public:
  explicit CAndroidAssetMountBackend(
      void* _pNativeAAssetManager,
      std::string _sAssetSubdirectoryPrefix = {},
      std::string _sOptionalObbDirectoryPath = {});
  ~CAndroidAssetMountBackend() noexcept override = default;

  [[nodiscard]] EVfsMountKind GetMountKind() const noexcept override
  {
    return EVfsMountKind::AndroidAssetManager;
  }

  [[nodiscard]] std::string_view GetMountDebugName() const noexcept override
  {
    return m_sDebugName;
  }

  [[nodiscard]] void* GetNativeAAssetManager() const noexcept
  {
    return m_pNativeAAssetManager;
  }

  [[nodiscard]] bool Exists(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath) const noexcept override;
  [[nodiscard]] bool QueryFileInfo(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      SVfsFileInfo& _rOutInfo) const noexcept override;
  [[nodiscard]] bool ReadAllBytes(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::vector<uint8_t>& _rvctOutBytes,
      std::string* _pOutError = nullptr) const override;
  [[nodiscard]] std::unique_ptr<IVfsReadStream> OpenReadStream(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::string* _pOutError = nullptr) const override;

private:
  void* m_pNativeAAssetManager = nullptr;
  std::string m_sAssetPrefix{};
  std::string m_sObbDirectoryPath{};
  std::string m_sDebugName = "AndroidAAssetManager";
};

// 4. Cooked .pak archive mount (backed by CPakArchiveReader over disk or mobile bundle/AAsset stream).
class CPakMountBackend final : public IVfsMountBackend
{
public:
  explicit CPakMountBackend(std::shared_ptr<const CPakArchiveReader> _pPakReader);
  ~CPakMountBackend() noexcept override;

  [[nodiscard]] EVfsMountKind GetMountKind() const noexcept override
  {
    return EVfsMountKind::PakArchive;
  }

  [[nodiscard]] std::string_view GetMountDebugName() const noexcept override;

  [[nodiscard]] const CPakArchiveReader* GetPakReader() const noexcept
  {
    return m_pPakReader.get();
  }

  [[nodiscard]] bool Exists(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath) const noexcept override;
  [[nodiscard]] bool QueryFileInfo(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      SVfsFileInfo& _rOutInfo) const noexcept override;
  [[nodiscard]] bool ReadAllBytes(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::vector<uint8_t>& _rvctOutBytes,
      std::string* _pOutError = nullptr) const override;
  [[nodiscard]] bool ReadAlignedBytes(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      assets::CAlignedByteBuffer& _rOutBuffer,
      size_t _uRequiredAlignment = assets::kSimdBinaryPayloadAlignment,
      std::string* _pOutError = nullptr) const override;
  [[nodiscard]] std::unique_ptr<IVfsReadStream> OpenReadStream(
      assets::AssetID _uPathHash64,
      std::string_view _svNormalizedPath,
      std::string* _pOutError = nullptr) const override;

private:
  std::shared_ptr<const CPakArchiveReader> m_pPakReader{};
};

} // namespace vfs
