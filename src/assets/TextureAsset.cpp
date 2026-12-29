#include "assets/TextureAsset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace assets
{
namespace
{

[[nodiscard]] float SrgbByteToLinear(uint8_t _uValue) noexcept
{
  const float fC = static_cast<float>(_uValue) / 255.0f;
  if (fC <= 0.04045f)
  {
    return fC / 12.92f;
  }
  return std::pow((fC + 0.055f) / 1.055f, 2.4f);
}

[[nodiscard]] const std::array<float, 256>& GetSrgbToLinearLut() noexcept
{
  static const std::array<float, 256> s_afLut = []()
  {
    std::array<float, 256> afTable{};
    for (uint32_t uIdx = 0u; uIdx < 256u; ++uIdx)
    {
      afTable[uIdx] = SrgbByteToLinear(static_cast<uint8_t>(uIdx));
    }
    return afTable;
  }();
  return s_afLut;
}

[[nodiscard]] uint8_t LinearToSrgbByte(float _fLinear) noexcept
{
  const float fClamped = std::clamp(_fLinear, 0.0f, 1.0f);
  const float fSrgb = (fClamped <= 0.0031308f)
                          ? (fClamped * 12.92f)
                          : (1.055f * std::pow(fClamped, 1.0f / 2.4f) - 0.055f);
  const int iRounded = static_cast<int>(std::lround(std::clamp(fSrgb, 0.0f, 1.0f) * 255.0f));
  return static_cast<uint8_t>(std::clamp(iRounded, 0, 255));
}

} // namespace

bool TextureMipLevel::IsValid(ETexturePixelFormat _eFormat) const noexcept
{
  if (m_uWidth == 0u || m_uHeight == 0u)
  {
    return false;
  }
  const size_t uExpected = ExpectedByteSize(_eFormat);
  return uExpected != 0u && m_vctRgba.size() == uExpected;
}

size_t TextureMipLevel::ExpectedByteSize(ETexturePixelFormat _eFormat) const noexcept
{
  return CalculateMipByteSize(_eFormat, m_uWidth, m_uHeight);
}

bool TextureAsset::IsEmpty() const noexcept
{
  return m_uWidth == 0u || m_uHeight == 0u || m_vctMipLevels.empty();
}

bool TextureAsset::IsValid() const noexcept
{
  if (IsEmpty())
  {
    return false;
  }

  const TextureMipLevel& rBase = m_vctMipLevels[0];
  if (!rBase.IsValid(m_ePixelFormat) || rBase.m_uWidth != m_uWidth || rBase.m_uHeight != m_uHeight)
  {
    return false;
  }

  uint32_t uExpectedW = m_uWidth;
  uint32_t uExpectedH = m_uHeight;
  for (size_t uLevel = 1u; uLevel < m_vctMipLevels.size(); ++uLevel)
  {
    uExpectedW = std::max(1u, uExpectedW >> 1u);
    uExpectedH = std::max(1u, uExpectedH >> 1u);
    const TextureMipLevel& rMip = m_vctMipLevels[uLevel];
    if (!rMip.IsValid(m_ePixelFormat) || rMip.m_uWidth != uExpectedW || rMip.m_uHeight != uExpectedH)
    {
      return false;
    }
  }

  return true;
}

bool TextureAsset::IsCompressed() const noexcept
{
  return IsCompressedPixelFormat(m_ePixelFormat);
}

uint32_t TextureAsset::MipCount() const noexcept
{
  return static_cast<uint32_t>(m_vctMipLevels.size());
}

bool TextureAsset::HasBindlessIndex() const noexcept
{
  return m_uBindlessIndex != kInvalidBindlessIndex;
}

void TextureAsset::Clear() noexcept
{
  m_uWidth = 0u;
  m_uHeight = 0u;
  m_eColorSpace = ETextureColorSpace::Srgb;
  m_ePixelFormat = ETexturePixelFormat::RGBA8;
  m_vctMipLevels.clear();
  m_uBindlessIndex = kInvalidBindlessIndex;
}

uint32_t TextureAsset::CalculateMipCount(uint32_t _uWidth, uint32_t _uHeight) noexcept
{
  if (_uWidth == 0u || _uHeight == 0u)
  {
    return 0u;
  }

  uint32_t uMaxDim = std::max(_uWidth, _uHeight);
  uint32_t uLevels = 1u;
  while (uMaxDim > 1u)
  {
    uMaxDim >>= 1u;
    ++uLevels;
  }
  return uLevels;
}

bool TextureAsset::GenerateMipmaps() noexcept
{
  if (IsCompressed() || m_vctMipLevels.empty())
  {
    return false;
  }

  const TextureMipLevel& rBase = m_vctMipLevels[0];
  if (!rBase.IsValid(m_ePixelFormat) || rBase.m_uWidth != m_uWidth || rBase.m_uHeight != m_uHeight)
  {
    return false;
  }

  const uint32_t uTotalMips = CalculateMipCount(m_uWidth, m_uHeight);
  m_vctMipLevels.resize(1u);
  m_vctMipLevels.reserve(uTotalMips);

  const bool bSrgb = (m_eColorSpace == ETextureColorSpace::Srgb);
  const std::array<float, 256>& rafSrgbLut = GetSrgbToLinearLut();

  for (uint32_t uLevel = 1u; uLevel < uTotalMips; ++uLevel)
  {
    const TextureMipLevel& rSrc = m_vctMipLevels[uLevel - 1u];
    const uint32_t uSrcW = rSrc.m_uWidth;
    const uint32_t uSrcH = rSrc.m_uHeight;
    const uint32_t uDstW = std::max(1u, uSrcW >> 1u);
    const uint32_t uDstH = std::max(1u, uSrcH >> 1u);

    TextureMipLevel oDst;
    oDst.m_uWidth = uDstW;
    oDst.m_uHeight = uDstH;
    const size_t uDstBytes = oDst.ExpectedByteSize();
    if (uDstBytes == 0u)
    {
      return false;
    }
    oDst.m_vctRgba.resize(uDstBytes);

    const uint8_t* pSrc = rSrc.m_vctRgba.data();
    uint8_t* pDst = oDst.m_vctRgba.data();

    for (uint32_t uY = 0u; uY < uDstH; ++uY)
    {
      const uint32_t uSrcY0 = std::min(uY * 2u, uSrcH - 1u);
      const uint32_t uSrcY1 = std::min(uSrcY0 + 1u, uSrcH - 1u);

      for (uint32_t uX = 0u; uX < uDstW; ++uX)
      {
        const uint32_t uSrcX0 = std::min(uX * 2u, uSrcW - 1u);
        const uint32_t uSrcX1 = std::min(uSrcX0 + 1u, uSrcW - 1u);

        const size_t uIdx00 = (static_cast<size_t>(uSrcY0) * uSrcW + uSrcX0) * 4u;
        const size_t uIdx10 = (static_cast<size_t>(uSrcY0) * uSrcW + uSrcX1) * 4u;
        const size_t uIdx01 = (static_cast<size_t>(uSrcY1) * uSrcW + uSrcX0) * 4u;
        const size_t uIdx11 = (static_cast<size_t>(uSrcY1) * uSrcW + uSrcX1) * 4u;
        const size_t uDstIdx = (static_cast<size_t>(uY) * uDstW + uX) * 4u;

        if (bSrgb)
        {
          for (size_t uCh = 0u; uCh < 3u; ++uCh)
          {
            const float fAvg = 0.25f * (rafSrgbLut[pSrc[uIdx00 + uCh]] +
                                        rafSrgbLut[pSrc[uIdx10 + uCh]] +
                                        rafSrgbLut[pSrc[uIdx01 + uCh]] +
                                        rafSrgbLut[pSrc[uIdx11 + uCh]]);
            pDst[uDstIdx + uCh] = LinearToSrgbByte(fAvg);
          }
          const uint32_t uAlphaSum = static_cast<uint32_t>(pSrc[uIdx00 + 3u]) +
                                     static_cast<uint32_t>(pSrc[uIdx10 + 3u]) +
                                     static_cast<uint32_t>(pSrc[uIdx01 + 3u]) +
                                     static_cast<uint32_t>(pSrc[uIdx11 + 3u]);
          pDst[uDstIdx + 3u] = static_cast<uint8_t>((uAlphaSum + 2u) >> 2u);
        }
        else
        {
          for (size_t uCh = 0u; uCh < 4u; ++uCh)
          {
            const uint32_t uSum = static_cast<uint32_t>(pSrc[uIdx00 + uCh]) +
                                  static_cast<uint32_t>(pSrc[uIdx10 + uCh]) +
                                  static_cast<uint32_t>(pSrc[uIdx01 + uCh]) +
                                  static_cast<uint32_t>(pSrc[uIdx11 + uCh]);
            pDst[uDstIdx + uCh] = static_cast<uint8_t>((uSum + 2u) >> 2u);
          }
        }
      }
    }

    m_vctMipLevels.push_back(std::move(oDst));
  }

  return true;
}

TextureAsset TextureAsset::CreateSolidRGBA(
    uint8_t _uR,
    uint8_t _uG,
    uint8_t _uB,
    uint8_t _uA,
    ETextureColorSpace _eColorSpace)
{
  TextureAsset oAsset;
  oAsset.m_uWidth = 1u;
  oAsset.m_uHeight = 1u;
  oAsset.m_eColorSpace = _eColorSpace;
  TextureMipLevel oMip;
  oMip.m_uWidth = 1u;
  oMip.m_uHeight = 1u;
  oMip.m_vctRgba = {_uR, _uG, _uB, _uA};
  oAsset.m_vctMipLevels.push_back(std::move(oMip));
  return oAsset;
}

} // namespace assets
