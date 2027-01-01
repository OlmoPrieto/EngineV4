#include "audio/MiniaudioBackend.h"

#include "assets/AssetManager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <vector>

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wsign-compare"
#if defined(__clang__)
#pragma GCC diagnostic ignored "-Wgnu-zero-variadic-macro-arguments"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#elif defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#include "miniaudio.h"

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace audio
{

namespace
{

constexpr size_t kBusCount = static_cast<size_t>(EAudioBus::Count);

[[nodiscard]] size_t BusToIndex(EAudioBus _eBus) noexcept
{
  const size_t uIdx = static_cast<size_t>(_eBus);
  return (uIdx < kBusCount) ? uIdx : static_cast<size_t>(EAudioBus::SFX);
}

ma_result OnCustomDataSourceRead(
    ma_decoder* _pDecoder,
    void* _pBufferOut,
    size_t _uBytesToRead,
    size_t* _pBytesRead)
{
  if ((_pDecoder == nullptr) || (_pDecoder->pUserData == nullptr) || (_pBufferOut == nullptr))
  {
    return MA_INVALID_ARGS;
  }

  auto* pStream = static_cast<IAudioDataSource*>(_pDecoder->pUserData);
  size_t uRead = 0u;
  if (!pStream->Read(_pBufferOut, _uBytesToRead, uRead))
  {
    if (_pBytesRead != nullptr)
    {
      *_pBytesRead = 0u;
    }
    return MA_IO_ERROR;
  }

  if (_pBytesRead != nullptr)
  {
    *_pBytesRead = uRead;
  }
  return MA_SUCCESS;
}

ma_result OnCustomDataSourceSeek(
    ma_decoder* _pDecoder,
    ma_int64 _iByteOffset,
    ma_seek_origin _eOrigin)
{
  if ((_pDecoder == nullptr) || (_pDecoder->pUserData == nullptr))
  {
    return MA_INVALID_ARGS;
  }

  EAudioSeekOrigin eMappedOrigin = EAudioSeekOrigin::Begin;
  switch (_eOrigin)
  {
    case ma_seek_origin_start:
      eMappedOrigin = EAudioSeekOrigin::Begin;
      break;
    case ma_seek_origin_current:
      eMappedOrigin = EAudioSeekOrigin::Current;
      break;
    case ma_seek_origin_end:
      eMappedOrigin = EAudioSeekOrigin::End;
      break;
    default:
      return MA_INVALID_ARGS;
  }

  auto* pStream = static_cast<IAudioDataSource*>(_pDecoder->pUserData);
  return pStream->Seek(static_cast<int64_t>(_iByteOffset), eMappedOrigin) ? MA_SUCCESS : MA_IO_ERROR;
}

enum class EVoiceSourceKind : uint8_t
{
  None = 0u,
  AudioBuffer,
  DecoderMemory,
  DecoderStream,
  DecoderFile
};

// Heap-allocated node with stable address so CResourcePool swap-and-pop never invalidates
// pointers held internally by miniaudio's node graph.
struct SMiniaudioVoiceNode
{
  EVoiceSourceKind m_eKind = EVoiceSourceKind::None;
  bool m_bSoundInitialized = false;
  bool m_bBufferInitialized = false;
  bool m_bDecoderInitialized = false;

  std::vector<uint8_t> m_vctOwnedData{};
  std::unique_ptr<IAudioDataSource> m_pStream{};
  ma_audio_buffer m_oAudioBuffer{};
  ma_decoder m_oDecoder{};
  ma_sound m_oSound{};

  ~SMiniaudioVoiceNode() noexcept
  {
    Release();
  }

  void Release() noexcept
  {
    if (m_bSoundInitialized)
    {
      ma_sound_uninit(&m_oSound);
      m_bSoundInitialized = false;
    }
    if (m_bDecoderInitialized)
    {
      ma_decoder_uninit(&m_oDecoder);
      m_bDecoderInitialized = false;
    }
    if (m_bBufferInitialized)
    {
      ma_audio_buffer_uninit(&m_oAudioBuffer);
      m_bBufferInitialized = false;
    }
    m_pStream.reset();
    m_vctOwnedData.clear();
    m_eKind = EVoiceSourceKind::None;
  }
};

struct SVoiceRecord
{
  AudioSourceDesc m_oDesc{};
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  core::math::Quat m_qRotation = core::math::Quat::Identity();
  float m_fExplicitPan = 0.0f;
  float m_fEffectiveGain = 1.0f;
  float m_fEffectivePan = 0.0f;
  bool m_bHasExplicitPan = false;
  bool m_bPlaying = false;
  bool m_bPaused = false;
  std::unique_ptr<SMiniaudioVoiceNode> m_pNode{};

  SVoiceRecord() noexcept = default;
  ~SVoiceRecord() noexcept = default;
  SVoiceRecord(SVoiceRecord&&) noexcept = default;
  SVoiceRecord& operator=(SVoiceRecord&&) noexcept = default;
  SVoiceRecord(const SVoiceRecord&) = delete;
  SVoiceRecord& operator=(const SVoiceRecord&) = delete;
};

} // namespace

struct CMiniaudioBackend::SImpl
{
  SMiniaudioBackendConfig m_oConfig{};
  ma_engine m_oEngine{};
  std::array<ma_sound_group, kBusCount> m_aoSubBuses{};
  std::array<bool, kBusCount> m_abSubBusInitialized{};
  std::array<float, kBusCount> m_afBusVolumes{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
  std::array<bool, kBusCount> m_abBusMuted{ false, false, false, false, false };

  core::containers::CResourcePool<SVoiceRecord, scene::AudioSourceTag> m_oSourcePool{};
  std::unordered_map<uint32_t, AudioClipAsset> m_dctDirectClips{};
  std::vector<float> m_vctNullScratch{};

  core::math::Vec3 m_v3ListenerPos = core::math::Vec3::Zero();
  core::math::Quat m_qListenerRot = core::math::Quat::Identity();
  float m_fListenerMasterVolume = 1.0f;

  bool m_bInitialized = false;
  bool m_bEngineInitialized = false;
  bool m_bUsingNullDevice = false;
  bool m_bSuspended = false;

  [[nodiscard]] const AudioClipAsset* FindClip(AudioClipHandle _hClip) const noexcept
  {
    if (!_hClip.IsValid())
    {
      return nullptr;
    }

    const auto oDirectIt = m_dctDirectClips.find(_hClip.Raw());
    if (oDirectIt != m_dctDirectClips.end())
    {
      return &oDirectIt->second;
    }

    if (m_oConfig.m_pAssetManager != nullptr)
    {
      return m_oConfig.m_pAssetManager->Get(_hClip);
    }

    return nullptr;
  }

  [[nodiscard]] ma_sound_group* GetBusGroup(EAudioBus _eBus) noexcept
  {
    const size_t uIdx = BusToIndex(_eBus);
    if ((uIdx == static_cast<size_t>(EAudioBus::Master)) || !m_abSubBusInitialized[uIdx])
    {
      return nullptr;
    }
    return &m_aoSubBuses[uIdx];
  }

  [[nodiscard]] ma_node* GetBusNode(EAudioBus _eBus) noexcept
  {
    ma_sound_group* pGroup = GetBusGroup(_eBus);
    if (pGroup != nullptr)
    {
      return pGroup;
    }
    return ma_engine_get_endpoint(&m_oEngine);
  }

  [[nodiscard]] float ComputeMasterGain() const noexcept
  {
    if (m_abBusMuted[static_cast<size_t>(EAudioBus::Master)])
    {
      return 0.0f;
    }
    return std::max(0.0f, m_afBusVolumes[static_cast<size_t>(EAudioBus::Master)]) *
           std::max(0.0f, m_fListenerMasterVolume);
  }

  [[nodiscard]] float ComputeSubBusGain(EAudioBus _eBus) const noexcept
  {
    const size_t uIdx = BusToIndex(_eBus);
    if (uIdx == static_cast<size_t>(EAudioBus::Master))
    {
      return 1.0f;
    }
    if (m_abBusMuted[uIdx])
    {
      return 0.0f;
    }
    return std::max(0.0f, m_afBusVolumes[uIdx]);
  }

  void ApplyBusGainsToEngine() noexcept
  {
    if (!m_bEngineInitialized)
    {
      return;
    }

    (void)ma_engine_set_volume(&m_oEngine, ComputeMasterGain());

    for (size_t uIdx = 1u; uIdx < kBusCount; ++uIdx)
    {
      if (m_abSubBusInitialized[uIdx])
      {
        const float fGain = ComputeSubBusGain(static_cast<EAudioBus>(uIdx));
        ma_sound_group_set_volume(&m_aoSubBuses[uIdx], fGain);
      }
    }
  }

  void UpdateVoiceSpatialAndGain(AudioSourceHandle _hSource, SVoiceRecord& _rVoice) noexcept
  {
    float fAttenuation = 1.0f;
    float fPan = _rVoice.m_bHasExplicitPan ? _rVoice.m_fExplicitPan : 0.0f;
    float fPitchScale = 1.0f;

    if (_rVoice.m_oDesc.m_bSpatialized)
    {
      SSpatialVoiceEvaluation oEval = EvaluateSpatialVoice3D(
          _rVoice.m_v3Position,
          m_v3ListenerPos,
          m_qListenerRot,
          _rVoice.m_oDesc.m_fMinDistance,
          _rVoice.m_oDesc.m_fMaxDistance,
          _rVoice.m_oDesc.m_eAttenuation);

      if (_rVoice.m_oDesc.m_bEnableHrtf && (m_oConfig.m_pSpatializerExtension != nullptr))
      {
        m_oConfig.m_pSpatializerExtension->EvaluateBinauralVoice(
            _hSource,
            _rVoice.m_v3Position,
            m_v3ListenerPos,
            m_qListenerRot,
            oEval);
      }

      fAttenuation = oEval.m_fAttenuationGain;
      if (!_rVoice.m_bHasExplicitPan)
      {
        fPan = oEval.m_fStereoPan;
      }
      fPitchScale = oEval.m_fDopplerPitchScale;
    }

    const float fLocalVolume = std::max(0.0f, _rVoice.m_oDesc.m_fVolume) * fAttenuation;
    const float fClampedPan = std::clamp(fPan, -1.0f, 1.0f);
    const float fClampedPitch = std::max(0.01f, _rVoice.m_oDesc.m_fPitch * fPitchScale);

    _rVoice.m_fEffectiveGain =
        fLocalVolume * ComputeSubBusGain(_rVoice.m_oDesc.m_eBus) * ComputeMasterGain();
    _rVoice.m_fEffectivePan = fClampedPan;

    if ((_rVoice.m_pNode != nullptr) && _rVoice.m_pNode->m_bSoundInitialized)
    {
      ma_sound_set_volume(&_rVoice.m_pNode->m_oSound, fLocalVolume);
      ma_sound_set_pan(&_rVoice.m_pNode->m_oSound, fClampedPan);
      ma_sound_set_pitch(&_rVoice.m_pNode->m_oSound, fClampedPitch);
      ma_sound_set_looping(
          &_rVoice.m_pNode->m_oSound,
          _rVoice.m_oDesc.m_bLooping ? MA_TRUE : MA_FALSE);
    }
  }

  void UpdateAllVoicesSpatialAndGain() noexcept
  {
    const uint32_t uCount = m_oSourcePool.Size();
    SVoiceRecord* pValues = m_oSourcePool.DenseData();
    const AudioSourceHandle* pHandles = m_oSourcePool.DenseHandles();
    for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
    {
      UpdateVoiceSpatialAndGain(pHandles[uIdx], pValues[uIdx]);
    }
  }

  bool BindClipToVoice(SVoiceRecord& _rVoice, const AudioClipAsset& _roClip) noexcept
  {
    if (!m_bEngineInitialized || !_roClip.IsValid())
    {
      return false;
    }

    auto pNode = std::make_unique<SMiniaudioVoiceNode>();
    ma_sound_group* pBusGroup = GetBusGroup(_rVoice.m_oDesc.m_eBus);
    const ma_uint32 uSoundFlags = MA_SOUND_FLAG_NO_SPATIALIZATION;

    if (_roClip.m_eFormat == EAudioClipFormat::ProceduralPcmF32)
    {
      if (_roClip.m_vctResidentBytes.empty() || (_roClip.m_uChannels == 0u) || (_roClip.m_uTotalPcmFrames == 0ull))
      {
        return false;
      }

      pNode->m_vctOwnedData = _roClip.m_vctResidentBytes;
      ma_audio_buffer_config oBufConfig = ma_audio_buffer_config_init(
          ma_format_f32,
          static_cast<ma_uint32>(_roClip.m_uChannels),
          static_cast<ma_uint64>(_roClip.m_uTotalPcmFrames),
          pNode->m_vctOwnedData.data(),
          nullptr);
      oBufConfig.sampleRate = static_cast<ma_uint32>(_roClip.m_uSampleRate);

      if (ma_audio_buffer_init(&oBufConfig, &pNode->m_oAudioBuffer) != MA_SUCCESS)
      {
        return false;
      }
      pNode->m_bBufferInitialized = true;
      pNode->m_eKind = EVoiceSourceKind::AudioBuffer;

      if (ma_sound_init_from_data_source(
              &m_oEngine,
              &pNode->m_oAudioBuffer,
              uSoundFlags,
              pBusGroup,
              &pNode->m_oSound) != MA_SUCCESS)
      {
        pNode->Release();
        return false;
      }

      pNode->m_bSoundInitialized = true;
      _rVoice.m_pNode = std::move(pNode);
      return true;
    }

    ma_decoder_config oDecConfig = ma_decoder_config_init(
        ma_format_f32,
        static_cast<ma_uint32>(m_oConfig.m_uChannels),
        static_cast<ma_uint32>(m_oConfig.m_uSampleRate));

    const bool bWantsStream = _rVoice.m_oDesc.m_bStreaming || _roClip.m_bPreferStreaming;
    if (bWantsStream || (_roClip.m_pStreamPrototype != nullptr))
    {
      std::unique_ptr<IAudioDataSource> pStream;
      if (_roClip.m_pStreamPrototype != nullptr)
      {
        pStream = _roClip.m_pStreamPrototype->Clone();
      }
      else if (m_oConfig.m_pStreamResolver != nullptr)
      {
        pStream = m_oConfig.m_pStreamResolver->OpenAudioStream(
            _roClip.m_sVirtualPath,
            _roClip.m_sResolvedPath);
      }

      if (pStream != nullptr)
      {
        (void)pStream->Seek(0, EAudioSeekOrigin::Begin);
        pNode->m_pStream = std::move(pStream);

        if (ma_decoder_init(
                OnCustomDataSourceRead,
                OnCustomDataSourceSeek,
                pNode->m_pStream.get(),
                &oDecConfig,
                &pNode->m_oDecoder) != MA_SUCCESS)
        {
          pNode->Release();
          return false;
        }

        pNode->m_bDecoderInitialized = true;
        pNode->m_eKind = EVoiceSourceKind::DecoderStream;

        if (ma_sound_init_from_data_source(
                &m_oEngine,
                &pNode->m_oDecoder,
                uSoundFlags,
                pBusGroup,
                &pNode->m_oSound) != MA_SUCCESS)
        {
          pNode->Release();
          return false;
        }

        pNode->m_bSoundInitialized = true;
        _rVoice.m_pNode = std::move(pNode);
        return true;
      }
    }

    if (!_roClip.m_vctResidentBytes.empty())
    {
      pNode->m_vctOwnedData = _roClip.m_vctResidentBytes;
      if (ma_decoder_init_memory(
              pNode->m_vctOwnedData.data(),
              pNode->m_vctOwnedData.size(),
              &oDecConfig,
              &pNode->m_oDecoder) != MA_SUCCESS)
      {
        pNode->Release();
        return false;
      }

      pNode->m_bDecoderInitialized = true;
      pNode->m_eKind = EVoiceSourceKind::DecoderMemory;

      if (ma_sound_init_from_data_source(
              &m_oEngine,
              &pNode->m_oDecoder,
              uSoundFlags,
              pBusGroup,
              &pNode->m_oSound) != MA_SUCCESS)
      {
        pNode->Release();
        return false;
      }

      pNode->m_bSoundInitialized = true;
      _rVoice.m_pNode = std::move(pNode);
      return true;
    }

    if (!_roClip.m_sResolvedPath.empty())
    {
      if (ma_decoder_init_file(
              _roClip.m_sResolvedPath.c_str(),
              &oDecConfig,
              &pNode->m_oDecoder) != MA_SUCCESS)
      {
        pNode->Release();
        return false;
      }

      pNode->m_bDecoderInitialized = true;
      pNode->m_eKind = EVoiceSourceKind::DecoderFile;

      if (ma_sound_init_from_data_source(
              &m_oEngine,
              &pNode->m_oDecoder,
              uSoundFlags,
              pBusGroup,
              &pNode->m_oSound) != MA_SUCCESS)
      {
        pNode->Release();
        return false;
      }

      pNode->m_bSoundInitialized = true;
      _rVoice.m_pNode = std::move(pNode);
      return true;
    }

    return false;
  }
};

CMiniaudioBackend::CMiniaudioBackend() noexcept
  : m_pImpl(std::make_unique<SImpl>())
{
}

CMiniaudioBackend::~CMiniaudioBackend() noexcept
{
  Shutdown();
}

CMiniaudioBackend::CMiniaudioBackend(CMiniaudioBackend&& _oOther) noexcept = default;
CMiniaudioBackend& CMiniaudioBackend::operator=(CMiniaudioBackend&& _oOther) noexcept = default;

void CMiniaudioBackend::Configure(const SMiniaudioBackendConfig& _roConfig) noexcept
{
  if (m_pImpl != nullptr)
  {
    m_pImpl->m_oConfig = _roConfig;
  }
}

const SMiniaudioBackendConfig& CMiniaudioBackend::GetConfig() const noexcept
{
  return m_pImpl->m_oConfig;
}

bool CMiniaudioBackend::Initialize(const SMiniaudioBackendConfig& _roConfig) noexcept
{
  Configure(_roConfig);
  return Initialize();
}

bool CMiniaudioBackend::Initialize() noexcept
{
  if (m_pImpl == nullptr)
  {
    m_pImpl = std::make_unique<SImpl>();
  }

  if (m_pImpl->m_bInitialized)
  {
    return true;
  }

  SMiniaudioBackendConfig& rCfg = m_pImpl->m_oConfig;
  if (rCfg.m_uMaxVoices == 0u)
  {
    rCfg.m_uMaxVoices = 128u;
  }
  if (rCfg.m_uSampleRate == 0u)
  {
    rCfg.m_uSampleRate = 48000u;
  }
  if (rCfg.m_uChannels == 0u)
  {
    rCfg.m_uChannels = 2u;
  }
  if (rCfg.m_uPeriodSizeInFrames == 0u)
  {
    rCfg.m_uPeriodSizeInFrames = 512u;
  }

  ma_engine_config oEngineConfig = ma_engine_config_init();
  oEngineConfig.channels = static_cast<ma_uint32>(rCfg.m_uChannels);
  oEngineConfig.sampleRate = static_cast<ma_uint32>(rCfg.m_uSampleRate);
  oEngineConfig.periodSizeInFrames = static_cast<ma_uint32>(rCfg.m_uPeriodSizeInFrames);
  oEngineConfig.noDevice = rCfg.m_bUseNullDevice ? MA_TRUE : MA_FALSE;

  ma_result eResult = ma_engine_init(&oEngineConfig, &m_pImpl->m_oEngine);
  bool bUsingNull = rCfg.m_bUseNullDevice;

  if ((eResult != MA_SUCCESS) && !rCfg.m_bUseNullDevice && rCfg.m_bFallbackToNullDeviceOnFailure)
  {
    oEngineConfig.noDevice = MA_TRUE;
    eResult = ma_engine_init(&oEngineConfig, &m_pImpl->m_oEngine);
    bUsingNull = true;
  }

  if (eResult != MA_SUCCESS)
  {
    return false;
  }

  m_pImpl->m_bEngineInitialized = true;
  m_pImpl->m_bUsingNullDevice = bUsingNull;
  m_pImpl->m_bSuspended = false;

  // Initialize the 4 sub-buses (SFX, Music, UI, Voice) feeding Master endpoint.
  m_pImpl->m_abSubBusInitialized.fill(false);
  for (size_t uIdx = 1u; uIdx < kBusCount; ++uIdx)
  {
    if (ma_sound_group_init(&m_pImpl->m_oEngine, 0u, nullptr, &m_pImpl->m_aoSubBuses[uIdx]) != MA_SUCCESS)
    {
      Shutdown();
      return false;
    }
    m_pImpl->m_abSubBusInitialized[uIdx] = true;
  }

  m_pImpl->m_afBusVolumes = { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };
  m_pImpl->m_abBusMuted = { false, false, false, false, false };
  m_pImpl->m_v3ListenerPos = core::math::Vec3::Zero();
  m_pImpl->m_qListenerRot = core::math::Quat::Identity();
  m_pImpl->m_fListenerMasterVolume = 1.0f;

  m_pImpl->m_oSourcePool.Reserve(rCfg.m_uMaxVoices);
  m_pImpl->ApplyBusGainsToEngine();
  m_pImpl->m_bInitialized = true;
  return true;
}

void CMiniaudioBackend::Shutdown() noexcept
{
  if (m_pImpl == nullptr)
  {
    return;
  }

  // Release all voices first so every ma_sound detaches cleanly before groups and engine uninit.
  const uint32_t uCount = m_pImpl->m_oSourcePool.Size();
  const AudioSourceHandle* pHandles = m_pImpl->m_oSourcePool.DenseHandles();
  SVoiceRecord* pVoices = m_pImpl->m_oSourcePool.DenseData();
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    if (m_pImpl->m_oConfig.m_pSpatializerExtension != nullptr)
    {
      m_pImpl->m_oConfig.m_pSpatializerExtension->OnVoiceReleased(pHandles[uIdx]);
    }
    if (pVoices[uIdx].m_pNode != nullptr)
    {
      pVoices[uIdx].m_pNode->Release();
    }
  }
  m_pImpl->m_oSourcePool.Clear();

  for (size_t uIdx = 1u; uIdx < kBusCount; ++uIdx)
  {
    if (m_pImpl->m_abSubBusInitialized[uIdx])
    {
      ma_sound_group_uninit(&m_pImpl->m_aoSubBuses[uIdx]);
      m_pImpl->m_abSubBusInitialized[uIdx] = false;
    }
  }

  if (m_pImpl->m_bEngineInitialized)
  {
    ma_engine_uninit(&m_pImpl->m_oEngine);
    m_pImpl->m_bEngineInitialized = false;
  }

  m_pImpl->m_dctDirectClips.clear();
  m_pImpl->m_vctNullScratch.clear();
  m_pImpl->m_bUsingNullDevice = false;
  m_pImpl->m_bSuspended = false;
  m_pImpl->m_bInitialized = false;
}

void CMiniaudioBackend::Update(float _fDeltaSeconds) noexcept
{
  (void)_fDeltaSeconds;
  if ((m_pImpl == nullptr) || !m_pImpl->m_bInitialized || m_pImpl->m_bSuspended)
  {
    return;
  }

  // Synchronize playback completion state for non-looping voices.
  const uint32_t uCount = m_pImpl->m_oSourcePool.Size();
  SVoiceRecord* pVoices = m_pImpl->m_oSourcePool.DenseData();
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    SVoiceRecord& rVoice = pVoices[uIdx];
    if (rVoice.m_bPlaying && !rVoice.m_oDesc.m_bLooping &&
        (rVoice.m_pNode != nullptr) && rVoice.m_pNode->m_bSoundInitialized)
    {
      if (ma_sound_at_end(&rVoice.m_pNode->m_oSound) == MA_TRUE)
      {
        rVoice.m_bPlaying = false;
      }
    }
  }
}

