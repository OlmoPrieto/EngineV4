#include "assets/TextureLoader.h"

#include "assets/AssetManager.h"

#include <algorithm>
#include <array>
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

[[nodiscard]] uint32_t ReadLE32(const uint8_t* _pData) noexcept
{
  return static_cast<uint32_t>(_pData[0]) |
         (static_cast<uint32_t>(_pData[1]) << 8u) |
         (static_cast<uint32_t>(_pData[2]) << 16u) |
         (static_cast<uint32_t>(_pData[3]) << 24u);
}

[[nodiscard]] uint64_t ReadLE64(const uint8_t* _pData) noexcept
{
  return static_cast<uint64_t>(ReadLE32(_pData)) |
         (static_cast<uint64_t>(ReadLE32(_pData + 4u)) << 32u);
}

// KTX2 specification magic identifier (12 bytes): «KTX 20»\r\n\x1A\n
inline constexpr std::array<uint8_t, 12> kKtx2Magic = {
    0xABu, 0x4Bu, 0x54u, 0x58u, 0x20u, 0x32u,
    0x30u, 0xBBu, 0x0Du, 0x0Au, 0x1Au, 0x0Au};

// DDS magic identifier (4 bytes): "DDS "
inline constexpr std::array<uint8_t, 4> kDdsMagic = {'D', 'D', 'S', ' '};

[[nodiscard]] bool HasKtx2Magic(const uint8_t* _pData, size_t _uByteSize) noexcept
{
  return _uByteSize >= kKtx2Magic.size() &&
         std::memcmp(_pData, kKtx2Magic.data(), kKtx2Magic.size()) == 0;
}

[[nodiscard]] bool HasDdsMagic(const uint8_t* _pData, size_t _uByteSize) noexcept
{
  return _uByteSize >= kDdsMagic.size() &&
         std::memcmp(_pData, kDdsMagic.data(), kDdsMagic.size()) == 0;
}

[[nodiscard]] bool MapVkFormatToTextureFormat(
    uint32_t _uVkFormat,
    ETexturePixelFormat& _rOutPixelFormat,
    ETextureColorSpace& _rOutColorSpace) noexcept
{
  switch (_uVkFormat)
  {
  case 37u: // VK_FORMAT_R8G8B8A8_UNORM
    _rOutPixelFormat = ETexturePixelFormat::RGBA8;
    _rOutColorSpace = ETextureColorSpace::Linear;
    return true;
  case 43u: // VK_FORMAT_R8G8B8A8_SRGB
    _rOutPixelFormat = ETexturePixelFormat::RGBA8;
    _rOutColorSpace = ETextureColorSpace::Srgb;
    return true;
  case 145u: // VK_FORMAT_BC7_UNORM_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::BC7;
    _rOutColorSpace = ETextureColorSpace::Linear;
    return true;
  case 146u: // VK_FORMAT_BC7_SRGB_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::BC7;
    _rOutColorSpace = ETextureColorSpace::Srgb;
    return true;
  case 157u: // VK_FORMAT_ASTC_4x4_UNORM_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::ASTC_4x4;
    _rOutColorSpace = ETextureColorSpace::Linear;
    return true;
  case 158u: // VK_FORMAT_ASTC_4x4_SRGB_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::ASTC_4x4;
    _rOutColorSpace = ETextureColorSpace::Srgb;
    return true;
  case 165u: // VK_FORMAT_ASTC_6x6_UNORM_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::ASTC_6x6;
    _rOutColorSpace = ETextureColorSpace::Linear;
    return true;
  case 166u: // VK_FORMAT_ASTC_6x6_SRGB_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::ASTC_6x6;
    _rOutColorSpace = ETextureColorSpace::Srgb;
    return true;
  case 171u: // VK_FORMAT_ASTC_8x8_UNORM_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::ASTC_8x8;
    _rOutColorSpace = ETextureColorSpace::Linear;
    return true;
  case 172u: // VK_FORMAT_ASTC_8x8_SRGB_BLOCK
    _rOutPixelFormat = ETexturePixelFormat::ASTC_8x8;
    _rOutColorSpace = ETextureColorSpace::Srgb;
    return true;
  default:
    return false;
  }
}

