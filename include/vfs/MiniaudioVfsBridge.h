#pragma once

#include "audio/AudioTypes.h"
#include "vfs/IVfsMountBackend.h"
#include "vfs/VirtualFileSystem.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

// ============================================================================
// F8-03a — miniaudio VFS Streaming Adapter (`ma_vfs` & IAudioStreamResolver)
// ============================================================================
// Bridges vfs::CVirtualFileSystem directly into EngineV4's spatial audio layer
// (F7-02a) without leaking `miniaudio.h` into public headers:
// 1. CVfsAudioDataSource adapts any IVfsReadStream (loose file, .pak block
//    stream, iOS bundle, Android/Quest AAsset, or CVfsSubRangeStream over a
//    cooked .audiob "DATA" chunk) into audio::IAudioDataSource.
// 2. CVfsAudioStreamResolver implements audio::IAudioStreamResolver,
//    automatically unwrapping cooked `.audiob` containers to their inner
//    encoded audio byte slice so miniaudio streams OGG/WAV/MP3/FLAC straight
//    from `.pak` with zero temporary disk extraction and zero full-file RAM buffer.
// 3. CMiniaudioVfsAdapter exposes an opaque `ma_vfs*` callback struct (`void*`)
//    for direct `ma_decoder_init_vfs` / `ma_resource_manager` integration inside
//    `src/audio/MiniaudioBackend.cpp`.
// ============================================================================

namespace vfs
{

// Adapts an IVfsReadStream to audio::IAudioDataSource (supports independent cursor Clone() per voice).
class CVfsAudioDataSource final : public audio::IAudioDataSource
{
public:
  explicit CVfsAudioDataSource(std::unique_ptr<IVfsReadStream> _pStream) noexcept;
  ~CVfsAudioDataSource() noexcept override = default;

  [[nodiscard]] bool Read(
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) noexcept override;
  [[nodiscard]] bool Seek(
      int64_t _iByteOffset,
      audio::EAudioSeekOrigin _eOrigin) noexcept override;
  [[nodiscard]] bool Tell(uint64_t& _ruOutCursor) const noexcept override;
  [[nodiscard]] bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept override;
  [[nodiscard]] std::unique_ptr<audio::IAudioDataSource> Clone() const noexcept override;

  [[nodiscard]] bool IsValid() const noexcept
  {
    return m_pStream != nullptr;
  }

private:
  std::unique_ptr<IVfsReadStream> m_pStream{};
};

// Resolves virtual audio paths against CVirtualFileSystem (handling both raw .wav/.ogg/.mp3/.flac
// and cooked .audiob "DATA" sub-range streams transparently).
class CVfsAudioStreamResolver final : public audio::IAudioStreamResolver
{
public:
  explicit CVfsAudioStreamResolver(const CVirtualFileSystem* _pVfs = nullptr) noexcept;
  ~CVfsAudioStreamResolver() noexcept override = default;

  void SetVirtualFileSystem(const CVirtualFileSystem* _pVfs) noexcept
  {
    m_pVfs = _pVfs;
  }

  [[nodiscard]] const CVirtualFileSystem* GetVirtualFileSystem() const noexcept
  {
    return m_pVfs;
  }

  [[nodiscard]] std::unique_ptr<audio::IAudioDataSource> OpenAudioStream(
      std::string_view _svVirtualPath,
      std::string_view _svResolvedPath) const noexcept override;

private:
  const CVirtualFileSystem* m_pVfs = nullptr;
};

// Native `ma_vfs` callback table wrapper backed by CVirtualFileSystem (read-only).
// `miniaudio.h` stays strictly encapsulated inside `src/vfs/MiniaudioVfsBridge.cpp`.
class CMiniaudioVfsAdapter
{
public:
  explicit CMiniaudioVfsAdapter(const CVirtualFileSystem* _pVfs = nullptr);
  ~CMiniaudioVfsAdapter() noexcept;

  CMiniaudioVfsAdapter(const CMiniaudioVfsAdapter&) = delete;
  CMiniaudioVfsAdapter& operator=(const CMiniaudioVfsAdapter&) = delete;

  CMiniaudioVfsAdapter(CMiniaudioVfsAdapter&& _roOther) noexcept;
  CMiniaudioVfsAdapter& operator=(CMiniaudioVfsAdapter&& _roOther) noexcept;

  void SetVirtualFileSystem(const CVirtualFileSystem* _pVfs) noexcept;
  [[nodiscard]] const CVirtualFileSystem* GetVirtualFileSystem() const noexcept;

  // Returns a pointer to the initialized `ma_vfs_callbacks` instance (`ma_vfs*`),
  // suitable for `ma_decoder_init_vfs(pMaVfs, "audio/music.audiob", nullptr, &decoder)`.
  [[nodiscard]] void* GetNativeMaVfs() noexcept;
  [[nodiscard]] const void* GetNativeMaVfs() const noexcept;

private:
  struct SImpl;
  std::unique_ptr<SImpl> m_pImpl{};
};

} // namespace vfs
