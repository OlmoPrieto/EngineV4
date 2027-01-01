#include "input/UserSettingsStorage.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace input
{

namespace
{

void SetError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_svMessage.data(), _svMessage.size());
  }
}

[[nodiscard]] std::string_view MouseAxisToString(EMouseAxis _eAxis) noexcept
{
  switch (_eAxis)
  {
    case EMouseAxis::DeltaX:
      return "DeltaX";
    case EMouseAxis::DeltaY:
      return "DeltaY";
    case EMouseAxis::WheelX:
      return "WheelX";
    case EMouseAxis::WheelY:
      return "WheelY";
    case EMouseAxis::Count:
      break;
  }
  return "WheelY";
}

[[nodiscard]] bool TryParseMouseAxis(std::string_view _svText, EMouseAxis& _reOutAxis) noexcept
{
  if (_svText == "DeltaX")
  {
    _reOutAxis = EMouseAxis::DeltaX;
    return true;
  }
  if (_svText == "DeltaY")
  {
    _reOutAxis = EMouseAxis::DeltaY;
    return true;
  }
  if (_svText == "WheelX")
  {
    _reOutAxis = EMouseAxis::WheelX;
    return true;
  }
  if (_svText == "WheelY")
  {
    _reOutAxis = EMouseAxis::WheelY;
    return true;
  }
  return false;
}

[[nodiscard]] std::string_view DeadzoneModeToString(EDeadzoneMode _eMode) noexcept
{
  switch (_eMode)
  {
    case EDeadzoneMode::RadialScaled:
      return "RadialScaled";
    case EDeadzoneMode::AxialScaled:
      return "AxialScaled";
  }
  return "RadialScaled";
}

[[nodiscard]] bool TryParseDeadzoneMode(std::string_view _svText, EDeadzoneMode& _reOutMode) noexcept
{
  if (_svText == "RadialScaled")
  {
    _reOutMode = EDeadzoneMode::RadialScaled;
    return true;
  }
  if (_svText == "AxialScaled")
  {
    _reOutMode = EDeadzoneMode::AxialScaled;
    return true;
  }
  return false;
}

[[nodiscard]] bool TryGetString(
    const nlohmann::json& _roObj,
    const char* _pKey,
    std::string& _rsOut)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end() || !it->is_string())
  {
    return false;
  }
  _rsOut = it->get<std::string>();
  return true;
}

[[nodiscard]] bool TryGetUInt32(
    const nlohmann::json& _roObj,
    const char* _pKey,
    uint32_t& _ruOut)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end() || !it->is_number_integer())
  {
    return false;
  }
  const int64_t iVal = it->get<int64_t>();
  if (iVal < 0 || iVal > 0xFFFFFFFFll)
  {
    return false;
  }
  _ruOut = static_cast<uint32_t>(iVal);
  return true;
}

[[nodiscard]] bool TryGetUInt64(
    const nlohmann::json& _roObj,
    const char* _pKey,
    uint64_t& _ruOut)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end() || !it->is_number_unsigned())
  {
    return false;
  }
  _ruOut = it->get<uint64_t>();
  return true;
}

[[nodiscard]] bool TryGetFloat(
    const nlohmann::json& _roObj,
    const char* _pKey,
    float& _rfOut)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end() || !it->is_number())
  {
    return false;
  }
  _rfOut = static_cast<float>(it->get<double>());
  return true;
}

[[nodiscard]] bool TryGetBool(
    const nlohmann::json& _roObj,
    const char* _pKey,
    bool& _rbOut)
{
  const auto it = _roObj.find(_pKey);
  if (it == _roObj.end() || !it->is_boolean())
  {
    return false;
  }
  _rbOut = it->get<bool>();
  return true;
}

