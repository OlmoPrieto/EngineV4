#pragma once

#include "audio/AudioTypes.h"
#include "core/containers/ResourcePool.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "scene/SceneHandles.h"

#include <cstdint>
#include <type_traits>

namespace audio
{

using AudioClipHandle = scene::AudioClipHandle;
using AudioSourceHandle = scene::AudioSourceHandle;
using AssetId = scene::AssetId;
inline constexpr AssetId kInvalidAssetId = scene::kInvalidAssetId;

// Plain creation parameters for allocating a runtime audio source in an IAudioBackend.
struct AudioSourceDesc
{
  AudioClipHandle m_hClip = AudioClipHandle::Invalid();
  float m_fVolume = 1.0f;
  float m_fPitch = 1.0f;
  float m_fMinDistance = 1.0f;
  float m_fMaxDistance = 50.0f;
  bool m_bLooping = false;
  bool m_bSpatialized = true;
  EAudioBus m_eBus = EAudioBus::SFX;
  EAudioAttenuationModel m_eAttenuation = EAudioAttenuationModel::InverseDistanceClamped;
  bool m_bStreaming = false;
  bool m_bLevelScoped = true;
  bool m_bEnableHrtf = false;
};

static_assert(std::is_trivially_copyable_v<AudioSourceDesc>,
              "audio::AudioSourceDesc must be trivially copyable.");
static_assert(std::is_standard_layout_v<AudioSourceDesc>,
              "audio::AudioSourceDesc must have standard layout.");

// Hardware-agnostic, exception-free, RTTI-free audio subsystem contract.
// Spatial coordinates follow the engine-wide Right-Handed Y-Up convention (+X right, +Y up, -Z forward).
class IAudioBackend
{
public:
  virtual ~IAudioBackend() noexcept = default;

  IAudioBackend(const IAudioBackend&) = delete;
  IAudioBackend& operator=(const IAudioBackend&) = delete;

  // Backend lifecycle.
  [[nodiscard]] virtual bool Initialize() noexcept = 0;
  virtual void Shutdown() noexcept = 0;
  virtual void Update(float _fDeltaSeconds) noexcept = 0;

  [[nodiscard]] virtual bool IsInitialized() const noexcept = 0;
  [[nodiscard]] virtual bool IsNullBackend() const noexcept = 0;

  // Runtime audio source lifecycle and playback control via generational AudioSourceHandle.
  [[nodiscard]] virtual AudioSourceHandle CreateSource(
      const AudioSourceDesc& _rDesc = AudioSourceDesc{}) noexcept = 0;
  virtual bool DestroySource(AudioSourceHandle _hSource) noexcept = 0;
  [[nodiscard]] virtual bool IsSourceValid(AudioSourceHandle _hSource) const noexcept = 0;

  virtual bool Play(AudioSourceHandle _hSource) noexcept = 0;
  virtual bool Stop(AudioSourceHandle _hSource) noexcept = 0;
  [[nodiscard]] virtual bool IsPlaying(AudioSourceHandle _hSource) const noexcept = 0;

  virtual bool SetSourceVolume(AudioSourceHandle _hSource, float _fVolume) noexcept = 0;
  virtual bool SetSourcePitch(AudioSourceHandle _hSource, float _fPitch) noexcept = 0;
  virtual bool SetSourceLooping(AudioSourceHandle _hSource, bool _bLooping) noexcept = 0;

  // Spatial transform synchronization (Right-Handed Y-Up).
  virtual bool SetSourceTransform(
      AudioSourceHandle _hSource,
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation = core::math::Quat::Identity()) noexcept = 0;

  virtual void SetListenerTransform(
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation,
      float _fMasterVolume = 1.0f) noexcept = 0;

  // Device suspend/resume lifecycle for mobile/XR/console backgrounding & OS audio interruptions (F7-02a).
  // Default inline implementations preserve 100% compatibility with CNullAudioBackend and headless mocks.
  virtual bool Suspend() noexcept
  {
    return IsInitialized();
  }

  virtual bool Resume() noexcept
  {
    return IsInitialized();
  }

  [[nodiscard]] virtual bool IsSuspended() const noexcept
  {
    return false;
  }

  // Mixing bus controls (Master, SFX, Music, UI, Voice).
  virtual bool SetBusVolume(EAudioBus _eBus, float _fVolume) noexcept
  {
    (void)_eBus;
    (void)_fVolume;
    return IsInitialized();
  }

  [[nodiscard]] virtual float GetBusVolume(EAudioBus _eBus) const noexcept
  {
    (void)_eBus;
    return 1.0f;
  }

  virtual bool SetBusMuted(EAudioBus _eBus, bool _bMuted) noexcept
  {
    (void)_eBus;
    (void)_bMuted;
    return IsInitialized();
  }

  [[nodiscard]] virtual bool IsBusMuted(EAudioBus _eBus) const noexcept
  {
    (void)_eBus;
    return false;
  }

