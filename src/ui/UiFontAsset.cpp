#include "ui/UiFontAsset.h"

#include "assets/AssetManager.h"
#include "assets/TextureAsset.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

namespace ui
{

namespace
{

using Json = nlohmann::json;

void SetError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_svMessage.data(), _svMessage.size());
  }
}

// Decodes the next UTF-8 codepoint from _svText starting at _ruCursor.
// Advances _ruCursor by at least 1 byte on any non-empty remainder.
[[nodiscard]] uint32_t DecodeNextUtf8Codepoint(std::string_view _svText, size_t& _ruCursor) noexcept
{
  if (_ruCursor >= _svText.size())
  {
    return 0u;
  }

  const uint8_t uByte0 = static_cast<uint8_t>(_svText[_ruCursor]);
  if ((uByte0 & 0x80u) == 0u)
  {
    ++_ruCursor;
    return static_cast<uint32_t>(uByte0);
  }

  if (((uByte0 & 0xE0u) == 0xC0u) && (_ruCursor + 1u < _svText.size()))
  {
    const uint8_t uByte1 = static_cast<uint8_t>(_svText[_ruCursor + 1u]);
    if ((uByte1 & 0xC0u) == 0x80u)
    {
      _ruCursor += 2u;
      return (static_cast<uint32_t>(uByte0 & 0x1Fu) << 6u) |
             static_cast<uint32_t>(uByte1 & 0x3Fu);
    }
  }
  else if (((uByte0 & 0xF0u) == 0xE0u) && (_ruCursor + 2u < _svText.size()))
  {
    const uint8_t uByte1 = static_cast<uint8_t>(_svText[_ruCursor + 1u]);
    const uint8_t uByte2 = static_cast<uint8_t>(_svText[_ruCursor + 2u]);
    if (((uByte1 & 0xC0u) == 0x80u) && ((uByte2 & 0xC0u) == 0x80u))
    {
      _ruCursor += 3u;
      return (static_cast<uint32_t>(uByte0 & 0x0Fu) << 12u) |
             (static_cast<uint32_t>(uByte1 & 0x3Fu) << 6u) |
             static_cast<uint32_t>(uByte2 & 0x3Fu);
    }
  }
  else if (((uByte0 & 0xF8u) == 0xF0u) && (_ruCursor + 3u < _svText.size()))
  {
    const uint8_t uByte1 = static_cast<uint8_t>(_svText[_ruCursor + 1u]);
    const uint8_t uByte2 = static_cast<uint8_t>(_svText[_ruCursor + 2u]);
    const uint8_t uByte3 = static_cast<uint8_t>(_svText[_ruCursor + 3u]);
    if (((uByte1 & 0xC0u) == 0x80u) && ((uByte2 & 0xC0u) == 0x80u) && ((uByte3 & 0xC0u) == 0x80u))
    {
      _ruCursor += 4u;
      return (static_cast<uint32_t>(uByte0 & 0x07u) << 18u) |
             (static_cast<uint32_t>(uByte1 & 0x3Fu) << 12u) |
             (static_cast<uint32_t>(uByte2 & 0x3Fu) << 6u) |
             static_cast<uint32_t>(uByte3 & 0x3Fu);
    }
  }

  ++_ruCursor;
  return static_cast<uint32_t>('?');
}

[[nodiscard]] bool ReadFloat(const Json& _roObj, const char* _pKey, float& _rfOut) noexcept
{
  auto it = _roObj.find(_pKey);
  if ((it == _roObj.end()) || !it->is_number())
  {
    return false;
  }
  const double dVal = it->get<double>();
  if (!std::isfinite(dVal))
  {
    return false;
  }
  _rfOut = static_cast<float>(dVal);
  return true;
}

[[nodiscard]] bool ReadUInt32(const Json& _roObj, const char* _pKey, uint32_t& _ruOut) noexcept
{
  auto it = _roObj.find(_pKey);
  if ((it == _roObj.end()) || !it->is_number_integer())
  {
    return false;
  }
  const int64_t iVal = it->get<int64_t>();
  if ((iVal < 0) || (iVal > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())))
  {
    return false;
  }
  _ruOut = static_cast<uint32_t>(iVal);
  return true;
}

[[nodiscard]] bool ReadString(const Json& _roObj, const char* _pKey, std::string& _rsOut)
{
  auto it = _roObj.find(_pKey);
  if ((it == _roObj.end()) || !it->is_string())
  {
    return false;
  }
  _rsOut = it->get<std::string>();
  return true;
}

[[nodiscard]] std::string ResolveSiblingVirtualPath(
    std::string_view _svParentVirtualPath,
    std::string_view _svChildPath)
{
  if (_svChildPath.empty())
  {
    return {};
  }
  if ((_svChildPath.find('/') != std::string_view::npos) ||
      (_svChildPath.find('\\') != std::string_view::npos))
  {
    return std::string(_svChildPath);
  }
  const size_t uLastSlash = _svParentVirtualPath.find_last_of("/\\");
  if (uLastSlash == std::string_view::npos)
  {
    return std::string(_svChildPath);
  }
  std::string sCombined(_svParentVirtualPath.substr(0u, uLastSlash + 1u));
  sCombined.append(_svChildPath.data(), _svChildPath.size());
  return sCombined;
}