[[nodiscard]] bool ReadTextFile(
    std::string_view _svFilePath,
    std::string& _rsOutContent,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "File path is empty.");
    return false;
  }

  std::ifstream oFile(std::string(_svFilePath), std::ios::in | std::ios::binary);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open file for reading.");
    return false;
  }

  std::ostringstream oStream;
  oStream << oFile.rdbuf();
  if (oFile.bad())
  {
    SetError(_pOutError, "I/O error while reading file.");
    return false;
  }

  _rsOutContent = oStream.str();
  return true;
}

[[nodiscard]] bool WriteTextFile(
    std::string_view _svFilePath,
    std::string_view _svContent,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "File path is empty.");
    return false;
  }

  std::filesystem::path oPath(_svFilePath);
  const std::filesystem::path oParent = oPath.parent_path();
  if (!oParent.empty())
  {
    std::error_code oEc;
    std::filesystem::create_directories(oParent, oEc);
    if (oEc)
    {
      SetError(_pOutError, "Failed to create parent directory for settings file.");
      return false;
    }
  }

  std::ofstream oFile(oPath, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open file for writing.");
    return false;
  }

  oFile.write(_svContent.data(), static_cast<std::streamsize>(_svContent.size()));
  if (!oFile.good())
  {
    SetError(_pOutError, "I/O error while writing file.");
    return false;
  }
  return true;
}

[[nodiscard]] std::string ResolveHostDefaultUserDir(std::string_view _svAppId)
{
  const std::string sApp = _svAppId.empty() ? std::string("EngineV4") : std::string(_svAppId);
  std::filesystem::path oBase;

#if defined(_WIN32)
  const char* pAppData = std::getenv("APPDATA");
  if (pAppData != nullptr && pAppData[0] != '\0')
  {
    oBase = std::filesystem::path(pAppData) / sApp;
  }
  else
  {
    oBase = std::filesystem::path(".") / sApp;
  }
#elif defined(__APPLE__)
  const char* pHome = std::getenv("HOME");
  if (pHome != nullptr && pHome[0] != '\0')
  {
    oBase = std::filesystem::path(pHome) / "Library" / "Application Support" / sApp;
  }
  else
  {
    oBase = std::filesystem::path(".") / sApp;
  }
#else
  const char* pXdg = std::getenv("XDG_CONFIG_HOME");
  if (pXdg != nullptr && pXdg[0] != '\0')
  {
    oBase = std::filesystem::path(pXdg) / sApp;
  }
  else
  {
    const char* pHome = std::getenv("HOME");
    if (pHome != nullptr && pHome[0] != '\0')
    {
      oBase = std::filesystem::path(pHome) / ".config" / sApp;
    }
    else
    {
      oBase = std::filesystem::path(".") / sApp;
    }
  }
#endif

  return oBase.string();
}

