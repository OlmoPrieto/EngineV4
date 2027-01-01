#pragma once

#include "assets/BinaryContainer.h"
#include "assets/TextureAsset.h"
#include "assets/codecs/PlatformBinaryCodecs.h"
#include "cooker/CookerPipeline.h"
#include "cooker/CookerTypes.h"
#include "cooker/IAssetCooker.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// ============================================================================
// F8-02b — Open Platform Cooker Targets (PC, Android, Meta Quest, iOS)
// ============================================================================
// Concrete IPlatformCookerTarget implementations writing standard containers
// (.texb and .shdb) into `cooked/<target>/`:
// - `pc-vulkan`      (EPlatformTag::PC_Vulkan):      Mipmapped BC7  + GLSL -> SPIR-V
// - `android-vulkan` (EPlatformTag::Android_Vulkan): Mipmapped ASTC + GLSL -> SPIR-V
// - `quest-vulkan`   (EPlatformTag::Quest_Vulkan):   Mipmapped ASTC + GLSL -> SPIR-V
// - `ios-metal`      (EPlatformTag::iOS_Metal):      Mipmapped ASTC (any host) +
//                                                    MSL -> .metallib on macOS/CI,
//                                                    with deterministic MslSourceFallback
//                                                    on Windows/Linux hosts.
// ============================================================================

namespace cooker
{

// Quality vs cook-speed preset for offline block compression (BC7 / ASTC).
enum class ETextureCompressionQuality : uint8_t
{
  Fast = 0u,
  Balanced = 1u,
  Production = 2u
};

struct SPlatformTextureCookConfig
{
  assets::ETexturePixelFormat m_eCompressedColorFormat = assets::ETexturePixelFormat::BC7;
  assets::ETexturePixelFormat m_eCompressedNormalFormat = assets::ETexturePixelFormat::BC7;
  assets::ETexturePixelFormat m_eCompressedSdfAtlasFormat = assets::ETexturePixelFormat::BC7;
  ETextureCompressionQuality m_eQuality = ETextureCompressionQuality::Balanced;
  uint32_t m_uMaxTextureDimension = 4096u;
  bool m_bGenerateMipmaps = true;
  bool m_bGenerateMipsForSdfAtlases = true;
};

struct SPlatformShaderCookConfig
{
  bool m_bOptimizeBytecode = true;
  bool m_bStripDebugInfo = true;
  bool m_bAllowMslSourceFallbackOnNonAppleHost = true;
  bool m_bForceMslSourceFallback = false; // Deterministic unit-test override simulating Windows/Linux host
};

// Shared deterministic texture & shader compilation helpers used by open platform targets.
[[nodiscard]] bool CompressTextureAssetForPlatform(
    const assets::TextureAsset& _roSourceRgbaTexture,
    assets::ETexturePixelFormat _eTargetFormat,
    ETextureCompressionQuality _eQuality,
    bool _bGenerateMipmaps,
    assets::TextureAsset& _rOutCompressedTexture,
    std::string* _pOutError = nullptr);

[[nodiscard]] bool CompileVulkanGlslStageToSpirV(
    std::string_view _svGlslSource,
    std::string_view _svSourceDebugName,
    assets::EShaderBinaryStage _eStage,
    const SPlatformShaderCookConfig& _roConfig,
    std::vector<uint8_t>& _rvctOutSpirvBytes,
    std::string* _pOutError = nullptr);

[[nodiscard]] bool CompileMetalMslToStageBlob(
    std::string_view _svMslSource,
    std::string_view _svSourceDebugName,
    std::string_view _svEntryPoint,
    assets::EShaderBinaryStage _eStage,
    const SPlatformShaderCookConfig& _roConfig,
    assets::SShaderStageBlob& _rOutStageBlob,
    std::string* _pOutError = nullptr);

// Base implementation shared by open Vulkan/Metal platform targets.
class COpenPlatformCookerTargetBase : public IPlatformCookerTarget
{
public:
  COpenPlatformCookerTargetBase(
      std::string _sTargetId,
      assets::EPlatformTag _ePlatformTag,
      SPlatformTextureCookConfig _oTexConfig,
      SPlatformShaderCookConfig _oShaderConfig);

  ~COpenPlatformCookerTargetBase() noexcept override = default;

  [[nodiscard]] std::string_view GetTargetId() const noexcept final
  {
    return m_sTargetId;
  }

  [[nodiscard]] assets::EPlatformTag GetPlatformTag() const noexcept final
  {
    return m_ePlatformTag;
  }

  [[nodiscard]] uint64_t GetTargetOptionsHash() const noexcept override;

