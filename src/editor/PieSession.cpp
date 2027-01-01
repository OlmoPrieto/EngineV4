#include "editor/PieSession.h"

#include "assets/AssetManager.h"
#include "audio/AudioEcsSystem.h"
#include "audio/IAudioBackend.h"
#include "core/math/Vec3.h"
#include "input/InputSystem.h"
#include "physics/PhysicsWorld.h"
#include "psy/ParticleSystemComponent.h"
#include "psy/PsyClock.h"
#include "scene/PrefabAsset.h"
#include "scene/SceneSerializer.h"
#include "scene/Transform.h"

#include <cmath>
#include <string>
#include <vector>

namespace editor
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

void ClearError(std::string* _pOutError)
{
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
}

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _rv3) noexcept
{
  return std::isfinite(_rv3.m_fX) &&
         std::isfinite(_rv3.m_fY) &&
         std::isfinite(_rv3.m_fZ);
}

void SwitchInputToGameplay(input::CInputSystem* _pInputSystem) noexcept
{
  if (_pInputSystem == nullptr)
  {
    return;
  }

  _pInputSystem->ResetAllPhysicalStates();
  (void)_pInputSystem->PopContext("Editor");
  (void)_pInputSystem->PopContext("Paused");
  (void)_pInputSystem->PopContext("Menu");
  (void)_pInputSystem->PushContext("Gameplay");
}

void SwitchInputToEditor(input::CInputSystem* _pInputSystem) noexcept
{
  if (_pInputSystem == nullptr)
  {
    return;
  }

  (void)_pInputSystem->PopContext("Paused");
  (void)_pInputSystem->PopContext("Menu");
  (void)_pInputSystem->PopContext("Gameplay");
  _pInputSystem->ResetAllPhysicalStates();
  (void)_pInputSystem->PushContext("Editor");
}

} // namespace

void CPieSession::SetViewportDimensions(
    int32_t _iWidth,
    int32_t _iHeight,
    const render::SafeAreaInsets& _roSafeArea) noexcept
{
  m_iViewportWidth = (_iWidth > 0) ? _iWidth : 1;
  m_iViewportHeight = (_iHeight > 0) ? _iHeight : 1;
  m_oSafeAreaInsets = _roSafeArea;
}

SPieGameContext CPieSession::MakeGameContext(ecs::CRegistry& _rRegistry) const noexcept
{
  SPieGameContext oContext{};
  oContext.m_pRegistry = &_rRegistry;
  oContext.m_oSubsystems = m_oSubsystems;
  oContext.m_iViewportWidth = m_iViewportWidth;
  oContext.m_iViewportHeight = m_iViewportHeight;
  oContext.m_oSafeAreaInsets = m_oSafeAreaInsets;
  return oContext;
}

void CPieSession::StopSimulationSubsystems(ecs::CRegistry& _rRegistry) noexcept
{
  // 1. Stop and reclaim all simulation audio voices.
  if (m_oSubsystems.m_pAudioEcsSystem != nullptr)
  {
    (void)m_oSubsystems.m_pAudioEcsSystem->StopAllLevelVoices(_rRegistry, true);
    (void)m_oSubsystems.m_pAudioEcsSystem->ReleaseAllTrackedVoices();
  }
  if (m_oSubsystems.m_pAudioBackend != nullptr)
  {
    (void)m_oSubsystems.m_pAudioBackend->StopLevelSources(true);
  }

  // 2. Release all runtime PSY particle instances.
  if (m_oSubsystems.m_pPsyEcsSystem != nullptr && m_oSubsystems.m_pPsyEcsSystem->IsInitialized())
  {
    auto oPsyView = _rRegistry.View<psy::ParticleSystemComponent>();
    for (auto&& [hEntity, rPsyComp] : oPsyView)
    {
      (void)rPsyComp;
      (void)m_oSubsystems.m_pPsyEcsSystem->ReleaseInstance(_rRegistry, hEntity);
    }
    m_oSubsystems.m_pPsyEcsSystem->GetPool().ClearActive();
  }

  // 3. Clear physics simulation bodies and broadphase state.
  if (m_oSubsystems.m_pPhysicsWorld != nullptr)
  {
    m_oSubsystems.m_pPhysicsWorld->Clear();
  }
}

