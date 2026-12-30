#include "assets/AssetManager.h"
#include "core/jobs/JobSystem.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/PsyExpression.h"
#include "psy/PsyHotReloader.h"
#include "psy/PsyLoader.h"
#include "psy/PsyLut.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{

struct STempDirGuard
{
  std::filesystem::path m_oPath;

  explicit STempDirGuard(const std::string& _rsSuffix)
  {
    const auto uNow = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    std::error_code oEc{};
    m_oPath = std::filesystem::temp_directory_path(oEc) /
              ("enginev4_psy_test_" + _rsSuffix + "_" + std::to_string(uNow));
    std::filesystem::create_directories(m_oPath, oEc);
  }

  ~STempDirGuard()
  {
    std::error_code oEc{};
    std::filesystem::remove_all(m_oPath, oEc);
  }
};

bool WriteTextFile(const std::filesystem::path& _roPath, const std::string& _rsContent)
{
  std::ofstream oOut(_roPath, std::ios::binary | std::ios::trunc);
  if (!oOut.is_open())
  {
    return false;
  }
  oOut.write(_rsContent.data(), static_cast<std::streamsize>(_rsContent.size()));
  oOut.flush();
  return oOut.good();
}

void BumpFileTimestamp(const std::filesystem::path& _roPath, int _iSecondsAhead = 2)
{
  std::error_code oEc{};
  const auto oCurr = std::filesystem::last_write_time(_roPath, oEc);
  if (!oEc)
  {
    std::filesystem::last_write_time(_roPath, oCurr + std::chrono::seconds(_iSecondsAhead), oEc);
  }
}

const char* kValidFirePsyJson = R"json(
{
  "schemaVersion": 1,
  "name": "FireEffectV1",
  "system": {
    "duration": 5.0,
    "loop": true,
    "simulationSpace": "World",
    "stopPolicy": "Complete",
    "baseSeed": 424242,
    "deterministicSeed": true,
    "boundsMode": "Dynamic",
    "clock": {
      "timeMode": "Scaled",
      "useFixedStep": true,
      "fixedDeltaTime": 0.0166667,
      "maxDeltaTime": 0.1,
      "maxFixedSteps": 4,
      "warmupTime": 0.0,
      "warmupStepDeltaTime": 0.0333333,
      "maxWarmupSteps": 128
    }
  },
  "customChannels": [
    { "name": "Particle.Heat", "type": "Float32", "default": 1.5 },
    { "name": "Set.Intensity", "type": "Float32", "default": 2.0 }
  ],
  "curves": [
    {
      "name": "SizeOverLife",
      "sampleCount": 64,
      "keyframes": [
        { "time": 0.0, "value": 0.25, "interp": "Linear" },
        { "time": 0.5, "value": 1.25, "interp": "SmoothStep" },
        { "time": 1.0, "value": 0.0, "interp": "Linear" }
      ]
    }
  ],
  "gradients": [
    {
      "name": "FireHdrColor",
      "sampleCount": 128,
      "keyframes": [
        { "time": 0.0, "color": [6.0, 2.5, 0.5, 1.0], "interp": "Linear" },
        { "time": 1.0, "color": [0.2, 0.05, 0.01, 0.0], "interp": "Linear" }
      ]
    }
  ],
  "sets": [
    {
      "name": "Flames",
      "maxParticles": 128,
      "eventBufferCapacity": 32,
      "compactionMode": "OverwriteAndPop",
      "overflowPolicy": "DropNew",
      "eventOverflowPolicy": "OverwriteOldest",
      "duration": 5.0,
      "startDelay": 0.0,
      "loop": true,
      "simulationSpace": "World",
      "stopPolicy": "Complete",
      "boundsMode": "Dynamic",
      "boundsPadding": 0.25,
      "emitDeathEvents": true,
      "constantSpawnRate": 30.0,
      "initialBurstCount": 8,
      "simChunkSize": 64,
      "streamSalt": 7,
      "channels": [
        "Particle.Age",
        "Particle.Lifetime",
        "Particle.Pos",
        "Particle.Vel",
        "Particle.Color",
        "Particle.SizeX",
        "Particle.Heat",
        "Set.Intensity"
      ],
      "modules": [
        {
          "stage": "Updater",
          "type": "ColorOverLife",
          "targetChannel": "Particle.Color",
          "lutName": "FireHdrColor"
        },
        {
          "stage": "Updater",
          "type": "SizeOverLife",
          "targetChannel": "Particle.SizeX",
          "lutName": "SizeOverLife",
          "params": {
            "scale": 1.5,
            "bias": [0.1, 0.2]
          }
        },
        {
          "stage": "Updater",
          "type": "Expression",
          "targetChannel": "Particle.Heat",
          "expression": "lerp(1.5, 0.0, Particle.Age / Particle.Lifetime)"
        }
      ]
    }
  ]
}
)json";