bool CMiniaudioBackend::IsInitialized() const noexcept
{
  return (m_pImpl != nullptr) && m_pImpl->m_bInitialized;
}

bool CMiniaudioBackend::IsNullBackend() const noexcept
{
  return false;
}

bool CMiniaudioBackend::Suspend() noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  if (m_pImpl->m_bSuspended)
  {
    return true;
  }

  if (!m_pImpl->m_bUsingNullDevice)
  {
    if (ma_engine_stop(&m_pImpl->m_oEngine) != MA_SUCCESS)
    {
      return false;
    }
  }

  m_pImpl->m_bSuspended = true;
  return true;
}

bool CMiniaudioBackend::Resume() noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  if (!m_pImpl->m_bSuspended)
  {
    return true;
  }

  if (!m_pImpl->m_bUsingNullDevice)
  {
    if (ma_engine_start(&m_pImpl->m_oEngine) != MA_SUCCESS)
    {
      return false;
    }
  }

  m_pImpl->m_bSuspended = false;
  return true;
}

bool CMiniaudioBackend::IsSuspended() const noexcept
{
  return (m_pImpl != nullptr) && m_pImpl->m_bSuspended;
}

bool CMiniaudioBackend::SetBusVolume(EAudioBus _eBus, float _fVolume) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  const size_t uIdx = BusToIndex(_eBus);
  m_pImpl->m_afBusVolumes[uIdx] = std::max(0.0f, _fVolume);
  m_pImpl->ApplyBusGainsToEngine();
  m_pImpl->UpdateAllVoicesSpatialAndGain();
  return true;
}

