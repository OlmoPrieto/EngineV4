#include "ecs/Registry.h"

#include "ecs/CommandBuffer.h"

#include <algorithm>
#include <cassert>
#include <utility>

namespace ecs
{

struct alignas(64) CRegistry::SWorkerCommandBufferSlot
{
  CCommandBuffer m_oBuffer;
};

CRegistry::CRegistry() noexcept
{
  static_assert(
      alignof(SWorkerCommandBufferSlot) >= 64u,
      "SWorkerCommandBufferSlot must be cache-line aligned (64 bytes) to prevent false sharing.");
}

CRegistry::~CRegistry() noexcept
{
  ClearCommandBuffers();
  m_apWorkerCommandBuffers.reset();
  m_uWorkerCommandBufferCount = 0u;
  m_vctFlushOrderScratch.clear();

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
  , m_apWorkerCommandBuffers(std::move(_oOther.m_apWorkerCommandBuffers))
  , m_uWorkerCommandBufferCount(_oOther.m_uWorkerCommandBufferCount)
  , m_vctFlushOrderScratch(std::move(_oOther.m_vctFlushOrderScratch))
{
  _oOther.m_uAliveCount = 0u;
  _oOther.m_uWorkerCommandBufferCount = 0u;
  _oOther.m_vctPoolsByTypeId.clear();
  _oOther.m_vctActiveTypeIds.clear();
  _oOther.m_vctDescriptors.clear();
}

CRegistry& CRegistry::operator=(CRegistry&& _oOther) noexcept
{
  if (this != &_oOther)
  {
    ClearCommandBuffers();
    m_apWorkerCommandBuffers.reset();
    m_uWorkerCommandBufferCount = 0u;
    m_vctFlushOrderScratch.clear();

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
    m_apWorkerCommandBuffers = std::move(_oOther.m_apWorkerCommandBuffers);
    m_uWorkerCommandBufferCount = _oOther.m_uWorkerCommandBufferCount;
    m_vctFlushOrderScratch = std::move(_oOther.m_vctFlushOrderScratch);

    _oOther.m_uAliveCount = 0u;
    _oOther.m_uWorkerCommandBufferCount = 0u;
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

void CRegistry::ConfigureCommandBuffers(
    uint32_t _uThreadSlotCount,
    uint32_t _uCommandCapacityPerSlot,
    uint32_t _uArenaBytesPerSlot)
{
  ClearCommandBuffers();

  if (_uThreadSlotCount == 0u)
  {
    m_apWorkerCommandBuffers.reset();
    m_uWorkerCommandBufferCount = 0u;
    return;
  }

  if ((_uThreadSlotCount != m_uWorkerCommandBufferCount) || !m_apWorkerCommandBuffers)
  {
    m_apWorkerCommandBuffers.reset(new SWorkerCommandBufferSlot[_uThreadSlotCount]);
    m_uWorkerCommandBufferCount = _uThreadSlotCount;
  }

  for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
  {
    m_apWorkerCommandBuffers[uSlot].m_oBuffer.Reserve(
        _uCommandCapacityPerSlot,
        _uArenaBytesPerSlot);
  }

  const size_t uTotalCommandCapacity =
      static_cast<size_t>(m_uWorkerCommandBufferCount) *
      static_cast<size_t>(_uCommandCapacityPerSlot);
  if (uTotalCommandCapacity > 0u)
  {
    m_vctFlushOrderScratch.reserve(uTotalCommandCapacity);
  }
}

uint32_t CRegistry::GetCommandBufferCount() const noexcept
{
  return m_uWorkerCommandBufferCount;
}

CCommandBuffer& CRegistry::GetCommandBuffer(uint32_t _uThreadSlot) noexcept
{
  assert((_uThreadSlot < m_uWorkerCommandBufferCount) &&
         "Thread slot out of range in CRegistry::GetCommandBuffer.");
  return m_apWorkerCommandBuffers[_uThreadSlot].m_oBuffer;
}

const CCommandBuffer& CRegistry::GetCommandBuffer(uint32_t _uThreadSlot) const noexcept
{
  assert((_uThreadSlot < m_uWorkerCommandBufferCount) &&
         "Thread slot out of range in CRegistry::GetCommandBuffer.");
  return m_apWorkerCommandBuffers[_uThreadSlot].m_oBuffer;
}

void CRegistry::FlushCommandBuffers()
{
  if ((m_uWorkerCommandBufferCount == 0u) || !m_apWorkerCommandBuffers)
  {
    return;
  }

  uint32_t uTotalCommands = 0u;
  bool bAnyNonZeroOrderKey = false;
  for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
  {
    const CCommandBuffer& rBuf = m_apWorkerCommandBuffers[uSlot].m_oBuffer;
    uTotalCommands += rBuf.CommandCount();
    if (rBuf.m_bHasNonZeroOrderKey)
    {
      bAnyNonZeroOrderKey = true;
    }
  }

  if (uTotalCommands == 0u)
  {
    for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
    {
      CCommandBuffer& rBuf = m_apWorkerCommandBuffers[uSlot].m_oBuffer;
      rBuf.m_vctResolvedEntities.clear();
      rBuf.m_uCurrentOrderKey = 0ull;
      rBuf.m_bHasNonZeroOrderKey = false;
    }
    return;
  }

  // Fast-path: all recorded commands have default order key 0 -> flush in ascending slot order.
  if (!bAnyNonZeroOrderKey)
  {
    for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
    {
      m_apWorkerCommandBuffers[uSlot].m_oBuffer.Flush(*this);
    }
    return;
  }

  // Deterministic key-ordered merge across all worker slots.
  m_vctFlushOrderScratch.clear();
  if (m_vctFlushOrderScratch.capacity() < static_cast<size_t>(uTotalCommands))
  {
    m_vctFlushOrderScratch.reserve(static_cast<size_t>(uTotalCommands));
  }

  for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
  {
    CCommandBuffer& rBuf = m_apWorkerCommandBuffers[uSlot].m_oBuffer;
    rBuf.m_vctResolvedEntities.assign(rBuf.m_uPendingDeferredCount, Entity::Invalid());

    const uint32_t uCmdCount = static_cast<uint32_t>(rBuf.m_vctCommands.size());
    for (uint32_t uCmdIdx = 0u; uCmdIdx < uCmdCount; ++uCmdIdx)
    {
      m_vctFlushOrderScratch.push_back(SFlushCommandRef{
          rBuf.m_vctCommands[uCmdIdx].m_uOrderKey,
          uSlot,
          uCmdIdx});
    }
  }

  std::sort(
      m_vctFlushOrderScratch.begin(),
      m_vctFlushOrderScratch.end(),
      [](const SFlushCommandRef& _rA, const SFlushCommandRef& _rB) noexcept -> bool
      {
        if (_rA.m_uOrderKey != _rB.m_uOrderKey)
        {
          return _rA.m_uOrderKey < _rB.m_uOrderKey;
        }
        if (_rA.m_uSlotIndex != _rB.m_uSlotIndex)
        {
          return _rA.m_uSlotIndex < _rB.m_uSlotIndex;
        }
        return _rA.m_uCommandIndex < _rB.m_uCommandIndex;
      });

  for (const SFlushCommandRef& rRef : m_vctFlushOrderScratch)
  {
    CCommandBuffer& rBuf = m_apWorkerCommandBuffers[rRef.m_uSlotIndex].m_oBuffer;
    CCommandBuffer::CommandRecord& rRecord = rBuf.m_vctCommands[rRef.m_uCommandIndex];

    if (rRecord.m_pfncApply != nullptr)
    {
      rRecord.m_pfncApply(
          *this,
          rBuf.m_vctResolvedEntities.data(),
          static_cast<uint32_t>(rBuf.m_vctResolvedEntities.size()),
          rRecord.m_oTarget,
          rRecord.m_pPayload);
    }
    else if ((rRecord.m_pfncDiscard != nullptr) && (rRecord.m_pPayload != nullptr))
    {
      rRecord.m_pfncDiscard(rRecord.m_pPayload);
    }

    rRecord.m_pfncApply = nullptr;
    rRecord.m_pfncDiscard = nullptr;
    rRecord.m_pPayload = nullptr;
  }

  for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
  {
    CCommandBuffer& rBuf = m_apWorkerCommandBuffers[uSlot].m_oBuffer;
    rBuf.m_vctCommands.clear();
    rBuf.m_uPendingDeferredCount = 0u;
    rBuf.m_uCurrentOrderKey = 0ull;
    rBuf.m_bHasNonZeroOrderKey = false;
    rBuf.ResetArenaOffsetsAndCoalesce();
  }

  m_vctFlushOrderScratch.clear();
}

void CRegistry::ClearCommandBuffers() noexcept
{
  if (m_apWorkerCommandBuffers)
  {
    for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
    {
      m_apWorkerCommandBuffers[uSlot].m_oBuffer.Clear();
    }
  }
  m_vctFlushOrderScratch.clear();
}

uint32_t CRegistry::PendingCommandCount() const noexcept
{
  if (!m_apWorkerCommandBuffers)
  {
    return 0u;
  }

  uint32_t uTotal = 0u;
  for (uint32_t uSlot = 0u; uSlot < m_uWorkerCommandBufferCount; ++uSlot)
  {
    uTotal += m_apWorkerCommandBuffers[uSlot].m_oBuffer.CommandCount();
  }
  return uTotal;
}

} // namespace ecs