[[nodiscard]] nlohmann::json SerializeBinding(
    const CInputSystem& _roInputSystem,
    const SActionBinding& _roBind)
{
  nlohmann::json oObj = nlohmann::json::object();

  const SActionDesc* pActionDesc = _roInputSystem.FindActionDesc(_roBind.m_uActionId);
  if (pActionDesc != nullptr && !pActionDesc->m_sName.empty())
  {
    oObj["action"] = pActionDesc->m_sName;
  }
  else
  {
    oObj["actionId"] = _roBind.m_uActionId;
  }

  oObj["source"] = std::string(BindingSourceKindToString(_roBind.m_eSourceKind));
  oObj["consumeInput"] = _roBind.m_bConsumeInput;
  oObj["digitalPressThreshold"] = _roBind.m_fDigitalPressThreshold;

  switch (_roBind.m_eSourceKind)
  {
    case EBindingSourceKind::None:
      break;

    case EBindingSourceKind::Key:
      oObj["keys"] = nlohmann::json::array({std::string(KeyCodeToString(_roBind.m_aeKeys[0]))});
      break;

    case EBindingSourceKind::KeyComposite1D:
      oObj["keys"] = nlohmann::json::array({
          std::string(KeyCodeToString(_roBind.m_aeKeys[0])),
          std::string(KeyCodeToString(_roBind.m_aeKeys[1]))});
      break;

    case EBindingSourceKind::KeyComposite2D:
      oObj["keys"] = nlohmann::json::array({
          std::string(KeyCodeToString(_roBind.m_aeKeys[0])),
          std::string(KeyCodeToString(_roBind.m_aeKeys[1])),
          std::string(KeyCodeToString(_roBind.m_aeKeys[2])),
          std::string(KeyCodeToString(_roBind.m_aeKeys[3]))});
      break;

    case EBindingSourceKind::MouseButton:
      oObj["mouseButton"] = std::string(MouseButtonToString(_roBind.m_eMouseButton));
      break;

    case EBindingSourceKind::MouseDelta2D:
      break;

    case EBindingSourceKind::MouseWheel1D:
      oObj["mouseAxis"] = std::string(MouseAxisToString(_roBind.m_eMouseAxis));
      break;

    case EBindingSourceKind::GamepadButton:
      oObj["gamepadButton"] = std::string(GamepadButtonToString(_roBind.m_eGamepadButton));
      oObj["gamepadIndex"] = _roBind.m_uGamepadIndex;
      break;

    case EBindingSourceKind::GamepadAxis1D:
      oObj["axisX"] = std::string(GamepadAxisToString(_roBind.m_eAxisX));
      oObj["gamepadIndex"] = _roBind.m_uGamepadIndex;
      break;

    case EBindingSourceKind::GamepadStick2D:
      oObj["axisX"] = std::string(GamepadAxisToString(_roBind.m_eAxisX));
      oObj["axisY"] = std::string(GamepadAxisToString(_roBind.m_eAxisY));
      oObj["gamepadIndex"] = _roBind.m_uGamepadIndex;
      break;

    case EBindingSourceKind::TouchTap:
    case EBindingSourceKind::TouchDrag2D:
      break;

    case EBindingSourceKind::XrPose6DoF:
      oObj["poseSlot"] = std::string(XrPoseSlotToString(_roBind.m_ePoseSlot));
      break;
  }

  nlohmann::json oProc = nlohmann::json::object();
  oProc["deadzoneMin"] = _roBind.m_oProcessor.m_fDeadzoneMin;
  oProc["deadzoneMax"] = _roBind.m_oProcessor.m_fDeadzoneMax;
  oProc["sensitivityX"] = _roBind.m_oProcessor.m_fSensitivityX;
  oProc["sensitivityY"] = _roBind.m_oProcessor.m_fSensitivityY;
  oProc["deadzoneMode"] = std::string(DeadzoneModeToString(_roBind.m_oProcessor.m_eDeadzoneMode));
  oProc["invertX"] = _roBind.m_oProcessor.m_bInvertX;
  oProc["invertY"] = _roBind.m_oProcessor.m_bInvertY;
  oObj["processor"] = std::move(oProc);

  return oObj;
}

