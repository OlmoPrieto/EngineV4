#include "assets/MaterialLoader.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>

namespace assets
{

namespace
{

using Json = nlohmann::json;

void SetError(std::string* _pOutError, std::string_view _sMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_sMessage.data(), _sMessage.size());
  }
}

[[nodiscard]] bool ReadFloatValue(
    const Json& _rValue,
    std::string_view _sFieldName,
    float _fMin,
    float _fMax,
    bool _bHasMax,
    float& _rOutFloat,
    std::string* _pOutError)
{
  if (!_rValue.is_number())
  {
    SetError(_pOutError, std::string("Field '") + std::string(_sFieldName) + "' must be a number.");
    return false;
  }

  const double dValue = _rValue.get<double>();
  if (!std::isfinite(dValue))
  {
    SetError(_pOutError, std::string("Field '") + std::string(_sFieldName) + "' must be finite.");
    return false;
  }

  const float fValue = static_cast<float>(dValue);
  if (!std::isfinite(fValue) || fValue < _fMin || (_bHasMax && fValue > _fMax))
  {
    SetError(_pOutError, std::string("Field '") + std::string(_sFieldName) + "' is out of valid range.");
    return false;
  }

  _rOutFloat = fValue;
  return true;
}

[[nodiscard]] bool ReadOptionalFloat(
    const Json& _rObject,
    const char* _pKey,
    float _fMin,
    float _fMax,
    bool _bHasMax,
    float& _rOutFloat,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_pKey);
  if (it == _rObject.end())
  {
    return true;
  }

  return ReadFloatValue(*it, _pKey, _fMin, _fMax, _bHasMax, _rOutFloat, _pOutError);
}

[[nodiscard]] bool ReadOptionalVec3(
    const Json& _rObject,
    const char* _pKey,
    float _fMin,
    core::math::Vec3& _rOutVec,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_pKey);
  if (it == _rObject.end())
  {
    return true;
  }

  if (!it->is_array() || it->size() != 3u)
  {
    SetError(_pOutError, std::string("Field '") + _pKey + "' must be an array of 3 numbers.");
    return false;
  }

  float fX = 0.0f;
  float fY = 0.0f;
  float fZ = 0.0f;
  if (!ReadFloatValue((*it)[0u], _pKey, _fMin, 0.0f, false, fX, _pOutError) ||
      !ReadFloatValue((*it)[1u], _pKey, _fMin, 0.0f, false, fY, _pOutError) ||
      !ReadFloatValue((*it)[2u], _pKey, _fMin, 0.0f, false, fZ, _pOutError))
  {
    return false;
  }

  _rOutVec = core::math::Vec3(fX, fY, fZ);
  return true;
}

[[nodiscard]] bool ReadOptionalVec4(
    const Json& _rObject,
    const char* _pKey,
    core::math::Vec4& _rOutVec,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_pKey);
  if (it == _rObject.end())
  {
    return true;
  }

  if (!it->is_array() || it->size() != 4u)
  {
    SetError(_pOutError, std::string("Field '") + _pKey + "' must be an array of 4 numbers.");
    return false;
  }

  float fX = 0.0f;
  float fY = 0.0f;
  float fZ = 0.0f;
  float fW = 0.0f;
  if (!ReadFloatValue((*it)[0u], _pKey, 0.0f, 0.0f, false, fX, _pOutError) ||
      !ReadFloatValue((*it)[1u], _pKey, 0.0f, 0.0f, false, fY, _pOutError) ||
      !ReadFloatValue((*it)[2u], _pKey, 0.0f, 0.0f, false, fZ, _pOutError) ||
      !ReadFloatValue((*it)[3u], _pKey, 0.0f, 1.0f, true, fW, _pOutError))
  {
    return false;
  }

  _rOutVec = core::math::Vec4(fX, fY, fZ, fW);
  return true;
}

[[nodiscard]] bool ReadOptionalTextureSlot(
    const Json& _rTexturesObj,
    const char* _pKey,
    MaterialTextureSlot& _rOutSlot,
    std::string* _pOutError)
{
  const auto it = _rTexturesObj.find(_pKey);
  if (it == _rTexturesObj.end())
  {
    return true;
  }

  if (it->is_null())
  {
    _rOutSlot.Clear();
    return true;
  }

  if (!it->is_string())
  {
    SetError(_pOutError, std::string("Texture slot '") + _pKey + "' must be a string or null.");
    return false;
  }

  const std::string& rPath = it->get_ref<const std::string&>();
  if (rPath.empty())
  {
    _rOutSlot.Clear();
  }
  else
  {
    _rOutSlot.SetPath(rPath);
  }

  return true;
}

} // namespace

bool CMaterialLoader::Load(const AssetLoadContext& _rContext, MaterialAsset& _rOutMaterial)
{
  return LoadFromFile(_rContext.m_sResolvedPath, _rOutMaterial, nullptr);
}

