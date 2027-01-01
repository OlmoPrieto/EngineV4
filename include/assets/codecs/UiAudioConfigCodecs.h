#pragma once

#include "assets/AssetCodecRegistry.h"
#include "assets/AssetLoader.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "audio/AudioTypes.h"
#include "game/GameManifest.h"
#include "input/InputSystem.h"
#include "input/InputTypes.h"
#include "ui/UiFontAsset.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vfs
{
class CVirtualFileSystem;
} // namespace vfs

// ============================================================================
// F8-01b Group C — Platform-Independent UI Font, Audio, Manifest & Input Codecs
// ============================================================================
// Runtime-pure header: ZERO dependencies on JSON parsers (nlohmann::json),
// TTF/MSDF offline rasterizers, or editor modules.
// ============================================================================

namespace assets
{

// Schema versions for .fontb, .audiob, game.bin, and .inputb generic binary payloads.
inline constexpr uint32_t kUiFontBinarySchemaVersion = 1u;
inline constexpr uint32_t kAudioBinarySchemaVersion = 1u;
inline constexpr uint32_t kGameManifestBinarySchemaVersion = 1u;
inline constexpr uint32_t kInputBindingsBinarySchemaVersion = 1u;

// Named chunk tags used inside Group C containers.
inline constexpr std::string_view kChunkFontMeta     = "META";
inline constexpr std::string_view kChunkFontGlyphs   = "GLYF";
inline constexpr std::string_view kChunkFontKerning  = "KERN";

inline constexpr std::string_view kChunkAudioMeta    = "META";
inline constexpr std::string_view kChunkAudioData    = "DATA";

inline constexpr std::string_view kChunkManifestMeta = "META";
inline constexpr std::string_view kChunkManifestScns = "SCNS";

inline constexpr std::string_view kChunkInputActions = "ACTN";
inline constexpr std::string_view kChunkInputCtxs    = "CTXS";
inline constexpr std::string_view kChunkInputBinds   = "BIND";

// ----------------------------------------------------------------------------
// .fontb <-> ui::CUiFontAsset (EPlatformTag::Generic)
// ----------------------------------------------------------------------------
// Stores SDF/MSDF font metrics, atlas virtual path + 64-bit AssetID, sorted
// Unicode SUiGlyphMetrics table, and SUiKerningPair table (rebuilding the fast
// O(1) ASCII LUT upon decode without any JSON parsing).
class CUiFontBinaryCodec final : public TBinaryAssetCodec<ui::CUiFontAsset>
{
public:
  CUiFontBinaryCodec();
  ~CUiFontBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const ui::CUiFontAsset& _roFont,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      ui::CUiFontAsset& _rOutFont,
      std::string* _pOutError = nullptr) const override;
};

class CUiFontBinaryLoader final : public IAssetLoader<ui::CUiFontAsset>
{
public:
  explicit CUiFontBinaryLoader(const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CUiFontBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _roContext, ui::CUiFontAsset& _rOutFont) override;
  [[nodiscard]] bool FinalizeUpload(
      const AssetLoadContext& _roContext,
      ui::CUiFontAsset& _rFont) override;
  void Unload(ui::CUiFontAsset& _rFont) noexcept override;

private:
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// .audiob <-> audio::AudioClipAsset (EPlatformTag::Generic, Streaming-Ready)
// ----------------------------------------------------------------------------
// Framing layout:
// - Chunk "META": SAudioBinaryMeta (format, sampleRate, channels, totalPcmFrames,
//   durationSeconds, preferStreaming, encodedByteSize).
// - Chunk "DATA": 16B-aligned encoded audio stream (.wav/.ogg/.mp3/.flac) or
//   raw ProceduralPcmF32 samples.
// For large streaming tracks (> streamThresholdBytes), CAudioBinaryLoader can
// inspect AssetBinaryHeader + "META" + "DATA" chunk offset without reading the
// entire "DATA" chunk into RAM, binding a sliced VFS stream directly for miniaudio!
struct SAudioBinaryMeta
{
  audio::EAudioClipFormat m_eFormat = audio::EAudioClipFormat::Unknown;
  bool m_bPreferStreaming = false;
  uint16_t m_uReserved = 0u;
  uint32_t m_uSampleRate = 48000u;
  uint32_t m_uChannels = 2u;
  uint64_t m_uTotalPcmFrames = 0ull;
  float m_fDurationSeconds = 0.0f;
  uint32_t m_uPad = 0u;
  uint64_t m_uDataByteSize = 0ull;
};

class CAudioBinaryCodec final : public TBinaryAssetCodec<audio::AudioClipAsset>
{
public:
  CAudioBinaryCodec();
  ~CAudioBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const audio::AudioClipAsset& _roClip,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      audio::AudioClipAsset& _rOutClip,
      std::string* _pOutError = nullptr) const override;

