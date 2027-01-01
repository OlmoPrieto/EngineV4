#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "audio/AudioEcsSystem.h"
#include "audio/AudioTypes.h"
#include "audio/MiniaudioBackend.h"
#include "core/math/MathCommon.h"
#include "ecs/Registry.h"
#include "scene/AudioComponents.h"
#include "scene/Transform.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

[[nodiscard]] float ComputeRms(const std::vector<float>& _rvctSamples) noexcept
{
  if (_rvctSamples.empty())
  {
    return 0.0f;
  }
  double dSumSq = 0.0;
  for (float fSample : _rvctSamples)
  {
    dSumSq += static_cast<double>(fSample) * static_cast<double>(fSample);
  }
  return static_cast<float>(std::sqrt(dSumSq / static_cast<double>(_rvctSamples.size())));
}

[[nodiscard]] float ComputeChannelRms(
    const std::vector<float>& _rvctInterleaved,
    uint32_t _uChannels,
    uint32_t _uChannelIndex) noexcept
{
  if (_rvctInterleaved.empty() || (_uChannels == 0u) || (_uChannelIndex >= _uChannels))
  {
    return 0.0f;
  }
  const size_t uFrames = _rvctInterleaved.size() / static_cast<size_t>(_uChannels);
  if (uFrames == 0u)
  {
    return 0.0f;
  }
  double dSumSq = 0.0;
  for (size_t uFrame = 0u; uFrame < uFrames; ++uFrame)
  {
    const float fSample = _rvctInterleaved[uFrame * _uChannels + _uChannelIndex];
    dSumSq += static_cast<double>(fSample) * static_cast<double>(fSample);
  }
  return static_cast<float>(std::sqrt(dSumSq / static_cast<double>(uFrames)));
}

void AppendLe16(std::vector<uint8_t>& _rvctOut, uint16_t _uVal)
{
  _rvctOut.push_back(static_cast<uint8_t>(_uVal & 0xFFu));
  _rvctOut.push_back(static_cast<uint8_t>((_uVal >> 8u) & 0xFFu));
}

void AppendLe32(std::vector<uint8_t>& _rvctOut, uint32_t _uVal)
{
  _rvctOut.push_back(static_cast<uint8_t>(_uVal & 0xFFu));
  _rvctOut.push_back(static_cast<uint8_t>((_uVal >> 8u) & 0xFFu));
  _rvctOut.push_back(static_cast<uint8_t>((_uVal >> 16u) & 0xFFu));
  _rvctOut.push_back(static_cast<uint8_t>((_uVal >> 24u) & 0xFFu));
}

[[nodiscard]] std::vector<uint8_t> BuildInMemorySineWav(
    float _fFreqHz,
    float _fDurationSec,
    uint32_t _uSampleRate = 48000u,
    uint16_t _uChannels = 1u)
{
  const uint32_t uFrames = static_cast<uint32_t>(std::round(_fDurationSec * static_cast<float>(_uSampleRate)));
  const uint16_t uBitsPerSample = 16u;
  const uint16_t uBlockAlign = static_cast<uint16_t>(_uChannels * (uBitsPerSample / 8u));
  const uint32_t uByteRate = _uSampleRate * static_cast<uint32_t>(uBlockAlign);
  const uint32_t uDataBytes = uFrames * static_cast<uint32_t>(uBlockAlign);
  const uint32_t uRiffSize = 36u + uDataBytes;

  std::vector<uint8_t> vctWav;
  vctWav.reserve(44u + uDataBytes);

  // RIFF header
  vctWav.insert(vctWav.end(), { 'R', 'I', 'F', 'F' });
  AppendLe32(vctWav, uRiffSize);
  vctWav.insert(vctWav.end(), { 'W', 'A', 'V', 'E' });

  // fmt chunk
  vctWav.insert(vctWav.end(), { 'f', 'm', 't', ' ' });
  AppendLe32(vctWav, 16u);
  AppendLe16(vctWav, 1u); // PCM
  AppendLe16(vctWav, _uChannels);
  AppendLe32(vctWav, _uSampleRate);
  AppendLe32(vctWav, uByteRate);
  AppendLe16(vctWav, uBlockAlign);
  AppendLe16(vctWav, uBitsPerSample);

  // data chunk
  vctWav.insert(vctWav.end(), { 'd', 'a', 't', 'a' });
  AppendLe32(vctWav, uDataBytes);

  const float fInvSr = 1.0f / static_cast<float>(_uSampleRate);
  for (uint32_t uFrame = 0u; uFrame < uFrames; ++uFrame)
  {
    const float fT = static_cast<float>(uFrame) * fInvSr;
    const float fSample = 0.5f * std::sin(core::math::kTwoPi * _fFreqHz * fT);
    const int16_t iPcm = static_cast<int16_t>(std::clamp(fSample, -1.0f, 1.0f) * 32767.0f);
    for (uint16_t uCh = 0u; uCh < _uChannels; ++uCh)
    {
      AppendLe16(vctWav, static_cast<uint16_t>(iPcm));
    }
  }

  return vctWav;
}