[[nodiscard]] bool MapDxgiFormatToTextureFormat(
    uint32_t _uDxgiFormat,
    ETexturePixelFormat& _rOutPixelFormat,
    ETextureColorSpace& _rOutColorSpace) noexcept
{
  switch (_uDxgiFormat)
  {
  case 28u: // DXGI_FORMAT_R8G8B8A8_UNORM
    _rOutPixelFormat = ETexturePixelFormat::RGBA8;
    _rOutColorSpace = ETextureColorSpace::Linear;
    return true;
  case 29u: // DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
    _rOutPixelFormat = ETexturePixelFormat::RGBA8;
    _rOutColorSpace = ETextureColorSpace::Srgb;
    return true;
  case 98u: // DXGI_FORMAT_BC7_UNORM
    _rOutPixelFormat = ETexturePixelFormat::BC7;
    _rOutColorSpace = ETextureColorSpace::Linear;
    return true;
  case 99u: // DXGI_FORMAT_BC7_UNORM_SRGB
    _rOutPixelFormat = ETexturePixelFormat::BC7;
    _rOutColorSpace = ETextureColorSpace::Srgb;
    return true;
  default:
    return false;
  }
}

[[nodiscard]] bool DecodeKtx2FromMemory(
    const uint8_t* _pData,
    size_t _uByteSize,
    TextureAsset& _rOutTexture,
    std::string* _pOutError)
{
  constexpr size_t kKtx2HeaderSize = 80u;
  constexpr size_t kKtx2LevelEntrySize = 24u;

  if (_uByteSize < kKtx2HeaderSize)
  {
    SetError(_pOutError, "KTX2 buffer is smaller than the 80-byte header.");
    return false;
  }

  const uint32_t uVkFormat = ReadLE32(_pData + 12u);
  const uint32_t uPixelWidth = ReadLE32(_pData + 20u);
  const uint32_t uPixelHeight = ReadLE32(_pData + 24u);
  const uint32_t uPixelDepth = ReadLE32(_pData + 28u);
  const uint32_t uLayerCount = ReadLE32(_pData + 32u);
  const uint32_t uFaceCount = ReadLE32(_pData + 36u);
  const uint32_t uRawLevelCount = ReadLE32(_pData + 40u);
  const uint32_t uSupercompression = ReadLE32(_pData + 44u);

  if (uSupercompression != 0u)
  {
    SetError(_pOutError, "KTX2 supercompression schemes are not supported.");
    return false;
  }
  if (uPixelWidth == 0u || uPixelHeight == 0u)
  {
    SetError(_pOutError, "KTX2 texture has invalid zero dimensions.");
    return false;
  }
  if (uPixelDepth > 1u || uLayerCount > 1u || uFaceCount != 1u)
  {
    SetError(_pOutError, "Only 2D single-layer, single-face KTX2 textures are supported.");
    return false;
  }

  ETexturePixelFormat ePixelFormat = ETexturePixelFormat::RGBA8;
  ETextureColorSpace eColorSpace = ETextureColorSpace::Linear;
  if (!MapVkFormatToTextureFormat(uVkFormat, ePixelFormat, eColorSpace))
  {
    SetError(_pOutError, "Unsupported KTX2 vkFormat (expected BC7, ASTC 4x4/6x6/8x8, or RGBA8).");
    return false;
  }

  const uint32_t uLevelCount = (uRawLevelCount == 0u) ? 1u : uRawLevelCount;
  const uint32_t uMaxMips = TextureAsset::CalculateMipCount(uPixelWidth, uPixelHeight);
  if (uLevelCount > uMaxMips)
  {
    SetError(_pOutError, "KTX2 levelCount exceeds maximum mipmap chain depth.");
    return false;
  }

  const size_t uLevelTableBytes = static_cast<size_t>(uLevelCount) * kKtx2LevelEntrySize;
  if (uLevelTableBytes > _uByteSize - kKtx2HeaderSize)
  {
    SetError(_pOutError, "KTX2 buffer truncated in mip level index table.");
    return false;
  }

  _rOutTexture.m_uWidth = uPixelWidth;
  _rOutTexture.m_uHeight = uPixelHeight;
  _rOutTexture.m_eColorSpace = eColorSpace;
  _rOutTexture.m_ePixelFormat = ePixelFormat;
  _rOutTexture.m_uBindlessIndex = kInvalidBindlessIndex;
  _rOutTexture.m_vctMipLevels.clear();
  _rOutTexture.m_vctMipLevels.reserve(uLevelCount);

  uint32_t uMipW = uPixelWidth;
  uint32_t uMipH = uPixelHeight;
  for (uint32_t uLevel = 0u; uLevel < uLevelCount; ++uLevel)
  {
    const uint8_t* pEntry = _pData + kKtx2HeaderSize + static_cast<size_t>(uLevel) * kKtx2LevelEntrySize;
    const uint64_t uByteOffset = ReadLE64(pEntry + 0u);
    const uint64_t uByteLength = ReadLE64(pEntry + 8u);

    const size_t uExpectedBytes = CalculateMipByteSize(ePixelFormat, uMipW, uMipH);
    if (uExpectedBytes == 0u || uByteLength != static_cast<uint64_t>(uExpectedBytes))
    {
      _rOutTexture.Clear();
      SetError(_pOutError, "KTX2 mip level byteLength does not match expected block/pixel size.");
      return false;
    }
    if (uByteOffset > static_cast<uint64_t>(_uByteSize) ||
        uByteLength > static_cast<uint64_t>(_uByteSize) - uByteOffset)
    {
      _rOutTexture.Clear();
      SetError(_pOutError, "KTX2 mip level payload exceeds file bounds.");
      return false;
    }

    TextureMipLevel oMip;
    oMip.m_uWidth = uMipW;
    oMip.m_uHeight = uMipH;
    oMip.m_vctRgba.resize(uExpectedBytes);
    std::memcpy(oMip.m_vctRgba.data(), _pData + static_cast<size_t>(uByteOffset), uExpectedBytes);
    _rOutTexture.m_vctMipLevels.push_back(std::move(oMip));

    uMipW = std::max(1u, uMipW >> 1u);
    uMipH = std::max(1u, uMipH >> 1u);
  }

  return _rOutTexture.IsValid();
}