  // Lightweight header + META inspection returning the absolute byte offset and size
  // of the "DATA" chunk inside a .audiob container for zero-copy VFS/pak streaming.
  [[nodiscard]] static bool InspectAudioDataRange(
      const uint8_t* _pPrefixBytes,
      size_t _uAvailablePrefixBytes,
      SAudioBinaryMeta& _rOutMeta,
      uint64_t& _ruOutAbsoluteDataOffset,
      uint64_t& _ruOutDataSize,
      std::string* _pOutError = nullptr) noexcept;
};

class CAudioBinaryLoader final : public IAssetLoader<audio::AudioClipAsset>
{
public:
  explicit CAudioBinaryLoader(
      size_t _uStreamThresholdBytes = audio::kDefaultAudioStreamThresholdBytes,
      const audio::IAudioStreamResolver* _pStreamResolver = nullptr,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CAudioBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(
      const AssetLoadContext& _roContext,
      audio::AudioClipAsset& _rOutClip) override;
  void Unload(audio::AudioClipAsset& _rClip) noexcept override;

private:
  size_t m_uStreamThresholdBytes = audio::kDefaultAudioStreamThresholdBytes;
  const audio::IAudioStreamResolver* m_pStreamResolver = nullptr;
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// game.bin <-> game::SGameManifest (EPlatformTag::Generic)
// ----------------------------------------------------------------------------
class CGameManifestBinaryCodec final : public TBinaryAssetCodec<game::SGameManifest>
{
public:
  CGameManifestBinaryCodec();
  ~CGameManifestBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const game::SGameManifest& _roManifest,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      game::SGameManifest& _rOutManifest,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] static bool SaveToBuffer(
      const game::SGameManifest& _roManifest,
      CBinaryWriter& _rWriter,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadFromBuffer(
      const uint8_t* _pData,
      size_t _uSizeBytes,
      game::SGameManifest& _rOutManifest,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadFromVfsOrFile(
      std::string_view _svVirtualOrDiskPath,
      const vfs::CVirtualFileSystem* _pVfs,
      game::SGameManifest& _rOutManifest,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);
};

// ----------------------------------------------------------------------------
// .inputb <-> SInputBindingsBinaryAsset / input::CInputSystem (EPlatformTag::Generic)
// ----------------------------------------------------------------------------
// Cooked factory default actions, contexts, and bindings loaded in shipping builds
// before overlaying per-user overrides from writable user_settings.json (F7-01b).
struct SInputContextBindingSet
{
  input::SInputContextDesc m_oContextDesc{};
  std::vector<input::SActionBinding> m_vctBindings{};
};

struct SInputBindingsBinaryAsset
{
  uint32_t m_uSchemaVersion = kInputBindingsBinarySchemaVersion;
  std::vector<input::SActionDesc> m_vctActions{};
  std::vector<SInputContextBindingSet> m_vctContexts{};

  void Clear() noexcept
  {
    m_uSchemaVersion = kInputBindingsBinarySchemaVersion;
    m_vctActions.clear();
    m_vctContexts.clear();
  }
};

class CInputBindingsBinaryCodec final : public TBinaryAssetCodec<SInputBindingsBinaryAsset>
{
public:
  CInputBindingsBinaryCodec();
  ~CInputBindingsBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const SInputBindingsBinaryAsset& _roBindingsAsset,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      SInputBindingsBinaryAsset& _rOutBindingsAsset,
      std::string* _pOutError = nullptr) const override;

  static void CaptureFromInputSystem(
      const input::CInputSystem& _roInputSystem,
      SInputBindingsBinaryAsset& _rOutBindingsAsset);

  [[nodiscard]] static bool ApplyToInputSystem(
      const SInputBindingsBinaryAsset& _roBindingsAsset,
      input::CInputSystem& _rInputSystem,
      bool _bCaptureAsFactoryDefault = true);

  [[nodiscard]] static bool LoadFromVfsOrFile(
      std::string_view _svVirtualOrDiskPath,
      const vfs::CVirtualFileSystem* _pVfs,
      SInputBindingsBinaryAsset& _rOutBindingsAsset,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);
};

// Registers .fontb, .audiob, game.bin, and .inputb codecs into _rCodecRegistry.
[[nodiscard]] bool RegisterUiAudioConfigBinaryCodecs(CAssetCodecRegistry& _rCodecRegistry);

// Registers .fontb and .audiob loaders into _rAssetManager.
[[nodiscard]] bool RegisterUiAudioConfigBinaryLoaders(
    CAssetManager& _rAssetManager,
    const audio::IAudioStreamResolver* _pStreamResolver = nullptr,
    size_t _uStreamThresholdBytes = audio::kDefaultAudioStreamThresholdBytes,
    const CAssetCodecRegistry* _pCodecRegistry = nullptr);

} // namespace assets

ASSETS_BIND_COOKED_EXTENSION(ui::CUiFontAsset, assets::kExtFontBin)
ASSETS_BIND_COOKED_EXTENSION(audio::AudioClipAsset, assets::kExtAudioBin)
