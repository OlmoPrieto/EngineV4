#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/AssetTypes.h"
#include "assets/TextureAsset.h"
#include "assets/TextureLoader.h"
#include "render/MaterialBindlessSystem.h"
#include "render/RenderDevice.h"
#include "render/Texture.h"
#include "render/Types.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace
{

void WriteLE32(std::vector<uint8_t>& _vctOut, size_t _uOffset, uint32_t _uValue)
{
  _vctOut[_uOffset + 0u] = static_cast<uint8_t>(_uValue & 0xFFu);
  _vctOut[_uOffset + 1u] = static_cast<uint8_t>((_uValue >> 8u) & 0xFFu);
  _vctOut[_uOffset + 2u] = static_cast<uint8_t>((_uValue >> 16u) & 0xFFu);
  _vctOut[_uOffset + 3u] = static_cast<uint8_t>((_uValue >> 24u) & 0xFFu);
}

void WriteLE64(std::vector<uint8_t>& _vctOut, size_t _uOffset, uint64_t _uValue)
{
  WriteLE32(_vctOut, _uOffset, static_cast<uint32_t>(_uValue & 0xFFFFFFFFu));
  WriteLE32(_vctOut, _uOffset + 4u, static_cast<uint32_t>((_uValue >> 32u) & 0xFFFFFFFFu));
}

[[nodiscard]] std::vector<uint8_t> BuildKtx2Buffer(
    uint32_t _uVkFormat,
    uint32_t _uWidth,
    uint32_t _uHeight,
    const std::vector<std::vector<uint8_t>>& _vctMipPayloads,
    uint32_t _uSupercompression = 0u,
    uint32_t _uPixelDepth = 0u,
    uint32_t _uLayerCount = 0u,
    uint32_t _uFaceCount = 1u)
{
  constexpr size_t kHeaderSize = 80u;
  constexpr size_t kLevelEntrySize = 24u;
  const uint32_t uLevelCount = static_cast<uint32_t>(_vctMipPayloads.size());
  const size_t uDataStart = kHeaderSize + static_cast<size_t>(uLevelCount) * kLevelEntrySize;

  size_t uTotalSize = uDataStart;
  for (const auto& rPayload : _vctMipPayloads)
  {
    uTotalSize += rPayload.size();
  }

  std::vector<uint8_t> vctOut(uTotalSize, 0u);
  constexpr std::array<uint8_t, 12> kMagic = {
      0xABu, 0x4Bu, 0x54u, 0x58u, 0x20u, 0x32u,
      0x30u, 0xBBu, 0x0Du, 0x0Au, 0x1Au, 0x0Au};
  std::memcpy(vctOut.data(), kMagic.data(), kMagic.size());

  WriteLE32(vctOut, 12u, _uVkFormat);
  WriteLE32(vctOut, 16u, 1u); // typeSize
  WriteLE32(vctOut, 20u, _uWidth);
  WriteLE32(vctOut, 24u, _uHeight);
  WriteLE32(vctOut, 28u, _uPixelDepth);
  WriteLE32(vctOut, 32u, _uLayerCount);
  WriteLE32(vctOut, 36u, _uFaceCount);
  WriteLE32(vctOut, 40u, uLevelCount);
  WriteLE32(vctOut, 44u, _uSupercompression);

  size_t uCursor = uDataStart;
  for (uint32_t uLevel = 0u; uLevel < uLevelCount; ++uLevel)
  {
    const auto& rPayload = _vctMipPayloads[uLevel];
    const size_t uEntryOffset = kHeaderSize + static_cast<size_t>(uLevel) * kLevelEntrySize;
    WriteLE64(vctOut, uEntryOffset + 0u, static_cast<uint64_t>(uCursor));
    WriteLE64(vctOut, uEntryOffset + 8u, static_cast<uint64_t>(rPayload.size()));
    WriteLE64(vctOut, uEntryOffset + 16u, static_cast<uint64_t>(rPayload.size()));
    if (!rPayload.empty())
    {
      std::memcpy(vctOut.data() + uCursor, rPayload.data(), rPayload.size());
    }
    uCursor += rPayload.size();
  }

  return vctOut;
}

[[nodiscard]] std::vector<uint8_t> BuildDdsDx10Buffer(
    uint32_t _uDxgiFormat,
    uint32_t _uWidth,
    uint32_t _uHeight,
    const std::vector<std::vector<uint8_t>>& _vctMipPayloads,
    uint32_t _uFourCC = 0x30315844u, // "DX10"
    uint32_t _uResourceDim = 3u,     // TEXTURE2D
    uint32_t _uMiscFlag = 0u,
    uint32_t _uArraySize = 1u)
{
  constexpr size_t kHeaderTotal = 148u;
  size_t uTotalSize = kHeaderTotal;
  for (const auto& rPayload : _vctMipPayloads)
  {
    uTotalSize += rPayload.size();
  }

  std::vector<uint8_t> vctOut(uTotalSize, 0u);
  vctOut[0] = 'D';
  vctOut[1] = 'D';
  vctOut[2] = 'S';
  vctOut[3] = ' ';

  WriteLE32(vctOut, 4u, 124u); // DDS_HEADER::dwSize
  WriteLE32(vctOut, 8u, 0x1u | 0x2u | 0x4u | 0x1000u | 0x20000u);
  WriteLE32(vctOut, 12u, _uHeight);
  WriteLE32(vctOut, 16u, _uWidth);
  WriteLE32(vctOut, 28u, static_cast<uint32_t>(_vctMipPayloads.size()));
  WriteLE32(vctOut, 76u, 32u);  // DDS_PIXELFORMAT::dwSize
  WriteLE32(vctOut, 80u, 0x4u); // DDPF_FOURCC
  WriteLE32(vctOut, 84u, _uFourCC);

  // DDS_HEADER_DXT10
  WriteLE32(vctOut, 128u, _uDxgiFormat);
  WriteLE32(vctOut, 132u, _uResourceDim);
  WriteLE32(vctOut, 136u, _uMiscFlag);
  WriteLE32(vctOut, 140u, _uArraySize);
  WriteLE32(vctOut, 144u, 0u);

  size_t uCursor = kHeaderTotal;
  for (const auto& rPayload : _vctMipPayloads)
  {
    if (!rPayload.empty())
    {
      std::memcpy(vctOut.data() + uCursor, rPayload.data(), rPayload.size());
      uCursor += rPayload.size();
    }
  }

  return vctOut;
}

[[nodiscard]] std::vector<std::vector<uint8_t>> MakeMipPayloads(
    assets::ETexturePixelFormat _eFormat,
    uint32_t _uWidth,
    uint32_t _uHeight,
    uint32_t _uMipCount,
    uint8_t _uSeed)
{
  std::vector<std::vector<uint8_t>> vctMips;
  vctMips.reserve(_uMipCount);
  uint32_t uW = _uWidth;
  uint32_t uH = _uHeight;
  for (uint32_t uLevel = 0u; uLevel < _uMipCount; ++uLevel)
  {
    const size_t uBytes = assets::CalculateMipByteSize(_eFormat, uW, uH);
    std::vector<uint8_t> vctData(uBytes);
    for (size_t uIdx = 0u; uIdx < uBytes; ++uIdx)
    {
      vctData[uIdx] = static_cast<uint8_t>((_uSeed + uLevel * 17u + uIdx) & 0xFFu);
    }
    vctMips.push_back(std::move(vctData));
    uW = std::max(1u, uW >> 1u);
    uH = std::max(1u, uH >> 1u);
  }
  return vctMips;
}

class CTempDirGuard
{
public:
  explicit CTempDirGuard(std::string_view _sFolderName)
  {
    std::error_code oEc;
    m_oDirPath = std::filesystem::temp_directory_path(oEc) / std::filesystem::path(_sFolderName);
    if (!oEc)
    {
      std::filesystem::remove_all(m_oDirPath, oEc);
      oEc.clear();
      std::filesystem::create_directories(m_oDirPath, oEc);
    }
  }

  ~CTempDirGuard() noexcept
  {
    std::error_code oEc;
    if (!m_oDirPath.empty())
    {
      std::filesystem::remove_all(m_oDirPath, oEc);
    }
  }

  CTempDirGuard(const CTempDirGuard&) = delete;
  CTempDirGuard& operator=(const CTempDirGuard&) = delete;

  [[nodiscard]] const std::filesystem::path& Path() const noexcept
  {
    return m_oDirPath;
  }

  [[nodiscard]] std::string FilePath(std::string_view _sFileName) const
  {
    return (m_oDirPath / std::filesystem::path(_sFileName)).string();
  }

private:
  std::filesystem::path m_oDirPath;
};

[[nodiscard]] bool WriteBinaryFile(const std::string& _sPath, const std::vector<uint8_t>& _vctBytes)
{
  std::ofstream oOut(_sPath, std::ios::binary | std::ios::trunc);
  if (!oOut.is_open())
  {
    return false;
  }
  oOut.write(reinterpret_cast<const char*>(_vctBytes.data()), static_cast<std::streamsize>(_vctBytes.size()));
  return oOut.good();
}

} // namespace