void CMaterialLoader::Unload(MaterialAsset& _rMaterial) noexcept
{
  _rMaterial.Reset();
}

bool CMaterialLoader::LoadFromFile(
    std::string_view _sFilePath,
    MaterialAsset& _rOutMaterial,
    std::string* _pOutError)
{
  _rOutMaterial.Reset();

  if (_sFilePath.empty())
  {
    SetError(_pOutError, "Material file path is empty.");
    return false;
  }

  const std::string sPath(_sFilePath);
  std::ifstream oFile(sPath, std::ios::binary);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open material file: " + sPath);
    return false;
  }

  std::ostringstream oStream;
  oStream << oFile.rdbuf();
  if (oFile.bad())
  {
    SetError(_pOutError, "Failed while reading material file: " + sPath);
    return false;
  }

  return LoadFromJsonString(oStream.str(), _rOutMaterial, _pOutError);
}

bool CMaterialLoader::LoadFromJsonString(
    std::string_view _sJsonText,
    MaterialAsset& _rOutMaterial,
    std::string* _pOutError)
{
  _rOutMaterial.Reset();

  if (_sJsonText.empty())
  {
    SetError(_pOutError, "Material JSON document is empty.");
    return false;
  }

  const Json oRoot = Json::parse(_sJsonText.begin(), _sJsonText.end(), nullptr, false);
  if (oRoot.is_discarded())
  {
    SetError(_pOutError, "Malformed JSON in material document.");
    return false;
  }

  if (!oRoot.is_object())
  {
    SetError(_pOutError, "Material JSON root must be an object.");
    return false;
  }

  MaterialAsset oParsed{};

  // Optional "version" field (defaults to kMaterialSchemaVersion == 1).
  if (const auto itVersion = oRoot.find("version"); itVersion != oRoot.end())
  {
    if (!itVersion->is_number_integer() && !itVersion->is_number_unsigned())
    {
      SetError(_pOutError, "Field 'version' must be an integer.");
      return false;
    }

    const int64_t iVersion = itVersion->get<int64_t>();
    if (iVersion != static_cast<int64_t>(kMaterialSchemaVersion))
    {
      SetError(_pOutError, "Unsupported material schema version.");
      return false;
    }

    oParsed.m_uSchemaVersion = static_cast<uint32_t>(iVersion);
  }

  // Optional "name" field.
  if (const auto itName = oRoot.find("name"); itName != oRoot.end())
  {
    if (!itName->is_string())
    {
      SetError(_pOutError, "Field 'name' must be a string.");
      return false;
    }
    oParsed.m_sName = itName->get_ref<const std::string&>();
  }

  // Optional "textures" object.
  if (const auto itTextures = oRoot.find("textures"); itTextures != oRoot.end())
  {
    if (!itTextures->is_null())
    {
      if (!itTextures->is_object())
      {
        SetError(_pOutError, "Field 'textures' must be an object or null.");
        return false;
      }

      if (!ReadOptionalTextureSlot(*itTextures, "albedo", oParsed.m_oAlbedoMap, _pOutError) ||
          !ReadOptionalTextureSlot(*itTextures, "metallic", oParsed.m_oMetallicMap, _pOutError) ||
          !ReadOptionalTextureSlot(*itTextures, "roughness", oParsed.m_oRoughnessMap, _pOutError) ||
          !ReadOptionalTextureSlot(*itTextures, "normal", oParsed.m_oNormalMap, _pOutError) ||
          !ReadOptionalTextureSlot(*itTextures, "emissive", oParsed.m_oEmissiveMap, _pOutError))
      {
        return false;
      }
    }
  }

  // Optional PBR scalar and color factors.
  if (!ReadOptionalVec4(oRoot, "albedoFactor", oParsed.m_v4AlbedoFactor, _pOutError) ||
      !ReadOptionalFloat(oRoot, "metallicFactor", 0.0f, 1.0f, true, oParsed.m_fMetallicFactor, _pOutError) ||
      !ReadOptionalFloat(oRoot, "roughnessFactor", 0.0f, 1.0f, true, oParsed.m_fRoughnessFactor, _pOutError) ||
      !ReadOptionalFloat(oRoot, "normalScale", 0.0f, 0.0f, false, oParsed.m_fNormalScale, _pOutError) ||
      !ReadOptionalVec3(oRoot, "emissiveFactor", 0.0f, oParsed.m_v3EmissiveFactor, _pOutError) ||
      !ReadOptionalFloat(oRoot, "alphaCutoff", 0.0f, 1.0f, true, oParsed.m_fAlphaCutoff, _pOutError))
  {
    return false;
  }

  // Optional "alphaMode" field.
  if (const auto itAlphaMode = oRoot.find("alphaMode"); itAlphaMode != oRoot.end())
  {
    if (!itAlphaMode->is_string())
    {
      SetError(_pOutError, "Field 'alphaMode' must be a string.");
      return false;
    }

    const std::string& rModeStr = itAlphaMode->get_ref<const std::string&>();
    if (!TryParseAlphaMode(rModeStr, oParsed.m_eAlphaMode))
    {
      SetError(_pOutError, "Invalid 'alphaMode' value: '" + rModeStr + "'. Expected Opaque, Mask, or Blend.");
      return false;
    }
  }

  // Optional "doubleSided" field.
  if (const auto itDoubleSided = oRoot.find("doubleSided"); itDoubleSided != oRoot.end())
  {
    if (!itDoubleSided->is_boolean())
    {
      SetError(_pOutError, "Field 'doubleSided' must be a boolean.");
      return false;
    }
    oParsed.m_bDoubleSided = itDoubleSided->get<bool>();
  }

  if (!oParsed.IsValid())
  {
    SetError(_pOutError, "Parsed material failed validation.");
    return false;
  }

  _rOutMaterial = std::move(oParsed);
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  return true;
}

