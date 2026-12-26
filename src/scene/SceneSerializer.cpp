#include "scene/SceneSerializer.h"

#include "assets/AssetManager.h"
#include "assets/AssetTypes.h"
#include "assets/MaterialAsset.h"
#include "assets/MeshAsset.h"
#include "editor/EditorContext.h"
#include "scene/SceneComponents.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace scene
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

void ClearError(std::string* _pOutError)
{
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
}

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _v3Value) noexcept
{
  return std::isfinite(_v3Value.m_fX) &&
         std::isfinite(_v3Value.m_fY) &&
         std::isfinite(_v3Value.m_fZ);
}

[[nodiscard]] bool IsFiniteQuat(const core::math::Quat& _qValue) noexcept
{
  return std::isfinite(_qValue.m_fX) &&
         std::isfinite(_qValue.m_fY) &&
         std::isfinite(_qValue.m_fZ) &&
         std::isfinite(_qValue.m_fW);
}

[[nodiscard]] bool ReadFiniteFloat(
    const Json& _rValue,
    std::string_view _sFieldName,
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
  if (!std::isfinite(fValue))
  {
    SetError(_pOutError, std::string("Field '") + std::string(_sFieldName) + "' overflows float range.");
    return false;
  }

  _rOutFloat = fValue;
  return true;
}

[[nodiscard]] bool ReadOptionalFloat(
    const Json& _rObject,
    const char* _szKey,
    float& _rOutFloat,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_szKey);
  if (it == _rObject.end())
  {
    return true;
  }
  return ReadFiniteFloat(*it, _szKey, _rOutFloat, _pOutError);
}

[[nodiscard]] bool ReadOptionalBool(
    const Json& _rObject,
    const char* _szKey,
    bool& _rOutBool,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_szKey);
  if (it == _rObject.end())
  {
    return true;
  }

  if (!it->is_boolean())
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' must be a boolean.");
    return false;
  }

  _rOutBool = it->get<bool>();
  return true;
}

[[nodiscard]] bool ReadUInt64Value(
    const Json& _rValue,
    std::string_view _sFieldName,
    uint64_t& _rOutValue,
    std::string* _pOutError)
{
  if (_rValue.is_number_unsigned())
  {
    _rOutValue = _rValue.get<uint64_t>();
    return true;
  }

  if (_rValue.is_number_integer())
  {
    const int64_t iValue = _rValue.get<int64_t>();
    if (iValue < 0)
    {
      SetError(_pOutError, std::string("Field '") + std::string(_sFieldName) + "' must be non-negative.");
      return false;
    }
    _rOutValue = static_cast<uint64_t>(iValue);
    return true;
  }

  SetError(_pOutError, std::string("Field '") + std::string(_sFieldName) + "' must be an unsigned integer.");
  return false;
}

[[nodiscard]] bool ReadUInt32Value(
    const Json& _rValue,
    std::string_view _sFieldName,
    uint32_t& _rOutValue,
    std::string* _pOutError)
{
  uint64_t uWide = 0ull;
  if (!ReadUInt64Value(_rValue, _sFieldName, uWide, _pOutError))
  {
    return false;
  }

  if (uWide > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()))
  {
    SetError(_pOutError, std::string("Field '") + std::string(_sFieldName) + "' exceeds uint32 range.");
    return false;
  }

  _rOutValue = static_cast<uint32_t>(uWide);
  return true;
}

[[nodiscard]] bool ReadOptionalUInt32(
    const Json& _rObject,
    const char* _szKey,
    uint32_t& _rOutValue,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_szKey);
  if (it == _rObject.end())
  {
    return true;
  }
  return ReadUInt32Value(*it, _szKey, _rOutValue, _pOutError);
}

[[nodiscard]] bool ReadOptionalUInt64(
    const Json& _rObject,
    const char* _szKey,
    uint64_t& _rOutValue,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_szKey);
  if (it == _rObject.end())
  {
    return true;
  }
  return ReadUInt64Value(*it, _szKey, _rOutValue, _pOutError);
}

[[nodiscard]] bool ReadOptionalPathString(
    const Json& _rObject,
    const char* _szKey,
    std::string& _rOutPath,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_szKey);
  if (it == _rObject.end() || it->is_null())
  {
    _rOutPath.clear();
    return true;
  }

  if (!it->is_string())
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' must be a string or null.");
    return false;
  }

  const std::string& rRawPath = it->get_ref<const std::string&>();
  _rOutPath = rRawPath.empty() ? std::string{} : assets::NormalizeAssetPath(rRawPath);
  return true;
}

[[nodiscard]] bool ReadOptionalVec3(
    const Json& _rObject,
    const char* _szKey,
    core::math::Vec3& _rOutVec,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_szKey);
  if (it == _rObject.end())
  {
    return true;
  }

  if (!it->is_array() || it->size() != 3u)
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' must be an array of 3 numbers.");
    return false;
  }

  float fX = 0.0f;
  float fY = 0.0f;
  float fZ = 0.0f;
  if (!ReadFiniteFloat((*it)[0u], _szKey, fX, _pOutError) ||
      !ReadFiniteFloat((*it)[1u], _szKey, fY, _pOutError) ||
      !ReadFiniteFloat((*it)[2u], _szKey, fZ, _pOutError))
  {
    return false;
  }

  _rOutVec = core::math::Vec3(fX, fY, fZ);
  return true;
}