TEST_CASE("RHI compressed texture format properties and block calculations", "[render][rhi][compressed]")
{
  using render::CalculateTextureMipByteSize;
  using render::CalculateTextureMipRowPitch;
  using render::ETextureFormat;
  using render::GetTextureBlockBytes;
  using render::GetTextureBlockHeight;
  using render::GetTextureBlockWidth;
  using render::IsAstcTextureFormat;
  using render::IsBC7TextureFormat;
  using render::IsCompressedTextureFormat;
  using render::IsSrgbTextureFormat;

  REQUIRE_FALSE(IsCompressedTextureFormat(ETextureFormat::RGBA8Unorm));
  REQUIRE_FALSE(IsCompressedTextureFormat(ETextureFormat::RGBA8Srgb));
  REQUIRE_FALSE(IsCompressedTextureFormat(ETextureFormat::D32Float));

  REQUIRE(IsCompressedTextureFormat(ETextureFormat::BC7Unorm));
  REQUIRE(IsCompressedTextureFormat(ETextureFormat::BC7Srgb));
  REQUIRE(IsBC7TextureFormat(ETextureFormat::BC7Unorm));
  REQUIRE(IsBC7TextureFormat(ETextureFormat::BC7Srgb));
  REQUIRE_FALSE(IsAstcTextureFormat(ETextureFormat::BC7Unorm));

  REQUIRE(IsCompressedTextureFormat(ETextureFormat::ASTC_4x4_Unorm));
  REQUIRE(IsCompressedTextureFormat(ETextureFormat::ASTC_6x6_Srgb));
  REQUIRE(IsCompressedTextureFormat(ETextureFormat::ASTC_8x8_Unorm));
  REQUIRE(IsAstcTextureFormat(ETextureFormat::ASTC_4x4_Srgb));
  REQUIRE(IsAstcTextureFormat(ETextureFormat::ASTC_6x6_Unorm));
  REQUIRE(IsAstcTextureFormat(ETextureFormat::ASTC_8x8_Srgb));
  REQUIRE_FALSE(IsBC7TextureFormat(ETextureFormat::ASTC_4x4_Unorm));

  REQUIRE(IsSrgbTextureFormat(ETextureFormat::RGBA8Srgb));
  REQUIRE(IsSrgbTextureFormat(ETextureFormat::BC7Srgb));
  REQUIRE(IsSrgbTextureFormat(ETextureFormat::ASTC_4x4_Srgb));
  REQUIRE(IsSrgbTextureFormat(ETextureFormat::ASTC_6x6_Srgb));
  REQUIRE(IsSrgbTextureFormat(ETextureFormat::ASTC_8x8_Srgb));
  REQUIRE_FALSE(IsSrgbTextureFormat(ETextureFormat::BC7Unorm));
  REQUIRE_FALSE(IsSrgbTextureFormat(ETextureFormat::ASTC_6x6_Unorm));

  // Block dimensions & byte sizes.
  REQUIRE(GetTextureBlockWidth(ETextureFormat::RGBA8Unorm) == 1u);
  REQUIRE(GetTextureBlockBytes(ETextureFormat::RGBA8Unorm) == 4u);

  REQUIRE(GetTextureBlockWidth(ETextureFormat::BC7Unorm) == 4u);
  REQUIRE(GetTextureBlockHeight(ETextureFormat::BC7Unorm) == 4u);
  REQUIRE(GetTextureBlockBytes(ETextureFormat::BC7Unorm) == 16u);

  REQUIRE(GetTextureBlockWidth(ETextureFormat::ASTC_4x4_Unorm) == 4u);
  REQUIRE(GetTextureBlockWidth(ETextureFormat::ASTC_6x6_Unorm) == 6u);
  REQUIRE(GetTextureBlockWidth(ETextureFormat::ASTC_8x8_Unorm) == 8u);
  REQUIRE(GetTextureBlockBytes(ETextureFormat::ASTC_6x6_Srgb) == 16u);
  REQUIRE(GetTextureBlockBytes(ETextureFormat::ASTC_8x8_Unorm) == 16u);

  // BC7 (4x4, 16B/block): POT, NPOT, and tail mips.
  REQUIRE(CalculateTextureMipRowPitch(ETextureFormat::BC7Unorm, 16u) == 64u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::BC7Unorm, 16u, 16u) == 256u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::BC7Srgb, 8u, 4u) == 32u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::BC7Unorm, 2u, 2u) == 16u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::BC7Unorm, 1u, 1u) == 16u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::BC7Unorm, 5u, 5u) == 64u); // ceil(5/4)=2 -> 2x2x16
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::BC7Unorm, 0u, 8u) == 0u);

  // ASTC 6x6 (16B/block).
  REQUIRE(CalculateTextureMipRowPitch(ETextureFormat::ASTC_6x6_Unorm, 12u) == 32u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::ASTC_6x6_Unorm, 12u, 12u) == 64u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::ASTC_6x6_Srgb, 10u, 10u) == 64u); // 2x2 blocks
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::ASTC_6x6_Unorm, 1u, 1u) == 16u);

  // ASTC 8x8 (16B/block).
  REQUIRE(CalculateTextureMipRowPitch(ETextureFormat::ASTC_8x8_Srgb, 13u) == 32u);
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::ASTC_8x8_Srgb, 13u, 7u) == 32u); // 2x1 blocks
  REQUIRE(CalculateTextureMipByteSize(ETextureFormat::ASTC_8x8_Unorm, 16u, 16u) == 64u);

  // ResolveTextureUploadFormat backward compatibility with legacy srgb flag.
  render::TextureUploadDesc oLegacySrgb{};
  oLegacySrgb.srgb = true;
  REQUIRE(render::ResolveTextureUploadFormat(oLegacySrgb) == ETextureFormat::RGBA8Srgb);

  render::TextureUploadDesc oExplicitBc7{};
  oExplicitBc7.srgb = false;
  oExplicitBc7.format = ETextureFormat::BC7Srgb;
  REQUIRE(render::ResolveTextureUploadFormat(oExplicitBc7) == ETextureFormat::BC7Srgb);
}