bool CPieSession::StartPlay(
    ecs::CRegistry& _rRegistry,
    CEditorState* _pEditorState,
    std::string* _pOutError)
{
  if (m_eState != EPieState::Stopped)
  {
    SetError(_pOutError, "PIE session is already active.");
    return false;
  }

  // Record the pre-play selected entity ordinal in slot order for exact selection restore.
  m_iPrePlaySelectedOrdinal = -1;
  if (_pEditorState != nullptr && _pEditorState->HasSelection())
  {
    const ecs::Entity hSelected = _pEditorState->GetSelectedEntity();
    std::vector<ecs::Entity> vctAlive;
    _rRegistry.GetAliveEntities(vctAlive);
    for (size_t uIdx = 0u; uIdx < vctAlive.size(); ++uIdx)
    {
      if (vctAlive[uIdx] == hSelected)
      {
        m_iPrePlaySelectedOrdinal = static_cast<int32_t>(uIdx);
        break;
      }
    }
  }

  // Capture an in-memory JSON snapshot of the edit-time ECS registry via CSceneSerializer.
  scene::SSceneSerializeOptions oSerializeOpts{};
  oSerializeOpts.m_pAssetManager = m_oSubsystems.m_pAssetManager;
  oSerializeOpts.m_sSceneName = "PIE_Snapshot";
  oSerializeOpts.m_bPrettyPrint = false;

  std::string sSnapshotJson;
  if (!scene::CSceneSerializer::SerializeToJsonString(
          _rRegistry, sSnapshotJson, oSerializeOpts, _pOutError))
  {
    m_iPrePlaySelectedOrdinal = -1;
    return false;
  }

  m_sEditorSnapshotJson = std::move(sSnapshotJson);
  m_fFixedAccumulatorSeconds = 0.0f;
  m_uSimulatedTicks = 0ull;
  m_eState = EPieState::Playing;

  // Switch input system from Editor context to Gameplay context cleanly.
  SwitchInputToGameplay(m_oSubsystems.m_pInputSystem);

  // Notify optional decoupled game hook (F7-05a CGameAppHost).
  if (m_pGameHook != nullptr)
  {
    const SPieGameContext oContext = MakeGameContext(_rRegistry);
    if (!m_pGameHook->OnPieStart(oContext, _pOutError))
    {
      StopSimulationSubsystems(_rRegistry);
      SwitchInputToEditor(m_oSubsystems.m_pInputSystem);

      scene::SSceneDeserializeOptions oRollbackOpts{};
      oRollbackOpts.m_pAssetManager = m_oSubsystems.m_pAssetManager;
      oRollbackOpts.m_bLoadReferencedAssets = true;
      oRollbackOpts.m_bFailOnMissingAssets = false;
      oRollbackOpts.m_bClearRegistryBeforeLoad = true;
      oRollbackOpts.m_bUpdateWorldTransforms = true;
      oRollbackOpts.m_bPreserveRuntimeHandles = false;
      (void)scene::CSceneSerializer::DeserializeFromJsonString(
          m_sEditorSnapshotJson, _rRegistry, oRollbackOpts, nullptr, nullptr);

      m_sEditorSnapshotJson.clear();
      m_iPrePlaySelectedOrdinal = -1;
      m_eState = EPieState::Stopped;
      return false;
    }
  }

  ClearError(_pOutError);
  return true;
}

bool CPieSession::SetPaused(ecs::CRegistry& _rRegistry, bool _bPaused) noexcept
{
  if (m_eState == EPieState::Stopped)
  {
    return false;
  }

  const bool bWasPaused = (m_eState == EPieState::Paused);
  if (bWasPaused == _bPaused)
  {
    return true;
  }

  m_eState = _bPaused ? EPieState::Paused : EPieState::Playing;

  if (m_oSubsystems.m_pInputSystem != nullptr)
  {
    if (_bPaused)
    {
      (void)m_oSubsystems.m_pInputSystem->PushContext("Paused");
    }
    else
    {
      (void)m_oSubsystems.m_pInputSystem->PopContext("Paused");
    }
  }

  if (m_pGameHook != nullptr)
  {
    m_pGameHook->OnPiePauseChanged(MakeGameContext(_rRegistry), _bPaused);
  }

  return true;
}

