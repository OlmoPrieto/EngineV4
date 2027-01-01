#pragma once

#include "assets/AssetLoader.h"
#include "assets/AssetTypes.h"
#include "psy/ParticleSystemAsset.h"

namespace assets
{
class CAssetManager;
struct TextureAsset;
} // namespace assets

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace psy
{

static_assert(std::is_same_v<assets::AssetHandle<CParticleSystemAsset>, ParticleSystemAssetHandle>,
              "CParticleSystemAsset must bind directly to scene::ParticleEffectHandle.");
static_assert(std::is_default_constructible_v<CParticleSystemAsset>,
              "CParticleSystemAsset must be default-constructible for CAssetManager.");
static_assert(std::is_move_constructible_v<CParticleSystemAsset> &&
                  std::is_move_assignable_v<CParticleSystemAsset>,
              "CParticleSystemAsset must be movable for CAssetManager.");
static_assert(std::is_nothrow_destructible_v<CParticleSystemAsset>,
              "CParticleSystemAsset must be nothrow-destructible for CAssetManager.");

// Severity level of a structured .psy parse or validation diagnostic.
enum class EPsyDiagnosticSeverity : uint8_t
{
  Warning = 0u,
  Error = 1u
};

// Structured diagnostic reporting the offending JSON field path and human-readable reason.
struct SPsyDiagnostic
{
  EPsyDiagnosticSeverity m_eSeverity = EPsyDiagnosticSeverity::Error;
  std::string m_sField;
  std::string m_sReason;
};

// Context passed to the extensible expression compiler hook during .psy load/reload (F6-02c).
// Allows F6-02c to compile declarative expression strings into flat bytecode without modifying
// CPsyLoader's parse, validation, or hot-reload pipeline.
struct SPsyExpressionCompileContext
{
  const CChannelRegistry* m_pChannelRegistry = nullptr;
  const CParticleSystemAsset* m_pAsset = nullptr;
  std::string_view m_svExpressionName;
  std::string_view m_svExpressionSource;
  std::string_view m_svTargetChannel;
  uint16_t m_uSetIndex = kInvalidSetIndex;
  uint16_t m_uModuleIndex = kInvalidModuleIndex;
  EPsyModuleStage m_eStage = EPsyModuleStage::Updater;
};

// Output populated by an expression compiler hook during .psy load/reload.
struct SPsyExpressionCompileOutput
{
  std::vector<uint8_t> m_vctBytecode{};
  std::string m_sErrorReason;
  // Byte offset into the expression source where compilation failed (0xFFFFFFFF = unknown / n.a.).
  uint32_t m_uErrorOffset = 0xFFFFFFFFu;
};

// RTTI-free function-pointer expression compiler callback (zero std::function).
// Returning false rejects the .psy asset with an SPsyDiagnostic (triggering rollback on reload).
using PsyExpressionCompileFn = bool (*)(
    const SPsyExpressionCompileContext& _roContext,
    SPsyExpressionCompileOutput& _roOutResult,
    void* _pUserData);

// Optional stateful expression compiler interface for F6-02c (e.g. CExpressionCompiler).
class IPsyExpressionCompiler
{
public:
  virtual ~IPsyExpressionCompiler() noexcept = default;

  IPsyExpressionCompiler(const IPsyExpressionCompiler&) = delete;
  IPsyExpressionCompiler& operator=(const IPsyExpressionCompiler&) = delete;

  [[nodiscard]] virtual bool Compile(
      const SPsyExpressionCompileContext& _roContext,
      SPsyExpressionCompileOutput& _roOutResult) = 0;

protected:
  IPsyExpressionCompiler() noexcept = default;
  IPsyExpressionCompiler(IPsyExpressionCompiler&&) noexcept = default;
  IPsyExpressionCompiler& operator=(IPsyExpressionCompiler&&) noexcept = default;
};

// Bundled expression compilation hook configuration.
// Precedence: m_pCompiler (if non-null) -> m_pfncCompile (if non-null) -> store uncompiled source.
struct SPsyExpressionCompilerHook
{
  IPsyExpressionCompiler* m_pCompiler = nullptr;
  PsyExpressionCompileFn m_pfncCompile = nullptr;
  void* m_pUserData = nullptr;

  [[nodiscard]] bool IsBound() const noexcept
  {
    return (m_pCompiler != nullptr) || (m_pfncCompile != nullptr);
  }
};

// Options controlling .psy parsing, expression hook invocation, and failure fallback behaviour.
struct SPsyLoadOptions
{
  SPsyExpressionCompilerHook m_oExpressionCompiler{};

  // Optional AssetManager used to precalculate automatic alpha-mask particle cutouts (F6-03c)
  // for RenderModule:Sprite modules referencing loaded RGBA8 TextureAssets.
  const assets::CAssetManager* m_pTextureAssetManager = nullptr;

  // When true and parsing/validation fails, _roOutAsset is populated with a harmless valid
  // empty fallback asset (zero emission) while LoadFromFile/LoadFromJsonString still returns false.
  bool m_bAllowFallbackOnFailure = false;
};

// Structured load/validation outcome returned by CPsyLoader static helpers.
struct SPsyLoadResult
{
  bool m_bSuccess = false;
  std::vector<SPsyDiagnostic> m_vctDiagnostics{};

  [[nodiscard]] bool HasErrors() const noexcept
  {
    for (const SPsyDiagnostic& roDiag : m_vctDiagnostics)
    {
      if (roDiag.m_eSeverity == EPsyDiagnosticSeverity::Error)
      {
        return true;
      }
    }
    return false;
  }

  void Clear() noexcept
  {
    m_bSuccess = false;
    m_vctDiagnostics.clear();
  }
};

// Modular ".psy" JSON particle system loader implementing assets::IAssetLoader<CParticleSystemAsset>.
//
// Design & safety invariants:
// - Backed privately by nlohmann::json in PsyLoader.cpp (zero JSON headers or types leaked here,
//   exception-free, RTTI-free, zero Vulkan/Metal/RHI coupling).
// - Fault-tolerant validation: verifies schemaVersion == 1, JSON types, finite numeric ranges,
//   valid channel namespace prefixes ("System.", "Set.", "Particle."), LUT keyframes (including
//   linear HDR RGB > 1.0), LUT name references, event source set indices, and invokes the
//   extensible F6-02c expression compiler hook on every declared expression.
// - Never crashes or triggers fatal asserts on malformed/corrupt .psy inputs: builds into a
//   temporary CParticleSystemAsset and only commits to _roOutAsset on full validation success.
// - Thread-safe Load(): safe to run concurrently on CJobSystem workers via CAssetManager::LoadAsync
//   and CAssetManager::ReloadAsync.
//
// Declarative .psy JSON Schema (version 1):
// {
//   "schemaVersion": 1,
//   "name": "FireEffect",
//   "system": {
//     "duration": 5.0,
//     "loop": true,
//     "simulationSpace": "World",
//     "stopPolicy": "Complete",
//     "baseSeed": 12345,
//     "deterministicSeed": true,
//     "boundsMode": "Dynamic",
//     "bounds": { "min": [-1.0, -1.0, -1.0], "max": [1.0, 1.0, 1.0] }, // alias: "fixedBounds"
//     "dynamicBoundsPadding": 0.0,
//     "cullPolicy": "SkipRenderOnly", // "SkipRenderOnly" | "PauseSimulation" | "AlwaysSimulateAndRender"
//     "maxSubEmitterDepth": 4,
//     "warmupTime": 0.0,              // optional system-level alias for clock.warmupTime
//     "warmupStep": 0.0166667,        // optional system-level alias for clock.warmupStepDeltaTime
//     "clock": {
//       "timeMode": "Scaled",
//       "useFixedStep": false,
//       "fixedDeltaTime": 0.0166667,
//       "maxDeltaTime": 0.1,
//       "maxFixedSteps": 4,
//       "warmupTime": 0.0,
//       "warmupStepDeltaTime": 0.0166667, // alias: "warmupStep"
//       "maxWarmupSteps": 256
//     }
//   },
//   "customChannels": [
//     { "name": "Particle.Heat", "type": "Float32", "default": 1.0 }
//   ],
//   "curves": [
//     {
//       "name": "SizeOverLife",
//       "sampleCount": 64,
//       "keyframes": [
//         { "time": 0.0, "value": 0.2, "interp": "Linear" },
//         { "time": 1.0, "value": 1.5, "interp": "SmoothStep" }
//       ]
//     }
//   ],
//   "gradients": [
//     {
//       "name": "FireHdrColor",
//       "sampleCount": 64,
//       "keyframes": [
//         { "time": 0.0, "color": [4.5, 2.0, 0.4, 1.0], "interp": "Linear" },
//         { "time": 1.0, "color": [0.2, 0.05, 0.02, 0.0], "interp": "Linear" }
//       ]
//     }
//   ],
//   "sets": [
//     {
//       "name": "Flames",
//       "maxParticles": 256,
//       "eventBufferCapacity": 64,
//       "compactionMode": "OverwriteAndPop",
//       "overflowPolicy": "DropNew",
//       "eventOverflowPolicy": "OverwriteOldest",
//       "duration": 5.0,
//       "startDelay": 0.0,
//       "loop": true,
//       "simulationSpace": "World",
//       "stopPolicy": "Complete",
//       "boundsMode": "Dynamic",
//       "bounds": { "min": [-1.0, -1.0, -1.0], "max": [1.0, 1.0, 1.0] }, // alias: "fixedBounds"
//       "boundsPadding": 0.5,
//       "emitBirthEvents": false,
//       "emitDeathEvents": false,
//       "emitLocationEvents": false,
//       "locationEventInterval": 0.0,
//       "maxLocationEventsPerStep": 64,
//       "constantSpawnRate": 40.0,
//       "initialBurstCount": 8,
//       "simChunkSize": 128,
//       "streamSalt": 0,
//       "channels": ["Particle.Age", "Particle.Lifetime", "Particle.Pos", "Particle.Vel", "Particle.Color"],
//       "eventHandlers": [ // alias: "subEmitters"
//         {
//           "sourceSet": "Flames",
//           "eventType": "Death", // "Birth" | "Death" | "Location" | "Collision" | "Custom"
//           "spawnCountMin": 4,
//           "spawnCountMax": 8,
//           "spawnProbability": 1.0,
//           "inheritPosition": true,
//           "inheritVelocityFactor": 0.5,
//           "inheritColor": false,
//           "inheritRibbonId": false,
//           "maxEventsPerStep": 64,
//           "maxSpawnsPerStep": 256
//         }
//       ],
//       "modules": [
//         {
//           "stage": "Updater",
//           "type": "ColorOverLife",
//           "targetChannel": "Particle.Color",
//           "lutName": "FireHdrColor"
//         },
//         {
//           "stage": "Updater",
//           "type": "Expression",
//           "targetChannel": "Particle.SizeX",
//           "expression": "lerp(0.2, 1.5, Particle.Age / Particle.Lifetime)"
//         }
//       ]
//     }
//   ]
// }
class CPsyLoader final : public assets::IAssetLoader<CParticleSystemAsset>
{
public:
  CPsyLoader() noexcept = default;
  explicit CPsyLoader(SPsyExpressionCompilerHook _oCompilerHook) noexcept;
  ~CPsyLoader() noexcept override = default;

  // Configures the extensible expression compiler hook invoked during Load().
  // Must be set on the main thread when no async .psy loads are in flight.
  void SetExpressionCompiler(SPsyExpressionCompilerHook _oCompilerHook) noexcept;

  [[nodiscard]] const SPsyExpressionCompilerHook& GetExpressionCompiler() const noexcept
  {
    return m_oCompilerHook;
  }

  // assets::IAssetLoader<CParticleSystemAsset> contract.
  [[nodiscard]] bool Load(
      const assets::AssetLoadContext& _rContext,
      CParticleSystemAsset& _rOutAsset) override;

  // Propagates and monotonically increments m_uContentVersion on every successful hot-reload swap.
  void OnBeforeHotSwap(
      CParticleSystemAsset& _rOldAsset,
      CParticleSystemAsset& _rNewAsset) noexcept override;

  void Unload(CParticleSystemAsset& _rAsset) noexcept override;

  // Thread-safe copy of diagnostics recorded by the most recent Load() call.
  [[nodiscard]] std::vector<SPsyDiagnostic> GetLastDiagnostics() const;
  void ClearLastDiagnostics() noexcept;

  // Loads, parses, pre-bakes LUTs, invokes expression hook, and validates a ".psy" file from disk.
  // On failure, leaves _roOutAsset unchanged (or populates safe fallback if m_bAllowFallbackOnFailure)
  // and records structured field/reason diagnostics into _pOutResult.
  [[nodiscard]] static bool LoadFromFile(
      std::string_view _svFilePath,
      CParticleSystemAsset& _roOutAsset,
      SPsyLoadResult* _pOutResult = nullptr,
      const SPsyLoadOptions& _roOptions = {});

  // Parses, pre-bakes LUTs, invokes expression hook, and validates an in-memory ".psy" JSON document.
  // On failure, leaves _roOutAsset unchanged (or populates safe fallback if m_bAllowFallbackOnFailure)
  // and records structured field/reason diagnostics into _pOutResult.
  [[nodiscard]] static bool LoadFromJsonString(
      std::string_view _svJsonText,
      CParticleSystemAsset& _roOutAsset,
      SPsyLoadResult* _pOutResult = nullptr,
      const SPsyLoadOptions& _roOptions = {});

  // Populates a minimal, valid, zero-emission fallback asset safe to instantiate without crashes.
  static void PopulateSafeFallbackAsset(CParticleSystemAsset& _roOutAsset) noexcept;

  // Precomputes a conservative convex cutout polygon from a loaded RGBA8 TextureAsset's base mip
  // alpha mask (F6-03c). Falls back automatically to the 4-vertex unit quad for non-RGBA8,
  // opaque, or empty textures.
  [[nodiscard]] static SPsyCutoutPolygon ComputeCutoutFromTextureAsset(
      const assets::TextureAsset& _roTexture,
      const SPsyCutoutBuildConfig& _roConfig = {},
      SPsyCutoutBuildResult* _pOutResult = nullptr) noexcept;

  // Precomputes automatic alpha-mask cutouts for all declarative RenderModule:Sprite modules in
  // _roAsset that enable auto-cutout and reference a loaded TextureAsset in _roAssetManager.
  // Returns the number of modules whose cutout polygon was baked.
  static uint32_t BakeAutoCutouts(
      CParticleSystemAsset& _roAsset,
      const assets::CAssetManager& _roAssetManager) noexcept;

private:
  SPsyExpressionCompilerHook m_oCompilerHook{};
  mutable std::mutex m_oDiagnosticsMutex;
  std::vector<SPsyDiagnostic> m_vctLastDiagnostics{};
};

using PsyLoader = CPsyLoader;

} // namespace psy