[[nodiscard]] bool DeserializeBinding(
    const nlohmann::json& _roObj,
    SActionBinding& _roOutBind,
    std::string* _pOutError)
{
  if (!_roObj.is_object())
  {
    SetError(_pOutError, "Binding entry must be a JSON object.");
    return false;
  }

  SActionBinding oBind{};

  std::string sActionName;
  uint64_t uActionId = kInvalidActionId;
  if (TryGetString(_roObj, "action", sActionName) && !sActionName.empty())
  {
    oBind.m_uActionId = HashActionName(sActionName);
  }
  else if (TryGetUInt64(_roObj, "actionId", uActionId) && uActionId != kInvalidActionId)
  {
    oBind.m_uActionId = uActionId;
  }
  else
  {
    SetError(_pOutError, "Binding entry missing valid 'action' or 'actionId'.");
    return false;
  }

  std::string sSourceKind;
  if (!TryGetString(_roObj, "source", sSourceKind) ||
      !TryParseBindingSourceKind(sSourceKind, oBind.m_eSourceKind) ||
      oBind.m_eSourceKind == EBindingSourceKind::None)
  {
    SetError(_pOutError, "Binding entry has missing or invalid 'source'.");
    return false;
  }

  (void)TryGetBool(_roObj, "consumeInput", oBind.m_bConsumeInput);
  (void)TryGetFloat(_roObj, "digitalPressThreshold", oBind.m_fDigitalPressThreshold);

  uint32_t uGamepadIdx = 0u;
  if (TryGetUInt32(_roObj, "gamepadIndex", uGamepadIdx))
  {
    oBind.m_uGamepadIndex = static_cast<uint8_t>(uGamepadIdx & 0xFFu);
  }

  const auto itKeys = _roObj.find("keys");
  if (itKeys != _roObj.end() && itKeys->is_array())
  {
    const size_t uKeyCount = std::min<size_t>(itKeys->size(), kMaxCompositeKeys);
    for (size_t uIdx = 0u; uIdx < uKeyCount; ++uIdx)
    {
      if ((*itKeys)[uIdx].is_string())
      {
        const std::string sKey = (*itKeys)[uIdx].get<std::string>();
        EKeyCode eKey = EKeyCode::Unknown;
        if (TryParseKeyCode(sKey, eKey))
        {
          oBind.m_aeKeys[uIdx] = eKey;
        }
      }
    }
  }

  std::string sTmp;
  if (TryGetString(_roObj, "mouseButton", sTmp))
  {
    (void)TryParseMouseButton(sTmp, oBind.m_eMouseButton);
  }
  if (TryGetString(_roObj, "mouseAxis", sTmp))
  {
    (void)TryParseMouseAxis(sTmp, oBind.m_eMouseAxis);
  }
  if (TryGetString(_roObj, "gamepadButton", sTmp))
  {
    (void)TryParseGamepadButton(sTmp, oBind.m_eGamepadButton);
  }
  if (TryGetString(_roObj, "axisX", sTmp))
  {
    (void)TryParseGamepadAxis(sTmp, oBind.m_eAxisX);
  }
  if (TryGetString(_roObj, "axisY", sTmp))
  {
    (void)TryParseGamepadAxis(sTmp, oBind.m_eAxisY);
  }
  if (TryGetString(_roObj, "poseSlot", sTmp))
  {
    (void)TryParseXrPoseSlot(sTmp, oBind.m_ePoseSlot);
  }

  const auto itProc = _roObj.find("processor");
  if (itProc != _roObj.end() && itProc->is_object())
  {
    (void)TryGetFloat(*itProc, "deadzoneMin", oBind.m_oProcessor.m_fDeadzoneMin);
    (void)TryGetFloat(*itProc, "deadzoneMax", oBind.m_oProcessor.m_fDeadzoneMax);
    (void)TryGetFloat(*itProc, "sensitivityX", oBind.m_oProcessor.m_fSensitivityX);
    (void)TryGetFloat(*itProc, "sensitivityY", oBind.m_oProcessor.m_fSensitivityY);
    if (TryGetString(*itProc, "deadzoneMode", sTmp))
    {
      (void)TryParseDeadzoneMode(sTmp, oBind.m_oProcessor.m_eDeadzoneMode);
    }
    (void)TryGetBool(*itProc, "invertX", oBind.m_oProcessor.m_bInvertX);
    (void)TryGetBool(*itProc, "invertY", oBind.m_oProcessor.m_bInvertY);
  }

  _roOutBind = oBind;
  return true;
}

} // namespace

void CUserSettingsStorage::SetApplicationId(std::string_view _svAppId)
{
  m_sAppId.assign(_svAppId.data(), _svAppId.size());
}

void CUserSettingsStorage::SetOverrideDirectory(std::string_view _svDirectoryPath)
{
  m_sOverrideDirectory.assign(_svDirectoryPath.data(), _svDirectoryPath.size());
}

