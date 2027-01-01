#pragma once

#include "assets/AssetCodecRegistry.h"
#include "assets/AssetLoader.h"
#include "assets/AssetManager.h"
#include "assets/BinaryContainer.h"
#include "assets/BinaryStream.h"
#include "assets/TextureAsset.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vfs
{
class CVirtualFileSystem;
} // namespace vfs

// ============================================================================
// F8-02b — Platform-Cooked Texture (.texb) & Shader (.shdb) Binary Codecs
// ============================================================================
// Runtime-pure header: ZERO dependencies on stb_image, glslang/shaderc,
// xcrun/metallib, BC7/ASTC offline compressors, or cooker modules.
// Shared cleanly by engine_cooker targets (write path) and shipping runtime
// loaders (read path) with strict EPlatformTag validation.
// ============================================================================

namespace assets
{

inline constexpr uint32_t kTextureBinarySchemaVersion = 1u;
inline constexpr uint32_t kShaderBinarySchemaVersion = 1u;
inline constexpr uint32_t kTextureMipPayloadAlignment = 16u;
inline constexpr uint32_t kShaderBytecodeAlignment = 16u;

inline constexpr std::string_view kChunkTexMeta    = "META";
inline constexpr std::string_view kChunkTexMipDir  = "MIPS";
inline constexpr std::string_view kChunkTexPayloads = "DATA";

inline constexpr std::string_view kChunkShaderMeta   = "META";
inline constexpr std::string_view kChunkShaderStages = "STGS";
inline constexpr std::string_view kChunkShaderCode   = "CODE";

// ----------------------------------------------------------------------------
// .texb <-> assets::TextureAsset (Tagged per EPlatformTag: PC_Vulkan BC7,
// Android_Vulkan / Quest_Vulkan / iOS_Metal ASTC, or Generic RGBA8 fallback)
// ----------------------------------------------------------------------------
struct STextureBinaryMipRecord
{
  uint32_t m_uWidth = 0u;
  uint32_t m_uHeight = 0u;
  uint64_t m_uDataOffset = 0ull; // 16B-aligned offset inside "DATA" chunk
  uint64_t m_uDataSize = 0ull;
};

static_assert(sizeof(STextureBinaryMipRecord) == 24u, "STextureBinaryMipRecord must be 24 bytes.");

class CTextureBinaryCodec final : public TBinaryAssetCodec<TextureAsset>
{
public:
  explicit CTextureBinaryCodec(EPlatformTag _ePlatformTag = EPlatformTag::Generic);
  ~CTextureBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const TextureAsset& _roTexture,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      TextureAsset& _rOutTexture,
      std::string* _pOutError = nullptr) const override;
};

