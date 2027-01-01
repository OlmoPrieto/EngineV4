#pragma once

#include "assets/AssetCodecRegistry.h"
#include "core/jobs/JobSystem.h"
#include "cooker/CookCacheManifest.h"
#include "cooker/CookerTypes.h"
#include "cooker/IAssetCooker.h"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace cooker
{

// Optional bridge allowing `engine_cooker --pack <target>` (F8-03a) to package
// `cooked/generic/` + `cooked/<target>/` into a single `<game>_<target>.pak`
// without coupling F8-02a's core pipeline directly to the VFS archive module.
class IPakPackagerHook
{
public:
  virtual ~IPakPackagerHook() noexcept = default;

  [[nodiscard]] virtual bool BuildTargetPak(
      std::string_view _svGenericCookedDir,
      std::string_view _svTargetCookedDir,
      std::string_view _svOutputPakFilePath,
      assets::EPlatformTag _ePlatformTag,
      std::string_view _svCompressionCodec,
      uint64_t* _puOutPakBytes = nullptr,
      std::string* _pOutError = nullptr) const = 0;
};

// Modular registry holding all platform-agnostic cookers and extensible platform targets (F8-02a).
class CCookerRegistry
{
public:
  CCookerRegistry() = default;
  ~CCookerRegistry() noexcept = default;

  CCookerRegistry(const CCookerRegistry&) = delete;
  CCookerRegistry& operator=(const CCookerRegistry&) = delete;

  CCookerRegistry(CCookerRegistry&&) noexcept = default;
  CCookerRegistry& operator=(CCookerRegistry&&) noexcept = default;

  bool RegisterGenericCooker(std::unique_ptr<IGenericAssetCooker> _pCooker);
  bool RegisterPlatformTarget(std::unique_ptr<IPlatformCookerTarget> _pTarget);
  void Clear() noexcept;

  [[nodiscard]] const IGenericAssetCooker* FindGenericCooker(
      std::string_view _svNormalizedVirtualPath,
      std::string_view _svNormalizedExtension) const noexcept;

  [[nodiscard]] const IPlatformCookerTarget* FindPlatformTarget(
      std::string_view _svTargetId) const noexcept;

  [[nodiscard]] const std::vector<std::unique_ptr<IGenericAssetCooker>>& GetGenericCookers() const noexcept
  {
    return m_vctGenericCookers;
  }

  [[nodiscard]] const std::vector<std::unique_ptr<IPlatformCookerTarget>>& GetPlatformTargets() const noexcept
  {
    return m_vctPlatformTargets;
  }

private:
  std::vector<std::unique_ptr<IGenericAssetCooker>> m_vctGenericCookers{};
  std::vector<std::unique_ptr<IPlatformCookerTarget>> m_vctPlatformTargets{};
};

// Registers all built-in generic cookers (.meshb, .skelb, .animb, .matb, .psyb, .sceneb,
// .prefabb, .fontb, .audiob, game.bin, .inputb) into _rRegistry and _rCodecRegistry.
[[nodiscard]] bool RegisterBuiltInGenericCookers(
    CCookerRegistry& _rCookerRegistry,
    assets::CAssetCodecRegistry& _rCodecRegistry);

// Validates a serialized binary container buffer (64B AssetBinaryHeader, expected type/platform,
// chunk bounds, alignment, and XXHash64 checksum). Used by `engine_cooker` output verification.
[[nodiscard]] bool VerifyCookedContainerBytes(
    const uint8_t* _pData,
    size_t _uSizeBytes,
    assets::BinaryAssetTypeId _uExpectedTypeId,
    assets::EPlatformTag _eExpectedPlatformTag,
    uint32_t _uExpectedSchemaVersion,
    std::string* _pOutError = nullptr) noexcept;

// ============================================================================
// CCookerPipeline — Incremental Multi-Threaded Asset Cooking Orchestrator
// ============================================================================
// Strictly separates outputs into:
// - `<output>/generic/<virtual_path>`  (EPlatformTag::Generic, shared across all targets)
// - `<output>/<target>/<virtual_path>` (Platform-tagged textures, atlases, shaders)
// - `<output>/cook_cache.bin`          (Incremental dependency & schema manifest)
class CCookerPipeline
{
public:
  CCookerPipeline() = default;
  ~CCookerPipeline() noexcept = default;

  CCookerPipeline(const CCookerPipeline&) = delete;
  CCookerPipeline& operator=(const CCookerPipeline&) = delete;

  void SetPakPackagerHook(const IPakPackagerHook* _pPakHook) noexcept
  {
    m_pPakHook = _pPakHook;
  }

  [[nodiscard]] CCookerRegistry& GetRegistry() noexcept
  {
    return m_oRegistry;
  }

  [[nodiscard]] const CCookerRegistry& GetRegistry() const noexcept
  {
    return m_oRegistry;
  }

  [[nodiscard]] assets::CAssetCodecRegistry& GetCodecRegistry() noexcept
  {
    return m_oCodecRegistry;
  }

  [[nodiscard]] const assets::CAssetCodecRegistry& GetCodecRegistry() const noexcept
  {
    return m_oCodecRegistry;
  }

  // Discovers source roots from --engine-root and --game <project_path> (reading game.json when present).
  [[nodiscard]] static bool ResolveSourceRoots(
      const SCookerCliOptions& _roOptions,
      std::vector<SCookSourceRoot>& _rvctOutRoots,
      std::string* _pOutGameId = nullptr,
      std::string* _pOutError = nullptr);

  // Runs a full incremental (or --force) cook session and optional --pack pass.
  [[nodiscard]] bool ExecuteSession(
      const SCookerCliOptions& _roOptions,
      SCookSessionStats* _pOutStats = nullptr,
      std::vector<SCookDiagnostic>* _pvctOutDiagnostics = nullptr);

private:
  CCookerRegistry m_oRegistry{};
  assets::CAssetCodecRegistry m_oCodecRegistry{};
  CCookCacheManifest m_oCacheManifest{};
  const IPakPackagerHook* m_pPakHook = nullptr;
};

} // namespace cooker
