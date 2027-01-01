#include "audio/AudioTypes.h"

#include "assets/AssetManager.h"
#include "core/math/MathCommon.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace audio
{

namespace
{

[[nodiscard]] bool EqualsIgnoreCase(std::string_view _svA, std::string_view _svB) noexcept
{
  if (_svA.size() != _svB.size())
  {
    return false;
  }

  for (size_t uIdx = 0u; uIdx < _svA.size(); ++uIdx)
  {
    const unsigned char uA = static_cast<unsigned char>(_svA[uIdx]);
    const unsigned char uB = static_cast<unsigned char>(_svB[uIdx]);
    if (std::tolower(uA) != std::tolower(uB))
    {
      return false;
    }
  }

  return true;
}

[[nodiscard]] std::string_view ExtractExtension(std::string_view _svPath) noexcept
{
  const size_t uDotPos = _svPath.find_last_of('.');
  if (uDotPos == std::string_view::npos)
  {
    return std::string_view{};
  }
  return _svPath.substr(uDotPos);
}

[[nodiscard]] EAudioClipFormat DetectAudioFormat(std::string_view _svExtension) noexcept
{
  if (EqualsIgnoreCase(_svExtension, ".wav") || EqualsIgnoreCase(_svExtension, "wav"))
  {
    return EAudioClipFormat::Wav;
  }
  if (EqualsIgnoreCase(_svExtension, ".flac") || EqualsIgnoreCase(_svExtension, "flac"))
  {
    return EAudioClipFormat::Flac;
  }
  if (EqualsIgnoreCase(_svExtension, ".mp3") || EqualsIgnoreCase(_svExtension, "mp3"))
  {
    return EAudioClipFormat::Mp3;
  }
  if (EqualsIgnoreCase(_svExtension, ".ogg") || EqualsIgnoreCase(_svExtension, "ogg"))
  {
    return EAudioClipFormat::OggVorbis;
  }
  return EAudioClipFormat::Unknown;
}

[[nodiscard]] uint16_t ReadLe16(const uint8_t* _pBytes) noexcept
{
  return static_cast<uint16_t>(_pBytes[0]) |
         static_cast<uint16_t>(static_cast<uint16_t>(_pBytes[1]) << 8u);
}

[[nodiscard]] uint32_t ReadLe32(const uint8_t* _pBytes) noexcept
{
  return static_cast<uint32_t>(_pBytes[0]) |
         (static_cast<uint32_t>(_pBytes[1]) << 8u) |
         (static_cast<uint32_t>(_pBytes[2]) << 16u) |
         (static_cast<uint32_t>(_pBytes[3]) << 24u);
}

void TryParseWavMetadata(
    const uint8_t* _pBytes,
    size_t _uByteCount,
    AudioClipAsset& _rOutClip) noexcept
{
  if ((_pBytes == nullptr) || (_uByteCount < 44u))
  {
    return;
  }

  if ((std::memcmp(_pBytes, "RIFF", 4u) != 0) || (std::memcmp(_pBytes + 8u, "WAVE", 4u) != 0))
  {
    return;
  }

  uint16_t uChannels = 0u;
  uint32_t uSampleRate = 0u;
  uint16_t uBitsPerSample = 0u;
  uint32_t uDataBytes = 0u;

  size_t uOffset = 12u;
  while ((uOffset + 8u) <= _uByteCount)
  {
    const uint8_t* pChunk = _pBytes + uOffset;
    const uint32_t uChunkSize = ReadLe32(pChunk + 4u);
    const size_t uPayloadOffset = uOffset + 8u;

    if ((std::memcmp(pChunk, "fmt ", 4u) == 0) && (uChunkSize >= 16u) && ((uPayloadOffset + 16u) <= _uByteCount))
    {
      uChannels = ReadLe16(_pBytes + uPayloadOffset + 2u);
      uSampleRate = ReadLe32(_pBytes + uPayloadOffset + 4u);
      uBitsPerSample = ReadLe16(_pBytes + uPayloadOffset + 14u);
    }
    else if (std::memcmp(pChunk, "data", 4u) == 0)
    {
      uDataBytes = uChunkSize;
      break;
    }

    const size_t uAlignedSize = static_cast<size_t>(uChunkSize) + (static_cast<size_t>(uChunkSize) & 1u);
    if (uAlignedSize > (_uByteCount - uPayloadOffset))
    {
      break;
    }
    uOffset = uPayloadOffset + uAlignedSize;
  }

  if ((uChannels > 0u) && (uSampleRate > 0u))
  {
    _rOutClip.m_uChannels = static_cast<uint32_t>(uChannels);
    _rOutClip.m_uSampleRate = uSampleRate;
    const uint32_t uBytesPerFrame =
        static_cast<uint32_t>(uChannels) * static_cast<uint32_t>(uBitsPerSample / 8u);
    if ((uBytesPerFrame > 0u) && (uDataBytes > 0u))
    {
      _rOutClip.m_uTotalPcmFrames = static_cast<uint64_t>(uDataBytes / uBytesPerFrame);
      _rOutClip.m_fDurationSeconds =
          static_cast<float>(_rOutClip.m_uTotalPcmFrames) / static_cast<float>(uSampleRate);
    }
  }
}

[[nodiscard]] bool ReadAllFromStream(
    IAudioDataSource& _rStream,
    std::vector<uint8_t>& _rOutBytes) noexcept
{
  _rOutBytes.clear();
  if (!_rStream.Seek(0, EAudioSeekOrigin::Begin))
  {
    return false;
  }

  uint64_t uTotalSize = 0ull;
  if (_rStream.GetSize(uTotalSize) && (uTotalSize > 0ull))
  {
    _rOutBytes.reserve(static_cast<size_t>(uTotalSize));
  }

  uint8_t auChunk[4096];
  for (;;)
  {
    size_t uBytesRead = 0u;
    if (!_rStream.Read(auChunk, sizeof(auChunk), uBytesRead))
    {
      _rOutBytes.clear();
      return false;
    }
    if (uBytesRead == 0u)
    {
      break;
    }
    _rOutBytes.insert(_rOutBytes.end(), auChunk, auChunk + uBytesRead);
  }

  return !_rOutBytes.empty();
}

} // namespace

std::string_view AudioBusToString(EAudioBus _eBus) noexcept
{
  switch (_eBus)
  {
    case EAudioBus::Master:
      return "Master";
    case EAudioBus::SFX:
      return "SFX";
    case EAudioBus::Music:
      return "Music";
    case EAudioBus::UI:
      return "UI";
    case EAudioBus::Voice:
      return "Voice";
    case EAudioBus::Count:
    default:
      return "Unknown";
  }
}

bool TryParseAudioBus(std::string_view _svText, EAudioBus& _reOutBus) noexcept
{
  if (EqualsIgnoreCase(_svText, "Master"))
  {
    _reOutBus = EAudioBus::Master;
    return true;
  }
  if (EqualsIgnoreCase(_svText, "SFX"))
  {
    _reOutBus = EAudioBus::SFX;
    return true;
  }
  if (EqualsIgnoreCase(_svText, "Music"))
  {
    _reOutBus = EAudioBus::Music;
    return true;
  }
  if (EqualsIgnoreCase(_svText, "UI"))
  {
    _reOutBus = EAudioBus::UI;
    return true;
  }
  if (EqualsIgnoreCase(_svText, "Voice"))
  {
    _reOutBus = EAudioBus::Voice;
    return true;
  }
  return false;
}

AudioClipAsset AudioClipAsset::CreateProceduralTone(
    float _fFrequencyHz,
    float _fDurationSeconds,
    uint32_t _uSampleRate,
    uint32_t _uChannels)
{
  AudioClipAsset oClip{};
  if (_fDurationSeconds <= 0.0f)
  {
    return oClip;
  }

  const uint32_t uSampleRate = (_uSampleRate > 0u) ? _uSampleRate : 48000u;
  const uint32_t uChannels = (_uChannels > 0u) ? std::min(_uChannels, 8u) : 1u;
  const float fFrequency = std::max(0.0f, _fFrequencyHz);

  const uint64_t uFrameCount = static_cast<uint64_t>(
      std::max(1.0f, std::round(_fDurationSeconds * static_cast<float>(uSampleRate))));
  const size_t uSampleCount = static_cast<size_t>(uFrameCount) * static_cast<size_t>(uChannels);

  oClip.m_sVirtualPath = "procedural://tone";
  oClip.m_eFormat = EAudioClipFormat::ProceduralPcmF32;
  oClip.m_uSampleRate = uSampleRate;
  oClip.m_uChannels = uChannels;
  oClip.m_uTotalPcmFrames = uFrameCount;
  oClip.m_fDurationSeconds = static_cast<float>(uFrameCount) / static_cast<float>(uSampleRate);
  oClip.m_bPreferStreaming = false;
  oClip.m_vctResidentBytes.resize(uSampleCount * sizeof(float));

  float* pSamples = reinterpret_cast<float*>(oClip.m_vctResidentBytes.data());
  const float fInvSampleRate = 1.0f / static_cast<float>(uSampleRate);

  for (uint64_t uFrame = 0ull; uFrame < uFrameCount; ++uFrame)
  {
    const float fTime = static_cast<float>(uFrame) * fInvSampleRate;
    const float fSample = 0.5f * std::sin(core::math::kTwoPi * fFrequency * fTime);
    const size_t uBase = static_cast<size_t>(uFrame) * static_cast<size_t>(uChannels);
    for (uint32_t uCh = 0u; uCh < uChannels; ++uCh)
    {
      pSamples[uBase + uCh] = fSample;
    }
  }

  return oClip;
}

bool CAudioClipLoader::Load(const assets::AssetLoadContext& _rContext, AudioClipAsset& _rOutClip)
{
  _rOutClip.Clear();

  std::string_view svExt = _rContext.m_sExtension;
  if (svExt.empty())
  {
    svExt = ExtractExtension(_rContext.m_sVirtualPath);
  }
  if (svExt.empty())
  {
    svExt = ExtractExtension(_rContext.m_sResolvedPath);
  }

  const EAudioClipFormat eFormat = DetectAudioFormat(svExt);
  if (eFormat == EAudioClipFormat::Unknown)
  {
    return false;
  }

  _rOutClip.m_sVirtualPath.assign(_rContext.m_sVirtualPath.data(), _rContext.m_sVirtualPath.size());
  _rOutClip.m_sResolvedPath.assign(_rContext.m_sResolvedPath.data(), _rContext.m_sResolvedPath.size());
  _rOutClip.m_eFormat = eFormat;

  if (m_pStreamResolver != nullptr)
  {
    std::unique_ptr<IAudioDataSource> pStream =
        m_pStreamResolver->OpenAudioStream(_rContext.m_sVirtualPath, _rContext.m_sResolvedPath);
    if (pStream == nullptr)
    {
      _rOutClip.Clear();
      return false;
    }

    uint64_t uStreamSize = 0ull;
    const bool bHasSize = pStream->GetSize(uStreamSize);
    if (bHasSize && (uStreamSize == 0ull))
    {
      _rOutClip.Clear();
      return false;
    }

    if (bHasSize && (uStreamSize >= static_cast<uint64_t>(m_uStreamThresholdBytes)))
    {
      _rOutClip.m_bPreferStreaming = true;
      if (eFormat == EAudioClipFormat::Wav)
      {
        uint8_t auHeader[128];
        size_t uRead = 0u;
        if (pStream->Seek(0, EAudioSeekOrigin::Begin) && pStream->Read(auHeader, sizeof(auHeader), uRead))
        {
          TryParseWavMetadata(auHeader, uRead, _rOutClip);
          (void)pStream->Seek(0, EAudioSeekOrigin::Begin);
        }
      }
      _rOutClip.m_pStreamPrototype = std::move(pStream);
      return _rOutClip.IsValid();
    }

    if (!ReadAllFromStream(*pStream, _rOutClip.m_vctResidentBytes))
    {
      _rOutClip.Clear();
      return false;
    }

    _rOutClip.m_bPreferStreaming = false;
    if (eFormat == EAudioClipFormat::Wav)
    {
      TryParseWavMetadata(_rOutClip.m_vctResidentBytes.data(), _rOutClip.m_vctResidentBytes.size(), _rOutClip);
    }
    return _rOutClip.IsValid();
  }

  if (_rOutClip.m_sResolvedPath.empty())
  {
    _rOutClip.Clear();
    return false;
  }

  std::FILE* pFile = std::fopen(_rOutClip.m_sResolvedPath.c_str(), "rb");
  if (pFile == nullptr)
  {
    _rOutClip.Clear();
    return false;
  }

  if (std::fseek(pFile, 0, SEEK_END) != 0)
  {
    std::fclose(pFile);
    _rOutClip.Clear();
    return false;
  }

  const long iFileSize = std::ftell(pFile);
  if (iFileSize <= 0)
  {
    std::fclose(pFile);
    _rOutClip.Clear();
    return false;
  }

  const size_t uFileSize = static_cast<size_t>(iFileSize);
  std::rewind(pFile);

  if (uFileSize >= m_uStreamThresholdBytes)
  {
    _rOutClip.m_bPreferStreaming = true;
    if (eFormat == EAudioClipFormat::Wav)
    {
      uint8_t auHeader[128];
      const size_t uRead = std::fread(auHeader, 1u, std::min(sizeof(auHeader), uFileSize), pFile);
      TryParseWavMetadata(auHeader, uRead, _rOutClip);
    }
    std::fclose(pFile);
    return _rOutClip.IsValid();
  }

  _rOutClip.m_vctResidentBytes.resize(uFileSize);
  const size_t uReadBytes = std::fread(_rOutClip.m_vctResidentBytes.data(), 1u, uFileSize, pFile);
  std::fclose(pFile);

  if (uReadBytes != uFileSize)
  {
    _rOutClip.Clear();
    return false;
  }

  _rOutClip.m_bPreferStreaming = false;
  if (eFormat == EAudioClipFormat::Wav)
  {
    TryParseWavMetadata(_rOutClip.m_vctResidentBytes.data(), _rOutClip.m_vctResidentBytes.size(), _rOutClip);
  }
  return _rOutClip.IsValid();
}

void CAudioClipLoader::Unload(AudioClipAsset& _rClip) noexcept
{
  _rClip.Clear();
}

bool CAudioClipLoader::RegisterDefaultExtensions(
    assets::CAssetManager& _rAssetManager,
    size_t _uStreamThresholdBytes,
    const IAudioStreamResolver* _pStreamResolver)
{
  auto pLoader = std::make_unique<CAudioClipLoader>(_uStreamThresholdBytes, _pStreamResolver);
  return _rAssetManager.RegisterLoader<AudioClipAsset>(
      { ".wav", ".ogg", ".mp3", ".flac" },
      std::move(pLoader));
}

float ComputeDistanceAttenuation(
    float _fDistance,
    float _fMinDistance,
    float _fMaxDistance,
    EAudioAttenuationModel _eModel) noexcept
{
  if (_eModel == EAudioAttenuationModel::None)
  {
    return 1.0f;
  }

  const float fMin = std::max(0.001f, _fMinDistance);
  const float fMax = std::max(fMin, _fMaxDistance);
  const float fDist = std::max(0.0f, _fDistance);

  if (fDist <= fMin)
  {
    return 1.0f;
  }

  switch (_eModel)
  {
    case EAudioAttenuationModel::LinearClamped:
    {
      if (fMax <= fMin)
      {
        return 0.0f;
      }
      const float fT = std::clamp((fDist - fMin) / (fMax - fMin), 0.0f, 1.0f);
      return 1.0f - fT;
    }

    case EAudioAttenuationModel::InverseDistanceClamped:
    {
      const float fClampedDist = std::clamp(fDist, fMin, fMax);
      return std::clamp(fMin / fClampedDist, 0.0f, 1.0f);
    }

    case EAudioAttenuationModel::ExponentialClamped:
    {
      const float fClampedDist = std::clamp(fDist, fMin, fMax);
      const float fRatio = fMin / fClampedDist;
      return std::clamp(fRatio * fRatio, 0.0f, 1.0f);
    }

    case EAudioAttenuationModel::None:
    default:
      return 1.0f;
  }
}

SSpatialVoiceEvaluation EvaluateSpatialVoice3D(
    const core::math::Vec3& _rv3SourcePos,
    const core::math::Vec3& _rv3ListenerPos,
    const core::math::Quat& _rqListenerRot,
    float _fMinDistance,
    float _fMaxDistance,
    EAudioAttenuationModel _eModel) noexcept
{
  SSpatialVoiceEvaluation oEval{};

  const core::math::Vec3 v3Delta = _rv3SourcePos - _rv3ListenerPos;
  const float fDist = v3Delta.Length();
  oEval.m_fDistance = fDist;
  oEval.m_fAttenuationGain = ComputeDistanceAttenuation(fDist, _fMinDistance, _fMaxDistance, _eModel);

  if (fDist > core::math::kNormalizeEpsilon)
  {
    const core::math::Vec3 v3DirWorld = v3Delta / fDist;
    const core::math::Quat qInvListenerRot = _rqListenerRot.Normalize().Conjugate();
    const core::math::Vec3 v3DirLocal = qInvListenerRot.Rotate(v3DirWorld);
    oEval.m_v3ListenerSpaceDir = v3DirLocal;
    // Right-Handed Y-Up: +X is right (+1.0 pan), -X is left (-1.0 pan), -Z is forward (0.0 pan).
    oEval.m_fStereoPan = std::clamp(v3DirLocal.m_fX, -1.0f, 1.0f);
  }
  else
  {
    oEval.m_v3ListenerSpaceDir = core::math::Vec3(0.0f, 0.0f, -1.0f);
    oEval.m_fStereoPan = 0.0f;
  }

  oEval.m_fDopplerPitchScale = 1.0f;
  oEval.m_fLowPassCutoffNormalized = 1.0f;
  return oEval;
}

} // namespace audio
