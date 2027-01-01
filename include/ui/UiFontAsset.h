#pragma once

#include "assets/AssetLoader.h"
#include "assets/AssetTypes.h"
#include "ui/UiTypes.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ui
{

inline constexpr uint32_t kUiFontSchemaVersion = 1u;
inline constexpr uint32_t kUiAsciiFastLutSize = 128u;
inline constexpr uint32_t kInvalidGlyphIndex = 0xFFFFFFFFu;

// Pre-generated distance-field atlas encoding (zero runtime TTF rasterization, F7-04a & F8-01b .fontb ready).
enum class EUiFontAtlasKind : uint8_t
{
  Sdf = 0u,
  Msdf = 1u
};

// Per-codepoint plane bounds (normalized to emSize) and atlas UV coordinates.
struct SUiGlyphMetrics
{
  uint32_t m_uCodepoint = 0u;
  float m_fAdvanceEm = 0.0f;
  float m_fPlaneLeftEm = 0.0f;
  float m_fPlaneTopEm = 0.0f;
  float m_fPlaneRightEm = 0.0f;
  float m_fPlaneBottomEm = 0.0f;
  float m_fAtlasU0 = 0.0f;
  float m_fAtlasV0 = 0.0f;
  float m_fAtlasU1 = 0.0f;
  float m_fAtlasV1 = 0.0f;
  bool m_bHasQuad = false;
};

// Sorted kerning adjustment pair in em units (binary-searched by packed 64-bit key, zero hash overhead).
struct SUiKerningPair
{
  uint32_t m_uLeftCodepoint = 0u;
  uint32_t m_uRightCodepoint = 0u;
  float m_fAdvanceDeltaEm = 0.0f;

  [[nodiscard]] constexpr uint64_t PackedKey() const noexcept
  {
    return (static_cast<uint64_t>(m_uLeftCodepoint) << 32u) | static_cast<uint64_t>(m_uRightCodepoint);
  }
};

// Text measurement output in virtual canvas pixels.
struct SUiTextMeasureResult
{
  core::math::Vec2 m_v2Size = core::math::Vec2::Zero();
  uint32_t m_uLineCount = 0u;
  uint32_t m_uVisibleGlyphCount = 0u;
};

// Pre-generated SDF / MSDF Font Asset loaded via CAssetManager (F7-04a).
//
// Invariants:
// - Zero Runtime TTF Rasterization: Loads pre-baked metrics + an SDF/MSDF texture atlas (.png/.ktx2/.dds)
//   from CAssetManager (compatible with msdf-atlas-gen JSON & EngineV4 .font v1 schema, and F8-01b .fontb).
// - O(1) ASCII + O(log N) Unicode Lookup: Builds an inline 128-entry ASCII index table alongside a
//   codepoint-sorted m_vctGlyphs vector during FinalizeLookupTables().
class CUiFontAsset
{
public:
  CUiFontAsset() noexcept;
  ~CUiFontAsset() noexcept = default;

  CUiFontAsset(const CUiFontAsset&) = default;
  CUiFontAsset& operator=(const CUiFontAsset&) = default;

  CUiFontAsset(CUiFontAsset&&) noexcept = default;
  CUiFontAsset& operator=(CUiFontAsset&&) noexcept = default;

  uint32_t m_uSchemaVersion = kUiFontSchemaVersion;
  std::string m_sFontName{};
  std::string m_sAtlasTexturePath{};
  assets::AssetID m_uAtlasTextureAssetId = assets::kInvalidAssetID;
  scene::TextureHandle m_hAtlasTexture = scene::TextureHandle::Invalid();
  uint32_t m_uAtlasBindlessIndex = render::kInvalidBindlessIndex;

  EUiFontAtlasKind m_eAtlasKind = EUiFontAtlasKind::Msdf;
  uint32_t m_uAtlasWidth = 0u;
  uint32_t m_uAtlasHeight = 0u;
  float m_fEmSizePx = 32.0f;
  float m_fDistanceRangePx = 4.0f;
  float m_fLineHeightEm = 1.2f;
  float m_fAscenderEm = 0.95f;
  float m_fDescenderEm = -0.25f;
  uint32_t m_uFallbackCodepoint = static_cast<uint32_t>('?');

  std::vector<SUiGlyphMetrics> m_vctGlyphs{};
  std::vector<SUiKerningPair> m_vctKerningPairs{};

  void Clear() noexcept;

  // Sorts m_vctGlyphs and m_vctKerningPairs and populates the O(1) ASCII fast lookup table.
  void FinalizeLookupTables() noexcept;

  [[nodiscard]] bool IsValid() const noexcept;

  [[nodiscard]] const SUiGlyphMetrics* FindGlyph(uint32_t _uCodepoint) const noexcept;
  [[nodiscard]] float GetKerningEm(uint32_t _uLeftCodepoint, uint32_t _uRightCodepoint) const noexcept;

  [[nodiscard]] SUiTextMeasureResult MeasureTextUtf8(
      std::string_view _svUtf8Text,
      float _fFontSizePx,
      float _fLetterSpacingPx = 0.0f,
      float _fMaxWrapWidthPx = 0.0f) const noexcept;

  // Builds a self-contained procedural ASCII SDF font + RGBA8 distance-field atlas in memory
  // so boot loading screens, debug HUDs, and headless tests render crisp text without external files.
  [[nodiscard]] static CUiFontAsset CreateBuiltinAsciiSdfFont(
      std::vector<uint8_t>* _pOutAtlasRgba8 = nullptr,
      uint32_t* _puOutAtlasWidth = nullptr,
      uint32_t* _puOutAtlasHeight = nullptr);

private:
  std::array<uint32_t, kUiAsciiFastLutSize> m_auAsciiGlyphIndices{};
};

// Modular CAssetManager loader for .font JSON descriptors (EngineV4 v1 + msdf-atlas-gen JSON).
class CUiFontLoader final : public assets::IAssetLoader<CUiFontAsset>
{
public:
  CUiFontLoader() noexcept = default;
  ~CUiFontLoader() noexcept override = default;

  [[nodiscard]] bool Load(const assets::AssetLoadContext& _rContext, CUiFontAsset& _rOutFont) override;
  [[nodiscard]] bool FinalizeUpload(const assets::AssetLoadContext& _rContext, CUiFontAsset& _rFont) override;
  void Unload(CUiFontAsset& _rFont) noexcept override;

  [[nodiscard]] static bool LoadFromFile(
      std::string_view _svFilePath,
      CUiFontAsset& _rOutFont,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool LoadFromJsonString(
      std::string_view _svJsonText,
      CUiFontAsset& _rOutFont,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SerializeToJsonString(
      const CUiFontAsset& _roFont,
      std::string& _rsOutJsonText,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);

  [[nodiscard]] static bool SaveToFile(
      std::string_view _svFilePath,
      const CUiFontAsset& _roFont,
      bool _bPrettyPrint = true,
      std::string* _pOutError = nullptr);
};

} // namespace ui

ASSETS_BIND_HANDLE_TAG(ui::CUiFontAsset, scene::UiFontTag)