// Compact 5x7 ASCII font bitmaps for printable characters 32..126 (95 glyphs).
// Each glyph has 7 rows; bits 4..0 (MSB to LSB) represent columns 0..4.
inline constexpr uint8_t kAscii5x7Bitmaps[95][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 32 ' '
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}, // 33 '!'
    {0x0A, 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00}, // 34 '"'
    {0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A}, // 35 '#'
    {0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04}, // 36 '$'
    {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}, // 37 '%'
    {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}, // 38 '&'
    {0x04, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00}, // 39 '''
    {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}, // 40 '('
    {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}, // 41 ')'
    {0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00}, // 42 '*'
    {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}, // 43 '+'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x08}, // 44 ','
    {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}, // 45 '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}, // 46 '.'
    {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}, // 47 '/'
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, // 48 '0'
    {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 49 '1'
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, // 50 '2'
    {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}, // 51 '3'
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, // 52 '4'
    {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}, // 53 '5'
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, // 54 '6'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, // 55 '7'
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, // 56 '8'
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}, // 57 '9'
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}, // 58 ':'
    {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08}, // 59 ';'
    {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}, // 60 '<'
    {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}, // 61 '='
    {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}, // 62 '>'
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}, // 63 '?'
    {0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E}, // 64 '@'
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 65 'A'
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, // 66 'B'
    {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}, // 67 'C'
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, // 68 'D'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, // 69 'E'
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, // 70 'F'
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, // 71 'G'
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // 72 'H'
    {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 73 'I'
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}, // 74 'J'
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, // 75 'K'
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, // 76 'L'
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, // 77 'M'
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, // 78 'N'
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 79 'O'
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, // 80 'P'
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, // 81 'Q'
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, // 82 'R'
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, // 83 'S'
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // 84 'T'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // 85 'U'
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 86 'V'
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}, // 87 'W'
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, // 88 'X'
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, // 89 'Y'
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}, // 90 'Z'
    {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E}, // 91 '['
    {0x10, 0x10, 0x08, 0x04, 0x02, 0x01, 0x01}, // 92 '\'
    {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E}, // 93 ']'
    {0x04, 0x0A, 0x11, 0x00, 0x00, 0x00, 0x00}, // 94 '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}, // 95 '_'
    {0x08, 0x04, 0x02, 0x00, 0x00, 0x00, 0x00}, // 96 '`'
    {0x00, 0x00, 0x0E, 0x01, 0x0F, 0x11, 0x0F}, // 97 'a'
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x1E}, // 98 'b'
    {0x00, 0x00, 0x0E, 0x10, 0x10, 0x11, 0x0E}, // 99 'c'
    {0x01, 0x01, 0x0D, 0x13, 0x11, 0x11, 0x0F}, // 100 'd'
    {0x00, 0x00, 0x0E, 0x11, 0x1F, 0x10, 0x0E}, // 101 'e'
    {0x06, 0x09, 0x08, 0x1C, 0x08, 0x08, 0x08}, // 102 'f'
    {0x00, 0x0F, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 103 'g'
    {0x10, 0x10, 0x16, 0x19, 0x11, 0x11, 0x11}, // 104 'h'
    {0x04, 0x00, 0x0C, 0x04, 0x04, 0x04, 0x0E}, // 105 'i'
    {0x02, 0x00, 0x06, 0x02, 0x02, 0x12, 0x0C}, // 106 'j'
    {0x10, 0x10, 0x12, 0x14, 0x18, 0x14, 0x12}, // 107 'k'
    {0x0C, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}, // 108 'l'
    {0x00, 0x00, 0x1A, 0x15, 0x15, 0x11, 0x11}, // 109 'm'
    {0x00, 0x00, 0x16, 0x19, 0x11, 0x11, 0x11}, // 110 'n'
    {0x00, 0x00, 0x0E, 0x11, 0x11, 0x11, 0x0E}, // 111 'o'
    {0x00, 0x00, 0x1E, 0x11, 0x1E, 0x10, 0x10}, // 112 'p'
    {0x00, 0x00, 0x0D, 0x13, 0x0F, 0x01, 0x01}, // 113 'q'
    {0x00, 0x00, 0x16, 0x19, 0x10, 0x10, 0x10}, // 114 'r'
    {0x00, 0x00, 0x0E, 0x10, 0x0E, 0x01, 0x1E}, // 115 's'
    {0x08, 0x08, 0x1C, 0x08, 0x08, 0x09, 0x06}, // 116 't'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x13, 0x0D}, // 117 'u'
    {0x00, 0x00, 0x11, 0x11, 0x11, 0x0A, 0x04}, // 118 'v'
    {0x00, 0x00, 0x11, 0x11, 0x15, 0x15, 0x0A}, // 119 'w'
    {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}, // 120 'x'
    {0x00, 0x00, 0x11, 0x11, 0x0F, 0x01, 0x0E}, // 121 'y'
    {0x00, 0x00, 0x1F, 0x02, 0x04, 0x08, 0x1F}, // 122 'z'
    {0x02, 0x04, 0x04, 0x08, 0x04, 0x04, 0x02}, // 123 '{'
    {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // 124 '|'
    {0x08, 0x04, 0x04, 0x02, 0x04, 0x04, 0x08}, // 125 '}'
    {0x00, 0x00, 0x08, 0x15, 0x02, 0x00, 0x00}  // 126 '~'
};

[[nodiscard]] bool SampleAscii5x7Pixel(uint32_t _uGlyphIndex, int _iX, int _iY) noexcept
{
  if ((_iX < 0) || (_iX >= 5) || (_iY < 0) || (_iY >= 7))
  {
    return false;
  }
  const uint8_t uRowBits = kAscii5x7Bitmaps[_uGlyphIndex][_iY];
  return ((uRowBits >> (4 - _iX)) & 1u) != 0u;
}

} // namespace

