#include "scene/PrefabAsset.h"

#include "assets/AnimationClip.h"
#include "assets/AssetManager.h"
#include "assets/MaterialAsset.h"
#include "assets/MeshAsset.h"
#include "assets/SkeletonAsset.h"
#include "audio/AudioTypes.h"
#include "editor/EditorContext.h"
#include "physics/ConvexHull.h"
#include "physics/PhysicsWorld.h"
#include "psy/ParticleSystemAsset.h"
#include "scene/SceneComponents.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace scene
{

namespace
{

using Json = nlohmann::json;

void SetError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_svMessage.data(), _svMessage.size());
  }
}

void ClearError(std::string* _pOutError)
{
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
}

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _rv3Value) noexcept
{
  return std::isfinite(_rv3Value.m_fX) &&
         std::isfinite(_rv3Value.m_fY) &&
         std::isfinite(_rv3Value.m_fZ);
}

[[nodiscard]] bool IsFiniteQuat(const core::math::Quat& _rqValue) noexcept
{
  return std::isfinite(_rqValue.m_fX) &&
         std::isfinite(_rqValue.m_fY) &&
         std::isfinite(_rqValue.m_fZ) &&
         std::isfinite(_rqValue.m_fW);
}

void CopyFixedName(char (&_acDst)[kMaxPrefabNodeNameLength], std::string_view _svSrc) noexcept
{
  std::memset(_acDst, 0, kMaxPrefabNodeNameLength);
  if (_svSrc.empty())
  {
    return;
  }

  const size_t uCopyLen = (_svSrc.size() < (kMaxPrefabNodeNameLength - 1u))
                              ? _svSrc.size()
                              : (kMaxPrefabNodeNameLength - 1u);
  std::memcpy(_acDst, _svSrc.data(), uCopyLen);
  _acDst[uCopyLen] = '\0';
}

[[nodiscard]] bool IsBuiltInComponentType(ecs::ComponentTypeId _uTypeId) noexcept
{
  return _uTypeId == ecs::ComponentType<editor::SEntityName>::Id() ||
         _uTypeId == ecs::ComponentType<Transform>::Id() ||
         _uTypeId == ecs::ComponentType<MeshRenderer>::Id() ||
         _uTypeId == ecs::ComponentType<SkinnedMeshRenderer>::Id() ||
         _uTypeId == ecs::ComponentType<Light>::Id() ||
         _uTypeId == ecs::ComponentType<RigidBody>::Id() ||
         _uTypeId == ecs::ComponentType<ParticleEmitter>::Id() ||
         _uTypeId == ecs::ComponentType<psy::ParticleSystemComponent>::Id() ||
         _uTypeId == ecs::ComponentType<AudioSource>::Id() ||
         _uTypeId == ecs::ComponentType<AudioListener>::Id();
}

template <typename TAsset, typename THandle>
[[nodiscard]] bool ResolveOrLoadAssetHandle(
    assets::CAssetManager& _rAssetManager,
    bool _bLoadMissing,
    bool _bFailOnMissing,
    std::string_view _svVirtualPath,
    AssetId _uAssetId,
    const char* _szAssetKind,
    THandle& _rInOutHandle,
    std::string* _pOutError)
{
  if (_rInOutHandle.IsValid() && _rAssetManager.IsLoaded(_rInOutHandle))
  {
    return true;
  }

  if (!_svVirtualPath.empty())
  {
    THandle hFound = _rAssetManager.FindHandle<TAsset>(_svVirtualPath);
    if (!hFound.IsValid() && _bLoadMissing)
    {
      assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::Success;
      hFound = _rAssetManager.Load<TAsset>(_svVirtualPath, &eStatus);
    }

    if (hFound.IsValid())
    {
      _rInOutHandle = hFound;
      return true;
    }

    if (_bFailOnMissing)
    {
      SetError(
          _pOutError,
          std::string("Failed to resolve or load ") + _szAssetKind + " asset: '" +
              std::string(_svVirtualPath) + "'.");
      return false;
    }
    return true;
  }

  if (_uAssetId != kInvalidAssetId)
  {
    const THandle hFound = _rAssetManager.FindHandle<TAsset>(_uAssetId);
    if (hFound.IsValid())
    {
      _rInOutHandle = hFound;
      return true;
    }

    if (_bFailOnMissing)
    {
      SetError(
          _pOutError,
          std::string("Failed to resolve ") + _szAssetKind + " asset by AssetId.");
      return false;
    }
  }

  return true;
}

template <typename TAsset, typename THandle>
void ResolveHandleOnSpawn(
    assets::CAssetManager* _pAssetManager,
    std::string_view _svVirtualPath,
    AssetId _uAssetId,
    THandle& _rInOutHandle)
{
  if (_pAssetManager == nullptr)
  {
    return;
  }

  if (_rInOutHandle.IsValid() && _pAssetManager->IsLoaded(_rInOutHandle))
  {
    return;
  }

  if (!_svVirtualPath.empty())
  {
    THandle hFound = _pAssetManager->FindHandle<TAsset>(_svVirtualPath);
    if (!hFound.IsValid())
    {
      assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::Success;
      hFound = _pAssetManager->Load<TAsset>(_svVirtualPath, &eStatus);
    }
    if (hFound.IsValid())
    {
      _rInOutHandle = hFound;
      return;
    }
  }

  if (_uAssetId != kInvalidAssetId)
  {
    const THandle hFound = _pAssetManager->FindHandle<TAsset>(_uAssetId);
    if (hFound.IsValid())
    {
      _rInOutHandle = hFound;
    }
  }
}

[[nodiscard]] core::math::Quat ExtractWorldRotationFromTransform(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity) noexcept
{
  core::math::Quat qWorld = core::math::Quat::Identity();
  ecs::Entity hCursor = _hEntity;
  uint32_t uDepthGuard = 0u;

  while (hCursor.IsValid() && uDepthGuard < CTransformHierarchy::kDefaultMaxDepth)
  {
    const Transform* pTransform = _rRegistry.TryGet<Transform>(hCursor);
    if (pTransform == nullptr)
    {
      break;
    }

    qWorld = core::math::Normalize(pTransform->m_qLocalRotation * qWorld);
    hCursor = pTransform->m_hParent;
    ++uDepthGuard;
  }

  return qWorld;
}

[[nodiscard]] PhysicsBodyHandle CreatePhysicsBodyForNode(
    const SPrefabNode& _roNode,
    ecs::Entity _hEntity,
    const ecs::CRegistry& _rRegistry,
    physics::CPhysicsWorld& _rPhysicsWorld)
{
  physics::SPhysicsBodyDesc oDesc = _roNode.m_oPhysicsBodyDesc;
  oDesc.m_hEntity = _hEntity;

  if (const Transform* pTransform = _rRegistry.TryGet<Transform>(_hEntity))
  {
    oDesc.m_v3Position = pTransform->WorldPosition();
    oDesc.m_qRotation = ExtractWorldRotationFromTransform(_rRegistry, _hEntity);
  }
  else
  {
    oDesc.m_v3Position = _roNode.m_v3LocalPosition;
    oDesc.m_qRotation = _roNode.m_qLocalRotation;
  }

  if (oDesc.m_oShape.m_eType == physics::EBodyShapeType::ConvexHull &&
      !_roNode.m_vctConvexHullVertices.empty())
  {
    const physics::SConvexHull oHull = physics::SConvexHull::FromPoints(
        _roNode.m_vctConvexHullVertices.data(),
        static_cast<uint32_t>(_roNode.m_vctConvexHullVertices.size()));
    if (oHull.IsValid())
    {
      const uint16_t uHullIndex = _rPhysicsWorld.RegisterConvexHull(oHull);
      if (uHullIndex != physics::kInvalidConvexHullIndex)
      {
        oDesc.m_oShape.m_uConvexHullIndex = uHullIndex;
      }
    }
  }

  return _rPhysicsWorld.CreateBody(oDesc);
}

void ApplyCustomComponentRemaps(
    ecs::CRegistry& _rRegistry,
    const std::vector<SPrefabNode>& _rvctNodes,
    const std::vector<ecs::Entity>& _rvctSpawnedEntities) noexcept
{
  const auto& rvctDescriptors = _rRegistry.GetRegisteredComponents();
  if (rvctDescriptors.empty())
  {
    return;
  }

  for (size_t uNodeIdx = 0u; uNodeIdx < _rvctNodes.size(); ++uNodeIdx)
  {
    const SPrefabNode& roNode = _rvctNodes[uNodeIdx];
    if (roNode.m_vctCustomComponents.empty())
    {
      continue;
    }

    const ecs::Entity hEntity = _rvctSpawnedEntities[uNodeIdx];
    for (const SPrefabCustomComponentBlob& roBlob : roNode.m_vctCustomComponents)
    {
      if (roBlob.m_sComponentName.empty() || roBlob.m_vctRawBytes.empty())
      {
        continue;
      }

      const ecs::ComponentDescriptor* pDesc = nullptr;
      for (const ecs::ComponentDescriptor& roCandidate : rvctDescriptors)
      {
        if (roCandidate.m_szName != nullptr &&
            roBlob.m_sComponentName == roCandidate.m_szName)
        {
          pDesc = &roCandidate;
          break;
        }
      }

      if (pDesc == nullptr || !pDesc->m_bIsTriviallyCopyable ||
          pDesc->m_uSize != static_cast<uint32_t>(roBlob.m_vctRawBytes.size()))
      {
        continue;
      }

      void* pRawComp = _rRegistry.TryGetRawById(hEntity, pDesc->m_uTypeId);
      if (pRawComp == nullptr)
      {
        continue;
      }

      std::memcpy(pRawComp, roBlob.m_vctRawBytes.data(), roBlob.m_vctRawBytes.size());

      auto* pBytes = static_cast<uint8_t*>(pRawComp);
      for (const SPrefabEntityFieldRemap& roRemap : roBlob.m_vctEntityRemaps)
      {
        if (static_cast<size_t>(roRemap.m_uByteOffset) + sizeof(ecs::Entity) >
            roBlob.m_vctRawBytes.size())
        {
          continue;
        }

        ecs::Entity hTarget = ecs::Entity::Invalid();
        if (roRemap.m_iTargetNodeIndex >= 0 &&
            static_cast<size_t>(roRemap.m_iTargetNodeIndex) < _rvctSpawnedEntities.size())
        {
          hTarget = _rvctSpawnedEntities[static_cast<size_t>(roRemap.m_iTargetNodeIndex)];
        }

        std::memcpy(pBytes + roRemap.m_uByteOffset, &hTarget, sizeof(ecs::Entity));
      }
    }
  }
}

// --- JSON serialization helpers (exception-free) ---

[[nodiscard]] bool ReadFiniteFloat(
    const Json& _roValue,
    std::string_view _svFieldName,
    float& _rfOutFloat,
    std::string* _pOutError)
{
  if (!_roValue.is_number())
  {
    SetError(_pOutError, std::string("Field '") + std::string(_svFieldName) + "' must be a number.");
    return false;
  }

  const double dValue = _roValue.get<double>();
  if (!std::isfinite(dValue))
  {
    SetError(_pOutError, std::string("Field '") + std::string(_svFieldName) + "' must be finite.");
    return false;
  }

  const float fValue = static_cast<float>(dValue);
  if (!std::isfinite(fValue))
  {
    SetError(_pOutError, std::string("Field '") + std::string(_svFieldName) + "' overflows float.");
    return false;
  }

  _rfOutFloat = fValue;
  return true;
}

[[nodiscard]] bool ReadOptionalFloat(
    const Json& _roObject,
    const char* _szKey,
    float& _rfOutFloat,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end())
  {
    return true;
  }
  return ReadFiniteFloat(*it, _szKey, _rfOutFloat, _pOutError);
}

[[nodiscard]] bool ReadOptionalBool(
    const Json& _roObject,
    const char* _szKey,
    bool& _rbOutBool,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end())
  {
    return true;
  }
  if (!it->is_boolean())
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' must be a boolean.");
    return false;
  }
  _rbOutBool = it->get<bool>();
  return true;
}

[[nodiscard]] bool ReadUInt64Value(
    const Json& _roValue,
    std::string_view _svFieldName,
    uint64_t& _ruOutValue,
    std::string* _pOutError)
{
  if (_roValue.is_number_unsigned())
  {
    _ruOutValue = _roValue.get<uint64_t>();
    return true;
  }
  if (_roValue.is_number_integer())
  {
    const int64_t iValue = _roValue.get<int64_t>();
    if (iValue < 0)
    {
      SetError(_pOutError, std::string("Field '") + std::string(_svFieldName) + "' must be >= 0.");
      return false;
    }
    _ruOutValue = static_cast<uint64_t>(iValue);
    return true;
  }
  SetError(_pOutError, std::string("Field '") + std::string(_svFieldName) + "' must be an unsigned integer.");
  return false;
}

