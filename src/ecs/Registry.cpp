#include "ecs/Registry.h"

#include <utility>

namespace ecs
{

CRegistry::~CRegistry() noexcept
{
  for (const ComponentTypeId uTypeId : m_vctActiveTypeIds)
  {
    if (uTypeId < m_vctPoolsByTypeId.size())
    {
      PoolEntry& rEntry = m_vctPoolsByTypeId[uTypeId];
      if ((rEntry.m_pPool != nullptr) && (rEntry.m_oOps.m_pfncDestroyPool != nullptr))
      {
        rEntry.m_oOps.m_pfncDestroyPool(rEntry.m_pPool);
        rEntry.m_pPool = nullptr;
      }
    }
  }

  m_vctPoolsByTypeId.clear();
  m_vctActiveTypeIds.clear();
  m_vctDescriptors.clear();
  m_uAliveCount = 0u;
}

CRegistry::CRegistry(CRegistry&& _oOther) noexcept
  : m_vctGenerations(std::move(_oOther.m_vctGenerations))
  , m_vctAliveFlags(std::move(_oOther.m_vctAliveFlags))
  , m_vctFreeSlots(std::move(_oOther.m_vctFreeSlots))
  , m_uAliveCount(_oOther.m_uAliveCount)
  , m_vctPoolsByTypeId(std::move(_oOther.m_vctPoolsByTypeId))
  , m_vctActiveTypeIds(std::move(_oOther.m_vctActiveTypeIds))
  , m_vctDescriptors(std::move(_oOther.m_vctDescriptors))
{
  _oOther.m_uAliveCount = 0u;
  _oOther.m_vctPoolsByTypeId.clear();
  _oOther.m_vctActiveTypeIds.clear();
  _oOther.m_vctDescriptors.clear();
}

CRegistry& CRegistry::operator=(CRegistry&& _oOther) noexcept
{
  if (this != &_oOther)
  {
    for (const ComponentTypeId uTypeId : m_vctActiveTypeIds)
    {
      if (uTypeId < m_vctPoolsByTypeId.size())
      {
        PoolEntry& rEntry = m_vctPoolsByTypeId[uTypeId];
        if ((rEntry.m_pPool != nullptr) && (rEntry.m_oOps.m_pfncDestroyPool != nullptr))
        {
          rEntry.m_oOps.m_pfncDestroyPool(rEntry.m_pPool);
          rEntry.m_pPool = nullptr;
        }
      }
    }

    m_vctGenerations = std::move(_oOther.m_vctGenerations);
    m_vctAliveFlags = std::move(_oOther.m_vctAliveFlags);
    m_vctFreeSlots = std::move(_oOther.m_vctFreeSlots);
    m_uAliveCount = _oOther.m_uAliveCount;
    m_vctPoolsByTypeId = std::move(_oOther.m_vctPoolsByTypeId);
    m_vctActiveTypeIds = std::move(_oOther.m_vctActiveTypeIds);
    m_vctDescriptors = std::move(_oOther.m_vctDescriptors);

    _oOther.m_uAliveCount = 0u;
    _oOther.m_vctPoolsByTypeId.clear();
    _oOther.m_vctActiveTypeIds.clear();
    _oOther.m_vctDescriptors.clear();
  }

  return *this;
}

void CRegistry::ReserveEntities(uint32_t _uCapacity)
{
  const uint32_t uClampedCapacity = (_uCapacity > kMaxEntities) ? kMaxEntities : _uCapacity;
  m_vctGenerations.reserve(uClampedCapacity);
  m_vctAliveFlags.reserve(uClampedCapacity);
  m_vctFreeSlots.reserve(uClampedCapacity);
}

Entity CRegistry::CreateEntity()
{
  uint32_t uSlot = 0u;
  uint16_t uGeneration = core::containers::kMinValidHandleGeneration;

  if (!m_vctFreeSlots.empty())
  {
    uSlot = m_vctFreeSlots.back();
    m_vctFreeSlots.pop_back();
    uGeneration = m_vctGenerations[uSlot];
    m_vctAliveFlags[uSlot] = 1u;
  }
  else
  {
    if (m_vctGenerations.size() >= kMaxEntities)
    {
      return Entity::Invalid();
    }

    uSlot = static_cast<uint32_t>(m_vctGenerations.size());
    uGeneration = core::containers::kMinValidHandleGeneration;
    m_vctGenerations.push_back(uGeneration);
    m_vctAliveFlags.push_back(1u);

    // Pre-reserve free-list capacity so DestroyEntity() and Clear() never allocate memory.
    if (m_vctFreeSlots.capacity() < m_vctGenerations.size())
    {
      const size_t uTargetFreeCapacity =
        (m_vctGenerations.capacity() > kMaxEntities)
          ? static_cast<size_t>(kMaxEntities)
          : m_vctGenerations.capacity();
      m_vctFreeSlots.reserve(uTargetFreeCapacity);
    }
  }

  ++m_uAliveCount;
  return Entity::FromParts(uSlot, static_cast<uint32_t>(uGeneration));
}

bool CRegistry::DestroyEntity(Entity _hEntity) noexcept
{
  if (!IsAlive(_hEntity))
  {
    return false;
  }

  for (const ComponentTypeId uTypeId : m_vctActiveTypeIds)
  {
    PoolEntry& rEntry = m_vctPoolsByTypeId[uTypeId];
    if ((rEntry.m_pPool != nullptr) && (rEntry.m_oOps.m_pfncRemoveEntity != nullptr))
    {
      rEntry.m_oOps.m_pfncRemoveEntity(rEntry.m_pPool, _hEntity);
    }
  }

  const uint32_t uSlot = _hEntity.Index();
  m_vctAliveFlags[uSlot] = 0u;
  m_vctGenerations[uSlot] = core::containers::NextGeneration(m_vctGenerations[uSlot]);
  m_vctFreeSlots.push_back(uSlot);
  --m_uAliveCount;

  return true;
}

bool CRegistry::IsAlive(Entity _hEntity) const noexcept
{
  if (!_hEntity.IsValid())
  {
    return false;
  }

  const uint32_t uSlot = _hEntity.Index();
  if (uSlot >= m_vctGenerations.size())
  {
    return false;
  }

  return (m_vctAliveFlags[uSlot] != 0u) &&
         (m_vctGenerations[uSlot] == static_cast<uint16_t>(_hEntity.Generation()));
}

uint32_t CRegistry::AliveCount() const noexcept
{
  return m_uAliveCount;
}

uint32_t CRegistry::EntitySlotCapacity() const noexcept
{
  return static_cast<uint32_t>(m_vctGenerations.capacity());
}

void CRegistry::GetAliveEntities(std::vector<Entity>& _rOutEntities) const
{
  _rOutEntities.clear();
  _rOutEntities.reserve(m_uAliveCount);
  const uint32_t uSlotCount = static_cast<uint32_t>(m_vctGenerations.size());
  for (uint32_t uSlot = 0u; uSlot < uSlotCount; ++uSlot)
  {
    if (m_vctAliveFlags[uSlot] != 0u)
    {
      _rOutEntities.push_back(Entity::FromParts(uSlot, static_cast<uint32_t>(m_vctGenerations[uSlot])));
    }
  }
}

void CRegistry::Clear() noexcept
{
  for (const ComponentTypeId uTypeId : m_vctActiveTypeIds)
  {
    PoolEntry& rEntry = m_vctPoolsByTypeId[uTypeId];
    if ((rEntry.m_pPool != nullptr) && (rEntry.m_oOps.m_pfncClear != nullptr))
    {
      rEntry.m_oOps.m_pfncClear(rEntry.m_pPool);
    }
  }

  m_vctFreeSlots.clear();
  const uint32_t uSlotCount = static_cast<uint32_t>(m_vctGenerations.size());
  for (uint32_t uRevOffset = uSlotCount; uRevOffset > 0u; --uRevOffset)
  {
    const uint32_t uSlot = uRevOffset - 1u;
    m_vctAliveFlags[uSlot] = 0u;
    m_vctGenerations[uSlot] = core::containers::NextGeneration(m_vctGenerations[uSlot]);
    m_vctFreeSlots.push_back(uSlot);
  }

  m_uAliveCount = 0u;
}

const ComponentDescriptor* CRegistry::GetComponentDescriptor(
  ComponentTypeId _uTypeId) const noexcept
{
  if (_uTypeId >= m_vctPoolsByTypeId.size())
  {
    return nullptr;
  }

  const PoolEntry& rEntry = m_vctPoolsByTypeId[_uTypeId];
  if ((rEntry.m_pPool == nullptr) || (rEntry.m_uDescriptorIndex >= m_vctDescriptors.size()))
  {
    return nullptr;
  }

  return &m_vctDescriptors[rEntry.m_uDescriptorIndex];
}

const std::vector<ComponentDescriptor>& CRegistry::GetRegisteredComponents() const noexcept
{
  return m_vctDescriptors;
}

bool CRegistry::HasById(Entity _hEntity, ComponentTypeId _uTypeId) const noexcept
{
  if (!IsAlive(_hEntity) || (_uTypeId >= m_vctPoolsByTypeId.size()))
  {
    return false;
  }

  const PoolEntry& rEntry = m_vctPoolsByTypeId[_uTypeId];
  if ((rEntry.m_pPool == nullptr) || (rEntry.m_oOps.m_pfncContainsEntity == nullptr))
  {
    return false;
  }

  return rEntry.m_oOps.m_pfncContainsEntity(rEntry.m_pPool, _hEntity);
}

void* CRegistry::TryGetRawById(Entity _hEntity, ComponentTypeId _uTypeId) noexcept
{
  if (!IsAlive(_hEntity) || (_uTypeId >= m_vctPoolsByTypeId.size()))
  {
    return nullptr;
  }

  const PoolEntry& rEntry = m_vctPoolsByTypeId[_uTypeId];
  if ((rEntry.m_pPool == nullptr) || (rEntry.m_oOps.m_pfncGetRaw == nullptr))
  {
    return nullptr;
  }

  return rEntry.m_oOps.m_pfncGetRaw(rEntry.m_pPool, _hEntity);
}

const void* CRegistry::TryGetRawById(Entity _hEntity, ComponentTypeId _uTypeId) const noexcept
{
  if (!IsAlive(_hEntity) || (_uTypeId >= m_vctPoolsByTypeId.size()))
  {
    return nullptr;
  }

  const PoolEntry& rEntry = m_vctPoolsByTypeId[_uTypeId];
  if ((rEntry.m_pPool == nullptr) || (rEntry.m_oOps.m_pfncGetConstRaw == nullptr))
  {
    return nullptr;
  }

  return rEntry.m_oOps.m_pfncGetConstRaw(rEntry.m_pPool, _hEntity);
}

bool CRegistry::RemoveById(Entity _hEntity, ComponentTypeId _uTypeId) noexcept
{
  if (!IsAlive(_hEntity) || (_uTypeId >= m_vctPoolsByTypeId.size()))
  {
    return false;
  }

  const PoolEntry& rEntry = m_vctPoolsByTypeId[_uTypeId];
  if ((rEntry.m_pPool == nullptr) || (rEntry.m_oOps.m_pfncRemoveEntity == nullptr))
  {
    return false;
  }

  return rEntry.m_oOps.m_pfncRemoveEntity(rEntry.m_pPool, _hEntity);
}

} // namespace ecs
