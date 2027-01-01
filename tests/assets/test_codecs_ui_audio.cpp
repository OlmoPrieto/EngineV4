#include "assets/AssetCodecRegistry.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "assets/codecs/UiAudioConfigCodecs.h"
#include "audio/AudioTypes.h"
#include "game/GameManifest.h"
#include "input/InputSystem.h"
#include "ui/UiFontAsset.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace
{

struct STempTestDir
{
  std::filesystem::path m_oPath{};

  explicit STempTestDir(std::string_view _svName)
  {
    m_oPath = std::filesystem::temp_directory_path() / ("enginev4_f8_01b_" + std::string(_svName));
    std::error_code oEc;
    std::filesystem::remove_all(m_oPath, oEc);
    std::filesystem::create_directories(m_oPath, oEc);
  }

  ~STempTestDir()
  {
    std::error_code oEc;
    std::filesystem::remove_all(m_oPath, oEc);
  }

  [[nodiscard]] bool WriteBinaryFile(
      const std::filesystem::path& _roRelPath,
      const std::vector<uint8_t>& _rvctBytes) const
  {
    const std::filesystem::path oFull = m_oPath / _roRelPath;
    std::error_code oEc;
    std::filesystem::create_directories(oFull.parent_path(), oEc);
    std::ofstream oOut(oFull, std::ios::binary | std::ios::trunc);
    if (!oOut.is_open())
    {
      return false;
    }
    if (!_rvctBytes.empty())
    {
      oOut.write(
          reinterpret_cast<const char*>(_rvctBytes.data()),
          static_cast<std::streamsize>(_rvctBytes.size()));
    }
    return oOut.good();
  }
};

// In-memory IAudioDataSource for testing CAudioBinaryLoader streaming via IAudioStreamResolver.
class CMemoryAudioDataSource final : public audio::IAudioDataSource
{
public:
  explicit CMemoryAudioDataSource(std::shared_ptr<const std::vector<uint8_t>> _pBytes) noexcept
      : m_pBytes(std::move(_pBytes))
  {
  }

  [[nodiscard]] bool Read(
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) noexcept override
  {
    _ruOutBytesRead = 0u;
    if (m_pBytes == nullptr)
    {
      return false;
    }
    if (_uBytesToRead == 0u || m_uCursor >= m_pBytes->size())
    {
      return true;
    }
    if (_pDst == nullptr)
    {
      return false;
    }
    const size_t uAvail = m_pBytes->size() - static_cast<size_t>(m_uCursor);
    const size_t uToCopy = std::min(_uBytesToRead, uAvail);
    std::memcpy(_pDst, m_pBytes->data() + m_uCursor, uToCopy);
    m_uCursor += static_cast<uint64_t>(uToCopy);
    _ruOutBytesRead = uToCopy;
    return true;
  }

  [[nodiscard]] bool Seek(int64_t _iByteOffset, audio::EAudioSeekOrigin _eOrigin) noexcept override
  {
    if (m_pBytes == nullptr)
    {
      return false;
    }
    int64_t iTarget = 0;
    switch (_eOrigin)
    {
      case audio::EAudioSeekOrigin::Begin:
        iTarget = _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::Current:
        iTarget = static_cast<int64_t>(m_uCursor) + _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::End:
        iTarget = static_cast<int64_t>(m_pBytes->size()) + _iByteOffset;
        break;
      default:
        return false;
    }
    if (iTarget < 0 || static_cast<uint64_t>(iTarget) > m_pBytes->size())
    {
      return false;
    }
    m_uCursor = static_cast<uint64_t>(iTarget);
    return true;
  }

  [[nodiscard]] bool Tell(uint64_t& _ruOutCursor) const noexcept override
  {
    _ruOutCursor = m_uCursor;
    return true;
  }

  [[nodiscard]] bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept override
  {
    _ruOutTotalBytes = (m_pBytes != nullptr) ? static_cast<uint64_t>(m_pBytes->size()) : 0ull;
    return true;
  }

  [[nodiscard]] std::unique_ptr<audio::IAudioDataSource> Clone() const noexcept override
  {
    return std::unique_ptr<audio::IAudioDataSource>(
        new (std::nothrow) CMemoryAudioDataSource(m_pBytes));
  }

private:
  std::shared_ptr<const std::vector<uint8_t>> m_pBytes{};
  uint64_t m_uCursor = 0ull;
};

class CMemoryAudioStreamResolver final : public audio::IAudioStreamResolver
{
public:
  explicit CMemoryAudioStreamResolver(std::shared_ptr<const std::vector<uint8_t>> _pBytes) noexcept
      : m_pBytes(std::move(_pBytes))
  {
  }

  [[nodiscard]] std::unique_ptr<audio::IAudioDataSource> OpenAudioStream(
      std::string_view _svVirtualPath,
      std::string_view _svResolvedPath) const noexcept override
  {
    (void)_svVirtualPath;
    (void)_svResolvedPath;
    return std::unique_ptr<audio::IAudioDataSource>(
        new (std::nothrow) CMemoryAudioDataSource(m_pBytes));
  }

private:
  std::shared_ptr<const std::vector<uint8_t>> m_pBytes{};
};

[[nodiscard]] bool NearlyEqual(float _fA, float _fB, float _fEps = 1e-5f) noexcept
{
  return std::fabs(_fA - _fB) <= _fEps;
}

} // namespace