void CPieSession::StepSingleFrame(ecs::CRegistry& _rRegistry, float _fStepSeconds)
{
  if (m_eState != EPieState::Paused)
  {
    return;
  }

  const float fStepDt = (_fStepSeconds > 0.0f && std::isfinite(_fStepSeconds))
                            ? _fStepSeconds
                            : ((m_oConfig.m_fFixedTimestepSeconds > 0.0f)
                                   ? m_oConfig.m_fFixedTimestepSeconds
                                   : (1.0f / 60.0f));

  m_eState = EPieState::Playing;
  Tick(_rRegistry, fStepDt);
  m_eState = EPieState::Paused;
}

void CPieSession::Tick(ecs::CRegistry& _rRegistry, float _fDeltaSeconds)
{
  if (m_eState != EPieState::Playing)
  {
    return;
  }

  float fClampedDt = (std::isfinite(_fDeltaSeconds) && _fDeltaSeconds > 0.0f)
                         ? _fDeltaSeconds
                         : 0.0f;
  const float fMaxDt = (m_oConfig.m_fMaxFrameDeltaSeconds > 0.0f)
                           ? m_oConfig.m_fMaxFrameDeltaSeconds
                           : 0.1f;
  if (fClampedDt > fMaxDt)
  {
    fClampedDt = fMaxDt;
  }

  const float fFixedDt = (m_oConfig.m_fFixedTimestepSeconds > 0.0f)
                             ? m_oConfig.m_fFixedTimestepSeconds
                             : (1.0f / 60.0f);
  const uint32_t uMaxSubSteps =
      (m_oConfig.m_uMaxFixedSubSteps > 0u) ? m_oConfig.m_uMaxFixedSubSteps : 1u;

  const SPieGameContext oContext = MakeGameContext(_rRegistry);

  // 1. Update input system for this simulation frame.
  if (m_oSubsystems.m_pInputSystem != nullptr)
  {
    m_oSubsystems.m_pInputSystem->Update(fClampedDt);
  }

  // 2. Fixed-timestep simulation loop (physics + game hook fixed update).
  m_fFixedAccumulatorSeconds += fClampedDt;
  uint32_t uSubSteps = 0u;
  while (m_fFixedAccumulatorSeconds >= fFixedDt && uSubSteps < uMaxSubSteps)
  {
    if (m_oSubsystems.m_pPhysicsWorld != nullptr)
    {
      m_oSubsystems.m_pPhysicsWorld->SyncFromECS(_rRegistry);
      m_oSubsystems.m_pPhysicsWorld->StepFixed(fFixedDt);
      m_oSubsystems.m_pPhysicsWorld->SyncToECS(_rRegistry, false);
    }

    if (m_pGameHook != nullptr)
    {
      m_pGameHook->OnPieFixedUpdate(oContext, fFixedDt);
    }

    m_fFixedAccumulatorSeconds -= fFixedDt;
    ++uSubSteps;
  }

  // Prevent unbounded accumulator growth when clamping substeps.
  if (uSubSteps >= uMaxSubSteps && m_fFixedAccumulatorSeconds > fFixedDt)
  {
    m_fFixedAccumulatorSeconds = 0.0f;
  }

  // 3. Variable-timestep gameplay update.
  if (m_pGameHook != nullptr)
  {
    m_pGameHook->OnPieUpdate(oContext, fClampedDt);
  }

  // 4. Propagate ECS Transform hierarchy world matrices.
  {
    scene::CTransformHierarchy oHierarchy;
    oHierarchy.UpdateWorldTransforms(_rRegistry);
  }

  // 5. Tick PSY particle system.
  if (m_oSubsystems.m_pPsyEcsSystem != nullptr && m_oSubsystems.m_pPsyEcsSystem->IsInitialized())
  {
    const psy::SPsyFrameTime oFrameTime = psy::SPsyFrameTime::Uniform(fClampedDt);
    m_oSubsystems.m_pPsyEcsSystem->Tick(
        _rRegistry, oFrameTime, nullptr, nullptr, m_oSubsystems.m_pJobSystem);
  }

  // 6. Tick spatial audio ECS synchronization.
  if (m_oSubsystems.m_pAudioEcsSystem != nullptr &&
      m_oSubsystems.m_pAudioEcsSystem->IsInitialized())
  {
    (void)m_oSubsystems.m_pAudioEcsSystem->Tick(_rRegistry, fClampedDt);
  }

  // 7. Render in-game HUD UI inside editor viewport.
  if (m_pGameHook != nullptr)
  {
    m_pGameHook->OnPieRenderUI(oContext);
  }

  ++m_uSimulatedTicks;
}