float CMiniaudioBackend::GetBusVolume(EAudioBus _eBus) const noexcept
{
  if (m_pImpl == nullptr)
  {
    return 1.0f;
  }
  return m_pImpl->m_afBusVolumes[BusToIndex(_eBus)];
}

bool CMiniaudioBackend::SetBusMuted(EAudioBus _eBus, bool _bMuted) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  const size_t uIdx = BusToIndex(_eBus);
  m_pImpl->m_abBusMuted[uIdx] = _bMuted;
  m_pImpl->ApplyBusGainsToEngine();
  m_pImpl->UpdateAllVoicesSpatialAndGain();
  return true;
}

bool CMiniaudioBackend::IsBusMuted(EAudioBus _eBus) const noexcept
{
  if (m_pImpl == nullptr)
  {
    return false;
  }
  return m_pImpl->m_abBusMuted[BusToIndex(_eBus)];
}

AudioSourceHandle CMiniaudioBackend::CreateSource(const AudioSourceDesc& _rDesc) noexcept
{
  if (!IsInitialized())
  {
    return AudioSourceHandle::Invalid();
  }

  if (m_pImpl->m_oSourcePool.Size() >= m_pImpl->m_oConfig.m_uMaxVoices)
  {
    return AudioSourceHandle::Invalid();
  }

  SVoiceRecord oVoice{};
  oVoice.m_oDesc = _rDesc;

  if (_rDesc.m_hClip.IsValid())
  {
    const AudioClipAsset* pClip = m_pImpl->FindClip(_rDesc.m_hClip);
    if (pClip != nullptr)
    {
      (void)m_pImpl->BindClipToVoice(oVoice, *pClip);
    }
  }

  const AudioSourceHandle hSource = m_pImpl->m_oSourcePool.Create(std::move(oVoice));
  if (!hSource.IsValid())
  {
    return AudioSourceHandle::Invalid();
  }

  SVoiceRecord* pStored = m_pImpl->m_oSourcePool.TryGet(hSource);
  if (pStored != nullptr)
  {
    m_pImpl->UpdateVoiceSpatialAndGain(hSource, *pStored);
  }
  return hSource;
}

