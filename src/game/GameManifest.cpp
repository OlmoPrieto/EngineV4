#include "game/GameManifest.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <system_error>
#include <unordered_set>

namespace game
{

namespace
{

void SetError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_svMessage.begin(), _svMessage.end());
  }
}

bool TryReadStringField(
    const nlohmann::json& _roObject,
    const char* _szKey,
    std::string& _rsOutValue,
    std::string* _pOutError)
{
  const auto itField = _roObject.find(_szKey);
  if (itField == _roObject.end())
  {
    return true;
  }

  if (!itField->is_string())
  {
    SetError(_pOutError, std::string("Manifest field '") + _szKey + "' must be a string.");
    return false;
  }

  _rsOutValue = itField->get<std::string>();
  return true;
}

bool TryReadUInt32Field(
    const nlohmann::json& _roObject,
    const char* _szKey,
    uint32_t& _ruOutValue,
    std::string* _pOutError)
{
  const auto itField = _roObject.find(_szKey);
  if (itField == _roObject.end())
  {
    return true;
  }

  if (!itField->is_number_integer() && !itField->is_number_unsigned())
  {
    SetError(_pOutError, std::string("Manifest field '") + _szKey + "' must be an unsigned integer.");
    return false;
  }

  if (itField->is_number_integer())
  {
    const int64_t iSigned = itField->get<int64_t>();
    if (iSigned < 0 || iSigned > static_cast<int64_t>((std::numeric_limits<uint32_t>::max)()))
    {
      SetError(_pOutError, std::string("Manifest field '") + _szKey + "' is out of uint32_t range.");
      return false;
    }
    _ruOutValue = static_cast<uint32_t>(iSigned);
    return true;
  }

  const uint64_t uUnsigned = itField->get<uint64_t>();
  if (uUnsigned > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)()))
  {
    SetError(_pOutError, std::string("Manifest field '") + _szKey + "' is out of uint32_t range.");
    return false;
  }
  _ruOutValue = static_cast<uint32_t>(uUnsigned);
  return true;
}

bool TryReadFloatField(
    const nlohmann::json& _roObject,
    const char* _szKey,
    float& _rfOutValue,
    std::string* _pOutError)
{
  const auto itField = _roObject.find(_szKey);
  if (itField == _roObject.end())
  {
    return true;
  }

  if (!itField->is_number())
  {
    SetError(_pOutError, std::string("Manifest field '") + _szKey + "' must be a number.");
    return false;
  }

  const double dValue = itField->get<double>();
  if (!std::isfinite(dValue))
  {
    SetError(_pOutError, std::string("Manifest field '") + _szKey + "' must be finite.");
    return false;
  }

  _rfOutValue = static_cast<float>(dValue);
  return true;
}

bool TryReadBoolField(
    const nlohmann::json& _roObject,
    const char* _szKey,
    bool& _rbOutValue,
    std::string* _pOutError)
{
  const auto itField = _roObject.find(_szKey);
  if (itField == _roObject.end())
  {
    return true;
  }

  if (!itField->is_boolean())
  {
    SetError(_pOutError, std::string("Manifest field '") + _szKey + "' must be a boolean.");
    return false;
  }

  _rbOutValue = itField->get<bool>();
  return true;
}

} // namespace

void SGameManifest::Reset() noexcept
{
  m_uSchemaVersion = kGameManifestSchemaVersion;
  m_sGameId = "template_game";
  m_sGameTitle = "Template Game";
  m_sGameVersion = "0.1.0";
  m_uSaveDataVersion = 1u;

  m_sBootSceneId = "boot_scene";
  m_sDefaultBindingsPath = "config/default_bindings.json";
  m_sDefaultUiFontPath.clear();
  m_sEngineAssetsRoot = "assets";
  m_sGameAssetsRoot = "game_assets";

  m_oWindow = SGameWindowManifest{};
  m_vctScenes.clear();
}