bool CMaterialLoader::SerializeToJsonString(
    const MaterialAsset& _rMaterial,
    std::string& _rOutJsonText,
    std::string* _pOutError)
{
  _rOutJsonText.clear();

  if (!_rMaterial.IsValid())
  {
    SetError(_pOutError, "Cannot serialize an invalid MaterialAsset.");
    return false;
  }

  Json oRoot = Json::object();
  oRoot["version"] = _rMaterial.m_uSchemaVersion;

  if (!_rMaterial.m_sName.empty())
  {
    oRoot["name"] = _rMaterial.m_sName;
  }

  Json oTextures = Json::object();
  if (_rMaterial.m_oAlbedoMap.HasTexturePath())
  {
    oTextures["albedo"] = NormalizeAssetPath(_rMaterial.m_oAlbedoMap.m_sPath);
  }
  if (_rMaterial.m_oMetallicMap.HasTexturePath())
  {
    oTextures["metallic"] = NormalizeAssetPath(_rMaterial.m_oMetallicMap.m_sPath);
  }
  if (_rMaterial.m_oRoughnessMap.HasTexturePath())
  {
    oTextures["roughness"] = NormalizeAssetPath(_rMaterial.m_oRoughnessMap.m_sPath);
  }
  if (_rMaterial.m_oNormalMap.HasTexturePath())
  {
    oTextures["normal"] = NormalizeAssetPath(_rMaterial.m_oNormalMap.m_sPath);
  }
  if (_rMaterial.m_oEmissiveMap.HasTexturePath())
  {
    oTextures["emissive"] = NormalizeAssetPath(_rMaterial.m_oEmissiveMap.m_sPath);
  }
  oRoot["textures"] = std::move(oTextures);

  oRoot["albedoFactor"] = Json::array({
      _rMaterial.m_v4AlbedoFactor.m_fX,
      _rMaterial.m_v4AlbedoFactor.m_fY,
      _rMaterial.m_v4AlbedoFactor.m_fZ,
      _rMaterial.m_v4AlbedoFactor.m_fW
  });
  oRoot["metallicFactor"] = _rMaterial.m_fMetallicFactor;
  oRoot["roughnessFactor"] = _rMaterial.m_fRoughnessFactor;
  oRoot["normalScale"] = _rMaterial.m_fNormalScale;
  oRoot["emissiveFactor"] = Json::array({
      _rMaterial.m_v3EmissiveFactor.m_fX,
      _rMaterial.m_v3EmissiveFactor.m_fY,
      _rMaterial.m_v3EmissiveFactor.m_fZ
  });
  oRoot["alphaMode"] = std::string(AlphaModeToString(_rMaterial.m_eAlphaMode));
  oRoot["alphaCutoff"] = _rMaterial.m_fAlphaCutoff;
  oRoot["doubleSided"] = _rMaterial.m_bDoubleSided;

  _rOutJsonText = oRoot.dump(2);
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  return true;
}

bool CMaterialLoader::SaveToFile(
    std::string_view _sFilePath,
    const MaterialAsset& _rMaterial,
    std::string* _pOutError)
{
  if (_sFilePath.empty())
  {
    SetError(_pOutError, "Material output file path is empty.");
    return false;
  }

  std::string sJsonText;
  if (!SerializeToJsonString(_rMaterial, sJsonText, _pOutError))
  {
    return false;
  }

  const std::string sPath(_sFilePath);
  std::ofstream oFile(sPath, std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open material file for writing: " + sPath);
    return false;
  }

  oFile.write(sJsonText.data(), static_cast<std::streamsize>(sJsonText.size()));
  oFile.put('\n');
  if (!oFile.good())
  {
    SetError(_pOutError, "Failed while writing material file: " + sPath);
    return false;
  }

  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  return true;
}

} // namespace assets