bool CMiniaudioBackend::DestroySource(AudioSourceHandle _hSource) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  if (m_pImpl->m_oConfig.m_pSpatializerExtension != nullptr)
  {
    m_pImpl->m_oConfig.m_pSpatializerExtension->OnVoiceReleased(_hSource);
  }

  if (pVoice->m_pNode != nullptr)
  {
    pVoice->m_pNode->Release();
  }

  return m_pImpl->m_oSourcePool.Destroy(_hSource);
}

bool CMiniaudioBackend::IsSourceValid(AudioSourceHandle _hSource) const noexcept
{
  if (!IsInitialized())
  {
    return false;
  }
  return m_pImpl->m_oSourcePool.IsValid(_hSource);
}

bool CMiniaudioBackend::Play(AudioSourceHandle _hSource) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  if ((pVoice->m_pNode != nullptr) && pVoice->m_pNode->m_bSoundInitialized)
  {
    if (!pVoice->m_bPaused || (ma_sound_at_end(&pVoice->m_pNode->m_oSound) == MA_TRUE))
    {
      (void)ma_sound_seek_to_pcm_frame(&pVoice->m_pNode->m_oSound, 0u);
    }

    if (ma_sound_start(&pVoice->m_pNode->m_oSound) != MA_SUCCESS)
    {
      return false;
    }
  }

  pVoice->m_bPlaying = true;
  pVoice->m_bPaused = false;
  return true;
}