TEST_CASE("TextureAsset validates compressed mips and blocks CPU mipmap generation", "[assets][compressed]")
{
  assets::TextureAsset oTex;
  oTex.m_uWidth = 8u;
  oTex.m_uHeight = 8u;
  oTex.m_eColorSpace = assets::ETextureColorSpace::Srgb;
  oTex.m_ePixelFormat = assets::ETexturePixelFormat::BC7;

  const auto vctPayloads = MakeMipPayloads(assets::ETexturePixelFormat::BC7, 8u, 8u, 4u, 0x10u);
  uint32_t uW = 8u;
  uint32_t uH = 8u;
  for (const auto& rBytes : vctPayloads)
  {
    assets::TextureMipLevel oMip;
    oMip.m_uWidth = uW;
    oMip.m_uHeight = uH;
    oMip.m_vctRgba = rBytes;
    oTex.m_vctMipLevels.push_back(std::move(oMip));
    uW = std::max(1u, uW >> 1u);
    uH = std::max(1u, uH >> 1u);
  }

  REQUIRE(oTex.IsCompressed());
  REQUIRE(oTex.IsValid());
  REQUIRE(oTex.MipCount() == 4u);

  // Compressed textures must refuse CPU box-filter mipmap generation.
  REQUIRE_FALSE(oTex.GenerateMipmaps());
  REQUIRE(oTex.MipCount() == 4u);

  // Corrupting a mip payload size invalidates the asset.
  oTex.m_vctMipLevels[1].m_vctRgba.pop_back();
  REQUIRE_FALSE(oTex.IsValid());
}