class CMemoryAudioDataSource final : public audio::IAudioDataSource
{
public:
  explicit CMemoryAudioDataSource(std::shared_ptr<const std::vector<uint8_t>> _pBytes) noexcept
    : m_pBytes(std::move(_pBytes))
  {
  }

  bool Read(void* _pDst, size_t _uBytesToRead, size_t& _ruOutBytesRead) noexcept override
  {
    if ((_pDst == nullptr) || (m_pBytes == nullptr))
    {
      _ruOutBytesRead = 0u;
      return false;
    }
    if (m_uCursor >= m_pBytes->size())
    {
      _ruOutBytesRead = 0u;
      return true;
    }
    const size_t uRemaining = m_pBytes->size() - m_uCursor;
    const size_t uCopy = std::min(_uBytesToRead, uRemaining);
    if (uCopy > 0u)
    {
      std::memcpy(_pDst, m_pBytes->data() + m_uCursor, uCopy);
      m_uCursor += uCopy;
    }
    _ruOutBytesRead = uCopy;
    return true;
  }

  bool Seek(int64_t _iByteOffset, audio::EAudioSeekOrigin _eOrigin) noexcept override
  {
    if (m_pBytes == nullptr)
    {
      return false;
    }
    int64_t iTarget = 0;
    switch (_eOrigin)
    {
      case audio::EAudioSeekOrigin::Begin:
        iTarget = _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::Current:
        iTarget = static_cast<int64_t>(m_uCursor) + _iByteOffset;
        break;
      case audio::EAudioSeekOrigin::End:
        iTarget = static_cast<int64_t>(m_pBytes->size()) + _iByteOffset;
        break;
    }
    if ((iTarget < 0) || (iTarget > static_cast<int64_t>(m_pBytes->size())))
    {
      return false;
    }
    m_uCursor = static_cast<size_t>(iTarget);
    return true;
  }

  bool Tell(uint64_t& _ruOutCursor) const noexcept override
  {
    _ruOutCursor = static_cast<uint64_t>(m_uCursor);
    return true;
  }

  bool GetSize(uint64_t& _ruOutTotalBytes) const noexcept override
  {
    if (m_pBytes == nullptr)
    {
      return false;
    }
    _ruOutTotalBytes = static_cast<uint64_t>(m_pBytes->size());
    return true;
  }

  std::unique_ptr<audio::IAudioDataSource> Clone() const noexcept override
  {
    return std::make_unique<CMemoryAudioDataSource>(m_pBytes);
  }

private:
  std::shared_ptr<const std::vector<uint8_t>> m_pBytes;
  size_t m_uCursor = 0u;
};

class CMemoryAudioStreamResolver final : public audio::IAudioStreamResolver
{
public:
  void Mount(std::string _sVirtualPath, std::vector<uint8_t> _vctBytes)
  {
    m_dctFiles[std::move(_sVirtualPath)] =
        std::make_shared<const std::vector<uint8_t>>(std::move(_vctBytes));
  }

  std::unique_ptr<audio::IAudioDataSource> OpenAudioStream(
      std::string_view _svVirtualPath,
      std::string_view _svResolvedPath) const noexcept override
  {
    const auto oIt = m_dctFiles.find(std::string(_svVirtualPath));
    if (oIt != m_dctFiles.end())
    {
      return std::make_unique<CMemoryAudioDataSource>(oIt->second);
    }
    const auto oIt2 = m_dctFiles.find(std::string(_svResolvedPath));
    if (oIt2 != m_dctFiles.end())
    {
      return std::make_unique<CMemoryAudioDataSource>(oIt2->second);
    }
    return nullptr;
  }

private:
  std::unordered_map<std::string, std::shared_ptr<const std::vector<uint8_t>>> m_dctFiles;
};

class CMockHrtfSpatializer final : public audio::ISpatializerExtension
{
public:
  std::string_view GetExtensionName() const noexcept override
  {
    return "MockHrtfSpatializer";
  }

  void EvaluateBinauralVoice(
      scene::AudioSourceHandle _hSource,
      const core::math::Vec3& _rv3SourcePos,
      const core::math::Vec3& _rv3ListenerPos,
      const core::math::Quat& _rqListenerRot,
      audio::SSpatialVoiceEvaluation& _rInOutEval) noexcept override
  {
    (void)_hSource;
    (void)_rv3SourcePos;
    (void)_rv3ListenerPos;
    (void)_rqListenerRot;
    ++m_uEvalCount;
    _rInOutEval.m_fStereoPan = m_fOverridePan;
    _rInOutEval.m_fAttenuationGain *= m_fGainScale;
    _rInOutEval.m_fLowPassCutoffNormalized = 0.65f;
  }