[[nodiscard]] bool ReadUInt32Value(
    const Json& _roValue,
    std::string_view _svFieldName,
    uint32_t& _ruOutValue,
    std::string* _pOutError)
{
  uint64_t uWide = 0ull;
  if (!ReadUInt64Value(_roValue, _svFieldName, uWide, _pOutError))
  {
    return false;
  }
  if (uWide > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max()))
  {
    SetError(_pOutError, std::string("Field '") + std::string(_svFieldName) + "' exceeds uint32 range.");
    return false;
  }
  _ruOutValue = static_cast<uint32_t>(uWide);
  return true;
}

[[nodiscard]] bool ReadOptionalUInt32(
    const Json& _roObject,
    const char* _szKey,
    uint32_t& _ruOutValue,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end())
  {
    return true;
  }
  return ReadUInt32Value(*it, _szKey, _ruOutValue, _pOutError);
}

[[nodiscard]] bool ReadOptionalUInt64(
    const Json& _roObject,
    const char* _szKey,
    uint64_t& _ruOutValue,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end())
  {
    return true;
  }
  return ReadUInt64Value(*it, _szKey, _ruOutValue, _pOutError);
}

[[nodiscard]] bool ReadOptionalInt32(
    const Json& _roObject,
    const char* _szKey,
    int32_t& _riOutValue,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end() || it->is_null())
  {
    return true;
  }
  if (!it->is_number_integer())
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' must be an integer.");
    return false;
  }
  const int64_t iWide = it->get<int64_t>();
  if (iWide < static_cast<int64_t>(std::numeric_limits<int32_t>::min()) ||
      iWide > static_cast<int64_t>(std::numeric_limits<int32_t>::max()))
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' exceeds int32 range.");
    return false;
  }
  _riOutValue = static_cast<int32_t>(iWide);
  return true;
}

[[nodiscard]] bool ReadOptionalPathString(
    const Json& _roObject,
    const char* _szKey,
    std::string& _rsOutPath,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end() || it->is_null())
  {
    _rsOutPath.clear();
    return true;
  }
  if (!it->is_string())
  {
    SetError(_pOutError, std::string("Field '") + _szKey + "' must be a string or null.");
    return false;
  }
  const std::string& rsRaw = it->get_ref<const std::string&>();
  _rsOutPath = rsRaw.empty() ? std::string{} : assets::NormalizeAssetPath(rsRaw);
  return true;
}

[[nodiscard]] bool ReadVec3Value(
    const Json& _roValue,
    std::string_view _svFieldName,
    core::math::Vec3& _rv3Out,
    std::string* _pOutError)
{
  if (!_roValue.is_array() || _roValue.size() != 3u)
  {
    SetError(_pOutError, std::string("Field '") + std::string(_svFieldName) + "' must be an array of 3 numbers.");
    return false;
  }

  float fX = 0.0f;
  float fY = 0.0f;
  float fZ = 0.0f;
  if (!ReadFiniteFloat(_roValue[0u], _svFieldName, fX, _pOutError) ||
      !ReadFiniteFloat(_roValue[1u], _svFieldName, fY, _pOutError) ||
      !ReadFiniteFloat(_roValue[2u], _svFieldName, fZ, _pOutError))
  {
    return false;
  }
  _rv3Out = core::math::Vec3(fX, fY, fZ);
  return true;
}

[[nodiscard]] bool ReadOptionalVec3(
    const Json& _roObject,
    const char* _szKey,
    core::math::Vec3& _rv3Out,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end())
  {
    return true;
  }
  return ReadVec3Value(*it, _szKey, _rv3Out, _pOutError);
}

[[nodiscard]] bool ReadOptionalQuat(
    const Json& _roObject,
    const char* _szKey,
    core::math::Quat& _rqOut,
    std::string* _pOutError)
{
  const auto it = _roObject.find(_szKey);
  if (it == _roObject.end())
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
  _rqOut = core::math::Quat(fX, fY, fZ, fW);
  return true;
}

[[nodiscard]] Json Vec3ToJson(const core::math::Vec3& _rv3)
{
  return Json::array({_rv3.m_fX, _rv3.m_fY, _rv3.m_fZ});
}

[[nodiscard]] Json QuatToJson(const core::math::Quat& _rq)
{
  return Json::array({_rq.m_fX, _rq.m_fY, _rq.m_fZ, _rq.m_fW});
}

[[nodiscard]] const char* BodyTypeToString(physics::EBodyType _eType) noexcept
{
  switch (_eType)
  {
    case physics::EBodyType::Static:    return "static";
    case physics::EBodyType::Kinematic: return "kinematic";
    case physics::EBodyType::Dynamic:   return "dynamic";
  }
  return "dynamic";
}

[[nodiscard]] bool TryParseBodyType(std::string_view _svText, physics::EBodyType& _reOut) noexcept
{
  if (_svText == "static")
  {
    _reOut = physics::EBodyType::Static;
    return true;
  }
  if (_svText == "kinematic")
  {
    _reOut = physics::EBodyType::Kinematic;
    return true;
  }
  if (_svText == "dynamic")
  {
    _reOut = physics::EBodyType::Dynamic;
    return true;
  }
  return false;
}

[[nodiscard]] const char* ShapeTypeToString(physics::EBodyShapeType _eType) noexcept
{
  switch (_eType)
  {
    case physics::EBodyShapeType::Sphere:     return "sphere";
    case physics::EBodyShapeType::Box:        return "box";
    case physics::EBodyShapeType::Capsule:    return "capsule";
    case physics::EBodyShapeType::ConvexHull: return "convexHull";
  }
  return "sphere";
}

[[nodiscard]] bool TryParseShapeType(std::string_view _svText, physics::EBodyShapeType& _reOut) noexcept
{
  if (_svText == "sphere")
  {
    _reOut = physics::EBodyShapeType::Sphere;
    return true;
  }
  if (_svText == "box")
  {
    _reOut = physics::EBodyShapeType::Box;
    return true;
  }
  if (_svText == "capsule")
  {
    _reOut = physics::EBodyShapeType::Capsule;
    return true;
  }
  if (_svText == "convexHull")
  {
    _reOut = physics::EBodyShapeType::ConvexHull;
    return true;
  }
  return false;
}

} // namespace

// =============================================================================
// CPrefabAsset
// =============================================================================

void CPrefabAsset::Clear() noexcept
{
  m_uSchemaVersion = kPrefabSchemaVersion;
  m_sPrefabName.clear();
  m_vctNodes.clear();
}

bool CPrefabAsset::Validate(std::string* _pOutError) const
{
  if (m_uSchemaVersion != kPrefabSchemaVersion)
  {
    SetError(_pOutError, "Unsupported prefab schema version.");
    return false;
  }

  if (m_vctNodes.empty())
  {
    SetError(_pOutError, "Prefab contains no nodes.");
    return false;
  }

  const int32_t iNodeCount = static_cast<int32_t>(m_vctNodes.size());
  for (int32_t iIdx = 0; iIdx < iNodeCount; ++iIdx)
  {
    const SPrefabNode& roNode = m_vctNodes[static_cast<size_t>(iIdx)];

    if (iIdx == 0 && roNode.m_iParentNodeIndex != kInvalidPrefabNodeIndex)
    {
      SetError(_pOutError, "Prefab root node (index 0) must have parentNodeIndex == -1.");
      return false;
    }

    if (roNode.m_iParentNodeIndex != kInvalidPrefabNodeIndex)
    {
      if (roNode.m_iParentNodeIndex < 0 || roNode.m_iParentNodeIndex >= iIdx)
      {
        SetError(
            _pOutError,
            "Prefab nodes must be topologically sorted (parentNodeIndex < nodeIndex).");
        return false;
      }
    }

    if (!IsFiniteVec3(roNode.m_v3LocalPosition) ||
        !IsFiniteQuat(roNode.m_qLocalRotation) ||
        !IsFiniteVec3(roNode.m_v3LocalScale))
    {
      SetError(_pOutError, "Prefab node contains non-finite Transform TRS values.");
      return false;
    }

    if (roNode.HasComponent(EPrefabComponentMask::Light))
    {
      if (!IsFiniteVec3(roNode.m_oLight.m_v3Color) ||
          !std::isfinite(roNode.m_oLight.m_fIntensity) ||
          !std::isfinite(roNode.m_oLight.m_fRange))
      {
        SetError(_pOutError, "Prefab node contains non-finite Light fields.");
        return false;
      }
    }

    if (roNode.HasComponent(EPrefabComponentMask::RigidBody))
    {
      if (!std::isfinite(roNode.m_oPhysicsBodyDesc.m_fMass) ||
          !std::isfinite(roNode.m_oPhysicsBodyDesc.m_fGravityScale) ||
          !roNode.m_oPhysicsBodyDesc.m_oMaterial.IsValid())
      {
        SetError(_pOutError, "Prefab node contains invalid RigidBody physics descriptor.");
        return false;
      }
    }

    if (roNode.HasComponent(EPrefabComponentMask::ParticleEmitter))
    {
      if (!std::isfinite(roNode.m_oParticleEmitter.m_fEmissionRateScale))
      {
        SetError(_pOutError, "Prefab node contains non-finite ParticleEmitter emissionRateScale.");
        return false;
      }
    }

    if (roNode.HasComponent(EPrefabComponentMask::PsyParticleSystem))
    {
      if (!std::isfinite(roNode.m_oPsyComponent.m_fTimeScale))
      {
        SetError(_pOutError, "Prefab node contains non-finite PsyParticleSystem timeScale.");
        return false;
      }
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioSource))
    {
      if (!std::isfinite(roNode.m_oAudioSource.m_fVolume) ||
          !std::isfinite(roNode.m_oAudioSource.m_fPitch) ||
          !std::isfinite(roNode.m_oAudioSource.m_fMinDistance) ||
          !std::isfinite(roNode.m_oAudioSource.m_fMaxDistance))
      {
        SetError(_pOutError, "Prefab node contains non-finite AudioSource fields.");
        return false;
      }
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioListener))
    {
      if (!std::isfinite(roNode.m_oAudioListener.m_fMasterVolume))
      {
        SetError(_pOutError, "Prefab node contains non-finite AudioListener masterVolume.");
        return false;
      }
    }

    for (const SPrefabCustomComponentBlob& roBlob : roNode.m_vctCustomComponents)
    {
      if (roBlob.m_sComponentName.empty())
      {
        SetError(_pOutError, "Prefab custom component blob has an empty component name.");
        return false;
      }

      for (const SPrefabEntityFieldRemap& roRemap : roBlob.m_vctEntityRemaps)
      {
        if (static_cast<size_t>(roRemap.m_uByteOffset) + sizeof(ecs::Entity) >
            roBlob.m_vctRawBytes.size())
        {
          SetError(_pOutError, "Prefab custom component entity remap byte offset is out of range.");
          return false;
        }
        if (roRemap.m_iTargetNodeIndex != kInvalidPrefabNodeIndex &&
            (roRemap.m_iTargetNodeIndex < 0 || roRemap.m_iTargetNodeIndex >= iNodeCount))
        {
          SetError(_pOutError, "Prefab custom component entity remap targetNodeIndex is out of range.");
          return false;
        }
      }
    }
  }

  ClearError(_pOutError);
  return true;
}

bool CPrefabAsset::ResolveAssetHandles(
    assets::CAssetManager& _rAssetManager,
    bool _bLoadMissing,
    bool _bFailOnMissing,
    std::string* _pOutError)
{
  for (SPrefabNode& rNode : m_vctNodes)
  {
    if (rNode.HasComponent(EPrefabComponentMask::MeshRenderer))
    {
      if (!ResolveOrLoadAssetHandle<assets::MeshAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sMeshPath,
              rNode.m_uMeshAssetId,
              "mesh",
              rNode.m_oMeshRenderer.m_hMesh,
              _pOutError))
      {
        return false;
      }

      if (!ResolveOrLoadAssetHandle<assets::MaterialAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sMaterialPath,
              rNode.m_uMaterialAssetId,
              "material",
              rNode.m_oMeshRenderer.m_hMaterial,
              _pOutError))
      {
        return false;
      }
    }

    if (rNode.HasComponent(EPrefabComponentMask::SkinnedMeshRenderer))
    {
      if (!ResolveOrLoadAssetHandle<assets::MeshAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sMeshPath,
              rNode.m_uMeshAssetId,
              "skinned mesh",
              rNode.m_oSkinnedMeshRenderer.m_hMesh,
              _pOutError))
      {
        return false;
      }

      if (!ResolveOrLoadAssetHandle<assets::MaterialAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sMaterialPath,
              rNode.m_uMaterialAssetId,
              "skinned material",
              rNode.m_oSkinnedMeshRenderer.m_hMaterial,
              _pOutError))
      {
        return false;
      }

      if (!ResolveOrLoadAssetHandle<assets::SkeletonAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sSkeletonPath,
              rNode.m_uSkeletonAssetId,
              "skeleton",
              rNode.m_oSkinnedMeshRenderer.m_hSkeleton,
              _pOutError))
      {
        return false;
      }

      if (!ResolveOrLoadAssetHandle<assets::AnimationClip>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sAnimationClipPath,
              rNode.m_uAnimationClipAssetId,
              "animation clip",
              rNode.m_oSkinnedMeshRenderer.m_hClip,
              _pOutError))
      {
        return false;
      }
    }

    if (rNode.HasComponent(EPrefabComponentMask::ParticleEmitter))
    {
      if (!ResolveOrLoadAssetHandle<psy::CParticleSystemAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sPsyPath,
              rNode.m_uPsyAssetId,
              "particle emitter psy",
              rNode.m_oParticleEmitter.m_hEffectAsset,
              _pOutError))
      {
        return false;
      }
    }

    if (rNode.HasComponent(EPrefabComponentMask::PsyParticleSystem))
    {
      if (!ResolveOrLoadAssetHandle<psy::CParticleSystemAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sPsyPath,
              rNode.m_uPsyAssetId,
              "psy particle system",
              rNode.m_oPsyComponent.m_hAsset,
              _pOutError))
      {
        return false;
      }
    }

    if (rNode.HasComponent(EPrefabComponentMask::AudioSource))
    {
      if (!ResolveOrLoadAssetHandle<audio::AudioClipAsset>(
              _rAssetManager,
              _bLoadMissing,
              _bFailOnMissing,
              rNode.m_sAudioClipPath,
              rNode.m_oAudioSource.m_uClipAssetId,
              "audio clip",
              rNode.m_oAudioSource.m_hClip,
              _pOutError))
      {
        return false;
      }
    }
  }

  ClearError(_pOutError);
  return true;
}

