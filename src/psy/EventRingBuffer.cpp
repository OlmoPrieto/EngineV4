#include "psy/EventRingBuffer.h"

#include <limits>
#include <new>

namespace psy
{

CEventRingBuffer::~CEventRingBuffer() noexcept
{
  Shutdown();
}

CEventRingBuffer::CEventRingBuffer(CEventRingBuffer&& _roOther) noexcept
  : m_pSlab(_roOther.m_pSlab)
  , m_uCapacity(_roOther.m_uCapacity)
  , m_uReadIndex(_roOther.m_uReadIndex)
  , m_uWriteIndex(_roOther.m_uWriteIndex)
  , m_aoBuffers{_roOther.m_aoBuffers[0], _roOther.m_aoBuffers[1]}
  , m_eOverflowPolicy(_roOther.m_eOverflowPolicy)
  , m_bInitialized(_roOther.m_bInitialized)
{
  _roOther.m_pSlab = nullptr;
  _roOther.m_uCapacity = 0u;
  _roOther.m_uReadIndex = 0u;
  _roOther.m_uWriteIndex = 1u;
  _roOther.m_aoBuffers[0] = SBufferState{};
  _roOther.m_aoBuffers[1] = SBufferState{};
  _roOther.m_bInitialized = false;
}

CEventRingBuffer& CEventRingBuffer::operator=(CEventRingBuffer&& _roOther) noexcept
{
  if (this == &_roOther)
  {
    return *this;
  }

  Shutdown();

  m_pSlab = _roOther.m_pSlab;
  m_uCapacity = _roOther.m_uCapacity;
  m_uReadIndex = _roOther.m_uReadIndex;
  m_uWriteIndex = _roOther.m_uWriteIndex;
  m_aoBuffers[0] = _roOther.m_aoBuffers[0];
  m_aoBuffers[1] = _roOther.m_aoBuffers[1];
  m_eOverflowPolicy = _roOther.m_eOverflowPolicy;
  m_bInitialized = _roOther.m_bInitialized;

  _roOther.m_pSlab = nullptr;
  _roOther.m_uCapacity = 0u;
  _roOther.m_uReadIndex = 0u;
  _roOther.m_uWriteIndex = 1u;
  _roOther.m_aoBuffers[0] = SBufferState{};
  _roOther.m_aoBuffers[1] = SBufferState{};
  _roOther.m_bInitialized = false;

  return *this;
}

bool CEventRingBuffer::Initialize(
    uint32_t _uCapacityPerBuffer,
    EEventOverflowPolicy _eOverflowPolicy) noexcept
{
  Shutdown();

  m_eOverflowPolicy = _eOverflowPolicy;
  m_uReadIndex = 0u;
  m_uWriteIndex = 1u;
  m_aoBuffers[0] = SBufferState{};
  m_aoBuffers[1] = SBufferState{};

  if (_uCapacityPerBuffer == 0u)
  {
    m_uCapacity = 0u;
    m_bInitialized = true;
    return true;
  }

  constexpr size_t uMaxElements =
      std::numeric_limits<size_t>::max() / (2u * sizeof(SParticleEvent));
  if (static_cast<size_t>(_uCapacityPerBuffer) > uMaxElements)
  {
    return false;
  }

  const size_t uTotalBytes =
      static_cast<size_t>(_uCapacityPerBuffer) * 2u * sizeof(SParticleEvent);
  void* pRaw = ::operator new(uTotalBytes, std::align_val_t{kPsyChannelAlignment}, std::nothrow);
  if (pRaw == nullptr)
  {
    return false;
  }

  m_pSlab = static_cast<SParticleEvent*>(pRaw);
  m_uCapacity = _uCapacityPerBuffer;
  m_bInitialized = true;
  return true;
}

void CEventRingBuffer::Shutdown() noexcept
{
  if (m_pSlab != nullptr)
  {
    ::operator delete(m_pSlab, std::align_val_t{kPsyChannelAlignment});
    m_pSlab = nullptr;
  }

  m_uCapacity = 0u;
  m_uReadIndex = 0u;
  m_uWriteIndex = 1u;
  m_aoBuffers[0] = SBufferState{};
  m_aoBuffers[1] = SBufferState{};
  m_bInitialized = false;
}

void CEventRingBuffer::Clear() noexcept
{
  m_aoBuffers[0] = SBufferState{};
  m_aoBuffers[1] = SBufferState{};
}

void CEventRingBuffer::SwapBuffers() noexcept
{
  const uint32_t uPrevRead = m_uReadIndex;
  m_uReadIndex = m_uWriteIndex;
  m_uWriteIndex = uPrevRead;
  m_aoBuffers[m_uWriteIndex] = SBufferState{};
}

bool CEventRingBuffer::Push(const SParticleEvent& _roEvent) noexcept
{
  if (!m_bInitialized || (m_pSlab == nullptr) || (m_uCapacity == 0u))
  {
    return false;
  }

  SBufferState& roWrite = m_aoBuffers[m_uWriteIndex];
  SParticleEvent* pWriteBase =
      m_pSlab + (static_cast<size_t>(m_uWriteIndex) * static_cast<size_t>(m_uCapacity));

  if (roWrite.m_uCount < m_uCapacity)
  {
    const uint32_t uSlot = (roWrite.m_uHead + roWrite.m_uCount) % m_uCapacity;
    pWriteBase[uSlot] = _roEvent;
    ++roWrite.m_uCount;
    return true;
  }

  ++roWrite.m_uOverflowCount;
  if (m_eOverflowPolicy == EEventOverflowPolicy::DropNew)
  {
    return false;
  }

  pWriteBase[roWrite.m_uHead] = _roEvent;
  roWrite.m_uHead = (roWrite.m_uHead + 1u) % m_uCapacity;
  return true;
}

const SParticleEvent& CEventRingBuffer::GetReadEvent(uint32_t _uChronologicalIndex) const noexcept
{
  static const SParticleEvent s_oEmptyEvent{};

  if (!m_bInitialized || (m_pSlab == nullptr) || (m_uCapacity == 0u))
  {
    return s_oEmptyEvent;
  }

  const SBufferState& roRead = m_aoBuffers[m_uReadIndex];
  if (_uChronologicalIndex >= roRead.m_uCount)
  {
    return s_oEmptyEvent;
  }

  const SParticleEvent* pReadBase =
      m_pSlab + (static_cast<size_t>(m_uReadIndex) * static_cast<size_t>(m_uCapacity));
  const uint32_t uSlot = (roRead.m_uHead + _uChronologicalIndex) % m_uCapacity;
  return pReadBase[uSlot];
}

SReadEventSpans CEventRingBuffer::GetReadSpans() const noexcept
{
  SReadEventSpans oSpans{};

  if (!m_bInitialized || (m_pSlab == nullptr) || (m_uCapacity == 0u))
  {
    return oSpans;
  }

  const SBufferState& roRead = m_aoBuffers[m_uReadIndex];
  if (roRead.m_uCount == 0u)
  {
    return oSpans;
  }

  const SParticleEvent* pReadBase =
      m_pSlab + (static_cast<size_t>(m_uReadIndex) * static_cast<size_t>(m_uCapacity));
  const uint32_t uTailSpace = m_uCapacity - roRead.m_uHead;

  if (roRead.m_uCount <= uTailSpace)
  {
    oSpans.m_aoSpans[0].m_pEvents = pReadBase + roRead.m_uHead;
    oSpans.m_aoSpans[0].m_uCount = roRead.m_uCount;
    oSpans.m_uSpanCount = 1u;
  }
  else
  {
    oSpans.m_aoSpans[0].m_pEvents = pReadBase + roRead.m_uHead;
    oSpans.m_aoSpans[0].m_uCount = uTailSpace;
    oSpans.m_aoSpans[1].m_pEvents = pReadBase;
    oSpans.m_aoSpans[1].m_uCount = roRead.m_uCount - uTailSpace;
    oSpans.m_uSpanCount = 2u;
  }

  return oSpans;
}

const SParticleEvent* CEventRingBuffer::ReadBufferData() const noexcept
{
  if (!m_bInitialized || (m_pSlab == nullptr) || (m_uCapacity == 0u))
  {
    return nullptr;
  }

  return m_pSlab + (static_cast<size_t>(m_uReadIndex) * static_cast<size_t>(m_uCapacity));
}

SParticleEvent* CEventRingBuffer::WriteBufferData() noexcept
{
  if (!m_bInitialized || (m_pSlab == nullptr) || (m_uCapacity == 0u))
  {
    return nullptr;
  }

  return m_pSlab + (static_cast<size_t>(m_uWriteIndex) * static_cast<size_t>(m_uCapacity));
}

const SParticleEvent* CEventRingBuffer::WriteBufferData() const noexcept
{
  if (!m_bInitialized || (m_pSlab == nullptr) || (m_uCapacity == 0u))
  {
    return nullptr;
  }

  return m_pSlab + (static_cast<size_t>(m_uWriteIndex) * static_cast<size_t>(m_uCapacity));
}

} // namespace psy
