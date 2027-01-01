#pragma once

#include "audio/IAudioBackend.h"

#include <cstdint>
#include <memory>

namespace assets
{
class CAssetManager;
} // namespace assets

namespace audio
{

// Initialization configuration for CMiniaudioBackend (F7-02a).
struct SMiniaudioBackendConfig
{
  uint32_t m_uMaxVoices = 128u;
  uint32_t m_uSampleRate = 48000u;
  uint32_t m_uChannels = 2u;
  uint32_t m_uPeriodSizeInFrames = 512u;

  // Forces miniaudio's null/headless device backend so the full mixer, bus hierarchy, streaming
  // decoders, and spatializer execute deterministically in CI/ASan tests without audio hardware.
  bool m_bUseNullDevice = false;

  // Falls back cleanly to miniaudio null device if physical OS audio output initialization fails.
  bool m_bFallbackToNullDeviceOnFailure = true;

  assets::CAssetManager* m_pAssetManager = nullptr;
  const IAudioStreamResolver* m_pStreamResolver = nullptr;
  ISpatializerExtension* m_pSpatializerExtension = nullptr;
};

// Production Spatial 3D & Bus-Mixed Audio Backend powered privately by miniaudio (F7-02a).
//
// Architecture & Ownership Invariants:
// - Strict Header Isolation: miniaudio.h (single-header C, -fno-exceptions / -fno-rtti clean)
//   is compiled exclusively inside src/audio/MiniaudioBackend.cpp behind opaque SImpl.
// - Generational Handle Safety: All runtime voices live in a core::containers::CResourcePool
//   keyed by scene::AudioSourceHandle (32-bit, 20-bit slot + 12-bit generation).
// - 5-Bus Node Graph: Master <- { SFX, Music, UI, Voice } with independent gain and mute state.
// - Streaming & VFS Readiness: Supports both resident memory decoding and streaming voices
//   backed by IAudioDataSource (ready for F8-03a CVirtualFileSystem / .pak ma_vfs integration).
// - Mobile / XR / Console Lifecycle: Suspend() stops the hardware audio callback thread cleanly
//   without invalidating live AudioSourceHandles or losing playback cursors; Resume() restarts it.
class CMiniaudioBackend final : public IAudioBackend
{
public:
  CMiniaudioBackend() noexcept;
  ~CMiniaudioBackend() noexcept override;

  CMiniaudioBackend(const CMiniaudioBackend&) = delete;
  CMiniaudioBackend& operator=(const CMiniaudioBackend&) = delete;

  CMiniaudioBackend(CMiniaudioBackend&& _oOther) noexcept;
  CMiniaudioBackend& operator=(CMiniaudioBackend&& _oOther) noexcept;

  // Configures backend parameters prior to Initialize() (or invoke Initialize(config) directly).
  void Configure(const SMiniaudioBackendConfig& _roConfig) noexcept;
  [[nodiscard]] const SMiniaudioBackendConfig& GetConfig() const noexcept;

  [[nodiscard]] bool Initialize(const SMiniaudioBackendConfig& _roConfig) noexcept;

  // IAudioBackend overrides.
  [[nodiscard]] bool Initialize() noexcept override;
  void Shutdown() noexcept override;
  void Update(float _fDeltaSeconds) noexcept override;

  [[nodiscard]] bool IsInitialized() const noexcept override;
  [[nodiscard]] bool IsNullBackend() const noexcept override;

  bool Suspend() noexcept override;
  bool Resume() noexcept override;
  [[nodiscard]] bool IsSuspended() const noexcept override;

  bool SetBusVolume(EAudioBus _eBus, float _fVolume) noexcept override;
  [[nodiscard]] float GetBusVolume(EAudioBus _eBus) const noexcept override;
  bool SetBusMuted(EAudioBus _eBus, bool _bMuted) noexcept override;
  [[nodiscard]] bool IsBusMuted(EAudioBus _eBus) const noexcept override;

  [[nodiscard]] AudioSourceHandle CreateSource(
      const AudioSourceDesc& _rDesc = AudioSourceDesc{}) noexcept override;
  bool DestroySource(AudioSourceHandle _hSource) noexcept override;
  [[nodiscard]] bool IsSourceValid(AudioSourceHandle _hSource) const noexcept override;

  bool Play(AudioSourceHandle _hSource) noexcept override;
  bool Pause(AudioSourceHandle _hSource) noexcept override;
  bool Stop(AudioSourceHandle _hSource) noexcept override;
  [[nodiscard]] bool IsPlaying(AudioSourceHandle _hSource) const noexcept override;

  bool SetSourceVolume(AudioSourceHandle _hSource, float _fVolume) noexcept override;
  bool SetSourcePitch(AudioSourceHandle _hSource, float _fPitch) noexcept override;
  bool SetSourceLooping(AudioSourceHandle _hSource, bool _bLooping) noexcept override;
  bool SetSourceBus(AudioSourceHandle _hSource, EAudioBus _eBus) noexcept override;
  bool SetSourcePan(AudioSourceHandle _hSource, float _fPan) noexcept override;
  bool SetSourceDistanceRange(
      AudioSourceHandle _hSource,
      float _fMinDistance,
      float _fMaxDistance,
      EAudioAttenuationModel _eModel = EAudioAttenuationModel::InverseDistanceClamped) noexcept override;

  bool SetSourceTransform(
      AudioSourceHandle _hSource,
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation = core::math::Quat::Identity()) noexcept override;

  void SetListenerTransform(
      const core::math::Vec3& _v3Position,
      const core::math::Quat& _qRotation,
      float _fMasterVolume = 1.0f) noexcept override;

  uint32_t StopLevelSources(bool _bDestroyStopped = false) noexcept override;

  // Dependency wiring.
  void SetAssetManager(assets::CAssetManager* _pAssetManager) noexcept;
  void SetStreamResolver(const IAudioStreamResolver* _pStreamResolver) noexcept;
  void SetSpatializerExtension(ISpatializerExtension* _pSpatializerExtension) noexcept;

  // Registers an ad-hoc in-memory AudioClipAsset directly (useful for headless tests & procedural SFX).
  [[nodiscard]] bool RegisterDirectClip(AudioClipHandle _hClip, AudioClipAsset&& _roClip) noexcept;
  bool UnregisterDirectClip(AudioClipHandle _hClip) noexcept;

  // Deterministic offline mixer pump when running with m_bUseNullDevice == true:
  // pulls _uFrameCount stereo/multi-channel float PCM frames through the miniaudio engine graph.
  bool PumpNullDeviceFrames(uint32_t _uFrameCount, float* _pOutInterleavedPcm = nullptr) noexcept;

  // Diagnostics & telemetry queries.
  [[nodiscard]] bool IsUsingNullDevice() const noexcept;
  [[nodiscard]] uint32_t GetActiveSourceCount() const noexcept;
  [[nodiscard]] uint32_t GetPlayingSourceCount() const noexcept;
  [[nodiscard]] float GetEffectiveSourceGain(AudioSourceHandle _hSource) const noexcept;
  [[nodiscard]] float GetEffectiveSourcePan(AudioSourceHandle _hSource) const noexcept;

private:
  struct SImpl;
  std::unique_ptr<SImpl> m_pImpl;
};

} // namespace audio