bool CMiniaudioBackend::Pause(AudioSourceHandle _hSource) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  if ((pVoice->m_pNode != nullptr) && pVoice->m_pNode->m_bSoundInitialized)
  {
    (void)ma_sound_stop(&pVoice->m_pNode->m_oSound);
  }

  pVoice->m_bPlaying = false;
  pVoice->m_bPaused = true;
  return true;
}

bool CMiniaudioBackend::Stop(AudioSourceHandle _hSource) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  if ((pVoice->m_pNode != nullptr) && pVoice->m_pNode->m_bSoundInitialized)
  {
    (void)ma_sound_stop(&pVoice->m_pNode->m_oSound);
    (void)ma_sound_seek_to_pcm_frame(&pVoice->m_pNode->m_oSound, 0u);
  }

  pVoice->m_bPlaying = false;
  pVoice->m_bPaused = false;
  return true;
}

bool CMiniaudioBackend::IsPlaying(AudioSourceHandle _hSource) const noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  const SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if ((pVoice == nullptr) || !pVoice->m_bPlaying)
  {
    return false;
  }

  if (!m_pImpl->m_bSuspended && !pVoice->m_oDesc.m_bLooping &&
      (pVoice->m_pNode != nullptr) && pVoice->m_pNode->m_bSoundInitialized)
  {
    if (ma_sound_at_end(&pVoice->m_pNode->m_oSound) == MA_TRUE)
    {
      return false;
    }
  }

  return true;
}

