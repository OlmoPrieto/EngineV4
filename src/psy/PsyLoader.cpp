#include "psy/PsyLoader.h"

#include "assets/AssetManager.h"
#include "assets/TextureAsset.h"
#include "psy/PsyCutout.h"
#include "psy/PsyEmitter.h"
#include "psy/PsySubEmitter.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

namespace psy
{

namespace
{

using Json = nlohmann::json;

void AddDiagnostic(
    SPsyLoadResult& _roResult,
    std::string_view _svField,
    std::string_view _svReason,
    EPsyDiagnosticSeverity _eSeverity = EPsyDiagnosticSeverity::Error)
{
  SPsyDiagnostic oDiag{};
  oDiag.m_eSeverity = _eSeverity;
  oDiag.m_sField.assign(_svField.begin(), _svField.end());
  oDiag.m_sReason.assign(_svReason.begin(), _svReason.end());
  _roResult.m_vctDiagnostics.push_back(std::move(oDiag));
}

[[nodiscard]] std::string MakeFieldPath(std::string_view _svPrefix, std::string_view _svKey)
{
  if (_svPrefix.empty())
  {
    return std::string(_svKey);
  }
  std::string sPath(_svPrefix);
  sPath.push_back('.');
  sPath.append(_svKey.begin(), _svKey.end());
  return sPath;
}

[[nodiscard]] std::string MakeIndexPath(std::string_view _svPrefix, size_t _uIndex)
{
  std::string sPath(_svPrefix);
  sPath.push_back('[');
  sPath.append(std::to_string(_uIndex));
  sPath.push_back(']');
  return sPath;
}

[[nodiscard]] bool ReadFiniteFloat(
    const Json& _roValue,
    std::string_view _svField,
    float _fMin,
    float _fMax,
    bool _bHasMin,
    bool _bHasMax,
    bool _bStrictMin,
    float& _rfOut,
    SPsyLoadResult& _roResult)
{
  if (!_roValue.is_number() || _roValue.is_boolean())
  {
    AddDiagnostic(_roResult, _svField, "Expected a finite numeric value.");
    return false;
  }

  const double dVal = _roValue.get<double>();
  if (!std::isfinite(dVal))
  {
    AddDiagnostic(_roResult, _svField, "Numeric value must be finite.");
    return false;
  }

  const float fVal = static_cast<float>(dVal);
  if (!std::isfinite(fVal))
  {
    AddDiagnostic(_roResult, _svField, "Float value overflowed to non-finite.");
    return false;
  }

  if (_bHasMin && (_bStrictMin ? !(fVal > _fMin) : (fVal < _fMin)))
  {
    AddDiagnostic(_roResult, _svField, "Numeric value is below minimum allowed range.");
    return false;
  }

  if (_bHasMax && (fVal > _fMax))
  {
    AddDiagnostic(_roResult, _svField, "Numeric value exceeds maximum allowed range.");
    return false;
  }

  _rfOut = fVal;
  return true;
}

[[nodiscard]] bool ReadOptionalFloat(
    const Json& _roObj,
    const char* _pKey,
    std::string_view _svPrefix,
    float _fMin,
    float _fMax,
    bool _bHasMin,
    bool _bHasMax,
    bool _bStrictMin,
    float& _rfOut,
    SPsyLoadResult& _roResult)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end())
  {
    return true;
  }

  const std::string sPath = MakeFieldPath(_svPrefix, _pKey);
  return ReadFiniteFloat(*it, sPath, _fMin, _fMax, _bHasMin, _bHasMax, _bStrictMin, _rfOut, _roResult);
}

[[nodiscard]] bool ReadOptionalBool(
    const Json& _roObj,
    const char* _pKey,
    std::string_view _svPrefix,
    bool& _rbOut,
    SPsyLoadResult& _roResult)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end())
  {
    return true;
  }

  const std::string sPath = MakeFieldPath(_svPrefix, _pKey);
  if (!it->is_boolean())
  {
    AddDiagnostic(_roResult, sPath, "Expected a boolean value.");
    return false;
  }

  _rbOut = it->get<bool>();
  return true;
}

[[nodiscard]] bool ReadUInt64Value(
    const Json& _roValue,
    std::string_view _svField,
    uint64_t _uMin,
    uint64_t _uMax,
    uint64_t& _ruOut,
    SPsyLoadResult& _roResult)
{
  if (!_roValue.is_number_integer() || _roValue.is_boolean())
  {
    AddDiagnostic(_roResult, _svField, "Expected a non-negative integer value.");
    return false;
  }

  uint64_t uVal = 0ULL;
  if (_roValue.is_number_unsigned())
  {
    uVal = _roValue.get<uint64_t>();
  }
  else
  {
    const int64_t iVal = _roValue.get<int64_t>();
    if (iVal < 0)
    {
      AddDiagnostic(_roResult, _svField, "Integer value cannot be negative.");
      return false;
    }
    uVal = static_cast<uint64_t>(iVal);
  }

  if ((uVal < _uMin) || (uVal > _uMax))
  {
    AddDiagnostic(_roResult, _svField, "Integer value is out of valid range.");
    return false;
  }

  _ruOut = uVal;
  return true;
}

[[nodiscard]] bool ReadOptionalUInt32(
    const Json& _roObj,
    const char* _pKey,
    std::string_view _svPrefix,
    uint32_t _uMin,
    uint32_t _uMax,
    uint32_t& _ruOut,
    SPsyLoadResult& _roResult)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end())
  {
    return true;
  }

  const std::string sPath = MakeFieldPath(_svPrefix, _pKey);
  uint64_t uVal = 0ULL;
  if (!ReadUInt64Value(*it, sPath, _uMin, _uMax, uVal, _roResult))
  {
    return false;
  }
  _ruOut = static_cast<uint32_t>(uVal);
  return true;
}

[[nodiscard]] bool ReadOptionalUInt64(
    const Json& _roObj,
    const char* _pKey,
    std::string_view _svPrefix,
    uint64_t& _ruOut,
    SPsyLoadResult& _roResult)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end())
  {
    return true;
  }

  const std::string sPath = MakeFieldPath(_svPrefix, _pKey);
  return ReadUInt64Value(
      *it,
      sPath,
      0ULL,
      (std::numeric_limits<uint64_t>::max)(),
      _ruOut,
      _roResult);
}

[[nodiscard]] bool ReadVec3(
    const Json& _roValue,
    std::string_view _svField,
    core::math::Vec3& _rv3Out,
    SPsyLoadResult& _roResult)
{
  if (!_roValue.is_array() || (_roValue.size() != 3u))
  {
    AddDiagnostic(_roResult, _svField, "Expected an array of 3 finite numbers.");
    return false;
  }

  float fX = 0.0f;
  float fY = 0.0f;
  float fZ = 0.0f;
  if (!ReadFiniteFloat(_roValue[0u], MakeIndexPath(_svField, 0u), 0.0f, 0.0f, false, false, false, fX, _roResult) ||
      !ReadFiniteFloat(_roValue[1u], MakeIndexPath(_svField, 1u), 0.0f, 0.0f, false, false, false, fY, _roResult) ||
      !ReadFiniteFloat(_roValue[2u], MakeIndexPath(_svField, 2u), 0.0f, 0.0f, false, false, false, fZ, _roResult))
  {
    return false;
  }

  _rv3Out = core::math::Vec3(fX, fY, fZ);
  return true;
}

[[nodiscard]] bool ReadOptionalBounds(
    const Json& _roObj,
    const char* _pKey,
    std::string_view _svPrefix,
    core::math::AABB& _roOutBounds,
    SPsyLoadResult& _roResult)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end())
  {
    return true;
  }

  const std::string sPath = MakeFieldPath(_svPrefix, _pKey);
  if (!it->is_object())
  {
    AddDiagnostic(_roResult, sPath, "Expected an object with 'min' and 'max' 3D vectors.");
    return false;
  }

  const auto itMin = it->find("min");
  const auto itMax = it->find("max");
  if ((itMin == it->end()) || (itMax == it->end()))
  {
    AddDiagnostic(_roResult, sPath, "Bounds object must specify both 'min' and 'max'.");
    return false;
  }

  core::math::Vec3 v3Min{};
  core::math::Vec3 v3Max{};
  if (!ReadVec3(*itMin, MakeFieldPath(sPath, "min"), v3Min, _roResult) ||
      !ReadVec3(*itMax, MakeFieldPath(sPath, "max"), v3Max, _roResult))
  {
    return false;
  }

  const core::math::AABB oBounds(v3Min, v3Max);
  if (!oBounds.IsValid())
  {
    AddDiagnostic(_roResult, sPath, "Bounds 'min' components must be <= 'max' components.");
    return false;
  }

  _roOutBounds = oBounds;
  return true;
}