  void OnVoiceReleased(scene::AudioSourceHandle _hSource) noexcept override
  {
    (void)_hSource;
    ++m_uReleaseCount;
  }

  uint32_t m_uEvalCount = 0u;
  uint32_t m_uReleaseCount = 0u;
  float m_fOverridePan = -0.75f;
  float m_fGainScale = 0.5f;
};

} // namespace

TEST_CASE("F7-02a AudioBus string parsing and serialization", "[audio][F7-02a]")
{
  REQUIRE(audio::AudioBusToString(audio::EAudioBus::Master) == "Master");
  REQUIRE(audio::AudioBusToString(audio::EAudioBus::SFX) == "SFX");
  REQUIRE(audio::AudioBusToString(audio::EAudioBus::Music) == "Music");
  REQUIRE(audio::AudioBusToString(audio::EAudioBus::UI) == "UI");
  REQUIRE(audio::AudioBusToString(audio::EAudioBus::Voice) == "Voice");

  audio::EAudioBus eBus = audio::EAudioBus::Count;
  REQUIRE(audio::TryParseAudioBus("master", eBus));
  REQUIRE(eBus == audio::EAudioBus::Master);
  REQUIRE(audio::TryParseAudioBus("SFX", eBus));
  REQUIRE(eBus == audio::EAudioBus::SFX);
  REQUIRE(audio::TryParseAudioBus("Music", eBus));
  REQUIRE(eBus == audio::EAudioBus::Music);
  REQUIRE(audio::TryParseAudioBus("ui", eBus));
  REQUIRE(eBus == audio::EAudioBus::UI);
  REQUIRE(audio::TryParseAudioBus("VoIcE", eBus));
  REQUIRE(eBus == audio::EAudioBus::Voice);
  REQUIRE_FALSE(audio::TryParseAudioBus("InvalidBus", eBus));
}

TEST_CASE("F7-02a MiniaudioBackend null device init, playback, pause/stop and generational safety", "[audio][F7-02a]")
{
  audio::CMiniaudioBackend oBackend;
  audio::SMiniaudioBackendConfig oCfg{};
  oCfg.m_bUseNullDevice = true;
  oCfg.m_uSampleRate = 48000u;
  oCfg.m_uChannels = 2u;
  oCfg.m_uPeriodSizeInFrames = 256u;

  REQUIRE(oBackend.Initialize(oCfg));
  REQUIRE(oBackend.IsInitialized());
  REQUIRE(oBackend.IsUsingNullDevice());
  REQUIRE_FALSE(oBackend.IsNullBackend());
  REQUIRE_FALSE(oBackend.IsSuspended());

  const audio::AudioClipHandle hClip = audio::AudioClipHandle::FromParts(1u, 1u);
  audio::AudioClipAsset oTone = audio::AudioClipAsset::CreateProceduralTone(440.0f, 0.5f, 48000u, 1u);
  REQUIRE(oTone.IsValid());
  REQUIRE(oBackend.RegisterDirectClip(hClip, std::move(oTone)));

  audio::AudioSourceDesc oDesc{};
  oDesc.m_hClip = hClip;
  oDesc.m_fVolume = 1.0f;
  oDesc.m_bLooping = true;
  oDesc.m_bSpatialized = false;
  oDesc.m_eBus = audio::EAudioBus::SFX;

  const audio::AudioSourceHandle hSource = oBackend.CreateSource(oDesc);
  REQUIRE(hSource.IsValid());
  REQUIRE(oBackend.IsSourceValid(hSource));
  REQUIRE(oBackend.GetActiveSourceCount() == 1u);
  REQUIRE_FALSE(oBackend.IsPlaying(hSource));

  std::vector<float> vctPcm(512u * 2u, 0.0f);
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) == Catch::Approx(0.0f).margin(1e-6f));

  REQUIRE(oBackend.Play(hSource));
  REQUIRE(oBackend.IsPlaying(hSource));
  REQUIRE(oBackend.GetPlayingSourceCount() == 1u);

  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  const float fPlayingRms = ComputeRms(vctPcm);
  REQUIRE(fPlayingRms > 0.05f);

  // Pause halts output without destroying source (flush miniaudio's anti-click fade ramp first).
  REQUIRE(oBackend.Pause(hSource));
  REQUIRE_FALSE(oBackend.IsPlaying(hSource));
  REQUIRE(oBackend.PumpNullDeviceFrames(1024u, nullptr));
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) == Catch::Approx(0.0f).margin(1e-5f));

  // Resume from pause produces audio again.
  REQUIRE(oBackend.Play(hSource));
  REQUIRE(oBackend.IsPlaying(hSource));
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) > 0.05f);

  // Stop & destroy invalidates stale handle.
  REQUIRE(oBackend.Stop(hSource));
  REQUIRE_FALSE(oBackend.IsPlaying(hSource));
  REQUIRE(oBackend.DestroySource(hSource));
  REQUIRE_FALSE(oBackend.IsSourceValid(hSource));
  REQUIRE_FALSE(oBackend.Play(hSource));
  REQUIRE(oBackend.GetActiveSourceCount() == 0u);

  oBackend.Shutdown();
  REQUIRE_FALSE(oBackend.IsInitialized());
}