bool CMiniaudioBackend::SetSourceVolume(AudioSourceHandle _hSource, float _fVolume) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  pVoice->m_oDesc.m_fVolume = std::max(0.0f, _fVolume);
  m_pImpl->UpdateVoiceSpatialAndGain(_hSource, *pVoice);
  return true;
}

bool CMiniaudioBackend::SetSourcePitch(AudioSourceHandle _hSource, float _fPitch) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  pVoice->m_oDesc.m_fPitch = std::max(0.01f, _fPitch);
  m_pImpl->UpdateVoiceSpatialAndGain(_hSource, *pVoice);
  return true;
}

bool CMiniaudioBackend::SetSourceLooping(AudioSourceHandle _hSource, bool _bLooping) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  pVoice->m_oDesc.m_bLooping = _bLooping;
  if ((pVoice->m_pNode != nullptr) && pVoice->m_pNode->m_bSoundInitialized)
  {
    ma_sound_set_looping(&pVoice->m_pNode->m_oSound, _bLooping ? MA_TRUE : MA_FALSE);
  }
  return true;
}

bool CMiniaudioBackend::SetSourceBus(AudioSourceHandle _hSource, EAudioBus _eBus) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  pVoice->m_oDesc.m_eBus = _eBus;
  if ((pVoice->m_pNode != nullptr) && pVoice->m_pNode->m_bSoundInitialized)
  {
    ma_node* pTargetBusNode = m_pImpl->GetBusNode(_eBus);
    if (pTargetBusNode != nullptr)
    {
      (void)ma_node_attach_output_bus(&pVoice->m_pNode->m_oSound, 0u, pTargetBusNode, 0u);
    }
  }

  m_pImpl->UpdateVoiceSpatialAndGain(_hSource, *pVoice);
  return true;
}