CUiFontAsset::CUiFontAsset() noexcept
{
  m_auAsciiGlyphIndices.fill(kInvalidGlyphIndex);
}

void CUiFontAsset::Clear() noexcept
{
  m_uSchemaVersion = kUiFontSchemaVersion;
  m_sFontName.clear();
  m_sAtlasTexturePath.clear();
  m_uAtlasTextureAssetId = assets::kInvalidAssetID;
  m_hAtlasTexture = scene::TextureHandle::Invalid();
  m_uAtlasBindlessIndex = render::kInvalidBindlessIndex;

  m_eAtlasKind = EUiFontAtlasKind::Msdf;
  m_uAtlasWidth = 0u;
  m_uAtlasHeight = 0u;
  m_fEmSizePx = 32.0f;
  m_fDistanceRangePx = 4.0f;
  m_fLineHeightEm = 1.2f;
  m_fAscenderEm = 0.95f;
  m_fDescenderEm = -0.25f;
  m_uFallbackCodepoint = static_cast<uint32_t>('?');

  m_vctGlyphs.clear();
  m_vctKerningPairs.clear();
  m_auAsciiGlyphIndices.fill(kInvalidGlyphIndex);
}

void CUiFontAsset::FinalizeLookupTables() noexcept
{
  std::sort(
      m_vctGlyphs.begin(),
      m_vctGlyphs.end(),
      [](const SUiGlyphMetrics& _roA, const SUiGlyphMetrics& _roB) noexcept
      {
        return _roA.m_uCodepoint < _roB.m_uCodepoint;
      });

  // Deduplicate identical codepoints (keep last occurrence or first; keep first for determinism).
  auto itUniqueEnd = std::unique(
      m_vctGlyphs.begin(),
      m_vctGlyphs.end(),
      [](const SUiGlyphMetrics& _roA, const SUiGlyphMetrics& _roB) noexcept
      {
        return _roA.m_uCodepoint == _roB.m_uCodepoint;
      });
  m_vctGlyphs.erase(itUniqueEnd, m_vctGlyphs.end());

  std::sort(
      m_vctKerningPairs.begin(),
      m_vctKerningPairs.end(),
      [](const SUiKerningPair& _roA, const SUiKerningPair& _roB) noexcept
      {
        return _roA.PackedKey() < _roB.PackedKey();
      });

  m_auAsciiGlyphIndices.fill(kInvalidGlyphIndex);
  for (uint32_t uIdx = 0u; uIdx < static_cast<uint32_t>(m_vctGlyphs.size()); ++uIdx)
  {
    const uint32_t uCp = m_vctGlyphs[uIdx].m_uCodepoint;
    if (uCp < kUiAsciiFastLutSize)
    {
      m_auAsciiGlyphIndices[uCp] = uIdx;
    }
  }
}

bool CUiFontAsset::IsValid() const noexcept
{
  return !m_vctGlyphs.empty() &&
         (m_fEmSizePx > 0.0f) &&
         (m_fLineHeightEm > 0.0f) &&
         (m_fDistanceRangePx > 0.0f);
}

const SUiGlyphMetrics* CUiFontAsset::FindGlyph(uint32_t _uCodepoint) const noexcept
{
  auto FindExact = [this](uint32_t _uCp) noexcept -> const SUiGlyphMetrics*
  {
    if (_uCp < kUiAsciiFastLutSize)
    {
      const uint32_t uIndex = m_auAsciiGlyphIndices[_uCp];
      if ((uIndex != kInvalidGlyphIndex) && (uIndex < m_vctGlyphs.size()))
      {
        return &m_vctGlyphs[uIndex];
      }
      return nullptr;
    }

    auto it = std::lower_bound(
        m_vctGlyphs.begin(),
        m_vctGlyphs.end(),
        _uCp,
        [](const SUiGlyphMetrics& _roGlyph, uint32_t _uValue) noexcept
        {
          return _roGlyph.m_uCodepoint < _uValue;
        });

    if ((it != m_vctGlyphs.end()) && (it->m_uCodepoint == _uCp))
    {
      return &(*it);
    }
    return nullptr;
  };

  if (const SUiGlyphMetrics* pGlyph = FindExact(_uCodepoint))
  {
    return pGlyph;
  }

  if (_uCodepoint != m_uFallbackCodepoint)
  {
    return FindExact(m_uFallbackCodepoint);
  }

  return nullptr;
}

float CUiFontAsset::GetKerningEm(uint32_t _uLeftCodepoint, uint32_t _uRightCodepoint) const noexcept
{
  if (m_vctKerningPairs.empty())
  {
    return 0.0f;
  }

  const uint64_t uKey =
      (static_cast<uint64_t>(_uLeftCodepoint) << 32u) | static_cast<uint64_t>(_uRightCodepoint);

  auto it = std::lower_bound(
      m_vctKerningPairs.begin(),
      m_vctKerningPairs.end(),
      uKey,
      [](const SUiKerningPair& _roPair, uint64_t _uTargetKey) noexcept
      {
        return _roPair.PackedKey() < _uTargetKey;
      });

  if ((it != m_vctKerningPairs.end()) && (it->PackedKey() == uKey))
  {
    return it->m_fAdvanceDeltaEm;
  }
  return 0.0f;
}