[[nodiscard]] bool ReadOptionalQuat(
    const Json& _rObject,
    const char* _szKey,
    core::math::Quat& _rOutQuat,
    std::string* _pOutError)
{
  const auto it = _rObject.find(_szKey);
  if (it == _rObject.end())
  {
    return true;
  }

  if (!it->is_array() || it->size() != 4u)
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' must be an array of 4 numbers.");
    return false;
  }

  float fX = 0.0f;
  float fY = 0.0f;
  float fZ = 0.0f;
  float fW = 1.0f;
  if (!ReadFiniteFloat((*it)[0u], _szKey, fX, _pOutError) ||
      !ReadFiniteFloat((*it)[1u], _szKey, fY, _pOutError) ||
      !ReadFiniteFloat((*it)[2u], _szKey, fZ, _pOutError) ||
      !ReadFiniteFloat((*it)[3u], _szKey, fW, _pOutError))
  {
    return false;
  }

  _rOutQuat = core::math::Quat(fX, fY, fZ, fW);
  return true;
}

[[nodiscard]] std::string LookupOverridePath(
    const SSceneSerializeOptions& _oOptions,
    AssetId _uAssetId)
{
  if (_uAssetId == kInvalidAssetId || _oOptions.m_pAssetPathOverrides == nullptr)
  {
    return {};
  }

  const auto it = _oOptions.m_pAssetPathOverrides->find(_uAssetId);
  if (it == _oOptions.m_pAssetPathOverrides->end() || it->second.empty())
  {
    return {};
  }

  return assets::NormalizeAssetPath(it->second);
}

struct SParsedEntity
{
  uint32_t m_uSerializedId = 0u;
  bool m_bHasName = false;
  std::string m_sName;

  bool m_bHasTransform = false;
  core::math::Vec3 m_v3LocalPosition = core::math::Vec3::Zero();
  core::math::Quat m_qLocalRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3LocalScale = core::math::Vec3::One();
  bool m_bHasParent = false;
  uint32_t m_uParentId = 0u;
  uint32_t m_uParentIndex = 0xFFFFFFFFu;

  bool m_bHasMeshRenderer = false;
  MeshRenderer m_oMeshRenderer{};
  std::string m_sMeshPath;
  AssetId m_uMeshAssetId = kInvalidAssetId;
  uint32_t m_uMeshHandleRaw = 0u;
  std::string m_sMaterialPath;
  AssetId m_uMaterialAssetId = kInvalidAssetId;
  uint32_t m_uMaterialHandleRaw = 0u;

  bool m_bHasParticleEmitter = false;
  ParticleEmitter m_oParticleEmitter{};
  std::string m_sPsyPath;

  bool m_bHasAudioSource = false;
  AudioSource m_oAudioSource{};
  std::string m_sClipPath;

  bool m_bHasAudioListener = false;
  AudioListener m_oAudioListener{};

  bool m_bHasLight = false;
  Light m_oLight{};
};

template <typename TAsset, typename THandle>
[[nodiscard]] bool ResolveOrLoadAssetHandle(
    assets::CAssetManager* _pAssetManager,
    bool _bLoadReferencedAssets,
    bool _bFailOnMissingAssets,
    std::string_view _sVirtualPath,
    AssetId _uAssetId,
    uint32_t _uFallbackRawHandle,
    const char* _szAssetKind,
    THandle& _rOutHandle,
    std::string* _pOutError)
{
  _rOutHandle = THandle::Invalid();

  if (_pAssetManager == nullptr)
  {
    _rOutHandle = THandle::FromRaw(_uFallbackRawHandle);
    return true;
  }

  if (!_sVirtualPath.empty())
  {
    THandle hFound = _pAssetManager->FindHandle<TAsset>(_sVirtualPath);
    if (!hFound.IsValid() && _bLoadReferencedAssets)
    {
      assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::Success;
      hFound = _pAssetManager->Load<TAsset>(_sVirtualPath, &eStatus);
    }

    if (hFound.IsValid())
    {
      _rOutHandle = hFound;
      return true;
    }

    if (_bFailOnMissingAssets)
    {
      SetError(
          _pOutError,
          std::string("Failed to resolve or load ") + _szAssetKind + " asset: '" +
              std::string(_sVirtualPath) + "'.");
      return false;
    }
    return true;
  }

  if (_uAssetId != kInvalidAssetId)
  {
    const THandle hFound = _pAssetManager->FindHandle<TAsset>(_uAssetId);
    if (hFound.IsValid())
    {
      _rOutHandle = hFound;
      return true;
    }

    if (_bFailOnMissingAssets)
    {
      SetError(
          _pOutError,
          std::string("Failed to resolve ") + _szAssetKind + " asset by AssetId.");
      return false;
    }
  }

  return true;
}

} // namespace

