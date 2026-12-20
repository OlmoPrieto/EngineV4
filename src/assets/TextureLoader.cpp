#include "assets/TextureLoader.h"

#include "assets/AssetManager.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <vector>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wsign-conversion"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wcast-qual"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb/stb_image.h"

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace assets
{
namespace
{

void SetError(std::string* _pOutError, std::string_view _sMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_sMessage.data(), _sMessage.size());
  }
}

[[nodiscard]] bool ReadBinaryFile(
    std::string_view _sFilePath,
    std::vector<uint8_t>& _rOutBytes,
    std::string* _pOutError)
{
  _rOutBytes.clear();
  if (_sFilePath.empty())
  {
    SetError(_pOutError, "Texture file path is empty.");
    return false;
  }

  std::ifstream oFile(std::filesystem::path(_sFilePath), std::ios::binary | std::ios::ate);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open texture file.");
    return false;
  }

  const std::streampos iFileSize = oFile.tellg();
  if (iFileSize <= 0)
  {
    SetError(_pOutError, "Texture file is empty or unreadable.");
    return false;
  }

  const auto uSize = static_cast<size_t>(iFileSize);
  if (uSize > static_cast<size_t>(std::numeric_limits<int>::max()))
  {
    SetError(_pOutError, "Texture file exceeds stb_image size limit.");
    return false;
  }

  _rOutBytes.resize(uSize);
  oFile.seekg(0, std::ios::beg);
  oFile.read(reinterpret_cast<char*>(_rOutBytes.data()), static_cast<std::streamsize>(uSize));
  if (!oFile)
  {
    _rOutBytes.clear();
    SetError(_pOutError, "Failed to read complete texture file.");
    return false;
  }

  return true;
}

} // namespace

CTextureLoader::CTextureLoader(ETextureColorSpace _eDefaultColorSpace, bool _bGenerateMipmaps) noexcept
    : m_eDefaultColorSpace(_eDefaultColorSpace)
    , m_bGenerateMipmaps(_bGenerateMipmaps)
{
}

bool CTextureLoader::Load(const AssetLoadContext& _rContext, TextureAsset& _rOutTexture)
{
  return LoadFromFile(_rContext.m_sResolvedPath, _rOutTexture, m_eDefaultColorSpace, m_bGenerateMipmaps, nullptr);
}

void CTextureLoader::Unload(TextureAsset& _rTexture) noexcept
{
  _rTexture.Clear();
}

bool CTextureLoader::LoadFromFile(
    std::string_view _sFilePath,
    TextureAsset& _rOutTexture,
    ETextureColorSpace _eColorSpace,
    bool _bGenerateMipmaps,
    std::string* _pOutError)
{
  _rOutTexture.Clear();
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }

  std::vector<uint8_t> vctFileBytes;
  if (!ReadBinaryFile(_sFilePath, vctFileBytes, _pOutError))
  {
    return false;
  }

  return LoadFromMemory(
      vctFileBytes.data(),
      vctFileBytes.size(),
      _rOutTexture,
      _eColorSpace,
      _bGenerateMipmaps,
      _pOutError);
}

bool CTextureLoader::LoadFromMemory(
    const uint8_t* _pData,
    size_t _uByteSize,
    TextureAsset& _rOutTexture,
    ETextureColorSpace _eColorSpace,
    bool _bGenerateMipmaps,
    std::string* _pOutError)
{
  _rOutTexture.Clear();
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }

  if (_pData == nullptr || _uByteSize == 0u || _uByteSize > static_cast<size_t>(std::numeric_limits<int>::max()))
  {
    SetError(_pOutError, "Invalid texture memory buffer.");
    return false;
  }

  int iWidth = 0;
  int iHeight = 0;
  int iChannels = 0;
  stbi_uc* pPixels = stbi_load_from_memory(
      _pData,
      static_cast<int>(_uByteSize),
      &iWidth,
      &iHeight,
      &iChannels,
      STBI_rgb_alpha);

  if (pPixels == nullptr || iWidth <= 0 || iHeight <= 0)
  {
    if (pPixels != nullptr)
    {
      stbi_image_free(pPixels);
    }
    const char* pReason = stbi_failure_reason();
    SetError(_pOutError, (pReason != nullptr) ? std::string_view(pReason) : std::string_view("stb_image decode failed."));
    return false;
  }

  const auto uWidth = static_cast<uint32_t>(iWidth);
  const auto uHeight = static_cast<uint32_t>(iHeight);

  TextureMipLevel oBaseMip;
  oBaseMip.m_uWidth = uWidth;
  oBaseMip.m_uHeight = uHeight;
  const size_t uPixelBytes = oBaseMip.ExpectedByteSize();
  if (uPixelBytes == 0u)
  {
    stbi_image_free(pPixels);
    SetError(_pOutError, "Texture dimensions overflow RGBA8 buffer size.");
    return false;
  }

  oBaseMip.m_vctRgba.resize(uPixelBytes);
  std::memcpy(oBaseMip.m_vctRgba.data(), pPixels, uPixelBytes);
  stbi_image_free(pPixels);

  _rOutTexture.m_uWidth = uWidth;
  _rOutTexture.m_uHeight = uHeight;
  _rOutTexture.m_eColorSpace = _eColorSpace;
  _rOutTexture.m_uBindlessIndex = kInvalidBindlessIndex;
  _rOutTexture.m_vctMipLevels.push_back(std::move(oBaseMip));

  if (_bGenerateMipmaps)
  {
    if (!_rOutTexture.GenerateMipmaps())
    {
      _rOutTexture.Clear();
      SetError(_pOutError, "Failed to generate texture mipmap chain.");
      return false;
    }
  }

  return _rOutTexture.IsValid();
}

bool CTextureLoader::RegisterDefaultExtensions(
    CAssetManager& _rManager,
    ETextureColorSpace _eDefaultColorSpace,
    bool _bGenerateMipmaps)
{
  bool bAllOk = true;
  for (const std::string_view sExt : kStandardTextureExtensions)
  {
    if (!_rManager.RegisterLoader<TextureAsset>(
            sExt,
            std::make_unique<CTextureLoader>(_eDefaultColorSpace, _bGenerateMipmaps)))
    {
      bAllOk = false;
    }
  }
  return bAllOk;
}

} // namespace assets