TEST_CASE("CTextureLoader decodes KTX2 compressed textures (BC7 and ASTC 4x4/6x6/8x8)", "[assets][loader][ktx2]")
{
  SECTION("BC7 UNORM 8x8 with 3 mip levels")
  {
    const auto vctMips = MakeMipPayloads(assets::ETexturePixelFormat::BC7, 8u, 8u, 3u, 0x21u);
    const auto vctKtx2 = BuildKtx2Buffer(145u, 8u, 8u, vctMips); // VK_FORMAT_BC7_UNORM_BLOCK

    assets::TextureAsset oTex;
    std::string sErr;
    REQUIRE(assets::CTextureLoader::LoadFromMemory(
        vctKtx2.data(), vctKtx2.size(), oTex, assets::ETextureColorSpace::Srgb, true, &sErr));
    REQUIRE(sErr.empty());
    REQUIRE(oTex.IsValid());
    REQUIRE(oTex.IsCompressed());
    REQUIRE(oTex.m_uWidth == 8u);
    REQUIRE(oTex.m_uHeight == 8u);
    REQUIRE(oTex.m_ePixelFormat == assets::ETexturePixelFormat::BC7);
    REQUIRE(oTex.m_eColorSpace == assets::ETextureColorSpace::Linear);
    REQUIRE(oTex.MipCount() == 3u);
    REQUIRE(oTex.m_vctMipLevels[0].m_vctRgba == vctMips[0]);
    REQUIRE(oTex.m_vctMipLevels[1].m_vctRgba == vctMips[1]);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba == vctMips[2]);
  }

  SECTION("ASTC 4x4 SRGB 8x8 with 3 mip levels")
  {
    const auto vctMips = MakeMipPayloads(assets::ETexturePixelFormat::ASTC_4x4, 8u, 8u, 3u, 0x33u);
    const auto vctKtx2 = BuildKtx2Buffer(158u, 8u, 8u, vctMips); // VK_FORMAT_ASTC_4x4_SRGB_BLOCK

    assets::TextureAsset oTex;
    REQUIRE(assets::CTextureLoader::LoadFromMemory(vctKtx2.data(), vctKtx2.size(), oTex));
    REQUIRE(oTex.IsValid());
    REQUIRE(oTex.m_ePixelFormat == assets::ETexturePixelFormat::ASTC_4x4);
    REQUIRE(oTex.m_eColorSpace == assets::ETextureColorSpace::Srgb);
    REQUIRE(oTex.MipCount() == 3u);
    REQUIRE(oTex.m_vctMipLevels[2].m_uWidth == 2u);
    REQUIRE(oTex.m_vctMipLevels[2].m_vctRgba.size() == 16u);
  }

  SECTION("ASTC 6x6 UNORM 12x12 and ASTC 8x8 SRGB 16x8")
  {
    const auto vctMips6 = MakeMipPayloads(assets::ETexturePixelFormat::ASTC_6x6, 12u, 12u, 2u, 0x44u);
    const auto vctKtx6 = BuildKtx2Buffer(165u, 12u, 12u, vctMips6); // VK_FORMAT_ASTC_6x6_UNORM_BLOCK

    assets::TextureAsset oTex6;
    REQUIRE(assets::CTextureLoader::LoadFromMemory(vctKtx6.data(), vctKtx6.size(), oTex6));
    REQUIRE(oTex6.IsValid());
    REQUIRE(oTex6.m_ePixelFormat == assets::ETexturePixelFormat::ASTC_6x6);
    REQUIRE(oTex6.m_eColorSpace == assets::ETextureColorSpace::Linear);
    REQUIRE(oTex6.m_vctMipLevels[0].m_vctRgba.size() == 64u);
    REQUIRE(oTex6.m_vctMipLevels[1].m_vctRgba.size() == 16u);

    const auto vctMips8 = MakeMipPayloads(assets::ETexturePixelFormat::ASTC_8x8, 16u, 8u, 2u, 0x55u);
    const auto vctKtx8 = BuildKtx2Buffer(172u, 16u, 8u, vctMips8); // VK_FORMAT_ASTC_8x8_SRGB_BLOCK

    assets::TextureAsset oTex8;
    REQUIRE(assets::CTextureLoader::LoadFromMemory(vctKtx8.data(), vctKtx8.size(), oTex8));
    REQUIRE(oTex8.IsValid());
    REQUIRE(oTex8.m_ePixelFormat == assets::ETexturePixelFormat::ASTC_8x8);
    REQUIRE(oTex8.m_eColorSpace == assets::ETextureColorSpace::Srgb);
    REQUIRE(oTex8.m_vctMipLevels[0].m_vctRgba.size() == 32u);
    REQUIRE(oTex8.m_vctMipLevels[1].m_vctRgba.size() == 16u);
  }

  SECTION("Rejects malformed KTX2 containers")
  {
    const auto vctMips = MakeMipPayloads(assets::ETexturePixelFormat::BC7, 8u, 8u, 1u, 0x01u);

    // Unsupported supercompression (Zstd = 2).
    const auto vctSuper = BuildKtx2Buffer(145u, 8u, 8u, vctMips, 2u);
    assets::TextureAsset oTex;
    std::string sErr;
    REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(
        vctSuper.data(), vctSuper.size(), oTex, assets::ETextureColorSpace::Linear, true, &sErr));
    REQUIRE_FALSE(sErr.empty());

    // Unsupported vkFormat.
    const auto vctBadFmt = BuildKtx2Buffer(999u, 8u, 8u, vctMips);
    REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(vctBadFmt.data(), vctBadFmt.size(), oTex));

    // Cubemap (faceCount == 6).
    const auto vctCube = BuildKtx2Buffer(145u, 8u, 8u, vctMips, 0u, 0u, 0u, 6u);
    REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(vctCube.data(), vctCube.size(), oTex));

    // Truncated payload.
    auto vctTrunc = BuildKtx2Buffer(145u, 8u, 8u, vctMips);
    vctTrunc.resize(vctTrunc.size() - 4u);
    REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(vctTrunc.data(), vctTrunc.size(), oTex));
  }
}

