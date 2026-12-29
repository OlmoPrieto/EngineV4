#pragma once

#include "assets/AssetTypes.h"
#include "assets/MaterialAsset.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <vector>

namespace assets
{

// Color space interpretation for texture pixels and mipmap filtering.
enum class ETextureColorSpace : uint8_t
{
  Linear = 0u,
  Srgb
};

// Pixel / block-compression storage format for CPU-side TextureAsset payloads.
// Combined with ETextureColorSpace (Linear/Srgb), maps 1:1 to render::ETextureFormat.
enum class ETexturePixelFormat : uint8_t
{
  RGBA8 = 0u, // Uncompressed 4 bytes/pixel
  BC7,        // PC 4x4 block-compressed (16 bytes/block)
  ASTC_4x4,   // Mobile 4x4 block-compressed (16 bytes/block)
  ASTC_6x6,   // Mobile 6x6 block-compressed (16 bytes/block)
  ASTC_8x8    // Mobile 8x8 block-compressed (16 bytes/block)
};

[[nodiscard]] constexpr bool IsCompressedPixelFormat(ETexturePixelFormat _eFormat) noexcept
{
  return _eFormat != ETexturePixelFormat::RGBA8;
}

[[nodiscard]] constexpr uint32_t GetPixelFormatBlockWidth(ETexturePixelFormat _eFormat) noexcept
{
  switch (_eFormat)
  {
  case ETexturePixelFormat::RGBA8:
    return 1u;
  case ETexturePixelFormat::BC7:
  case ETexturePixelFormat::ASTC_4x4:
    return 4u;
  case ETexturePixelFormat::ASTC_6x6:
    return 6u;
  case ETexturePixelFormat::ASTC_8x8:
    return 8u;
  }
  return 0u;
}

[[nodiscard]] constexpr uint32_t GetPixelFormatBlockHeight(ETexturePixelFormat _eFormat) noexcept
{
  return GetPixelFormatBlockWidth(_eFormat);
}

[[nodiscard]] constexpr uint32_t GetPixelFormatBlockBytes(ETexturePixelFormat _eFormat) noexcept
{
  switch (_eFormat)
  {
  case ETexturePixelFormat::RGBA8:
    return 4u;
  case ETexturePixelFormat::BC7:
  case ETexturePixelFormat::ASTC_4x4:
  case ETexturePixelFormat::ASTC_6x6:
  case ETexturePixelFormat::ASTC_8x8:
    return 16u;
  }
  return 0u;
}

[[nodiscard]] constexpr size_t CalculateMipByteSize(
    ETexturePixelFormat _eFormat,
    uint32_t _uWidth,
    uint32_t _uHeight) noexcept
{
  const uint32_t uBlockW = GetPixelFormatBlockWidth(_eFormat);
  const uint32_t uBlockH = GetPixelFormatBlockHeight(_eFormat);
  const uint32_t uBlockBytes = GetPixelFormatBlockBytes(_eFormat);
  if (_uWidth == 0u || _uHeight == 0u || uBlockW == 0u || uBlockH == 0u || uBlockBytes == 0u)
  {
    return 0u;
  }
  const size_t uBlocksX =
      (static_cast<size_t>(_uWidth) + static_cast<size_t>(uBlockW) - 1u) / static_cast<size_t>(uBlockW);
  const size_t uBlocksY =
      (static_cast<size_t>(_uHeight) + static_cast<size_t>(uBlockH) - 1u) / static_cast<size_t>(uBlockH);
  if (uBlocksX > (static_cast<size_t>(-1) / static_cast<size_t>(uBlockBytes)))
  {
    return 0u;
  }
  const size_t uRowBytes = uBlocksX * static_cast<size_t>(uBlockBytes);
  if (uBlocksY > (static_cast<size_t>(-1) / uRowBytes))
  {
    return 0u;
  }
  return uRowBytes * uBlocksY;
}

// Single mip level of a 2D texture (uncompressed RGBA8 or block-compressed BC7/ASTC payload).
struct TextureMipLevel
{
  uint32_t m_uWidth = 0u;
  uint32_t m_uHeight = 0u;
  std::vector<uint8_t> m_vctRgba;

  [[nodiscard]] bool IsValid(ETexturePixelFormat _eFormat = ETexturePixelFormat::RGBA8) const noexcept;
  [[nodiscard]] size_t ExpectedByteSize(ETexturePixelFormat _eFormat = ETexturePixelFormat::RGBA8) const noexcept;
};

// CPU-side 2D texture asset (RGBA8 or GPU-compressed BC7/ASTC) with mipmap chain and runtime Bindless index.
struct TextureAsset
{
  uint32_t m_uWidth = 0u;
  uint32_t m_uHeight = 0u;
  ETextureColorSpace m_eColorSpace = ETextureColorSpace::Srgb;
  ETexturePixelFormat m_ePixelFormat = ETexturePixelFormat::RGBA8;
  std::vector<TextureMipLevel> m_vctMipLevels;
  uint32_t m_uBindlessIndex = kInvalidBindlessIndex;

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] bool IsCompressed() const noexcept;
  [[nodiscard]] uint32_t MipCount() const noexcept;
  [[nodiscard]] bool HasBindlessIndex() const noexcept;

  void Clear() noexcept;

  // Builds the full mipmap chain down to 1x1 from mip level 0 using a 2x2 box filter.
  // Returns false for block-compressed textures (pre-baked mips must come from the compressed container).
  // Uses sRGB->Linear->sRGB filtering for RGB when m_eColorSpace == Srgb, and linear filtering for alpha / Linear.
  [[nodiscard]] bool GenerateMipmaps() noexcept;

  // Returns floor(log2(max(w, h))) + 1, or 0 if either dimension is 0.
  [[nodiscard]] static uint32_t CalculateMipCount(uint32_t _uWidth, uint32_t _uHeight) noexcept;

  // Creates a 1x1 solid RGBA8 texture (useful for default PBR fallback slots).
  [[nodiscard]] static TextureAsset CreateSolidRGBA(
      uint8_t _uR,
      uint8_t _uG,
      uint8_t _uB,
      uint8_t _uA,
      ETextureColorSpace _eColorSpace = ETextureColorSpace::Linear);
};

} // namespace assets

// Binds assets::TextureAsset directly to scene::TextureHandle (scene::TextureTag).
ASSETS_BIND_HANDLE_TAG(assets::TextureAsset, scene::TextureTag)