TEST_CASE("F7-02a Bus mixing volume, mute and runtime bus routing", "[audio][F7-02a]")
{
  audio::CMiniaudioBackend oBackend;
  audio::SMiniaudioBackendConfig oCfg{};
  oCfg.m_bUseNullDevice = true;
  REQUIRE(oBackend.Initialize(oCfg));

  const audio::AudioClipHandle hClip = audio::AudioClipHandle::FromParts(2u, 1u);
  REQUIRE(oBackend.RegisterDirectClip(
      hClip,
      audio::AudioClipAsset::CreateProceduralTone(440.0f, 0.5f, 48000u, 1u)));

  audio::AudioSourceDesc oSfxDesc{};
  oSfxDesc.m_hClip = hClip;
  oSfxDesc.m_bLooping = true;
  oSfxDesc.m_bSpatialized = false;
  oSfxDesc.m_eBus = audio::EAudioBus::SFX;

  audio::AudioSourceDesc oMusicDesc = oSfxDesc;
  oMusicDesc.m_eBus = audio::EAudioBus::Music;

  const audio::AudioSourceHandle hSfx = oBackend.CreateSource(oSfxDesc);
  const audio::AudioSourceHandle hMusic = oBackend.CreateSource(oMusicDesc);
  REQUIRE(hSfx.IsValid());
  REQUIRE(hMusic.IsValid());

  REQUIRE(oBackend.Play(hSfx));
  REQUIRE(oBackend.Play(hMusic));

  std::vector<float> vctPcm(512u * 2u, 0.0f);
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  const float fFullRms = ComputeRms(vctPcm);
  REQUIRE(fFullRms > 0.1f);

  // Mute SFX: Music remains audible.
  REQUIRE(oBackend.SetBusMuted(audio::EAudioBus::SFX, true));
  REQUIRE(oBackend.IsBusMuted(audio::EAudioBus::SFX));
  REQUIRE(oBackend.GetEffectiveSourceGain(hSfx) == Catch::Approx(0.0f).margin(1e-6f));
  REQUIRE(oBackend.GetEffectiveSourceGain(hMusic) == Catch::Approx(1.0f).margin(1e-6f));

  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  const float fMusicOnlyRms = ComputeRms(vctPcm);
  REQUIRE(fMusicOnlyRms > 0.05f);
  REQUIRE(fMusicOnlyRms < fFullRms);

  // Scale Music volume to 0.25.
  REQUIRE(oBackend.SetBusVolume(audio::EAudioBus::Music, 0.25f));
  REQUIRE(oBackend.GetBusVolume(audio::EAudioBus::Music) == Catch::Approx(0.25f));
  REQUIRE(oBackend.GetEffectiveSourceGain(hMusic) == Catch::Approx(0.25f).margin(1e-5f));

  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  const float fQuarterMusicRms = ComputeRms(vctPcm);
  REQUIRE(fQuarterMusicRms > 0.01f);
  REQUIRE(fQuarterMusicRms < fMusicOnlyRms * 0.5f);

  // Reparent hSfx to UI bus (unmuted) -> becomes audible again.
  REQUIRE(oBackend.SetSourceBus(hSfx, audio::EAudioBus::UI));
  REQUIRE(oBackend.GetEffectiveSourceGain(hSfx) == Catch::Approx(1.0f).margin(1e-5f));

  // Mute Master -> silences all buses (flush miniaudio's gain smoothing ramp first).
  REQUIRE(oBackend.SetBusMuted(audio::EAudioBus::Master, true));
  REQUIRE(oBackend.GetEffectiveSourceGain(hSfx) == Catch::Approx(0.0f).margin(1e-6f));
  REQUIRE(oBackend.GetEffectiveSourceGain(hMusic) == Catch::Approx(0.0f).margin(1e-6f));

  REQUIRE(oBackend.PumpNullDeviceFrames(1024u, nullptr));
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) == Catch::Approx(0.0f).margin(1e-5f));

  oBackend.Shutdown();
}