bool SGameManifest::IsValid(std::string* _pOutError) const
{
  if (m_uSchemaVersion != kGameManifestSchemaVersion)
  {
    SetError(_pOutError, "Unsupported game manifest schemaVersion.");
    return false;
  }

  if (m_sGameId.empty())
  {
    SetError(_pOutError, "Manifest 'gameId' must not be empty.");
    return false;
  }

  if (m_sGameTitle.empty())
  {
    SetError(_pOutError, "Manifest 'gameTitle' must not be empty.");
    return false;
  }

  if (m_sBootSceneId.empty())
  {
    SetError(_pOutError, "Manifest 'bootScene' must not be empty.");
    return false;
  }

  if (m_oWindow.m_uWidth == 0u || m_oWindow.m_uHeight == 0u)
  {
    SetError(_pOutError, "Manifest window dimensions must be greater than zero.");
    return false;
  }

  if (!std::isfinite(m_oWindow.m_fFixedTimestepSeconds) || m_oWindow.m_fFixedTimestepSeconds <= 0.0f)
  {
    SetError(_pOutError, "Manifest window 'fixedTimestepSeconds' must be finite and > 0.");
    return false;
  }

  if (m_vctScenes.empty())
  {
    SetError(_pOutError, "Manifest 'scenes' catalog must contain at least one scene.");
    return false;
  }

  std::unordered_set<uint64_t> setHashes;
  setHashes.reserve(m_vctScenes.size());

  for (const SGameSceneCatalogEntry& roScene : m_vctScenes)
  {
    if (roScene.m_sSceneId.empty())
    {
      SetError(_pOutError, "Manifest scene entry 'id' must not be empty.");
      return false;
    }

    if (roScene.m_sVirtualPath.empty())
    {
      SetError(_pOutError, "Manifest scene entry 'path' must not be empty.");
      return false;
    }

    const uint64_t uComputedHash = HashSceneId(roScene.m_sSceneId);
    if (roScene.m_uSceneIdHash != 0ull && roScene.m_uSceneIdHash != uComputedHash)
    {
      SetError(_pOutError, "Manifest scene entry hash mismatch for scene '" + roScene.m_sSceneId + "'.");
      return false;
    }

    if (!setHashes.insert(uComputedHash).second)
    {
      SetError(_pOutError, "Duplicate scene id in manifest catalog: '" + roScene.m_sSceneId + "'.");
      return false;
    }
  }

  if (FindScene(m_sBootSceneId) == nullptr)
  {
    SetError(_pOutError, "Manifest 'bootScene' ('" + m_sBootSceneId + "') was not found in 'scenes' catalog.");
    return false;
  }

  return true;
}

const SGameSceneCatalogEntry* SGameManifest::FindScene(std::string_view _svSceneId) const noexcept
{
  if (_svSceneId.empty())
  {
    return nullptr;
  }

  const uint64_t uTargetHash = HashSceneId(_svSceneId);
  for (const SGameSceneCatalogEntry& roScene : m_vctScenes)
  {
    const uint64_t uEntryHash = (roScene.m_uSceneIdHash != 0ull)
        ? roScene.m_uSceneIdHash
        : HashSceneId(roScene.m_sSceneId);
    if (uEntryHash == uTargetHash && roScene.m_sSceneId == _svSceneId)
    {
      return &roScene;
    }
  }

  return nullptr;
}

const SGameSceneCatalogEntry* SGameManifest::FindSceneByHash(uint64_t _uSceneIdHash) const noexcept
{
  if (_uSceneIdHash == 0ull)
  {
    return nullptr;
  }

  for (const SGameSceneCatalogEntry& roScene : m_vctScenes)
  {
    const uint64_t uEntryHash = (roScene.m_uSceneIdHash != 0ull)
        ? roScene.m_uSceneIdHash
        : HashSceneId(roScene.m_sSceneId);
    if (uEntryHash == _uSceneIdHash)
    {
      return &roScene;
    }
  }

  return nullptr;
}

bool CGameManifestLoader::LoadFromFile(
    std::string_view _svFilePath,
    SGameManifest& _rOutManifest,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "Manifest file path is empty.");
    return false;
  }

  const std::filesystem::path oFilePath(_svFilePath);
  std::ifstream oFile(oFilePath, std::ios::in | std::ios::binary);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open game manifest file: " + oFilePath.string());
    return false;
  }

  std::ostringstream oBuffer;
  oBuffer << oFile.rdbuf();
  if (oFile.bad())
  {
    SetError(_pOutError, "Failed to read game manifest file: " + oFilePath.string());
    return false;
  }

  return LoadFromJsonString(oBuffer.str(), _rOutManifest, _pOutError);
}