bool CPieSession::StopPlay(
    ecs::CRegistry& _rRegistry,
    CEditorState* _pEditorState,
    std::string* _pOutError)
{
  if (m_eState == EPieState::Stopped)
  {
    SetError(_pOutError, "PIE session is not active.");
    return false;
  }

  // 1. Notify game hook so it can tear down gameplay state cleanly.
  if (m_pGameHook != nullptr)
  {
    m_pGameHook->OnPieStop(MakeGameContext(_rRegistry));
  }

  // 2. Stop simulation audio voices, clear PSY particle instances, and clear physics world.
  StopSimulationSubsystems(_rRegistry);

  // 3. Restore InputSystem context stack back to Editor with clean physical states.
  SwitchInputToEditor(m_oSubsystems.m_pInputSystem);

  // 4. Restore exact pre-play ECS registry snapshot.
  scene::SSceneDeserializeOptions oDeserOpts{};
  oDeserOpts.m_pAssetManager = m_oSubsystems.m_pAssetManager;
  oDeserOpts.m_bLoadReferencedAssets = true;
  oDeserOpts.m_bFailOnMissingAssets = false;
  oDeserOpts.m_bClearRegistryBeforeLoad = true;
  oDeserOpts.m_bUpdateWorldTransforms = true;
  oDeserOpts.m_bPreserveRuntimeHandles = false;

  scene::SSceneDeserializeResult oDeserResult{};
  const bool bRestored = scene::CSceneSerializer::DeserializeFromJsonString(
      m_sEditorSnapshotJson, _rRegistry, oDeserOpts, &oDeserResult, _pOutError);

  // 5. Restore pre-play editor entity selection if applicable.
  if (_pEditorState != nullptr)
  {
    if (bRestored &&
        m_iPrePlaySelectedOrdinal >= 0 &&
        static_cast<size_t>(m_iPrePlaySelectedOrdinal) < oDeserResult.m_vctCreatedEntities.size())
    {
      _pEditorState->SelectEntity(
          oDeserResult.m_vctCreatedEntities[static_cast<size_t>(m_iPrePlaySelectedOrdinal)]);
    }
    else
    {
      _pEditorState->ClearSelection();
    }
  }

  m_eState = EPieState::Stopped;
  m_fFixedAccumulatorSeconds = 0.0f;
  m_iPrePlaySelectedOrdinal = -1;
  m_sEditorSnapshotJson.clear();

  if (bRestored)
  {
    ClearError(_pOutError);
  }
  return bRestored;
}