SUiTextMeasureResult CUiFontAsset::MeasureTextUtf8(
    std::string_view _svUtf8Text,
    float _fFontSizePx,
    float _fLetterSpacingPx,
    float _fMaxWrapWidthPx) const noexcept
{
  SUiTextMeasureResult oResult{};
  if (_svUtf8Text.empty() || (_fFontSizePx <= 0.0f) || m_vctGlyphs.empty())
  {
    return oResult;
  }

  const float fLineHeightPx = m_fLineHeightEm * _fFontSizePx;
  float fCurrentLineWidth = 0.0f;
  float fMaxLineWidth = 0.0f;
  uint32_t uLineCount = 1u;
  uint32_t uPrevCodepoint = 0u;
  bool bLineHasGlyph = false;

  size_t uCursor = 0u;
  while (uCursor < _svUtf8Text.size())
  {
    const uint32_t uCodepoint = DecodeNextUtf8Codepoint(_svUtf8Text, uCursor);
    if (uCodepoint == static_cast<uint32_t>('\r'))
    {
      continue;
    }
    if (uCodepoint == static_cast<uint32_t>('\n'))
    {
      fMaxLineWidth = std::max(fMaxLineWidth, fCurrentLineWidth);
      fCurrentLineWidth = 0.0f;
      ++uLineCount;
      uPrevCodepoint = 0u;
      bLineHasGlyph = false;
      continue;
    }

    const SUiGlyphMetrics* pGlyph = FindGlyph(uCodepoint);
    if (pGlyph == nullptr)
    {
      continue;
    }

    const float fKerningPx =
        bLineHasGlyph ? (GetKerningEm(uPrevCodepoint, uCodepoint) * _fFontSizePx) : 0.0f;
    const float fSpacingPx = bLineHasGlyph ? _fLetterSpacingPx : 0.0f;
    const float fAdvancePx = pGlyph->m_fAdvanceEm * _fFontSizePx;
    const float fNextLineWidth = fCurrentLineWidth + fKerningPx + fSpacingPx + fAdvancePx;

    if ((_fMaxWrapWidthPx > 0.0f) && bLineHasGlyph && (fNextLineWidth > _fMaxWrapWidthPx))
    {
      fMaxLineWidth = std::max(fMaxLineWidth, fCurrentLineWidth);
      fCurrentLineWidth = fAdvancePx;
      ++uLineCount;
    }
    else
    {
      fCurrentLineWidth = fNextLineWidth;
    }

    if (pGlyph->m_bHasQuad)
    {
      ++oResult.m_uVisibleGlyphCount;
    }

    uPrevCodepoint = uCodepoint;
    bLineHasGlyph = true;
  }

  fMaxLineWidth = std::max(fMaxLineWidth, fCurrentLineWidth);
  oResult.m_v2Size = core::math::Vec2(fMaxLineWidth, static_cast<float>(uLineCount) * fLineHeightPx);
  oResult.m_uLineCount = uLineCount;
  return oResult;
}

