#pragma once

#include "assets/AssetLoader.h"
#include "assets/AssetTypes.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "scene/SceneHandles.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace audio
{

// Logical mixing buses supported by CMiniaudioBackend (F7-02a).
enum class EAudioBus : uint8_t
{
  Master = 0u,
  SFX = 1u,
  Music = 2u,
  UI = 3u,
  Voice = 4u,
  Count = 5u
};

[[nodiscard]] std::string_view AudioBusToString(EAudioBus _eBus) noexcept;
[[nodiscard]] bool TryParseAudioBus(std::string_view _svText, EAudioBus& _reOutBus) noexcept;

// Distance attenuation curves in Right-Handed Y-Up 3D space (F7-02b).
enum class EAudioAttenuationModel : uint8_t
{
  None = 0u,
  InverseDistanceClamped = 1u,
  LinearClamped = 2u,
  ExponentialClamped = 3u
};

// Seek origin for VFS-ready streaming audio data sources (F7-02a -> F8-03a).
enum class EAudioSeekOrigin : uint8_t
{
  Begin = 0u,
  Current = 1u,
  End = 2u
};

// Encoded or raw PCM container format of an AudioClipAsset.
enum class EAudioClipFormat : uint8_t
{
  Unknown = 0u,
  Wav,
  Flac,
  Mp3,
  OggVorbis,
  ProceduralPcmF32
};

// Default encoded byte threshold above which CAudioClipLoader marks clips for streaming (512 KiB).
inline constexpr size_t kDefaultAudioStreamThresholdBytes = 512u * 1024u;

// VFS-ready byte stream contract consumed by CMiniaudioBackend custom ma_data_source / ma_vfs adapters.
// Decouples audio streaming from std::filesystem so F8-03a CVirtualFileSystem (.pak, Android AAssetManager,
// iOS bundle) plugs in without modifying CMiniaudioBackend.
class IAudioDataSource
{
public:
  virtual ~IAudioDataSource() noexcept = default;

  IAudioDataSource(const IAudioDataSource&) = delete;
  IAudioDataSource& operator=(const IAudioDataSource&) = delete;

  // Reads up to _uBytesToRead into _pDst and writes actual byte count into _ruOutBytesRead.
  // Returns true on success (including clean EOF where _ruOutBytesRead == 0).
  [[nodiscard]] virtual bool Read(
      void* _pDst,
      size_t _uBytesToRead,
      size_t& _ruOutBytesRead) noexcept = 0;

  [[nodiscard]] virtual bool Seek(
      int64_t _iByteOffset,
      EAudioSeekOrigin _eOrigin) noexcept = 0;

  [[nodiscard]] virtual bool Tell(uint64_t& _ruOutCursor) const noexcept = 0;
  [[nodiscard]] virtual bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept = 0;

  // Creates an independent cursor view over the same underlying audio stream so multiple
  // concurrent voices can stream the same asset without lock contention.
  [[nodiscard]] virtual std::unique_ptr<IAudioDataSource> Clone() const noexcept = 0;

protected:
  IAudioDataSource() noexcept = default;
};

// Resolver opening IAudioDataSource instances by virtual or resolved path.
// Default implementation reads loose files on disk; F8-03a swaps in a CVirtualFileSystem resolver.
class IAudioStreamResolver
{
public:
  virtual ~IAudioStreamResolver() noexcept = default;

  [[nodiscard]] virtual std::unique_ptr<IAudioDataSource> OpenAudioStream(
      std::string_view _svVirtualPath,
      std::string_view _svResolvedPath) const noexcept = 0;
};

// Loaded audio clip metadata and resident bytes (or streaming source descriptor) stored in CAssetManager.
struct AudioClipAsset
{
  std::string m_sVirtualPath{};
  std::string m_sResolvedPath{};
  EAudioClipFormat m_eFormat = EAudioClipFormat::Unknown;
  uint32_t m_uSampleRate = 48000u;
  uint32_t m_uChannels = 2u;
  uint64_t m_uTotalPcmFrames = 0ull;
  float m_fDurationSeconds = 0.0f;
  bool m_bPreferStreaming = false;

  // Resident encoded file bytes (for non-streaming SFX/UI) or interleaved F32 PCM samples
  // when m_eFormat == EAudioClipFormat::ProceduralPcmF32.
  std::vector<uint8_t> m_vctResidentBytes{};

  // Optional custom data source prototype (used for VFS streams or in-memory headless tests).
  std::unique_ptr<IAudioDataSource> m_pStreamPrototype{};

  [[nodiscard]] bool IsValid() const noexcept
  {
    return (m_eFormat != EAudioClipFormat::Unknown) &&
           (!m_vctResidentBytes.empty() || m_pStreamPrototype != nullptr || !m_sResolvedPath.empty());
  }

  void Clear() noexcept
  {
    m_sVirtualPath.clear();
    m_sResolvedPath.clear();
    m_eFormat = EAudioClipFormat::Unknown;
    m_uSampleRate = 48000u;
    m_uChannels = 2u;
    m_uTotalPcmFrames = 0ull;
    m_fDurationSeconds = 0.0f;
    m_bPreferStreaming = false;
    m_vctResidentBytes.clear();
    m_pStreamPrototype.reset();
  }

  // Builds a procedural sine/tone clip in memory for deterministic headless / ASan tests without disk files.
  [[nodiscard]] static AudioClipAsset CreateProceduralTone(
      float _fFrequencyHz = 440.0f,
      float _fDurationSeconds = 0.25f,
      uint32_t _uSampleRate = 48000u,
      uint32_t _uChannels = 1u);
};

// CAssetManager loader for .wav, .ogg, .mp3, and .flac clips.
class CAudioClipLoader final : public assets::IAssetLoader<AudioClipAsset>
{
public:
  explicit CAudioClipLoader(
      size_t _uStreamThresholdBytes = kDefaultAudioStreamThresholdBytes,
      const IAudioStreamResolver* _pStreamResolver = nullptr) noexcept
    : m_uStreamThresholdBytes(_uStreamThresholdBytes)
    , m_pStreamResolver(_pStreamResolver)
  {
  }

  ~CAudioClipLoader() noexcept override = default;

  [[nodiscard]] bool Load(const assets::AssetLoadContext& _rContext, AudioClipAsset& _rOutClip) override;
  void Unload(AudioClipAsset& _rClip) noexcept override;

  [[nodiscard]] static bool RegisterDefaultExtensions(
      assets::CAssetManager& _rAssetManager,
      size_t _uStreamThresholdBytes = kDefaultAudioStreamThresholdBytes,
      const IAudioStreamResolver* _pStreamResolver = nullptr);

private:
  size_t m_uStreamThresholdBytes = kDefaultAudioStreamThresholdBytes;
  const IAudioStreamResolver* m_pStreamResolver = nullptr;
};

// Per-voice 3D spatial evaluation result (Right-Handed Y-Up) passed to optional XR Binaural / HRTF plugins.
struct alignas(16) SSpatialVoiceEvaluation
{
  core::math::Vec3 m_v3ListenerSpaceDir = core::math::Vec3(0.0f, 0.0f, -1.0f);
  float m_fDistance = 0.0f;
  float m_fAttenuationGain = 1.0f; // [0.0f, 1.0f]
  float m_fStereoPan = 0.0f;       // [-1.0f left .. +1.0f right]
  float m_fDopplerPitchScale = 1.0f;
  float m_fLowPassCutoffNormalized = 1.0f;
};

static_assert(sizeof(SSpatialVoiceEvaluation) == 32, "audio::SSpatialVoiceEvaluation must be 32 bytes.");
static_assert(alignof(SSpatialVoiceEvaluation) == 16, "audio::SSpatialVoiceEvaluation must be 16-byte aligned.");

// Extension point for XR Binaural / HRTF spatialization (Meta Quest Audio SDK / SteamAudio / Resonance).
class ISpatializerExtension
{
public:
  virtual ~ISpatializerExtension() noexcept = default;

  [[nodiscard]] virtual std::string_view GetExtensionName() const noexcept = 0;

  // Allows an XR spatializer plugin to refine or override distance gain, azimuth/elevation panning,
  // occlusion LPF, or HRTF parameters for a voice in listener-relative Right-Handed Y-Up space.
  virtual void EvaluateBinauralVoice(
      scene::AudioSourceHandle _hSource,
      const core::math::Vec3& _rv3SourcePos,
      const core::math::Vec3& _rv3ListenerPos,
      const core::math::Quat& _rqListenerRot,
      SSpatialVoiceEvaluation& _rInOutEval) noexcept = 0;

  virtual void OnVoiceReleased(scene::AudioSourceHandle _hSource) noexcept
  {
    (void)_hSource;
  }
};

// Deterministic 3D distance attenuation & Right-Handed Y-Up stereo panning helpers (exposed for headless tests).
[[nodiscard]] float ComputeDistanceAttenuation(
    float _fDistance,
    float _fMinDistance,
    float _fMaxDistance,
    EAudioAttenuationModel _eModel = EAudioAttenuationModel::InverseDistanceClamped) noexcept;

[[nodiscard]] SSpatialVoiceEvaluation EvaluateSpatialVoice3D(
    const core::math::Vec3& _rv3SourcePos,
    const core::math::Vec3& _rv3ListenerPos,
    const core::math::Quat& _rqListenerRot,
    float _fMinDistance,
    float _fMaxDistance,
    EAudioAttenuationModel _eModel = EAudioAttenuationModel::InverseDistanceClamped) noexcept;

} // namespace audio

ASSETS_BIND_HANDLE_TAG(audio::AudioClipAsset, scene::AudioClipTag)