  [[nodiscard]] bool SupportsPlatformAsset(
      std::string_view _svNormalizedVirtualPath,
      std::string_view _svNormalizedExtension) const noexcept override;

  void PlanPlatformOutputs(
      std::string_view _svNormalizedSourceVirtualPath,
      std::string_view _svNormalizedExtension,
      std::vector<SPlannedPlatformOutput>& _rvctOutPlanned) const override;

  [[nodiscard]] const SPlatformTextureCookConfig& GetTextureConfig() const noexcept
  {
    return m_oTextureConfig;
  }

  [[nodiscard]] const SPlatformShaderCookConfig& GetShaderConfig() const noexcept
  {
    return m_oShaderConfig;
  }

  void SetShaderConfig(const SPlatformShaderCookConfig& _roConfig) noexcept
  {
    m_oShaderConfig = _roConfig;
  }

protected:
  [[nodiscard]] bool CookTextureToArtifact(
      const SCookJobContext& _roCtx,
      SCookOutputArtifact& _rOutArtifact,
      std::string* _pOutError) const;

  std::string m_sTargetId{};
  assets::EPlatformTag m_ePlatformTag = assets::EPlatformTag::Generic;
  SPlatformTextureCookConfig m_oTextureConfig{};
  SPlatformShaderCookConfig m_oShaderConfig{};
};

// 1. `pc-vulkan` -> BC7 mipmapped textures/SDF atlases + SPIR-V shaders.
class CPcVulkanCookerTarget final : public COpenPlatformCookerTargetBase
{
public:
  explicit CPcVulkanCookerTarget(
      ETextureCompressionQuality _eQuality = ETextureCompressionQuality::Balanced);
  ~CPcVulkanCookerTarget() noexcept override = default;

  [[nodiscard]] bool CookPlatformAsset(
      const SCookJobContext& _roCtx,
      std::vector<SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const override;
};

// 2. `android-vulkan` -> ASTC mipmapped textures/SDF atlases + SPIR-V shaders.
class CAndroidVulkanCookerTarget final : public COpenPlatformCookerTargetBase
{
public:
  explicit CAndroidVulkanCookerTarget(
      assets::ETexturePixelFormat _eAstcBlockFormat = assets::ETexturePixelFormat::ASTC_6x6,
      ETextureCompressionQuality _eQuality = ETextureCompressionQuality::Balanced);
  ~CAndroidVulkanCookerTarget() noexcept override = default;

  [[nodiscard]] bool CookPlatformAsset(
      const SCookJobContext& _roCtx,
      std::vector<SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const override;
};

// 3. `quest-vulkan` (Meta Quest / XR) -> ASTC mipmapped textures/SDF atlases + SPIR-V shaders.
class CQuestVulkanCookerTarget final : public COpenPlatformCookerTargetBase
{
public:
  explicit CQuestVulkanCookerTarget(
      assets::ETexturePixelFormat _eAstcBlockFormat = assets::ETexturePixelFormat::ASTC_4x4,
      ETextureCompressionQuality _eQuality = ETextureCompressionQuality::Balanced);
  ~CQuestVulkanCookerTarget() noexcept override = default;

  [[nodiscard]] bool CookPlatformAsset(
      const SCookJobContext& _roCtx,
      std::vector<SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const override;
};

// 4. `ios-metal` -> ASTC mipmapped textures/SDF atlases (any host) + .metallib (or MSL source fallback).
class CIosMetalCookerTarget final : public COpenPlatformCookerTargetBase
{
public:
  explicit CIosMetalCookerTarget(
      assets::ETexturePixelFormat _eAstcBlockFormat = assets::ETexturePixelFormat::ASTC_6x6,
      ETextureCompressionQuality _eQuality = ETextureCompressionQuality::Balanced,
      bool _bForceMslFallback = false);
  ~CIosMetalCookerTarget() noexcept override = default;

  [[nodiscard]] bool CookPlatformAsset(
      const SCookJobContext& _roCtx,
      std::vector<SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const override;
};

// Registers pc-vulkan, android-vulkan, quest-vulkan, and ios-metal targets into _rCookerRegistry
// and ensures platform binary codecs (.texb, .shdb) are registered in _rCodecRegistry.
[[nodiscard]] bool RegisterOpenPlatformCookerTargets(
    CCookerRegistry& _rCookerRegistry,
    assets::CAssetCodecRegistry& _rCodecRegistry,
    ETextureCompressionQuality _eQuality = ETextureCompressionQuality::Balanced);

} // namespace cooker
