#pragma once

#include "assets/AssetLoader.h"
#include "assets/TextureAsset.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace assets
{

class CAssetManager;

// Modular 2D texture loader implementing IAssetLoader<TextureAsset> backed privately by stb_image.
// Decodes PNG/JPG/TGA/BMP to RGBA8 and optionally generates the full CPU mipmap chain down to 1x1.
class CTextureLoader final : public IAssetLoader<TextureAsset>
{
public:
  explicit CTextureLoader(
      ETextureColorSpace _eDefaultColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true) noexcept;
  ~CTextureLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _rContext, TextureAsset& _rOutTexture) override;
  void Unload(TextureAsset& _rTexture) noexcept override;

  // Loads an image file from disk using stb_image (RGBA8) and optionally builds the full mip chain.
  [[nodiscard]] static bool LoadFromFile(
      std::string_view _sFilePath,
      TextureAsset& _rOutTexture,
      ETextureColorSpace _eColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true,
      std::string* _pOutError = nullptr);

  // Decodes an encoded image buffer (PNG/JPG/TGA/BMP) from memory and optionally builds the full mip chain.
  [[nodiscard]] static bool LoadFromMemory(
      const uint8_t* _pData,
      size_t _uByteSize,
      TextureAsset& _rOutTexture,
      ETextureColorSpace _eColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true,
      std::string* _pOutError = nullptr);

  // Registers CTextureLoader for all kStandardTextureExtensions (.png, .jpg, .jpeg, .tga, .bmp).
  [[nodiscard]] static bool RegisterDefaultExtensions(
      CAssetManager& _rManager,
      ETextureColorSpace _eDefaultColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true);

private:
  ETextureColorSpace m_eDefaultColorSpace = ETextureColorSpace::Srgb;
  bool m_bGenerateMipmaps = true;
};

} // namespace assets