TEST_CASE("F7-02a VFS-ready streaming IAudioDataSource and concurrent cloned cursors", "[audio][F7-02a]")
{
  CMemoryAudioStreamResolver oResolver;
  oResolver.Mount("audio/theme.wav", BuildInMemorySineWav(330.0f, 0.25f, 48000u, 1u));

  assets::CAssetManager oAssets;
  // Low stream threshold (64 bytes) forces streaming path via IAudioStreamResolver.
  REQUIRE(audio::CAudioClipLoader::RegisterDefaultExtensions(oAssets, 64u, &oResolver));

  const audio::AudioClipHandle hClip = oAssets.Load<audio::AudioClipAsset>("audio/theme.wav");
  REQUIRE(hClip.IsValid());

  const audio::AudioClipAsset* pClip = oAssets.Get(hClip);
  REQUIRE(pClip != nullptr);
  REQUIRE(pClip->m_bPreferStreaming);
  REQUIRE(pClip->m_pStreamPrototype != nullptr);
  REQUIRE(pClip->m_uSampleRate == 48000u);
  REQUIRE(pClip->m_uChannels == 1u);

  audio::CMiniaudioBackend oBackend;
  audio::SMiniaudioBackendConfig oCfg{};
  oCfg.m_bUseNullDevice = true;
  oCfg.m_pAssetManager = &oAssets;
  oCfg.m_pStreamResolver = &oResolver;
  REQUIRE(oBackend.Initialize(oCfg));

  audio::AudioSourceDesc oDesc{};
  oDesc.m_hClip = hClip;
  oDesc.m_bStreaming = true;
  oDesc.m_bLooping = true;
  oDesc.m_bSpatialized = false;
  oDesc.m_eBus = audio::EAudioBus::Music;

  // Spawn two concurrent streaming voices over the same asset (independent cloned cursors).
  const audio::AudioSourceHandle hVoiceA = oBackend.CreateSource(oDesc);
  const audio::AudioSourceHandle hVoiceB = oBackend.CreateSource(oDesc);
  REQUIRE(hVoiceA.IsValid());
  REQUIRE(hVoiceB.IsValid());
  REQUIRE(oBackend.Play(hVoiceA));
  REQUIRE(oBackend.Play(hVoiceB));

  std::vector<float> vctPcm(512u * 2u, 0.0f);
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) > 0.05f);

  REQUIRE(oBackend.DestroySource(hVoiceA));
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) > 0.02f);

  REQUIRE(oBackend.DestroySource(hVoiceB));
  oBackend.Shutdown();
}

TEST_CASE("F7-02a Suspend and Resume preserve handles and pause mixer deterministically", "[audio][F7-02a]")
{
  audio::CMiniaudioBackend oBackend;
  audio::SMiniaudioBackendConfig oCfg{};
  oCfg.m_bUseNullDevice = true;
  REQUIRE(oBackend.Initialize(oCfg));

  const audio::AudioClipHandle hClip = audio::AudioClipHandle::FromParts(3u, 1u);
  REQUIRE(oBackend.RegisterDirectClip(
      hClip,
      audio::AudioClipAsset::CreateProceduralTone(520.0f, 0.5f, 48000u, 1u)));

  audio::AudioSourceDesc oDesc{};
  oDesc.m_hClip = hClip;
  oDesc.m_bLooping = true;
  oDesc.m_bSpatialized = false;
  const audio::AudioSourceHandle hSource = oBackend.CreateSource(oDesc);
  REQUIRE(hSource.IsValid());
  REQUIRE(oBackend.Play(hSource));

  std::vector<float> vctPcm(512u * 2u, 0.0f);
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) > 0.05f);

  REQUIRE(oBackend.Suspend());
  REQUIRE(oBackend.IsSuspended());
  REQUIRE(oBackend.IsSourceValid(hSource));
  REQUIRE(oBackend.IsPlaying(hSource));

  // While suspended, null device pump outputs silence.
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) == Catch::Approx(0.0f).margin(1e-6f));

  // Resume restores playback cleanly without recreating handles.
  REQUIRE(oBackend.Resume());
  REQUIRE_FALSE(oBackend.IsSuspended());
  REQUIRE(oBackend.IsSourceValid(hSource));
  REQUIRE(oBackend.IsPlaying(hSource));
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  REQUIRE(ComputeRms(vctPcm) > 0.05f);

  oBackend.Shutdown();
}

