#pragma once

#include "assets/AssetTypes.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "game/GameManifest.h"
#include "game/GameStateMachine.h"
#include "scene/SceneSerializer.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace game
{

// Lifecycle phase of an immediate or asynchronous scene transition (F7-05b).
enum class ESceneLoadPhase : uint8_t
{
  Idle = 0u,
  UnloadingPrevious,
  PreloadingAssetsAsync,
  DeserializingScene,
  FinalizingSubsystems,
  Failed
};

// Optional binary scene codec bridge enabling F8-01b cooked .sceneb loading transparently
// without modifying CSceneManager or game code (shipping builds compile out JSON CSceneSerializer).
class ISceneBinaryLoaderHook
{
public:
  virtual ~ISceneBinaryLoaderHook() noexcept = default;

  [[nodiscard]] virtual bool CanLoadCookedScene(
      std::string_view _svCookedVirtualPath,
      const assets::CAssetManager* _pAssetManager) const noexcept = 0;

  [[nodiscard]] virtual bool DeserializeCookedScene(
      std::string_view _svCookedVirtualPath,
      ecs::CRegistry& _rRegistry,
      assets::CAssetManager* _pAssetManager,
      scene::SSceneDeserializeResult* _pOutResult,
      std::string* _pOutError) const = 0;
};

// Configuration for CSceneManager asynchronous uploads and built-in HUD loading screen.
struct SSceneManagerConfig
{
  uint32_t m_uMaxGpuUploadsPerFrame = 8u;
  bool m_bPreferCookedBinaryScenes = true; // Resolves ".sceneb" via ISceneBinaryLoaderHook when available
  bool m_bRenderDefaultLoadingScreen = true;
};

// Telemetry & leak-verification counters captured across scene unloads and transitions.
struct SSceneTransitionStats
{
  uint32_t m_uCompletedTransitions = 0u;
  uint32_t m_uLastUnloadedEntities = 0u;
  uint32_t m_uLastClearedPhysicsBodies = 0u;
  uint32_t m_uLastReleasedParticleInstances = 0u;
  uint32_t m_uLastStoppedLevelVoices = 0u;
  uint32_t m_uLastLoadedEntities = 0u;
};

// Deterministic Scene Loader, Unloader & Asynchronous Transition Manager (F7-05b).
//
// Invariants:
// - Deterministic Zero-Residue Teardown (UnloadActiveScene):
//   Before loading or clearing a level, executes in strict dependency order:
//     1. Stops & destroys all level-scoped audio voices (CAudioEcsSystem::StopAllLevelVoices + StopLevelSources).
//     2. Releases all active particle runtime instances (psy::CParticleSystemEcsSystem).
//     3. Clears all rigid bodies and broadphase proxies in physics::CPhysicsWorld.
//     4. Clears any pending ecs::CCommandBuffer commands and clears ecs::CRegistry entities/pools.
//   Guarantees 0 orphan entities, 0 residual physics bodies, 0 lingering particle instances, and
//   0 leaked level voices across arbitrarily many consecutive scene transitions.
// - Transparent Source (.scene) -> Cooked Binary (.sceneb) Resolution:
//   Abstracts scene paths by logical sceneId from SGameManifest so F8-01b / F8-03a (.pak) plug in
//   via ISceneBinaryLoaderHook without changing gameplay transition calls.
// - Non-Blocking Async Loading Screen:
//   Dispatches preload assets onto CAssetManager::LoadAsync(), pumps FlushPendingUploads() per frame,
//   exposes normalized progress [0..1], and renders a minimalist HUD loading bar via ui::CUiLayoutContext.
class CSceneManager
{
public:
  CSceneManager() = default;
  ~CSceneManager() noexcept = default;

  CSceneManager(const CSceneManager&) = delete;
  CSceneManager& operator=(const CSceneManager&) = delete;

  CSceneManager(CSceneManager&&) noexcept = default;
  CSceneManager& operator=(CSceneManager&&) noexcept = default;

  void SetConfig(const SSceneManagerConfig& _roConfig) noexcept
  {
    m_oConfig = _roConfig;
  }

  [[nodiscard]] const SSceneManagerConfig& GetConfig() const noexcept
  {
    return m_oConfig;
  }

  void SetBinaryLoaderHook(const ISceneBinaryLoaderHook* _pBinaryHook) noexcept
  {
    m_pBinaryHook = _pBinaryHook;
  }

  void BindManifest(const SGameManifest* _pManifest) noexcept
  {
    m_pManifest = _pManifest;
  }

  // Deterministic teardown of the currently active level across Audio, Particles, Physics, and ECS.
  void UnloadActiveScene(const SGameRuntimeContext& _roCtx) noexcept;

  // Immediate synchronous scene load by catalog sceneId (e.g. "boot_scene") or direct virtual path.
  [[nodiscard]] bool LoadSceneImmediate(
      const SGameRuntimeContext& _roCtx,
      std::string_view _svSceneIdOrVirtualPath,
      std::string* _pOutError = nullptr);

  // Requests a non-blocking asynchronous transition (switches CGameStateMachine to Loading when bound,
  // preloads assets via CAssetManager::LoadAsync, and finalizes scene deserialization once ready).
  [[nodiscard]] bool RequestSceneTransitionAsync(
      std::string_view _svSceneIdOrVirtualPath,
      EGameStateId _ePostLoadGameState = EGameStateId::Gameplay);

  // Advances any pending asynchronous scene transition by one frame.
  bool UpdateAsyncTransition(const SGameRuntimeContext& _roCtx, float _fDeltaSeconds);

  // Emits a minimalist HUD loading screen (title + progress bar) into _roCtx.m_pUiLayout while loading.
  void RenderLoadingScreenUI(const SGameRuntimeContext& _roCtx) const noexcept;

  [[nodiscard]] bool IsTransitionInProgress() const noexcept
  {
    return (m_ePhase != ESceneLoadPhase::Idle) && (m_ePhase != ESceneLoadPhase::Failed);
  }

  [[nodiscard]] ESceneLoadPhase GetLoadPhase() const noexcept
  {
    return m_ePhase;
  }

  [[nodiscard]] float GetAsyncProgress01() const noexcept
  {
    return m_fProgress01;
  }

  [[nodiscard]] std::string_view GetActiveSceneId() const noexcept
  {
    return m_sActiveSceneId;
  }

  [[nodiscard]] std::string_view GetActiveSceneVirtualPath() const noexcept
  {
    return m_sActiveSceneVirtualPath;
  }

  [[nodiscard]] std::string_view GetPendingSceneId() const noexcept
  {
    return m_sPendingTarget;
  }

  [[nodiscard]] const std::string& GetLastError() const noexcept
  {
    return m_sLastError;
  }

  [[nodiscard]] const SSceneTransitionStats& GetStats() const noexcept
  {
    return m_oStats;
  }

  // Converts a ".scene" virtual path to its cooked ".sceneb" counterpart (F8-01b bridge).
  [[nodiscard]] static std::string MakeCookedSceneVirtualPath(std::string_view _svSceneVirtualPath);

private:
  [[nodiscard]] bool ResolveSceneTarget(
      std::string_view _svSceneIdOrVirtualPath,
      std::string& _rsOutSceneId,
      std::string& _rsOutVirtualPath,
      std::vector<std::string>& _rvctOutPreloadAssets) const;

  [[nodiscard]] bool ExecuteSceneDeserialize(
      const SGameRuntimeContext& _roCtx,
      std::string_view _svSceneId,
      std::string_view _svVirtualPath,
      std::string* _pOutError);

  SSceneManagerConfig m_oConfig{};
  const SGameManifest* m_pManifest = nullptr;
  const ISceneBinaryLoaderHook* m_pBinaryHook = nullptr;

  ESceneLoadPhase m_ePhase = ESceneLoadPhase::Idle;
  EGameStateId m_ePostLoadState = EGameStateId::Gameplay;
  float m_fProgress01 = 0.0f;

  std::string m_sActiveSceneId{};
  std::string m_sActiveSceneVirtualPath{};
  std::string m_sPendingTarget{};
  std::string m_sPendingResolvedId{};
  std::string m_sPendingVirtualPath{};
  std::vector<std::string> m_vctPendingPreloadPaths{};
  std::vector<assets::AssetID> m_vctPendingPreloadIds{};
  std::string m_sLastError{};
  SSceneTransitionStats m_oStats{};
};

} // namespace game