ecs::Entity CPrefabAsset::SpawnImmediate(
    ecs::CRegistry& _rRegistry,
    const SPrefabSpawnDesc& _roSpawnDesc,
    assets::CAssetManager* _pAssetManager,
    physics::CPhysicsWorld* _pPhysicsWorld,
    SPrefabSpawnResult* _pOutResult) const
{
  if (_pOutResult != nullptr)
  {
    _pOutResult->Reset();
  }

  if (!Validate(nullptr))
  {
    return ecs::Entity::Invalid();
  }

  const size_t uNodeCount = m_vctNodes.size();
  std::vector<ecs::Entity> vctSpawned;
  vctSpawned.reserve(uNodeCount);

  bool bHasAnyRigidBody = false;

  // Phase 1: Create entities and attach pre-decoded components (zero JSON parsing).
  for (size_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const SPrefabNode& roNode = m_vctNodes[uIdx];
    const ecs::Entity hEntity = _rRegistry.CreateEntity();
    if (!hEntity.IsValid())
    {
      for (const ecs::Entity hCreated : vctSpawned)
      {
        _rRegistry.DestroyEntity(hCreated);
      }
      return ecs::Entity::Invalid();
    }

    vctSpawned.push_back(hEntity);

    if (roNode.HasComponent(EPrefabComponentMask::EntityName) || roNode.m_acName[0] != '\0')
    {
      editor::SEntityName oName{};
      oName.SetName(roNode.m_acName);
      _rRegistry.Emplace<editor::SEntityName>(hEntity, oName);
    }

    if (roNode.HasComponent(EPrefabComponentMask::Transform) ||
        uIdx == 0u ||
        roNode.m_iParentNodeIndex != kInvalidPrefabNodeIndex)
    {
      core::math::Vec3 v3Pos = roNode.m_v3LocalPosition;
      core::math::Quat qRot = roNode.m_qLocalRotation;
      core::math::Vec3 v3Scale = roNode.m_v3LocalScale;

      if (uIdx == 0u)
      {
        if (_roSpawnDesc.m_bOverrideRootPosition)
        {
          v3Pos = _roSpawnDesc.m_v3RootPosition;
        }
        if (_roSpawnDesc.m_bOverrideRootRotation)
        {
          qRot = _roSpawnDesc.m_qRootRotation;
        }
        if (_roSpawnDesc.m_bOverrideRootScale)
        {
          v3Scale = _roSpawnDesc.m_v3RootScale;
        }
      }

      Transform& rTransform = _rRegistry.Emplace<Transform>(hEntity);
      CTransformHierarchy::SetLocalTRS(rTransform, v3Pos, qRot, v3Scale);
    }

    if (roNode.HasComponent(EPrefabComponentMask::MeshRenderer))
    {
      MeshRenderer oMr = roNode.m_oMeshRenderer;
      ResolveHandleOnSpawn<assets::MeshAsset>(
          _pAssetManager, roNode.m_sMeshPath, roNode.m_uMeshAssetId, oMr.m_hMesh);
      ResolveHandleOnSpawn<assets::MaterialAsset>(
          _pAssetManager, roNode.m_sMaterialPath, roNode.m_uMaterialAssetId, oMr.m_hMaterial);
      _rRegistry.Emplace<MeshRenderer>(hEntity, oMr);
    }

    if (roNode.HasComponent(EPrefabComponentMask::SkinnedMeshRenderer))
    {
      SkinnedMeshRenderer oSmr = roNode.m_oSkinnedMeshRenderer;
      oSmr.m_uPaletteOffset = kInvalidSkinningPaletteOffset;
      ResolveHandleOnSpawn<assets::MeshAsset>(
          _pAssetManager, roNode.m_sMeshPath, roNode.m_uMeshAssetId, oSmr.m_hMesh);
      ResolveHandleOnSpawn<assets::MaterialAsset>(
          _pAssetManager, roNode.m_sMaterialPath, roNode.m_uMaterialAssetId, oSmr.m_hMaterial);
      ResolveHandleOnSpawn<assets::SkeletonAsset>(
          _pAssetManager, roNode.m_sSkeletonPath, roNode.m_uSkeletonAssetId, oSmr.m_hSkeleton);
      ResolveHandleOnSpawn<assets::AnimationClip>(
          _pAssetManager, roNode.m_sAnimationClipPath, roNode.m_uAnimationClipAssetId, oSmr.m_hClip);
      _rRegistry.Emplace<SkinnedMeshRenderer>(hEntity, oSmr);
    }

    if (roNode.HasComponent(EPrefabComponentMask::Light))
    {
      _rRegistry.Emplace<Light>(hEntity, roNode.m_oLight);
    }

    if (roNode.HasComponent(EPrefabComponentMask::RigidBody))
    {
      RigidBody oRb = roNode.m_oRigidBody;
      oRb.m_hBody = PhysicsBodyHandle::Invalid();
      _rRegistry.Emplace<RigidBody>(hEntity, oRb);
      bHasAnyRigidBody = true;
    }

    if (roNode.HasComponent(EPrefabComponentMask::ParticleEmitter))
    {
      ParticleEmitter oEmitter = roNode.m_oParticleEmitter;
      oEmitter.m_hRuntimeEmitter = ParticleEmitterHandle::Invalid();
      ResolveHandleOnSpawn<psy::CParticleSystemAsset>(
          _pAssetManager, roNode.m_sPsyPath, roNode.m_uPsyAssetId, oEmitter.m_hEffectAsset);
      _rRegistry.Emplace<ParticleEmitter>(hEntity, oEmitter);
    }

    if (roNode.HasComponent(EPrefabComponentMask::PsyParticleSystem))
    {
      psy::ParticleSystemComponent oPsy = roNode.m_oPsyComponent;
      oPsy.m_hInstance = psy::ParticleSystemInstanceHandle::Invalid();
      oPsy.m_bHasStartedPlayback = false;
      oPsy.m_bTeleportNextSync = true;
      ResolveHandleOnSpawn<psy::CParticleSystemAsset>(
          _pAssetManager, roNode.m_sPsyPath, roNode.m_uPsyAssetId, oPsy.m_hAsset);
      _rRegistry.Emplace<psy::ParticleSystemComponent>(hEntity, oPsy);
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioSource))
    {
      AudioSource oAudio = roNode.m_oAudioSource;
      oAudio.m_hRuntimeSource = AudioSourceHandle::Invalid();
      ResolveHandleOnSpawn<audio::AudioClipAsset>(
          _pAssetManager, roNode.m_sAudioClipPath, oAudio.m_uClipAssetId, oAudio.m_hClip);
      _rRegistry.Emplace<AudioSource>(hEntity, oAudio);
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioListener))
    {
      _rRegistry.Emplace<AudioListener>(hEntity, roNode.m_oAudioListener);
    }
  }

  // Phase 2: Wire Transform parent-child hierarchy (topologically sorted, root external parent first).
  if (_roSpawnDesc.m_hParent.IsValid() &&
      _rRegistry.IsAlive(_roSpawnDesc.m_hParent) &&
      _rRegistry.Has<Transform>(_roSpawnDesc.m_hParent))
  {
    (void)CTransformHierarchy::SetParent(_rRegistry, vctSpawned[0u], _roSpawnDesc.m_hParent, false);
  }

  for (size_t uIdx = 1u; uIdx < uNodeCount; ++uIdx)
  {
    const int32_t iParentIdx = m_vctNodes[uIdx].m_iParentNodeIndex;
    if (iParentIdx >= 0 && static_cast<size_t>(iParentIdx) < uNodeCount)
    {
      (void)CTransformHierarchy::SetParent(
          _rRegistry,
          vctSpawned[uIdx],
          vctSpawned[static_cast<size_t>(iParentIdx)],
          false);
    }
  }

  // Phase 3: Compute world matrices if requested or required for physics body placement.
  if (_roSpawnDesc.m_bUpdateWorldTransforms || (bHasAnyRigidBody && _pPhysicsWorld != nullptr))
  {
    CTransformHierarchy oHierarchy;
    oHierarchy.UpdateWorldTransforms(_rRegistry);
  }

  // Phase 4: Create CPhysicsWorld bodies for RigidBody nodes.
  std::vector<PhysicsBodyHandle> vctCreatedBodies;
  if (bHasAnyRigidBody && _pPhysicsWorld != nullptr)
  {
    for (size_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
    {
      const SPrefabNode& roNode = m_vctNodes[uIdx];
      if (!roNode.HasComponent(EPrefabComponentMask::RigidBody))
      {
        continue;
      }

      const ecs::Entity hEntity = vctSpawned[uIdx];
      const PhysicsBodyHandle hBody =
          CreatePhysicsBodyForNode(roNode, hEntity, _rRegistry, *_pPhysicsWorld);
      if (hBody.IsValid())
      {
        if (RigidBody* pRb = _rRegistry.TryGet<RigidBody>(hEntity))
        {
          pRb->m_hBody = hBody;
        }
        vctCreatedBodies.push_back(hBody);
      }
    }
  }

  // Phase 5: Remap custom reflected component entity fields if present.
  ApplyCustomComponentRemaps(_rRegistry, m_vctNodes, vctSpawned);

  const ecs::Entity hRoot = vctSpawned[0u];
  if (_pOutResult != nullptr)
  {
    _pOutResult->m_hRootEntity = hRoot;
    _pOutResult->m_vctSpawnedEntities = std::move(vctSpawned);
    _pOutResult->m_vctCreatedPhysicsBodies = std::move(vctCreatedBodies);
  }

  return hRoot;
}