CUiFontAsset CUiFontAsset::CreateBuiltinAsciiSdfFont(
    std::vector<uint8_t>* _pOutAtlasRgba8,
    uint32_t* _puOutAtlasWidth,
    uint32_t* _puOutAtlasHeight)
{
  constexpr uint32_t kCols = 16u;
  constexpr uint32_t kCellSize = 16u;
  constexpr uint32_t kAtlasWidth = kCols * kCellSize;  // 256
  constexpr uint32_t kAtlasHeight = 8u * kCellSize;    // 128 (power-of-two, fits 128 cells >= 95 glyphs)
  constexpr float kDistanceRangePx = 4.0f;
  constexpr int kGlyphOffsetX = 5; // 5px pad left, 6px pad right for 5px wide glyph
  constexpr int kGlyphOffsetY = 4; // 4px pad top, 5px pad bottom for 7px tall glyph

  CUiFontAsset oFont{};
  oFont.m_uSchemaVersion = kUiFontSchemaVersion;
  oFont.m_sFontName = "EngineV4_BuiltinAsciiSdf";
  oFont.m_eAtlasKind = EUiFontAtlasKind::Sdf;
  oFont.m_uAtlasWidth = kAtlasWidth;
  oFont.m_uAtlasHeight = kAtlasHeight;
  oFont.m_fEmSizePx = 10.0f;
  oFont.m_fDistanceRangePx = kDistanceRangePx;
  oFont.m_fLineHeightEm = 1.25f;
  oFont.m_fAscenderEm = 0.90f;
  oFont.m_fDescenderEm = -0.35f;
  oFont.m_uFallbackCodepoint = static_cast<uint32_t>('?');

  std::vector<uint8_t> vctAtlas;
  const bool bGeneratePixels = (_pOutAtlasRgba8 != nullptr);
  if (bGeneratePixels)
  {
    vctAtlas.assign(static_cast<size_t>(kAtlasWidth) * static_cast<size_t>(kAtlasHeight) * 4u, 0u);
  }

  oFont.m_vctGlyphs.reserve(95u);

  const float fInvAtlasW = 1.0f / static_cast<float>(kAtlasWidth);
  const float fInvAtlasH = 1.0f / static_cast<float>(kAtlasHeight);

  // Cell quad in em units (16px cell / 10px emSize, padded around the 5x7 glyph).
  // Baseline sits near bottom of the 7px glyph (row 7 in local glyph coords).
  constexpr float kQuadLeftEm = -0.20f;
  constexpr float kQuadRightEm = 0.80f;
  constexpr float kQuadTopEm = 0.90f;
  constexpr float kQuadBottomEm = -0.30f;

  for (uint32_t uIdx = 0u; uIdx < 95u; ++uIdx)
  {
    const uint32_t uCodepoint = 32u + uIdx;
    const uint32_t uCellX = (uIdx % kCols) * kCellSize;
    const uint32_t uCellY = (uIdx / kCols) * kCellSize;

    SUiGlyphMetrics oGlyph{};
    oGlyph.m_uCodepoint = uCodepoint;
    oGlyph.m_fAdvanceEm = 0.62f;

    if (uCodepoint == 32u)
    {
      oGlyph.m_bHasQuad = false;
    }
    else
    {
      oGlyph.m_bHasQuad = true;
      oGlyph.m_fPlaneLeftEm = kQuadLeftEm;
      oGlyph.m_fPlaneRightEm = kQuadRightEm;
      oGlyph.m_fPlaneTopEm = kQuadTopEm;
      oGlyph.m_fPlaneBottomEm = kQuadBottomEm;
      oGlyph.m_fAtlasU0 = (static_cast<float>(uCellX) + 0.5f) * fInvAtlasW;
      oGlyph.m_fAtlasV0 = (static_cast<float>(uCellY) + 0.5f) * fInvAtlasH;
      oGlyph.m_fAtlasU1 = (static_cast<float>(uCellX + kCellSize) - 0.5f) * fInvAtlasW;
      oGlyph.m_fAtlasV1 = (static_cast<float>(uCellY + kCellSize) - 0.5f) * fInvAtlasH;

      if (bGeneratePixels)
      {
        for (int iLocalY = 0; iLocalY < static_cast<int>(kCellSize); ++iLocalY)
        {
          for (int iLocalX = 0; iLocalX < static_cast<int>(kCellSize); ++iLocalX)
          {
            const int iGx = iLocalX - kGlyphOffsetX;
            const int iGy = iLocalY - kGlyphOffsetY;
            const bool bInside = SampleAscii5x7Pixel(uIdx, iGx, iGy);

            float fMinDistSq = kDistanceRangePx * kDistanceRangePx * 4.0f;
            const int iSearchRadius = static_cast<int>(kDistanceRangePx) + 1;
            const int iMinSy = std::max(-1, iGy - iSearchRadius);
            const int iMaxSy = std::min(7, iGy + iSearchRadius);
            const int iMinSx = std::max(-1, iGx - iSearchRadius);
            const int iMaxSx = std::min(5, iGx + iSearchRadius);

            for (int iSy = iMinSy; iSy <= iMaxSy; ++iSy)
            {
              for (int iSx = iMinSx; iSx <= iMaxSx; ++iSx)
              {
                if (SampleAscii5x7Pixel(uIdx, iSx, iSy) != bInside)
                {
                  const float fDx = static_cast<float>(iSx - iGx);
                  const float fDy = static_cast<float>(iSy - iGy);
                  const float fDistSq = fDx * fDx + fDy * fDy;
                  if (fDistSq < fMinDistSq)
                  {
                    fMinDistSq = fDistSq;
                  }
                }
              }
            }

            const float fDist = std::sqrt(fMinDistSq);
            const float fSigned = bInside ? fDist : -fDist;
            const float fNormalized = std::clamp(0.5f + (fSigned / (2.0f * kDistanceRangePx)), 0.0f, 1.0f);
            const uint8_t uQuantized = static_cast<uint8_t>(std::lround(fNormalized * 255.0f));

            const size_t uPixelOffset =
                (static_cast<size_t>(uCellY + static_cast<uint32_t>(iLocalY)) * static_cast<size_t>(kAtlasWidth) +
                 static_cast<size_t>(uCellX + static_cast<uint32_t>(iLocalX))) *
                4u;
            vctAtlas[uPixelOffset + 0u] = uQuantized;
            vctAtlas[uPixelOffset + 1u] = uQuantized;
            vctAtlas[uPixelOffset + 2u] = uQuantized;
            vctAtlas[uPixelOffset + 3u] = uQuantized;
          }
        }
      }
    }

    oFont.m_vctGlyphs.push_back(oGlyph);
  }

  oFont.FinalizeLookupTables();

  if (_pOutAtlasRgba8 != nullptr)
  {
    *_pOutAtlasRgba8 = std::move(vctAtlas);
  }
  if (_puOutAtlasWidth != nullptr)
  {
    *_puOutAtlasWidth = kAtlasWidth;
  }
  if (_puOutAtlasHeight != nullptr)
  {
    *_puOutAtlasHeight = kAtlasHeight;
  }

  return oFont;
}

bool CUiFontLoader::Load(const assets::AssetLoadContext& _rContext, CUiFontAsset& _rOutFont)
{
  std::string sError;
  if (!LoadFromFile(_rContext.m_sResolvedPath, _rOutFont, &sError))
  {
    return false;
  }

  if (!_rOutFont.m_sAtlasTexturePath.empty())
  {
    const std::string sResolvedVirtualTex =
        ResolveSiblingVirtualPath(_rContext.m_sVirtualPath, _rOutFont.m_sAtlasTexturePath);
    _rOutFont.m_sAtlasTexturePath = sResolvedVirtualTex;
    _rOutFont.m_uAtlasTextureAssetId = assets::HashAssetPath(sResolvedVirtualTex);
  }

  return true;
}

