#pragma once

#include <cassert>
#include <utility>

namespace ecs
{

template <typename TComponent>
const ComponentDescriptor& CRegistry::RegisterComponent(
  const char* _szName,
  std::initializer_list<FieldDescriptor> _oFields)
{
  EnsurePool<TComponent>(_szName);

  const ComponentTypeId uTypeId = ComponentType<TComponent>::Id();
  const uint32_t uDescIndex = m_vctPoolsByTypeId[uTypeId].m_uDescriptorIndex;
  ComponentDescriptor& rDesc = m_vctDescriptors[uDescIndex];

  if (_szName != nullptr)
  {
    rDesc.m_szName = _szName;
  }
  rDesc.m_vctFields.assign(_oFields.begin(), _oFields.end());

  return rDesc;
}

template <typename TComponent>
const ComponentDescriptor* CRegistry::GetComponentDescriptor() const noexcept
{
  return GetComponentDescriptor(ComponentType<TComponent>::Id());
}

template <typename TComponent>
void CRegistry::ReserveComponent(uint32_t _uEntityCapacity, uint32_t _uComponentCapacity)
{
  EnsurePool<TComponent>(nullptr).Reserve(_uEntityCapacity, _uComponentCapacity);
}

template <typename TComponent, typename... TArgs>
TComponent& CRegistry::Emplace(Entity _hEntity, TArgs&&... _oArgs)
{
  assert(IsAlive(_hEntity) && "CRegistry::Emplace requires a live Entity handle.");
  return EnsurePool<TComponent>(nullptr).Emplace(_hEntity, std::forward<TArgs>(_oArgs)...);
}

template <typename TComponent, typename... TArgs>
TComponent& CRegistry::AddOrReplace(Entity _hEntity, TArgs&&... _oArgs)
{
  return Emplace<TComponent>(_hEntity, std::forward<TArgs>(_oArgs)...);
}

template <typename TComponent>
bool CRegistry::Remove(Entity _hEntity) noexcept
{
  if (!IsAlive(_hEntity))
  {
    return false;
  }

  CSparseSet<TComponent>* pPool = TryGetPool<TComponent>();
  return (pPool != nullptr) ? pPool->Remove(_hEntity) : false;
}

template <typename TComponent>
bool CRegistry::Has(Entity _hEntity) const noexcept
{
  using CleanType = std::remove_const_t<TComponent>;

  if (!IsAlive(_hEntity))
  {
    return false;
  }

  const CSparseSet<CleanType>* pPool = TryGetPool<CleanType>();
  return (pPool != nullptr) ? pPool->Contains(_hEntity) : false;
}

template <typename... TComponents>
bool CRegistry::HasAll(Entity _hEntity) const noexcept
{
  static_assert(sizeof...(TComponents) >= 1u,
                "CRegistry::HasAll requires at least one component type.");
  if (!IsAlive(_hEntity))
  {
    return false;
  }

  return (Has<TComponents>(_hEntity) && ...);
}

template <typename TComponent>
TComponent* CRegistry::TryGet(Entity _hEntity) noexcept
{
  using CleanType = std::remove_const_t<TComponent>;

  if (!IsAlive(_hEntity))
  {
    return nullptr;
  }

  CSparseSet<CleanType>* pPool = TryGetPool<CleanType>();
  return (pPool != nullptr) ? pPool->TryGet(_hEntity) : nullptr;
}

template <typename TComponent>
const TComponent* CRegistry::TryGet(Entity _hEntity) const noexcept
{
  using CleanType = std::remove_const_t<TComponent>;

  if (!IsAlive(_hEntity))
  {
    return nullptr;
  }

  const CSparseSet<CleanType>* pPool = TryGetPool<CleanType>();
  return (pPool != nullptr) ? pPool->TryGet(_hEntity) : nullptr;
}

template <typename TComponent>
TComponent& CRegistry::Get(Entity _hEntity) noexcept
{
  using CleanType = std::remove_const_t<TComponent>;

  assert(Has<CleanType>(_hEntity) && "CRegistry::Get requires live Entity owning TComponent.");
  return TryGetPool<CleanType>()->Get(_hEntity);
}

template <typename TComponent>
const TComponent& CRegistry::Get(Entity _hEntity) const noexcept
{
  using CleanType = std::remove_const_t<TComponent>;

  assert(Has<CleanType>(_hEntity) && "CRegistry::Get requires live Entity owning TComponent.");
  return TryGetPool<CleanType>()->Get(_hEntity);
}

template <typename TComponent>
CSparseSet<TComponent>* CRegistry::TryGetPool() noexcept
{
  const ComponentTypeId uTypeId = ComponentType<TComponent>::Id();
  if (uTypeId >= m_vctPoolsByTypeId.size())
  {
    return nullptr;
  }

  return static_cast<CSparseSet<TComponent>*>(m_vctPoolsByTypeId[uTypeId].m_pPool);
}

template <typename TComponent>
const CSparseSet<TComponent>* CRegistry::TryGetPool() const noexcept
{
  const ComponentTypeId uTypeId = ComponentType<TComponent>::Id();
  if (uTypeId >= m_vctPoolsByTypeId.size())
  {
    return nullptr;
  }

  return static_cast<const CSparseSet<TComponent>*>(m_vctPoolsByTypeId[uTypeId].m_pPool);
}

template <typename... TComponents>
CView<TComponents...> CRegistry::View() noexcept
{
  return CView<TComponents...>(TryGetPool<std::remove_const_t<TComponents>>()...);
}

template <typename... TComponents>
CView<const std::remove_const_t<TComponents>...> CRegistry::View() const noexcept
{
  return CView<const std::remove_const_t<TComponents>...>(
    TryGetPool<std::remove_const_t<TComponents>>()...);
}

template <typename... TComponents>
CView<TComponents...> CRegistry::view() noexcept
{
  return View<TComponents...>();
}

template <typename... TComponents>
CView<const std::remove_const_t<TComponents>...> CRegistry::view() const noexcept
{
  return View<TComponents...>();
}

template <typename TComponent>
CSparseSet<TComponent>& CRegistry::EnsurePool(const char* _szFallbackName)
{
  const ComponentTypeId uTypeId = ComponentType<TComponent>::Id();
  if (uTypeId >= m_vctPoolsByTypeId.size())
  {
    m_vctPoolsByTypeId.resize(static_cast<size_t>(uTypeId) + 1u);
  }

  PoolEntry& rEntry = m_vctPoolsByTypeId[uTypeId];
  if (rEntry.m_pPool == nullptr)
  {
    auto* pNewPool = new CSparseSet<TComponent>();
    const uint32_t uDescIndex = static_cast<uint32_t>(m_vctDescriptors.size());

    ComponentDescriptor oDesc{};
    oDesc.m_uTypeId = uTypeId;
    oDesc.m_szName = (_szFallbackName != nullptr) ? _szFallbackName : "UnnamedComponent";
    oDesc.m_uSize = static_cast<uint32_t>(sizeof(TComponent));
    oDesc.m_uAlignment = static_cast<uint32_t>(alignof(TComponent));
    oDesc.m_bIsTriviallyCopyable = std::is_trivially_copyable_v<TComponent>;

    m_vctDescriptors.push_back(std::move(oDesc));
    m_vctActiveTypeIds.push_back(uTypeId);

    rEntry.m_pPool = pNewPool;
    rEntry.m_oOps = MakeSparseSetOps<TComponent>();
    rEntry.m_uDescriptorIndex = uDescIndex;
  }

  return *static_cast<CSparseSet<TComponent>*>(rEntry.m_pPool);
}

} // namespace ecs