bool CSceneSerializer::SerializeToJsonString(
    const ecs::CRegistry& _rRegistry,
    std::string& _rOutJsonText,
    const SSceneSerializeOptions& _oOptions,
    std::string* _pOutError)
{
  _rOutJsonText.clear();

  std::vector<ecs::Entity> vctEntities;
  _rRegistry.GetAliveEntities(vctEntities);

  // Assign deterministic 0..N-1 serialized entity IDs in slot order.
  std::unordered_map<uint32_t, uint32_t> dctRawEntityToId;
  dctRawEntityToId.reserve(vctEntities.size());
  for (uint32_t uIndex = 0u; uIndex < static_cast<uint32_t>(vctEntities.size()); ++uIndex)
  {
    dctRawEntityToId.emplace(vctEntities[uIndex].Raw(), uIndex);
  }

  Json oRoot = Json::object();
  oRoot["version"] = kSceneSchemaVersion;
  if (!_oOptions.m_sSceneName.empty())
  {
    oRoot["name"] = std::string(_oOptions.m_sSceneName);
  }

  Json oEntitiesArray = Json::array();
  for (uint32_t uIndex = 0u; uIndex < static_cast<uint32_t>(vctEntities.size()); ++uIndex)
  {
    const ecs::Entity hEntity = vctEntities[uIndex];

    Json oEntityObj = Json::object();
    oEntityObj["id"] = uIndex;

    if (const editor::SEntityName* pName = _rRegistry.TryGet<editor::SEntityName>(hEntity))
    {
      oEntityObj["name"] = std::string(pName->GetName());
    }

    Json oComponents = Json::object();

    // Transform
    if (const Transform* pTransform = _rRegistry.TryGet<Transform>(hEntity))
    {
      if (!IsFiniteVec3(pTransform->m_v3LocalPosition) ||
          !IsFiniteQuat(pTransform->m_qLocalRotation) ||
          !IsFiniteVec3(pTransform->m_v3LocalScale))
      {
        SetError(_pOutError, "Cannot serialize Transform containing non-finite floating-point values.");
        return false;
      }

      Json oTransformObj = Json::object();
      oTransformObj["position"] = Json::array({
          pTransform->m_v3LocalPosition.m_fX,
          pTransform->m_v3LocalPosition.m_fY,
          pTransform->m_v3LocalPosition.m_fZ
      });
      oTransformObj["rotation"] = Json::array({
          pTransform->m_qLocalRotation.m_fX,
          pTransform->m_qLocalRotation.m_fY,
          pTransform->m_qLocalRotation.m_fZ,
          pTransform->m_qLocalRotation.m_fW
      });
      oTransformObj["scale"] = Json::array({
          pTransform->m_v3LocalScale.m_fX,
          pTransform->m_v3LocalScale.m_fY,
          pTransform->m_v3LocalScale.m_fZ
      });

      if (pTransform->m_hParent.IsValid())
      {
        const auto itParent = dctRawEntityToId.find(pTransform->m_hParent.Raw());
        if (itParent != dctRawEntityToId.end())
        {
          oTransformObj["parent"] = itParent->second;
        }
        else
        {
          oTransformObj["parent"] = nullptr;
        }
      }
      else
      {
        oTransformObj["parent"] = nullptr;
      }

      oComponents["Transform"] = std::move(oTransformObj);
    }

    // MeshRenderer (including mesh and ".mat" references)
    if (const MeshRenderer* pMeshRenderer = _rRegistry.TryGet<MeshRenderer>(hEntity))
    {
      Json oMeshObj = Json::object();

      std::string sMeshPath;
      AssetId uMeshAssetId = kInvalidAssetId;
      if (_oOptions.m_pAssetManager != nullptr && pMeshRenderer->m_hMesh.IsValid())
      {
        const std::string_view sResolved = _oOptions.m_pAssetManager->GetVirtualPath(pMeshRenderer->m_hMesh);
        if (!sResolved.empty())
        {
          sMeshPath = assets::NormalizeAssetPath(sResolved);
        }
        uMeshAssetId = _oOptions.m_pAssetManager->GetAssetId(pMeshRenderer->m_hMesh);
      }
      if (sMeshPath.empty() && uMeshAssetId != kInvalidAssetId)
      {
        sMeshPath = LookupOverridePath(_oOptions, uMeshAssetId);
      }

      if (!sMeshPath.empty())
      {
        oMeshObj["meshPath"] = sMeshPath;
      }
      if (uMeshAssetId != kInvalidAssetId)
      {
        oMeshObj["meshAssetId"] = uMeshAssetId;
      }
      oMeshObj["meshHandleRaw"] = pMeshRenderer->m_hMesh.Raw();

      std::string sMaterialPath;
      AssetId uMaterialAssetId = kInvalidAssetId;
      if (_oOptions.m_pAssetManager != nullptr && pMeshRenderer->m_hMaterial.IsValid())
      {
        const std::string_view sResolved =
            _oOptions.m_pAssetManager->GetVirtualPath(pMeshRenderer->m_hMaterial);
        if (!sResolved.empty())
        {
          sMaterialPath = assets::NormalizeAssetPath(sResolved);
        }
        uMaterialAssetId = _oOptions.m_pAssetManager->GetAssetId(pMeshRenderer->m_hMaterial);
      }
      if (sMaterialPath.empty() && uMaterialAssetId != kInvalidAssetId)
      {
        sMaterialPath = LookupOverridePath(_oOptions, uMaterialAssetId);
      }

      if (!sMaterialPath.empty())
      {
        oMeshObj["materialPath"] = sMaterialPath;
      }
      if (uMaterialAssetId != kInvalidAssetId)
      {
        oMeshObj["materialAssetId"] = uMaterialAssetId;
      }
      oMeshObj["materialHandleRaw"] = pMeshRenderer->m_hMaterial.Raw();

      oMeshObj["layerMask"] = pMeshRenderer->m_uLayerMask;
      oMeshObj["visible"] = pMeshRenderer->m_bVisible;
      oMeshObj["castShadows"] = pMeshRenderer->m_bCastShadows;
      oMeshObj["receiveShadows"] = pMeshRenderer->m_bReceiveShadows;

      oComponents["MeshRenderer"] = std::move(oMeshObj);
    }

    // ParticleEmitter (".psy" stub)
    if (const ParticleEmitter* pEmitter = _rRegistry.TryGet<ParticleEmitter>(hEntity))
    {
      if (!std::isfinite(pEmitter->m_fEmissionRateScale))
      {
        SetError(_pOutError, "Cannot serialize ParticleEmitter with non-finite emissionRateScale.");
        return false;
      }

      Json oEmitterObj = Json::object();
      const std::string sPsyPath = LookupOverridePath(_oOptions, pEmitter->m_uPsyAssetId);
      if (!sPsyPath.empty())
      {
        oEmitterObj["psyPath"] = sPsyPath;
      }
      oEmitterObj["psyAssetId"] = pEmitter->m_uPsyAssetId;
      oEmitterObj["effectAssetHandleRaw"] = pEmitter->m_hEffectAsset.Raw();
      oEmitterObj["runtimeEmitterHandleRaw"] = pEmitter->m_hRuntimeEmitter.Raw();
      oEmitterObj["emissionRateScale"] = pEmitter->m_fEmissionRateScale;
      oEmitterObj["playing"] = pEmitter->m_bPlaying;
      oEmitterObj["looping"] = pEmitter->m_bLooping;

      oComponents["ParticleEmitter"] = std::move(oEmitterObj);
    }

    // AudioSource stub
    if (const AudioSource* pAudioSource = _rRegistry.TryGet<AudioSource>(hEntity))
    {
      if (!std::isfinite(pAudioSource->m_fVolume) ||
          !std::isfinite(pAudioSource->m_fPitch) ||
          !std::isfinite(pAudioSource->m_fMinDistance) ||
          !std::isfinite(pAudioSource->m_fMaxDistance))
      {
        SetError(_pOutError, "Cannot serialize AudioSource with non-finite floating-point fields.");
        return false;
      }

      Json oAudioObj = Json::object();
      const std::string sClipPath = LookupOverridePath(_oOptions, pAudioSource->m_uClipAssetId);
      if (!sClipPath.empty())
      {
        oAudioObj["clipPath"] = sClipPath;
      }
      oAudioObj["clipAssetId"] = pAudioSource->m_uClipAssetId;
      oAudioObj["clipHandleRaw"] = pAudioSource->m_hClip.Raw();
      oAudioObj["runtimeSourceHandleRaw"] = pAudioSource->m_hRuntimeSource.Raw();
      oAudioObj["volume"] = pAudioSource->m_fVolume;
      oAudioObj["pitch"] = pAudioSource->m_fPitch;
      oAudioObj["minDistance"] = pAudioSource->m_fMinDistance;
      oAudioObj["maxDistance"] = pAudioSource->m_fMaxDistance;
      oAudioObj["looping"] = pAudioSource->m_bLooping;
      oAudioObj["spatialized"] = pAudioSource->m_bSpatialized;
      oAudioObj["playOnAwake"] = pAudioSource->m_bPlayOnAwake;

      oComponents["AudioSource"] = std::move(oAudioObj);
    }

    // AudioListener stub
    if (const AudioListener* pListener = _rRegistry.TryGet<AudioListener>(hEntity))
    {
      if (!std::isfinite(pListener->m_fMasterVolume))
      {
        SetError(_pOutError, "Cannot serialize AudioListener with non-finite masterVolume.");
        return false;
      }

      Json oListenerObj = Json::object();
      oListenerObj["masterVolume"] = pListener->m_fMasterVolume;
      oListenerObj["active"] = pListener->m_bActive;

      oComponents["AudioListener"] = std::move(oListenerObj);
    }

    // Light (Directional / Point)
    if (const Light* pLight = _rRegistry.TryGet<Light>(hEntity))
    {
      if (!IsFiniteVec3(pLight->m_v3Color) || !std::isfinite(pLight->m_fIntensity) ||
          !std::isfinite(pLight->m_fRange))
      {
        SetError(_pOutError, "Cannot serialize Light with non-finite color, intensity, or range.");
        return false;
      }

      Json oLightObj = Json::object();
      oLightObj["type"] = (pLight->m_eType == ELightType::Directional) ? "directional" : "point";
      oLightObj["color"] = Json::array({pLight->m_v3Color.m_fX, pLight->m_v3Color.m_fY, pLight->m_v3Color.m_fZ});
      oLightObj["intensity"] = pLight->m_fIntensity;
      oLightObj["range"] = pLight->m_fRange;
      oLightObj["enabled"] = pLight->m_bEnabled;
      oLightObj["castShadows"] = pLight->m_bCastShadows;

      oComponents["Light"] = std::move(oLightObj);
    }

    oEntityObj["components"] = std::move(oComponents);
    oEntitiesArray.push_back(std::move(oEntityObj));
  }

  oRoot["entities"] = std::move(oEntitiesArray);

  _rOutJsonText = _oOptions.m_bPrettyPrint ? oRoot.dump(2) : oRoot.dump();
  ClearError(_pOutError);
  return true;
}

