#include "audio/IAudioBackend.h"

namespace audio
{

CNullAudioBackend::~CNullAudioBackend() noexcept
{
  Shutdown();
}

void CNullAudioBackend::Reserve(uint32_t _uSourceCapacity)
{
  m_oSourcePool.Reserve(_uSourceCapacity);
}

bool CNullAudioBackend::Initialize() noexcept
{
  if (m_bInitialized)
  {
    return true;
  }

  if (m_oSourcePool.Capacity() == 0u)
  {
    m_oSourcePool.Reserve(kDefaultReservedSources);
  }

  m_qListenerRotation = core::math::Quat::Identity();
  m_v3ListenerPosition = core::math::Vec3::Zero();
  m_dElapsedSeconds = 0.0;
  m_fMasterVolume = 1.0f;
  m_bInitialized = true;
  return true;
}

void CNullAudioBackend::Shutdown() noexcept
{
  m_oSourcePool.Clear();
  m_qListenerRotation = core::math::Quat::Identity();
  m_v3ListenerPosition = core::math::Vec3::Zero();
  m_dElapsedSeconds = 0.0;
  m_fMasterVolume = 1.0f;
  m_bInitialized = false;
}

void CNullAudioBackend::Update(float _fDeltaSeconds) noexcept
{
  if (!m_bInitialized || _fDeltaSeconds <= 0.0f)
  {
    return;
  }
  m_dElapsedSeconds += static_cast<double>(_fDeltaSeconds);
}

bool CNullAudioBackend::IsInitialized() const noexcept
{
  return m_bInitialized;
}

bool CNullAudioBackend::IsNullBackend() const noexcept
{
  return true;
}

AudioSourceHandle CNullAudioBackend::CreateSource(const AudioSourceDesc& _rDesc) noexcept
{
  if (!m_bInitialized)
  {
    return AudioSourceHandle::Invalid();
  }

  NullSourceRecord oRecord{};
  oRecord.m_oDesc = _rDesc;
  oRecord.m_bPlaying = false;
  return m_oSourcePool.Create(oRecord);
}

bool CNullAudioBackend::DestroySource(AudioSourceHandle _hSource) noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }
  return m_oSourcePool.Destroy(_hSource);
}

bool CNullAudioBackend::IsSourceValid(AudioSourceHandle _hSource) const noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }
  return m_oSourcePool.IsValid(_hSource);
}

bool CNullAudioBackend::Play(AudioSourceHandle _hSource) noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }

  NullSourceRecord* pRecord = m_oSourcePool.TryGet(_hSource);
  if (pRecord == nullptr)
  {
    return false;
  }

  pRecord->m_bPlaying = true;
  return true;
}

bool CNullAudioBackend::Stop(AudioSourceHandle _hSource) noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }

  NullSourceRecord* pRecord = m_oSourcePool.TryGet(_hSource);
  if (pRecord == nullptr)
  {
    return false;
  }

  pRecord->m_bPlaying = false;
  return true;
}

bool CNullAudioBackend::IsPlaying(AudioSourceHandle _hSource) const noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }

  const NullSourceRecord* pRecord = m_oSourcePool.TryGet(_hSource);
  return (pRecord != nullptr) && pRecord->m_bPlaying;
}

bool CNullAudioBackend::SetSourceVolume(AudioSourceHandle _hSource, float _fVolume) noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }

  NullSourceRecord* pRecord = m_oSourcePool.TryGet(_hSource);
  if (pRecord == nullptr)
  {
    return false;
  }

  pRecord->m_oDesc.m_fVolume = _fVolume;
  return true;
}

bool CNullAudioBackend::SetSourcePitch(AudioSourceHandle _hSource, float _fPitch) noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }

  NullSourceRecord* pRecord = m_oSourcePool.TryGet(_hSource);
  if (pRecord == nullptr)
  {
    return false;
  }

  pRecord->m_oDesc.m_fPitch = _fPitch;
  return true;
}

bool CNullAudioBackend::SetSourceLooping(AudioSourceHandle _hSource, bool _bLooping) noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }

  NullSourceRecord* pRecord = m_oSourcePool.TryGet(_hSource);
  if (pRecord == nullptr)
  {
    return false;
  }

  pRecord->m_oDesc.m_bLooping = _bLooping;
  return true;
}

bool CNullAudioBackend::SetSourceTransform(
    AudioSourceHandle _hSource,
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation) noexcept
{
  if (!m_bInitialized)
  {
    return false;
  }

  NullSourceRecord* pRecord = m_oSourcePool.TryGet(_hSource);
  if (pRecord == nullptr)
  {
    return false;
  }

  pRecord->m_v3Position = _v3Position;
  pRecord->m_qRotation = _qRotation;
  return true;
}

void CNullAudioBackend::SetListenerTransform(
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation,
    float _fMasterVolume) noexcept
{
  if (!m_bInitialized)
  {
    return;
  }

  m_v3ListenerPosition = _v3Position;
  m_qListenerRotation = _qRotation;
  m_fMasterVolume = _fMasterVolume;
}

uint32_t CNullAudioBackend::ActiveSourceCount() const noexcept
{
  return m_oSourcePool.Size();
}

const core::math::Vec3& CNullAudioBackend::ListenerPosition() const noexcept
{
  return m_v3ListenerPosition;
}

const core::math::Quat& CNullAudioBackend::ListenerRotation() const noexcept
{
  return m_qListenerRotation;
}

float CNullAudioBackend::MasterVolume() const noexcept
{
  return m_fMasterVolume;
}

double CNullAudioBackend::ElapsedSeconds() const noexcept
{
  return m_dElapsedSeconds;
}

} // namespace audio
