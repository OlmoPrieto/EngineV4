#pragma once

#include "assets/BinaryContainer.h"
#include "assets/MeshAsset.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cooker
{

// Monotonic tool version baked into incremental cache entries (F8-02a).
// Bumping kCookerToolVersion invalidates stale cooked outputs deterministically.
inline constexpr uint32_t kCookerToolVersion = 0x00080001u; // v8.0.1 (Fase 8)

inline constexpr std::string_view kDefaultCookedRootDirName = "cooked";
inline constexpr std::string_view kGenericCookedSubdirName  = "generic";
inline constexpr std::string_view kDefaultCacheFileName     = "cook_cache.bin";

// Canonical open target identifiers accepted by --target <id> and --pack <id> (F8-02b / F8-03a).
inline constexpr std::string_view kTargetIdPcVulkan      = "pc-vulkan";
inline constexpr std::string_view kTargetIdAndroidVulkan = "android-vulkan";
inline constexpr std::string_view kTargetIdQuestVulkan   = "quest-vulkan";
inline constexpr std::string_view kTargetIdIosMetal      = "ios-metal";

// Separates shared platform-agnostic outputs (cooked/generic/) from target-specific outputs (cooked/<target>/).
enum class ECookDomain : uint8_t
{
  Generic = 0u,
  PlatformTarget = 1u
};

// Per-asset execution outcome reported by CCookerPipeline.
enum class ECookItemStatus : uint8_t
{
  Cooked = 0u,
  UpToDateSkipped,
  Failed,
  SkippedUnsupported
};

// Diagnostic severity emitted during cooking or output validation.
enum class ECookSeverity : uint8_t
{
  Info = 0u,
  Warning,
  Error
};

struct SCookDiagnostic
{
  ECookSeverity m_eSeverity = ECookSeverity::Info;
  std::string m_sSourceVirtualPath{};
  std::string m_sTargetId{};
  std::string m_sMessage{};
};

// Source mount root scanned by engine_cooker (e.g. engine "assets/" + project "games/template_game/").
struct SCookSourceRoot
{
  std::string m_sPhysicalRootPath{};
  std::string m_sVirtualPrefix{};
  bool m_bIsGameProjectRoot = false;
};

// Parsed CLI configuration for standalone `engine_cooker` executable (F8-02a & F8-03a).
struct SCookerCliOptions
{
  std::string m_sEngineRootPath{};               // --engine-root <dir> (auto-detected if empty)
  std::string m_sGameProjectPath{};              // --game <project_dir> (cooks engine + game assets)
  std::string m_sOutputCookedRoot = "cooked";    // --output <cooked_dir>
  std::vector<std::string> m_vctTargetIds{};     // --target <pc-vulkan|android-vulkan|quest-vulkan|ios-metal|all|...>
  std::vector<std::string> m_vctPackTargetIds{}; // --pack <target> (F8-03a .pak generation)
  std::string m_sPakCompression = "lz4";         // --compression <none|lz4|zstd>
  uint32_t m_uWorkerThreads = 0u;                // --jobs <N> (0 = hardware concurrency via CJobSystem)
  bool m_bCookGeneric = true;                    // --no-generic disables cooked/generic/ pass
  bool m_bForceRebuild = false;                  // --force ignores incremental cache
  bool m_bOptimizeMeshVertexCache = true;        // Post-transform vertex cache + fetch reorder for .meshb
  bool m_bValidateOutputs = true;                // Re-opens every emitted container to verify header & XXHash64
  bool m_bVerbose = false;                       // --verbose
  bool m_bShowHelp = false;                      // --help / -h
};

// Parses command-line arguments into _rOutOptions (exception-free; writes human-readable error on failure).
[[nodiscard]] bool ParseCookerCliArgs(
    int _iArgc,
    const char* const* _ppArgv,
    SCookerCliOptions& _rOutOptions,
    std::string* _pOutError = nullptr);

// Formats CLI usage text for `engine_cooker --help`.
[[nodiscard]] std::string BuildCookerCliUsageText();

// Telemetry counters produced by a cooking session.
struct SCookSessionStats
{
  uint32_t m_uDiscoveredSourceFiles = 0u;
  uint32_t m_uGenericCookedCount = 0u;
  uint32_t m_uGenericSkippedUpToDateCount = 0u;
  uint32_t m_uPlatformCookedCount = 0u;
  uint32_t m_uPlatformSkippedUpToDateCount = 0u;
  uint32_t m_uFailedCount = 0u;
  uint32_t m_uValidatedArtifactCount = 0u;
  uint32_t m_uBuiltPakCount = 0u;
  uint64_t m_uTotalOutputBytes = 0ull;
  double m_dElapsedSeconds = 0.0;

  void Reset() noexcept
  {
    *this = SCookSessionStats{};
  }
};

// Post-transform GPU vertex cache & vertex-fetch optimizer applied when cooking MeshAsset -> .meshb (F8-02a).
// Uses a deterministic Forsyth-style linear-speed LRU score model per submesh without altering visual geometry.
struct SMeshVertexCacheStats
{
  float m_fAcMrBefore = 0.0f; // Average Cache Miss Ratio before optimization (FIFO/LRU 32-entry cache)
  float m_fAcMrAfter = 0.0f;  // Average Cache Miss Ratio after optimization
};

void OptimizeMeshVertexCache(
    assets::MeshAsset& _rInOutMesh,
    SMeshVertexCacheStats* _pOutStats = nullptr);

} // namespace cooker
