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

// Modular 2D texture loader implementing IAssetLoader<TextureAsset>.
// - Decodes GPU-compressed containers (.ktx2: BC7 / ASTC 4x4, 6x6, 8x8; .dds DX10: BC7) directly
//   with their pre-baked mipmap chains (never invokes stb_image or CPU mipmap generation).
// - Decodes uncompressed PNG/JPG/TGA/BMP via stb_image to RGBA8 and optionally generates CPU mipmaps.
class CTextureLoader final : public IAssetLoader<TextureAsset>
{
public:
  explicit CTextureLoader(
      ETextureColorSpace _eDefaultColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true) noexcept;
  ~CTextureLoader() noexcept override = default;

  [[nodiscard]] bool Load(const AssetLoadContext& _rContext, TextureAsset& _rOutTexture) override;
  void Unload(TextureAsset& _rTexture) noexcept override;

  // Loads an image or compressed container (.ktx2/.dds/PNG/JPG/TGA/BMP) from disk.
  [[nodiscard]] static bool LoadFromFile(
      std::string_view _sFilePath,
      TextureAsset& _rOutTexture,
      ETextureColorSpace _eColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true,
      std::string* _pOutError = nullptr);

  // Decodes an encoded image or compressed container (.ktx2/.dds/PNG/JPG/TGA/BMP) from memory.
  [[nodiscard]] static bool LoadFromMemory(
      const uint8_t* _pData,
      size_t _uByteSize,
      TextureAsset& _rOutTexture,
      ETextureColorSpace _eColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true,
      std::string* _pOutError = nullptr);

  // Registers CTextureLoader for all kStandardTextureExtensions (.png, .jpg, .jpeg, .tga, .bmp, .ktx2, .dds).
  [[nodiscard]] static bool RegisterDefaultExtensions(
      CAssetManager& _rManager,
      ETextureColorSpace _eDefaultColorSpace = ETextureColorSpace::Srgb,
      bool _bGenerateMipmaps = true);

private:
  ETextureColorSpace m_eDefaultColorSpace = ETextureColorSpace::Srgb;
  bool m_bGenerateMipmaps = true;
};

} // namespace assets