std::string CUserSettingsStorage::ResolveSettingsFilePath(std::string_view _svFileName) const
{
  const std::string_view svName = _svFileName.empty() ? kDefaultUserSettingsFileName : _svFileName;

  std::string sBaseDir;
  if (!m_sOverrideDirectory.empty())
  {
    sBaseDir = m_sOverrideDirectory;
  }
  else if (m_pPathProvider != nullptr)
  {
    sBaseDir = m_pPathProvider->ResolveWritableUserDirectory(m_sAppId);
  }
  else
  {
    sBaseDir = ResolveHostDefaultUserDir(m_sAppId);
  }

  std::filesystem::path oFullPath = std::filesystem::path(sBaseDir) / std::filesystem::path(svName);
  return oFullPath.string();
}

bool CUserSettingsStorage::LoadFromFile(
    std::string_view _svExplicitFilePath,
    bool _bMergeIntoCurrent,
    std::string* _pOutError)
{
  const std::string sPath = _svExplicitFilePath.empty()
                                ? ResolveSettingsFilePath()
                                : std::string(_svExplicitFilePath);
  std::string sJsonText;
  if (!ReadTextFile(sPath, sJsonText, _pOutError))
  {
    return false;
  }
  return LoadFromJsonString(sJsonText, _bMergeIntoCurrent, _pOutError);
}

