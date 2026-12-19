#pragma once

#include <utility>

namespace core::containers
{

template <typename TValue, typename TTag>
void CResourcePool<TValue, TTag>::Reserve(uint32_t _uCapacity)
{
  const uint32_t uClampedCapacity = (_uCapacity > kMaxSlots) ? kMaxSlots : _uCapacity;
  m_vctDenseValues.reserve(uClampedCapacity);
  m_vctDenseHandles.reserve(uClampedCapacity);
  m_vctSparseToDense.reserve(uClampedCapacity);
  m_vctGenerations.reserve(uClampedCapacity);
  m_vctFreeSlots.reserve(uClampedCapacity);
}

template <typename TValue, typename TTag>
typename CResourcePool<TValue, TTag>::HandleType
CResourcePool<TValue, TTag>::Create(const TValue& _oValue)
{
  return Emplace(_oValue);
}

template <typename TValue, typename TTag>
typename CResourcePool<TValue, TTag>::HandleType
CResourcePool<TValue, TTag>::Create(TValue&& _oValue)
{
  return Emplace(std::move(_oValue));
}

template <typename TValue, typename TTag>
template <typename... TArgs>
typename CResourcePool<TValue, TTag>::HandleType
CResourcePool<TValue, TTag>::Emplace(TArgs&&... _oArgs)
{
  const uint32_t uDenseIndex = static_cast<uint32_t>(m_vctDenseValues.size());
  uint32_t uSparseIndex = 0u;
  uint16_t uGeneration = kMinValidHandleGeneration;

  if (!m_vctFreeSlots.empty())
  {
    uSparseIndex = m_vctFreeSlots.back();
    m_vctFreeSlots.pop_back();
    uGeneration = m_vctGenerations[uSparseIndex];
    m_vctSparseToDense[uSparseIndex] = uDenseIndex;
  }
  else
  {
    if (m_vctSparseToDense.size() >= kMaxSlots)
    {
      return HandleType::Invalid();
    }

    uSparseIndex = static_cast<uint32_t>(m_vctSparseToDense.size());
    uGeneration = kMinValidHandleGeneration;
    m_vctSparseToDense.push_back(uDenseIndex);
    m_vctGenerations.push_back(uGeneration);

    // Guarantee Destroy() and Clear() never allocate heap memory when returning slots.
    if (m_vctFreeSlots.capacity() < m_vctSparseToDense.size())
    {
      const size_t uTargetFreeCapacity =
        (m_vctSparseToDense.capacity() > kMaxSlots)
          ? static_cast<size_t>(kMaxSlots)
          : m_vctSparseToDense.capacity();
      m_vctFreeSlots.reserve(uTargetFreeCapacity);
    }
  }

  const HandleType hNewHandle =
    HandleType::FromParts(uSparseIndex, static_cast<uint32_t>(uGeneration));
  m_vctDenseValues.emplace_back(std::forward<TArgs>(_oArgs)...);
  m_vctDenseHandles.push_back(hNewHandle);

  return hNewHandle;
}

template <typename TValue, typename TTag>
bool CResourcePool<TValue, TTag>::Destroy(HandleType _hHandle) noexcept
{
  if (!IsValid(_hHandle))
  {
    return false;
  }

  const uint32_t uSparseIndex = _hHandle.Index();
  const uint32_t uDenseIndex = m_vctSparseToDense[uSparseIndex];
  const uint32_t uLastDenseIndex = static_cast<uint32_t>(m_vctDenseValues.size() - 1u);

  m_vctGenerations[uSparseIndex] = NextGeneration(m_vctGenerations[uSparseIndex]);
  m_vctSparseToDense[uSparseIndex] = kInvalidSparseIndex;
  m_vctFreeSlots.push_back(uSparseIndex);

  if (uDenseIndex != uLastDenseIndex)
  {
    const HandleType hMovedHandle = m_vctDenseHandles[uLastDenseIndex];
    m_vctDenseValues[uDenseIndex] = std::move(m_vctDenseValues[uLastDenseIndex]);
    m_vctDenseHandles[uDenseIndex] = hMovedHandle;
    m_vctSparseToDense[hMovedHandle.Index()] = uDenseIndex;
  }

  m_vctDenseValues.pop_back();
  m_vctDenseHandles.pop_back();

  return true;
}

template <typename TValue, typename TTag>
void CResourcePool<TValue, TTag>::Clear() noexcept
{
  const uint32_t uLiveCount = static_cast<uint32_t>(m_vctDenseHandles.size());
  for (uint32_t uRevOffset = uLiveCount; uRevOffset > 0u; --uRevOffset)
  {
    const HandleType hLiveHandle = m_vctDenseHandles[uRevOffset - 1u];
    const uint32_t uSparseIndex = hLiveHandle.Index();
    m_vctGenerations[uSparseIndex] = NextGeneration(m_vctGenerations[uSparseIndex]);
    m_vctSparseToDense[uSparseIndex] = kInvalidSparseIndex;
    m_vctFreeSlots.push_back(uSparseIndex);
  }

  m_vctDenseValues.clear();
  m_vctDenseHandles.clear();
}

template <typename TValue, typename TTag>
bool CResourcePool<TValue, TTag>::IsValid(HandleType _hHandle) const noexcept
{
  if (!_hHandle.IsValid())
  {
    return false;
  }

  const uint32_t uSparseIndex = _hHandle.Index();
  if (uSparseIndex >= m_vctSparseToDense.size())
  {
    return false;
  }

  if (m_vctGenerations[uSparseIndex] != static_cast<uint16_t>(_hHandle.Generation()))
  {
    return false;
  }

  const uint32_t uDenseIndex = m_vctSparseToDense[uSparseIndex];
  return (uDenseIndex != kInvalidSparseIndex) && (uDenseIndex < m_vctDenseValues.size());
}

template <typename TValue, typename TTag>
TValue* CResourcePool<TValue, TTag>::TryGet(HandleType _hHandle) noexcept
{
  if (!_hHandle.IsValid())
  {
    return nullptr;
  }

  const uint32_t uSparseIndex = _hHandle.Index();
  if (uSparseIndex >= m_vctSparseToDense.size())
  {
    return nullptr;
  }

  if (m_vctGenerations[uSparseIndex] != static_cast<uint16_t>(_hHandle.Generation()))
  {
    return nullptr;
  }

  const uint32_t uDenseIndex = m_vctSparseToDense[uSparseIndex];
  if ((uDenseIndex == kInvalidSparseIndex) || (uDenseIndex >= m_vctDenseValues.size()))
  {
    return nullptr;
  }

  return &m_vctDenseValues[uDenseIndex];
}

template <typename TValue, typename TTag>
const TValue* CResourcePool<TValue, TTag>::TryGet(HandleType _hHandle) const noexcept
{
  if (!_hHandle.IsValid())
  {
    return nullptr;
  }

  const uint32_t uSparseIndex = _hHandle.Index();
  if (uSparseIndex >= m_vctSparseToDense.size())
  {
    return nullptr;
  }

  if (m_vctGenerations[uSparseIndex] != static_cast<uint16_t>(_hHandle.Generation()))
  {
    return nullptr;
  }

  const uint32_t uDenseIndex = m_vctSparseToDense[uSparseIndex];
  if ((uDenseIndex == kInvalidSparseIndex) || (uDenseIndex >= m_vctDenseValues.size()))
  {
    return nullptr;
  }

  return &m_vctDenseValues[uDenseIndex];
}

template <typename TValue, typename TTag>
uint32_t CResourcePool<TValue, TTag>::Size() const noexcept
{
  return static_cast<uint32_t>(m_vctDenseValues.size());
}

template <typename TValue, typename TTag>
uint32_t CResourcePool<TValue, TTag>::Capacity() const noexcept
{
  return static_cast<uint32_t>(m_vctDenseValues.capacity());
}

template <typename TValue, typename TTag>
bool CResourcePool<TValue, TTag>::IsEmpty() const noexcept
{
  return m_vctDenseValues.empty();
}

template <typename TValue, typename TTag>
uint32_t CResourcePool<TValue, TTag>::FreeSlotCount() const noexcept
{
  return static_cast<uint32_t>(m_vctFreeSlots.size());
}

template <typename TValue, typename TTag>
TValue* CResourcePool<TValue, TTag>::DenseData() noexcept
{
  return m_vctDenseValues.data();
}

template <typename TValue, typename TTag>
const TValue* CResourcePool<TValue, TTag>::DenseData() const noexcept
{
  return m_vctDenseValues.data();
}

template <typename TValue, typename TTag>
const typename CResourcePool<TValue, TTag>::HandleType*
CResourcePool<TValue, TTag>::DenseHandles() const noexcept
{
  return m_vctDenseHandles.data();
}

template <typename TValue, typename TTag>
TValue* CResourcePool<TValue, TTag>::begin() noexcept
{
  return m_vctDenseValues.data();
}

template <typename TValue, typename TTag>
TValue* CResourcePool<TValue, TTag>::end() noexcept
{
  return m_vctDenseValues.data() + m_vctDenseValues.size();
}

template <typename TValue, typename TTag>
const TValue* CResourcePool<TValue, TTag>::begin() const noexcept
{
  return m_vctDenseValues.data();
}

template <typename TValue, typename TTag>
const TValue* CResourcePool<TValue, TTag>::end() const noexcept
{
  return m_vctDenseValues.data() + m_vctDenseValues.size();
}

template <typename TValue, typename TTag>
const TValue* CResourcePool<TValue, TTag>::cbegin() const noexcept
{
  return m_vctDenseValues.data();
}

template <typename TValue, typename TTag>
const TValue* CResourcePool<TValue, TTag>::cend() const noexcept
{
  return m_vctDenseValues.data() + m_vctDenseValues.size();
}

} // namespace core::containers