bool CPrefabAsset::SpawnDeferred(
    ecs::CCommandBuffer& _rCmdBuffer,
    SPrefabDeferredSpawnTicket& _rOutTicket,
    const SPrefabSpawnDesc& _roSpawnDesc) const
{
  _rOutTicket.m_pPrefab = nullptr;
  _rOutTicket.m_hExternalParent = ecs::Entity::Invalid();
  _rOutTicket.m_vctDeferredNodes.clear();
  _rOutTicket.m_bUpdateWorldTransforms = _roSpawnDesc.m_bUpdateWorldTransforms;

  if (!Validate(nullptr))
  {
    return false;
  }

  const size_t uNodeCount = m_vctNodes.size();
  _rOutTicket.m_pPrefab = this;
  _rOutTicket.m_hExternalParent = _roSpawnDesc.m_hParent;
  _rOutTicket.m_vctDeferredNodes.resize(uNodeCount);

  for (size_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const SPrefabNode& roNode = m_vctNodes[uIdx];
    const ecs::DeferredEntity hDef = _rCmdBuffer.CreateEntity();
    _rOutTicket.m_vctDeferredNodes[uIdx] = hDef;

    if (roNode.HasComponent(EPrefabComponentMask::EntityName) || roNode.m_acName[0] != '\0')
    {
      editor::SEntityName oName{};
      oName.SetName(roNode.m_acName);
      _rCmdBuffer.Emplace<editor::SEntityName>(hDef, oName);
    }

    if (roNode.HasComponent(EPrefabComponentMask::Transform) ||
        uIdx == 0u ||
        roNode.m_iParentNodeIndex != kInvalidPrefabNodeIndex)
    {
      core::math::Vec3 v3Pos = roNode.m_v3LocalPosition;
      core::math::Quat qRot = roNode.m_qLocalRotation;
      core::math::Vec3 v3Scale = roNode.m_v3LocalScale;

      if (uIdx == 0u)
      {
        if (_roSpawnDesc.m_bOverrideRootPosition)
        {
          v3Pos = _roSpawnDesc.m_v3RootPosition;
        }
        if (_roSpawnDesc.m_bOverrideRootRotation)
        {
          qRot = _roSpawnDesc.m_qRootRotation;
        }
        if (_roSpawnDesc.m_bOverrideRootScale)
        {
          v3Scale = _roSpawnDesc.m_v3RootScale;
        }
      }

      Transform oTransform{};
      CTransformHierarchy::SetLocalTRS(oTransform, v3Pos, qRot, v3Scale);
      _rCmdBuffer.Emplace<Transform>(hDef, oTransform);
    }

    if (roNode.HasComponent(EPrefabComponentMask::MeshRenderer))
    {
      _rCmdBuffer.Emplace<MeshRenderer>(hDef, roNode.m_oMeshRenderer);
    }

    if (roNode.HasComponent(EPrefabComponentMask::SkinnedMeshRenderer))
    {
      SkinnedMeshRenderer oSmr = roNode.m_oSkinnedMeshRenderer;
      oSmr.m_uPaletteOffset = kInvalidSkinningPaletteOffset;
      _rCmdBuffer.Emplace<SkinnedMeshRenderer>(hDef, oSmr);
    }

    if (roNode.HasComponent(EPrefabComponentMask::Light))
    {
      _rCmdBuffer.Emplace<Light>(hDef, roNode.m_oLight);
    }

    if (roNode.HasComponent(EPrefabComponentMask::RigidBody))
    {
      RigidBody oRb = roNode.m_oRigidBody;
      oRb.m_hBody = PhysicsBodyHandle::Invalid();
      _rCmdBuffer.Emplace<RigidBody>(hDef, oRb);
    }

    if (roNode.HasComponent(EPrefabComponentMask::ParticleEmitter))
    {
      ParticleEmitter oEmitter = roNode.m_oParticleEmitter;
      oEmitter.m_hRuntimeEmitter = ParticleEmitterHandle::Invalid();
      _rCmdBuffer.Emplace<ParticleEmitter>(hDef, oEmitter);
    }

    if (roNode.HasComponent(EPrefabComponentMask::PsyParticleSystem))
    {
      psy::ParticleSystemComponent oPsy = roNode.m_oPsyComponent;
      oPsy.m_hInstance = psy::ParticleSystemInstanceHandle::Invalid();
      oPsy.m_bHasStartedPlayback = false;
      oPsy.m_bTeleportNextSync = true;
      _rCmdBuffer.Emplace<psy::ParticleSystemComponent>(hDef, oPsy);
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioSource))
    {
      AudioSource oAudio = roNode.m_oAudioSource;
      oAudio.m_hRuntimeSource = AudioSourceHandle::Invalid();
      _rCmdBuffer.Emplace<AudioSource>(hDef, oAudio);
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioListener))
    {
      _rCmdBuffer.Emplace<AudioListener>(hDef, roNode.m_oAudioListener);
    }
  }

  return true;
}

