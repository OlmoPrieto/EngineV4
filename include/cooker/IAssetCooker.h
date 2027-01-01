#pragma once

#include "assets/AssetCodecRegistry.h"
#include "assets/AssetTypes.h"
#include "assets/BinaryContainer.h"
#include "cooker/CookerTypes.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cooker
{

// Single cooked binary output emitted by an asset cooker (note: one source .glb/.fbx may emit
// multiple generic artifacts: <stem>.meshb + <stem>.skelb + <stem>.animb).
struct SCookOutputArtifact
{
  std::string m_sOutputVirtualPath{}; // Normalized virtual path inside cooked/<domain>/ (e.g. "meshes/hero.meshb")
  assets::BinaryAssetTypeId m_uBinaryTypeId = assets::kInvalidBinaryAssetTypeId;
  uint32_t m_uSchemaVersion = 1u;
  assets::EPlatformTag m_ePlatformTag = assets::EPlatformTag::Generic;
  std::vector<uint8_t> m_vctContainerBytes{};
};

// Context passed to IGenericAssetCooker and IPlatformCookerTarget during a cook job (thread-safe).
struct SCookJobContext
{
  std::string_view m_svSourcePhysicalPath{};
  std::string_view m_svSourceVirtualPath{};
  std::string_view m_svSourceExtension{};
  assets::AssetID m_uSourceAssetId = assets::kInvalidAssetID;
  const assets::CAssetCodecRegistry* m_pCodecRegistry = nullptr;
  bool m_bOptimizeMeshVertexCache = true;

  // Resolves a sibling/referenced virtual asset path to its physical source path on disk (if present)
  // and automatically records it as a transitive dependency for incremental cache invalidation.
  using ResolveDependencyFn = bool (*)(
      void* _pUserData,
      std::string_view _svDependencyVirtualPath,
      std::string& _rsOutPhysicalPath);

  ResolveDependencyFn m_pfncResolveDependency = nullptr;
  void* m_pDependencyUserData = nullptr;

  [[nodiscard]] bool ResolveAndTrackDependency(
      std::string_view _svDependencyVirtualPath,
      std::string& _rsOutPhysicalPath) const
  {
    if (m_pfncResolveDependency == nullptr)
    {
      return false;
    }
    return m_pfncResolveDependency(
        m_pDependencyUserData,
        _svDependencyVirtualPath,
        _rsOutPhysicalPath);
  }
};

// ============================================================================
// IGenericAssetCooker — Platform-Independent Source -> cooked/generic/ Cooker
// ============================================================================
// Transforms authoring assets (.obj/.gltf/.glb/.fbx, .mat, .psy, .scene, .prefab,
// .font, .wav/.ogg/.mp3/.flac, game.json, default_bindings.json) into
// EPlatformTag::Generic binary containers inside `cooked/generic/`.
class IGenericAssetCooker
{
public:
  virtual ~IGenericAssetCooker() noexcept = default;

  IGenericAssetCooker(const IGenericAssetCooker&) = delete;
  IGenericAssetCooker& operator=(const IGenericAssetCooker&) = delete;

  [[nodiscard]] virtual std::string_view GetCookerName() const noexcept = 0;

  // Returns true if this cooker handles _svNormalizedExtension (or exact filename like "game.json").
  [[nodiscard]] virtual bool SupportsSourceAsset(
      std::string_view _svNormalizedVirtualPath,
      std::string_view _svNormalizedExtension) const noexcept = 0;

  // Enumerates the expected cooked output virtual paths & schema metadata for incremental up-to-date
  // checking BEFORE reading/parsing the heavy source file whenever possible.
  struct SPlannedGenericOutput
  {
    std::string m_sOutputVirtualPath{};
    assets::BinaryAssetTypeId m_uBinaryTypeId = assets::kInvalidBinaryAssetTypeId;
    uint32_t m_uSchemaVersion = 1u;
  };

  virtual void PlanOutputs(
      std::string_view _svNormalizedSourceVirtualPath,
      std::string_view _svNormalizedExtension,
      std::vector<SPlannedGenericOutput>& _rvctOutPlanned) const = 0;

  // Executes source import, offline optimizations (mesh vertex cache, PSY LUT/bytecode/cutout baking),
  // and binary serialization into one or more standard AssetBinaryHeader containers.
  [[nodiscard]] virtual bool CookGenericAsset(
      const SCookJobContext& _roCtx,
      std::vector<SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const = 0;

protected:
  IGenericAssetCooker() noexcept = default;
};

// ============================================================================
// IPlatformCookerTarget — Extensible Platform-Specific Cooker Plugin (F8-02a/b)
// ============================================================================
// Decouples platform-dependent cooking (`cooked/<target>/`, such as BC7/ASTC
// texture compression and SPIR-V / .metallib / console proprietary shader
// compilation) from the cooker core. New targets or NDA console SDK plugins
// register an IPlatformCookerTarget instance without modifying CCookerPipeline.
class IPlatformCookerTarget
{
public:
  virtual ~IPlatformCookerTarget() noexcept = default;

  IPlatformCookerTarget(const IPlatformCookerTarget&) = delete;
  IPlatformCookerTarget& operator=(const IPlatformCookerTarget&) = delete;

  // Canonical CLI target identifier (e.g. "pc-vulkan", "android-vulkan", "quest-vulkan", "ios-metal").
  [[nodiscard]] virtual std::string_view GetTargetId() const noexcept = 0;

  // Binary container EPlatformTag stamped into all artifacts produced by this target.
  [[nodiscard]] virtual assets::EPlatformTag GetPlatformTag() const noexcept = 0;

  // Deterministic hash of target-specific compression/compiler flags for incremental cache invalidation.
  [[nodiscard]] virtual uint64_t GetTargetOptionsHash() const noexcept
  {
    return 0ull;
  }

  // Returns true if this target cooks _svNormalizedVirtualPath into `cooked/<target>/`
  // (e.g. textures, SDF/MSDF font atlas images, and GLSL/MSL shader sources).
  [[nodiscard]] virtual bool SupportsPlatformAsset(
      std::string_view _svNormalizedVirtualPath,
      std::string_view _svNormalizedExtension) const noexcept = 0;

  struct SPlannedPlatformOutput
  {
    std::string m_sOutputVirtualPath{};
    assets::BinaryAssetTypeId m_uBinaryTypeId = assets::kInvalidBinaryAssetTypeId;
    uint32_t m_uSchemaVersion = 1u;
  };

  virtual void PlanPlatformOutputs(
      std::string_view _svNormalizedSourceVirtualPath,
      std::string_view _svNormalizedExtension,
      std::vector<SPlannedPlatformOutput>& _rvctOutPlanned) const = 0;

  // Cooks a platform-specific source asset into one or more tagged AssetBinaryHeader containers.
  [[nodiscard]] virtual bool CookPlatformAsset(
      const SCookJobContext& _roCtx,
      std::vector<SCookOutputArtifact>& _rvctOutArtifacts,
      std::string* _pOutError = nullptr) const = 0;

protected:
  IPlatformCookerTarget() noexcept = default;
};

} // namespace cooker
