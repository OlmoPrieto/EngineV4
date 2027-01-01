#pragma once

#include "audio/IAudioBackend.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"
#include "scene/AudioComponents.h"
#include "scene/Transform.h"

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace assets
{
class CAssetManager;
} // namespace assets

namespace audio
{

// Configuration for CAudioEcsSystem voice pooling and virtualization (F7-02b).
struct SAudioEcsSystemConfig
{
  uint32_t m_uMaxPhysicalVoices = 64u;
  float m_fVirtualizeGainThreshold = 0.001f;
  bool m_bAutoLoadClipsByAssetId = true;
};

// Flat per-tick diagnostics snapshot for CAudioEcsSystem (zero heap allocations).
struct SAudioEcsTickStats
{
  uint32_t m_uActiveListeners = 0u;
  uint32_t m_uSyncedSourceEntities = 0u;
  uint32_t m_uActiveVoices = 0u;
  uint32_t m_uReclaimedDestroyedEntityVoices = 0u;
  core::math::Vec3 m_v3ListenerPosition = core::math::Vec3::Zero();
};

// ECS synchronization & voice-lifecycle system binding scene::AudioSource and scene::AudioListener
// components to an audio::IAudioBackend (F7-02b).
//
// Invariants:
// - Automatic Orphan Reclamation: Maintains an internal entity -> runtime AudioSourceHandle ledger.
//   Whenever an entity is destroyed in ecs::CRegistry (or its scene::AudioSource component is removed),
//   Tick() immediately stops and destroys the orphaned runtime voice in IAudioBackend (zero voice leaks).
// - Spatial Synchronization: Propagates scene::Transform world position/rotation (Right-Handed Y-Up)
//   to both the active listener and all spatialized sources, evaluating distance attenuation, stereo
//   panning, and optional XR Binaural/HRTF extension hooks.
// - Level vs Persistent Voices: StopAllLevelVoices() stops and recycles all voices where
//   !m_bPersistentAcrossScenes (used by PIE Stop in F7-03b and CSceneManager in F7-05b).
class CAudioEcsSystem
{
public:
  CAudioEcsSystem() noexcept = default;
  ~CAudioEcsSystem() noexcept = default;

  CAudioEcsSystem(const CAudioEcsSystem&) = delete;
  CAudioEcsSystem& operator=(const CAudioEcsSystem&) = delete;

  CAudioEcsSystem(CAudioEcsSystem&&) noexcept = default;
  CAudioEcsSystem& operator=(CAudioEcsSystem&&) noexcept = default;

  [[nodiscard]] bool Initialize(
      IAudioBackend* _pBackend,
      assets::CAssetManager* _pAssetManager = nullptr,
      const SAudioEcsSystemConfig& _roConfig = {});

  void Shutdown() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return (m_pBackend != nullptr) && m_bInitialized;
  }

  void SetBackend(IAudioBackend* _pBackend) noexcept
  {
    m_pBackend = _pBackend;
  }

  [[nodiscard]] IAudioBackend* GetBackend() const noexcept
  {
    return m_pBackend;
  }

  void SetAssetManager(assets::CAssetManager* _pAssetManager) noexcept
  {
    m_pAssetManager = _pAssetManager;
  }

  void SetSpatializerExtension(ISpatializerExtension* _pSpatializer) noexcept
  {
    m_pSpatializer = _pSpatializer;
  }

  // Synchronizes listener + source transforms, reclaims voices of destroyed entities, triggers
  // m_bPlayOnAwake sources on first encounter, and ticks the bound IAudioBackend.
  SAudioEcsTickStats Tick(ecs::CRegistry& _rRegistry, float _fDeltaSeconds) noexcept;

  // Entity-level playback controls.
  bool PlayEntity(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept;
  bool StopEntity(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept;
  bool ReleaseEntityVoice(ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) noexcept;

  [[nodiscard]] bool IsEntityPlaying(const ecs::CRegistry& _rRegistry, ecs::Entity _hEntity) const noexcept;
  [[nodiscard]] SSpatialVoiceEvaluation EvaluateEntitySpatialState(
      const ecs::CRegistry& _rRegistry,
      ecs::Entity _hEntity) const noexcept;

  // Stops and destroys all tracked voices belonging to level-scoped AudioSource entities
  // (or all voices when _bIncludePersistent == true) and resets their m_hRuntimeSource to Invalid().
  uint32_t StopAllLevelVoices(ecs::CRegistry& _rRegistry, bool _bIncludePersistent = false) noexcept;

  // Unconditionally destroys all tracked voices in m_pBackend without requiring a live CRegistry.
  uint32_t ReleaseAllTrackedVoices() noexcept;

  [[nodiscard]] uint32_t GetTrackedVoiceCount() const noexcept
  {
    return static_cast<uint32_t>(m_vctTrackedBindings.size());
  }

  [[nodiscard]] const SAudioEcsTickStats& GetLastTickStats() const noexcept
  {
    return m_oLastStats;
  }

private:
  struct STrackedVoiceBinding
  {
    ecs::Entity m_hEntity = ecs::Entity::Invalid();
    AudioSourceHandle m_hRuntimeSource = AudioSourceHandle::Invalid();
    bool m_bPersistentAcrossScenes = false;
    bool m_bAwakeTriggered = false;
  };

  IAudioBackend* m_pBackend = nullptr;
  assets::CAssetManager* m_pAssetManager = nullptr;
  ISpatializerExtension* m_pSpatializer = nullptr;
  SAudioEcsSystemConfig m_oConfig{};
  SAudioEcsTickStats m_oLastStats{};
  core::math::Vec3 m_v3CachedListenerPos = core::math::Vec3::Zero();
  core::math::Quat m_qCachedListenerRot = core::math::Quat::Identity();
  std::vector<STrackedVoiceBinding> m_vctTrackedBindings{};
  std::unordered_map<uint32_t, uint32_t> m_dctEntityRawToBindingIndex{};
  bool m_bInitialized = false;
};

} // namespace audio
