#pragma once

#include <cassert>
#include <utility>

namespace ecs
{

namespace detail
{

template <typename TComponent, typename TPoolPtr>
[[nodiscard]] bool TryResolvePoolComponent(
  TPoolPtr _pPool,
  uint32_t _uPoolIndex,
  uint32_t _uLeadPoolIndex,
  uint32_t _uLeadDenseIndex,
  Entity _hEntity,
  TComponent*& _pOutComponent) noexcept
{
  if (_uPoolIndex == _uLeadPoolIndex)
  {
    _pOutComponent = _pPool->DenseData() + _uLeadDenseIndex;
    return true;
  }

  _pOutComponent = _pPool->TryGet(_hEntity);
  return _pOutComponent != nullptr;
}

} // namespace detail

// -----------------------------------------------------------------------------
// CView<TComponents...>::CIterator
// -----------------------------------------------------------------------------

template <typename... TComponents>
CView<TComponents...>::CIterator::CIterator(
  const CView* _pView,
  uint32_t _uLeadDenseIndex) noexcept
  : m_pView(_pView)
  , m_uLeadDenseIndex(_uLeadDenseIndex)
{
  AdvanceToValid();
}

template <typename... TComponents>
typename CView<TComponents...>::CIterator::value_type
CView<TComponents...>::CIterator::operator*() const noexcept
{
  assert((m_pView != nullptr) && (m_uLeadDenseIndex < m_pView->m_uLeadCount));
  return m_pView->DereferenceAtLeadIndex(m_uLeadDenseIndex);
}

template <typename... TComponents>
typename CView<TComponents...>::CIterator&
CView<TComponents...>::CIterator::operator++() noexcept
{
  if ((m_pView != nullptr) && (m_uLeadDenseIndex < m_pView->m_uLeadCount))
  {
    ++m_uLeadDenseIndex;
    AdvanceToValid();
  }
  return *this;
}

template <typename... TComponents>
typename CView<TComponents...>::CIterator
CView<TComponents...>::CIterator::operator++(int) noexcept
{
  CIterator oCopy = *this;
  ++(*this);
  return oCopy;
}

template <typename... TComponents>
bool CView<TComponents...>::CIterator::operator==(const CIterator& _oRhs) const noexcept
{
  return (m_pView == _oRhs.m_pView) && (m_uLeadDenseIndex == _oRhs.m_uLeadDenseIndex);
}

template <typename... TComponents>
bool CView<TComponents...>::CIterator::operator!=(const CIterator& _oRhs) const noexcept
{
  return !(*this == _oRhs);
}

template <typename... TComponents>
void CView<TComponents...>::CIterator::AdvanceToValid() noexcept
{
  if (m_pView == nullptr)
  {
    return;
  }

  while (m_uLeadDenseIndex < m_pView->m_uLeadCount)
  {
    const Entity hCandidate = m_pView->m_pLeadEntities[m_uLeadDenseIndex];
    if (m_pView->MatchesAllOtherPools(hCandidate))
    {
      break;
    }
    ++m_uLeadDenseIndex;
  }
}

// -----------------------------------------------------------------------------
// CView<TComponents...>
// -----------------------------------------------------------------------------

template <typename... TComponents>
CView<TComponents...>::CView(detail::ViewPoolPtr<TComponents>... _pPools) noexcept
  : m_tplPools(_pPools...)
{
  // If any required pool is null or empty, the intersection contains 0 entities.
  if (((_pPools == nullptr) || ...) || ((_pPools->Size() == 0u) || ...))
  {
    m_pLeadEntities = nullptr;
    m_uLeadCount = 0u;
    m_uLeadPoolIndex = 0u;
    return;
  }

  // Select the pool with minimum Size() as the lead iteration set.
  uint32_t uBestSize = 0xFFFFFFFFu;
  uint32_t uBestPoolIndex = 0u;
  const Entity* pBestEntities = nullptr;
  uint32_t uCurrentIndex = 0u;

  auto fnConsiderPool = [&](const auto* _pCandidatePool) noexcept
  {
    const uint32_t uCandidateSize = _pCandidatePool->Size();
    if (uCandidateSize < uBestSize)
    {
      uBestSize = uCandidateSize;
      uBestPoolIndex = uCurrentIndex;
      pBestEntities = _pCandidatePool->DenseEntities();
    }
    ++uCurrentIndex;
  };

  (fnConsiderPool(_pPools), ...);

  m_pLeadEntities = pBestEntities;
  m_uLeadCount = uBestSize;
  m_uLeadPoolIndex = uBestPoolIndex;
}

template <typename... TComponents>
typename CView<TComponents...>::CIterator CView<TComponents...>::begin() const noexcept
{
  return CIterator(this, 0u);
}

template <typename... TComponents>
typename CView<TComponents...>::CIterator CView<TComponents...>::end() const noexcept
{
  return CIterator(this, m_uLeadCount);
}

template <typename... TComponents>
template <typename TFunc>
void CView<TComponents...>::Each(TFunc&& _fnCallback) const
{
  if (m_uLeadCount == 0u)
  {
    return;
  }

  if constexpr (sizeof...(TComponents) == 1u)
  {
    auto* pLeadData = std::get<0>(m_tplPools)->DenseData();
    for (uint32_t uLeadIdx = 0u; uLeadIdx < m_uLeadCount; ++uLeadIdx)
    {
      _fnCallback(m_pLeadEntities[uLeadIdx], pLeadData[uLeadIdx]);
    }
  }
  else
  {
    [&]<size_t... kIndices>(std::index_sequence<kIndices...>)
    {
      for (uint32_t uLeadIdx = 0u; uLeadIdx < m_uLeadCount; ++uLeadIdx)
      {
        const Entity hEntity = m_pLeadEntities[uLeadIdx];
        std::tuple<TComponents*...> tplCompPtrs{};
        const bool bAllPresent =
          (detail::TryResolvePoolComponent<TComponents>(
             std::get<kIndices>(m_tplPools),
             static_cast<uint32_t>(kIndices),
             m_uLeadPoolIndex,
             uLeadIdx,
             hEntity,
             std::get<kIndices>(tplCompPtrs)) && ...);
        if (bAllPresent)
        {
          _fnCallback(hEntity, (*std::get<kIndices>(tplCompPtrs))...);
        }
      }
    }(std::index_sequence_for<TComponents...>{});
  }
}

template <typename... TComponents>
uint32_t CView<TComponents...>::SizeHint() const noexcept
{
  return m_uLeadCount;
}

template <typename... TComponents>
bool CView<TComponents...>::IsEmptyHint() const noexcept
{
  return m_uLeadCount == 0u;
}

template <typename... TComponents>
bool CView<TComponents...>::MatchesAllOtherPools(Entity _hEntity) const noexcept
{
  if constexpr (sizeof...(TComponents) == 1u)
  {
    (void)_hEntity;
    return true;
  }
  else
  {
    return [&]<size_t... kIndices>(std::index_sequence<kIndices...>) noexcept -> bool
    {
      return (((static_cast<uint32_t>(kIndices) == m_uLeadPoolIndex) ||
               std::get<kIndices>(m_tplPools)->Contains(_hEntity)) && ...);
    }(std::index_sequence_for<TComponents...>{});
  }
}

template <typename... TComponents>
typename CView<TComponents...>::ValueTuple
CView<TComponents...>::DereferenceAtLeadIndex(uint32_t _uLeadDenseIndex) const noexcept
{
  const Entity hEntity = m_pLeadEntities[_uLeadDenseIndex];
  return [&]<size_t... kIndices>(std::index_sequence<kIndices...>) noexcept -> ValueTuple
  {
    return ValueTuple(
      hEntity,
      ((static_cast<uint32_t>(kIndices) == m_uLeadPoolIndex)
         ? std::get<kIndices>(m_tplPools)->DenseData()[_uLeadDenseIndex]
         : std::get<kIndices>(m_tplPools)->Get(hEntity))...);
  }(std::index_sequence_for<TComponents...>{});
}

} // namespace ecs