bool CSceneSerializer::SaveToFile(
    std::string_view _sFilePath,
    const ecs::CRegistry& _rRegistry,
    const SSceneSerializeOptions& _oOptions,
    std::string* _pOutError)
{
  if (_sFilePath.empty())
  {
    SetError(_pOutError, "Scene output file path is empty.");
    return false;
  }

  std::string sJsonText;
  if (!SerializeToJsonString(_rRegistry, sJsonText, _oOptions, _pOutError))
  {
    return false;
  }

  const std::string sPath(_sFilePath);
  std::ofstream oFile(sPath, std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open scene file for writing: " + sPath);
    return false;
  }

  oFile.write(sJsonText.data(), static_cast<std::streamsize>(sJsonText.size()));
  oFile.put('\n');
  if (!oFile.good())
  {
    SetError(_pOutError, "Failed while writing scene file: " + sPath);
    return false;
  }

  ClearError(_pOutError);
  return true;
}

bool CSceneSerializer::DeserializeFromJsonString(
    std::string_view _sJsonText,
    ecs::CRegistry& _rRegistry,
    const SSceneDeserializeOptions& _oOptions,
    SSceneDeserializeResult* _pOutResult,
    std::string* _pOutError)
{
  if (_pOutResult != nullptr)
  {
    _pOutResult->Reset();
  }

  if (_sJsonText.empty())
  {
    SetError(_pOutError, "Scene JSON document is empty.");
    return false;
  }

  const Json oRoot = Json::parse(_sJsonText.begin(), _sJsonText.end(), nullptr, false);
  if (oRoot.is_discarded())
  {
    SetError(_pOutError, "Malformed JSON in scene document.");
    return false;
  }

  if (!oRoot.is_object())
  {
    SetError(_pOutError, "Scene JSON root must be an object.");
    return false;
  }

  uint32_t uSchemaVersion = kSceneSchemaVersion;
  if (const auto itVersion = oRoot.find("version"); itVersion != oRoot.end())
  {
    if (!ReadUInt32Value(*itVersion, "version", uSchemaVersion, _pOutError))
    {
      return false;
    }
    if (uSchemaVersion != kSceneSchemaVersion)
    {
      SetError(_pOutError, "Unsupported scene schema version.");
      return false;
    }
  }

  std::string sSceneName;
  if (const auto itName = oRoot.find("name"); itName != oRoot.end())
  {
    if (!itName->is_string())
    {
      SetError(_pOutError, "Field 'name' must be a string.");
      return false;
    }
    sSceneName = itName->get_ref<const std::string&>();
  }

  const auto itEntities = oRoot.find("entities");
  if (itEntities == oRoot.end() || !itEntities->is_array())
  {
    SetError(_pOutError, "Scene JSON must contain an 'entities' array.");
    return false;
  }

  std::vector<SParsedEntity> vctParsedEntities;
  vctParsedEntities.reserve(itEntities->size());

  std::unordered_map<uint32_t, uint32_t> dctIdToIndex;
  dctIdToIndex.reserve(itEntities->size());

  std::unordered_map<AssetId, std::string> dctResolvedPaths;

  // Phase 1: Parse and validate all entities and components without mutating _rRegistry.
  for (size_t uIdx = 0u; uIdx < itEntities->size(); ++uIdx)
  {
    const Json& rEntityJson = (*itEntities)[uIdx];
    if (!rEntityJson.is_object())
    {
      SetError(_pOutError, "Each entry in 'entities' must be a JSON object.");
      return false;
    }

    SParsedEntity oParsed{};

    const auto itId = rEntityJson.find("id");
    if (itId == rEntityJson.end())
    {
      SetError(_pOutError, "Entity entry is missing required integer field 'id'.");
      return false;
    }
    if (!ReadUInt32Value(*itId, "id", oParsed.m_uSerializedId, _pOutError))
    {
      return false;
    }

    const uint32_t uEntityIndex = static_cast<uint32_t>(vctParsedEntities.size());
    if (!dctIdToIndex.emplace(oParsed.m_uSerializedId, uEntityIndex).second)
    {
      SetError(_pOutError, "Duplicate entity 'id' found in scene JSON.");
      return false;
    }

    if (const auto itEntityName = rEntityJson.find("name"); itEntityName != rEntityJson.end())
    {
      if (!itEntityName->is_null())
      {
        if (!itEntityName->is_string())
        {
          SetError(_pOutError, "Entity field 'name' must be a string or null.");
          return false;
        }
        oParsed.m_bHasName = true;
        oParsed.m_sName = itEntityName->get_ref<const std::string&>();
      }
    }

    const auto itComponents = rEntityJson.find("components");
    if (itComponents != rEntityJson.end() && !itComponents->is_null())
    {
      if (!itComponents->is_object())
      {
        SetError(_pOutError, "Entity field 'components' must be an object.");
        return false;
      }

      // Transform
      if (const auto itTransform = itComponents->find("Transform");
          itTransform != itComponents->end() && !itTransform->is_null())
      {
        if (!itTransform->is_object())
        {
          SetError(_pOutError, "Component 'Transform' must be an object.");
          return false;
        }

        oParsed.m_bHasTransform = true;
        if (!ReadOptionalVec3(*itTransform, "position", oParsed.m_v3LocalPosition, _pOutError) ||
            !ReadOptionalQuat(*itTransform, "rotation", oParsed.m_qLocalRotation, _pOutError) ||
            !ReadOptionalVec3(*itTransform, "scale", oParsed.m_v3LocalScale, _pOutError))
        {
          return false;
        }

        if (const auto itParent = itTransform->find("parent");
            itParent != itTransform->end() && !itParent->is_null())
        {
          if (!ReadUInt32Value(*itParent, "parent", oParsed.m_uParentId, _pOutError))
          {
            return false;
          }
          oParsed.m_bHasParent = true;
        }
      }

      // MeshRenderer
      if (const auto itMesh = itComponents->find("MeshRenderer");
          itMesh != itComponents->end() && !itMesh->is_null())
      {
        if (!itMesh->is_object())
        {
          SetError(_pOutError, "Component 'MeshRenderer' must be an object.");
          return false;
        }

        oParsed.m_bHasMeshRenderer = true;
        if (!ReadOptionalPathString(*itMesh, "meshPath", oParsed.m_sMeshPath, _pOutError) ||
            !ReadOptionalUInt64(*itMesh, "meshAssetId", oParsed.m_uMeshAssetId, _pOutError) ||
            !ReadOptionalUInt32(*itMesh, "meshHandleRaw", oParsed.m_uMeshHandleRaw, _pOutError) ||
            !ReadOptionalPathString(*itMesh, "materialPath", oParsed.m_sMaterialPath, _pOutError) ||
            !ReadOptionalUInt64(*itMesh, "materialAssetId", oParsed.m_uMaterialAssetId, _pOutError) ||
            !ReadOptionalUInt32(*itMesh, "materialHandleRaw", oParsed.m_uMaterialHandleRaw, _pOutError) ||
            !ReadOptionalUInt32(*itMesh, "layerMask", oParsed.m_oMeshRenderer.m_uLayerMask, _pOutError) ||
            !ReadOptionalBool(*itMesh, "visible", oParsed.m_oMeshRenderer.m_bVisible, _pOutError) ||
            !ReadOptionalBool(*itMesh, "castShadows", oParsed.m_oMeshRenderer.m_bCastShadows, _pOutError) ||
            !ReadOptionalBool(*itMesh, "receiveShadows", oParsed.m_oMeshRenderer.m_bReceiveShadows, _pOutError))
        {
          return false;
        }

        if (!oParsed.m_sMeshPath.empty())
        {
          if (oParsed.m_uMeshAssetId == kInvalidAssetId)
          {
            oParsed.m_uMeshAssetId = assets::HashNormalizedAssetPath(oParsed.m_sMeshPath);
          }
          if (oParsed.m_uMeshAssetId != kInvalidAssetId)
          {
            dctResolvedPaths[oParsed.m_uMeshAssetId] = oParsed.m_sMeshPath;
          }
        }

        if (!oParsed.m_sMaterialPath.empty())
        {
          if (oParsed.m_uMaterialAssetId == kInvalidAssetId)
          {
            oParsed.m_uMaterialAssetId = assets::HashNormalizedAssetPath(oParsed.m_sMaterialPath);
          }
          if (oParsed.m_uMaterialAssetId != kInvalidAssetId)
          {
            dctResolvedPaths[oParsed.m_uMaterialAssetId] = oParsed.m_sMaterialPath;
          }
        }
      }

      // ParticleEmitter
      if (const auto itEmitter = itComponents->find("ParticleEmitter");
          itEmitter != itComponents->end() && !itEmitter->is_null())
      {
        if (!itEmitter->is_object())
        {
          SetError(_pOutError, "Component 'ParticleEmitter' must be an object.");
          return false;
        }

        oParsed.m_bHasParticleEmitter = true;
        uint32_t uEffectHandleRaw = 0u;
        uint32_t uRuntimeHandleRaw = 0u;
        if (!ReadOptionalPathString(*itEmitter, "psyPath", oParsed.m_sPsyPath, _pOutError) ||
            !ReadOptionalUInt64(*itEmitter, "psyAssetId", oParsed.m_oParticleEmitter.m_uPsyAssetId, _pOutError) ||
            !ReadOptionalUInt32(*itEmitter, "effectAssetHandleRaw", uEffectHandleRaw, _pOutError) ||
            !ReadOptionalUInt32(*itEmitter, "runtimeEmitterHandleRaw", uRuntimeHandleRaw, _pOutError) ||
            !ReadOptionalFloat(*itEmitter, "emissionRateScale", oParsed.m_oParticleEmitter.m_fEmissionRateScale, _pOutError) ||
            !ReadOptionalBool(*itEmitter, "playing", oParsed.m_oParticleEmitter.m_bPlaying, _pOutError) ||
            !ReadOptionalBool(*itEmitter, "looping", oParsed.m_oParticleEmitter.m_bLooping, _pOutError))
        {
          return false;
        }

        if (!oParsed.m_sPsyPath.empty())
        {
          if (oParsed.m_oParticleEmitter.m_uPsyAssetId == kInvalidAssetId)
          {
            oParsed.m_oParticleEmitter.m_uPsyAssetId =
                assets::HashNormalizedAssetPath(oParsed.m_sPsyPath);
          }
          if (oParsed.m_oParticleEmitter.m_uPsyAssetId != kInvalidAssetId)
          {
            dctResolvedPaths[oParsed.m_oParticleEmitter.m_uPsyAssetId] = oParsed.m_sPsyPath;
          }
        }

        oParsed.m_oParticleEmitter.m_hEffectAsset = ParticleEffectHandle::FromRaw(uEffectHandleRaw);
        oParsed.m_oParticleEmitter.m_hRuntimeEmitter = _oOptions.m_bPreserveRuntimeHandles
            ? ParticleEmitterHandle::FromRaw(uRuntimeHandleRaw)
            : ParticleEmitterHandle::Invalid();
      }

      // AudioSource
      if (const auto itAudio = itComponents->find("AudioSource");
          itAudio != itComponents->end() && !itAudio->is_null())
      {
        if (!itAudio->is_object())
        {
          SetError(_pOutError, "Component 'AudioSource' must be an object.");
          return false;
        }

        oParsed.m_bHasAudioSource = true;
        uint32_t uClipHandleRaw = 0u;
        uint32_t uRuntimeSourceRaw = 0u;
        if (!ReadOptionalPathString(*itAudio, "clipPath", oParsed.m_sClipPath, _pOutError) ||
            !ReadOptionalUInt64(*itAudio, "clipAssetId", oParsed.m_oAudioSource.m_uClipAssetId, _pOutError) ||
            !ReadOptionalUInt32(*itAudio, "clipHandleRaw", uClipHandleRaw, _pOutError) ||
            !ReadOptionalUInt32(*itAudio, "runtimeSourceHandleRaw", uRuntimeSourceRaw, _pOutError) ||
            !ReadOptionalFloat(*itAudio, "volume", oParsed.m_oAudioSource.m_fVolume, _pOutError) ||
            !ReadOptionalFloat(*itAudio, "pitch", oParsed.m_oAudioSource.m_fPitch, _pOutError) ||
            !ReadOptionalFloat(*itAudio, "minDistance", oParsed.m_oAudioSource.m_fMinDistance, _pOutError) ||
            !ReadOptionalFloat(*itAudio, "maxDistance", oParsed.m_oAudioSource.m_fMaxDistance, _pOutError) ||
            !ReadOptionalBool(*itAudio, "looping", oParsed.m_oAudioSource.m_bLooping, _pOutError) ||
            !ReadOptionalBool(*itAudio, "spatialized", oParsed.m_oAudioSource.m_bSpatialized, _pOutError) ||
            !ReadOptionalBool(*itAudio, "playOnAwake", oParsed.m_oAudioSource.m_bPlayOnAwake, _pOutError))
        {
          return false;
        }

        if (!oParsed.m_sClipPath.empty())
        {
          if (oParsed.m_oAudioSource.m_uClipAssetId == kInvalidAssetId)
          {
            oParsed.m_oAudioSource.m_uClipAssetId =
                assets::HashNormalizedAssetPath(oParsed.m_sClipPath);
          }
          if (oParsed.m_oAudioSource.m_uClipAssetId != kInvalidAssetId)
          {
            dctResolvedPaths[oParsed.m_oAudioSource.m_uClipAssetId] = oParsed.m_sClipPath;
          }
        }

        oParsed.m_oAudioSource.m_hClip = AudioClipHandle::FromRaw(uClipHandleRaw);
        oParsed.m_oAudioSource.m_hRuntimeSource = _oOptions.m_bPreserveRuntimeHandles
            ? AudioSourceHandle::FromRaw(uRuntimeSourceRaw)
            : AudioSourceHandle::Invalid();
      }

      // AudioListener
      if (const auto itListener = itComponents->find("AudioListener");
          itListener != itComponents->end() && !itListener->is_null())
      {
        if (!itListener->is_object())
        {
          SetError(_pOutError, "Component 'AudioListener' must be an object.");
          return false;
        }

        oParsed.m_bHasAudioListener = true;
        if (!ReadOptionalFloat(*itListener, "masterVolume", oParsed.m_oAudioListener.m_fMasterVolume, _pOutError) ||
            !ReadOptionalBool(*itListener, "active", oParsed.m_oAudioListener.m_bActive, _pOutError))
        {
          return false;
        }
      }

      // Light
      if (const auto itLight = itComponents->find("Light");
          itLight != itComponents->end() && !itLight->is_null())
      {
        if (!itLight->is_object())
        {
          SetError(_pOutError, "Component 'Light' must be an object.");
          return false;
        }

        oParsed.m_bHasLight = true;
        if (const auto itType = itLight->find("type"); itType != itLight->end() && !itType->is_null())
        {
          if (!itType->is_string())
          {
            SetError(_pOutError, "Field 'Light.type' must be a string.");
            return false;
          }
          const std::string& sType = itType->get_ref<const std::string&>();
          if (sType == "directional")
          {
            oParsed.m_oLight.m_eType = ELightType::Directional;
          }
          else if (sType == "point")
          {
            oParsed.m_oLight.m_eType = ELightType::Point;
          }
          else
          {
            SetError(_pOutError, "Field 'Light.type' must be 'directional' or 'point'.");
            return false;
          }
        }

        if (!ReadOptionalVec3(*itLight, "color", oParsed.m_oLight.m_v3Color, _pOutError) ||
            !ReadOptionalFloat(*itLight, "intensity", oParsed.m_oLight.m_fIntensity, _pOutError) ||
            !ReadOptionalFloat(*itLight, "range", oParsed.m_oLight.m_fRange, _pOutError) ||
            !ReadOptionalBool(*itLight, "enabled", oParsed.m_oLight.m_bEnabled, _pOutError) ||
            !ReadOptionalBool(*itLight, "castShadows", oParsed.m_oLight.m_bCastShadows, _pOutError))
        {
          return false;
        }
      }
    }

    vctParsedEntities.push_back(std::move(oParsed));
  }

  // Phase 2: Validate parent references and detect hierarchy cycles atomically.
  for (uint32_t uIndex = 0u; uIndex < static_cast<uint32_t>(vctParsedEntities.size()); ++uIndex)
  {
    SParsedEntity& rEntity = vctParsedEntities[uIndex];
    if (!rEntity.m_bHasTransform || !rEntity.m_bHasParent)
    {
      continue;
    }

    const auto itParent = dctIdToIndex.find(rEntity.m_uParentId);
    if (itParent == dctIdToIndex.end())
    {
      SetError(_pOutError, "Transform 'parent' references a non-existent entity id.");
      return false;
    }

    const uint32_t uParentIdx = itParent->second;
    if (uParentIdx == uIndex)
    {
      SetError(_pOutError, "Transform 'parent' cannot reference itself.");
      return false;
    }

    if (!vctParsedEntities[uParentIdx].m_bHasTransform)
    {
      SetError(_pOutError, "Transform 'parent' references an entity without a Transform component.");
      return false;
    }

    rEntity.m_uParentIndex = uParentIdx;
  }

  // Cycle check (0 = unvisited, 1 = visiting, 2 = visited).
  std::vector<uint8_t> vctVisitState(vctParsedEntities.size(), 0u);
  for (uint32_t uStart = 0u; uStart < static_cast<uint32_t>(vctParsedEntities.size()); ++uStart)
  {
    if (vctVisitState[uStart] != 0u)
    {
      continue;
    }

    uint32_t uCursor = uStart;
    while (uCursor != 0xFFFFFFFFu && vctVisitState[uCursor] == 0u)
    {
      vctVisitState[uCursor] = 1u;
      uCursor = vctParsedEntities[uCursor].m_uParentIndex;
    }

    if (uCursor != 0xFFFFFFFFu && vctVisitState[uCursor] == 1u)
    {
      SetError(_pOutError, "Transform hierarchy contains a parent-child cycle.");
      return false;
    }

    uCursor = uStart;
    while (uCursor != 0xFFFFFFFFu && vctVisitState[uCursor] == 1u)
    {
      vctVisitState[uCursor] = 2u;
      uCursor = vctParsedEntities[uCursor].m_uParentIndex;
    }
  }

  // Phase 3: Resolve or load MeshRenderer assets before mutating _rRegistry.
  for (SParsedEntity& rEntity : vctParsedEntities)
  {
    if (!rEntity.m_bHasMeshRenderer)
    {
      continue;
    }

    if (!ResolveOrLoadAssetHandle<assets::MeshAsset>(
            _oOptions.m_pAssetManager,
            _oOptions.m_bLoadReferencedAssets,
            _oOptions.m_bFailOnMissingAssets,
            rEntity.m_sMeshPath,
            rEntity.m_uMeshAssetId,
            rEntity.m_uMeshHandleRaw,
            "mesh",
            rEntity.m_oMeshRenderer.m_hMesh,
            _pOutError))
    {
      return false;
    }

    if (!ResolveOrLoadAssetHandle<assets::MaterialAsset>(
            _oOptions.m_pAssetManager,
            _oOptions.m_bLoadReferencedAssets,
            _oOptions.m_bFailOnMissingAssets,
            rEntity.m_sMaterialPath,
            rEntity.m_uMaterialAssetId,
            rEntity.m_uMaterialHandleRaw,
            "material",
            rEntity.m_oMeshRenderer.m_hMaterial,
            _pOutError))
    {
      return false;
    }
  }

  // Phase 4: Commit validated scene into _rRegistry.
  if (_oOptions.m_bClearRegistryBeforeLoad)
  {
    _rRegistry.Clear();
  }

  RegisterSceneComponents(_rRegistry);
  editor::RegisterEditorComponents(_rRegistry);

  std::vector<ecs::Entity> vctCreatedEntities;
  vctCreatedEntities.reserve(vctParsedEntities.size());

  for (const SParsedEntity& rEntity : vctParsedEntities)
  {
    const ecs::Entity hEntity = _rRegistry.CreateEntity();
    if (!hEntity.IsValid())
    {
      SetError(_pOutError, "Failed to allocate ECS entity during scene deserialization.");
      return false;
    }

    vctCreatedEntities.push_back(hEntity);

    if (rEntity.m_bHasName)
    {
      editor::SEntityName oName{};
      oName.SetName(rEntity.m_sName.c_str());
      _rRegistry.Emplace<editor::SEntityName>(hEntity, oName);
    }

    if (rEntity.m_bHasTransform)
    {
      Transform& rTransform = _rRegistry.Emplace<Transform>(hEntity);
      CTransformHierarchy::SetLocalTRS(
          rTransform,
          rEntity.m_v3LocalPosition,
          rEntity.m_qLocalRotation,
          rEntity.m_v3LocalScale);
    }

    if (rEntity.m_bHasMeshRenderer)
    {
      _rRegistry.Emplace<MeshRenderer>(hEntity, rEntity.m_oMeshRenderer);
    }

    if (rEntity.m_bHasParticleEmitter)
    {
      _rRegistry.Emplace<ParticleEmitter>(hEntity, rEntity.m_oParticleEmitter);
    }

    if (rEntity.m_bHasAudioSource)
    {
      _rRegistry.Emplace<AudioSource>(hEntity, rEntity.m_oAudioSource);
    }

    if (rEntity.m_bHasAudioListener)
    {
      _rRegistry.Emplace<AudioListener>(hEntity, rEntity.m_oAudioListener);
    }

    if (rEntity.m_bHasLight)
    {
      _rRegistry.Emplace<Light>(hEntity, rEntity.m_oLight);
    }
  }

  // Reconstruct Transform parent-child hierarchy.
  for (uint32_t uIndex = 0u; uIndex < static_cast<uint32_t>(vctParsedEntities.size()); ++uIndex)
  {
    const SParsedEntity& rEntity = vctParsedEntities[uIndex];
    if (!rEntity.m_bHasTransform || !rEntity.m_bHasParent)
    {
      continue;
    }

    const ecs::Entity hChild = vctCreatedEntities[uIndex];
    const ecs::Entity hParent = vctCreatedEntities[rEntity.m_uParentIndex];
    if (!CTransformHierarchy::SetParent(_rRegistry, hChild, hParent, false))
    {
      SetError(_pOutError, "Failed to reconstruct Transform parent-child hierarchy.");
      return false;
    }
  }

  if (_oOptions.m_bUpdateWorldTransforms)
  {
    CTransformHierarchy oHierarchy;
    oHierarchy.UpdateWorldTransforms(_rRegistry);
  }

  if (_pOutResult != nullptr)
  {
    _pOutResult->m_sSceneName = std::move(sSceneName);
    _pOutResult->m_uSchemaVersion = uSchemaVersion;
    _pOutResult->m_uEntityCount = static_cast<uint32_t>(vctCreatedEntities.size());
    _pOutResult->m_vctCreatedEntities = std::move(vctCreatedEntities);
    _pOutResult->m_dctResolvedAssetPaths = std::move(dctResolvedPaths);
  }

  ClearError(_pOutError);
  return true;
}

bool CSceneSerializer::LoadFromFile(
    std::string_view _sFilePath,
    ecs::CRegistry& _rRegistry,
    const SSceneDeserializeOptions& _oOptions,
    SSceneDeserializeResult* _pOutResult,
    std::string* _pOutError)
{
  if (_pOutResult != nullptr)
  {
    _pOutResult->Reset();
  }

  if (_sFilePath.empty())
  {
    SetError(_pOutError, "Scene input file path is empty.");
    return false;
  }

  const std::string sPath(_sFilePath);
  std::ifstream oFile(sPath, std::ios::binary);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open scene file: " + sPath);
    return false;
  }

  std::ostringstream oStream;
  oStream << oFile.rdbuf();
  if (oFile.bad())
  {
    SetError(_pOutError, "Failed while reading scene file: " + sPath);
    return false;
  }

  return DeserializeFromJsonString(oStream.str(), _rRegistry, _oOptions, _pOutResult, _pOutError);
}

} // namespace scene