TEST_CASE("F7-02b Distance attenuation models and Right-Handed Y-Up stereo panning", "[audio][F7-02b]")
{
  REQUIRE(audio::ComputeDistanceAttenuation(0.5f, 1.0f, 10.0f, audio::EAudioAttenuationModel::InverseDistanceClamped)
          == Catch::Approx(1.0f));
  REQUIRE(audio::ComputeDistanceAttenuation(2.0f, 1.0f, 10.0f, audio::EAudioAttenuationModel::InverseDistanceClamped)
          == Catch::Approx(0.5f));
  REQUIRE(audio::ComputeDistanceAttenuation(20.0f, 1.0f, 10.0f, audio::EAudioAttenuationModel::InverseDistanceClamped)
          == Catch::Approx(0.1f));

  REQUIRE(audio::ComputeDistanceAttenuation(5.5f, 1.0f, 10.0f, audio::EAudioAttenuationModel::LinearClamped)
          == Catch::Approx(0.5f));
  REQUIRE(audio::ComputeDistanceAttenuation(10.0f, 1.0f, 10.0f, audio::EAudioAttenuationModel::LinearClamped)
          == Catch::Approx(0.0f));

  REQUIRE(audio::ComputeDistanceAttenuation(2.0f, 1.0f, 10.0f, audio::EAudioAttenuationModel::ExponentialClamped)
          == Catch::Approx(0.25f));
  REQUIRE(audio::ComputeDistanceAttenuation(100.0f, 1.0f, 10.0f, audio::EAudioAttenuationModel::None)
          == Catch::Approx(1.0f));

  const core::math::Vec3 v3ListenerPos(0.0f, 0.0f, 0.0f);
  const core::math::Quat qIdentity = core::math::Quat::Identity();

  // Source at +X -> right ear (+1.0 pan).
  const auto oRightEval = audio::EvaluateSpatialVoice3D(
      core::math::Vec3(5.0f, 0.0f, 0.0f), v3ListenerPos, qIdentity, 1.0f, 50.0f);
  REQUIRE(oRightEval.m_fStereoPan == Catch::Approx(1.0f).margin(1e-4f));
  REQUIRE(oRightEval.m_fDistance == Catch::Approx(5.0f).margin(1e-4f));

  // Source at -X -> left ear (-1.0 pan).
  const auto oLeftEval = audio::EvaluateSpatialVoice3D(
      core::math::Vec3(-5.0f, 0.0f, 0.0f), v3ListenerPos, qIdentity, 1.0f, 50.0f);
  REQUIRE(oLeftEval.m_fStereoPan == Catch::Approx(-1.0f).margin(1e-4f));

  // Source directly ahead (-Z) -> centered (0.0 pan).
  const auto oFrontEval = audio::EvaluateSpatialVoice3D(
      core::math::Vec3(0.0f, 0.0f, -5.0f), v3ListenerPos, qIdentity, 1.0f, 50.0f);
  REQUIRE(oFrontEval.m_fStereoPan == Catch::Approx(0.0f).margin(1e-4f));

  // Rotate listener +90 deg around +Y (faces -X, so -Z becomes listener's +X / right).
  const core::math::Quat qTurnLeft90 =
      core::math::Quat::FromAxisAngle(core::math::Vec3::UnitY(), core::math::kHalfPi);
  const auto oRotatedEval = audio::EvaluateSpatialVoice3D(
      core::math::Vec3(0.0f, 0.0f, -5.0f), v3ListenerPos, qTurnLeft90, 1.0f, 50.0f);
  REQUIRE(oRotatedEval.m_fStereoPan == Catch::Approx(1.0f).margin(1e-4f));
}