bool CGameManifestLoader::LoadFromJsonString(
    std::string_view _svJsonText,
    SGameManifest& _rOutManifest,
    std::string* _pOutError)
{
  if (_svJsonText.empty())
  {
    SetError(_pOutError, "Game manifest JSON text is empty.");
    return false;
  }

  const nlohmann::json oRoot = nlohmann::json::parse(_svJsonText.begin(), _svJsonText.end(), nullptr, false);
  if (oRoot.is_discarded() || !oRoot.is_object())
  {
    SetError(_pOutError, "Game manifest JSON is malformed or root is not an object.");
    return false;
  }

  SGameManifest oManifest{};
  oManifest.Reset();

  if (!TryReadUInt32Field(oRoot, "schemaVersion", oManifest.m_uSchemaVersion, _pOutError) ||
      !TryReadStringField(oRoot, "gameId", oManifest.m_sGameId, _pOutError) ||
      !TryReadStringField(oRoot, "gameTitle", oManifest.m_sGameTitle, _pOutError) ||
      !TryReadStringField(oRoot, "gameVersion", oManifest.m_sGameVersion, _pOutError) ||
      !TryReadUInt32Field(oRoot, "saveDataVersion", oManifest.m_uSaveDataVersion, _pOutError) ||
      !TryReadStringField(oRoot, "defaultBindingsPath", oManifest.m_sDefaultBindingsPath, _pOutError) ||
      !TryReadStringField(oRoot, "defaultUiFontPath", oManifest.m_sDefaultUiFontPath, _pOutError) ||
      !TryReadStringField(oRoot, "engineAssetsRoot", oManifest.m_sEngineAssetsRoot, _pOutError) ||
      !TryReadStringField(oRoot, "gameAssetsRoot", oManifest.m_sGameAssetsRoot, _pOutError))
  {
    return false;
  }

  if (oRoot.contains("bootScene"))
  {
    if (!TryReadStringField(oRoot, "bootScene", oManifest.m_sBootSceneId, _pOutError))
    {
      return false;
    }
  }
  else if (oRoot.contains("bootSceneId"))
  {
    if (!TryReadStringField(oRoot, "bootSceneId", oManifest.m_sBootSceneId, _pOutError))
    {
      return false;
    }
  }

  const auto itWindow = oRoot.find("window");
  if (itWindow != oRoot.end())
  {
    if (!itWindow->is_object())
    {
      SetError(_pOutError, "Manifest field 'window' must be a JSON object.");
      return false;
    }

    if (!TryReadStringField(*itWindow, "title", oManifest.m_oWindow.m_sTitle, _pOutError) ||
        !TryReadUInt32Field(*itWindow, "width", oManifest.m_oWindow.m_uWidth, _pOutError) ||
        !TryReadUInt32Field(*itWindow, "height", oManifest.m_oWindow.m_uHeight, _pOutError) ||
        !TryReadUInt32Field(*itWindow, "targetFps", oManifest.m_oWindow.m_uTargetFps, _pOutError) ||
        !TryReadFloatField(*itWindow, "fixedTimestepSeconds", oManifest.m_oWindow.m_fFixedTimestepSeconds, _pOutError) ||
        !TryReadBoolField(*itWindow, "vsync", oManifest.m_oWindow.m_bVsync, _pOutError) ||
        !TryReadBoolField(*itWindow, "resizable", oManifest.m_oWindow.m_bResizable, _pOutError) ||
        !TryReadBoolField(*itWindow, "fullscreen", oManifest.m_oWindow.m_bFullscreen, _pOutError) ||
        !TryReadStringField(*itWindow, "graphicsPreset", oManifest.m_oWindow.m_sGraphicsPreset, _pOutError))
    {
      return false;
    }
  }

  const auto itScenes = oRoot.find("scenes");
  if (itScenes == oRoot.end() || !itScenes->is_array())
  {
    SetError(_pOutError, "Manifest must contain a 'scenes' array.");
    return false;
  }

  oManifest.m_vctScenes.reserve(itScenes->size());
  for (const nlohmann::json& roSceneJson : *itScenes)
  {
    if (!roSceneJson.is_object())
    {
      SetError(_pOutError, "Each entry in 'scenes' must be a JSON object.");
      return false;
    }

    SGameSceneCatalogEntry oEntry{};
    if (roSceneJson.contains("id"))
    {
      if (!TryReadStringField(roSceneJson, "id", oEntry.m_sSceneId, _pOutError))
      {
        return false;
      }
    }
    else if (roSceneJson.contains("sceneId"))
    {
      if (!TryReadStringField(roSceneJson, "sceneId", oEntry.m_sSceneId, _pOutError))
      {
        return false;
      }
    }

    if (roSceneJson.contains("path"))
    {
      if (!TryReadStringField(roSceneJson, "path", oEntry.m_sVirtualPath, _pOutError))
      {
        return false;
      }
    }
    else if (roSceneJson.contains("virtualPath"))
    {
      if (!TryReadStringField(roSceneJson, "virtualPath", oEntry.m_sVirtualPath, _pOutError))
      {
        return false;
      }
    }

    if (!TryReadStringField(roSceneJson, "displayName", oEntry.m_sDisplayName, _pOutError))
    {
      return false;
    }

    const auto itPreload = roSceneJson.find("preloadAssets");
    if (itPreload != roSceneJson.end())
    {
      if (!itPreload->is_array())
      {
        SetError(_pOutError, "Scene field 'preloadAssets' must be an array of strings.");
        return false;
      }

      oEntry.m_vctPreloadAssets.reserve(itPreload->size());
      for (const nlohmann::json& roAssetJson : *itPreload)
      {
        if (!roAssetJson.is_string())
        {
          SetError(_pOutError, "Each element in 'preloadAssets' must be a string.");
          return false;
        }
        oEntry.m_vctPreloadAssets.push_back(roAssetJson.get<std::string>());
      }
    }

    oEntry.m_uSceneIdHash = HashSceneId(oEntry.m_sSceneId);
    oManifest.m_vctScenes.push_back(std::move(oEntry));
  }

  if (!oManifest.IsValid(_pOutError))
  {
    return false;
  }

  _rOutManifest = std::move(oManifest);
  return true;
}

