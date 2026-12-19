#pragma once

#include <cassert>
#include <utility>

namespace core::containers
{

template <typename TEvent>
void CEventQueue<TEvent>::Reserve(uint32_t _uCapacity)
{
  m_vctEvents.reserve(_uCapacity);
}

template <typename TEvent>
void CEventQueue<TEvent>::Push(const TEvent& _oEvent)
{
  m_vctEvents.push_back(_oEvent);
}

template <typename TEvent>
void CEventQueue<TEvent>::Push(TEvent&& _oEvent)
{
  m_vctEvents.push_back(std::move(_oEvent));
}

template <typename TEvent>
template <typename... TArgs>
TEvent& CEventQueue<TEvent>::Emplace(TArgs&&... _oArgs)
{
  return m_vctEvents.emplace_back(std::forward<TArgs>(_oArgs)...);
}

template <typename TEvent>
void CEventQueue<TEvent>::Clear() noexcept
{
  m_vctEvents.clear();
}

template <typename TEvent>
uint32_t CEventQueue<TEvent>::Size() const noexcept
{
  return static_cast<uint32_t>(m_vctEvents.size());
}

template <typename TEvent>
uint32_t CEventQueue<TEvent>::Capacity() const noexcept
{
  return static_cast<uint32_t>(m_vctEvents.capacity());
}

template <typename TEvent>
bool CEventQueue<TEvent>::IsEmpty() const noexcept
{
  return m_vctEvents.empty();
}

template <typename TEvent>
TEvent* CEventQueue<TEvent>::Data() noexcept
{
  return m_vctEvents.data();
}

template <typename TEvent>
const TEvent* CEventQueue<TEvent>::Data() const noexcept
{
  return m_vctEvents.data();
}

template <typename TEvent>
TEvent& CEventQueue<TEvent>::operator[](uint32_t _uIndex) noexcept
{
  assert(_uIndex < m_vctEvents.size());
  return m_vctEvents[_uIndex];
}

template <typename TEvent>
const TEvent& CEventQueue<TEvent>::operator[](uint32_t _uIndex) const noexcept
{
  assert(_uIndex < m_vctEvents.size());
  return m_vctEvents[_uIndex];
}

template <typename TEvent>
TEvent* CEventQueue<TEvent>::begin() noexcept
{
  return m_vctEvents.data();
}

template <typename TEvent>
TEvent* CEventQueue<TEvent>::end() noexcept
{
  return m_vctEvents.data() + m_vctEvents.size();
}

template <typename TEvent>
const TEvent* CEventQueue<TEvent>::begin() const noexcept
{
  return m_vctEvents.data();
}

template <typename TEvent>
const TEvent* CEventQueue<TEvent>::end() const noexcept
{
  return m_vctEvents.data() + m_vctEvents.size();
}

template <typename TEvent>
const TEvent* CEventQueue<TEvent>::cbegin() const noexcept
{
  return m_vctEvents.data();
}

template <typename TEvent>
const TEvent* CEventQueue<TEvent>::cend() const noexcept
{
  return m_vctEvents.data() + m_vctEvents.size();
}

} // namespace core::containers