bool CUiFontLoader::FinalizeUpload(const assets::AssetLoadContext& _rContext, CUiFontAsset& _rFont)
{
  if ((_rContext.m_pAssetManager == nullptr) || _rFont.m_sAtlasTexturePath.empty())
  {
    return true;
  }

  assets::EAssetLoadStatus eTexStatus = assets::EAssetLoadStatus::Success;
  const scene::TextureHandle hTex =
      _rContext.m_pAssetManager->Load<assets::TextureAsset>(_rFont.m_sAtlasTexturePath, &eTexStatus);
  if (hTex.IsValid())
  {
    _rFont.m_hAtlasTexture = hTex;
    _rFont.m_uAtlasTextureAssetId = assets::HashAssetPath(_rFont.m_sAtlasTexturePath);
    if (const assets::TextureAsset* pTex = _rContext.m_pAssetManager->Get(hTex))
    {
      if ((_rFont.m_uAtlasWidth == 0u) && (pTex->m_uWidth > 0u))
      {
        _rFont.m_uAtlasWidth = pTex->m_uWidth;
      }
      if ((_rFont.m_uAtlasHeight == 0u) && (pTex->m_uHeight > 0u))
      {
        _rFont.m_uAtlasHeight = pTex->m_uHeight;
      }
      if (pTex->HasBindlessIndex())
      {
        _rFont.m_uAtlasBindlessIndex = pTex->m_uBindlessIndex;
      }
    }
  }

  return true;
}

void CUiFontLoader::Unload(CUiFontAsset& _rFont) noexcept
{
  _rFont.Clear();
}

bool CUiFontLoader::LoadFromFile(
    std::string_view _svFilePath,
    CUiFontAsset& _rOutFont,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "Font file path is empty.");
    return false;
  }

  std::ifstream oFile(std::string(_svFilePath), std::ios::in | std::ios::binary);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open font descriptor file.");
    return false;
  }

  std::ostringstream oStream;
  oStream << oFile.rdbuf();
  if (!oFile.good() && !oFile.eof())
  {
    SetError(_pOutError, "Failed to read font descriptor file.");
    return false;
  }

  return LoadFromJsonString(oStream.str(), _rOutFont, _pOutError);
}