TEST_CASE("F8_01b_UiAudio: .fontb SDF and MSDF round-trip, determinism, and CAssetManager load",
          "[F8_01b_UiAudio][fontb]")
{
  assets::CAssetCodecRegistry oRegistry;
  REQUIRE(assets::RegisterUiAudioConfigBinaryCodecs(oRegistry));
  // Registration is idempotent.
  REQUIRE(assets::RegisterUiAudioConfigBinaryCodecs(oRegistry));
  REQUIRE(oRegistry.FindCodec(assets::kBinaryTypeUiFont, assets::EPlatformTag::Generic) != nullptr);
  REQUIRE(oRegistry.FindCodecByExtension(".fontb", assets::EPlatformTag::PC_Vulkan) != nullptr);

  // 1. Built-in procedural ASCII SDF font round-trip.
  ui::CUiFontAsset oSdfSrc = ui::CUiFontAsset::CreateBuiltinAsciiSdfFont();
  oSdfSrc.m_sAtlasTexturePath = "ui\\fonts\\BuiltinSdf.png";
  oSdfSrc.m_uAtlasTextureAssetId = assets::HashAssetPath(oSdfSrc.m_sAtlasTexturePath);

  assets::CBinaryWriter oWriter;
  assets::EBinaryError eErr = assets::EBinaryError::None;
  std::string sErr;
  REQUIRE(oRegistry.Encode(
      assets::kBinaryTypeUiFont,
      oSdfSrc,
      oWriter,
      assets::EPlatformTag::Generic,
      oSdfSrc.m_uAtlasTextureAssetId,
      &eErr,
      &sErr));
  REQUIRE(eErr == assets::EBinaryError::None);

  ui::CUiFontAsset oSdfDst;
  assets::AssetBinaryHeader oHeader{};
  REQUIRE(oRegistry.Decode(
      oWriter.Data(),
      oWriter.Size(),
      assets::kBinaryTypeUiFont,
      oSdfDst,
      assets::EPlatformTag::iOS_Metal,
      true,
      false,
      &oHeader,
      &eErr,
      &sErr));
  REQUIRE(oHeader.m_ePlatformTag == assets::EPlatformTag::Generic);
  REQUIRE(oSdfDst.m_eAtlasKind == ui::EUiFontAtlasKind::Sdf);
  REQUIRE(oSdfDst.m_sFontName == oSdfSrc.m_sFontName);
  REQUIRE(oSdfDst.m_sAtlasTexturePath == "ui/fonts/builtinsdf.png");
  REQUIRE(oSdfDst.m_uAtlasTextureAssetId == oSdfSrc.m_uAtlasTextureAssetId);
  REQUIRE(oSdfDst.m_vctGlyphs.size() == oSdfSrc.m_vctGlyphs.size());

  const ui::SUiTextMeasureResult oMeasureSrc = oSdfSrc.MeasureTextUtf8("EngineV4 HUD 123", 24.0f);
  const ui::SUiTextMeasureResult oMeasureDst = oSdfDst.MeasureTextUtf8("EngineV4 HUD 123", 24.0f);
  REQUIRE(NearlyEqual(oMeasureSrc.m_v2Size.m_fX, oMeasureDst.m_v2Size.m_fX));
  REQUIRE(NearlyEqual(oMeasureSrc.m_v2Size.m_fY, oMeasureDst.m_v2Size.m_fY));
  REQUIRE(oMeasureSrc.m_uVisibleGlyphCount == oMeasureDst.m_uVisibleGlyphCount);

  // 2. MSDF font with Unicode glyphs and kerning pairs (unsorted input -> bit-deterministic output).
  ui::CUiFontAsset oMsdfSrc;
  oMsdfSrc.m_sFontName = "InterMSDF";
  oMsdfSrc.m_sAtlasTexturePath = "ui/fonts/inter_msdf.texb";
  oMsdfSrc.m_eAtlasKind = ui::EUiFontAtlasKind::Msdf;
  oMsdfSrc.m_uAtlasWidth = 512u;
  oMsdfSrc.m_uAtlasHeight = 512u;
  oMsdfSrc.m_fEmSizePx = 48.0f;
  oMsdfSrc.m_fDistanceRangePx = 6.0f;
  oMsdfSrc.m_fLineHeightEm = 1.25f;
  oMsdfSrc.m_fAscenderEm = 0.92f;
  oMsdfSrc.m_fDescenderEm = -0.24f;
  oMsdfSrc.m_uFallbackCodepoint = static_cast<uint32_t>('?');

  ui::SUiGlyphMetrics oGlyphUnicode{};
  oGlyphUnicode.m_uCodepoint = 0x00F1u; // 'ñ'
  oGlyphUnicode.m_fAdvanceEm = 0.58f;
  oGlyphUnicode.m_fPlaneLeftEm = 0.05f;
  oGlyphUnicode.m_fPlaneTopEm = 0.80f;
  oGlyphUnicode.m_fPlaneRightEm = 0.52f;
  oGlyphUnicode.m_fPlaneBottomEm = 0.0f;
  oGlyphUnicode.m_fAtlasU0 = 0.25f;
  oGlyphUnicode.m_fAtlasV0 = 0.25f;
  oGlyphUnicode.m_fAtlasU1 = 0.50f;
  oGlyphUnicode.m_fAtlasV1 = 0.50f;
  oGlyphUnicode.m_bHasQuad = true;

  ui::SUiGlyphMetrics oGlyphA{};
  oGlyphA.m_uCodepoint = static_cast<uint32_t>('A');
  oGlyphA.m_fAdvanceEm = 0.65f;
  oGlyphA.m_fPlaneRightEm = 0.62f;
  oGlyphA.m_fPlaneTopEm = 0.72f;
  oGlyphA.m_fAtlasU1 = 0.25f;
  oGlyphA.m_fAtlasV1 = 0.25f;
  oGlyphA.m_bHasQuad = true;

  ui::SUiGlyphMetrics oGlyphV{};
  oGlyphV.m_uCodepoint = static_cast<uint32_t>('V');
  oGlyphV.m_fAdvanceEm = 0.64f;
  oGlyphV.m_fPlaneRightEm = 0.60f;
  oGlyphV.m_fPlaneTopEm = 0.72f;
  oGlyphV.m_fAtlasU0 = 0.50f;
  oGlyphV.m_fAtlasU1 = 0.75f;
  oGlyphV.m_fAtlasV1 = 0.25f;
  oGlyphV.m_bHasQuad = true;

  // Insert intentionally unsorted.
  oMsdfSrc.m_vctGlyphs = {oGlyphUnicode, oGlyphV, oGlyphA};
  oMsdfSrc.m_vctKerningPairs = {
      {static_cast<uint32_t>('V'), static_cast<uint32_t>('A'), -0.05f},
      {static_cast<uint32_t>('A'), static_cast<uint32_t>('V'), -0.08f}};

  assets::CBinaryWriter oWriterUnsorted;
  REQUIRE(oRegistry.Encode(assets::kBinaryTypeUiFont, oMsdfSrc, oWriterUnsorted));

  oMsdfSrc.FinalizeLookupTables();
  assets::CBinaryWriter oWriterSorted;
  REQUIRE(oRegistry.Encode(assets::kBinaryTypeUiFont, oMsdfSrc, oWriterSorted));
  REQUIRE(oWriterUnsorted.Buffer() == oWriterSorted.Buffer());

  ui::CUiFontAsset oMsdfDst;
  REQUIRE(oRegistry.Decode(
      oWriterSorted.Data(),
      oWriterSorted.Size(),
      assets::kBinaryTypeUiFont,
      oMsdfDst));
  REQUIRE(oMsdfDst.m_eAtlasKind == ui::EUiFontAtlasKind::Msdf);
  REQUIRE(oMsdfDst.m_uAtlasWidth == 512u);
  REQUIRE(oMsdfDst.m_uAtlasHeight == 512u);
  REQUIRE(NearlyEqual(oMsdfDst.m_fDistanceRangePx, 6.0f));
  REQUIRE(oMsdfDst.FindGlyph(static_cast<uint32_t>('A')) != nullptr);
  REQUIRE(oMsdfDst.FindGlyph(0x00F1u) != nullptr);
  REQUIRE(NearlyEqual(oMsdfDst.FindGlyph(0x00F1u)->m_fAdvanceEm, 0.58f));
  REQUIRE(NearlyEqual(
      oMsdfDst.GetKerningEm(static_cast<uint32_t>('A'), static_cast<uint32_t>('V')),
      -0.08f));
  REQUIRE(NearlyEqual(
      oMsdfDst.GetKerningEm(static_cast<uint32_t>('V'), static_cast<uint32_t>('A')),
      -0.05f));

  // 3. Corruption detection via XXHash64.
  std::vector<uint8_t> vctCorrupt = oWriterSorted.Buffer();
  vctCorrupt.back() ^= 0xFFu;
  ui::CUiFontAsset oCorruptDst;
  REQUIRE_FALSE(oRegistry.Decode(
      vctCorrupt.data(),
      vctCorrupt.size(),
      assets::kBinaryTypeUiFont,
      oCorruptDst,
      assets::EPlatformTag::Generic,
      true,
      false,
      nullptr,
      &eErr));
  REQUIRE(eErr == assets::EBinaryError::ChecksumMismatch);

  // 4. CAssetManager integration with PreferCookedAssets (.font -> .fontb).
  STempTestDir oTempDir("fontb_loader");
  REQUIRE(oTempDir.WriteBinaryFile("ui/hud.fontb", oWriterSorted.Buffer()));

  assets::CAssetManager oAssetManager;
  oAssetManager.SetAssetRoot(oTempDir.m_oPath.string());
  oAssetManager.SetPreferCookedAssets(true);
  REQUIRE(assets::RegisterUiAudioConfigBinaryLoaders(oAssetManager, nullptr, 4096u, &oRegistry));

  assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
  const scene::UiFontHandle hFont = oAssetManager.Load<ui::CUiFontAsset>("ui/hud.font", &eStatus);
  REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
  REQUIRE(hFont.IsValid());

  const ui::CUiFontAsset* pLoadedFont = oAssetManager.Get<ui::CUiFontAsset>(hFont);
  REQUIRE(pLoadedFont != nullptr);
  REQUIRE(pLoadedFont->m_sFontName == "InterMSDF");
  REQUIRE(pLoadedFont->FindGlyph(0x00F1u) != nullptr);
}

