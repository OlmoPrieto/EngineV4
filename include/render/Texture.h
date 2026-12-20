#pragma once

#include "render/Types.h"

#include <memory>
#include <string>
#include <vector>

namespace render
{
  struct ImageData
  {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
  };

  struct TextureMipData
  {
    int width = 0;
    int height = 0;
    const std::uint8_t *pRgba = nullptr;
    std::size_t uByteSize = 0;
  };

  struct TextureUploadDesc
  {
    int width = 0;
    int height = 0;
    bool srgb = false;
    std::uint32_t mipCount = 0;
    const TextureMipData *pMips = nullptr;
  };

  using Image = ImageData;
  using Texture2D = Texture;
  using RenderTexture2D = RenderTexture;

  bool ReadAssetBytes(const std::string &sPath, std::vector<std::uint8_t> &vctOutBytes);
  ImageData LoadImage(const std::string &sPath);
  Texture CreateTexture(const ImageData &oImage);
  Texture LoadTexture(const std::string &sPath);
  void DestroyTexture(Texture &oTexture);
  void SetTextureFilter(Texture oTexture, Filter eFilter);
} // namespace render
