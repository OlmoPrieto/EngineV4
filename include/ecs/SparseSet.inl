#pragma once

#include <cassert>
#include <utility>

namespace ecs
{

template <typename TComponent>
void CSparseSet<TComponent>::Reserve(uint32_t _uMaxEntityIndex, uint32_t _uComponentCapacity)
{
  const uint32_t uClampedSparse = (_uMaxEntityIndex > kMaxEntities) ? kMaxEntities : _uMaxEntityIndex;
  const uint32_t uClampedDense = (_uComponentCapacity > kMaxEntities) ? kMaxEntities : _uComponentCapacity;

  if (uClampedSparse > m_vctSparse.size())
  {
    m_vctSparse.resize(uClampedSparse, kInvalidDenseIndex);
  }

  m_vctDenseEntities.reserve(uClampedDense);
  m_vctDenseComponents.reserve(uClampedDense);
}

template <typename TComponent>
template <typename... TArgs>
TComponent& CSparseSet<TComponent>::Emplace(Entity _hEntity, TArgs&&... _oArgs)
{
  assert(_hEntity.IsValid() && "Cannot emplace component onto an invalid Entity handle.");

  const uint32_t uSlot = _hEntity.Index();
  assert((uSlot < kMaxEntities) && "Entity slot index exceeds kMaxEntities.");

  if (uSlot >= m_vctSparse.size())
  {
    m_vctSparse.resize(static_cast<size_t>(uSlot) + 1u, kInvalidDenseIndex);
  }

  const uint32_t uExistingDense = m_vctSparse[uSlot];
  if (uExistingDense != kInvalidDenseIndex)
  {
    m_vctDenseEntities[uExistingDense] = _hEntity;
    if constexpr (std::is_constructible_v<TComponent, TArgs...>)
    {
      m_vctDenseComponents[uExistingDense] = TComponent(std::forward<TArgs>(_oArgs)...);
    }
    else
    {
      m_vctDenseComponents[uExistingDense] = TComponent{ std::forward<TArgs>(_oArgs)... };
    }
    return m_vctDenseComponents[uExistingDense];
  }

  const uint32_t uNewDense = static_cast<uint32_t>(m_vctDenseComponents.size());
  m_vctDenseEntities.push_back(_hEntity);
  if constexpr (std::is_constructible_v<TComponent, TArgs...>)
  {
    m_vctDenseComponents.emplace_back(std::forward<TArgs>(_oArgs)...);
  }
  else
  {
    m_vctDenseComponents.push_back(TComponent{ std::forward<TArgs>(_oArgs)... });
  }
  m_vctSparse[uSlot] = uNewDense;

  return m_vctDenseComponents.back();
}

template <typename TComponent>
bool CSparseSet<TComponent>::Remove(Entity _hEntity) noexcept
{
  const uint32_t uDenseIndex = GetDenseIndex(_hEntity);
  if (uDenseIndex == kInvalidDenseIndex)
  {
    return false;
  }

  const uint32_t uRemovedSlot = _hEntity.Index();
  const uint32_t uLastDenseIndex = static_cast<uint32_t>(m_vctDenseComponents.size() - 1u);

  if (uDenseIndex != uLastDenseIndex)
  {
    const Entity hMovedEntity = m_vctDenseEntities[uLastDenseIndex];
    m_vctDenseEntities[uDenseIndex] = hMovedEntity;
    m_vctDenseComponents[uDenseIndex] = std::move(m_vctDenseComponents[uLastDenseIndex]);
    m_vctSparse[hMovedEntity.Index()] = uDenseIndex;
  }

  m_vctSparse[uRemovedSlot] = kInvalidDenseIndex;
  m_vctDenseEntities.pop_back();
  m_vctDenseComponents.pop_back();

  return true;
}

template <typename TComponent>
bool CSparseSet<TComponent>::Contains(Entity _hEntity) const noexcept
{
  return GetDenseIndex(_hEntity) != kInvalidDenseIndex;
}

template <typename TComponent>
uint32_t CSparseSet<TComponent>::GetDenseIndex(Entity _hEntity) const noexcept
{
  if (!_hEntity.IsValid())
  {
    return kInvalidDenseIndex;
  }

  const uint32_t uSlot = _hEntity.Index();
  if (uSlot >= m_vctSparse.size())
  {
    return kInvalidDenseIndex;
  }

  const uint32_t uDenseIndex = m_vctSparse[uSlot];
  if ((uDenseIndex == kInvalidDenseIndex) || (uDenseIndex >= m_vctDenseEntities.size()))
  {
    return kInvalidDenseIndex;
  }

  return (m_vctDenseEntities[uDenseIndex] == _hEntity) ? uDenseIndex : kInvalidDenseIndex;
}

template <typename TComponent>
TComponent* CSparseSet<TComponent>::TryGet(Entity _hEntity) noexcept
{
  const uint32_t uDenseIndex = GetDenseIndex(_hEntity);
  return (uDenseIndex != kInvalidDenseIndex) ? &m_vctDenseComponents[uDenseIndex] : nullptr;
}

template <typename TComponent>
const TComponent* CSparseSet<TComponent>::TryGet(Entity _hEntity) const noexcept
{
  const uint32_t uDenseIndex = GetDenseIndex(_hEntity);
  return (uDenseIndex != kInvalidDenseIndex) ? &m_vctDenseComponents[uDenseIndex] : nullptr;
}

template <typename TComponent>
TComponent& CSparseSet<TComponent>::Get(Entity _hEntity) noexcept
{
  assert(Contains(_hEntity) && "CSparseSet::Get requires _hEntity to exist in this sparse set.");
  return m_vctDenseComponents[m_vctSparse[_hEntity.Index()]];
}

template <typename TComponent>
const TComponent& CSparseSet<TComponent>::Get(Entity _hEntity) const noexcept
{
  assert(Contains(_hEntity) && "CSparseSet::Get requires _hEntity to exist in this sparse set.");
  return m_vctDenseComponents[m_vctSparse[_hEntity.Index()]];
}

template <typename TComponent>
void CSparseSet<TComponent>::Clear() noexcept
{
  for (const Entity hLiveEntity : m_vctDenseEntities)
  {
    const uint32_t uSlot = hLiveEntity.Index();
    if (uSlot < m_vctSparse.size())
    {
      m_vctSparse[uSlot] = kInvalidDenseIndex;
    }
  }

  m_vctDenseComponents.clear();
  m_vctDenseEntities.clear();
}

template <typename TComponent>
uint32_t CSparseSet<TComponent>::Size() const noexcept
{
  return static_cast<uint32_t>(m_vctDenseComponents.size());
}

template <typename TComponent>
uint32_t CSparseSet<TComponent>::Capacity() const noexcept
{
  return static_cast<uint32_t>(m_vctDenseComponents.capacity());
}

template <typename TComponent>
uint32_t CSparseSet<TComponent>::SparseCapacity() const noexcept
{
  return static_cast<uint32_t>(m_vctSparse.capacity());
}

template <typename TComponent>
bool CSparseSet<TComponent>::IsEmpty() const noexcept
{
  return m_vctDenseComponents.empty();
}

template <typename TComponent>
const Entity* CSparseSet<TComponent>::DenseEntities() const noexcept
{
  return m_vctDenseEntities.data();
}

template <typename TComponent>
TComponent* CSparseSet<TComponent>::DenseData() noexcept
{
  return m_vctDenseComponents.data();
}

template <typename TComponent>
const TComponent* CSparseSet<TComponent>::DenseData() const noexcept
{
  return m_vctDenseComponents.data();
}

template <typename TComponent>
TComponent* CSparseSet<TComponent>::begin() noexcept
{
  return m_vctDenseComponents.data();
}

template <typename TComponent>
TComponent* CSparseSet<TComponent>::end() noexcept
{
  return m_vctDenseComponents.data() + m_vctDenseComponents.size();
}

template <typename TComponent>
const TComponent* CSparseSet<TComponent>::begin() const noexcept
{
  return m_vctDenseComponents.data();
}

template <typename TComponent>
const TComponent* CSparseSet<TComponent>::end() const noexcept
{
  return m_vctDenseComponents.data() + m_vctDenseComponents.size();
}

template <typename TComponent>
const TComponent* CSparseSet<TComponent>::cbegin() const noexcept
{
  return m_vctDenseComponents.data();
}

template <typename TComponent>
const TComponent* CSparseSet<TComponent>::cend() const noexcept
{
  return m_vctDenseComponents.data() + m_vctDenseComponents.size();
}

template <typename TComponent>
SparseSetOps MakeSparseSetOps() noexcept
{
  SparseSetOps oOps{};

  oOps.m_pfncDestroyPool = [](void* _pPool) noexcept
  {
    delete static_cast<CSparseSet<TComponent>*>(_pPool);
  };

  oOps.m_pfncRemoveEntity = [](void* _pPool, Entity _hEntity) noexcept -> bool
  {
    return static_cast<CSparseSet<TComponent>*>(_pPool)->Remove(_hEntity);
  };

  oOps.m_pfncContainsEntity = [](const void* _pPool, Entity _hEntity) noexcept -> bool
  {
    return static_cast<const CSparseSet<TComponent>*>(_pPool)->Contains(_hEntity);
  };

  oOps.m_pfncGetRaw = [](void* _pPool, Entity _hEntity) noexcept -> void*
  {
    return static_cast<CSparseSet<TComponent>*>(_pPool)->TryGet(_hEntity);
  };

  oOps.m_pfncGetConstRaw = [](const void* _pPool, Entity _hEntity) noexcept -> const void*
  {
    return static_cast<const CSparseSet<TComponent>*>(_pPool)->TryGet(_hEntity);
  };

  oOps.m_pfncClear = [](void* _pPool) noexcept
  {
    static_cast<CSparseSet<TComponent>*>(_pPool)->Clear();
  };

  oOps.m_pfncSize = [](const void* _pPool) noexcept -> uint32_t
  {
    return static_cast<const CSparseSet<TComponent>*>(_pPool)->Size();
  };

  oOps.m_pfncDenseEntities = [](const void* _pPool) noexcept -> const Entity*
  {
    return static_cast<const CSparseSet<TComponent>*>(_pPool)->DenseEntities();
  };

  return oOps;
}

} // namespace ecs