TEST_CASE("F8_01b_UiAudio: .audiob PCM/encoded round-trip, prefix inspection, and streaming loader",
          "[F8_01b_UiAudio][audiob]")
{
  assets::CAssetCodecRegistry oRegistry;
  REQUIRE(assets::RegisterUiAudioConfigBinaryCodecs(oRegistry));

  // 1. Procedural PCM F32 round-trip.
  audio::AudioClipAsset oToneSrc = audio::AudioClipAsset::CreateProceduralTone(440.0f, 0.1f, 48000u, 2u);
  REQUIRE(oToneSrc.IsValid());
  REQUIRE(oToneSrc.m_eFormat == audio::EAudioClipFormat::ProceduralPcmF32);
  REQUIRE_FALSE(oToneSrc.m_vctResidentBytes.empty());

  assets::CBinaryWriter oWriter;
  REQUIRE(oRegistry.Encode(assets::kBinaryTypeAudio, oToneSrc, oWriter));

  audio::AudioClipAsset oToneDst;
  REQUIRE(oRegistry.Decode(
      oWriter.Data(),
      oWriter.Size(),
      assets::kBinaryTypeAudio,
      oToneDst,
      assets::EPlatformTag::Quest_Vulkan));
  REQUIRE(oToneDst.m_eFormat == oToneSrc.m_eFormat);
  REQUIRE(oToneDst.m_uSampleRate == 48000u);
  REQUIRE(oToneDst.m_uChannels == 2u);
  REQUIRE(oToneDst.m_uTotalPcmFrames == oToneSrc.m_uTotalPcmFrames);
  REQUIRE(NearlyEqual(oToneDst.m_fDurationSeconds, oToneSrc.m_fDurationSeconds));
  REQUIRE(oToneDst.m_vctResidentBytes == oToneSrc.m_vctResidentBytes);

  // 2. Prefix inspection (only first 256 bytes of a larger .audiob file).
  audio::AudioClipAsset oMusicSrc;
  oMusicSrc.m_eFormat = audio::EAudioClipFormat::OggVorbis;
  oMusicSrc.m_uSampleRate = 44100u;
  oMusicSrc.m_uChannels = 2u;
  oMusicSrc.m_uTotalPcmFrames = 441000ull;
  oMusicSrc.m_fDurationSeconds = 10.0f;
  oMusicSrc.m_bPreferStreaming = true;
  oMusicSrc.m_vctResidentBytes.resize(8192u);
  for (size_t uIdx = 0u; uIdx < oMusicSrc.m_vctResidentBytes.size(); ++uIdx)
  {
    oMusicSrc.m_vctResidentBytes[uIdx] = static_cast<uint8_t>((uIdx * 37u + 13u) & 0xFFu);
  }

  assets::CBinaryWriter oMusicWriter;
  REQUIRE(oRegistry.Encode(assets::kBinaryTypeAudio, oMusicSrc, oMusicWriter));

  const size_t uPrefixLen = std::min<size_t>(256u, oMusicWriter.Size());
  assets::SAudioBinaryMeta oInspectedMeta{};
  uint64_t uAbsDataOffset = 0ull;
  uint64_t uDataSize = 0ull;
  std::string sInspectErr;
  REQUIRE(assets::CAudioBinaryCodec::InspectAudioDataRange(
      oMusicWriter.Data(),
      uPrefixLen,
      oInspectedMeta,
      uAbsDataOffset,
      uDataSize,
      &sInspectErr));
  REQUIRE(oInspectedMeta.m_eFormat == audio::EAudioClipFormat::OggVorbis);
  REQUIRE(oInspectedMeta.m_bPreferStreaming);
  REQUIRE(oInspectedMeta.m_uSampleRate == 44100u);
  REQUIRE(oInspectedMeta.m_uChannels == 2u);
  REQUIRE(oInspectedMeta.m_uTotalPcmFrames == 441000ull);
  REQUIRE(uDataSize == oMusicSrc.m_vctResidentBytes.size());
  REQUIRE((uAbsDataOffset % assets::kDefaultBinaryPayloadAlignment) == 0ull);
  REQUIRE(uAbsDataOffset + uDataSize <= oMusicWriter.Size());
  REQUIRE(std::memcmp(
              oMusicWriter.Data() + uAbsDataOffset,
              oMusicSrc.m_vctResidentBytes.data(),
              static_cast<size_t>(uDataSize)) == 0);

  // 3. Streaming load via custom IAudioStreamResolver (DATA chunk never copied into resident RAM).
  auto pSharedBytes = std::make_shared<std::vector<uint8_t>>(oMusicWriter.Buffer());
  CMemoryAudioStreamResolver oStreamResolver(pSharedBytes);
  assets::CAudioBinaryLoader oStreamLoader(1024u, &oStreamResolver, &oRegistry);

  assets::AssetLoadContext oCtx{};
  oCtx.m_sVirtualPath = "audio/bgm.audiob";
  audio::AudioClipAsset oStreamedClip;
  REQUIRE(oStreamLoader.Load(oCtx, oStreamedClip));
  REQUIRE(oStreamedClip.m_bPreferStreaming);
  REQUIRE(oStreamedClip.m_vctResidentBytes.empty());
  REQUIRE(oStreamedClip.m_pStreamPrototype != nullptr);

  uint64_t uStreamSize = 0ull;
  REQUIRE(oStreamedClip.m_pStreamPrototype->GetSize(uStreamSize));
  REQUIRE(uStreamSize == oMusicSrc.m_vctResidentBytes.size());

  // Clone stream, seek, and read slice to verify exact sub-range bounds.
  std::unique_ptr<audio::IAudioDataSource> pClone = oStreamedClip.m_pStreamPrototype->Clone();
  REQUIRE(pClone != nullptr);
  REQUIRE(pClone->Seek(100, audio::EAudioSeekOrigin::Begin));
  uint64_t uCursor = 0ull;
  REQUIRE(pClone->Tell(uCursor));
  REQUIRE(uCursor == 100ull);

  std::vector<uint8_t> vctSlice(256u, 0u);
  size_t uReadCount = 0u;
  REQUIRE(pClone->Read(vctSlice.data(), vctSlice.size(), uReadCount));
  REQUIRE(uReadCount == 256u);
  REQUIRE(std::memcmp(vctSlice.data(), oMusicSrc.m_vctResidentBytes.data() + 100u, 256u) == 0);

  // Seek near end and ensure reads clamp cleanly to DATA chunk boundary.
  REQUIRE(pClone->Seek(-16, audio::EAudioSeekOrigin::End));
  REQUIRE(pClone->Read(vctSlice.data(), 64u, uReadCount));
  REQUIRE(uReadCount == 16u);
  REQUIRE(std::memcmp(
              vctSlice.data(),
              oMusicSrc.m_vctResidentBytes.data() + oMusicSrc.m_vctResidentBytes.size() - 16u,
              16u) == 0);

  // 4. Disk-backed CAssetManager load (resident SFX vs streaming music).
  STempTestDir oTempDir("audiob_loader");
  REQUIRE(oTempDir.WriteBinaryFile("audio/sfx_hit.audiob", oWriter.Buffer()));
  REQUIRE(oTempDir.WriteBinaryFile("audio/bgm_theme.audiob", oMusicWriter.Buffer()));

  assets::CAssetManager oAssetManager;
  oAssetManager.SetAssetRoot(oTempDir.m_oPath.string());
  oAssetManager.SetPreferCookedAssets(true);
  REQUIRE(assets::RegisterUiAudioConfigBinaryLoaders(oAssetManager, nullptr, 65536u, &oRegistry));

  const scene::AudioClipHandle hSfx = oAssetManager.Load<audio::AudioClipAsset>("audio/sfx_hit.wav");
  REQUIRE(hSfx.IsValid());
  const audio::AudioClipAsset* pSfx = oAssetManager.Get<audio::AudioClipAsset>(hSfx);
  REQUIRE(pSfx != nullptr);
  REQUIRE_FALSE(pSfx->m_bPreferStreaming);
  REQUIRE(pSfx->m_vctResidentBytes == oToneSrc.m_vctResidentBytes);

  const scene::AudioClipHandle hBgm = oAssetManager.Load<audio::AudioClipAsset>("audio/bgm_theme.ogg");
  REQUIRE(hBgm.IsValid());
  const audio::AudioClipAsset* pBgm = oAssetManager.Get<audio::AudioClipAsset>(hBgm);
  REQUIRE(pBgm != nullptr);
  REQUIRE(pBgm->m_bPreferStreaming);
  REQUIRE(pBgm->m_vctResidentBytes.empty());
  REQUIRE(pBgm->m_pStreamPrototype != nullptr);

  std::vector<uint8_t> vctFirstBytes(32u, 0u);
  size_t uFileRead = 0u;
  REQUIRE(pBgm->m_pStreamPrototype->Read(vctFirstBytes.data(), 32u, uFileRead));
  REQUIRE(uFileRead == 32u);
  REQUIRE(std::memcmp(vctFirstBytes.data(), oMusicSrc.m_vctResidentBytes.data(), 32u) == 0);
}