TEST_CASE("CTextureLoader decodes DDS DX10 BC7 textures and rejects malformed DDS", "[assets][loader][dds]")
{
  const auto vctMips = MakeMipPayloads(assets::ETexturePixelFormat::BC7, 8u, 8u, 4u, 0x77u);
  const auto vctDds = BuildDdsDx10Buffer(99u, 8u, 8u, vctMips); // DXGI_FORMAT_BC7_UNORM_SRGB

  assets::TextureAsset oTex;
  std::string sErr;
  REQUIRE(assets::CTextureLoader::LoadFromMemory(
      vctDds.data(), vctDds.size(), oTex, assets::ETextureColorSpace::Linear, true, &sErr));
  REQUIRE(sErr.empty());
  REQUIRE(oTex.IsValid());
  REQUIRE(oTex.IsCompressed());
  REQUIRE(oTex.m_ePixelFormat == assets::ETexturePixelFormat::BC7);
  REQUIRE(oTex.m_eColorSpace == assets::ETextureColorSpace::Srgb);
  REQUIRE(oTex.MipCount() == 4u);
  REQUIRE(oTex.m_vctMipLevels[0].m_vctRgba == vctMips[0]);
  REQUIRE(oTex.m_vctMipLevels[3].m_uWidth == 1u);
  REQUIRE(oTex.m_vctMipLevels[3].m_vctRgba.size() == 16u);

  // Reject non-DX10 FourCC.
  const auto vctOldDds = BuildDdsDx10Buffer(99u, 8u, 8u, vctMips, 0x31545844u); // "DXT1"
  REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(vctOldDds.data(), vctOldDds.size(), oTex));

  // Reject cubemap miscFlag.
  const auto vctCubeDds = BuildDdsDx10Buffer(98u, 8u, 8u, vctMips, 0x30315844u, 3u, 0x4u, 1u);
  REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(vctCubeDds.data(), vctCubeDds.size(), oTex));

  // Reject truncated DDS.
  auto vctTrunc = vctDds;
  vctTrunc.resize(vctTrunc.size() - 8u);
  REQUIRE_FALSE(assets::CTextureLoader::LoadFromMemory(vctTrunc.data(), vctTrunc.size(), oTex));
}