const char* kValidFirePsyJsonV2 = R"json(
{
  "schemaVersion": 1,
  "name": "FireEffectV2",
  "system": {
    "duration": 8.0,
    "loop": true,
    "simulationSpace": "Local",
    "stopPolicy": "Kill"
  },
  "customChannels": [
    { "name": "Particle.Heat", "type": "Float32", "default": 3.0 },
    { "name": "Particle.Sparkle", "type": "Float32", "default": 0.5 }
  ],
  "curves": [
    {
      "name": "SizeOverLife",
      "sampleCount": 128,
      "keyframes": [
        { "time": 0.0, "value": 0.5, "interp": "Linear" },
        { "time": 1.0, "value": 2.0, "interp": "Linear" }
      ]
    }
  ],
  "sets": [
    {
      "name": "FlamesV2",
      "maxParticles": 256,
      "eventBufferCapacity": 64,
      "duration": 8.0,
      "loop": true,
      "constantSpawnRate": 60.0,
      "initialBurstCount": 16,
      "simChunkSize": 128,
      "channels": [
        "Particle.Age",
        "Particle.Lifetime",
        "Particle.Pos",
        "Particle.Vel",
        "Particle.Heat",
        "Particle.Sparkle"
      ],
      "modules": [
        {
          "stage": "Updater",
          "type": "Expression",
          "targetChannel": "Particle.Sparkle",
          "expression": "sin(Particle.Age * 6.28318)"
        }
      ]
    }
  ]
}
)json";

class CMockExpressionCompiler final : public psy::IPsyExpressionCompiler
{
public:
  uint32_t m_uCompileCallCount = 0u;
  bool m_bRejectNext = false;
  std::string m_sLastSource;
  std::string m_sLastTarget;

  static std::vector<uint8_t> MakeMockValidBytecode(uint32_t _uTag)
  {
    psy::SExpressionProgram oProgram{};
    oProgram.m_oHeader.m_uInstructionCount = 1u;
    oProgram.m_oHeader.m_uConstantCount = 1u;
    oProgram.m_oHeader.m_uRegisterCount = 1u;
    oProgram.m_oHeader.m_eResultType = psy::EExprValueType::Float;
    oProgram.m_oHeader.m_auResultRegs[0u] = 0u;
    oProgram.m_oHeader.m_uSourceHash = _uTag;
    oProgram.m_aoInstructions[0u].m_eOp = psy::EExprOp::LoadConst;
    oProgram.m_aoInstructions[0u].m_uDst = 0u;
    oProgram.m_aoInstructions[0u].m_uImm = 0u;
    oProgram.m_afConstants[0u] = 0.0f;

    std::vector<uint8_t> vctBytes(psy::GetSerializedExpressionSize(oProgram));
    (void)psy::SerializeExpressionProgram(oProgram, vctBytes.data(), vctBytes.size());
    return vctBytes;
  }

  bool Compile(
      const psy::SPsyExpressionCompileContext& _roContext,
      psy::SPsyExpressionCompileOutput& _roOutResult) override
  {
    ++m_uCompileCallCount;
    m_sLastSource.assign(_roContext.m_svExpressionSource.begin(), _roContext.m_svExpressionSource.end());
    m_sLastTarget.assign(_roContext.m_svTargetChannel.begin(), _roContext.m_svTargetChannel.end());

    if (m_bRejectNext || (_roContext.m_pChannelRegistry == nullptr) || (_roContext.m_pAsset == nullptr))
    {
      _roOutResult.m_sErrorReason = "Mock compiler rejected expression.";
      return false;
    }

    _roOutResult.m_vctBytecode = MakeMockValidBytecode(m_uCompileCallCount);
    return true;
  }
};

} // namespace