  // Extended per-source playback, bus routing, stereo pan, and distance attenuation controls.
  virtual bool Pause(AudioSourceHandle _hSource) noexcept
  {
    return Stop(_hSource);
  }

  virtual bool SetSourceBus(AudioSourceHandle _hSource, EAudioBus _eBus) noexcept
  {
    (void)_eBus;
    return IsSourceValid(_hSource);
  }

  virtual bool SetSourcePan(AudioSourceHandle _hSource, float _fPan) noexcept
  {
    (void)_fPan;
    return IsSourceValid(_hSource);
  }

  virtual bool SetSourceDistanceRange(
      AudioSourceHandle _hSource,
      float _fMinDistance,
      float _fMaxDistance,
      EAudioAttenuationModel _eModel = EAudioAttenuationModel::InverseDistanceClamped) noexcept
  {
    (void)_fMinDistance;
    (void)_fMaxDistance;
    (void)_eModel;
    return IsSourceValid(_hSource);
  }

  // Stops (and optionally destroys) all non-persistent level-scoped sources on PIE Stop or scene unload.
  virtual uint32_t StopLevelSources(bool _bDestroyStopped = false) noexcept
  {
    (void)_bDestroyStopped;
    return 0u;
  }

protected:
  IAudioBackend() noexcept = default;
  IAudioBackend(IAudioBackend&&) noexcept = default;
  IAudioBackend& operator=(IAudioBackend&&) noexcept = default;
};

// Deterministic headless/default null audio backend with zero OS or third-party audio dependencies.
//
// Memory & ownership semantics:
// - Owns an internal core::containers::CResourcePool<NullSourceRecord, scene::AudioSourceTag> so
//   CreateSource() issues genuine 32-bit generational handles and DestroySource() invalidates stale
//   handles deterministically (use-after-free safe).
// - Call Reserve() during initialization to preallocate source slots for zero steady-state allocations.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif

class CNullAudioBackend final : public IAudioBackend
{
public:
  static constexpr uint32_t kDefaultReservedSources = 64u;

  CNullAudioBackend() noexcept = default;
  ~CNullAudioBackend() noexcept override;

  CNullAudioBackend(const CNullAudioBackend&) = delete;
  CNullAudioBackend& operator=(const CNullAudioBackend&) = delete;

  CNullAudioBackend(CNullAudioBackend&& _oOther) noexcept = default;
  CNullAudioBackend& operator=(CNullAudioBackend&& _oOther) noexcept = default;

  // Preallocates capacity in the generational source pool to avoid runtime heap allocations.
  void Reserve(uint32_t _uSourceCapacity);

  [[nodiscard]] bool Initialize() noexcept override;
  void Shutdown() noexcept override;
  void Update(float _fDeltaSeconds) noexcept override;

  [[nodiscard]] bool IsInitialized() const noexcept override;
  [[nodiscard]] bool IsNullBackend() const noexcept override;

  [[nodiscard]] AudioSourceHandle CreateSource(
      const AudioSourceDesc& _rDesc = AudioSourceDesc{}) noexcept override;
  bool DestroySource(AudioSourceHandle _hSource) noexcept override;
  [[nodiscard]] bool IsSourceValid(AudioSourceHandle _hSource) const noexcept override;

  bool Play(AudioSourceHandle _hSource) noexcept override;
  bool Stop(AudioSourceHandle _hSource) noexcept override;
  [[nodiscard]] bool IsPlaying(AudioSourceHandle _hSource) const noexcept override;

  bool SetSourceVolume(AudioSourceHandle _hSource, float _fVolume) noexcept override;
  bool SetSourcePitch(AudioSourceHandle _hSource, float _fPitch) noexcept override;
  bool SetSourceLooping(AudioSourceHandle _hSource, bool _bLooping) noexcept override;

  bool SetSourceTransform(
      AudioSourceHandle _hSource,
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation = core::math::Quat::Identity()) noexcept override;

  void SetListenerTransform(
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation,
      float _fMasterVolume = 1.0f) noexcept override;

  // Headless state inspection helpers for deterministic testing and diagnostics.
  [[nodiscard]] uint32_t ActiveSourceCount() const noexcept;
  [[nodiscard]] const core::math::Vec3& ListenerPosition() const noexcept;
  [[nodiscard]] const core::math::Quat& ListenerRotation() const noexcept;
  [[nodiscard]] float MasterVolume() const noexcept;
  [[nodiscard]] double ElapsedSeconds() const noexcept;

private:
  struct alignas(16) NullSourceRecord
  {
    core::math::Quat m_qRotation = core::math::Quat::Identity();
    core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
    AudioSourceDesc m_oDesc{};
    bool m_bPlaying = false;
  };

  core::containers::CResourcePool<NullSourceRecord, scene::AudioSourceTag> m_oSourcePool;
  core::math::Quat m_qListenerRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3ListenerPosition = core::math::Vec3::Zero();
  double m_dElapsedSeconds = 0.0;
  float m_fMasterVolume = 1.0f;
  bool m_bInitialized = false;
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif

using NullAudioBackend = CNullAudioBackend;

} // namespace audio