[[nodiscard]] bool DecodeDdsFromMemory(
    const uint8_t* _pData,
    size_t _uByteSize,
    TextureAsset& _rOutTexture,
    std::string* _pOutError)
{
  constexpr size_t kDdsMagicAndHeaderSize = 128u;
  constexpr size_t kDdsDx10HeaderSize = 20u;
  constexpr size_t kDdsTotalHeaderSize = kDdsMagicAndHeaderSize + kDdsDx10HeaderSize;
  constexpr uint32_t kDdpfFourCC = 0x4u;
  constexpr uint32_t kFourCcDx10 = 0x30315844u; // "DX10"
  constexpr uint32_t kD3d10DimensionTex2D = 3u;
  constexpr uint32_t kD3d10MiscTextureCube = 0x4u;

  if (_uByteSize < kDdsTotalHeaderSize)
  {
    SetError(_pOutError, "DDS buffer is smaller than the DDS + DX10 header.");
    return false;
  }

  const uint32_t uHeaderSize = ReadLE32(_pData + 4u);
  const uint32_t uHeight = ReadLE32(_pData + 12u);
  const uint32_t uWidth = ReadLE32(_pData + 16u);
  const uint32_t uRawMipCount = ReadLE32(_pData + 28u);
  const uint32_t uPfSize = ReadLE32(_pData + 76u);
  const uint32_t uPfFlags = ReadLE32(_pData + 80u);
  const uint32_t uPfFourCC = ReadLE32(_pData + 84u);

  if (uHeaderSize != 124u || uPfSize != 32u)
  {
    SetError(_pOutError, "Invalid DDS header or pixel format struct size.");
    return false;
  }
  if ((uPfFlags & kDdpfFourCC) == 0u || uPfFourCC != kFourCcDx10)
  {
    SetError(_pOutError, "Only DDS files with a DX10 extended header (BC7/RGBA8) are supported.");
    return false;
  }
  if (uWidth == 0u || uHeight == 0u)
  {
    SetError(_pOutError, "DDS texture has invalid zero dimensions.");
    return false;
  }

  const uint32_t uDxgiFormat = ReadLE32(_pData + 128u);
  const uint32_t uResourceDim = ReadLE32(_pData + 132u);
  const uint32_t uMiscFlag = ReadLE32(_pData + 136u);
  const uint32_t uArraySize = ReadLE32(_pData + 140u);

  if (uResourceDim != kD3d10DimensionTex2D || (uMiscFlag & kD3d10MiscTextureCube) != 0u || uArraySize > 1u)
  {
    SetError(_pOutError, "Only 2D non-array, non-cubemap DDS textures are supported.");
    return false;
  }

  ETexturePixelFormat ePixelFormat = ETexturePixelFormat::RGBA8;
  ETextureColorSpace eColorSpace = ETextureColorSpace::Linear;
  if (!MapDxgiFormatToTextureFormat(uDxgiFormat, ePixelFormat, eColorSpace))
  {
    SetError(_pOutError, "Unsupported DDS DXGI format (expected BC7_UNORM, BC7_UNORM_SRGB, or RGBA8).");
    return false;
  }

  const uint32_t uMipCount = (uRawMipCount == 0u) ? 1u : uRawMipCount;
  const uint32_t uMaxMips = TextureAsset::CalculateMipCount(uWidth, uHeight);
  if (uMipCount > uMaxMips)
  {
    SetError(_pOutError, "DDS mipMapCount exceeds maximum mipmap chain depth.");
    return false;
  }

  _rOutTexture.m_uWidth = uWidth;
  _rOutTexture.m_uHeight = uHeight;
  _rOutTexture.m_eColorSpace = eColorSpace;
  _rOutTexture.m_ePixelFormat = ePixelFormat;
  _rOutTexture.m_uBindlessIndex = kInvalidBindlessIndex;
  _rOutTexture.m_vctMipLevels.clear();
  _rOutTexture.m_vctMipLevels.reserve(uMipCount);

  size_t uCursor = kDdsTotalHeaderSize;
  uint32_t uMipW = uWidth;
  uint32_t uMipH = uHeight;
  for (uint32_t uLevel = 0u; uLevel < uMipCount; ++uLevel)
  {
    const size_t uExpectedBytes = CalculateMipByteSize(ePixelFormat, uMipW, uMipH);
    if (uExpectedBytes == 0u || uExpectedBytes > _uByteSize - uCursor)
    {
      _rOutTexture.Clear();
      SetError(_pOutError, "DDS mip level payload truncated or exceeds file bounds.");
      return false;
    }

    TextureMipLevel oMip;
    oMip.m_uWidth = uMipW;
    oMip.m_uHeight = uMipH;
    oMip.m_vctRgba.resize(uExpectedBytes);
    std::memcpy(oMip.m_vctRgba.data(), _pData + uCursor, uExpectedBytes);
    _rOutTexture.m_vctMipLevels.push_back(std::move(oMip));

    uCursor += uExpectedBytes;
    uMipW = std::max(1u, uMipW >> 1u);
    uMipH = std::max(1u, uMipH >> 1u);
  }

  return _rOutTexture.IsValid();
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

  // GPU-compressed (or pre-mipped) container paths: bypass stb_image and CPU mipmap generation.
  if (HasKtx2Magic(_pData, _uByteSize))
  {
    return DecodeKtx2FromMemory(_pData, _uByteSize, _rOutTexture, _pOutError);
  }
  if (HasDdsMagic(_pData, _uByteSize))
  {
    return DecodeDdsFromMemory(_pData, _uByteSize, _rOutTexture, _pOutError);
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