bool CUiFontLoader::LoadFromJsonString(
    std::string_view _svJsonText,
    CUiFontAsset& _rOutFont,
    std::string* _pOutError)
{
  _rOutFont.Clear();

  if (_svJsonText.empty())
  {
    SetError(_pOutError, "Font JSON text is empty.");
    return false;
  }

  const Json oRoot = Json::parse(_svJsonText.begin(), _svJsonText.end(), nullptr, false);
  if (oRoot.is_discarded() || !oRoot.is_object())
  {
    SetError(_pOutError, "Invalid font JSON syntax (root must be an object).");
    return false;
  }

  const bool bIsMsdfAtlasGenFormat =
      oRoot.contains("atlas") && oRoot["atlas"].is_object();

  if (bIsMsdfAtlasGenFormat)
  {
    const Json& roAtlas = oRoot["atlas"];
    std::string sType;
    if (ReadString(roAtlas, "type", sType))
    {
      _rOutFont.m_eAtlasKind = (sType == "sdf") ? EUiFontAtlasKind::Sdf : EUiFontAtlasKind::Msdf;
    }

    (void)ReadUInt32(roAtlas, "width", _rOutFont.m_uAtlasWidth);
    (void)ReadUInt32(roAtlas, "height", _rOutFont.m_uAtlasHeight);
    (void)ReadFloat(roAtlas, "size", _rOutFont.m_fEmSizePx);
    (void)ReadFloat(roAtlas, "distanceRange", _rOutFont.m_fDistanceRangePx);

    std::string sYOrigin = "bottom";
    (void)ReadString(roAtlas, "yOrigin", sYOrigin);
    const bool bYOriginBottom = (sYOrigin != "top");

    (void)ReadString(oRoot, "name", _rOutFont.m_sFontName);
    (void)ReadString(oRoot, "atlasTexturePath", _rOutFont.m_sAtlasTexturePath);

    if (oRoot.contains("metrics") && oRoot["metrics"].is_object())
    {
      const Json& roMetrics = oRoot["metrics"];
      (void)ReadFloat(roMetrics, "lineHeight", _rOutFont.m_fLineHeightEm);
      (void)ReadFloat(roMetrics, "ascender", _rOutFont.m_fAscenderEm);
      (void)ReadFloat(roMetrics, "descender", _rOutFont.m_fDescenderEm);
    }

    if (!oRoot.contains("glyphs") || !oRoot["glyphs"].is_array())
    {
      SetError(_pOutError, "msdf-atlas-gen JSON missing 'glyphs' array.");
      return false;
    }

    const float fInvW = (_rOutFont.m_uAtlasWidth > 0u) ? (1.0f / static_cast<float>(_rOutFont.m_uAtlasWidth)) : 0.0f;
    const float fInvH = (_rOutFont.m_uAtlasHeight > 0u) ? (1.0f / static_cast<float>(_rOutFont.m_uAtlasHeight)) : 0.0f;

    const Json& roGlyphs = oRoot["glyphs"];
    _rOutFont.m_vctGlyphs.reserve(roGlyphs.size());
    for (const Json& roGlyph : roGlyphs)
    {
      if (!roGlyph.is_object())
      {
        continue;
      }

      SUiGlyphMetrics oMetrics{};
      if (!ReadUInt32(roGlyph, "unicode", oMetrics.m_uCodepoint))
      {
        continue;
      }
      (void)ReadFloat(roGlyph, "advance", oMetrics.m_fAdvanceEm);

      const bool bHasPlane = roGlyph.contains("planeBounds") && roGlyph["planeBounds"].is_object();
      const bool bHasAtlas = roGlyph.contains("atlasBounds") && roGlyph["atlasBounds"].is_object();
      if (bHasPlane && bHasAtlas)
      {
        const Json& roPlane = roGlyph["planeBounds"];
        const Json& roAtlasRect = roGlyph["atlasBounds"];
        (void)ReadFloat(roPlane, "left", oMetrics.m_fPlaneLeftEm);
        (void)ReadFloat(roPlane, "right", oMetrics.m_fPlaneRightEm);
        (void)ReadFloat(roPlane, "top", oMetrics.m_fPlaneTopEm);
        (void)ReadFloat(roPlane, "bottom", oMetrics.m_fPlaneBottomEm);

        float fLeft = 0.0f;
        float fRight = 0.0f;
        float fTop = 0.0f;
        float fBottom = 0.0f;
        (void)ReadFloat(roAtlasRect, "left", fLeft);
        (void)ReadFloat(roAtlasRect, "right", fRight);
        (void)ReadFloat(roAtlasRect, "top", fTop);
        (void)ReadFloat(roAtlasRect, "bottom", fBottom);

        oMetrics.m_fAtlasU0 = fLeft * fInvW;
        oMetrics.m_fAtlasU1 = fRight * fInvW;
        if (bYOriginBottom)
        {
          oMetrics.m_fAtlasV0 = 1.0f - (fTop * fInvH);
          oMetrics.m_fAtlasV1 = 1.0f - (fBottom * fInvH);
        }
        else
        {
          oMetrics.m_fAtlasV0 = fTop * fInvH;
          oMetrics.m_fAtlasV1 = fBottom * fInvH;
        }
        oMetrics.m_bHasQuad = true;
      }

      _rOutFont.m_vctGlyphs.push_back(oMetrics);
    }

    if (oRoot.contains("kerning") && oRoot["kerning"].is_array())
    {
      const Json& roKerning = oRoot["kerning"];
      _rOutFont.m_vctKerningPairs.reserve(roKerning.size());
      for (const Json& roPair : roKerning)
      {
        if (!roPair.is_object())
        {
          continue;
        }
        SUiKerningPair oPair{};
        if (ReadUInt32(roPair, "unicode1", oPair.m_uLeftCodepoint) &&
            ReadUInt32(roPair, "unicode2", oPair.m_uRightCodepoint) &&
            ReadFloat(roPair, "advance", oPair.m_fAdvanceDeltaEm))
        {
          _rOutFont.m_vctKerningPairs.push_back(oPair);
        }
      }
    }
  }
  else
  {
    // EngineV4 .font v1 schema
    uint32_t uSchema = kUiFontSchemaVersion;
    if (ReadUInt32(oRoot, "schemaVersion", uSchema))
    {
      if (uSchema != kUiFontSchemaVersion)
      {
        SetError(_pOutError, "Unsupported EngineV4 .font schemaVersion.");
        return false;
      }
      _rOutFont.m_uSchemaVersion = uSchema;
    }

    (void)ReadString(oRoot, "fontName", _rOutFont.m_sFontName);
    (void)ReadString(oRoot, "atlasTexturePath", _rOutFont.m_sAtlasTexturePath);

    std::string sAtlasKind;
    if (ReadString(oRoot, "atlasKind", sAtlasKind))
    {
      _rOutFont.m_eAtlasKind = (sAtlasKind == "sdf") ? EUiFontAtlasKind::Sdf : EUiFontAtlasKind::Msdf;
    }

    (void)ReadUInt32(oRoot, "atlasWidth", _rOutFont.m_uAtlasWidth);
    (void)ReadUInt32(oRoot, "atlasHeight", _rOutFont.m_uAtlasHeight);
    (void)ReadFloat(oRoot, "emSizePx", _rOutFont.m_fEmSizePx);
    (void)ReadFloat(oRoot, "distanceRangePx", _rOutFont.m_fDistanceRangePx);
    (void)ReadFloat(oRoot, "lineHeightEm", _rOutFont.m_fLineHeightEm);
    (void)ReadFloat(oRoot, "ascenderEm", _rOutFont.m_fAscenderEm);
    (void)ReadFloat(oRoot, "descenderEm", _rOutFont.m_fDescenderEm);
    (void)ReadUInt32(oRoot, "fallbackCodepoint", _rOutFont.m_uFallbackCodepoint);

    if (!oRoot.contains("glyphs") || !oRoot["glyphs"].is_array())
    {
      SetError(_pOutError, "EngineV4 .font JSON missing 'glyphs' array.");
      return false;
    }

    const Json& roGlyphs = oRoot["glyphs"];
    _rOutFont.m_vctGlyphs.reserve(roGlyphs.size());
    for (const Json& roGlyph : roGlyphs)
    {
      if (!roGlyph.is_object())
      {
        continue;
      }
      SUiGlyphMetrics oMetrics{};
      if (!ReadUInt32(roGlyph, "codepoint", oMetrics.m_uCodepoint))
      {
        continue;
      }
      (void)ReadFloat(roGlyph, "advanceEm", oMetrics.m_fAdvanceEm);
      (void)ReadFloat(roGlyph, "planeLeftEm", oMetrics.m_fPlaneLeftEm);
      (void)ReadFloat(roGlyph, "planeTopEm", oMetrics.m_fPlaneTopEm);
      (void)ReadFloat(roGlyph, "planeRightEm", oMetrics.m_fPlaneRightEm);
      (void)ReadFloat(roGlyph, "planeBottomEm", oMetrics.m_fPlaneBottomEm);
      (void)ReadFloat(roGlyph, "atlasU0", oMetrics.m_fAtlasU0);
      (void)ReadFloat(roGlyph, "atlasV0", oMetrics.m_fAtlasV0);
      (void)ReadFloat(roGlyph, "atlasU1", oMetrics.m_fAtlasU1);
      (void)ReadFloat(roGlyph, "atlasV1", oMetrics.m_fAtlasV1);
      if (roGlyph.contains("hasQuad") && roGlyph["hasQuad"].is_boolean())
      {
        oMetrics.m_bHasQuad = roGlyph["hasQuad"].get<bool>();
      }
      else
      {
        oMetrics.m_bHasQuad = (oMetrics.m_fAtlasU1 > oMetrics.m_fAtlasU0) &&
                              (oMetrics.m_fAtlasV1 > oMetrics.m_fAtlasV0);
      }
      _rOutFont.m_vctGlyphs.push_back(oMetrics);
    }

    if (oRoot.contains("kerning") && oRoot["kerning"].is_array())
    {
      const Json& roKerning = oRoot["kerning"];
      _rOutFont.m_vctKerningPairs.reserve(roKerning.size());
      for (const Json& roPair : roKerning)
      {
        if (!roPair.is_object())
        {
          continue;
        }
        SUiKerningPair oPair{};
        if (ReadUInt32(roPair, "left", oPair.m_uLeftCodepoint) &&
            ReadUInt32(roPair, "right", oPair.m_uRightCodepoint) &&
            ReadFloat(roPair, "advanceDeltaEm", oPair.m_fAdvanceDeltaEm))
        {
          _rOutFont.m_vctKerningPairs.push_back(oPair);
        }
      }
    }
  }

  _rOutFont.FinalizeLookupTables();

  if (!_rOutFont.IsValid())
  {
    SetError(_pOutError, "Parsed font descriptor is invalid (no glyphs or non-positive metrics).");
    return false;
  }

  return true;
}