ecs::Entity CPieSession::InstantiatePrefabFromViewportDrop(
    ecs::CRegistry& _rRegistry,
    assets::CAssetManager& _rAssetManager,
    std::string_view _svPrefabVirtualPath,
    const SRay& _roViewportRay,
    float _fFallbackDistance,
    physics::CPhysicsWorld* _pPhysicsWorld,
    CEditorState* _pEditorState,
    std::string* _pOutError)
{
  if (_svPrefabVirtualPath.empty())
  {
    SetError(_pOutError, "Prefab virtual path is empty.");
    return ecs::Entity::Invalid();
  }

  if (!IsFiniteVec3(_roViewportRay.m_v3Origin) || !IsFiniteVec3(_roViewportRay.m_v3Direction))
  {
    SetError(_pOutError, "Viewport drop ray contains non-finite values.");
    return ecs::Entity::Invalid();
  }

  const float fDirLenSq = core::math::LengthSquared(_roViewportRay.m_v3Direction);
  if (fDirLenSq <= 1.0e-12f)
  {
    SetError(_pOutError, "Viewport drop ray has zero direction.");
    return ecs::Entity::Invalid();
  }

  const core::math::Vec3 v3RayDir = _roViewportRay.m_v3Direction * (1.0f / std::sqrt(fDirLenSq));
  SRay oNormalizedRay{};
  oNormalizedRay.m_v3Origin = _roViewportRay.m_v3Origin;
  oNormalizedRay.m_v3Direction = v3RayDir;

  // Lookup or load prefab asset via CAssetManager.
  scene::PrefabHandle hPrefab = _rAssetManager.FindHandle<scene::CPrefabAsset>(_svPrefabVirtualPath);
  if (!hPrefab.IsValid())
  {
    assets::EAssetLoadStatus eStatus = assets::EAssetLoadStatus::Success;
    hPrefab = _rAssetManager.Load<scene::CPrefabAsset>(_svPrefabVirtualPath, &eStatus);
  }

  if (!hPrefab.IsValid())
  {
    SetError(
        _pOutError,
        std::string("Failed to load prefab asset: '") + std::string(_svPrefabVirtualPath) + "'.");
    return ecs::Entity::Invalid();
  }

  const scene::CPrefabAsset* pPrefab = _rAssetManager.Get(hPrefab);
  if (pPrefab == nullptr || pPrefab->IsEmpty())
  {
    SetError(_pOutError, "Loaded prefab asset is null or empty.");
    return ecs::Entity::Invalid();
  }

  // Resolve 3D drop position:
  // 1) Raycast against existing scene geometry AABBs.
  // 2) Intersect ground plane Y = 0 in front of camera.
  // 3) Fallback along ray at _fFallbackDistance.
  core::math::Vec3 v3DropPosition = core::math::Vec3::Zero();
  const SRaycastHit oPickHit = PickEntityByRay(_rRegistry, oNormalizedRay, &_rAssetManager);
  if (oPickHit.m_bHit)
  {
    v3DropPosition = oPickHit.m_v3Point;
  }
  else
  {
    bool bHitGround = false;
    if (std::fabs(v3RayDir.m_fY) > 1.0e-5f)
    {
      const float fPlaneT = -oNormalizedRay.m_v3Origin.m_fY / v3RayDir.m_fY;
      if (fPlaneT > 0.0f && fPlaneT <= 1000.0f)
      {
        v3DropPosition = oNormalizedRay.m_v3Origin + v3RayDir * fPlaneT;
        bHitGround = true;
      }
    }

    if (!bHitGround)
    {
      const float fDist = (_fFallbackDistance > 0.0f && std::isfinite(_fFallbackDistance))
                              ? _fFallbackDistance
                              : 6.0f;
      v3DropPosition = oNormalizedRay.m_v3Origin + v3RayDir * fDist;
    }
  }

  scene::SPrefabSpawnDesc oSpawnDesc{};
  oSpawnDesc.m_v3RootPosition = v3DropPosition;
  oSpawnDesc.m_bOverrideRootPosition = true;
  oSpawnDesc.m_bUpdateWorldTransforms = true;

  scene::SPrefabSpawnResult oSpawnResult{};
  const ecs::Entity hRoot = pPrefab->SpawnImmediate(
      _rRegistry, oSpawnDesc, &_rAssetManager, _pPhysicsWorld, &oSpawnResult);
  if (!hRoot.IsValid())
  {
    SetError(_pOutError, "Failed to instantiate prefab into scene registry.");
    return ecs::Entity::Invalid();
  }

  if (_pEditorState != nullptr)
  {
    _pEditorState->SelectEntity(hRoot);
  }

  ClearError(_pOutError);
  return hRoot;
}

} // namespace editor