TEST_CASE("F7-02b CAudioEcsSystem Transform sync, panning, HRTF hook, orphan reclamation and StopAllLevelVoices", "[audio][F7-02b]")
{
  audio::CMiniaudioBackend oBackend;
  audio::SMiniaudioBackendConfig oCfg{};
  oCfg.m_bUseNullDevice = true;
  REQUIRE(oBackend.Initialize(oCfg));

  const audio::AudioClipHandle hClip = audio::AudioClipHandle::FromParts(10u, 1u);
  REQUIRE(oBackend.RegisterDirectClip(
      hClip,
      audio::AudioClipAsset::CreateProceduralTone(440.0f, 0.5f, 48000u, 1u)));

  CMockHrtfSpatializer oHrtfMock;
  audio::CAudioEcsSystem oAudioSystem;
  audio::SAudioEcsSystemConfig oSysCfg{};
  oSysCfg.m_uMaxPhysicalVoices = 8u;
  REQUIRE(oAudioSystem.Initialize(&oBackend, nullptr, oSysCfg));
  oAudioSystem.SetSpatializerExtension(&oHrtfMock);

  ecs::CRegistry oRegistry;
  scene::CTransformHierarchy oHierarchy;

  // Listener at origin facing -Z.
  const ecs::Entity hListener = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hListener);
  auto& rListener = oRegistry.Emplace<scene::AudioListener>(hListener);
  rListener.m_fMasterVolume = 1.0f;
  rListener.m_bActive = true;

  // Level-scoped spatial source on the right (+X = 4.0) with PlayOnAwake.
  const ecs::Entity hLevelEmitter = oRegistry.CreateEntity();
  auto& rLevelTx = oRegistry.Emplace<scene::Transform>(hLevelEmitter);
  scene::CTransformHierarchy::SetLocalPosition(rLevelTx, core::math::Vec3(4.0f, 0.0f, 0.0f));
  auto& rLevelSrc = oRegistry.Emplace<scene::AudioSource>(hLevelEmitter);
  rLevelSrc.m_hClip = hClip;
  rLevelSrc.m_bLooping = true;
  rLevelSrc.m_bSpatialized = true;
  rLevelSrc.m_bPlayOnAwake = true;
  rLevelSrc.m_fMinDistance = 1.0f;
  rLevelSrc.m_fMaxDistance = 20.0f;
  rLevelSrc.m_bPersistentAcrossScenes = false;

  // Persistent source (e.g. menu/global BGM) with HRTF enabled.
  const ecs::Entity hPersistentEmitter = oRegistry.CreateEntity();
  auto& rPersistTx = oRegistry.Emplace<scene::Transform>(hPersistentEmitter);
  scene::CTransformHierarchy::SetLocalPosition(rPersistTx, core::math::Vec3(0.0f, 0.0f, -2.0f));
  auto& rPersistSrc = oRegistry.Emplace<scene::AudioSource>(hPersistentEmitter);
  rPersistSrc.m_hClip = hClip;
  rPersistSrc.m_bLooping = true;
  rPersistSrc.m_bSpatialized = true;
  rPersistSrc.m_bPlayOnAwake = true;
  rPersistSrc.m_bPersistentAcrossScenes = true;
  rPersistSrc.m_bEnableHrtf = true;

  oHierarchy.UpdateWorldTransforms(oRegistry);

  const audio::SAudioEcsTickStats oTick1 = oAudioSystem.Tick(oRegistry, 0.016f);
  REQUIRE(oTick1.m_uActiveListeners == 1u);
  REQUIRE(oTick1.m_uSyncedSourceEntities == 2u);
  REQUIRE(oTick1.m_uActiveVoices == 2u);
  REQUIRE(oAudioSystem.IsEntityPlaying(oRegistry, hLevelEmitter));
  REQUIRE(oAudioSystem.IsEntityPlaying(oRegistry, hPersistentEmitter));

  // Verify spatial panning & attenuation on right emitter.
  const auto oSpatialRight = oAudioSystem.EvaluateEntitySpatialState(oRegistry, hLevelEmitter);
  REQUIRE(oSpatialRight.m_fStereoPan == Catch::Approx(1.0f).margin(1e-4f));
  REQUIRE(oSpatialRight.m_fAttenuationGain == Catch::Approx(0.25f).margin(1e-4f));
  const audio::AudioSourceHandle hLevelVoice =
      oRegistry.Get<scene::AudioSource>(hLevelEmitter).m_hRuntimeSource;
  REQUIRE(hLevelVoice.IsValid());
  REQUIRE(oBackend.GetEffectiveSourcePan(hLevelVoice) == Catch::Approx(1.0f).margin(1e-4f));

  // Verify HRTF extension was invoked on hPersistentEmitter.
  REQUIRE(oHrtfMock.m_uEvalCount >= 1u);
  const auto oHrtfEval = oAudioSystem.EvaluateEntitySpatialState(oRegistry, hPersistentEmitter);
  REQUIRE(oHrtfEval.m_fStereoPan == Catch::Approx(-0.75f).margin(1e-4f));
  REQUIRE(oHrtfEval.m_fLowPassCutoffNormalized == Catch::Approx(0.65f).margin(1e-4f));

  // Verify actual stereo PCM panning in null mixer (stop persistent so we isolate hLevelEmitter).
  REQUIRE(oAudioSystem.StopEntity(oRegistry, hPersistentEmitter));
  REQUIRE(oBackend.PumpNullDeviceFrames(1024u, nullptr));
  std::vector<float> vctPcm(512u * 2u, 0.0f);
  REQUIRE(oBackend.PumpNullDeviceFrames(512u, vctPcm.data()));
  const float fLeftRms = ComputeChannelRms(vctPcm, 2u, 0u);
  const float fRightRms = ComputeChannelRms(vctPcm, 2u, 1u);
  REQUIRE(fRightRms > fLeftRms);

  // Move hLevelEmitter to -X = -4.0 -> pan flips to left.
  scene::CTransformHierarchy::SetLocalPosition(
      oRegistry.Get<scene::Transform>(hLevelEmitter),
      core::math::Vec3(-4.0f, 0.0f, 0.0f));
  oHierarchy.UpdateWorldTransforms(oRegistry);
  (void)oAudioSystem.Tick(oRegistry, 0.016f);
  REQUIRE(oBackend.GetEffectiveSourcePan(hLevelVoice) == Catch::Approx(-1.0f).margin(1e-4f));

  // Destroying an entity automatically reclaims its runtime voice on next Tick().
  const audio::AudioSourceHandle hDestroyedVoice = hLevelVoice;
  REQUIRE(oRegistry.DestroyEntity(hLevelEmitter));
  const audio::SAudioEcsTickStats oTickReclaim = oAudioSystem.Tick(oRegistry, 0.016f);
  REQUIRE(oTickReclaim.m_uReclaimedDestroyedEntityVoices == 1u);
  REQUIRE_FALSE(oBackend.IsSourceValid(hDestroyedVoice));
  REQUIRE(oAudioSystem.GetTrackedVoiceCount() == 1u);
  REQUIRE(oBackend.GetActiveSourceCount() == 1u);

  // Spawn another level-scoped entity and test StopAllLevelVoices (preserves persistent).
  const ecs::Entity hTempLevel = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hTempLevel);
  auto& rTempSrc = oRegistry.Emplace<scene::AudioSource>(hTempLevel);
  rTempSrc.m_hClip = hClip;
  rTempSrc.m_bLooping = true;
  rTempSrc.m_bPersistentAcrossScenes = false;
  REQUIRE(oAudioSystem.PlayEntity(oRegistry, hTempLevel));
  REQUIRE(oAudioSystem.PlayEntity(oRegistry, hPersistentEmitter));
  REQUIRE(oAudioSystem.GetTrackedVoiceCount() == 2u);

  const uint32_t uStoppedLevel = oAudioSystem.StopAllLevelVoices(oRegistry, false);
  REQUIRE(uStoppedLevel == 1u);
  REQUIRE(oAudioSystem.GetTrackedVoiceCount() == 1u);
  REQUIRE_FALSE(rTempSrc.m_hRuntimeSource.IsValid());
  REQUIRE(oAudioSystem.IsEntityPlaying(oRegistry, hPersistentEmitter));

  // StopAllLevelVoices(..., true) stops persistent voices too.
  const uint32_t uStoppedAll = oAudioSystem.StopAllLevelVoices(oRegistry, true);
  REQUIRE(uStoppedAll == 1u);
  REQUIRE(oAudioSystem.GetTrackedVoiceCount() == 0u);
  REQUIRE(oBackend.GetActiveSourceCount() == 0u);
  REQUIRE(oHrtfMock.m_uReleaseCount >= 3u);

  oAudioSystem.Shutdown();
  oBackend.Shutdown();
}