bool CPrefabAsset::FinalizeDeferredSpawn(
    ecs::CRegistry& _rRegistry,
    const ecs::CCommandBuffer& _roFlushedCmdBuffer,
    const SPrefabDeferredSpawnTicket& _roTicket,
    physics::CPhysicsWorld* _pPhysicsWorld,
    SPrefabSpawnResult* _pOutResult)
{
  if (_pOutResult != nullptr)
  {
    _pOutResult->Reset();
  }

  if (_roTicket.m_pPrefab == nullptr || _roTicket.m_vctDeferredNodes.empty())
  {
    return false;
  }

  const CPrefabAsset& roPrefab = *_roTicket.m_pPrefab;
  const size_t uNodeCount = roPrefab.m_vctNodes.size();
  if (_roTicket.m_vctDeferredNodes.size() != uNodeCount)
  {
    return false;
  }

  std::vector<ecs::Entity> vctResolved;
  vctResolved.reserve(uNodeCount);
  for (size_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const ecs::Entity hEntity =
        _roFlushedCmdBuffer.GetResolvedEntity(_roTicket.m_vctDeferredNodes[uIdx]);
    if (!hEntity.IsValid() || !_rRegistry.IsAlive(hEntity))
    {
      return false;
    }
    vctResolved.push_back(hEntity);
  }

  // Wire parent-child Transform relationships.
  if (_roTicket.m_hExternalParent.IsValid() &&
      _rRegistry.IsAlive(_roTicket.m_hExternalParent) &&
      _rRegistry.Has<Transform>(_roTicket.m_hExternalParent))
  {
    (void)CTransformHierarchy::SetParent(_rRegistry, vctResolved[0u], _roTicket.m_hExternalParent, false);
  }

  bool bHasAnyRigidBody = false;
  for (size_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const SPrefabNode& roNode = roPrefab.m_vctNodes[uIdx];
    if (roNode.HasComponent(EPrefabComponentMask::RigidBody))
    {
      bHasAnyRigidBody = true;
    }

    if (uIdx > 0u)
    {
      const int32_t iParentIdx = roNode.m_iParentNodeIndex;
      if (iParentIdx >= 0 && static_cast<size_t>(iParentIdx) < uNodeCount)
      {
        (void)CTransformHierarchy::SetParent(
            _rRegistry,
            vctResolved[uIdx],
            vctResolved[static_cast<size_t>(iParentIdx)],
            false);
      }
    }
  }

  if (_roTicket.m_bUpdateWorldTransforms || (bHasAnyRigidBody && _pPhysicsWorld != nullptr))
  {
    CTransformHierarchy oHierarchy;
    oHierarchy.UpdateWorldTransforms(_rRegistry);
  }

  std::vector<PhysicsBodyHandle> vctCreatedBodies;
  if (bHasAnyRigidBody && _pPhysicsWorld != nullptr)
  {
    for (size_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
    {
      const SPrefabNode& roNode = roPrefab.m_vctNodes[uIdx];
      if (!roNode.HasComponent(EPrefabComponentMask::RigidBody))
      {
        continue;
      }

      const ecs::Entity hEntity = vctResolved[uIdx];
      const PhysicsBodyHandle hBody =
          CreatePhysicsBodyForNode(roNode, hEntity, _rRegistry, *_pPhysicsWorld);
      if (hBody.IsValid())
      {
        if (RigidBody* pRb = _rRegistry.TryGet<RigidBody>(hEntity))
        {
          pRb->m_hBody = hBody;
        }
        vctCreatedBodies.push_back(hBody);
      }
    }
  }

  ApplyCustomComponentRemaps(_rRegistry, roPrefab.m_vctNodes, vctResolved);

  if (_pOutResult != nullptr)
  {
    _pOutResult->m_hRootEntity = vctResolved[0u];
    _pOutResult->m_vctSpawnedEntities = std::move(vctResolved);
    _pOutResult->m_vctCreatedPhysicsBodies = std::move(vctCreatedBodies);
  }

  return true;
}

uint32_t CPrefabAsset::DestroySpawnedHierarchy(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hRootEntity,
    physics::CPhysicsWorld* _pPhysicsWorld) noexcept
{
  if (!_rRegistry.IsAlive(_hRootEntity))
  {
    return 0u;
  }

  // Detach root from any external parent so parent/sibling links stay consistent.
  if (_rRegistry.Has<Transform>(_hRootEntity))
  {
    (void)CTransformHierarchy::DetachFromParent(_rRegistry, _hRootEntity, false);
  }

  // Collect hierarchy iteratively (cycle-safe BFS).
  std::vector<ecs::Entity> vctToDestroy;
  std::unordered_set<uint32_t> setVisited;
  vctToDestroy.push_back(_hRootEntity);
  setVisited.insert(_hRootEntity.Raw());

  size_t uReadIdx = 0u;
  while (uReadIdx < vctToDestroy.size())
  {
    const ecs::Entity hCurrent = vctToDestroy[uReadIdx++];
    const Transform* pTransform = _rRegistry.TryGet<Transform>(hCurrent);
    if (pTransform == nullptr)
    {
      continue;
    }

    ecs::Entity hChild = pTransform->m_hFirstChild;
    while (hChild.IsValid() && _rRegistry.IsAlive(hChild))
    {
      const Transform* pChildTransform = _rRegistry.TryGet<Transform>(hChild);
      const ecs::Entity hNextSibling =
          (pChildTransform != nullptr) ? pChildTransform->m_hNextSibling : ecs::Entity::Invalid();

      if (setVisited.insert(hChild.Raw()).second)
      {
        vctToDestroy.push_back(hChild);
      }

      hChild = hNextSibling;
    }
  }

  // Destroy bottom-up (children before parents) and release associated physics bodies.
  uint32_t uDestroyedCount = 0u;
  for (size_t uRev = vctToDestroy.size(); uRev > 0u; --uRev)
  {
    const ecs::Entity hEntity = vctToDestroy[uRev - 1u];
    if (!_rRegistry.IsAlive(hEntity))
    {
      continue;
    }

    if (_pPhysicsWorld != nullptr)
    {
      if (RigidBody* pRb = _rRegistry.TryGet<RigidBody>(hEntity))
      {
        if (pRb->m_hBody.IsValid())
        {
          (void)_pPhysicsWorld->DestroyBody(pRb->m_hBody);
          pRb->m_hBody = PhysicsBodyHandle::Invalid();
        }
      }
    }

    if (_rRegistry.DestroyEntity(hEntity))
    {
      ++uDestroyedCount;
    }
  }

  return uDestroyedCount;
}

bool CPrefabAsset::CaptureFromEntityHierarchy(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hRootEntity,
    CPrefabAsset& _rOutPrefab,
    const SPrefabCaptureOptions& _roOptions,
    std::string* _pOutError)
{
  _rOutPrefab.Clear();

  if (!_rRegistry.IsAlive(_hRootEntity))
  {
    SetError(_pOutError, "Cannot capture prefab from a dead or invalid root entity.");
    return false;
  }

  // Iterative pre-order DFS to guarantee topological ordering (parentIndex < nodeIndex).
  struct STraverseItem
  {
    ecs::Entity m_hEntity = ecs::Entity::Invalid();
    int32_t m_iParentIndex = kInvalidPrefabNodeIndex;
  };

  std::vector<STraverseItem> vctOrdered;
  std::unordered_map<uint32_t, int32_t> dctEntityToNodeIndex;

  std::vector<STraverseItem> vctStack;
  vctStack.push_back({_hRootEntity, kInvalidPrefabNodeIndex});

  while (!vctStack.empty())
  {
    const STraverseItem oItem = vctStack.back();
    vctStack.pop_back();

    if (!_rRegistry.IsAlive(oItem.m_hEntity))
    {
      continue;
    }
    if (dctEntityToNodeIndex.find(oItem.m_hEntity.Raw()) != dctEntityToNodeIndex.end())
    {
      continue;
    }

    const int32_t iCurrentIdx = static_cast<int32_t>(vctOrdered.size());
    dctEntityToNodeIndex.emplace(oItem.m_hEntity.Raw(), iCurrentIdx);
    vctOrdered.push_back(oItem);

    // Push children in reverse sibling order so first child is popped first.
    if (const Transform* pTransform = _rRegistry.TryGet<Transform>(oItem.m_hEntity))
    {
      std::vector<ecs::Entity> vctChildren;
      ecs::Entity hChild = pTransform->m_hFirstChild;
      while (hChild.IsValid() && _rRegistry.IsAlive(hChild))
      {
        if (dctEntityToNodeIndex.find(hChild.Raw()) != dctEntityToNodeIndex.end())
        {
          break;
        }
        vctChildren.push_back(hChild);
        const Transform* pChildTransform = _rRegistry.TryGet<Transform>(hChild);
        hChild = (pChildTransform != nullptr) ? pChildTransform->m_hNextSibling : ecs::Entity::Invalid();
      }

      for (size_t uRev = vctChildren.size(); uRev > 0u; --uRev)
      {
        vctStack.push_back({vctChildren[uRev - 1u], iCurrentIdx});
      }
    }
  }

  _rOutPrefab.m_uSchemaVersion = kPrefabSchemaVersion;
  if (!_roOptions.m_sPrefabName.empty())
  {
    _rOutPrefab.m_sPrefabName.assign(_roOptions.m_sPrefabName.data(), _roOptions.m_sPrefabName.size());
  }
  else if (const editor::SEntityName* pRootName = _rRegistry.TryGet<editor::SEntityName>(_hRootEntity))
  {
    _rOutPrefab.m_sPrefabName = pRootName->GetName();
  }

  _rOutPrefab.m_vctNodes.reserve(vctOrdered.size());

  const auto& rvctRegistered = _rRegistry.GetRegisteredComponents();

  for (size_t uIdx = 0u; uIdx < vctOrdered.size(); ++uIdx)
  {
    const ecs::Entity hEntity = vctOrdered[uIdx].m_hEntity;
    SPrefabNode oNode{};
    oNode.m_iParentNodeIndex = vctOrdered[uIdx].m_iParentIndex;

    // EntityName
    if (const editor::SEntityName* pName = _rRegistry.TryGet<editor::SEntityName>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::EntityName);
      CopyFixedName(oNode.m_acName, pName->GetName());
    }

    // Transform
    if (const Transform* pTransform = _rRegistry.TryGet<Transform>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::Transform);
      oNode.m_v3LocalPosition = (uIdx == 0u && _roOptions.m_bResetRootPositionToOrigin)
                                    ? core::math::Vec3::Zero()
                                    : pTransform->m_v3LocalPosition;
      oNode.m_qLocalRotation = pTransform->m_qLocalRotation;
      oNode.m_v3LocalScale = pTransform->m_v3LocalScale;
    }

    // MeshRenderer
    if (const MeshRenderer* pMr = _rRegistry.TryGet<MeshRenderer>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::MeshRenderer);
      oNode.m_oMeshRenderer = *pMr;

      if (_roOptions.m_pAssetManager != nullptr)
      {
        if (pMr->m_hMesh.IsValid())
        {
          const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pMr->m_hMesh);
          if (!svPath.empty())
          {
            oNode.m_sMeshPath = assets::NormalizeAssetPath(svPath);
          }
          oNode.m_uMeshAssetId = _roOptions.m_pAssetManager->GetAssetId(pMr->m_hMesh);
        }
        if (pMr->m_hMaterial.IsValid())
        {
          const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pMr->m_hMaterial);
          if (!svPath.empty())
          {
            oNode.m_sMaterialPath = assets::NormalizeAssetPath(svPath);
          }
          oNode.m_uMaterialAssetId = _roOptions.m_pAssetManager->GetAssetId(pMr->m_hMaterial);
        }
      }
    }

    // SkinnedMeshRenderer
    if (const SkinnedMeshRenderer* pSmr = _rRegistry.TryGet<SkinnedMeshRenderer>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::SkinnedMeshRenderer);
      oNode.m_oSkinnedMeshRenderer = *pSmr;
      oNode.m_oSkinnedMeshRenderer.m_uPaletteOffset = kInvalidSkinningPaletteOffset;

      if (_roOptions.m_pAssetManager != nullptr)
      {
        if (pSmr->m_hMesh.IsValid() && oNode.m_sMeshPath.empty())
        {
          const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pSmr->m_hMesh);
          if (!svPath.empty())
          {
            oNode.m_sMeshPath = assets::NormalizeAssetPath(svPath);
          }
          oNode.m_uMeshAssetId = _roOptions.m_pAssetManager->GetAssetId(pSmr->m_hMesh);
        }
        if (pSmr->m_hMaterial.IsValid() && oNode.m_sMaterialPath.empty())
        {
          const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pSmr->m_hMaterial);
          if (!svPath.empty())
          {
            oNode.m_sMaterialPath = assets::NormalizeAssetPath(svPath);
          }
          oNode.m_uMaterialAssetId = _roOptions.m_pAssetManager->GetAssetId(pSmr->m_hMaterial);
        }
        if (pSmr->m_hSkeleton.IsValid())
        {
          const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pSmr->m_hSkeleton);
          if (!svPath.empty())
          {
            oNode.m_sSkeletonPath = assets::NormalizeAssetPath(svPath);
          }
          oNode.m_uSkeletonAssetId = _roOptions.m_pAssetManager->GetAssetId(pSmr->m_hSkeleton);
        }
        if (pSmr->m_hClip.IsValid())
        {
          const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pSmr->m_hClip);
          if (!svPath.empty())
          {
            oNode.m_sAnimationClipPath = assets::NormalizeAssetPath(svPath);
          }
          oNode.m_uAnimationClipAssetId = _roOptions.m_pAssetManager->GetAssetId(pSmr->m_hClip);
        }
      }
    }

    // Light
    if (const Light* pLight = _rRegistry.TryGet<Light>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::Light);
      oNode.m_oLight = *pLight;
    }

    // RigidBody (+ CPhysicsWorld body descriptor extraction)
    if (const RigidBody* pRb = _rRegistry.TryGet<RigidBody>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::RigidBody);
      oNode.m_oRigidBody = *pRb;
      oNode.m_oRigidBody.m_hBody = PhysicsBodyHandle::Invalid();

      if (_roOptions.m_pPhysicsWorld != nullptr && pRb->m_hBody.IsValid())
      {
        const physics::CRigidBodyPool& roPool = _roOptions.m_pPhysicsWorld->GetBodyPool();
        uint32_t uDenseIdx = 0u;
        if (roPool.TryGetDenseIndex(pRb->m_hBody, uDenseIdx))
        {
          physics::SPhysicsBodyDesc& rDesc = oNode.m_oPhysicsBodyDesc;
          rDesc.m_eType = roPool.BodyTypes()[uDenseIdx];
          rDesc.m_v3Position = roPool.Positions()[uDenseIdx];
          rDesc.m_qRotation = roPool.Rotations()[uDenseIdx];
          rDesc.m_v3LinearVelocity = roPool.LinearVelocities()[uDenseIdx];
          rDesc.m_v3AngularVelocity = roPool.AngularVelocities()[uDenseIdx];
          rDesc.m_oShape = roPool.Shapes()[uDenseIdx];
          rDesc.m_oMaterial = roPool.Materials()[uDenseIdx];
          rDesc.m_oFilter = roPool.Filters()[uDenseIdx];
          const float fInvMass = roPool.InverseMasses()[uDenseIdx];
          rDesc.m_fMass = (fInvMass > 0.0f) ? (1.0f / fInvMass) : 1.0f;
          rDesc.m_fGravityScale = roPool.GravityScales()[uDenseIdx];
          rDesc.m_uFlags = roPool.Flags()[uDenseIdx];
          rDesc.m_hEntity = ecs::Entity::Invalid();

          if (rDesc.m_oShape.m_eType == physics::EBodyShapeType::ConvexHull &&
              rDesc.m_oShape.m_uConvexHullIndex != physics::kInvalidConvexHullIndex)
          {
            if (const physics::SConvexHull* pHull =
                    _roOptions.m_pPhysicsWorld->GetConvexHull(rDesc.m_oShape.m_uConvexHullIndex))
            {
              oNode.m_vctConvexHullVertices.assign(
                  pHull->m_av3Vertices,
                  pHull->m_av3Vertices + pHull->m_uVertexCount);
            }
          }
        }
      }
    }

    // Legacy ParticleEmitter
    if (const ParticleEmitter* pEmitter = _rRegistry.TryGet<ParticleEmitter>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::ParticleEmitter);
      oNode.m_oParticleEmitter = *pEmitter;
      oNode.m_oParticleEmitter.m_hRuntimeEmitter = ParticleEmitterHandle::Invalid();
      oNode.m_uPsyAssetId = pEmitter->m_uPsyAssetId;

      if (_roOptions.m_pAssetManager != nullptr && pEmitter->m_hEffectAsset.IsValid())
      {
        const std::string_view svPath =
            _roOptions.m_pAssetManager->GetVirtualPath(pEmitter->m_hEffectAsset);
        if (!svPath.empty())
        {
          oNode.m_sPsyPath = assets::NormalizeAssetPath(svPath);
        }
        const AssetId uResolvedId =
            _roOptions.m_pAssetManager->GetAssetId(pEmitter->m_hEffectAsset);
        if (uResolvedId != kInvalidAssetId)
        {
          oNode.m_uPsyAssetId = uResolvedId;
        }
      }
    }

    // PSY ParticleSystemComponent
    if (const psy::ParticleSystemComponent* pPsy =
            _rRegistry.TryGet<psy::ParticleSystemComponent>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::PsyParticleSystem);
      oNode.m_oPsyComponent = *pPsy;
      oNode.m_oPsyComponent.m_hInstance = psy::ParticleSystemInstanceHandle::Invalid();
      oNode.m_oPsyComponent.m_bHasStartedPlayback = false;
      oNode.m_oPsyComponent.m_bTeleportNextSync = true;

      if (_roOptions.m_pAssetManager != nullptr && pPsy->m_hAsset.IsValid())
      {
        const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pPsy->m_hAsset);
        if (!svPath.empty())
        {
          oNode.m_sPsyPath = assets::NormalizeAssetPath(svPath);
        }
        const AssetId uResolvedId = _roOptions.m_pAssetManager->GetAssetId(pPsy->m_hAsset);
        if (uResolvedId != kInvalidAssetId)
        {
          oNode.m_uPsyAssetId = uResolvedId;
        }
      }
    }

    // AudioSource
    if (const AudioSource* pAudio = _rRegistry.TryGet<AudioSource>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::AudioSource);
      oNode.m_oAudioSource = *pAudio;
      oNode.m_oAudioSource.m_hRuntimeSource = AudioSourceHandle::Invalid();

      if (_roOptions.m_pAssetManager != nullptr && pAudio->m_hClip.IsValid())
      {
        const std::string_view svPath = _roOptions.m_pAssetManager->GetVirtualPath(pAudio->m_hClip);
        if (!svPath.empty())
        {
          oNode.m_sAudioClipPath = assets::NormalizeAssetPath(svPath);
        }
        const AssetId uResolvedId = _roOptions.m_pAssetManager->GetAssetId(pAudio->m_hClip);
        if (uResolvedId != kInvalidAssetId)
        {
          oNode.m_oAudioSource.m_uClipAssetId = uResolvedId;
        }
      }
    }

    // AudioListener
    if (const AudioListener* pListener = _rRegistry.TryGet<AudioListener>(hEntity))
    {
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::AudioListener);
      oNode.m_oAudioListener = *pListener;
    }

    // Custom reflected POD components (zero RTTI)
    for (const ecs::ComponentDescriptor& roDesc : rvctRegistered)
    {
      if (IsBuiltInComponentType(roDesc.m_uTypeId) ||
          !roDesc.m_bIsTriviallyCopyable ||
          roDesc.m_uSize == 0u ||
          roDesc.m_szName == nullptr)
      {
        continue;
      }

      const void* pRawData = _rRegistry.TryGetRawById(hEntity, roDesc.m_uTypeId);
      if (pRawData == nullptr)
      {
        continue;
      }

      SPrefabCustomComponentBlob oBlob{};
      oBlob.m_sComponentName = roDesc.m_szName;
      oBlob.m_vctRawBytes.resize(roDesc.m_uSize);
      std::memcpy(oBlob.m_vctRawBytes.data(), pRawData, roDesc.m_uSize);

      for (const ecs::FieldDescriptor& roField : roDesc.m_vctFields)
      {
        if (roField.m_eType != ecs::EFieldType::Entity ||
            static_cast<size_t>(roField.m_uOffset) + sizeof(ecs::Entity) > roDesc.m_uSize)
        {
          continue;
        }

        ecs::Entity hRef = ecs::Entity::Invalid();
        std::memcpy(&hRef, oBlob.m_vctRawBytes.data() + roField.m_uOffset, sizeof(ecs::Entity));

        int32_t iTargetNode = kInvalidPrefabNodeIndex;
        if (hRef.IsValid())
        {
          const auto itTarget = dctEntityToNodeIndex.find(hRef.Raw());
          if (itTarget != dctEntityToNodeIndex.end())
          {
            iTargetNode = itTarget->second;
          }
        }

        oBlob.m_vctEntityRemaps.push_back({roField.m_uOffset, iTargetNode});
      }

      oNode.m_vctCustomComponents.push_back(std::move(oBlob));
    }

    _rOutPrefab.m_vctNodes.push_back(std::move(oNode));
  }

  if (!_rOutPrefab.Validate(_pOutError))
  {
    _rOutPrefab.Clear();
    return false;
  }

  ClearError(_pOutError);
  return true;
}

// =============================================================================
// CPrefabLoader
// =============================================================================

bool CPrefabLoader::Load(const assets::AssetLoadContext& _rContext, CPrefabAsset& _rOutPrefab)
{
  return LoadFromFile(_rContext.m_sResolvedPath, _rOutPrefab, nullptr, nullptr);
}

bool CPrefabLoader::FinalizeUpload(
    const assets::AssetLoadContext& _rContext,
    CPrefabAsset& _rPrefab)
{
  if (_rContext.m_pAssetManager != nullptr)
  {
    (void)_rPrefab.ResolveAssetHandles(*_rContext.m_pAssetManager, true, false, nullptr);
  }
  return true;
}

void CPrefabLoader::Unload(CPrefabAsset& _rPrefab) noexcept
{
  _rPrefab.Clear();
}

bool CPrefabLoader::LoadFromFile(
    std::string_view _svFilePath,
    CPrefabAsset& _rOutPrefab,
    assets::CAssetManager* _pAssetManager,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "Prefab file path is empty.");
    return false;
  }

  const std::string sPath(_svFilePath);
  std::ifstream oFile(sPath, std::ios::binary);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open prefab file: " + sPath);
    return false;
  }

  std::ostringstream oStream;
  oStream << oFile.rdbuf();
  if (oFile.bad())
  {
    SetError(_pOutError, "Failed while reading prefab file: " + sPath);
    return false;
  }

  return LoadFromJsonString(oStream.str(), _rOutPrefab, _pAssetManager, _pOutError);
}