bool CMiniaudioBackend::SetSourcePan(AudioSourceHandle _hSource, float _fPan) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  pVoice->m_fExplicitPan = std::clamp(_fPan, -1.0f, 1.0f);
  pVoice->m_bHasExplicitPan = true;
  m_pImpl->UpdateVoiceSpatialAndGain(_hSource, *pVoice);
  return true;
}

bool CMiniaudioBackend::SetSourceDistanceRange(
    AudioSourceHandle _hSource,
    float _fMinDistance,
    float _fMaxDistance,
    EAudioAttenuationModel _eModel) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  pVoice->m_oDesc.m_fMinDistance = std::max(0.001f, _fMinDistance);
  pVoice->m_oDesc.m_fMaxDistance = std::max(pVoice->m_oDesc.m_fMinDistance, _fMaxDistance);
  pVoice->m_oDesc.m_eAttenuation = _eModel;
  m_pImpl->UpdateVoiceSpatialAndGain(_hSource, *pVoice);
  return true;
}

bool CMiniaudioBackend::SetSourceTransform(
    AudioSourceHandle _hSource,
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation) noexcept
{
  if (!IsInitialized())
  {
    return false;
  }

  SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  if (pVoice == nullptr)
  {
    return false;
  }

  pVoice->m_v3Position = _v3Position;
  pVoice->m_qRotation = _qRotation;
  pVoice->m_bHasExplicitPan = false;
  m_pImpl->UpdateVoiceSpatialAndGain(_hSource, *pVoice);
  return true;
}

void CMiniaudioBackend::SetListenerTransform(
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation,
    float _fMasterVolume) noexcept
{
  if (!IsInitialized())
  {
    return;
  }

  m_pImpl->m_v3ListenerPos = _v3Position;
  m_pImpl->m_qListenerRot = _qRotation;
  m_pImpl->m_fListenerMasterVolume = std::max(0.0f, _fMasterVolume);
  m_pImpl->ApplyBusGainsToEngine();
  m_pImpl->UpdateAllVoicesSpatialAndGain();
}

uint32_t CMiniaudioBackend::StopLevelSources(bool _bDestroyStopped) noexcept
{
  if (!IsInitialized())
  {
    return 0u;
  }

  std::vector<AudioSourceHandle> vctToProcess;
  const uint32_t uCount = m_pImpl->m_oSourcePool.Size();
  const AudioSourceHandle* pHandles = m_pImpl->m_oSourcePool.DenseHandles();
  const SVoiceRecord* pVoices = m_pImpl->m_oSourcePool.DenseData();

  vctToProcess.reserve(uCount);
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    if (pVoices[uIdx].m_oDesc.m_bLevelScoped)
    {
      vctToProcess.push_back(pHandles[uIdx]);
    }
  }

  uint32_t uStopped = 0u;
  for (AudioSourceHandle hSource : vctToProcess)
  {
    (void)Stop(hSource);
    if (_bDestroyStopped)
    {
      (void)DestroySource(hSource);
    }
    ++uStopped;
  }

  return uStopped;
}