TEST_CASE("F7-02b CAudioEcsSystem voice pooling recycles stopped voices at capacity", "[audio][F7-02b]")
{
  audio::CMiniaudioBackend oBackend;
  audio::SMiniaudioBackendConfig oCfg{};
  oCfg.m_bUseNullDevice = true;
  REQUIRE(oBackend.Initialize(oCfg));

  const audio::AudioClipHandle hClip = audio::AudioClipHandle::FromParts(20u, 1u);
  REQUIRE(oBackend.RegisterDirectClip(
      hClip,
      audio::AudioClipAsset::CreateProceduralTone(440.0f, 0.5f, 48000u, 1u)));

  audio::CAudioEcsSystem oAudioSystem;
  audio::SAudioEcsSystemConfig oSysCfg{};
  oSysCfg.m_uMaxPhysicalVoices = 2u;
  REQUIRE(oAudioSystem.Initialize(&oBackend, nullptr, oSysCfg));

  ecs::CRegistry oRegistry;
  const ecs::Entity hE1 = oRegistry.CreateEntity();
  const ecs::Entity hE2 = oRegistry.CreateEntity();
  const ecs::Entity hE3 = oRegistry.CreateEntity();

  auto& rS1 = oRegistry.Emplace<scene::AudioSource>(hE1);
  rS1.m_hClip = hClip;
  rS1.m_bLooping = true;

  auto& rS2 = oRegistry.Emplace<scene::AudioSource>(hE2);
  rS2.m_hClip = hClip;
  rS2.m_bLooping = true;

  auto& rS3 = oRegistry.Emplace<scene::AudioSource>(hE3);
  rS3.m_hClip = hClip;
  rS3.m_bLooping = true;

  REQUIRE(oAudioSystem.PlayEntity(oRegistry, hE1));
  REQUIRE(oAudioSystem.PlayEntity(oRegistry, hE2));
  REQUIRE(oAudioSystem.GetTrackedVoiceCount() == 2u);

  // Pool is full with 2 active playing voices -> 3rd cannot evict active playing voices.
  REQUIRE_FALSE(oAudioSystem.PlayEntity(oRegistry, hE3));

  // Stop hE1 -> now hE3 can recycle the stopped voice slot cleanly.
  REQUIRE(oAudioSystem.StopEntity(oRegistry, hE1));
  REQUIRE(oAudioSystem.PlayEntity(oRegistry, hE3));
  REQUIRE(oAudioSystem.GetTrackedVoiceCount() == 2u);
  REQUIRE_FALSE(oRegistry.Get<scene::AudioSource>(hE1).m_hRuntimeSource.IsValid());
  REQUIRE(oAudioSystem.IsEntityPlaying(oRegistry, hE3));

  oAudioSystem.Shutdown();
  oBackend.Shutdown();
}