bool CGameManifestLoader::SerializeToJsonString(
    const SGameManifest& _roManifest,
    std::string& _rsOutJsonText,
    bool _bPrettyPrint,
    std::string* _pOutError)
{
  if (!_roManifest.IsValid(_pOutError))
  {
    return false;
  }

  nlohmann::json oWindowJson = nlohmann::json::object();
  oWindowJson["title"] = _roManifest.m_oWindow.m_sTitle;
  oWindowJson["width"] = _roManifest.m_oWindow.m_uWidth;
  oWindowJson["height"] = _roManifest.m_oWindow.m_uHeight;
  oWindowJson["targetFps"] = _roManifest.m_oWindow.m_uTargetFps;
  oWindowJson["fixedTimestepSeconds"] = _roManifest.m_oWindow.m_fFixedTimestepSeconds;
  oWindowJson["vsync"] = _roManifest.m_oWindow.m_bVsync;
  oWindowJson["resizable"] = _roManifest.m_oWindow.m_bResizable;
  oWindowJson["fullscreen"] = _roManifest.m_oWindow.m_bFullscreen;
  oWindowJson["graphicsPreset"] = _roManifest.m_oWindow.m_sGraphicsPreset;

  nlohmann::json oScenesJson = nlohmann::json::array();
  for (const SGameSceneCatalogEntry& roScene : _roManifest.m_vctScenes)
  {
    nlohmann::json oSceneJson = nlohmann::json::object();
    oSceneJson["id"] = roScene.m_sSceneId;
    oSceneJson["path"] = roScene.m_sVirtualPath;
    if (!roScene.m_sDisplayName.empty())
    {
      oSceneJson["displayName"] = roScene.m_sDisplayName;
    }
    if (!roScene.m_vctPreloadAssets.empty())
    {
      oSceneJson["preloadAssets"] = roScene.m_vctPreloadAssets;
    }
    oScenesJson.push_back(std::move(oSceneJson));
  }

  nlohmann::json oRoot = nlohmann::json::object();
  oRoot["schemaVersion"] = _roManifest.m_uSchemaVersion;
  oRoot["gameId"] = _roManifest.m_sGameId;
  oRoot["gameTitle"] = _roManifest.m_sGameTitle;
  oRoot["gameVersion"] = _roManifest.m_sGameVersion;
  oRoot["saveDataVersion"] = _roManifest.m_uSaveDataVersion;
  oRoot["bootScene"] = _roManifest.m_sBootSceneId;
  oRoot["defaultBindingsPath"] = _roManifest.m_sDefaultBindingsPath;
  oRoot["defaultUiFontPath"] = _roManifest.m_sDefaultUiFontPath;
  oRoot["engineAssetsRoot"] = _roManifest.m_sEngineAssetsRoot;
  oRoot["gameAssetsRoot"] = _roManifest.m_sGameAssetsRoot;
  oRoot["window"] = std::move(oWindowJson);
  oRoot["scenes"] = std::move(oScenesJson);

  _rsOutJsonText = oRoot.dump(_bPrettyPrint ? 2 : -1);
  return true;
}

bool CGameManifestLoader::SaveToFile(
    std::string_view _svFilePath,
    const SGameManifest& _roManifest,
    bool _bPrettyPrint,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "Manifest output file path is empty.");
    return false;
  }

  std::string sJsonText;
  if (!SerializeToJsonString(_roManifest, sJsonText, _bPrettyPrint, _pOutError))
  {
    return false;
  }

  const std::filesystem::path oFilePath(_svFilePath);
  const std::filesystem::path oParentDir = oFilePath.parent_path();
  if (!oParentDir.empty())
  {
    std::error_code oEc;
    std::filesystem::create_directories(oParentDir, oEc);
    if (oEc)
    {
      SetError(_pOutError, "Failed to create directory for game manifest: " + oParentDir.string());
      return false;
    }
  }

  std::ofstream oFile(oFilePath, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open game manifest file for writing: " + oFilePath.string());
    return false;
  }

  oFile.write(sJsonText.data(), static_cast<std::streamsize>(sJsonText.size()));
  oFile.flush();
  if (!oFile.good())
  {
    SetError(_pOutError, "Failed to write game manifest file: " + oFilePath.string());
    return false;
  }

  return true;
}

} // namespace game