TEST_CASE("F8_01b_UiAudio: game.bin manifest round-trip and disk loading",
          "[F8_01b_UiAudio][game_bin]")
{
  assets::CAssetCodecRegistry oRegistry;
  REQUIRE(assets::RegisterUiAudioConfigBinaryCodecs(oRegistry));

  game::SGameManifest oSrc;
  oSrc.m_sGameId = "orbital_frontier";
  oSrc.m_sGameTitle = "Orbital Frontier";
  oSrc.m_sGameVersion = "1.2.3";
  oSrc.m_uSaveDataVersion = 4u;
  oSrc.m_sBootSceneId = "main_menu";
  oSrc.m_sDefaultBindingsPath = "config/default_bindings.inputb";
  oSrc.m_sDefaultUiFontPath = "ui/inter_msdf.fontb";
  oSrc.m_sEngineAssetsRoot = "assets";
  oSrc.m_sGameAssetsRoot = "game_assets";

  oSrc.m_oWindow.m_sTitle = "Orbital Frontier (Shipping)";
  oSrc.m_oWindow.m_uWidth = 1920u;
  oSrc.m_oWindow.m_uHeight = 1080u;
  oSrc.m_oWindow.m_uTargetFps = 120u;
  oSrc.m_oWindow.m_fFixedTimestepSeconds = 1.0f / 120.0f;
  oSrc.m_oWindow.m_bVsync = false;
  oSrc.m_oWindow.m_bResizable = true;
  oSrc.m_oWindow.m_bFullscreen = true;
  oSrc.m_oWindow.m_sGraphicsPreset = "High";

  game::SGameSceneCatalogEntry oMenuScene;
  oMenuScene.m_sSceneId = "main_menu";
  oMenuScene.m_uSceneIdHash = game::HashSceneId(oMenuScene.m_sSceneId);
  oMenuScene.m_sVirtualPath = "scenes/main_menu.sceneb";
  oMenuScene.m_sDisplayName = "Main Menu";
  oMenuScene.m_vctPreloadAssets = {"ui/inter_msdf.fontb", "audio/menu_theme.audiob"};

  game::SGameSceneCatalogEntry oLevel1;
  oLevel1.m_sSceneId = "level_01";
  oLevel1.m_uSceneIdHash = game::HashSceneId(oLevel1.m_sSceneId);
  oLevel1.m_sVirtualPath = "scenes/level_01.sceneb";
  oLevel1.m_sDisplayName = "Orbital Dock";
  oLevel1.m_vctPreloadAssets = {"meshes/station.meshb", "vfx/thruster.psyb"};

  oSrc.m_vctScenes = {oMenuScene, oLevel1};
  REQUIRE(oSrc.IsValid());

  assets::CBinaryWriter oWriterA;
  assets::CBinaryWriter oWriterB;
  std::string sErr;
  REQUIRE(assets::CGameManifestBinaryCodec::SaveToBuffer(oSrc, oWriterA, &oRegistry, &sErr));
  REQUIRE(assets::CGameManifestBinaryCodec::SaveToBuffer(oSrc, oWriterB, &oRegistry, &sErr));
  REQUIRE(oWriterA.Buffer() == oWriterB.Buffer());

  game::SGameManifest oDst;
  REQUIRE(assets::CGameManifestBinaryCodec::LoadFromBuffer(
      oWriterA.Data(),
      oWriterA.Size(),
      oDst,
      &oRegistry,
      &sErr));
  REQUIRE(oDst.IsValid());
  REQUIRE(oDst.m_sGameId == oSrc.m_sGameId);
  REQUIRE(oDst.m_sGameTitle == oSrc.m_sGameTitle);
  REQUIRE(oDst.m_sGameVersion == oSrc.m_sGameVersion);
  REQUIRE(oDst.m_uSaveDataVersion == 4u);
  REQUIRE(oDst.m_sBootSceneId == "main_menu");
  REQUIRE(oDst.m_sDefaultBindingsPath == "config/default_bindings.inputb");
  REQUIRE(oDst.m_sDefaultUiFontPath == "ui/inter_msdf.fontb");
  REQUIRE(oDst.m_oWindow.m_uWidth == 1920u);
  REQUIRE(oDst.m_oWindow.m_uHeight == 1080u);
  REQUIRE(oDst.m_oWindow.m_uTargetFps == 120u);
  REQUIRE(NearlyEqual(oDst.m_oWindow.m_fFixedTimestepSeconds, 1.0f / 120.0f));
  REQUIRE_FALSE(oDst.m_oWindow.m_bVsync);
  REQUIRE(oDst.m_oWindow.m_bFullscreen);
  REQUIRE(oDst.m_oWindow.m_sGraphicsPreset == "High");
  REQUIRE(oDst.m_vctScenes.size() == 2u);

  const game::SGameSceneCatalogEntry* pFound = oDst.FindScene("level_01");
  REQUIRE(pFound != nullptr);
  REQUIRE(pFound->m_sVirtualPath == "scenes/level_01.sceneb");
  REQUIRE(pFound->m_vctPreloadAssets.size() == 2u);
  REQUIRE(oDst.FindSceneByHash(game::HashSceneId("main_menu")) != nullptr);

  // LoadFromVfsOrFile disk round-trip.
  STempTestDir oTempDir("game_bin");
  REQUIRE(oTempDir.WriteBinaryFile("game.bin", oWriterA.Buffer()));
  game::SGameManifest oDiskDst;
  REQUIRE(assets::CGameManifestBinaryCodec::LoadFromVfsOrFile(
      (oTempDir.m_oPath / "game.bin").string(),
      nullptr,
      oDiskDst,
      &oRegistry,
      &sErr));
  REQUIRE(oDiskDst.m_sGameId == "orbital_frontier");
  REQUIRE(oDiskDst.m_vctScenes.size() == 2u);
}