bool CUserSettingsStorage::LoadFromJsonString(
    std::string_view _svJsonText,
    bool _bMergeIntoCurrent,
    std::string* _pOutError)
{
  const nlohmann::json oRoot = nlohmann::json::parse(
      _svJsonText.begin(),
      _svJsonText.end(),
      nullptr,
      /*allow_exceptions=*/false);
  if (oRoot.is_discarded() || !oRoot.is_object())
  {
    SetError(_pOutError, "Invalid JSON root in user settings.");
    return false;
  }

  uint32_t uSchemaVersion = kUserSettingsRootSchemaVersion;
  if (oRoot.contains("schemaVersion"))
  {
    if (!TryGetUInt32(oRoot, "schemaVersion", uSchemaVersion) || uSchemaVersion == 0u)
    {
      SetError(_pOutError, "Invalid 'schemaVersion' field in user settings.");
      return false;
    }
  }

  const auto itSections = oRoot.find("sections");
  if (itSections == oRoot.end() || !itSections->is_object())
  {
    SetError(_pOutError, "Missing or invalid 'sections' object in user settings.");
    return false;
  }

  std::vector<SUserSettingsSection> vctParsedSections;
  vctParsedSections.reserve(itSections->size());

  for (auto it = itSections->begin(); it != itSections->end(); ++it)
  {
    const std::string& sSectionName = it.key();
    const nlohmann::json& oSectionVal = it.value();
    if (sSectionName.empty() || !oSectionVal.is_object())
    {
      SetError(_pOutError, "Invalid section entry in user settings.");
      return false;
    }

    SUserSettingsSection oSec{};
    oSec.m_sName = sSectionName;
    oSec.m_uVersion = 1u;

    const auto itData = oSectionVal.find("data");
    if (itData != oSectionVal.end() && itData->is_object())
    {
      (void)TryGetUInt32(oSectionVal, "version", oSec.m_uVersion);
      oSec.m_sRawJsonObject = itData->dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
    else
    {
      oSec.m_sRawJsonObject = oSectionVal.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    vctParsedSections.push_back(std::move(oSec));
  }

  m_uRootSchemaVersion = uSchemaVersion;

  if (!_bMergeIntoCurrent)
  {
    m_vctSections = std::move(vctParsedSections);
  }
  else
  {
    for (SUserSettingsSection& oParsed : vctParsedSections)
    {
      bool bUpdated = false;
      for (SUserSettingsSection& oExisting : m_vctSections)
      {
        if (oExisting.m_sName == oParsed.m_sName)
        {
          oExisting.m_uVersion = oParsed.m_uVersion;
          oExisting.m_sRawJsonObject = std::move(oParsed.m_sRawJsonObject);
          bUpdated = true;
          break;
        }
      }
      if (!bUpdated)
      {
        m_vctSections.push_back(std::move(oParsed));
      }
    }
  }

  return true;
}

bool CUserSettingsStorage::SaveToFile(
    std::string_view _svExplicitFilePath,
    bool _bPrettyPrint,
    std::string* _pOutError) const
{
  std::string sJsonText;
  if (!SerializeToJsonString(sJsonText, _bPrettyPrint, _pOutError))
  {
    return false;
  }

  const std::string sPath = _svExplicitFilePath.empty()
                                ? ResolveSettingsFilePath()
                                : std::string(_svExplicitFilePath);
  return WriteTextFile(sPath, sJsonText, _pOutError);
}

bool CUserSettingsStorage::SerializeToJsonString(
    std::string& _rsOutJsonText,
    bool _bPrettyPrint,
    std::string* _pOutError) const
{
  nlohmann::json oRoot = nlohmann::json::object();
  oRoot["schemaVersion"] = m_uRootSchemaVersion;

  nlohmann::json oSections = nlohmann::json::object();
  for (const SUserSettingsSection& oSec : m_vctSections)
  {
    const nlohmann::json oData = nlohmann::json::parse(
        oSec.m_sRawJsonObject.begin(),
        oSec.m_sRawJsonObject.end(),
        nullptr,
        /*allow_exceptions=*/false);
    if (oData.is_discarded() || !oData.is_object())
    {
      SetError(_pOutError, "Stored section contains invalid JSON object.");
      return false;
    }

    nlohmann::json oSecObj = nlohmann::json::object();
    oSecObj["version"] = oSec.m_uVersion;
    oSecObj["data"] = oData;
    oSections[oSec.m_sName] = std::move(oSecObj);
  }

  oRoot["sections"] = std::move(oSections);
  _rsOutJsonText = oRoot.dump(_bPrettyPrint ? 2 : -1, ' ', false, nlohmann::json::error_handler_t::replace);
  return true;
}

void CUserSettingsStorage::ClearAllSections() noexcept
{
  m_vctSections.clear();
}

bool CUserSettingsStorage::HasSection(std::string_view _svSectionName) const noexcept
{
  return FindSection(_svSectionName) != nullptr;
}

const SUserSettingsSection* CUserSettingsStorage::FindSection(std::string_view _svSectionName) const noexcept
{
  for (const SUserSettingsSection& oSec : m_vctSections)
  {
    if (oSec.m_sName == _svSectionName)
    {
      return &oSec;
    }
  }
  return nullptr;
}

bool CUserSettingsStorage::SetSectionRawJson(
    std::string_view _svSectionName,
    uint32_t _uSectionVersion,
    std::string_view _svRawJsonObject,
    std::string* _pOutError)
{
  if (_svSectionName.empty())
  {
    SetError(_pOutError, "Section name must not be empty.");
    return false;
  }

  const nlohmann::json oParsed = nlohmann::json::parse(
      _svRawJsonObject.begin(),
      _svRawJsonObject.end(),
      nullptr,
      /*allow_exceptions=*/false);
  if (oParsed.is_discarded() || !oParsed.is_object())
  {
    SetError(_pOutError, "Section payload must be a valid JSON object.");
    return false;
  }

  const std::string sCanonical = oParsed.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);

  for (SUserSettingsSection& oExisting : m_vctSections)
  {
    if (oExisting.m_sName == _svSectionName)
    {
      oExisting.m_uVersion = _uSectionVersion;
      oExisting.m_sRawJsonObject = sCanonical;
      return true;
    }
  }

  SUserSettingsSection oNewSec{};
  oNewSec.m_sName.assign(_svSectionName.data(), _svSectionName.size());
  oNewSec.m_uVersion = _uSectionVersion;
  oNewSec.m_sRawJsonObject = sCanonical;
  m_vctSections.push_back(std::move(oNewSec));
  return true;
}

bool CUserSettingsStorage::RemoveSection(std::string_view _svSectionName) noexcept
{
  const auto it = std::find_if(
      m_vctSections.begin(),
      m_vctSections.end(),
      [_svSectionName](const SUserSettingsSection& _roSec) noexcept
      {
        return _roSec.m_sName == _svSectionName;
      });
  if (it == m_vctSections.end())
  {
    return false;
  }
  m_vctSections.erase(it);
  return true;
}

bool CUserSettingsStorage::CaptureInputBindings(
    const CInputSystem& _roInputSystem,
    std::string* _pOutError)
{
  std::string sRawJson;
  if (!SerializeInputBindingsToJson(_roInputSystem, sRawJson, false, _pOutError))
  {
    return false;
  }
  return SetSectionRawJson(kInputSettingsSectionName, kInputBindingsSectionVersion, sRawJson, _pOutError);
}

bool CUserSettingsStorage::ApplyInputBindings(
    CInputSystem& _rInputSystem,
    std::string* _pOutError) const
{
  const SUserSettingsSection* pSec = FindSection(kInputSettingsSectionName);
  if (pSec == nullptr)
  {
    SetError(_pOutError, "No 'input' section present in user settings.");
    return false;
  }
  return DeserializeInputBindingsFromJson(pSec->m_sRawJsonObject, _rInputSystem, false, _pOutError);
}

void CUserSettingsStorage::RestoreFactoryInputBindings(
    CInputSystem& _rInputSystem,
    bool _bClearStoredInputSection)
{
  _rInputSystem.ApplyFactoryDefaultBindings();
  if (_bClearStoredInputSection)
  {
    (void)RemoveSection(kInputSettingsSectionName);
  }
}

bool CUserSettingsStorage::SerializeInputBindingsToJson(
    const CInputSystem& _roInputSystem,
    std::string& _rsOutJsonText,
    bool _bPrettyPrint,
    std::string* /*_pOutError*/)
{
  nlohmann::json oRoot = nlohmann::json::object();
  oRoot["version"] = kInputBindingsSectionVersion;

  nlohmann::json oContexts = nlohmann::json::array();
  for (const SInputContextDesc& oCtxDesc : _roInputSystem.GetRegisteredContexts())
  {
    const std::vector<SActionBinding>* pBindings = _roInputSystem.GetContextBindings(oCtxDesc.m_uContextId);
    if (pBindings == nullptr)
    {
      continue;
    }

    nlohmann::json oCtxObj = nlohmann::json::object();
    oCtxObj["name"] = oCtxDesc.m_sName;
    oCtxObj["priority"] = oCtxDesc.m_iPriority;
    oCtxObj["blocksLowerContexts"] = oCtxDesc.m_bBlocksLowerContexts;

    nlohmann::json oBindingsArr = nlohmann::json::array();
    for (const SActionBinding& oBind : *pBindings)
    {
      oBindingsArr.push_back(SerializeBinding(_roInputSystem, oBind));
    }
    oCtxObj["bindings"] = std::move(oBindingsArr);
    oContexts.push_back(std::move(oCtxObj));
  }

  oRoot["contexts"] = std::move(oContexts);
  _rsOutJsonText = oRoot.dump(_bPrettyPrint ? 2 : -1, ' ', false, nlohmann::json::error_handler_t::replace);
  return true;
}

bool CUserSettingsStorage::DeserializeInputBindingsFromJson(
    std::string_view _svJsonText,
    CInputSystem& _rInputSystem,
    bool _bCaptureAsFactoryDefault,
    std::string* _pOutError)
{
  const nlohmann::json oRoot = nlohmann::json::parse(
      _svJsonText.begin(),
      _svJsonText.end(),
      nullptr,
      /*allow_exceptions=*/false);
  if (oRoot.is_discarded() || !oRoot.is_object())
  {
    SetError(_pOutError, "Invalid JSON for input bindings.");
    return false;
  }

  const auto itContexts = oRoot.find("contexts");
  if (itContexts == oRoot.end() || !itContexts->is_array())
  {
    SetError(_pOutError, "Missing or invalid 'contexts' array in input bindings JSON.");
    return false;
  }

  struct SParsedContextBindings
  {
    std::string m_sName;
    int32_t m_iPriority = 0;
    bool m_bBlocksLowerContexts = false;
    bool m_bHasMetadata = false;
    std::vector<SActionBinding> m_vctBindings;
  };

  std::vector<SParsedContextBindings> vctParsed;
  vctParsed.reserve(itContexts->size());

  for (const nlohmann::json& oCtxObj : *itContexts)
  {
    if (!oCtxObj.is_object())
    {
      SetError(_pOutError, "Context entry must be a JSON object.");
      return false;
    }

    SParsedContextBindings oEntry{};
    if (!TryGetString(oCtxObj, "name", oEntry.m_sName) || oEntry.m_sName.empty())
    {
      SetError(_pOutError, "Context entry missing valid 'name'.");
      return false;
    }

    const auto itPrio = oCtxObj.find("priority");
    if (itPrio != oCtxObj.end() && itPrio->is_number_integer())
    {
      oEntry.m_iPriority = static_cast<int32_t>(itPrio->get<int64_t>());
      oEntry.m_bHasMetadata = true;
    }
    if (TryGetBool(oCtxObj, "blocksLowerContexts", oEntry.m_bBlocksLowerContexts))
    {
      oEntry.m_bHasMetadata = true;
    }

    const auto itBindings = oCtxObj.find("bindings");
    if (itBindings == oCtxObj.end() || !itBindings->is_array())
    {
      SetError(_pOutError, "Context entry missing 'bindings' array.");
      return false;
    }

    oEntry.m_vctBindings.reserve(itBindings->size());
    for (const nlohmann::json& oBindObj : *itBindings)
    {
      SActionBinding oBind{};
      if (!DeserializeBinding(oBindObj, oBind, _pOutError))
      {
        return false;
      }
      oEntry.m_vctBindings.push_back(oBind);
    }

    vctParsed.push_back(std::move(oEntry));
  }

  // Commit parsed bindings only after full validation succeeds.
  for (const SParsedContextBindings& oEntry : vctParsed)
  {
    const ContextId uCtxId = HashContextName(oEntry.m_sName);
    if (_rInputSystem.FindContextDesc(uCtxId) == nullptr)
    {
      (void)_rInputSystem.RegisterContext(
          oEntry.m_sName,
          oEntry.m_bHasMetadata ? oEntry.m_iPriority : 0,
          oEntry.m_bHasMetadata ? oEntry.m_bBlocksLowerContexts : false);
    }

    _rInputSystem.ClearContextBindings(uCtxId);
    for (const SActionBinding& oBind : oEntry.m_vctBindings)
    {
      (void)_rInputSystem.AddBinding(uCtxId, oBind);
    }
  }

  if (_bCaptureAsFactoryDefault)
  {
    _rInputSystem.CaptureCurrentBindingsAsFactoryDefault();
  }

  return true;
}

bool CUserSettingsStorage::SaveInputBindingsToFile(
    std::string_view _svFilePath,
    const CInputSystem& _roInputSystem,
    bool _bPrettyPrint,
    std::string* _pOutError)
{
  std::string sJsonText;
  if (!SerializeInputBindingsToJson(_roInputSystem, sJsonText, _bPrettyPrint, _pOutError))
  {
    return false;
  }
  return WriteTextFile(_svFilePath, sJsonText, _pOutError);
}

bool CUserSettingsStorage::LoadInputBindingsFromFile(
    std::string_view _svFilePath,
    CInputSystem& _rInputSystem,
    bool _bCaptureAsFactoryDefault,
    std::string* _pOutError)
{
  std::string sJsonText;
  if (!ReadTextFile(_svFilePath, sJsonText, _pOutError))
  {
    return false;
  }
  return DeserializeInputBindingsFromJson(sJsonText, _rInputSystem, _bCaptureAsFactoryDefault, _pOutError);
}

} // namespace input