TEST_CASE("End-to-end compressed texture loading via CAssetManager and Bindless RHI upload",
          "[assets][render][bindless][compressed]")
{
  CTempDirGuard oTemp("enginev4_f5_03b_compressed_textures");
  REQUIRE_FALSE(oTemp.Path().empty());

  const auto vctBc7Mips = MakeMipPayloads(assets::ETexturePixelFormat::BC7, 8u, 8u, 3u, 0x12u);
  const auto vctDdsBytes = BuildDdsDx10Buffer(99u, 8u, 8u, vctBc7Mips); // BC7_SRGB
  REQUIRE(WriteBinaryFile(oTemp.FilePath("albedo_pc.dds"), vctDdsBytes));

  const auto vctAstcMips = MakeMipPayloads(assets::ETexturePixelFormat::ASTC_6x6, 12u, 12u, 2u, 0x34u);
  const auto vctKtxBytes = BuildKtx2Buffer(166u, 12u, 12u, vctAstcMips); // ASTC_6x6_SRGB
  REQUIRE(WriteBinaryFile(oTemp.FilePath("albedo_mobile.ktx2"), vctKtxBytes));

  assets::CAssetManager oManager;
  oManager.SetAssetRoot(oTemp.Path().string());
  REQUIRE(assets::CTextureLoader::RegisterDefaultExtensions(oManager));
  REQUIRE(oManager.HasLoaderForExtension(assets::kExtKtx2));
  REQUIRE(oManager.HasLoaderForExtension(assets::kExtDds));

  const auto hBc7 = oManager.Load<assets::TextureAsset>("albedo_pc.dds");
  const auto hAstc = oManager.Load<assets::TextureAsset>("albedo_mobile.ktx2");
  REQUIRE(hBc7.IsValid());
  REQUIRE(hAstc.IsValid());

  auto* pBc7 = oManager.Get(hBc7);
  auto* pAstc = oManager.Get(hAstc);
  REQUIRE(pBc7 != nullptr);
  REQUIRE(pAstc != nullptr);
  REQUIRE(pBc7->m_ePixelFormat == assets::ETexturePixelFormat::BC7);
  REQUIRE(pAstc->m_ePixelFormat == assets::ETexturePixelFormat::ASTC_6x6);

  auto spDevice = render::CreateHeadlessDevice();
  REQUIRE(spDevice != nullptr);
  REQUIRE(spDevice->Initialize({800, 600, "CompressedTest", false, false, false}));

  REQUIRE(spDevice->SupportsTextureFormat(render::ETextureFormat::BC7Unorm));
  REQUIRE(spDevice->SupportsTextureFormat(render::ETextureFormat::BC7Srgb));
  REQUIRE(spDevice->SupportsTextureFormat(render::ETextureFormat::ASTC_4x4_Unorm));
  REQUIRE(spDevice->SupportsTextureFormat(render::ETextureFormat::ASTC_6x6_Srgb));
  REQUIRE(spDevice->SupportsTextureFormat(render::ETextureFormat::ASTC_8x8_Unorm));

  render::CMaterialBindlessSystem oBindless;
  REQUIRE(oBindless.Initialize(*spDevice));

  const render::Texture oGpuBc7 =
      oBindless.UploadTexture(*spDevice, *pBc7, assets::HashAssetPath("albedo_pc.dds"));
  REQUIRE(static_cast<bool>(oGpuBc7));
  REQUIRE(oGpuBc7.format == render::ETextureFormat::BC7Srgb);
  REQUIRE(oGpuBc7.mipLevels == 3u);
  REQUIRE(oGpuBc7.bindlessIndex != render::kInvalidBindlessIndex);
  REQUIRE(pBc7->m_uBindlessIndex == oGpuBc7.bindlessIndex);

  const render::Texture oGpuAstc =
      oBindless.UploadTexture(*spDevice, *pAstc, assets::HashAssetPath("albedo_mobile.ktx2"));
  REQUIRE(static_cast<bool>(oGpuAstc));
  REQUIRE(oGpuAstc.format == render::ETextureFormat::ASTC_6x6_Srgb);
  REQUIRE(oGpuAstc.mipLevels == 2u);
  REQUIRE(oGpuAstc.bindlessIndex != render::kInvalidBindlessIndex);
  REQUIRE(oGpuAstc.bindlessIndex != oGpuBc7.bindlessIndex);

  // RHI CreateTextureWithMips rejects truncated compressed mip buffers and D32Float.
  render::TextureMipData oShortMip{};
  oShortMip.width = 8;
  oShortMip.height = 8;
  oShortMip.pRgba = vctBc7Mips[0].data();
  oShortMip.uByteSize = vctBc7Mips[0].size() - 1u;

  render::TextureUploadDesc oBadDesc{};
  oBadDesc.width = 8;
  oBadDesc.height = 8;
  oBadDesc.format = render::ETextureFormat::BC7Srgb;
  oBadDesc.mipCount = 1u;
  oBadDesc.pMips = &oShortMip;
  REQUIRE_FALSE(static_cast<bool>(spDevice->CreateTextureWithMips(oBadDesc)));

  oShortMip.uByteSize = vctBc7Mips[0].size();
  oBadDesc.format = render::ETextureFormat::D32Float;
  REQUIRE_FALSE(static_cast<bool>(spDevice->CreateTextureWithMips(oBadDesc)));

  oBindless.Shutdown(*spDevice);
  spDevice->Shutdown();
}