class CTextureBinaryLoader final : public IAssetLoader<TextureAsset>
{
public:
  explicit CTextureBinaryLoader(
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CTextureBinaryLoader() noexcept override = default;

  void SetRuntimePlatform(EPlatformTag _eRuntimePlatform) noexcept
  {
    m_eRuntimePlatform = _eRuntimePlatform;
  }

  [[nodiscard]] EPlatformTag GetRuntimePlatform() const noexcept
  {
    return m_eRuntimePlatform;
  }

  [[nodiscard]] bool Load(const AssetLoadContext& _roContext, TextureAsset& _rOutTexture) override;
  void Unload(TextureAsset& _rTexture) noexcept override;

private:
  EPlatformTag m_eRuntimePlatform = EPlatformTag::Generic;
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// ----------------------------------------------------------------------------
// .shdb <-> assets::SShaderBinaryAsset (SPIR-V for Vulkan targets, .metallib or
// deterministic MSL source fallback when cross-cooked from Windows/Linux for iOS)
// ----------------------------------------------------------------------------
enum class EShaderBinaryStage : uint8_t
{
  Vertex   = 0u,
  Fragment = 1u,
  Compute  = 2u
};

enum class EShaderBinaryEncoding : uint8_t
{
  SpirV             = 0u, // 32-bit aligned Vulkan SPIR-V words (PC / Android / Meta Quest)
  MetalLib          = 1u, // Precompiled Apple .metallib bytecode (cooked on macOS / CI)
  MslSourceFallback = 2u  // Packaged UTF-8 MSL source fallback (cross-cooked on Windows / Linux)
};

struct SShaderStageBlob
{
  EShaderBinaryStage m_eStage = EShaderBinaryStage::Vertex;
  EShaderBinaryEncoding m_eEncoding = EShaderBinaryEncoding::SpirV;
  uint16_t m_uPushConstantBytes = 0u;
  uint32_t m_uBindlessSetMask = 0u;
  std::string m_sEntryPoint = "main";
  std::vector<uint8_t> m_vctCode{};
};

struct SShaderBinaryAsset
{
  uint32_t m_uSchemaVersion = kShaderBinarySchemaVersion;
  EPlatformTag m_ePlatformTag = EPlatformTag::Generic;
  uint16_t m_uReserved = 0u;
  std::string m_sProgramName{};
  std::vector<SShaderStageBlob> m_vctStages{};

  void Clear() noexcept
  {
    m_uSchemaVersion = kShaderBinarySchemaVersion;
    m_ePlatformTag = EPlatformTag::Generic;
    m_sProgramName.clear();
    m_vctStages.clear();
  }

  [[nodiscard]] const SShaderStageBlob* FindStage(EShaderBinaryStage _eStage) const noexcept;
  [[nodiscard]] bool IsValid() const noexcept;
};

struct ShaderBinaryTag
{
};

using ShaderBinaryHandle = core::containers::Handle<ShaderBinaryTag>;

class CShaderBinaryCodec final : public TBinaryAssetCodec<SShaderBinaryAsset>
{
public:
  explicit CShaderBinaryCodec(EPlatformTag _ePlatformTag = EPlatformTag::Generic);
  ~CShaderBinaryCodec() noexcept override = default;

  [[nodiscard]] bool EncodePayload(
      const SShaderBinaryAsset& _roShader,
      CBinaryWriter& _rWriter,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] bool DecodePayload(
      CBinaryReader& _rReader,
      const AssetBinaryHeader& _roHeader,
      SShaderBinaryAsset& _rOutShader,
      std::string* _pOutError = nullptr) const override;

  [[nodiscard]] static bool LoadFromVfsOrFile(
      std::string_view _svVirtualOrDiskPath,
      const vfs::CVirtualFileSystem* _pVfs,
      EPlatformTag _eRuntimePlatform,
      SShaderBinaryAsset& _rOutShader,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr,
      std::string* _pOutError = nullptr);
};

class CShaderBinaryLoader final : public IAssetLoader<SShaderBinaryAsset>
{
public:
  explicit CShaderBinaryLoader(
      EPlatformTag _eRuntimePlatform = EPlatformTag::Generic,
      const CAssetCodecRegistry* _pCodecRegistry = nullptr) noexcept;
  ~CShaderBinaryLoader() noexcept override = default;

  [[nodiscard]] bool Load(
      const AssetLoadContext& _roContext,
      SShaderBinaryAsset& _rOutShader) override;
  void Unload(SShaderBinaryAsset& _rShader) noexcept override;

private:
  EPlatformTag m_eRuntimePlatform = EPlatformTag::Generic;
  const CAssetCodecRegistry* m_pCodecRegistry = nullptr;
};

// Registers .texb and .shdb codecs for Generic and all open platform tags into _rCodecRegistry.
[[nodiscard]] bool RegisterPlatformBinaryCodecs(CAssetCodecRegistry& _rCodecRegistry);

// Registers .texb and .shdb loaders bound to _eRuntimePlatform into _rAssetManager.
[[nodiscard]] bool RegisterPlatformBinaryLoaders(
    CAssetManager& _rAssetManager,
    EPlatformTag _eRuntimePlatform,
    const CAssetCodecRegistry* _pCodecRegistry = nullptr);

} // namespace assets

ASSETS_BIND_HANDLE_TAG(assets::SShaderBinaryAsset, assets::ShaderBinaryTag)
ASSETS_BIND_COOKED_EXTENSION(assets::TextureAsset, assets::kExtTexBin)
ASSETS_BIND_COOKED_EXTENSION(assets::SShaderBinaryAsset, assets::kExtShaderBin)