[[nodiscard]] bool ParseSimulationSpace(std::string_view _svVal, ESimulationSpace& _reOut) noexcept
{
  if (_svVal == "Local")
  {
    _reOut = ESimulationSpace::Local;
    return true;
  }
  if (_svVal == "World")
  {
    _reOut = ESimulationSpace::World;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseStopPolicy(std::string_view _svVal, EStopPolicy& _reOut) noexcept
{
  if (_svVal == "Complete")
  {
    _reOut = EStopPolicy::Complete;
    return true;
  }
  if (_svVal == "Kill")
  {
    _reOut = EStopPolicy::Kill;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseBoundsMode(std::string_view _svVal, EBoundsMode& _reOut) noexcept
{
  if (_svVal == "Dynamic")
  {
    _reOut = EBoundsMode::Dynamic;
    return true;
  }
  if (_svVal == "Fixed")
  {
    _reOut = EBoundsMode::Fixed;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseTimeMode(std::string_view _svVal, ETimeMode& _reOut) noexcept
{
  if (_svVal == "Scaled")
  {
    _reOut = ETimeMode::Scaled;
    return true;
  }
  if (_svVal == "Unscaled")
  {
    _reOut = ETimeMode::Unscaled;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseCompactionMode(std::string_view _svVal, ECompactionMode& _reOut) noexcept
{
  if (_svVal == "OverwriteAndPop")
  {
    _reOut = ECompactionMode::OverwriteAndPop;
    return true;
  }
  if (_svVal == "RingBufferFIFO")
  {
    _reOut = ECompactionMode::RingBufferFIFO;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseOverflowPolicy(std::string_view _svVal, EOverflowPolicy& _reOut) noexcept
{
  if (_svVal == "DropNew")
  {
    _reOut = EOverflowPolicy::DropNew;
    return true;
  }
  if (_svVal == "RecycleOldest")
  {
    _reOut = EOverflowPolicy::RecycleOldest;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseEventOverflowPolicy(
    std::string_view _svVal,
    EEventOverflowPolicy& _reOut) noexcept
{
  if (_svVal == "OverwriteOldest")
  {
    _reOut = EEventOverflowPolicy::OverwriteOldest;
    return true;
  }
  if (_svVal == "DropNew")
  {
    _reOut = EEventOverflowPolicy::DropNew;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseEventType(std::string_view _svVal, EParticleEventType& _reOut) noexcept
{
  if (_svVal == "Birth")
  {
    _reOut = EParticleEventType::Birth;
    return true;
  }
  if (_svVal == "Death")
  {
    _reOut = EParticleEventType::Death;
    return true;
  }
  if (_svVal == "Location")
  {
    _reOut = EParticleEventType::Location;
    return true;
  }
  if (_svVal == "Collision")
  {
    _reOut = EParticleEventType::Collision;
    return true;
  }
  if (_svVal == "Custom")
  {
    _reOut = EParticleEventType::Custom;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseCullPolicy(std::string_view _svVal, ECullPolicy& _reOut) noexcept
{
  if (_svVal == "SkipRenderOnly")
  {
    _reOut = ECullPolicy::SkipRenderOnly;
    return true;
  }
  if (_svVal == "PauseSimulation")
  {
    _reOut = ECullPolicy::PauseSimulation;
    return true;
  }
  if (_svVal == "AlwaysSimulateAndRender")
  {
    _reOut = ECullPolicy::AlwaysSimulateAndRender;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseScalarType(std::string_view _svVal, EChannelScalarType& _reOut) noexcept
{
  if (_svVal == "Float32")
  {
    _reOut = EChannelScalarType::Float32;
    return true;
  }
  if (_svVal == "UInt32")
  {
    _reOut = EChannelScalarType::UInt32;
    return true;
  }
  if (_svVal == "Int32")
  {
    _reOut = EChannelScalarType::Int32;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseCurveInterpolation(
    std::string_view _svVal,
    ECurveInterpolation& _reOut) noexcept
{
  if (_svVal == "Linear")
  {
    _reOut = ECurveInterpolation::Linear;
    return true;
  }
  if (_svVal == "Step")
  {
    _reOut = ECurveInterpolation::Step;
    return true;
  }
  if (_svVal == "SmoothStep")
  {
    _reOut = ECurveInterpolation::SmoothStep;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseModuleStage(std::string_view _svVal, EPsyModuleStage& _reOut) noexcept
{
  if (_svVal == "Emitter")
  {
    _reOut = EPsyModuleStage::Emitter;
    return true;
  }
  if (_svVal == "Initializer")
  {
    _reOut = EPsyModuleStage::Initializer;
    return true;
  }
  if (_svVal == "Updater")
  {
    _reOut = EPsyModuleStage::Updater;
    return true;
  }
  if (_svVal == "Render")
  {
    _reOut = EPsyModuleStage::Render;
    return true;
  }
  return false;
}

[[nodiscard]] bool ParseSystemSection(
    const Json& _roSysObj,
    SParticleSystemConfig& _roOutCfg,
    SPsyLoadResult& _roResult)
{
  if (!_roSysObj.is_object())
  {
    AddDiagnostic(_roResult, "system", "Field 'system' must be a JSON object.");
    return false;
  }

  if (!ReadOptionalFloat(_roSysObj, "duration", "system", 0.0f, 0.0f, true, false, false, _roOutCfg.m_fDuration, _roResult) ||
      !ReadOptionalBool(_roSysObj, "loop", "system", _roOutCfg.m_bLoop, _roResult) ||
      !ReadOptionalUInt64(_roSysObj, "baseSeed", "system", _roOutCfg.m_uBaseSeed, _roResult) ||
      !ReadOptionalBool(_roSysObj, "deterministicSeed", "system", _roOutCfg.m_bDeterministicSeed, _roResult) ||
      !ReadOptionalBounds(_roSysObj, "bounds", "system", _roOutCfg.m_oFixedLocalBounds, _roResult) ||
      !ReadOptionalBounds(_roSysObj, "fixedBounds", "system", _roOutCfg.m_oFixedLocalBounds, _roResult) ||
      !ReadOptionalFloat(_roSysObj, "dynamicBoundsPadding", "system", 0.0f, 0.0f, true, false, false, _roOutCfg.m_fDynamicBoundsPadding, _roResult) ||
      !ReadOptionalUInt32(_roSysObj, "maxSubEmitterDepth", "system", 1u, kMaxSubEmitterDepth, _roOutCfg.m_uMaxSubEmitterDepth, _roResult) ||
      !ReadOptionalFloat(_roSysObj, "warmupTime", "system", 0.0f, 0.0f, true, false, false, _roOutCfg.m_oClockConfig.m_fWarmupTime, _roResult) ||
      !ReadOptionalFloat(_roSysObj, "warmupStep", "system", 0.0f, 0.0f, true, false, true, _roOutCfg.m_oClockConfig.m_fWarmupStepDeltaTime, _roResult))
  {
    return false;
  }

  if (const auto itCullPolicy = _roSysObj.find("cullPolicy"); itCullPolicy != _roSysObj.end())
  {
    if (!itCullPolicy->is_string() ||
        !ParseCullPolicy(itCullPolicy->get_ref<const std::string&>(), _roOutCfg.m_eCullPolicy))
    {
      AddDiagnostic(
          _roResult,
          "system.cullPolicy",
          "Expected 'SkipRenderOnly', 'PauseSimulation', or 'AlwaysSimulateAndRender'.");
      return false;
    }
  }

  if (const auto itSimSpace = _roSysObj.find("simulationSpace"); itSimSpace != _roSysObj.end())
  {
    if (!itSimSpace->is_string() ||
        !ParseSimulationSpace(itSimSpace->get_ref<const std::string&>(), _roOutCfg.m_eSimulationSpace))
    {
      AddDiagnostic(_roResult, "system.simulationSpace", "Expected 'Local' or 'World'.");
      return false;
    }
  }

  if (const auto itStopPolicy = _roSysObj.find("stopPolicy"); itStopPolicy != _roSysObj.end())
  {
    if (!itStopPolicy->is_string() ||
        !ParseStopPolicy(itStopPolicy->get_ref<const std::string&>(), _roOutCfg.m_eStopPolicy))
    {
      AddDiagnostic(_roResult, "system.stopPolicy", "Expected 'Complete' or 'Kill'.");
      return false;
    }
  }

  if (const auto itBoundsMode = _roSysObj.find("boundsMode"); itBoundsMode != _roSysObj.end())
  {
    if (!itBoundsMode->is_string() ||
        !ParseBoundsMode(itBoundsMode->get_ref<const std::string&>(), _roOutCfg.m_eBoundsMode))
    {
      AddDiagnostic(_roResult, "system.boundsMode", "Expected 'Dynamic' or 'Fixed'.");
      return false;
    }
  }

  if (const auto itClock = _roSysObj.find("clock"); itClock != _roSysObj.end())
  {
    if (!itClock->is_object())
    {
      AddDiagnostic(_roResult, "system.clock", "Field 'system.clock' must be a JSON object.");
      return false;
    }

    SPsyClockConfig& roClock = _roOutCfg.m_oClockConfig;
    if (const auto itTimeMode = itClock->find("timeMode"); itTimeMode != itClock->end())
    {
      if (!itTimeMode->is_string() ||
          !ParseTimeMode(itTimeMode->get_ref<const std::string&>(), roClock.m_eTimeMode))
      {
        AddDiagnostic(_roResult, "system.clock.timeMode", "Expected 'Scaled' or 'Unscaled'.");
        return false;
      }
    }

    if (!ReadOptionalBool(*itClock, "useFixedStep", "system.clock", roClock.m_bUseFixedStep, _roResult) ||
        !ReadOptionalFloat(*itClock, "fixedDeltaTime", "system.clock", 0.0f, 0.0f, true, false, true, roClock.m_fFixedDeltaTime, _roResult) ||
        !ReadOptionalFloat(*itClock, "maxDeltaTime", "system.clock", 0.0f, 0.0f, true, false, false, roClock.m_fMaxDeltaTime, _roResult) ||
        !ReadOptionalUInt32(*itClock, "maxFixedSteps", "system.clock", 1u, 1024u, roClock.m_uMaxFixedSteps, _roResult) ||
        !ReadOptionalFloat(*itClock, "warmupTime", "system.clock", 0.0f, 0.0f, true, false, false, roClock.m_fWarmupTime, _roResult) ||
        !ReadOptionalFloat(*itClock, "warmupStep", "system.clock", 0.0f, 0.0f, true, false, true, roClock.m_fWarmupStepDeltaTime, _roResult) ||
        !ReadOptionalFloat(*itClock, "warmupStepDeltaTime", "system.clock", 0.0f, 0.0f, true, false, true, roClock.m_fWarmupStepDeltaTime, _roResult) ||
        !ReadOptionalUInt32(*itClock, "maxWarmupSteps", "system.clock", 1u, 4096u, roClock.m_uMaxWarmupSteps, _roResult))
    {
      return false;
    }
  }

  return true;
}

[[nodiscard]] bool ParseCustomChannels(
    const Json& _roArray,
    CChannelRegistry& _roRegistry,
    SPsyLoadResult& _roResult)
{
  if (!_roArray.is_array())
  {
    AddDiagnostic(_roResult, "customChannels", "Field 'customChannels' must be an array.");
    return false;
  }

  for (size_t uIdx = 0u; uIdx < _roArray.size(); ++uIdx)
  {
    const std::string sPath = MakeIndexPath("customChannels", uIdx);
    const Json& roItem = _roArray[uIdx];
    if (!roItem.is_object())
    {
      AddDiagnostic(_roResult, sPath, "Custom channel entry must be an object.");
      return false;
    }

    const auto itName = roItem.find("name");
    if ((itName == roItem.end()) || !itName->is_string() || itName->get_ref<const std::string&>().empty())
    {
      AddDiagnostic(_roResult, MakeFieldPath(sPath, "name"), "Custom channel requires a non-empty string 'name'.");
      return false;
    }

    const std::string& rsName = itName->get_ref<const std::string&>();
    EAttributeNamespace eNamespace = EAttributeNamespace::Particle;
    if (!CChannelRegistry::ParseAttributeName(rsName, eNamespace))
    {
      AddDiagnostic(
          _roResult,
          MakeFieldPath(sPath, "name"),
          "Invalid channel namespace prefix. Expected 'System.', 'Set.', or 'Particle.'.");
      return false;
    }

    EChannelScalarType eScalarType = EChannelScalarType::Float32;
    if (const auto itType = roItem.find("type"); itType != roItem.end())
    {
      if (!itType->is_string() || !ParseScalarType(itType->get_ref<const std::string&>(), eScalarType))
      {
        AddDiagnostic(
            _roResult,
            MakeFieldPath(sPath, "type"),
            "Expected scalar type 'Float32', 'UInt32', or 'Int32'.");
        return false;
      }
    }

    SChannelDefaultValue oDefault{};
    if (const auto itDef = roItem.find("default"); itDef != roItem.end())
    {
      const std::string sDefPath = MakeFieldPath(sPath, "default");
      if (eScalarType == EChannelScalarType::Float32)
      {
        float fVal = 0.0f;
        if (!ReadFiniteFloat(*itDef, sDefPath, 0.0f, 0.0f, false, false, false, fVal, _roResult))
        {
          return false;
        }
        oDefault = SChannelDefaultValue::FromFloat(fVal);
      }
      else if (eScalarType == EChannelScalarType::UInt32)
      {
        uint64_t uVal = 0ULL;
        if (!ReadUInt64Value(
                *itDef,
                sDefPath,
                0ULL,
                static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()),
                uVal,
                _roResult))
        {
          return false;
        }
        oDefault = SChannelDefaultValue::FromUInt(static_cast<uint32_t>(uVal));
      }
      else
      {
        if (!itDef->is_number_integer() || itDef->is_boolean())
        {
          AddDiagnostic(_roResult, sDefPath, "Expected a signed 32-bit integer default value.");
          return false;
        }
        const int64_t iVal = itDef->get<int64_t>();
        if ((iVal < static_cast<int64_t>((std::numeric_limits<int32_t>::min)())) ||
            (iVal > static_cast<int64_t>((std::numeric_limits<int32_t>::max)())))
        {
          AddDiagnostic(_roResult, sDefPath, "Default Int32 value is out of range.");
          return false;
        }
        oDefault = SChannelDefaultValue::FromInt(static_cast<int32_t>(iVal));
      }
    }

    const ChannelId uChannelId = _roRegistry.RegisterChannel(rsName, eScalarType, oDefault);
    if (uChannelId == kInvalidChannelId)
    {
      AddDiagnostic(
          _roResult,
          MakeFieldPath(sPath, "name"),
          "Failed to register custom channel (name too long, type conflict, or registry full).");
      return false;
    }
  }

  return true;
}

[[nodiscard]] bool ParseCurves(
    const Json& _roArray,
    CParticleSystemAsset& _roAsset,
    SPsyLoadResult& _roResult)
{
  if (!_roArray.is_array())
  {
    AddDiagnostic(_roResult, "curves", "Field 'curves' must be an array.");
    return false;
  }

  for (size_t uIdx = 0u; uIdx < _roArray.size(); ++uIdx)
  {
    const std::string sPath = MakeIndexPath("curves", uIdx);
    const Json& roItem = _roArray[uIdx];
    if (!roItem.is_object())
    {
      AddDiagnostic(_roResult, sPath, "Curve entry must be an object.");
      return false;
    }

    const auto itName = roItem.find("name");
    if ((itName == roItem.end()) || !itName->is_string() || itName->get_ref<const std::string&>().empty())
    {
      AddDiagnostic(_roResult, MakeFieldPath(sPath, "name"), "Curve requires a non-empty string 'name'.");
      return false;
    }
    const std::string& rsName = itName->get_ref<const std::string&>();
    if (_roAsset.FindCurveLut(rsName) != nullptr)
    {
      AddDiagnostic(_roResult, MakeFieldPath(sPath, "name"), "Duplicate curve LUT name.");
      return false;
    }

    uint32_t uSampleCount = kPsyLutDefaultSampleCount;
    if (!ReadOptionalUInt32(
            roItem,
            "sampleCount",
            sPath,
            kPsyLutMinSampleCount,
            kPsyLutMaxSampleCount,
            uSampleCount,
            _roResult))
    {
      return false;
    }

    const auto itKeys = roItem.find("keyframes");
    if ((itKeys == roItem.end()) || !itKeys->is_array() || itKeys->empty())
    {
      AddDiagnostic(
          _roResult,
          MakeFieldPath(sPath, "keyframes"),
          "Curve requires a non-empty 'keyframes' array.");
      return false;
    }

    std::vector<SCurveKeyframe> vctKeys;
    vctKeys.reserve(itKeys->size());
    for (size_t uKeyIdx = 0u; uKeyIdx < itKeys->size(); ++uKeyIdx)
    {
      const std::string sKeyPath = MakeIndexPath(MakeFieldPath(sPath, "keyframes"), uKeyIdx);
      const Json& roKeyObj = (*itKeys)[uKeyIdx];
      if (!roKeyObj.is_object())
      {
        AddDiagnostic(_roResult, sKeyPath, "Curve keyframe must be an object.");
        return false;
      }

      const auto itTime = roKeyObj.find("time");
      const auto itValue = roKeyObj.find("value");
      if ((itTime == roKeyObj.end()) || (itValue == roKeyObj.end()))
      {
        AddDiagnostic(_roResult, sKeyPath, "Curve keyframe requires both 'time' and 'value'.");
        return false;
      }

      SCurveKeyframe oKey{};
      if (!ReadFiniteFloat(*itTime, MakeFieldPath(sKeyPath, "time"), 0.0f, 1.0f, true, true, false, oKey.m_fTime, _roResult) ||
          !ReadFiniteFloat(*itValue, MakeFieldPath(sKeyPath, "value"), 0.0f, 0.0f, false, false, false, oKey.m_fValue, _roResult))
      {
        return false;
      }

      if (const auto itInterp = roKeyObj.find("interp"); itInterp != roKeyObj.end())
      {
        if (!itInterp->is_string() ||
            !ParseCurveInterpolation(itInterp->get_ref<const std::string&>(), oKey.m_eInterpolation))
        {
          AddDiagnostic(
              _roResult,
              MakeFieldPath(sKeyPath, "interp"),
              "Expected interpolation mode 'Linear', 'Step', or 'SmoothStep'.");
          return false;
        }
      }

      vctKeys.push_back(oKey);
    }

    CCurveLut oLut{};
    if (!oLut.Bake(vctKeys.data(), static_cast<uint32_t>(vctKeys.size()), uSampleCount))
    {
      AddDiagnostic(_roResult, sPath, "Failed to bake curve LUT from keyframes.");
      return false;
    }

    (void)_roAsset.AddCurveLut(rsName, oLut);
  }

  return true;
}

[[nodiscard]] bool ParseGradients(
    const Json& _roArray,
    CParticleSystemAsset& _roAsset,
    SPsyLoadResult& _roResult)
{
  if (!_roArray.is_array())
  {
    AddDiagnostic(_roResult, "gradients", "Field 'gradients' must be an array.");
    return false;
  }

  for (size_t uIdx = 0u; uIdx < _roArray.size(); ++uIdx)
  {
    const std::string sPath = MakeIndexPath("gradients", uIdx);
    const Json& roItem = _roArray[uIdx];
    if (!roItem.is_object())
    {
      AddDiagnostic(_roResult, sPath, "Gradient entry must be an object.");
      return false;
    }

    const auto itName = roItem.find("name");
    if ((itName == roItem.end()) || !itName->is_string() || itName->get_ref<const std::string&>().empty())
    {
      AddDiagnostic(_roResult, MakeFieldPath(sPath, "name"), "Gradient requires a non-empty string 'name'.");
      return false;
    }
    const std::string& rsName = itName->get_ref<const std::string&>();
    if (_roAsset.FindColorGradientLut(rsName) != nullptr)
    {
      AddDiagnostic(_roResult, MakeFieldPath(sPath, "name"), "Duplicate color gradient LUT name.");
      return false;
    }

    uint32_t uSampleCount = kPsyLutDefaultSampleCount;
    if (!ReadOptionalUInt32(
            roItem,
            "sampleCount",
            sPath,
            kPsyLutMinSampleCount,
            kPsyLutMaxSampleCount,
            uSampleCount,
            _roResult))
    {
      return false;
    }

    const auto itKeys = roItem.find("keyframes");
    if ((itKeys == roItem.end()) || !itKeys->is_array() || itKeys->empty())
    {
      AddDiagnostic(
          _roResult,
          MakeFieldPath(sPath, "keyframes"),
          "Gradient requires a non-empty 'keyframes' array.");
      return false;
    }

    std::vector<SColorGradientKeyframe> vctKeys;
    vctKeys.reserve(itKeys->size());
    for (size_t uKeyIdx = 0u; uKeyIdx < itKeys->size(); ++uKeyIdx)
    {
      const std::string sKeyPath = MakeIndexPath(MakeFieldPath(sPath, "keyframes"), uKeyIdx);
      const Json& roKeyObj = (*itKeys)[uKeyIdx];
      if (!roKeyObj.is_object())
      {
        AddDiagnostic(_roResult, sKeyPath, "Gradient keyframe must be an object.");
        return false;
      }

      const auto itTime = roKeyObj.find("time");
      const auto itColor = roKeyObj.find("color");
      if ((itTime == roKeyObj.end()) || (itColor == roKeyObj.end()))
      {
        AddDiagnostic(_roResult, sKeyPath, "Gradient keyframe requires both 'time' and 'color'.");
        return false;
      }

      SColorGradientKeyframe oKey{};
      if (!ReadFiniteFloat(*itTime, MakeFieldPath(sKeyPath, "time"), 0.0f, 1.0f, true, true, false, oKey.m_fTime, _roResult))
      {
        return false;
      }

      const std::string sColorPath = MakeFieldPath(sKeyPath, "color");
      if (!itColor->is_array() || (itColor->size() != 4u))
      {
        AddDiagnostic(_roResult, sColorPath, "Gradient keyframe 'color' must be a 4-element linear HDR RGBA array.");
        return false;
      }

      float fR = 0.0f;
      float fG = 0.0f;
      float fB = 0.0f;
      float fA = 1.0f;
      if (!ReadFiniteFloat((*itColor)[0u], MakeIndexPath(sColorPath, 0u), 0.0f, 0.0f, true, false, false, fR, _roResult) ||
          !ReadFiniteFloat((*itColor)[1u], MakeIndexPath(sColorPath, 1u), 0.0f, 0.0f, true, false, false, fG, _roResult) ||
          !ReadFiniteFloat((*itColor)[2u], MakeIndexPath(sColorPath, 2u), 0.0f, 0.0f, true, false, false, fB, _roResult) ||
          !ReadFiniteFloat((*itColor)[3u], MakeIndexPath(sColorPath, 3u), 0.0f, 1.0f, true, true, false, fA, _roResult))
      {
        return false;
      }
      oKey.m_v4LinearColor = core::math::Vec4(fR, fG, fB, fA);

      if (const auto itInterp = roKeyObj.find("interp"); itInterp != roKeyObj.end())
      {
        if (!itInterp->is_string() ||
            !ParseCurveInterpolation(itInterp->get_ref<const std::string&>(), oKey.m_eInterpolation))
        {
          AddDiagnostic(
              _roResult,
              MakeFieldPath(sKeyPath, "interp"),
              "Expected interpolation mode 'Linear', 'Step', or 'SmoothStep'.");
          return false;
        }
      }

      vctKeys.push_back(oKey);
    }

    CColorGradientLut oLut{};
    if (!oLut.Bake(vctKeys.data(), static_cast<uint32_t>(vctKeys.size()), uSampleCount))
    {
      AddDiagnostic(_roResult, sPath, "Failed to bake color gradient LUT from keyframes.");
      return false;
    }

    (void)_roAsset.AddColorGradientLut(rsName, oLut);
  }

  return true;
}

[[nodiscard]] bool ValidateChannelOrVectorName(
    const CChannelRegistry& _roRegistry,
    std::string_view _svName,
    std::string_view _svFieldPath,
    SPsyLoadResult& _roResult)
{
  EAttributeNamespace eNamespace = EAttributeNamespace::Particle;
  if (!CChannelRegistry::ParseAttributeName(_svName, eNamespace))
  {
    AddDiagnostic(
        _roResult,
        _svFieldPath,
        "Invalid channel namespace prefix. Expected 'System.', 'Set.', or 'Particle.'.");
    return false;
  }

  if (_roRegistry.FindChannel(_svName) != kInvalidChannelId)
  {
    return true;
  }

  SVectorChannelGroup oGroup{};
  if (_roRegistry.ResolveVectorGroup(_svName, oGroup) && (oGroup.m_uComponentCount > 0u))
  {
    return true;
  }

  AddDiagnostic(_roResult, _svFieldPath, "Unknown channel or vector group name.");
  return false;
}

[[nodiscard]] bool ParseCutoutVerticesArray(
    const Json& _roArray,
    std::string_view _svFieldPath,
    SPsyCutoutPolygon& _roOutCutout,
    SPsyLoadResult& _roResult)
{
  if (!_roArray.is_array())
  {
    AddDiagnostic(_roResult, _svFieldPath, "Cutout vertices must be an array of 3..8 [u, v] pairs.");
    return false;
  }

  if ((_roArray.size() < kPsyMinCutoutVertices) || (_roArray.size() > kPsyMaxCutoutVertices))
  {
    AddDiagnostic(_roResult, _svFieldPath, "Cutout polygon must contain between 3 and 8 vertices.");
    return false;
  }

  core::math::Vec2 av2Verts[kPsyMaxCutoutVertices]{};
  for (size_t uIdx = 0u; uIdx < _roArray.size(); ++uIdx)
  {
    const std::string sVertPath = MakeIndexPath(_svFieldPath, uIdx);
    const Json& roPair = _roArray[uIdx];
    if (!roPair.is_array() || (roPair.size() != 2u))
    {
      AddDiagnostic(_roResult, sVertPath, "Each cutout vertex must be a [u, v] array of 2 numbers in [0, 1].");
      return false;
    }

    float fU = 0.0f;
    float fV = 0.0f;
    if (!ReadFiniteFloat(roPair[0], MakeIndexPath(sVertPath, 0u), 0.0f, 1.0f, true, true, false, fU, _roResult) ||
        !ReadFiniteFloat(roPair[1], MakeIndexPath(sVertPath, 1u), 0.0f, 1.0f, true, true, false, fV, _roResult))
    {
      return false;
    }
    av2Verts[uIdx] = core::math::Vec2(fU, fV);
  }

  std::string sValidateErr;
  if (!ValidateAndBuildCutoutPolygon(
          av2Verts,
          static_cast<uint32_t>(_roArray.size()),
          _roOutCutout,
          &sValidateErr))
  {
    AddDiagnostic(_roResult, _svFieldPath, sValidateErr.empty() ? "Invalid cutout polygon." : sValidateErr);
    return false;
  }

  return true;
}

[[nodiscard]] bool ParseCutoutSpec(
    const Json& _roCutoutVal,
    std::string_view _svFieldPath,
    SPsyCutoutPolygon& _roOutCutout,
    SPsyLoadResult& _roResult)
{
  if (_roCutoutVal.is_array())
  {
    return ParseCutoutVerticesArray(_roCutoutVal, _svFieldPath, _roOutCutout, _roResult);
  }

  if (!_roCutoutVal.is_object())
  {
    AddDiagnostic(
        _roResult,
        _svFieldPath,
        "Field 'cutout' must be an array of 3..8 [u, v] vertices or a cutout configuration object.");
    return false;
  }

  if (const auto itVerts = _roCutoutVal.find("vertices"); itVerts != _roCutoutVal.end())
  {
    return ParseCutoutVerticesArray(
        *itVerts,
        MakeFieldPath(_svFieldPath, "vertices"),
        _roOutCutout,
        _roResult);
  }

  std::string sMode = "Auto";
  if (const auto itMode = _roCutoutVal.find("mode"); itMode != _roCutoutVal.end())
  {
    if (!itMode->is_string())
    {
      AddDiagnostic(_roResult, MakeFieldPath(_svFieldPath, "mode"), "Cutout 'mode' must be a string.");
      return false;
    }
    sMode = itMode->get_ref<const std::string&>();
  }

  if ((sMode == "Quad") || (sMode == "None") || (sMode == "Off"))
  {
    _roOutCutout = SPsyCutoutPolygon::MakeDefaultQuad();
    _roOutCutout.m_bAutoCutout = 0u;
    return true;
  }

  if ((sMode != "Auto") && (sMode != "auto") && (sMode != "AlphaHull"))
  {
    AddDiagnostic(
        _roResult,
        MakeFieldPath(_svFieldPath, "mode"),
        "Expected cutout mode 'Auto', 'AlphaHull', 'Quad', or explicit 'vertices'.");
    return false;
  }

  SPsyCutoutPolygon oAuto = SPsyCutoutPolygon::MakeDefaultQuad();
  oAuto.m_bAutoCutout = 1u;

  if (const auto itThresh = _roCutoutVal.find("alphaThreshold"); itThresh != _roCutoutVal.end())
  {
    const std::string sThreshPath = MakeFieldPath(_svFieldPath, "alphaThreshold");
    float fThresh = 0.0f;
    if (!ReadFiniteFloat(*itThresh, sThreshPath, 0.0f, 255.0f, true, true, false, fThresh, _roResult))
    {
      return false;
    }
    if (itThresh->is_number_float() && (fThresh <= 1.0f))
    {
      oAuto.m_uAlphaThreshold = static_cast<uint8_t>(std::clamp(std::lround(fThresh * 255.0f), 0L, 254L));
    }
    else
    {
      oAuto.m_uAlphaThreshold = static_cast<uint8_t>(std::clamp(std::lround(fThresh), 0L, 254L));
    }
  }

  uint32_t uMaxVerts = kPsyMaxCutoutVertices;
  if (!ReadOptionalUInt32(
          _roCutoutVal,
          "maxVertices",
          _svFieldPath,
          kPsyMinCutoutVertices,
          kPsyMaxCutoutVertices,
          uMaxVerts,
          _roResult))
  {
    return false;
  }
  oAuto.m_uMaxVertices = static_cast<uint8_t>(uMaxVerts);

  float fMinSavings = kPsyDefaultCutoutMinAreaSavings;
  if (!ReadOptionalFloat(
          _roCutoutVal,
          "minAreaSavings",
          _svFieldPath,
          0.0f,
          0.99f,
          true,
          true,
          false,
          fMinSavings,
          _roResult))
  {
    return false;
  }
  oAuto.m_fMinAreaSavings = fMinSavings;

  _roOutCutout = oAuto;
  return true;
}

[[nodiscard]] bool ParseModuleParams(
    const Json& _roParamsObj,
    std::string_view _svParamsPath,
    SPsyModuleDesc& _roModDesc,
    SPsyLoadResult& _roResult)
{
  if (!_roParamsObj.is_object())
  {
    AddDiagnostic(_roResult, _svParamsPath, "Module 'params' must be a JSON object.");
    return false;
  }

  for (auto it = _roParamsObj.begin(); it != _roParamsObj.end(); ++it)
  {
    const std::string sParamPath = MakeFieldPath(_svParamsPath, it.key());
    const Json& roVal = it.value();

    // Handle structured "cutout" parameter directly on the module descriptor.
    if (it.key() == "cutout")
    {
      if (!ParseCutoutSpec(roVal, sParamPath, _roModDesc.m_oCutout, _roResult))
      {
        return false;
      }
      _roModDesc.m_bHasCutoutConfig = true;
      continue;
    }

    SPsyModuleParam oParam{};
    oParam.m_sName = it.key();

    if (roVal.is_boolean())
    {
      const bool bVal = roVal.get<bool>();
      oParam.m_v4Value = core::math::Vec4(bVal ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
      oParam.m_uComponentCount = 1u;
      if ((it.key() == "autoCutout") && bVal && !_roModDesc.m_bHasCutoutConfig)
      {
        _roModDesc.m_oCutout = SPsyCutoutPolygon::MakeDefaultQuad();
        _roModDesc.m_oCutout.m_bAutoCutout = 1u;
        _roModDesc.m_bHasCutoutConfig = true;
      }
    }
    else if (roVal.is_string())
    {
      oParam.m_bIsString = true;
      oParam.m_sStringValue = roVal.get_ref<const std::string&>();
      oParam.m_uComponentCount = 0u;
    }
    else if (roVal.is_number())
    {
      float fX = 0.0f;
      if (!ReadFiniteFloat(roVal, sParamPath, 0.0f, 0.0f, false, false, false, fX, _roResult))
      {
        return false;
      }
      oParam.m_v4Value = core::math::Vec4(fX, 0.0f, 0.0f, 0.0f);
      oParam.m_uComponentCount = 1u;
    }
    else if (roVal.is_array() && (roVal.size() >= 1u) && (roVal.size() <= 8u))
    {
      float afComps[8]{0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
      for (size_t uComp = 0u; uComp < roVal.size(); ++uComp)
      {
        if (!ReadFiniteFloat(
                roVal[uComp],
                MakeIndexPath(sParamPath, uComp),
                0.0f,
                0.0f,
                false,
                false,
                false,
                afComps[uComp],
                _roResult))
        {
          return false;
        }
      }
      oParam.m_v4Value = core::math::Vec4(afComps[0], afComps[1], afComps[2], afComps[3]);
      oParam.m_afExtraValues[0] = afComps[4];
      oParam.m_afExtraValues[1] = afComps[5];
      oParam.m_afExtraValues[2] = afComps[6];
      oParam.m_afExtraValues[3] = afComps[7];
      oParam.m_uComponentCount = static_cast<uint8_t>(roVal.size());
    }
    else
    {
      AddDiagnostic(_roResult, sParamPath, "Module param must be a finite number, boolean, string, or array of 1..8 finite numbers.");
      return false;
    }

    _roModDesc.m_vctParams.push_back(std::move(oParam));
  }

  return true;
}

[[nodiscard]] bool ParseSets(
    const Json& _roArray,
    CParticleSystemAsset& _roAsset,
    SPsyLoadResult& _roResult)
{
  if (!_roArray.is_array())
  {
    AddDiagnostic(_roResult, "sets", "Field 'sets' must be an array.");
    return false;
  }

  if (_roArray.size() > kMaxParticleSetsPerSystem)
  {
    AddDiagnostic(_roResult, "sets", "Exceeded maximum number of particle sets per system (32).");
    return false;
  }

  const CChannelRegistry& roRegistry = _roAsset.GetChannelRegistry();

  for (size_t uSetIdx = 0u; uSetIdx < _roArray.size(); ++uSetIdx)
  {
    const std::string sSetPath = MakeIndexPath("sets", uSetIdx);
    const Json& roSetObj = _roArray[uSetIdx];
    if (!roSetObj.is_object())
    {
      AddDiagnostic(_roResult, sSetPath, "Particle set entry must be a JSON object.");
      return false;
    }

    SParticleSetAssetDesc oSetDesc{};

    if (const auto itName = roSetObj.find("name"); itName != roSetObj.end())
    {
      if (!itName->is_string())
      {
        AddDiagnostic(_roResult, MakeFieldPath(sSetPath, "name"), "Set 'name' must be a string.");
        return false;
      }
      oSetDesc.m_sName = itName->get_ref<const std::string&>();
    }

    if (!ReadOptionalUInt32(roSetObj, "maxParticles", sSetPath, 0u, 1000000u, oSetDesc.m_uMaxParticles, _roResult) ||
        !ReadOptionalUInt32(roSetObj, "eventBufferCapacity", sSetPath, 0u, 1000000u, oSetDesc.m_uEventBufferCapacity, _roResult) ||
        !ReadOptionalFloat(roSetObj, "duration", sSetPath, 0.0f, 0.0f, true, false, false, oSetDesc.m_fDuration, _roResult) ||
        !ReadOptionalFloat(roSetObj, "startDelay", sSetPath, 0.0f, 0.0f, true, false, false, oSetDesc.m_fStartDelay, _roResult) ||
        !ReadOptionalBool(roSetObj, "loop", sSetPath, oSetDesc.m_bLoop, _roResult) ||
        !ReadOptionalBounds(roSetObj, "bounds", sSetPath, oSetDesc.m_oFixedLocalBounds, _roResult) ||
        !ReadOptionalBounds(roSetObj, "fixedBounds", sSetPath, oSetDesc.m_oFixedLocalBounds, _roResult) ||
        !ReadOptionalFloat(roSetObj, "boundsPadding", sSetPath, 0.0f, 0.0f, true, false, false, oSetDesc.m_fBoundsPadding, _roResult) ||
        !ReadOptionalBool(roSetObj, "emitBirthEvents", sSetPath, oSetDesc.m_bEmitBirthEvents, _roResult) ||
        !ReadOptionalBool(roSetObj, "emitDeathEvents", sSetPath, oSetDesc.m_bEmitDeathEvents, _roResult) ||
        !ReadOptionalBool(roSetObj, "emitLocationEvents", sSetPath, oSetDesc.m_bEmitLocationEvents, _roResult) ||
        !ReadOptionalFloat(roSetObj, "locationEventInterval", sSetPath, 0.0f, 0.0f, true, false, false, oSetDesc.m_fLocationEventInterval, _roResult) ||
        !ReadOptionalUInt32(roSetObj, "maxLocationEventsPerStep", sSetPath, 0u, 1000000u, oSetDesc.m_uMaxLocationEventsPerStep, _roResult) ||
        !ReadOptionalFloat(roSetObj, "constantSpawnRate", sSetPath, 0.0f, 0.0f, true, false, false, oSetDesc.m_fConstantSpawnRate, _roResult) ||
        !ReadOptionalUInt32(roSetObj, "initialBurstCount", sSetPath, 0u, 1000000u, oSetDesc.m_uInitialBurstCount, _roResult) ||
        !ReadOptionalUInt64(roSetObj, "streamSalt", sSetPath, oSetDesc.m_uStreamSalt, _roResult))
    {
      return false;
    }

    if (const auto itCompaction = roSetObj.find("compactionMode"); itCompaction != roSetObj.end())
    {
      if (!itCompaction->is_string() ||
          !ParseCompactionMode(itCompaction->get_ref<const std::string&>(), oSetDesc.m_eCompactionMode))
      {
        AddDiagnostic(
            _roResult,
            MakeFieldPath(sSetPath, "compactionMode"),
            "Expected 'OverwriteAndPop' or 'RingBufferFIFO'.");
        return false;
      }
    }

    if (const auto itOverflow = roSetObj.find("overflowPolicy"); itOverflow != roSetObj.end())
    {
      if (!itOverflow->is_string() ||
          !ParseOverflowPolicy(itOverflow->get_ref<const std::string&>(), oSetDesc.m_eOverflowPolicy))
      {
        AddDiagnostic(
            _roResult,
            MakeFieldPath(sSetPath, "overflowPolicy"),
            "Expected 'DropNew' or 'RecycleOldest'.");
        return false;
      }
    }

    if (const auto itEvOverflow = roSetObj.find("eventOverflowPolicy"); itEvOverflow != roSetObj.end())
    {
      if (!itEvOverflow->is_string() ||
          !ParseEventOverflowPolicy(itEvOverflow->get_ref<const std::string&>(), oSetDesc.m_eEventOverflowPolicy))
      {
        AddDiagnostic(
            _roResult,
            MakeFieldPath(sSetPath, "eventOverflowPolicy"),
            "Expected 'OverwriteOldest' or 'DropNew'.");
        return false;
      }
    }

    if (const auto itSimSpace = roSetObj.find("simulationSpace"); itSimSpace != roSetObj.end())
    {
      if (!itSimSpace->is_string() ||
          !ParseSimulationSpace(itSimSpace->get_ref<const std::string&>(), oSetDesc.m_eSimulationSpace))
      {
        AddDiagnostic(_roResult, MakeFieldPath(sSetPath, "simulationSpace"), "Expected 'Local' or 'World'.");
        return false;
      }
      oSetDesc.m_bOverrideSimulationSpace = true;
    }

    if (const auto itStopPolicy = roSetObj.find("stopPolicy"); itStopPolicy != roSetObj.end())
    {
      if (!itStopPolicy->is_string() ||
          !ParseStopPolicy(itStopPolicy->get_ref<const std::string&>(), oSetDesc.m_eStopPolicy))
      {
        AddDiagnostic(_roResult, MakeFieldPath(sSetPath, "stopPolicy"), "Expected 'Complete' or 'Kill'.");
        return false;
      }
    }

    if (const auto itBoundsMode = roSetObj.find("boundsMode"); itBoundsMode != roSetObj.end())
    {
      if (!itBoundsMode->is_string() ||
          !ParseBoundsMode(itBoundsMode->get_ref<const std::string&>(), oSetDesc.m_eBoundsMode))
      {
        AddDiagnostic(_roResult, MakeFieldPath(sSetPath, "boundsMode"), "Expected 'Dynamic' or 'Fixed'.");
        return false;
      }
    }

    if (const auto itChunkSize = roSetObj.find("simChunkSize"); itChunkSize != roSetObj.end())
    {
      uint32_t uChunk = 0u;
      if (!ReadOptionalUInt32(roSetObj, "simChunkSize", sSetPath, 1u, 1024u, uChunk, _roResult))
      {
        return false;
      }
      if ((uChunk != kTransientChunkSize64) && (uChunk != kTransientChunkSize128))
      {
        AddDiagnostic(
            _roResult,
            MakeFieldPath(sSetPath, "simChunkSize"),
            "Field 'simChunkSize' must be 64 or 128.");
        return false;
      }
      oSetDesc.m_uSimChunkSize = uChunk;
    }

    if (const auto itEvSource = roSetObj.find("eventSourceSetIndex"); itEvSource != roSetObj.end())
    {
      const std::string sEvPath = MakeFieldPath(sSetPath, "eventSourceSetIndex");
      if (itEvSource->is_null())
      {
        oSetDesc.m_uEventSourceSetIndex = kInvalidSetIndex;
      }
      else
      {
        uint64_t uVal = 0ULL;
        if (!ReadUInt64Value(*itEvSource, sEvPath, 0ULL, kMaxParticleSetsPerSystem - 1u, uVal, _roResult))
        {
          return false;
        }
        oSetDesc.m_uEventSourceSetIndex = static_cast<uint16_t>(uVal);
      }
    }

    if (const auto itSpawnPerEv = roSetObj.find("spawnPerReadEvent"); itSpawnPerEv != roSetObj.end())
    {
      uint32_t uVal = 0u;
      if (!ReadOptionalUInt32(roSetObj, "spawnPerReadEvent", sSetPath, 0u, 65535u, uVal, _roResult))
      {
        return false;
      }
      oSetDesc.m_uSpawnPerReadEvent = static_cast<uint16_t>(uVal);
    }

    if (const auto itTrigEv = roSetObj.find("triggerEventType"); itTrigEv != roSetObj.end())
    {
      if (!itTrigEv->is_string() ||
          !ParseEventType(itTrigEv->get_ref<const std::string&>(), oSetDesc.m_eTriggerEventType))
      {
        AddDiagnostic(
            _roResult,
            MakeFieldPath(sSetPath, "triggerEventType"),
            "Expected 'Birth', 'Death', 'Location', 'Collision', or 'Custom'.");
        return false;
      }
    }

    if (const auto itChannels = roSetObj.find("channels"); itChannels != roSetObj.end())
    {
      const std::string sChArrayPath = MakeFieldPath(sSetPath, "channels");
      if (!itChannels->is_array())
      {
        AddDiagnostic(_roResult, sChArrayPath, "Field 'channels' must be an array of channel names.");
        return false;
      }

      for (size_t uChIdx = 0u; uChIdx < itChannels->size(); ++uChIdx)
      {
        const std::string sChPath = MakeIndexPath(sChArrayPath, uChIdx);
        const Json& roChName = (*itChannels)[uChIdx];
        if (!roChName.is_string() || roChName.get_ref<const std::string&>().empty())
        {
          AddDiagnostic(_roResult, sChPath, "Channel entry must be a non-empty string.");
          return false;
        }

        const std::string& rsChName = roChName.get_ref<const std::string&>();
        EAttributeNamespace eNs = EAttributeNamespace::Particle;
        if (!CChannelRegistry::ParseAttributeName(rsChName, eNs))
        {
          AddDiagnostic(
              _roResult,
              sChPath,
              "Invalid channel namespace prefix. Expected 'System.', 'Set.', or 'Particle.'.");
          return false;
        }

        const ChannelId uScalarId = roRegistry.FindChannel(rsChName);
        if (uScalarId != kInvalidChannelId)
        {
          if (!oSetDesc.AddChannel(uScalarId))
          {
            AddDiagnostic(_roResult, sChPath, "Exceeded maximum active channels per set (64).");
            return false;
          }
          continue;
        }

        SVectorChannelGroup oGroup{};
        if (roRegistry.ResolveVectorGroup(rsChName, oGroup) && (oGroup.m_uComponentCount > 0u))
        {
          for (uint8_t uComp = 0u; uComp < oGroup.m_uComponentCount; ++uComp)
          {
            if (!oSetDesc.AddChannel(oGroup.m_auChannels[uComp]))
            {
              AddDiagnostic(_roResult, sChPath, "Exceeded maximum active channels per set (64).");
              return false;
            }
          }
          continue;
        }

        AddDiagnostic(_roResult, sChPath, "Unknown channel or vector group name.");
        return false;
      }
    }

    if (const auto itModules = roSetObj.find("modules"); itModules != roSetObj.end())
    {
      const std::string sModsPath = MakeFieldPath(sSetPath, "modules");
      if (!itModules->is_array())
      {
        AddDiagnostic(_roResult, sModsPath, "Field 'modules' must be an array.");
        return false;
      }

      for (size_t uModIdx = 0u; uModIdx < itModules->size(); ++uModIdx)
      {
        const std::string sModPath = MakeIndexPath(sModsPath, uModIdx);
        const Json& roModObj = (*itModules)[uModIdx];
        if (!roModObj.is_object())
        {
          AddDiagnostic(_roResult, sModPath, "Module entry must be an object.");
          return false;
        }

        SPsyModuleDesc oModDesc{};

        if (const auto itStage = roModObj.find("stage"); itStage != roModObj.end())
        {
          if (!itStage->is_string() ||
              !ParseModuleStage(itStage->get_ref<const std::string&>(), oModDesc.m_eStage))
          {
            AddDiagnostic(
                _roResult,
                MakeFieldPath(sModPath, "stage"),
                "Expected module stage 'Emitter', 'Initializer', 'Updater', or 'Render'.");
            return false;
          }
        }

        const auto itType = roModObj.find("type");
        if ((itType == roModObj.end()) || !itType->is_string() || itType->get_ref<const std::string&>().empty())
        {
          AddDiagnostic(_roResult, MakeFieldPath(sModPath, "type"), "Module requires a non-empty string 'type'.");
          return false;
        }
        oModDesc.m_sType = itType->get_ref<const std::string&>();

        if (const auto itTarget = roModObj.find("targetChannel"); itTarget != roModObj.end())
        {
          const std::string sTargetPath = MakeFieldPath(sModPath, "targetChannel");
          if (!itTarget->is_string())
          {
            AddDiagnostic(_roResult, sTargetPath, "Module 'targetChannel' must be a string.");
            return false;
          }
          const std::string& rsTarget = itTarget->get_ref<const std::string&>();
          if (!rsTarget.empty())
          {
            if (!ValidateChannelOrVectorName(roRegistry, rsTarget, sTargetPath, _roResult))
            {
              return false;
            }
            oModDesc.m_sTargetChannel = rsTarget;
          }
        }

        if (const auto itLutName = roModObj.find("lutName"); itLutName != roModObj.end())
        {
          const std::string sLutPath = MakeFieldPath(sModPath, "lutName");
          if (!itLutName->is_string())
          {
            AddDiagnostic(_roResult, sLutPath, "Module 'lutName' must be a string.");
            return false;
          }
          const std::string& rsLutName = itLutName->get_ref<const std::string&>();
          if (!rsLutName.empty())
          {
            if ((_roAsset.FindCurveLut(rsLutName) == nullptr) &&
                (_roAsset.FindColorGradientLut(rsLutName) == nullptr))
            {
              AddDiagnostic(_roResult, sLutPath, "Referenced LUT name does not exist in curves or gradients.");
              return false;
            }
            oModDesc.m_sLutName = rsLutName;
          }
        }

        if (const auto itExpr = roModObj.find("expression"); itExpr != roModObj.end())
        {
          const std::string sExprPath = MakeFieldPath(sModPath, "expression");
          if (!itExpr->is_string() || itExpr->get_ref<const std::string&>().empty())
          {
            AddDiagnostic(_roResult, sExprPath, "Module 'expression' must be a non-empty string.");
            return false;
          }
          oModDesc.m_sExpression = itExpr->get_ref<const std::string&>();

          SPsyExpressionRecord oExprRecord{};
          oExprRecord.m_sName = sExprPath;
          oExprRecord.m_sSource = oModDesc.m_sExpression;
          oExprRecord.m_sTargetChannel = oModDesc.m_sTargetChannel;
          oExprRecord.m_uSetIndex = static_cast<uint16_t>(uSetIdx);
          oExprRecord.m_uModuleIndex = static_cast<uint16_t>(uModIdx);
          oExprRecord.m_eStage = oModDesc.m_eStage;
          oExprRecord.m_bCompiled = false;
          (void)_roAsset.AddExpression(std::move(oExprRecord));
        }

        if (const auto itParams = roModObj.find("params"); itParams != roModObj.end())
        {
          if (!ParseModuleParams(
                  *itParams,
                  MakeFieldPath(sModPath, "params"),
                  oModDesc,
                  _roResult))
          {
            return false;
          }
        }

        if (const auto itCutout = roModObj.find("cutout"); itCutout != roModObj.end())
        {
          if (!ParseCutoutSpec(
                  *itCutout,
                  MakeFieldPath(sModPath, "cutout"),
                  oModDesc.m_oCutout,
                  _roResult))
          {
            return false;
          }
          oModDesc.m_bHasCutoutConfig = true;
        }

        oSetDesc.m_vctDeclarativeModules.push_back(std::move(oModDesc));
      }
    }

    auto ParseEventHandlersArray = [&](const char* _pFieldKey) -> bool
    {
      const auto itHandlers = roSetObj.find(_pFieldKey);
      if (itHandlers == roSetObj.end())
      {
        return true;
      }

      const std::string sHandlersPath = MakeFieldPath(sSetPath, _pFieldKey);
      if (!itHandlers->is_array())
      {
        AddDiagnostic(_roResult, sHandlersPath, "Event handlers field must be an array.");
        return false;
      }

      for (size_t uHIdx = 0u; uHIdx < itHandlers->size(); ++uHIdx)
      {
        const std::string sHandlerPath = MakeIndexPath(sHandlersPath, uHIdx);
        const Json& roHObj = (*itHandlers)[uHIdx];
        if (!roHObj.is_object())
        {
          AddDiagnostic(_roResult, sHandlerPath, "Event handler entry must be a JSON object.");
          return false;
        }

        SPsyEventHandlerAuthoringDesc oHandler{};
        bool bHasSource = false;

        if (const auto itSrcName = roHObj.find("sourceSet"); itSrcName != roHObj.end())
        {
          const std::string sSrcPath = MakeFieldPath(sHandlerPath, "sourceSet");
          if (itSrcName->is_string() && !itSrcName->get_ref<const std::string&>().empty())
          {
            oHandler.m_sSourceSetName = itSrcName->get_ref<const std::string&>();
            bHasSource = true;
          }
          else if (itSrcName->is_number_integer() && !itSrcName->is_boolean())
          {
            uint64_t uVal = 0ULL;
            if (!ReadUInt64Value(*itSrcName, sSrcPath, 0ULL, kMaxParticleSetsPerSystem - 1u, uVal, _roResult))
            {
              return false;
            }
            oHandler.m_uSourceSetIndex = static_cast<uint16_t>(uVal);
            bHasSource = true;
          }
          else
          {
            AddDiagnostic(_roResult, sSrcPath, "Field 'sourceSet' must be a non-empty set name or valid set index.");
            return false;
          }
        }

        if (const auto itSrcIdx = roHObj.find("sourceSetIndex"); itSrcIdx != roHObj.end())
        {
          const std::string sSrcIdxPath = MakeFieldPath(sHandlerPath, "sourceSetIndex");
          uint64_t uVal = 0ULL;
          if (!ReadUInt64Value(*itSrcIdx, sSrcIdxPath, 0ULL, kMaxParticleSetsPerSystem - 1u, uVal, _roResult))
          {
            return false;
          }
          oHandler.m_uSourceSetIndex = static_cast<uint16_t>(uVal);
          bHasSource = true;
        }

        if (!bHasSource)
        {
          AddDiagnostic(_roResult, sHandlerPath, "Event handler requires 'sourceSet' or 'sourceSetIndex'.");
          return false;
        }

        if (const auto itEvType = roHObj.find("eventType"); itEvType != roHObj.end())
        {
          if (!itEvType->is_string() ||
              !ParseEventType(itEvType->get_ref<const std::string&>(), oHandler.m_eEventType))
          {
            AddDiagnostic(
                _roResult,
                MakeFieldPath(sHandlerPath, "eventType"),
                "Expected 'Birth', 'Death', 'Location', 'Collision', or 'Custom'.");
            return false;
          }
        }

        uint32_t uCustomId = 0u;
        if (!ReadOptionalUInt32(roHObj, "customEventId", sHandlerPath, 0u, 255u, uCustomId, _roResult))
        {
          return false;
        }
        oHandler.m_uCustomEventId = static_cast<uint8_t>(uCustomId);

        if (const auto itSpawnCount = roHObj.find("spawnCount"); itSpawnCount != roHObj.end())
        {
          uint32_t uExact = 1u;
          if (!ReadOptionalUInt32(roHObj, "spawnCount", sHandlerPath, 0u, 100000u, uExact, _roResult))
          {
            return false;
          }
          oHandler.m_uSpawnCountMin = uExact;
          oHandler.m_uSpawnCountMax = uExact;
        }

        if (!ReadOptionalBool(roHObj, "matchAnyCustomId", sHandlerPath, oHandler.m_bMatchAnyCustomId, _roResult) ||
            !ReadOptionalUInt32(roHObj, "spawnCountMin", sHandlerPath, 0u, 100000u, oHandler.m_uSpawnCountMin, _roResult) ||
            !ReadOptionalUInt32(roHObj, "spawnCountMax", sHandlerPath, 0u, 100000u, oHandler.m_uSpawnCountMax, _roResult) ||
            !ReadOptionalFloat(roHObj, "spawnProbability", sHandlerPath, 0.0f, 1.0f, true, true, false, oHandler.m_fSpawnProbability, _roResult) ||
            !ReadOptionalBool(roHObj, "inheritPosition", sHandlerPath, oHandler.m_bInheritPosition, _roResult) ||
            !ReadOptionalFloat(roHObj, "inheritVelocityFactor", sHandlerPath, 0.0f, 0.0f, false, false, false, oHandler.m_fInheritVelocityFactor, _roResult) ||
            !ReadOptionalBool(roHObj, "inheritColor", sHandlerPath, oHandler.m_bInheritColor, _roResult) ||
            !ReadOptionalBool(roHObj, "inheritRibbonId", sHandlerPath, oHandler.m_bInheritRibbonId, _roResult) ||
            !ReadOptionalBool(roHObj, "alignVelocityToNormal", sHandlerPath, oHandler.m_bAlignVelocityToNormal, _roResult) ||
            !ReadOptionalFloat(roHObj, "normalSpeed", sHandlerPath, 0.0f, 0.0f, false, false, false, oHandler.m_fNormalSpeed, _roResult) ||
            !ReadOptionalUInt32(roHObj, "maxEventsPerStep", sHandlerPath, 0u, 1000000u, oHandler.m_uMaxEventsPerStep, _roResult) ||
            !ReadOptionalUInt32(roHObj, "maxSpawnsPerStep", sHandlerPath, 0u, 1000000u, oHandler.m_uMaxSpawnsPerStep, _roResult))
        {
          return false;
        }

        if (oHandler.m_uSpawnCountMin > oHandler.m_uSpawnCountMax)
        {
          if (roHObj.find("spawnCountMax") == roHObj.end())
          {
            oHandler.m_uSpawnCountMax = oHandler.m_uSpawnCountMin;
          }
          else
          {
            AddDiagnostic(
                _roResult,
                MakeFieldPath(sHandlerPath, "spawnCountMin"),
                "Field 'spawnCountMin' cannot exceed 'spawnCountMax'.");
            return false;
          }
        }

        if (const auto itOffset = roHObj.find("positionOffset"); itOffset != roHObj.end())
        {
          if (!ReadVec3(*itOffset, MakeFieldPath(sHandlerPath, "positionOffset"), oHandler.m_v3PositionOffset, _roResult))
          {
            return false;
          }
        }

        oSetDesc.m_vctEventHandlers.push_back(std::move(oHandler));
      }

      return true;
    };

    if (!ParseEventHandlersArray("eventHandlers") || !ParseEventHandlersArray("subEmitters"))
    {
      return false;
    }

    if (_roAsset.AddSet(std::move(oSetDesc)) == kInvalidSetIndex)
    {
      AddDiagnostic(_roResult, sSetPath, "Failed to add particle set to asset.");
      return false;
    }
  }

  // Resolve cross-set event handlers and validate eventSourceSetIndex references now that total set count is known.
  const uint32_t uTotalSets = _roAsset.GetSetCount();
  for (uint32_t uSetIdx = 0u; uSetIdx < uTotalSets; ++uSetIdx)
  {
    SParticleSetAssetDesc* pSet = _roAsset.GetMutableSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }

    if ((pSet->m_uEventSourceSetIndex != kInvalidSetIndex) &&
        (pSet->m_uEventSourceSetIndex >= uTotalSets))
    {
      const std::string sEvPath = MakeFieldPath(MakeIndexPath("sets", uSetIdx), "eventSourceSetIndex");
      AddDiagnostic(_roResult, sEvPath, "Referenced 'eventSourceSetIndex' is out of bounds.");
      return false;
    }

    for (size_t uHIdx = 0u; uHIdx < pSet->m_vctEventHandlers.size(); ++uHIdx)
    {
      SPsyEventHandlerAuthoringDesc& roHandler = pSet->m_vctEventHandlers[uHIdx];
      const std::string sHPath =
          MakeIndexPath(MakeFieldPath(MakeIndexPath("sets", uSetIdx), "eventHandlers"), uHIdx);

      if (!roHandler.m_sSourceSetName.empty() && (roHandler.m_uSourceSetIndex == kInvalidSetIndex))
      {
        uint16_t uMatched = kInvalidSetIndex;
        for (uint32_t uSearchIdx = 0u; uSearchIdx < uTotalSets; ++uSearchIdx)
        {
          const SParticleSetAssetDesc* pCandidate = _roAsset.GetSet(uSearchIdx);
          if ((pCandidate != nullptr) && (pCandidate->m_sName == roHandler.m_sSourceSetName))
          {
            uMatched = static_cast<uint16_t>(uSearchIdx);
            break;
          }
        }

        if (uMatched == kInvalidSetIndex)
        {
          AddDiagnostic(_roResult, MakeFieldPath(sHPath, "sourceSet"), "Referenced source set name was not found.");
          return false;
        }
        roHandler.m_uSourceSetIndex = uMatched;
      }

      if ((roHandler.m_uSourceSetIndex == kInvalidSetIndex) ||
          (roHandler.m_uSourceSetIndex >= uTotalSets))
      {
        AddDiagnostic(_roResult, MakeFieldPath(sHPath, "sourceSetIndex"), "Referenced source set index is out of bounds.");
        return false;
      }
    }
  }

  const SSubEmitterGraphValidation oGraphVal =
      ValidateSubEmitterGraph(_roAsset, _roAsset.GetConfig().m_uMaxSubEmitterDepth);
  if (!oGraphVal.m_bValid)
  {
    const std::string sOffendingPath =
        (oGraphVal.m_uOffendingSetIndex != kInvalidSetIndex)
            ? MakeIndexPath("sets", oGraphVal.m_uOffendingSetIndex)
            : std::string("sets");
    if (oGraphVal.m_bHasCycle)
    {
      AddDiagnostic(_roResult, sOffendingPath, "Cyclic sub-emitter event dependency detected.");
    }
    else if (oGraphVal.m_bDepthExceeded)
    {
      AddDiagnostic(_roResult, sOffendingPath, "Sub-emitter chain depth exceeds configured maxSubEmitterDepth.");
    }
    else
    {
      AddDiagnostic(_roResult, sOffendingPath, "Invalid sub-emitter source set reference.");
    }
    return false;
  }

  return true;
}

[[nodiscard]] bool ParseTopLevelExpressions(
    const Json& _roArray,
    CParticleSystemAsset& _roAsset,
    SPsyLoadResult& _roResult)
{
  if (!_roArray.is_array())
  {
    AddDiagnostic(_roResult, "expressions", "Field 'expressions' must be an array.");
    return false;
  }

  const CChannelRegistry& roRegistry = _roAsset.GetChannelRegistry();

  for (size_t uIdx = 0u; uIdx < _roArray.size(); ++uIdx)
  {
    const std::string sPath = MakeIndexPath("expressions", uIdx);
    const Json& roItem = _roArray[uIdx];
    if (!roItem.is_object())
    {
      AddDiagnostic(_roResult, sPath, "Expression entry must be an object.");
      return false;
    }

    SPsyExpressionRecord oRecord{};

    if (const auto itName = roItem.find("name"); itName != roItem.end())
    {
      if (!itName->is_string() || itName->get_ref<const std::string&>().empty())
      {
        AddDiagnostic(_roResult, MakeFieldPath(sPath, "name"), "Expression 'name' must be a non-empty string.");
        return false;
      }
      oRecord.m_sName = itName->get_ref<const std::string&>();
    }
    else
    {
      oRecord.m_sName = sPath;
    }

    const auto itSource = roItem.find("source");
    const auto itExpr = roItem.find("expression");
    const auto itActual = (itSource != roItem.end()) ? itSource : itExpr;
    if ((itActual == roItem.end()) || !itActual->is_string() || itActual->get_ref<const std::string&>().empty())
    {
      AddDiagnostic(_roResult, MakeFieldPath(sPath, "source"), "Expression requires a non-empty string 'source'.");
      return false;
    }
    oRecord.m_sSource = itActual->get_ref<const std::string&>();

    if (const auto itTarget = roItem.find("targetChannel"); itTarget != roItem.end())
    {
      const std::string sTargetPath = MakeFieldPath(sPath, "targetChannel");
      if (!itTarget->is_string())
      {
        AddDiagnostic(_roResult, sTargetPath, "Expression 'targetChannel' must be a string.");
        return false;
      }
      const std::string& rsTarget = itTarget->get_ref<const std::string&>();
      if (!rsTarget.empty())
      {
        if (!ValidateChannelOrVectorName(roRegistry, rsTarget, sTargetPath, _roResult))
        {
          return false;
        }
        oRecord.m_sTargetChannel = rsTarget;
      }
    }

    if (const auto itStage = roItem.find("stage"); itStage != roItem.end())
    {
      if (!itStage->is_string() ||
          !ParseModuleStage(itStage->get_ref<const std::string&>(), oRecord.m_eStage))
      {
        AddDiagnostic(
            _roResult,
            MakeFieldPath(sPath, "stage"),
            "Expected stage 'Emitter', 'Initializer', 'Updater', or 'Render'.");
        return false;
      }
    }

    (void)_roAsset.AddExpression(std::move(oRecord));
  }

  return true;
}

[[nodiscard]] bool CompileAssetExpressions(
    CParticleSystemAsset& _roAsset,
    const SPsyExpressionCompilerHook& _roHook,
    SPsyLoadResult& _roResult)
{
  if (!_roHook.IsBound())
  {
    return true;
  }

  std::vector<SPsyExpressionRecord>& rvctExpressions = _roAsset.GetMutableExpressions();
  for (size_t uIdx = 0u; uIdx < rvctExpressions.size(); ++uIdx)
  {
    SPsyExpressionRecord& roRecord = rvctExpressions[uIdx];

    SPsyExpressionCompileContext oCtx{};
    oCtx.m_pChannelRegistry = &_roAsset.GetChannelRegistry();
    oCtx.m_pAsset = &_roAsset;
    oCtx.m_svExpressionName = roRecord.m_sName;
    oCtx.m_svExpressionSource = roRecord.m_sSource;
    oCtx.m_svTargetChannel = roRecord.m_sTargetChannel;
    oCtx.m_uSetIndex = roRecord.m_uSetIndex;
    oCtx.m_uModuleIndex = roRecord.m_uModuleIndex;
    oCtx.m_eStage = roRecord.m_eStage;

    SPsyExpressionCompileOutput oOut{};
    bool bCompiled = false;
    if (_roHook.m_pCompiler != nullptr)
    {
      bCompiled = _roHook.m_pCompiler->Compile(oCtx, oOut);
    }
    else if (_roHook.m_pfncCompile != nullptr)
    {
      bCompiled = _roHook.m_pfncCompile(oCtx, oOut, _roHook.m_pUserData);
    }

    if (!bCompiled)
    {
      const std::string_view svField =
          roRecord.m_sName.empty() ? std::string_view("expressions") : std::string_view(roRecord.m_sName);
      std::string sReason =
          oOut.m_sErrorReason.empty() ? std::string("Expression compilation failed.") : oOut.m_sErrorReason;
      if (oOut.m_uErrorOffset != 0xFFFFFFFFu)
      {
        sReason += " (offset " + std::to_string(oOut.m_uErrorOffset) + ")";
      }
      AddDiagnostic(_roResult, svField, sReason);
      return false;
    }

    roRecord.m_bCompiled = true;
    roRecord.m_vctBytecode = std::move(oOut.m_vctBytecode);
  }

  return true;
}

} // namespace

CPsyLoader::CPsyLoader(SPsyExpressionCompilerHook _oCompilerHook) noexcept
  : m_oCompilerHook(_oCompilerHook)
{
}

void CPsyLoader::SetExpressionCompiler(SPsyExpressionCompilerHook _oCompilerHook) noexcept
{
  m_oCompilerHook = _oCompilerHook;
}

bool CPsyLoader::Load(
    const assets::AssetLoadContext& _rContext,
    CParticleSystemAsset& _rOutAsset)
{
  SPsyLoadOptions oOptions{};
  oOptions.m_oExpressionCompiler = m_oCompilerHook;
  oOptions.m_bAllowFallbackOnFailure = false;

  SPsyLoadResult oResult{};
  const bool bSuccess = LoadFromFile(_rContext.m_sResolvedPath, _rOutAsset, &oResult, oOptions);

  {
    std::lock_guard<std::mutex> oLock(m_oDiagnosticsMutex);
    m_vctLastDiagnostics = std::move(oResult.m_vctDiagnostics);
  }

  return bSuccess;
}

void CPsyLoader::OnBeforeHotSwap(
    CParticleSystemAsset& _rOldAsset,
    CParticleSystemAsset& _rNewAsset) noexcept
{
  uint32_t uNextVersion = _rOldAsset.GetContentVersion() + 1u;
  if (uNextVersion == 0u)
  {
    uNextVersion = 1u;
  }
  _rNewAsset.SetContentVersion(uNextVersion);
}

void CPsyLoader::Unload(CParticleSystemAsset& _rAsset) noexcept
{
  _rAsset.Reset();
}

std::vector<SPsyDiagnostic> CPsyLoader::GetLastDiagnostics() const
{
  std::lock_guard<std::mutex> oLock(m_oDiagnosticsMutex);
  return m_vctLastDiagnostics;
}

void CPsyLoader::ClearLastDiagnostics() noexcept
{
  std::lock_guard<std::mutex> oLock(m_oDiagnosticsMutex);
  m_vctLastDiagnostics.clear();
}

void CPsyLoader::PopulateSafeFallbackAsset(CParticleSystemAsset& _roOutAsset) noexcept
{
  _roOutAsset.Reset();
  _roOutAsset.SetName("FallbackEmptyPsy");
}

bool CPsyLoader::LoadFromFile(
    std::string_view _svFilePath,
    CParticleSystemAsset& _roOutAsset,
    SPsyLoadResult* _pOutResult,
    const SPsyLoadOptions& _roOptions)
{
  SPsyLoadResult oLocalResult{};

  if (_svFilePath.empty())
  {
    AddDiagnostic(oLocalResult, "file", "Particle system file path is empty.");
    if (_roOptions.m_bAllowFallbackOnFailure)
    {
      PopulateSafeFallbackAsset(_roOutAsset);
    }
    if (_pOutResult != nullptr)
    {
      *_pOutResult = std::move(oLocalResult);
    }
    return false;
  }

  const std::string sPath(_svFilePath);
  std::ifstream oFile(sPath, std::ios::binary);
  if (!oFile.is_open())
  {
    AddDiagnostic(oLocalResult, "file", "Failed to open .psy file: " + sPath);
    if (_roOptions.m_bAllowFallbackOnFailure)
    {
      PopulateSafeFallbackAsset(_roOutAsset);
    }
    if (_pOutResult != nullptr)
    {
      *_pOutResult = std::move(oLocalResult);
    }
    return false;
  }

  std::ostringstream oStream;
  oStream << oFile.rdbuf();
  if (oFile.bad())
  {
    AddDiagnostic(oLocalResult, "file", "Failed while reading .psy file: " + sPath);
    if (_roOptions.m_bAllowFallbackOnFailure)
    {
      PopulateSafeFallbackAsset(_roOutAsset);
    }
    if (_pOutResult != nullptr)
    {
      *_pOutResult = std::move(oLocalResult);
    }
    return false;
  }

  return LoadFromJsonString(oStream.str(), _roOutAsset, _pOutResult, _roOptions);
}

bool CPsyLoader::LoadFromJsonString(
    std::string_view _svJsonText,
    CParticleSystemAsset& _roOutAsset,
    SPsyLoadResult* _pOutResult,
    const SPsyLoadOptions& _roOptions)
{
  SPsyLoadResult oResult{};

  const auto FinishFailure = [&]() -> bool
  {
    oResult.m_bSuccess = false;
    if (_roOptions.m_bAllowFallbackOnFailure)
    {
      PopulateSafeFallbackAsset(_roOutAsset);
    }
    if (_pOutResult != nullptr)
    {
      *_pOutResult = std::move(oResult);
    }
    return false;
  };

  if (_svJsonText.empty())
  {
    AddDiagnostic(oResult, "$", "Empty .psy JSON document.");
    return FinishFailure();
  }

  const Json oRoot = Json::parse(_svJsonText.begin(), _svJsonText.end(), nullptr, false);
  if (oRoot.is_discarded())
  {
    AddDiagnostic(oResult, "$", "Malformed JSON syntax in .psy document.");
    return FinishFailure();
  }

  if (!oRoot.is_object())
  {
    AddDiagnostic(oResult, "$", "Root of .psy JSON document must be an object.");
    return FinishFailure();
  }

  // Required "schemaVersion" == 1.
  const auto itSchema = oRoot.find("schemaVersion");
  if (itSchema == oRoot.end())
  {
    AddDiagnostic(oResult, "schemaVersion", "Missing required integer field 'schemaVersion'.");
    return FinishFailure();
  }
  uint64_t uSchemaVersion = 0ULL;
  if (!ReadUInt64Value(*itSchema, "schemaVersion", 0ULL, 1000000ULL, uSchemaVersion, oResult))
  {
    return FinishFailure();
  }
  if (uSchemaVersion != static_cast<uint64_t>(kPsySchemaVersion))
  {
    AddDiagnostic(oResult, "schemaVersion", "Unsupported .psy schemaVersion. Expected 1.");
    return FinishFailure();
  }

  CParticleSystemAsset oCandidate{};
  oCandidate.SetSchemaVersion(static_cast<uint32_t>(uSchemaVersion));

  // Optional "name".
  if (const auto itName = oRoot.find("name"); itName != oRoot.end())
  {
    if (!itName->is_string())
    {
      AddDiagnostic(oResult, "name", "Field 'name' must be a string.");
      return FinishFailure();
    }
    oCandidate.SetName(itName->get_ref<const std::string&>());
  }

  // Optional "system" config.
  if (const auto itSystem = oRoot.find("system"); itSystem != oRoot.end())
  {
    SParticleSystemConfig oSysCfg = oCandidate.GetConfig();
    if (!ParseSystemSection(*itSystem, oSysCfg, oResult))
    {
      return FinishFailure();
    }
    oCandidate.SetConfig(oSysCfg);
  }

  // Optional "customChannels" (must precede sets so custom channels can be referenced).
  if (const auto itCustom = oRoot.find("customChannels"); itCustom != oRoot.end())
  {
    if (!ParseCustomChannels(*itCustom, oCandidate.GetMutableChannelRegistry(), oResult))
    {
      return FinishFailure();
    }
  }

  // Optional "curves" and "gradients" (must precede sets so module lutName references can be verified).
  if (const auto itCurves = oRoot.find("curves"); itCurves != oRoot.end())
  {
    if (!ParseCurves(*itCurves, oCandidate, oResult))
    {
      return FinishFailure();
    }
  }

  if (const auto itGradients = oRoot.find("gradients"); itGradients != oRoot.end())
  {
    if (!ParseGradients(*itGradients, oCandidate, oResult))
    {
      return FinishFailure();
    }
  }

  // Optional "sets".
  if (const auto itSets = oRoot.find("sets"); itSets != oRoot.end())
  {
    if (!ParseSets(*itSets, oCandidate, oResult))
    {
      return FinishFailure();
    }
  }

  // Optional top-level "expressions".
  if (const auto itExprs = oRoot.find("expressions"); itExprs != oRoot.end())
  {
    if (!ParseTopLevelExpressions(*itExprs, oCandidate, oResult))
    {
      return FinishFailure();
    }
  }

  // Invoke extensible F6-02c expression compiler hook on all declared expressions.
  if (!CompileAssetExpressions(oCandidate, _roOptions.m_oExpressionCompiler, oResult))
  {
    return FinishFailure();
  }

  // Precalculate automatic alpha-mask particle cutouts (F6-03c) when an AssetManager is supplied.
  if (_roOptions.m_pTextureAssetManager != nullptr)
  {
    (void)BakeAutoCutouts(oCandidate, *_roOptions.m_pTextureAssetManager);
  }

  // Compile and bind recognized declarative modules (F6-02a) into the asset's payload arena.
  if (!BindDeclarativeModules(oCandidate))
  {
    AddDiagnostic(oResult, "$", "Failed to bind declarative particle modules.");
    return FinishFailure();
  }

  if (!oCandidate.Validate())
  {
    AddDiagnostic(oResult, "$", "Parsed particle system asset failed semantic validation.");
    return FinishFailure();
  }

  _roOutAsset = std::move(oCandidate);
  oResult.m_bSuccess = true;
  if (_pOutResult != nullptr)
  {
    *_pOutResult = std::move(oResult);
  }
  return true;
}

SPsyCutoutPolygon CPsyLoader::ComputeCutoutFromTextureAsset(
    const assets::TextureAsset& _roTexture,
    const SPsyCutoutBuildConfig& _roConfig,
    SPsyCutoutBuildResult* _pOutResult) noexcept
{
  if (!_roTexture.IsValid() ||
      (_roTexture.m_ePixelFormat != assets::ETexturePixelFormat::RGBA8) ||
      _roTexture.m_vctMipLevels.empty())
  {
    if (_pOutResult != nullptr)
    {
      _pOutResult->m_bSuccess = false;
      _pOutResult->m_bUsedQuadFallback = true;
      _pOutResult->m_fPolygonArea = 1.0f;
      _pOutResult->m_sReason = "TextureAsset is invalid or not RGBA8; falling back to unit quad.";
    }
    return SPsyCutoutPolygon::MakeDefaultQuad();
  }

  const assets::TextureMipLevel& roBaseMip = _roTexture.m_vctMipLevels[0];
  const size_t uExpectedBytes =
      static_cast<size_t>(roBaseMip.m_uWidth) * static_cast<size_t>(roBaseMip.m_uHeight) * 4u;
  if ((roBaseMip.m_uWidth == 0u) ||
      (roBaseMip.m_uHeight == 0u) ||
      (roBaseMip.m_vctRgba.size() < uExpectedBytes))
  {
    if (_pOutResult != nullptr)
    {
      _pOutResult->m_bSuccess = false;
      _pOutResult->m_bUsedQuadFallback = true;
      _pOutResult->m_fPolygonArea = 1.0f;
      _pOutResult->m_sReason = "TextureAsset base mip RGBA8 buffer is incomplete; falling back to unit quad.";
    }
    return SPsyCutoutPolygon::MakeDefaultQuad();
  }

  return ComputeCutoutFromAlphaMask(
      roBaseMip.m_vctRgba.data(),
      roBaseMip.m_uWidth,
      roBaseMip.m_uHeight,
      _roConfig,
      _pOutResult);
}

uint32_t CPsyLoader::BakeAutoCutouts(
    CParticleSystemAsset& _roAsset,
    const assets::CAssetManager& _roAssetManager) noexcept
{
  uint32_t uBakedCount = 0u;
  const uint32_t uSetCount = _roAsset.GetSetCount();

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    SParticleSetAssetDesc* pSet = _roAsset.GetMutableSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }

    for (SPsyModuleDesc& roMod : pSet->m_vctDeclarativeModules)
    {
      if ((roMod.m_eStage != EPsyModuleStage::Render) ||
          ((roMod.m_sType != "Sprite") && (roMod.m_sType != "RenderSprite")))
      {
        continue;
      }

      if (!roMod.m_bHasCutoutConfig || (roMod.m_oCutout.m_bAutoCutout == 0u) || roMod.m_oCutout.IsCustom())
      {
        continue;
      }

      std::string_view svTexPath{};
      for (const SPsyModuleParam& roParam : roMod.m_vctParams)
      {
        if (roParam.m_bIsString &&
            ((roParam.m_sName == "texturePath") || (roParam.m_sName == "texture")))
        {
          svTexPath = roParam.m_sStringValue;
          break;
        }
      }

      if (svTexPath.empty())
      {
        continue;
      }

      const std::string sNormalized = assets::NormalizeAssetPath(svTexPath);
      if (sNormalized.empty())
      {
        continue;
      }

      const assets::AssetID uTexId = assets::HashAssetPath(sNormalized);
      const assets::AssetHandle<assets::TextureAsset> hTex =
          _roAssetManager.FindHandle<assets::TextureAsset>(uTexId);
      if (!hTex)
      {
        continue;
      }

      const assets::TextureAsset* pTex = _roAssetManager.Get<assets::TextureAsset>(hTex);
      if (pTex == nullptr)
      {
        continue;
      }

      SPsyCutoutBuildConfig oCfg{};
      oCfg.m_uAlphaThreshold = roMod.m_oCutout.m_uAlphaThreshold;
      oCfg.m_uMaxVertices = roMod.m_oCutout.m_uMaxVertices;
      oCfg.m_fMinAreaSavings = roMod.m_oCutout.m_fMinAreaSavings;

      SPsyCutoutBuildResult oRes{};
      SPsyCutoutPolygon oCutout = ComputeCutoutFromTextureAsset(*pTex, oCfg, &oRes);
      oCutout.m_bAutoCutout = 1u;
      roMod.m_oCutout = oCutout;
      ++uBakedCount;
    }
  }

  return uBakedCount;
}

} // namespace psy
