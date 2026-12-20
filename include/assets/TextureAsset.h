#pragma once

#include "assets/AssetTypes.h"
#include "assets/MaterialAsset.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <vector>

namespace assets
{

// Color space interpretation for 8-bit RGBA texture pixels and mipmap filtering.
enum class ETextureColorSpace : uint8_t
{
  Linear = 0u,
  Srgb
};

// Single mip level of a 2D RGBA8 texture stored in tightly packed row-major order.
struct TextureMipLevel
{
  uint32_t m_uWidth = 0u;
  uint32_t m_uHeight = 0u;
  std::vector<uint8_t> m_vctRgba;

  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] size_t ExpectedByteSize() const noexcept;
};

// CPU-side 2D RGBA8 texture asset with full mipmap chain and runtime Bindless table index.
struct TextureAsset
{
  uint32_t m_uWidth = 0u;
  uint32_t m_uHeight = 0u;
  ETextureColorSpace m_eColorSpace = ETextureColorSpace::Srgb;
  std::vector<TextureMipLevel> m_vctMipLevels;
  uint32_t m_uBindlessIndex = kInvalidBindlessIndex;

  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;
  [[nodiscard]] uint32_t MipCount() const noexcept;
  [[nodiscard]] bool HasBindlessIndex() const noexcept;

  void Clear() noexcept;

  // Builds the full mipmap chain down to 1x1 from mip level 0 using a 2x2 box filter.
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