bool CUiFontLoader::SerializeToJsonString(
    const CUiFontAsset& _roFont,
    std::string& _rsOutJsonText,
    bool _bPrettyPrint,
    std::string* _pOutError)
{
  if (!_roFont.IsValid())
  {
    SetError(_pOutError, "Cannot serialize an invalid CUiFontAsset.");
    return false;
  }

  Json oRoot = Json::object();
  oRoot["schemaVersion"] = _roFont.m_uSchemaVersion;
  oRoot["fontName"] = _roFont.m_sFontName;
  oRoot["atlasTexturePath"] = _roFont.m_sAtlasTexturePath;
  oRoot["atlasKind"] = (_roFont.m_eAtlasKind == EUiFontAtlasKind::Sdf) ? "sdf" : "msdf";
  oRoot["atlasWidth"] = _roFont.m_uAtlasWidth;
  oRoot["atlasHeight"] = _roFont.m_uAtlasHeight;
  oRoot["emSizePx"] = _roFont.m_fEmSizePx;
  oRoot["distanceRangePx"] = _roFont.m_fDistanceRangePx;
  oRoot["lineHeightEm"] = _roFont.m_fLineHeightEm;
  oRoot["ascenderEm"] = _roFont.m_fAscenderEm;
  oRoot["descenderEm"] = _roFont.m_fDescenderEm;
  oRoot["fallbackCodepoint"] = _roFont.m_uFallbackCodepoint;

  Json oGlyphs = Json::array();
  for (const SUiGlyphMetrics& roGlyph : _roFont.m_vctGlyphs)
  {
    Json oEntry = Json::object();
    oEntry["codepoint"] = roGlyph.m_uCodepoint;
    oEntry["advanceEm"] = roGlyph.m_fAdvanceEm;
    oEntry["planeLeftEm"] = roGlyph.m_fPlaneLeftEm;
    oEntry["planeTopEm"] = roGlyph.m_fPlaneTopEm;
    oEntry["planeRightEm"] = roGlyph.m_fPlaneRightEm;
    oEntry["planeBottomEm"] = roGlyph.m_fPlaneBottomEm;
    oEntry["atlasU0"] = roGlyph.m_fAtlasU0;
    oEntry["atlasV0"] = roGlyph.m_fAtlasV0;
    oEntry["atlasU1"] = roGlyph.m_fAtlasU1;
    oEntry["atlasV1"] = roGlyph.m_fAtlasV1;
    oEntry["hasQuad"] = roGlyph.m_bHasQuad;
    oGlyphs.push_back(std::move(oEntry));
  }
  oRoot["glyphs"] = std::move(oGlyphs);

  Json oKerning = Json::array();
  for (const SUiKerningPair& roPair : _roFont.m_vctKerningPairs)
  {
    Json oEntry = Json::object();
    oEntry["left"] = roPair.m_uLeftCodepoint;
    oEntry["right"] = roPair.m_uRightCodepoint;
    oEntry["advanceDeltaEm"] = roPair.m_fAdvanceDeltaEm;
    oKerning.push_back(std::move(oEntry));
  }
  oRoot["kerning"] = std::move(oKerning);

  _rsOutJsonText = oRoot.dump(_bPrettyPrint ? 2 : -1);
  return true;
}

bool CUiFontLoader::SaveToFile(
    std::string_view _svFilePath,
    const CUiFontAsset& _roFont,
    bool _bPrettyPrint,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "Target font file path is empty.");
    return false;
  }

  std::string sJsonText;
  if (!SerializeToJsonString(_roFont, sJsonText, _bPrettyPrint, _pOutError))
  {
    return false;
  }

  std::ofstream oFile(std::string(_svFilePath), std::ios::out | std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open target font file for writing.");
    return false;
  }

  oFile.write(sJsonText.data(), static_cast<std::streamsize>(sJsonText.size()));
  if (!oFile.good())
  {
    SetError(_pOutError, "Failed to write font JSON data.");
    return false;
  }

  return true;
}

} // namespace ui