TEST_CASE("F6-01c: CCurveLut and CColorGradientLut pre-baking, HDR preservation, chunk eval, and NaN safety", "[psy][F6-01c]")
{
  SECTION("CCurveLut 64 and 128 samples, sorting, Step/SmoothStep/Linear, and NaN/Inf safety")
  {
    // Unsorted keyframes to verify deterministic sorting by time.
    const psy::SCurveKeyframe aoKeys[3] = {
        {1.0f, 10.0f, psy::ECurveInterpolation::Linear, {}},
        {0.0f, 2.0f, psy::ECurveInterpolation::Linear, {}},
        {0.5f, 6.0f, psy::ECurveInterpolation::Linear, {}},
    };

    psy::CCurveLut oLut64{};
    REQUIRE(oLut64.Bake(aoKeys, 3u, 64u));
    REQUIRE(oLut64.GetSampleCount() == 64u);
    REQUIRE(oLut64.Evaluate(0.0f) == Catch::Approx(2.0f).margin(1e-4f));
    REQUIRE(oLut64.Evaluate(0.5f) == Catch::Approx(6.0f).margin(1e-3f));
    REQUIRE(oLut64.Evaluate(1.0f) == Catch::Approx(10.0f).margin(1e-4f));

    // Clamp & NaN/Inf safety.
    const float fNaN = std::numeric_limits<float>::quiet_NaN();
    const float fPosInf = std::numeric_limits<float>::infinity();
    const float fNegInf = -std::numeric_limits<float>::infinity();
    REQUIRE(oLut64.Evaluate(-0.5f) == Catch::Approx(2.0f).margin(1e-4f));
    REQUIRE(oLut64.Evaluate(2.5f) == Catch::Approx(10.0f).margin(1e-4f));
    REQUIRE(oLut64.Evaluate(fNaN) == Catch::Approx(2.0f).margin(1e-4f));
    REQUIRE(oLut64.Evaluate(fNegInf) == Catch::Approx(2.0f).margin(1e-4f));
    REQUIRE(oLut64.Evaluate(fPosInf) == Catch::Approx(10.0f).margin(1e-4f));

    // Chunk evaluation matches scalar evaluation.
    const float afT[5] = {0.0f, 0.25f, 0.5f, fNaN, 1.5f};
    float afOut[5]{};
    oLut64.EvaluateChunk(afT, afOut, 5u);
    for (uint32_t uIdx = 0u; uIdx < 5u; ++uIdx)
    {
      REQUIRE(afOut[uIdx] == Catch::Approx(oLut64.Evaluate(afT[uIdx])).margin(1e-6f));
    }

    // Step and SmoothStep at 128 samples.
    const psy::SCurveKeyframe aoStepKeys[2] = {
        {0.0f, 1.0f, psy::ECurveInterpolation::Step, {}},
        {1.0f, 5.0f, psy::ECurveInterpolation::Linear, {}},
    };
    psy::CCurveLut oStepLut{};
    REQUIRE(oStepLut.Bake(aoStepKeys, 2u, 128u));
    REQUIRE(oStepLut.GetSampleCount() == 128u);
    REQUIRE(oStepLut.Evaluate(0.4f) == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(oStepLut.Evaluate(1.0f) == Catch::Approx(5.0f).margin(1e-4f));

    // Invalid bake leaves existing LUT untouched.
    const psy::SCurveKeyframe oBadKey{1.5f, 0.0f, psy::ECurveInterpolation::Linear, {}};
    REQUIRE_FALSE(oStepLut.Bake(&oBadKey, 1u, 64u));
    REQUIRE(oStepLut.GetSampleCount() == 128u);
    REQUIRE(oStepLut.Evaluate(1.0f) == Catch::Approx(5.0f).margin(1e-4f));
  }

  SECTION("CColorGradientLut preserves linear HDR RGB > 1.0f and evaluates AoS + SoA")
  {
    const psy::SColorGradientKeyframe aoKeys[2] = {
        {core::math::Vec4(8.0f, 3.0f, 1.5f, 1.0f), 0.0f, psy::ECurveInterpolation::Linear, {}},
        {core::math::Vec4(2.0f, 1.0f, 0.5f, 0.0f), 1.0f, psy::ECurveInterpolation::Linear, {}},
    };

    psy::CColorGradientLut oGrad{};
    REQUIRE(oGrad.Bake(aoKeys, 2u, 64u));
    REQUIRE(oGrad.GetSampleCount() == 64u);

    const core::math::Vec4 v4Start = oGrad.Evaluate(0.0f);
    REQUIRE(v4Start.m_fX == Catch::Approx(8.0f).margin(1e-4f));
    REQUIRE(v4Start.m_fY == Catch::Approx(3.0f).margin(1e-4f));
    REQUIRE(v4Start.m_fZ == Catch::Approx(1.5f).margin(1e-4f));
    REQUIRE(v4Start.m_fW == Catch::Approx(1.0f).margin(1e-4f));

    const core::math::Vec4 v4Mid = oGrad.Evaluate(0.5f);
    REQUIRE(v4Mid.m_fX == Catch::Approx(5.0f).margin(1e-2f));
    REQUIRE(v4Mid.m_fY == Catch::Approx(2.0f).margin(1e-2f));
    REQUIRE(v4Mid.m_fZ == Catch::Approx(1.0f).margin(1e-2f));
    REQUIRE(v4Mid.m_fW == Catch::Approx(0.5f).margin(1e-2f));

    // SoA and AoS chunk eval agreement.
    const float afT[4] = {0.0f, 0.5f, 1.0f, std::numeric_limits<float>::quiet_NaN()};
    core::math::Vec4 av4AoS[4]{};
    float afR[4]{}, afG[4]{}, afB[4]{}, afA[4]{};
    oGrad.EvaluateChunk(afT, av4AoS, 4u);
    oGrad.EvaluateChunkSoA(afT, afR, afG, afB, afA, 4u);

    for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
    {
      REQUIRE(afR[uIdx] == Catch::Approx(av4AoS[uIdx].m_fX).margin(1e-6f));
      REQUIRE(afG[uIdx] == Catch::Approx(av4AoS[uIdx].m_fY).margin(1e-6f));
      REQUIRE(afB[uIdx] == Catch::Approx(av4AoS[uIdx].m_fZ).margin(1e-6f));
      REQUIRE(afA[uIdx] == Catch::Approx(av4AoS[uIdx].m_fW).margin(1e-6f));
    }

    // Reject negative RGB or alpha > 1.0f without mutating LUT.
    const psy::SColorGradientKeyframe oBadRgb{
        core::math::Vec4(-0.1f, 1.0f, 1.0f, 1.0f), 0.0f, psy::ECurveInterpolation::Linear, {}};
    const psy::SColorGradientKeyframe oBadAlpha{
        core::math::Vec4(2.0f, 1.0f, 1.0f, 1.2f), 0.0f, psy::ECurveInterpolation::Linear, {}};
    REQUIRE_FALSE(oGrad.Bake(&oBadRgb, 1u, 64u));
    REQUIRE_FALSE(oGrad.Bake(&oBadAlpha, 1u, 64u));
    REQUIRE(oGrad.Evaluate(0.0f).m_fX == Catch::Approx(8.0f).margin(1e-4f));
  }
}

TEST_CASE("F6-01c: CPsyLoader loads valid .psy via direct API and CAssetManager (sync + async)", "[psy][F6-01c]")
{
  STempDirGuard oTempDir("valid_load");
  const std::filesystem::path oFilePath = oTempDir.m_oPath / "fire.psy";
  REQUIRE(WriteTextFile(oFilePath, kValidFirePsyJson));

  SECTION("Direct LoadFromFile validates sets, decomposed vector channels, custom channels, LUTs, and modules")
  {
    psy::CParticleSystemAsset oAsset{};
    psy::SPsyLoadResult oResult{};
    REQUIRE(psy::CPsyLoader::LoadFromFile(oFilePath.string(), oAsset, &oResult));
    REQUIRE(oResult.m_bSuccess);
    REQUIRE_FALSE(oResult.HasErrors());

    REQUIRE(oAsset.GetSchemaVersion() == 1u);
    REQUIRE(oAsset.GetContentVersion() == 1u);
    REQUIRE(oAsset.GetName() == "FireEffectV1");
    REQUIRE(oAsset.GetSetCount() == 1u);

    const psy::SParticleSetAssetDesc* pSet = oAsset.GetSet(0u);
    REQUIRE(pSet != nullptr);
    REQUIRE(pSet->m_sName == "Flames");
    REQUIRE(pSet->m_uMaxParticles == 128u);
    REQUIRE(pSet->m_uSimChunkSize == 64u);
    REQUIRE(pSet->m_vctDeclarativeModules.size() == 3u);

    // Custom channels registered and resolved.
    const psy::ChannelId uHeatId = oAsset.GetChannelRegistry().FindChannel("Particle.Heat");
    const psy::ChannelId uIntensityId = oAsset.GetChannelRegistry().FindChannel("Set.Intensity");
    REQUIRE(uHeatId != psy::kInvalidChannelId);
    REQUIRE(uIntensityId != psy::kInvalidChannelId);

    // LUTs pre-baked with HDR values preserved.
    const psy::CCurveLut* pCurve = oAsset.FindCurveLut("SizeOverLife");
    const psy::CColorGradientLut* pGrad = oAsset.FindColorGradientLut("FireHdrColor");
    REQUIRE(pCurve != nullptr);
    REQUIRE(pGrad != nullptr);
    REQUIRE(pCurve->GetSampleCount() == 64u);
    REQUIRE(pGrad->GetSampleCount() == 128u);
    REQUIRE(pGrad->Evaluate(0.0f).m_fX == Catch::Approx(6.0f).margin(1e-4f));

    // Instance initializes cleanly from loaded asset and has decomposed vector channels in ChannelStore.
    psy::CParticleSystemInstance oInstance{};
    REQUIRE(oInstance.Initialize(oAsset, 777ULL));
    REQUIRE(oInstance.GetBoundAssetVersion() == 1u);
    const psy::SParticleSetRuntimeState* pSetState = oInstance.GetSetState(0u);
    REQUIRE(pSetState != nullptr);
    REQUIRE(pSetState->m_oStorage.GetStore().HasChannel(psy::EBuiltInChannel::PosX));
    REQUIRE(pSetState->m_oStorage.GetStore().HasChannel(psy::EBuiltInChannel::PosY));
    REQUIRE(pSetState->m_oStorage.GetStore().HasChannel(psy::EBuiltInChannel::PosZ));
    REQUIRE(pSetState->m_oStorage.GetStore().HasChannel(psy::EBuiltInChannel::ColorR));
    REQUIRE(pSetState->m_oStorage.GetStore().HasChannel(psy::EBuiltInChannel::ColorA));
    REQUIRE(pSetState->m_oStorage.GetStore().HasChannel(uHeatId));
  }

  SECTION("CAssetManager sync Load and async LoadAsync with CJobSystem")
  {
    core::jobs::CJobSystem oJobSystem;
    REQUIRE(oJobSystem.Init(2u));

    assets::CAssetManager oManager;
    oManager.SetAssetRoot(oTempDir.m_oPath.string());
    oManager.SetJobSystem(&oJobSystem);
    REQUIRE(oManager.RegisterLoader<psy::CParticleSystemAsset>(".psy", std::make_unique<psy::CPsyLoader>()));

    assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::LoadFailed;
    const psy::ParticleSystemAssetHandle hSync =
        oManager.Load<psy::CParticleSystemAsset>("fire.psy", &eStatus);
    REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
    REQUIRE(hSync.IsValid());
    REQUIRE(oManager.IsLoaded(hSync));

    const psy::CParticleSystemAsset* pLoaded = oManager.Get(hSync);
    REQUIRE(pLoaded != nullptr);
    REQUIRE(pLoaded->GetName() == "FireEffectV1");

    // Async load of a second file.
    const std::filesystem::path oAsyncPath = oTempDir.m_oPath / "fire_async.psy";
    REQUIRE(WriteTextFile(oAsyncPath, kValidFirePsyJsonV2));

    const psy::ParticleSystemAssetHandle hAsync =
        oManager.LoadAsync<psy::CParticleSystemAsset>("fire_async.psy", &eStatus);
    REQUIRE(eStatus == assets::EAssetLoadStatus::Success);
    REQUIRE(hAsync.IsValid());

    oManager.WaitForAsyncLoads();
    (void)oManager.FlushPendingUploads();
    REQUIRE(oManager.IsLoaded(hAsync));

    const psy::CParticleSystemAsset* pAsyncAsset = oManager.Get(hAsync);
    REQUIRE(pAsyncAsset != nullptr);
    REQUIRE(pAsyncAsset->GetName() == "FireEffectV2");
    REQUIRE(pAsyncAsset->GetSet(0u)->m_uMaxParticles == 256u);

    oManager.UnloadAll();
    oJobSystem.Shutdown();
  }
}

TEST_CASE("F6-01c: Expression compiler hook invoked on load and reload, and rejects invalid expressions", "[psy][F6-01c]")
{
  CMockExpressionCompiler oCompiler{};
  psy::SPsyExpressionCompilerHook oHook{};
  oHook.m_pCompiler = &oCompiler;

  psy::SPsyLoadOptions oOptions{};
  oOptions.m_oExpressionCompiler = oHook;

  psy::CParticleSystemAsset oAsset{};
  psy::SPsyLoadResult oResult{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(kValidFirePsyJson, oAsset, &oResult, oOptions));
  REQUIRE(oCompiler.m_uCompileCallCount == 1u);
  REQUIRE(oCompiler.m_sLastTarget == "Particle.Heat");
  REQUIRE(oAsset.GetExpressions().size() == 1u);
  REQUIRE(oAsset.GetExpressions()[0u].m_bCompiled);
  REQUIRE_FALSE(oAsset.GetExpressions()[0u].m_vctBytecode.empty());

  // Rejecting an expression fails cleanly with a structured diagnostic and preserves previous oAsset.
  oCompiler.m_bRejectNext = true;
  psy::SPsyLoadResult oFailResult{};
  REQUIRE_FALSE(psy::CPsyLoader::LoadFromJsonString(kValidFirePsyJsonV2, oAsset, &oFailResult, oOptions));
  REQUIRE(oFailResult.HasErrors());
  REQUIRE_FALSE(oFailResult.m_vctDiagnostics.empty());
  REQUIRE(oFailResult.m_vctDiagnostics[0u].m_sReason == "Mock compiler rejected expression.");
  // Previous valid asset remained untouched.
  REQUIRE(oAsset.GetName() == "FireEffectV1");

  // Function-pointer callback hook also works without inheritance.
  uint32_t uFnCalls = 0u;
  psy::SPsyLoadOptions oFnOptions{};
  oFnOptions.m_oExpressionCompiler.m_pfncCompile =
      [](const psy::SPsyExpressionCompileContext& _roCtx,
         psy::SPsyExpressionCompileOutput& _roOut,
         void* _pUser) -> bool
  {
    auto* pCount = static_cast<uint32_t*>(_pUser);
    ++(*pCount);
    _roOut.m_vctBytecode = CMockExpressionCompiler::MakeMockValidBytecode(
        static_cast<uint32_t>(_roCtx.m_svExpressionSource.size()));
    return true;
  };
  oFnOptions.m_oExpressionCompiler.m_pUserData = &uFnCalls;

  psy::CParticleSystemAsset oFnAsset{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(kValidFirePsyJson, oFnAsset, nullptr, oFnOptions));
  REQUIRE(uFnCalls == 1u);
  REQUIRE(oFnAsset.GetExpressions()[0u].m_bCompiled);
}

TEST_CASE("F6-01c: Invalid .psy files produce structured diagnostics, safe fallback, and zero crashes", "[psy][F6-01c]")
{
  psy::CParticleSystemAsset oValidAsset{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(kValidFirePsyJson, oValidAsset));
  REQUIRE(oValidAsset.GetName() == "FireEffectV1");

  struct SInvalidCase
  {
    const char* m_pLabel;
    const char* m_pJson;
    const char* m_pExpectedFieldPrefix;
  };

  const SInvalidCase aoCases[] = {
      {"Malformed JSON", "{ \"schemaVersion\": 1, ", "$"},
      {"Unsupported schemaVersion", "{ \"schemaVersion\": 99 }", "schemaVersion"},
      {"Missing schemaVersion", "{ \"name\": \"NoVersion\" }", "schemaVersion"},
      {"Invalid channel prefix",
       "{ \"schemaVersion\": 1, \"customChannels\": [{\"name\": \"Global.Bad\", \"type\": \"Float32\"}] }",
       "customChannels[0].name"},
      {"Unknown set channel",
       "{ \"schemaVersion\": 1, \"sets\": [{\"channels\": [\"Particle.DoesNotExist\"]}] }",
       "sets[0].channels[0]"},
      {"Negative duration",
       "{ \"schemaVersion\": 1, \"system\": {\"duration\": -2.0} }",
       "system.duration"},
      {"Invalid chunk size",
       "{ \"schemaVersion\": 1, \"sets\": [{\"simChunkSize\": 42}] }",
       "sets[0].simChunkSize"},
      {"Missing LUT reference",
       "{ \"schemaVersion\": 1, \"sets\": [{\"modules\": [{\"stage\": \"Updater\", \"type\": \"ColorOverLife\", \"lutName\": \"MissingLut\"}]}] }",
       "sets[0].modules[0].lutName"},
      {"Out-of-range gradient alpha",
       "{ \"schemaVersion\": 1, \"gradients\": [{\"name\": \"Bad\", \"keyframes\": [{\"time\": 0.0, \"color\": [2.0, 1.0, 0.0, 1.5]}]}] }",
       "gradients[0].keyframes[0].color[3]"},
  };

  for (const SInvalidCase& roCase : aoCases)
  {
    INFO("Testing invalid case: " << roCase.m_pLabel);
    psy::SPsyLoadResult oRes{};
    REQUIRE_FALSE(psy::CPsyLoader::LoadFromJsonString(roCase.m_pJson, oValidAsset, &oRes));
    REQUIRE_FALSE(oRes.m_bSuccess);
    REQUIRE(oRes.HasErrors());
    REQUIRE_FALSE(oRes.m_vctDiagnostics.empty());
    REQUIRE(oRes.m_vctDiagnostics[0u].m_sField == roCase.m_pExpectedFieldPrefix);
    REQUIRE_FALSE(oRes.m_vctDiagnostics[0u].m_sReason.empty());
    // Previous valid asset must be preserved untouched on failure.
    REQUIRE(oValidAsset.GetName() == "FireEffectV1");
  }

  // Optional fallback mode populates a valid zero-emission fallback asset.
  psy::SPsyLoadOptions oFallbackOpts{};
  oFallbackOpts.m_bAllowFallbackOnFailure = true;
  psy::CParticleSystemAsset oFallbackAsset{};
  psy::SPsyLoadResult oFallbackRes{};
  REQUIRE_FALSE(psy::CPsyLoader::LoadFromJsonString("{ bad json", oFallbackAsset, &oFallbackRes, oFallbackOpts));
  REQUIRE(oFallbackRes.HasErrors());
  REQUIRE(oFallbackAsset.Validate());
  REQUIRE(oFallbackAsset.GetSetCount() == 0u);
}

TEST_CASE("F6-01c: Cross-platform Hot-Reload swaps in-place, syncs live instance, and rolls back on error", "[psy][F6-01c]")
{
  STempDirGuard oTempDir("hot_reload");
  const std::filesystem::path oPsyPath = oTempDir.m_oPath / "live_fire.psy";
  REQUIRE(WriteTextFile(oPsyPath, kValidFirePsyJson));

  core::jobs::CJobSystem oJobSystem;
  REQUIRE(oJobSystem.Init(2u));

  CMockExpressionCompiler oCompiler{};
  psy::SPsyExpressionCompilerHook oHook{};
  oHook.m_pCompiler = &oCompiler;

  auto pLoader = std::make_unique<psy::CPsyLoader>(oHook);
  psy::CPsyLoader* pRawLoader = pLoader.get();

  assets::CAssetManager oManager;
  oManager.SetAssetRoot(oTempDir.m_oPath.string());
  oManager.SetJobSystem(&oJobSystem);
  REQUIRE(oManager.RegisterLoader<psy::CParticleSystemAsset>(".psy", std::move(pLoader)));

  const psy::ParticleSystemAssetHandle hEffect =
      oManager.Load<psy::CParticleSystemAsset>("live_fire.psy");
  REQUIRE(hEffect.IsValid());
  REQUIRE(oCompiler.m_uCompileCallCount == 1u);

  const psy::CParticleSystemAsset* pAssetV1 = oManager.Get(hEffect);
  REQUIRE(pAssetV1 != nullptr);
  REQUIRE(pAssetV1->GetContentVersion() == 1u);
  REQUIRE(pAssetV1->GetName() == "FireEffectV1");

  // Bind a live CParticleSystemInstance with custom seed, transform, and Playing state.
  psy::CParticleSystemInstance oInstance{};
  REQUIRE(oInstance.Initialize(*pAssetV1, 98765ULL, hEffect));
  const core::math::Mat4 m4World = core::math::Mat4::Translate(core::math::Vec3(3.0f, 4.0f, 5.0f));
  oInstance.SetWorldTransform(m4World, 0.0f, true);
  oInstance.SetAutoDestroy(true);
  oInstance.Play();
  REQUIRE(oInstance.IsPlaying());
  REQUIRE(oInstance.GetBoundAssetVersion() == 1u);
  REQUIRE(oInstance.GetSetState(0u)->m_oStorage.MaxParticles() == 128u);

  // Start watching the .psy file.
  psy::CPsyHotReloader oReloader{};
  psy::SPsyHotReloaderConfig oCfg{};
  oCfg.m_fPollIntervalSeconds = 0.0f;
  oCfg.m_bFlushUploadsOnPoll = true;
  REQUIRE(oReloader.Initialize(&oManager, oCfg));
  REQUIRE(oReloader.Watch(hEffect));

  // Modify file on disk with valid V2 definition and measure turnaround time.
  REQUIRE(WriteTextFile(oPsyPath, kValidFirePsyJsonV2));
  BumpFileTimestamp(oPsyPath, 2);

  const auto oStart = std::chrono::steady_clock::now();
  std::vector<psy::SPsyHotReloadEvent> vctEvents;
  (void)oReloader.Poll(0.016f, true, &vctEvents);
  (void)oReloader.WaitAndFlushPendingReloads(&vctEvents);
  const auto oEnd = std::chrono::steady_clock::now();
  const double dElapsedMs =
      std::chrono::duration<double, std::milli>(oEnd - oStart).count();

  REQUIRE(dElapsedMs < 100.0);
  REQUIRE(vctEvents.size() == 1u);
  REQUIRE(vctEvents[0u].m_hAsset == hEffect);
  REQUIRE(vctEvents[0u].m_eOutcome == psy::EPsyHotReloadOutcome::Succeeded);
  REQUIRE(vctEvents[0u].m_uPreviousVersion == 1u);
  REQUIRE(vctEvents[0u].m_uCurrentVersion == 2u);

  // Handle remained valid (exact same index & generation) and asset swapped in-place.
  REQUIRE(oManager.IsLoaded(hEffect));
  const psy::CParticleSystemAsset* pAssetV2 = oManager.Get(hEffect);
  REQUIRE(pAssetV2 != nullptr);
  REQUIRE(pAssetV2->GetContentVersion() == 2u);
  REQUIRE(pAssetV2->GetName() == "FireEffectV2");
  REQUIRE(oCompiler.m_uCompileCallCount == 2u);

  // Live instance detects version bump and safely re-binds its ChannelStore while preserving state.
  REQUIRE(oInstance.NeedsAssetSync(*pAssetV2));
  REQUIRE(oInstance.SyncWithAsset(*pAssetV2, true));
  REQUIRE_FALSE(oInstance.NeedsAssetSync(*pAssetV2));
  REQUIRE(oInstance.GetBoundAssetVersion() == 2u);
  REQUIRE(oInstance.GetInstanceSeed() == 98765ULL);
  REQUIRE(oInstance.GetAssetHandle() == hEffect);
  REQUIRE(oInstance.IsAutoDestroy());
  REQUIRE(oInstance.IsPlaying());
  REQUIRE(oInstance.GetWorldTransform().TransformPoint(core::math::Vec3::Zero()).m_fX ==
          Catch::Approx(3.0f).margin(1e-4f));
  REQUIRE(oInstance.GetSetState(0u)->m_oStorage.MaxParticles() == 256u);
  const psy::ChannelId uSparkleId = pAssetV2->GetChannelRegistry().FindChannel("Particle.Sparkle");
  REQUIRE(uSparkleId != psy::kInvalidChannelId);
  REQUIRE(oInstance.GetSetState(0u)->m_oStorage.GetStore().HasChannel(uSparkleId));

  // Now corrupt the file on disk and verify rollback keeps V2 completely intact!
  REQUIRE(WriteTextFile(oPsyPath, "{ \"schemaVersion\": 1, \"sets\": [{\"simChunkSize\": 999}] }"));
  BumpFileTimestamp(oPsyPath, 4);

  vctEvents.clear();
  (void)oReloader.Poll(0.016f, true, &vctEvents);
  (void)oReloader.WaitAndFlushPendingReloads(&vctEvents);

  REQUIRE(vctEvents.size() == 1u);
  REQUIRE(vctEvents[0u].m_hAsset == hEffect);
  REQUIRE(vctEvents[0u].m_eOutcome == psy::EPsyHotReloadOutcome::RolledBack);
  REQUIRE(vctEvents[0u].m_uPreviousVersion == 2u);
  REQUIRE(vctEvents[0u].m_uCurrentVersion == 2u);

  const psy::CParticleSystemAsset* pAfterRollback = oManager.Get(hEffect);
  REQUIRE(pAfterRollback != nullptr);
  REQUIRE(pAfterRollback->GetContentVersion() == 2u);
  REQUIRE(pAfterRollback->GetName() == "FireEffectV2");
  REQUIRE_FALSE(pRawLoader->GetLastDiagnostics().empty());

  const psy::SPsyHotReloadStats oStats = oReloader.GetStats();
  REQUIRE(oStats.m_uWatchedCount == 1u);
  REQUIRE(oStats.m_uReloadsTriggered == 2u);
  REQUIRE(oStats.m_uReloadsSucceeded == 1u);
  REQUIRE(oStats.m_uReloadsRolledBack == 1u);

  oReloader.Shutdown();
  oManager.UnloadAll();
  oJobSystem.Shutdown();
}