TEST_CASE("F8_01b_UiAudio: .inputb capture, binary round-trip, and live CInputSystem evaluation",
          "[F8_01b_UiAudio][inputb]")
{
  assets::CAssetCodecRegistry oRegistry;
  REQUIRE(assets::RegisterUiAudioConfigBinaryCodecs(oRegistry));

  input::CInputSystem oSrcInput;
  input::SInputSystemConfig oCfg{};
  oCfg.m_bRegisterDefaultActionsAndContexts = true;
  REQUIRE(oSrcInput.Initialize(oCfg));

  // Add a custom action and custom context with composite, gamepad, and XR 6DoF bindings.
  const input::ActionId uDashAction = input::HashActionName("Dash");
  const input::ActionId uAimPoseAction = input::HashActionName("AimPose");
  const input::ContextId uCombatCtx = input::HashContextName("Combat");

  REQUIRE(oSrcInput.RegisterAction("Dash", input::EActionValueType::Digital));
  REQUIRE(oSrcInput.RegisterAction("AimPose", input::EActionValueType::Pose6DoF));
  REQUIRE(oSrcInput.RegisterContext("Combat", 50, true));

  input::SActionBinding oDashKey = input::SActionBinding::MakeKey(uDashAction, input::EKeyCode::LeftShift, true);
  input::SActionBinding oMoveWasd = input::SActionBinding::MakeKeyComposite2D(
      input::kActionMove,
      input::EKeyCode::W,
      input::EKeyCode::S,
      input::EKeyCode::A,
      input::EKeyCode::D,
      true);
  input::SActionBinding oStick = input::SActionBinding::MakeGamepadStick2D(
      input::kActionMove,
      input::EGamepadAxis::LeftX,
      input::EGamepadAxis::LeftY,
      0.20f,
      0u,
      true);
  oStick.m_oProcessor.m_fSensitivityX = 1.5f;
  oStick.m_oProcessor.m_bInvertY = true;
  oStick.m_oProcessor.m_eDeadzoneMode = input::EDeadzoneMode::AxialScaled;

  input::SActionBinding oPoseBind =
      input::SActionBinding::MakeXrPose6DoF(uAimPoseAction, input::EXrPoseSlot::RightHandAim, false);

  REQUIRE(oSrcInput.AddBinding(uCombatCtx, oDashKey));
  REQUIRE(oSrcInput.AddBinding(uCombatCtx, oMoveWasd));
  REQUIRE(oSrcInput.AddBinding(uCombatCtx, oStick));
  REQUIRE(oSrcInput.AddBinding(uCombatCtx, oPoseBind));

  // Capture into SInputBindingsBinaryAsset and encode to .inputb.
  assets::SInputBindingsBinaryAsset oAssetSrc;
  assets::CInputBindingsBinaryCodec::CaptureFromInputSystem(oSrcInput, oAssetSrc);
  REQUIRE_FALSE(oAssetSrc.m_vctActions.empty());
  REQUIRE_FALSE(oAssetSrc.m_vctContexts.empty());

  assets::CBinaryWriter oWriter;
  REQUIRE(oRegistry.Encode(assets::kBinaryTypeInputBindings, oAssetSrc, oWriter));

  // Save to disk and reload via LoadFromVfsOrFile.
  STempTestDir oTempDir("inputb");
  REQUIRE(oTempDir.WriteBinaryFile("config/default_bindings.inputb", oWriter.Buffer()));

  assets::SInputBindingsBinaryAsset oAssetDst;
  std::string sErr;
  REQUIRE(assets::CInputBindingsBinaryCodec::LoadFromVfsOrFile(
      (oTempDir.m_oPath / "config/default_bindings.inputb").string(),
      nullptr,
      oAssetDst,
      &oRegistry,
      &sErr));
  REQUIRE(oAssetDst.m_vctActions.size() == oAssetSrc.m_vctActions.size());
  REQUIRE(oAssetDst.m_vctContexts.size() == oAssetSrc.m_vctContexts.size());

  // Apply decoded .inputb into a clean CInputSystem (with defaults disabled) and verify live evaluation.
  input::CInputSystem oDstInput;
  input::SInputSystemConfig oCleanCfg{};
  oCleanCfg.m_bRegisterDefaultActionsAndContexts = false;
  REQUIRE(oDstInput.Initialize(oCleanCfg));
  REQUIRE(assets::CInputBindingsBinaryCodec::ApplyToInputSystem(oAssetDst, oDstInput, true));

  const input::SInputContextDesc* pCombatDesc = oDstInput.FindContextDesc(uCombatCtx);
  REQUIRE(pCombatDesc != nullptr);
  REQUIRE(pCombatDesc->m_iPriority == 50);
  REQUIRE(pCombatDesc->m_bBlocksLowerContexts);

  REQUIRE(oDstInput.PushContext(uCombatCtx));
  oDstInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::LeftShift, true));
  oDstInput.PushEvent(input::SInputEvent::MakeKey(input::EKeyCode::W, true));

  input::SInputPose6DoF oPose{};
  oPose.m_eSlot = input::EXrPoseSlot::RightHandAim;
  oPose.m_v3Position = core::math::Vec3(1.0f, 1.5f, -0.5f);
  oPose.m_uTrackingFlags = input::ToPoseTrackingMask(input::EPoseTrackingFlags::FullyTracked);
  oDstInput.PushEvent(input::SInputEvent::MakePose6DoF(oPose));

  oDstInput.Update(1.0f / 60.0f);

  REQUIRE(oDstInput.IsActionDown(uDashAction));
  REQUIRE(oDstInput.WasActionPressed(uDashAction));
  const core::math::Vec2 v2Move = oDstInput.GetActionAxis2D(input::kActionMove);
  REQUIRE(NearlyEqual(v2Move.m_fY, 1.0f));
  const input::SInputPose6DoF& roEvaluatedPose = oDstInput.GetActionPose6DoF(uAimPoseAction);
  REQUIRE(roEvaluatedPose.IsTracked());
  REQUIRE(NearlyEqual(roEvaluatedPose.m_v3Position.m_fY, 1.5f));
}