bool CPrefabLoader::SerializeToJsonString(
    const CPrefabAsset& _roPrefab,
    std::string& _rsOutJsonText,
    bool _bPrettyPrint,
    std::string* _pOutError)
{
  _rsOutJsonText.clear();

  if (!_roPrefab.Validate(_pOutError))
  {
    return false;
  }

  Json oRoot = Json::object();
  oRoot["version"] = _roPrefab.m_uSchemaVersion;
  if (!_roPrefab.m_sPrefabName.empty())
  {
    oRoot["name"] = _roPrefab.m_sPrefabName;
  }

  Json oNodesArr = Json::array();
  for (const SPrefabNode& roNode : _roPrefab.m_vctNodes)
  {
    Json oNodeJson = Json::object();
    if (roNode.m_acName[0] != '\0')
    {
      oNodeJson["name"] = std::string(roNode.m_acName);
    }
    oNodeJson["parentNodeIndex"] = roNode.m_iParentNodeIndex;

    Json oComps = Json::object();

    if (roNode.HasComponent(EPrefabComponentMask::Transform))
    {
      Json oTr = Json::object();
      oTr["position"] = Vec3ToJson(roNode.m_v3LocalPosition);
      oTr["rotation"] = QuatToJson(roNode.m_qLocalRotation);
      oTr["scale"] = Vec3ToJson(roNode.m_v3LocalScale);
      oComps["Transform"] = std::move(oTr);
    }

    if (roNode.HasComponent(EPrefabComponentMask::MeshRenderer))
    {
      Json oMr = Json::object();
      if (!roNode.m_sMeshPath.empty())
      {
        oMr["meshPath"] = roNode.m_sMeshPath;
      }
      if (roNode.m_uMeshAssetId != kInvalidAssetId)
      {
        oMr["meshAssetId"] = roNode.m_uMeshAssetId;
      }
      if (!roNode.m_sMaterialPath.empty())
      {
        oMr["materialPath"] = roNode.m_sMaterialPath;
      }
      if (roNode.m_uMaterialAssetId != kInvalidAssetId)
      {
        oMr["materialAssetId"] = roNode.m_uMaterialAssetId;
      }
      oMr["layerMask"] = roNode.m_oMeshRenderer.m_uLayerMask;
      oMr["visible"] = roNode.m_oMeshRenderer.m_bVisible;
      oMr["castShadows"] = roNode.m_oMeshRenderer.m_bCastShadows;
      oMr["receiveShadows"] = roNode.m_oMeshRenderer.m_bReceiveShadows;
      oComps["MeshRenderer"] = std::move(oMr);
    }

    if (roNode.HasComponent(EPrefabComponentMask::SkinnedMeshRenderer))
    {
      Json oSmr = Json::object();
      if (!roNode.m_sMeshPath.empty())
      {
        oSmr["meshPath"] = roNode.m_sMeshPath;
      }
      if (roNode.m_uMeshAssetId != kInvalidAssetId)
      {
        oSmr["meshAssetId"] = roNode.m_uMeshAssetId;
      }
      if (!roNode.m_sMaterialPath.empty())
      {
        oSmr["materialPath"] = roNode.m_sMaterialPath;
      }
      if (roNode.m_uMaterialAssetId != kInvalidAssetId)
      {
        oSmr["materialAssetId"] = roNode.m_uMaterialAssetId;
      }
      if (!roNode.m_sSkeletonPath.empty())
      {
        oSmr["skeletonPath"] = roNode.m_sSkeletonPath;
      }
      if (roNode.m_uSkeletonAssetId != kInvalidAssetId)
      {
        oSmr["skeletonAssetId"] = roNode.m_uSkeletonAssetId;
      }
      if (!roNode.m_sAnimationClipPath.empty())
      {
        oSmr["animationClipPath"] = roNode.m_sAnimationClipPath;
      }
      if (roNode.m_uAnimationClipAssetId != kInvalidAssetId)
      {
        oSmr["animationClipAssetId"] = roNode.m_uAnimationClipAssetId;
      }
      oSmr["playbackTime"] = roNode.m_oSkinnedMeshRenderer.m_fPlaybackTime;
      oSmr["playbackSpeed"] = roNode.m_oSkinnedMeshRenderer.m_fPlaybackSpeed;
      oSmr["layerMask"] = roNode.m_oSkinnedMeshRenderer.m_uLayerMask;
      oSmr["jointCount"] = roNode.m_oSkinnedMeshRenderer.m_uJointCount;
      oSmr["playing"] = roNode.m_oSkinnedMeshRenderer.m_bPlaying;
      oSmr["loop"] = roNode.m_oSkinnedMeshRenderer.m_bLoop;
      oSmr["visible"] = roNode.m_oSkinnedMeshRenderer.m_bVisible;
      oSmr["castShadows"] = roNode.m_oSkinnedMeshRenderer.m_bCastShadows;
      oSmr["receiveShadows"] = roNode.m_oSkinnedMeshRenderer.m_bReceiveShadows;
      oComps["SkinnedMeshRenderer"] = std::move(oSmr);
    }

    if (roNode.HasComponent(EPrefabComponentMask::Light))
    {
      Json oLight = Json::object();
      oLight["type"] = (roNode.m_oLight.m_eType == ELightType::Directional) ? "directional" : "point";
      oLight["color"] = Vec3ToJson(roNode.m_oLight.m_v3Color);
      oLight["intensity"] = roNode.m_oLight.m_fIntensity;
      oLight["range"] = roNode.m_oLight.m_fRange;
      oLight["enabled"] = roNode.m_oLight.m_bEnabled;
      oLight["castShadows"] = roNode.m_oLight.m_bCastShadows;
      oComps["Light"] = std::move(oLight);
    }

    if (roNode.HasComponent(EPrefabComponentMask::RigidBody))
    {
      Json oRb = Json::object();
      oRb["syncToTransform"] = roNode.m_oRigidBody.m_bSyncToTransform;
      oRb["syncFromTransform"] = roNode.m_oRigidBody.m_bSyncFromTransform;
      oRb["interpolate"] = roNode.m_oRigidBody.m_bInterpolate;

      const physics::SPhysicsBodyDesc& roDesc = roNode.m_oPhysicsBodyDesc;
      oRb["bodyType"] = BodyTypeToString(roDesc.m_eType);
      oRb["mass"] = roDesc.m_fMass;
      oRb["gravityScale"] = roDesc.m_fGravityScale;
      oRb["flags"] = roDesc.m_uFlags;
      oRb["linearVelocity"] = Vec3ToJson(roDesc.m_v3LinearVelocity);
      oRb["angularVelocity"] = Vec3ToJson(roDesc.m_v3AngularVelocity);

      Json oShape = Json::object();
      oShape["type"] = ShapeTypeToString(roDesc.m_oShape.m_eType);
      oShape["localOffset"] = Vec3ToJson(roDesc.m_oShape.m_v3LocalOffset);
      oShape["radius"] = roDesc.m_oShape.m_fRadius;
      oShape["halfExtents"] = Vec3ToJson(roDesc.m_oShape.m_v3HalfExtents);
      oRb["shape"] = std::move(oShape);

      Json oMat = Json::object();
      oMat["friction"] = roDesc.m_oMaterial.m_fFriction;
      oMat["restitution"] = roDesc.m_oMaterial.m_fRestitution;
      oMat["linearDamping"] = roDesc.m_oMaterial.m_fLinearDamping;
      oMat["angularDamping"] = roDesc.m_oMaterial.m_fAngularDamping;
      oRb["material"] = std::move(oMat);

      Json oFilter = Json::object();
      oFilter["layer"] = roDesc.m_oFilter.m_uCategoryBits;
      oFilter["mask"] = roDesc.m_oFilter.m_uMaskBits;
      oRb["filter"] = std::move(oFilter);

      if (!roNode.m_vctConvexHullVertices.empty())
      {
        Json oVerts = Json::array();
        for (const core::math::Vec3& rv3 : roNode.m_vctConvexHullVertices)
        {
          oVerts.push_back(Vec3ToJson(rv3));
        }
        oRb["convexHullVertices"] = std::move(oVerts);
      }

      oComps["RigidBody"] = std::move(oRb);
    }

    if (roNode.HasComponent(EPrefabComponentMask::ParticleEmitter))
    {
      Json oEmitter = Json::object();
      if (!roNode.m_sPsyPath.empty())
      {
        oEmitter["psyPath"] = roNode.m_sPsyPath;
      }
      oEmitter["psyAssetId"] = roNode.m_uPsyAssetId;
      oEmitter["emissionRateScale"] = roNode.m_oParticleEmitter.m_fEmissionRateScale;
      oEmitter["playing"] = roNode.m_oParticleEmitter.m_bPlaying;
      oEmitter["looping"] = roNode.m_oParticleEmitter.m_bLooping;
      oComps["ParticleEmitter"] = std::move(oEmitter);
    }

    if (roNode.HasComponent(EPrefabComponentMask::PsyParticleSystem))
    {
      Json oPsy = Json::object();
      if (!roNode.m_sPsyPath.empty())
      {
        oPsy["psyPath"] = roNode.m_sPsyPath;
      }
      if (roNode.m_uPsyAssetId != kInvalidAssetId)
      {
        oPsy["psyAssetId"] = roNode.m_uPsyAssetId;
      }
      oPsy["seed"] = roNode.m_oPsyComponent.m_uSeed;
      oPsy["timeScale"] = roNode.m_oPsyComponent.m_fTimeScale;
      oPsy["useCustomSeed"] = roNode.m_oPsyComponent.m_bUseCustomSeed;
      oPsy["playOnAwake"] = roNode.m_oPsyComponent.m_bPlayOnAwake;
      oPsy["autoDestroy"] = roNode.m_oPsyComponent.m_bAutoDestroy;
      oPsy["debugDrawBounds"] = roNode.m_oPsyComponent.m_bDebugDrawBounds;
      oPsy["debugDrawEmitters"] = roNode.m_oPsyComponent.m_bDebugDrawEmitters;

      const psy::CVfxBlackboard& roBb = roNode.m_oPsyComponent.m_oBlackboardOverrides;
      if (!roBb.IsEmpty())
      {
        Json oBbArr = Json::array();
        const psy::SBlackboardEntry* pEntries = roBb.Entries();
        for (uint32_t uE = 0u; uE < roBb.Size(); ++uE)
        {
          Json oEntry = Json::object();
          oEntry["id"] = pEntries[uE].m_uId;
          oEntry["type"] = static_cast<uint32_t>(pEntries[uE].m_eType);
          oEntry["bits"] = Json::array({
              pEntries[uE].m_auBits[0u],
              pEntries[uE].m_auBits[1u],
              pEntries[uE].m_auBits[2u],
              pEntries[uE].m_auBits[3u]
          });
          oBbArr.push_back(std::move(oEntry));
        }
        oPsy["blackboard"] = std::move(oBbArr);
      }

      oComps["PsyParticleSystem"] = std::move(oPsy);
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioSource))
    {
      Json oAudio = Json::object();
      if (!roNode.m_sAudioClipPath.empty())
      {
        oAudio["clipPath"] = roNode.m_sAudioClipPath;
      }
      oAudio["clipAssetId"] = roNode.m_oAudioSource.m_uClipAssetId;
      oAudio["volume"] = roNode.m_oAudioSource.m_fVolume;
      oAudio["pitch"] = roNode.m_oAudioSource.m_fPitch;
      oAudio["minDistance"] = roNode.m_oAudioSource.m_fMinDistance;
      oAudio["maxDistance"] = roNode.m_oAudioSource.m_fMaxDistance;
      oAudio["looping"] = roNode.m_oAudioSource.m_bLooping;
      oAudio["spatialized"] = roNode.m_oAudioSource.m_bSpatialized;
      oAudio["playOnAwake"] = roNode.m_oAudioSource.m_bPlayOnAwake;
      oAudio["bus"] = static_cast<uint32_t>(roNode.m_oAudioSource.m_uBus);
      oAudio["attenuationModel"] = static_cast<uint32_t>(roNode.m_oAudioSource.m_uAttenuationModel);
      oAudio["streaming"] = roNode.m_oAudioSource.m_bStreaming;
      oAudio["persistentAcrossScenes"] = roNode.m_oAudioSource.m_bPersistentAcrossScenes;
      oAudio["enableHrtf"] = roNode.m_oAudioSource.m_bEnableHrtf;
      oComps["AudioSource"] = std::move(oAudio);
    }

    if (roNode.HasComponent(EPrefabComponentMask::AudioListener))
    {
      Json oListener = Json::object();
      oListener["masterVolume"] = roNode.m_oAudioListener.m_fMasterVolume;
      oListener["active"] = roNode.m_oAudioListener.m_bActive;
      oComps["AudioListener"] = std::move(oListener);
    }

    oNodeJson["components"] = std::move(oComps);

    if (!roNode.m_vctCustomComponents.empty())
    {
      Json oCustomArr = Json::array();
      for (const SPrefabCustomComponentBlob& roBlob : roNode.m_vctCustomComponents)
      {
        Json oBlobJson = Json::object();
        oBlobJson["name"] = roBlob.m_sComponentName;
        oBlobJson["rawBytes"] = roBlob.m_vctRawBytes;
        if (!roBlob.m_vctEntityRemaps.empty())
        {
          Json oRemaps = Json::array();
          for (const SPrefabEntityFieldRemap& roRemap : roBlob.m_vctEntityRemaps)
          {
            Json oR = Json::object();
            oR["byteOffset"] = roRemap.m_uByteOffset;
            oR["targetNodeIndex"] = roRemap.m_iTargetNodeIndex;
            oRemaps.push_back(std::move(oR));
          }
          oBlobJson["entityRemaps"] = std::move(oRemaps);
        }
        oCustomArr.push_back(std::move(oBlobJson));
      }
      oNodeJson["customComponents"] = std::move(oCustomArr);
    }

    oNodesArr.push_back(std::move(oNodeJson));
  }

  oRoot["nodes"] = std::move(oNodesArr);

  _rsOutJsonText = _bPrettyPrint ? oRoot.dump(2) : oRoot.dump();
  ClearError(_pOutError);
  return true;
}