void CMiniaudioBackend::SetAssetManager(assets::CAssetManager* _pAssetManager) noexcept
{
  if (m_pImpl != nullptr)
  {
    m_pImpl->m_oConfig.m_pAssetManager = _pAssetManager;
  }
}

void CMiniaudioBackend::SetStreamResolver(const IAudioStreamResolver* _pStreamResolver) noexcept
{
  if (m_pImpl != nullptr)
  {
    m_pImpl->m_oConfig.m_pStreamResolver = _pStreamResolver;
  }
}

void CMiniaudioBackend::SetSpatializerExtension(ISpatializerExtension* _pSpatializerExtension) noexcept
{
  if (m_pImpl != nullptr)
  {
    m_pImpl->m_oConfig.m_pSpatializerExtension = _pSpatializerExtension;
    if (m_pImpl->m_bInitialized)
    {
      m_pImpl->UpdateAllVoicesSpatialAndGain();
    }
  }
}

bool CMiniaudioBackend::RegisterDirectClip(AudioClipHandle _hClip, AudioClipAsset&& _roClip) noexcept
{
  if ((m_pImpl == nullptr) || !_hClip.IsValid() || !_roClip.IsValid())
  {
    return false;
  }

  m_pImpl->m_dctDirectClips[_hClip.Raw()] = std::move(_roClip);
  return true;
}

bool CMiniaudioBackend::UnregisterDirectClip(AudioClipHandle _hClip) noexcept
{
  if ((m_pImpl == nullptr) || !_hClip.IsValid())
  {
    return false;
  }

  return m_pImpl->m_dctDirectClips.erase(_hClip.Raw()) > 0u;
}

bool CMiniaudioBackend::PumpNullDeviceFrames(
    uint32_t _uFrameCount,
    float* _pOutInterleavedPcm) noexcept
{
  if (!IsInitialized() || !m_pImpl->m_bUsingNullDevice || (_uFrameCount == 0u))
  {
    return false;
  }

  const uint32_t uChannels = m_pImpl->m_oConfig.m_uChannels;
  const size_t uSampleCount = static_cast<size_t>(_uFrameCount) * static_cast<size_t>(uChannels);

  if (m_pImpl->m_bSuspended)
  {
    if (_pOutInterleavedPcm != nullptr)
    {
      std::memset(_pOutInterleavedPcm, 0, uSampleCount * sizeof(float));
    }
    return true;
  }

  float* pDst = _pOutInterleavedPcm;
  if (pDst == nullptr)
  {
    if (m_pImpl->m_vctNullScratch.size() < uSampleCount)
    {
      m_pImpl->m_vctNullScratch.resize(uSampleCount);
    }
    pDst = m_pImpl->m_vctNullScratch.data();
  }

  ma_uint64 uFramesRead = 0u;
  const ma_result eRes = ma_engine_read_pcm_frames(
      &m_pImpl->m_oEngine,
      pDst,
      static_cast<ma_uint64>(_uFrameCount),
      &uFramesRead);

  return (eRes == MA_SUCCESS) && (uFramesRead == static_cast<ma_uint64>(_uFrameCount));
}

bool CMiniaudioBackend::IsUsingNullDevice() const noexcept
{
  return (m_pImpl != nullptr) && m_pImpl->m_bUsingNullDevice;
}

uint32_t CMiniaudioBackend::GetActiveSourceCount() const noexcept
{
  if (m_pImpl == nullptr)
  {
    return 0u;
  }
  return m_pImpl->m_oSourcePool.Size();
}

uint32_t CMiniaudioBackend::GetPlayingSourceCount() const noexcept
{
  if (!IsInitialized())
  {
    return 0u;
  }

  uint32_t uPlaying = 0u;
  const uint32_t uCount = m_pImpl->m_oSourcePool.Size();
  const AudioSourceHandle* pHandles = m_pImpl->m_oSourcePool.DenseHandles();
  for (uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
  {
    if (IsPlaying(pHandles[uIdx]))
    {
      ++uPlaying;
    }
  }
  return uPlaying;
}

float CMiniaudioBackend::GetEffectiveSourceGain(AudioSourceHandle _hSource) const noexcept
{
  if (!IsInitialized())
  {
    return 0.0f;
  }

  const SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  return (pVoice != nullptr) ? pVoice->m_fEffectiveGain : 0.0f;
}

float CMiniaudioBackend::GetEffectiveSourcePan(AudioSourceHandle _hSource) const noexcept
{
  if (!IsInitialized())
  {
    return 0.0f;
  }

  const SVoiceRecord* pVoice = m_pImpl->m_oSourcePool.TryGet(_hSource);
  return (pVoice != nullptr) ? pVoice->m_fEffectivePan : 0.0f;
}

} // namespace audio