bool CPrefabLoader::LoadFromJsonString(
    std::string_view _svJsonText,
    CPrefabAsset& _rOutPrefab,
    assets::CAssetManager* _pAssetManager,
    std::string* _pOutError)
{
  _rOutPrefab.Clear();

  if (_svJsonText.empty())
  {
    SetError(_pOutError, "Prefab JSON document is empty.");
    return false;
  }

  const Json oRoot = Json::parse(_svJsonText.begin(), _svJsonText.end(), nullptr, false);
  if (oRoot.is_discarded() || !oRoot.is_object())
  {
    SetError(_pOutError, "Malformed JSON in prefab document.");
    return false;
  }

  uint32_t uSchemaVersion = kPrefabSchemaVersion;
  if (!ReadOptionalUInt32(oRoot, "version", uSchemaVersion, _pOutError))
  {
    return false;
  }
  if (uSchemaVersion != kPrefabSchemaVersion)
  {
    SetError(_pOutError, "Unsupported prefab schema version.");
    return false;
  }

  CPrefabAsset oParsed{};
  oParsed.m_uSchemaVersion = uSchemaVersion;

  if (const auto itName = oRoot.find("name"); itName != oRoot.end() && !itName->is_null())
  {
    if (!itName->is_string())
    {
      SetError(_pOutError, "Prefab field 'name' must be a string.");
      return false;
    }
    oParsed.m_sPrefabName = itName->get_ref<const std::string&>();
  }

  const auto itNodes = oRoot.find("nodes");
  if (itNodes == oRoot.end() || !itNodes->is_array() || itNodes->empty())
  {
    SetError(_pOutError, "Prefab JSON must contain a non-empty 'nodes' array.");
    return false;
  }

  oParsed.m_vctNodes.reserve(itNodes->size());

  for (size_t uIdx = 0u; uIdx < itNodes->size(); ++uIdx)
  {
    const Json& roNodeJson = (*itNodes)[uIdx];
    if (!roNodeJson.is_object())
    {
      SetError(_pOutError, "Each entry in prefab 'nodes' must be an object.");
      return false;
    }

    SPrefabNode oNode{};
    if (const auto itNodeName = roNodeJson.find("name");
        itNodeName != roNodeJson.end() && !itNodeName->is_null())
    {
      if (!itNodeName->is_string())
      {
        SetError(_pOutError, "Prefab node 'name' must be a string.");
        return false;
      }
      CopyFixedName(oNode.m_acName, itNodeName->get_ref<const std::string&>());
      oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::EntityName);
    }

    if (!ReadOptionalInt32(roNodeJson, "parentNodeIndex", oNode.m_iParentNodeIndex, _pOutError))
    {
      return false;
    }

    if (const auto itComps = roNodeJson.find("components");
        itComps != roNodeJson.end() && itComps->is_object())
    {
      // Transform
      if (const auto itTr = itComps->find("Transform"); itTr != itComps->end())
      {
        if (!itTr->is_object())
        {
          SetError(_pOutError, "Prefab 'Transform' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::Transform);
        if (!ReadOptionalVec3(*itTr, "position", oNode.m_v3LocalPosition, _pOutError) ||
            !ReadOptionalQuat(*itTr, "rotation", oNode.m_qLocalRotation, _pOutError) ||
            !ReadOptionalVec3(*itTr, "scale", oNode.m_v3LocalScale, _pOutError))
        {
          return false;
        }
      }

      // MeshRenderer
      if (const auto itMr = itComps->find("MeshRenderer"); itMr != itComps->end())
      {
        if (!itMr->is_object())
        {
          SetError(_pOutError, "Prefab 'MeshRenderer' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::MeshRenderer);
        if (!ReadOptionalPathString(*itMr, "meshPath", oNode.m_sMeshPath, _pOutError) ||
            !ReadOptionalUInt64(*itMr, "meshAssetId", oNode.m_uMeshAssetId, _pOutError) ||
            !ReadOptionalPathString(*itMr, "materialPath", oNode.m_sMaterialPath, _pOutError) ||
            !ReadOptionalUInt64(*itMr, "materialAssetId", oNode.m_uMaterialAssetId, _pOutError) ||
            !ReadOptionalUInt32(*itMr, "layerMask", oNode.m_oMeshRenderer.m_uLayerMask, _pOutError) ||
            !ReadOptionalBool(*itMr, "visible", oNode.m_oMeshRenderer.m_bVisible, _pOutError) ||
            !ReadOptionalBool(*itMr, "castShadows", oNode.m_oMeshRenderer.m_bCastShadows, _pOutError) ||
            !ReadOptionalBool(*itMr, "receiveShadows", oNode.m_oMeshRenderer.m_bReceiveShadows, _pOutError))
        {
          return false;
        }
      }

      // SkinnedMeshRenderer
      if (const auto itSmr = itComps->find("SkinnedMeshRenderer"); itSmr != itComps->end())
      {
        if (!itSmr->is_object())
        {
          SetError(_pOutError, "Prefab 'SkinnedMeshRenderer' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::SkinnedMeshRenderer);
        if (!ReadOptionalPathString(*itSmr, "meshPath", oNode.m_sMeshPath, _pOutError) ||
            !ReadOptionalUInt64(*itSmr, "meshAssetId", oNode.m_uMeshAssetId, _pOutError) ||
            !ReadOptionalPathString(*itSmr, "materialPath", oNode.m_sMaterialPath, _pOutError) ||
            !ReadOptionalUInt64(*itSmr, "materialAssetId", oNode.m_uMaterialAssetId, _pOutError) ||
            !ReadOptionalPathString(*itSmr, "skeletonPath", oNode.m_sSkeletonPath, _pOutError) ||
            !ReadOptionalUInt64(*itSmr, "skeletonAssetId", oNode.m_uSkeletonAssetId, _pOutError) ||
            !ReadOptionalPathString(*itSmr, "animationClipPath", oNode.m_sAnimationClipPath, _pOutError) ||
            !ReadOptionalUInt64(*itSmr, "animationClipAssetId", oNode.m_uAnimationClipAssetId, _pOutError) ||
            !ReadOptionalFloat(*itSmr, "playbackTime", oNode.m_oSkinnedMeshRenderer.m_fPlaybackTime, _pOutError) ||
            !ReadOptionalFloat(*itSmr, "playbackSpeed", oNode.m_oSkinnedMeshRenderer.m_fPlaybackSpeed, _pOutError) ||
            !ReadOptionalUInt32(*itSmr, "layerMask", oNode.m_oSkinnedMeshRenderer.m_uLayerMask, _pOutError) ||
            !ReadOptionalUInt32(*itSmr, "jointCount", oNode.m_oSkinnedMeshRenderer.m_uJointCount, _pOutError) ||
            !ReadOptionalBool(*itSmr, "playing", oNode.m_oSkinnedMeshRenderer.m_bPlaying, _pOutError) ||
            !ReadOptionalBool(*itSmr, "loop", oNode.m_oSkinnedMeshRenderer.m_bLoop, _pOutError) ||
            !ReadOptionalBool(*itSmr, "visible", oNode.m_oSkinnedMeshRenderer.m_bVisible, _pOutError) ||
            !ReadOptionalBool(*itSmr, "castShadows", oNode.m_oSkinnedMeshRenderer.m_bCastShadows, _pOutError) ||
            !ReadOptionalBool(*itSmr, "receiveShadows", oNode.m_oSkinnedMeshRenderer.m_bReceiveShadows, _pOutError))
        {
          return false;
        }
      }

      // Light
      if (const auto itLight = itComps->find("Light"); itLight != itComps->end())
      {
        if (!itLight->is_object())
        {
          SetError(_pOutError, "Prefab 'Light' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::Light);
        if (const auto itType = itLight->find("type"); itType != itLight->end())
        {
          if (!itType->is_string())
          {
            SetError(_pOutError, "Prefab Light 'type' must be a string.");
            return false;
          }
          const std::string& rsType = itType->get_ref<const std::string&>();
          if (rsType == "directional")
          {
            oNode.m_oLight.m_eType = ELightType::Directional;
          }
          else if (rsType == "point")
          {
            oNode.m_oLight.m_eType = ELightType::Point;
          }
          else
          {
            SetError(_pOutError, "Prefab Light 'type' must be 'directional' or 'point'.");
            return false;
          }
        }
        if (!ReadOptionalVec3(*itLight, "color", oNode.m_oLight.m_v3Color, _pOutError) ||
            !ReadOptionalFloat(*itLight, "intensity", oNode.m_oLight.m_fIntensity, _pOutError) ||
            !ReadOptionalFloat(*itLight, "range", oNode.m_oLight.m_fRange, _pOutError) ||
            !ReadOptionalBool(*itLight, "enabled", oNode.m_oLight.m_bEnabled, _pOutError) ||
            !ReadOptionalBool(*itLight, "castShadows", oNode.m_oLight.m_bCastShadows, _pOutError))
        {
          return false;
        }
      }

      // RigidBody
      if (const auto itRb = itComps->find("RigidBody"); itRb != itComps->end())
      {
        if (!itRb->is_object())
        {
          SetError(_pOutError, "Prefab 'RigidBody' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::RigidBody);
        physics::SPhysicsBodyDesc& rDesc = oNode.m_oPhysicsBodyDesc;

        if (!ReadOptionalBool(*itRb, "syncToTransform", oNode.m_oRigidBody.m_bSyncToTransform, _pOutError) ||
            !ReadOptionalBool(*itRb, "syncFromTransform", oNode.m_oRigidBody.m_bSyncFromTransform, _pOutError) ||
            !ReadOptionalBool(*itRb, "interpolate", oNode.m_oRigidBody.m_bInterpolate, _pOutError) ||
            !ReadOptionalFloat(*itRb, "mass", rDesc.m_fMass, _pOutError) ||
            !ReadOptionalFloat(*itRb, "gravityScale", rDesc.m_fGravityScale, _pOutError) ||
            !ReadOptionalUInt32(*itRb, "flags", rDesc.m_uFlags, _pOutError) ||
            !ReadOptionalVec3(*itRb, "linearVelocity", rDesc.m_v3LinearVelocity, _pOutError) ||
            !ReadOptionalVec3(*itRb, "angularVelocity", rDesc.m_v3AngularVelocity, _pOutError))
        {
          return false;
        }

        if (const auto itBt = itRb->find("bodyType"); itBt != itRb->end())
        {
          if (!itBt->is_string() ||
              !TryParseBodyType(itBt->get_ref<const std::string&>(), rDesc.m_eType))
          {
            SetError(_pOutError, "Invalid RigidBody 'bodyType'.");
            return false;
          }
        }

        if (const auto itShape = itRb->find("shape"); itShape != itRb->end() && itShape->is_object())
        {
          if (const auto itSt = itShape->find("type"); itSt != itShape->end())
          {
            if (!itSt->is_string() ||
                !TryParseShapeType(itSt->get_ref<const std::string&>(), rDesc.m_oShape.m_eType))
            {
              SetError(_pOutError, "Invalid RigidBody shape 'type'.");
              return false;
            }
          }
          if (!ReadOptionalVec3(*itShape, "localOffset", rDesc.m_oShape.m_v3LocalOffset, _pOutError) ||
              !ReadOptionalFloat(*itShape, "radius", rDesc.m_oShape.m_fRadius, _pOutError) ||
              !ReadOptionalVec3(*itShape, "halfExtents", rDesc.m_oShape.m_v3HalfExtents, _pOutError))
          {
            return false;
          }
        }

        if (const auto itMat = itRb->find("material"); itMat != itRb->end() && itMat->is_object())
        {
          if (!ReadOptionalFloat(*itMat, "friction", rDesc.m_oMaterial.m_fFriction, _pOutError) ||
              !ReadOptionalFloat(*itMat, "restitution", rDesc.m_oMaterial.m_fRestitution, _pOutError) ||
              !ReadOptionalFloat(*itMat, "linearDamping", rDesc.m_oMaterial.m_fLinearDamping, _pOutError) ||
              !ReadOptionalFloat(*itMat, "angularDamping", rDesc.m_oMaterial.m_fAngularDamping, _pOutError))
          {
            return false;
          }
        }

        if (const auto itFilter = itRb->find("filter"); itFilter != itRb->end() && itFilter->is_object())
        {
          if (!ReadOptionalUInt32(*itFilter, "layer", rDesc.m_oFilter.m_uCategoryBits, _pOutError) ||
              !ReadOptionalUInt32(*itFilter, "mask", rDesc.m_oFilter.m_uMaskBits, _pOutError))
          {
            return false;
          }
        }

        if (const auto itVerts = itRb->find("convexHullVertices");
            itVerts != itRb->end() && itVerts->is_array())
        {
          oNode.m_vctConvexHullVertices.reserve(itVerts->size());
          for (const Json& roV : *itVerts)
          {
            core::math::Vec3 v3Pos = core::math::Vec3::Zero();
            if (!ReadVec3Value(roV, "convexHullVertices", v3Pos, _pOutError))
            {
              return false;
            }
            oNode.m_vctConvexHullVertices.push_back(v3Pos);
          }
        }
      }

      // Legacy ParticleEmitter
      if (const auto itEm = itComps->find("ParticleEmitter"); itEm != itComps->end())
      {
        if (!itEm->is_object())
        {
          SetError(_pOutError, "Prefab 'ParticleEmitter' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::ParticleEmitter);
        if (!ReadOptionalPathString(*itEm, "psyPath", oNode.m_sPsyPath, _pOutError) ||
            !ReadOptionalUInt64(*itEm, "psyAssetId", oNode.m_uPsyAssetId, _pOutError) ||
            !ReadOptionalFloat(*itEm, "emissionRateScale", oNode.m_oParticleEmitter.m_fEmissionRateScale, _pOutError) ||
            !ReadOptionalBool(*itEm, "playing", oNode.m_oParticleEmitter.m_bPlaying, _pOutError) ||
            !ReadOptionalBool(*itEm, "looping", oNode.m_oParticleEmitter.m_bLooping, _pOutError))
        {
          return false;
        }
        oNode.m_oParticleEmitter.m_uPsyAssetId = oNode.m_uPsyAssetId;
      }

      // PSY ParticleSystemComponent
      if (const auto itPsy = itComps->find("PsyParticleSystem"); itPsy != itComps->end())
      {
        if (!itPsy->is_object())
        {
          SetError(_pOutError, "Prefab 'PsyParticleSystem' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::PsyParticleSystem);
        if (!ReadOptionalPathString(*itPsy, "psyPath", oNode.m_sPsyPath, _pOutError) ||
            !ReadOptionalUInt64(*itPsy, "psyAssetId", oNode.m_uPsyAssetId, _pOutError) ||
            !ReadOptionalUInt64(*itPsy, "seed", oNode.m_oPsyComponent.m_uSeed, _pOutError) ||
            !ReadOptionalFloat(*itPsy, "timeScale", oNode.m_oPsyComponent.m_fTimeScale, _pOutError) ||
            !ReadOptionalBool(*itPsy, "useCustomSeed", oNode.m_oPsyComponent.m_bUseCustomSeed, _pOutError) ||
            !ReadOptionalBool(*itPsy, "playOnAwake", oNode.m_oPsyComponent.m_bPlayOnAwake, _pOutError) ||
            !ReadOptionalBool(*itPsy, "autoDestroy", oNode.m_oPsyComponent.m_bAutoDestroy, _pOutError) ||
            !ReadOptionalBool(*itPsy, "debugDrawBounds", oNode.m_oPsyComponent.m_bDebugDrawBounds, _pOutError) ||
            !ReadOptionalBool(*itPsy, "debugDrawEmitters", oNode.m_oPsyComponent.m_bDebugDrawEmitters, _pOutError))
        {
          return false;
        }

        if (const auto itBb = itPsy->find("blackboard"); itBb != itPsy->end() && itBb->is_array())
        {
          for (const Json& roEntry : *itBb)
          {
            if (!roEntry.is_object())
            {
              continue;
            }
            uint32_t uParamId = 0u;
            uint32_t uTypeRaw = 0u;
            if (!ReadOptionalUInt32(roEntry, "id", uParamId, _pOutError) ||
                !ReadOptionalUInt32(roEntry, "type", uTypeRaw, _pOutError))
            {
              return false;
            }
            const auto itBits = roEntry.find("bits");
            if (itBits == roEntry.end() || !itBits->is_array() || itBits->size() != 4u)
            {
              continue;
            }
            uint32_t auBits[4]{0u, 0u, 0u, 0u};
            for (uint32_t uB = 0u; uB < 4u; ++uB)
            {
              if (!ReadUInt32Value((*itBits)[uB], "bits", auBits[uB], _pOutError))
              {
                return false;
              }
            }

            const auto eBbType = static_cast<psy::EBlackboardValueType>(uTypeRaw);
            switch (eBbType)
            {
              case psy::EBlackboardValueType::Float:
              {
                float fVal = 0.0f;
                std::memcpy(&fVal, &auBits[0u], sizeof(float));
                (void)oNode.m_oPsyComponent.m_oBlackboardOverrides.SetFloat(uParamId, fVal);
                break;
              }
              case psy::EBlackboardValueType::Vec2:
              {
                core::math::Vec2 v2Val{};
                std::memcpy(&v2Val.m_fX, &auBits[0u], sizeof(float));
                std::memcpy(&v2Val.m_fY, &auBits[1u], sizeof(float));
                (void)oNode.m_oPsyComponent.m_oBlackboardOverrides.SetVec2(uParamId, v2Val);
                break;
              }
              case psy::EBlackboardValueType::Vec3:
              {
                core::math::Vec3 v3Val{};
                std::memcpy(&v3Val.m_fX, &auBits[0u], sizeof(float));
                std::memcpy(&v3Val.m_fY, &auBits[1u], sizeof(float));
                std::memcpy(&v3Val.m_fZ, &auBits[2u], sizeof(float));
                (void)oNode.m_oPsyComponent.m_oBlackboardOverrides.SetVec3(uParamId, v3Val);
                break;
              }
              case psy::EBlackboardValueType::Vec4:
              {
                core::math::Vec4 v4Val{};
                std::memcpy(&v4Val.m_fX, &auBits[0u], sizeof(float));
                std::memcpy(&v4Val.m_fY, &auBits[1u], sizeof(float));
                std::memcpy(&v4Val.m_fZ, &auBits[2u], sizeof(float));
                std::memcpy(&v4Val.m_fW, &auBits[3u], sizeof(float));
                (void)oNode.m_oPsyComponent.m_oBlackboardOverrides.SetVec4(uParamId, v4Val);
                break;
              }
              case psy::EBlackboardValueType::UInt32:
              {
                (void)oNode.m_oPsyComponent.m_oBlackboardOverrides.SetUInt(uParamId, auBits[0u]);
                break;
              }
            }
          }
        }
      }

      // AudioSource
      if (const auto itAs = itComps->find("AudioSource"); itAs != itComps->end())
      {
        if (!itAs->is_object())
        {
          SetError(_pOutError, "Prefab 'AudioSource' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::AudioSource);
        uint32_t uBus = oNode.m_oAudioSource.m_uBus;
        uint32_t uAtten = oNode.m_oAudioSource.m_uAttenuationModel;
        if (!ReadOptionalPathString(*itAs, "clipPath", oNode.m_sAudioClipPath, _pOutError) ||
            !ReadOptionalUInt64(*itAs, "clipAssetId", oNode.m_oAudioSource.m_uClipAssetId, _pOutError) ||
            !ReadOptionalFloat(*itAs, "volume", oNode.m_oAudioSource.m_fVolume, _pOutError) ||
            !ReadOptionalFloat(*itAs, "pitch", oNode.m_oAudioSource.m_fPitch, _pOutError) ||
            !ReadOptionalFloat(*itAs, "minDistance", oNode.m_oAudioSource.m_fMinDistance, _pOutError) ||
            !ReadOptionalFloat(*itAs, "maxDistance", oNode.m_oAudioSource.m_fMaxDistance, _pOutError) ||
            !ReadOptionalBool(*itAs, "looping", oNode.m_oAudioSource.m_bLooping, _pOutError) ||
            !ReadOptionalBool(*itAs, "spatialized", oNode.m_oAudioSource.m_bSpatialized, _pOutError) ||
            !ReadOptionalBool(*itAs, "playOnAwake", oNode.m_oAudioSource.m_bPlayOnAwake, _pOutError) ||
            !ReadOptionalUInt32(*itAs, "bus", uBus, _pOutError) ||
            !ReadOptionalUInt32(*itAs, "attenuationModel", uAtten, _pOutError) ||
            !ReadOptionalBool(*itAs, "streaming", oNode.m_oAudioSource.m_bStreaming, _pOutError) ||
            !ReadOptionalBool(*itAs, "persistentAcrossScenes", oNode.m_oAudioSource.m_bPersistentAcrossScenes, _pOutError) ||
            !ReadOptionalBool(*itAs, "enableHrtf", oNode.m_oAudioSource.m_bEnableHrtf, _pOutError))
        {
          return false;
        }
        oNode.m_oAudioSource.m_uBus = static_cast<uint8_t>(uBus);
        oNode.m_oAudioSource.m_uAttenuationModel = static_cast<uint8_t>(uAtten);
      }

      // AudioListener
      if (const auto itAl = itComps->find("AudioListener"); itAl != itComps->end())
      {
        if (!itAl->is_object())
        {
          SetError(_pOutError, "Prefab 'AudioListener' component must be an object.");
          return false;
        }
        oNode.m_uComponentMask |= ToPrefabMask(EPrefabComponentMask::AudioListener);
        if (!ReadOptionalFloat(*itAl, "masterVolume", oNode.m_oAudioListener.m_fMasterVolume, _pOutError) ||
            !ReadOptionalBool(*itAl, "active", oNode.m_oAudioListener.m_bActive, _pOutError))
        {
          return false;
        }
      }
    }

    // Custom reflected components
    if (const auto itCustom = roNodeJson.find("customComponents");
        itCustom != roNodeJson.end() && itCustom->is_array())
    {
      for (const Json& roBlobJson : *itCustom)
      {
        if (!roBlobJson.is_object())
        {
          SetError(_pOutError, "Prefab custom component entry must be an object.");
          return false;
        }

        const auto itName = roBlobJson.find("name");
        const auto itBytes = roBlobJson.find("rawBytes");
        if (itName == roBlobJson.end() || !itName->is_string() ||
            itBytes == roBlobJson.end() || !itBytes->is_array())
        {
          SetError(_pOutError, "Prefab custom component requires 'name' string and 'rawBytes' array.");
          return false;
        }

        SPrefabCustomComponentBlob oBlob{};
        oBlob.m_sComponentName = itName->get_ref<const std::string&>();
        oBlob.m_vctRawBytes.reserve(itBytes->size());
        for (const Json& roByte : *itBytes)
        {
          uint32_t uByteVal = 0u;
          if (!ReadUInt32Value(roByte, "rawBytes", uByteVal, _pOutError) || uByteVal > 255u)
          {
            SetError(_pOutError, "Prefab custom component 'rawBytes' values must be in [0, 255].");
            return false;
          }
          oBlob.m_vctRawBytes.push_back(static_cast<uint8_t>(uByteVal));
        }

        if (const auto itRemaps = roBlobJson.find("entityRemaps");
            itRemaps != roBlobJson.end() && itRemaps->is_array())
        {
          for (const Json& roR : *itRemaps)
          {
            if (!roR.is_object())
            {
              continue;
            }
            SPrefabEntityFieldRemap oRemap{};
            if (!ReadOptionalUInt32(roR, "byteOffset", oRemap.m_uByteOffset, _pOutError) ||
                !ReadOptionalInt32(roR, "targetNodeIndex", oRemap.m_iTargetNodeIndex, _pOutError))
            {
              return false;
            }
            oBlob.m_vctEntityRemaps.push_back(oRemap);
          }
        }

        oNode.m_vctCustomComponents.push_back(std::move(oBlob));
      }
    }

    oParsed.m_vctNodes.push_back(std::move(oNode));
  }

  if (!oParsed.Validate(_pOutError))
  {
    return false;
  }

  if (_pAssetManager != nullptr)
  {
    (void)oParsed.ResolveAssetHandles(*_pAssetManager, true, false, nullptr);
  }

  _rOutPrefab = std::move(oParsed);
  ClearError(_pOutError);
  return true;
}

bool CPrefabLoader::SaveToFile(
    std::string_view _svFilePath,
    const CPrefabAsset& _roPrefab,
    bool _bPrettyPrint,
    std::string* _pOutError)
{
  if (_svFilePath.empty())
  {
    SetError(_pOutError, "Prefab output file path is empty.");
    return false;
  }

  std::string sJsonText;
  if (!SerializeToJsonString(_roPrefab, sJsonText, _bPrettyPrint, _pOutError))
  {
    return false;
  }

  const std::string sPath(_svFilePath);
  std::ofstream oFile(sPath, std::ios::binary | std::ios::trunc);
  if (!oFile.is_open())
  {
    SetError(_pOutError, "Failed to open prefab file for writing: " + sPath);
    return false;
  }

  oFile.write(sJsonText.data(), static_cast<std::streamsize>(sJsonText.size()));
  oFile.put('\n');
  if (!oFile.good())
  {
    SetError(_pOutError, "Failed while writing prefab file: " + sPath);
    return false;
  }

  ClearError(_pOutError);
  return true;
}

} // namespace scene
