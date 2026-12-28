#include "ecs/CommandBuffer.h"

#include <cassert>
#include <cstdint>
#include <new>
#include <utility>

namespace ecs
{

namespace
{

constexpr size_t kDefaultArenaBlockBytes = 4096u;

[[nodiscard]] constexpr size_t AlignUp(size_t _uValue, size_t _uAlignment) noexcept
{
  const size_t uMask = _uAlignment - 1u;
  return (_uValue + uMask) & ~uMask;
}

[[nodiscard]] std::byte* AllocateAlignedBlock(size_t _uCapacityBytes, size_t _uAlignment) noexcept
{
  if (_uCapacityBytes == 0u)
  {
    return nullptr;
  }

  void* pRawMemory = ::operator new(_uCapacityBytes, std::align_val_t{ _uAlignment }, std::nothrow);
  assert((pRawMemory != nullptr) && "Aligned arena block allocation failed.");
  assert(((reinterpret_cast<uintptr_t>(pRawMemory) % _uAlignment) == 0u) &&
         "Aligned arena block violated alignment requirement.");

  return static_cast<std::byte*>(pRawMemory);
}

void FreeAlignedBlock(std::byte* _pData, size_t _uAlignment) noexcept
{
  if (_pData != nullptr)
  {
    ::operator delete(_pData, std::align_val_t{ _uAlignment });
  }
}

} // namespace

CCommandBuffer::~CCommandBuffer() noexcept
{
  Clear();
  FreeArenaBlocks();
}

CCommandBuffer::CCommandBuffer(CCommandBuffer&& _oOther) noexcept
  : m_vctArenaBlocks(std::move(_oOther.m_vctArenaBlocks))
  , m_vctCommands(std::move(_oOther.m_vctCommands))
  , m_vctResolvedEntities(std::move(_oOther.m_vctResolvedEntities))
  , m_uCurrentOrderKey(_oOther.m_uCurrentOrderKey)
  , m_uPendingDeferredCount(_oOther.m_uPendingDeferredCount)
  , m_bHasNonZeroOrderKey(_oOther.m_bHasNonZeroOrderKey)
{
  _oOther.m_uCurrentOrderKey = 0ull;
  _oOther.m_uPendingDeferredCount = 0u;
  _oOther.m_bHasNonZeroOrderKey = false;
  _oOther.m_vctArenaBlocks.clear();
  _oOther.m_vctCommands.clear();
  _oOther.m_vctResolvedEntities.clear();
}

CCommandBuffer& CCommandBuffer::operator=(CCommandBuffer&& _oOther) noexcept
{
  if (this != &_oOther)
  {
    Clear();
    FreeArenaBlocks();

    m_vctArenaBlocks = std::move(_oOther.m_vctArenaBlocks);
    m_vctCommands = std::move(_oOther.m_vctCommands);
    m_vctResolvedEntities = std::move(_oOther.m_vctResolvedEntities);
    m_uCurrentOrderKey = _oOther.m_uCurrentOrderKey;
    m_uPendingDeferredCount = _oOther.m_uPendingDeferredCount;
    m_bHasNonZeroOrderKey = _oOther.m_bHasNonZeroOrderKey;

    _oOther.m_uCurrentOrderKey = 0ull;
    _oOther.m_uPendingDeferredCount = 0u;
    _oOther.m_bHasNonZeroOrderKey = false;
    _oOther.m_vctArenaBlocks.clear();
    _oOther.m_vctCommands.clear();
    _oOther.m_vctResolvedEntities.clear();
  }

  return *this;
}

void CCommandBuffer::Reserve(uint32_t _uCommandCapacity, uint32_t _uArenaBytes)
{
  m_vctCommands.reserve(_uCommandCapacity);
  m_vctResolvedEntities.reserve(_uCommandCapacity);

  if (_uArenaBytes == 0u)
  {
    return;
  }

  const size_t uTargetBytes = AlignUp(static_cast<size_t>(_uArenaBytes), kArenaBlockAlignment);
  const size_t uCurrentCapacity = ArenaCapacityBytes();
  if (uCurrentCapacity >= uTargetBytes)
  {
    return;
  }

  if (m_vctCommands.empty())
  {
    std::byte* pNewData = AllocateAlignedBlock(uTargetBytes, kArenaBlockAlignment);
    if (pNewData != nullptr)
    {
      FreeArenaBlocks();
      ArenaBlock oSingleBlock{};
      oSingleBlock.m_pData = pNewData;
      oSingleBlock.m_uCapacity = uTargetBytes;
      oSingleBlock.m_uOffset = 0u;
      m_vctArenaBlocks.push_back(oSingleBlock);
    }
  }
  else
  {
    const size_t uAdditionalBytes = AlignUp(uTargetBytes - uCurrentCapacity, kArenaBlockAlignment);
    std::byte* pExtraData = AllocateAlignedBlock(uAdditionalBytes, kArenaBlockAlignment);
    if (pExtraData != nullptr)
    {
      ArenaBlock oExtraBlock{};
      oExtraBlock.m_pData = pExtraData;
      oExtraBlock.m_uCapacity = uAdditionalBytes;
      oExtraBlock.m_uOffset = 0u;
      m_vctArenaBlocks.push_back(oExtraBlock);
    }
  }
}

DeferredEntity CCommandBuffer::CreateEntity()
{
  if (m_vctCommands.empty() && !m_vctResolvedEntities.empty())
  {
    m_vctResolvedEntities.clear();
  }

  const uint32_t uTempIndex = m_uPendingDeferredCount;
  ++m_uPendingDeferredCount;

  const DeferredEntity hDeferred(uTempIndex);

  CommandRecord oRecord{};
  oRecord.m_uOrderKey = m_uCurrentOrderKey;
  oRecord.m_oTarget.m_eKind = ETargetKind::DeferredEntity;
  oRecord.m_oTarget.m_hDeferredEntity = hDeferred;
  oRecord.m_pPayload = nullptr;
  oRecord.m_pfncDiscard = nullptr;
  if (m_uCurrentOrderKey != 0ull)
  {
    m_bHasNonZeroOrderKey = true;
  }

  oRecord.m_pfncApply = [](
    CRegistry& _rRegistry,
    Entity* _pResolvedEntities,
    uint32_t _uResolvedCount,
    const CommandTarget& _rTarget,
    void* _pPayload)
  {
    (void)_pPayload;
    const uint32_t uIndex = _rTarget.m_hDeferredEntity.TempIndex();
    const Entity hCreated = _rRegistry.CreateEntity();
    if ((_pResolvedEntities != nullptr) && (uIndex < _uResolvedCount))
    {
      _pResolvedEntities[uIndex] = hCreated;
    }
  };

  m_vctCommands.push_back(oRecord);
  return hDeferred;
}

void CCommandBuffer::DestroyEntity(Entity _hEntity)
{
  if (m_vctCommands.empty() && !m_vctResolvedEntities.empty())
  {
    m_vctResolvedEntities.clear();
  }

  CommandRecord oRecord{};
  oRecord.m_uOrderKey = m_uCurrentOrderKey;
  oRecord.m_oTarget.m_eKind = ETargetKind::LiveEntity;
  oRecord.m_oTarget.m_hLiveEntity = _hEntity;
  oRecord.m_pPayload = nullptr;
  oRecord.m_pfncDiscard = nullptr;
  if (m_uCurrentOrderKey != 0ull)
  {
    m_bHasNonZeroOrderKey = true;
  }

  oRecord.m_pfncApply = [](
    CRegistry& _rRegistry,
    Entity* _pResolvedEntities,
    uint32_t _uResolvedCount,
    const CommandTarget& _rTarget,
    void* _pPayload)
  {
    (void)_pPayload;
    const Entity hTarget = ResolveTarget(_rTarget, _pResolvedEntities, _uResolvedCount);
    if (hTarget.IsValid())
    {
      _rRegistry.DestroyEntity(hTarget);
    }
  };

  m_vctCommands.push_back(oRecord);
}

void CCommandBuffer::DestroyEntity(DeferredEntity _hDeferred)
{
  if (m_vctCommands.empty() && !m_vctResolvedEntities.empty())
  {
    m_vctResolvedEntities.clear();
  }

  CommandRecord oRecord{};
  oRecord.m_uOrderKey = m_uCurrentOrderKey;
  oRecord.m_oTarget.m_eKind = ETargetKind::DeferredEntity;
  oRecord.m_oTarget.m_hDeferredEntity = _hDeferred;
  oRecord.m_pPayload = nullptr;
  oRecord.m_pfncDiscard = nullptr;
  if (m_uCurrentOrderKey != 0ull)
  {
    m_bHasNonZeroOrderKey = true;
  }

  oRecord.m_pfncApply = [](
    CRegistry& _rRegistry,
    Entity* _pResolvedEntities,
    uint32_t _uResolvedCount,
    const CommandTarget& _rTarget,
    void* _pPayload)
  {
    (void)_pPayload;
    const Entity hTarget = ResolveTarget(_rTarget, _pResolvedEntities, _uResolvedCount);
    if (hTarget.IsValid())
    {
      _rRegistry.DestroyEntity(hTarget);
    }
  };

  m_vctCommands.push_back(oRecord);
}

void CCommandBuffer::Flush(CRegistry& _rRegistry)
{
  m_vctResolvedEntities.assign(m_uPendingDeferredCount, Entity::Invalid());

  Entity* pResolvedData = m_vctResolvedEntities.data();
  const uint32_t uResolvedCount = static_cast<uint32_t>(m_vctResolvedEntities.size());

  for (CommandRecord& rRecord : m_vctCommands)
  {
    if (rRecord.m_pfncApply != nullptr)
    {
      rRecord.m_pfncApply(
        _rRegistry,
        pResolvedData,
        uResolvedCount,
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

  m_vctCommands.clear();
  m_uPendingDeferredCount = 0u;
  m_uCurrentOrderKey = 0ull;
  m_bHasNonZeroOrderKey = false;
  ResetArenaOffsetsAndCoalesce();
}

void CCommandBuffer::Clear() noexcept
{
  for (CommandRecord& rRecord : m_vctCommands)
  {
    if ((rRecord.m_pfncDiscard != nullptr) && (rRecord.m_pPayload != nullptr))
    {
      rRecord.m_pfncDiscard(rRecord.m_pPayload);
    }
    rRecord.m_pfncApply = nullptr;
    rRecord.m_pfncDiscard = nullptr;
    rRecord.m_pPayload = nullptr;
  }

  m_vctCommands.clear();
  m_vctResolvedEntities.clear();
  m_uPendingDeferredCount = 0u;
  m_uCurrentOrderKey = 0ull;
  m_bHasNonZeroOrderKey = false;
  ResetArenaOffsetsAndCoalesce();
}

void CCommandBuffer::SetOrderKey(uint64_t _uOrderKey) noexcept
{
  m_uCurrentOrderKey = _uOrderKey;
}

uint64_t CCommandBuffer::GetOrderKey() const noexcept
{
  return m_uCurrentOrderKey;
}

Entity CCommandBuffer::GetResolvedEntity(DeferredEntity _hDeferred) const noexcept
{
  if (!_hDeferred.IsValid() || !m_vctCommands.empty())
  {
    return Entity::Invalid();
  }

  const uint32_t uTempIndex = _hDeferred.TempIndex();
  if (uTempIndex >= m_vctResolvedEntities.size())
  {
    return Entity::Invalid();
  }

  return m_vctResolvedEntities[uTempIndex];
}

uint32_t CCommandBuffer::CommandCount() const noexcept
{
  return static_cast<uint32_t>(m_vctCommands.size());
}

uint32_t CCommandBuffer::PendingEntityCount() const noexcept
{
  return m_uPendingDeferredCount;
}

size_t CCommandBuffer::ArenaUsedBytes() const noexcept
{
  size_t uTotalUsed = 0u;
  for (const ArenaBlock& rBlock : m_vctArenaBlocks)
  {
    uTotalUsed += rBlock.m_uOffset;
  }
  return uTotalUsed;
}

size_t CCommandBuffer::ArenaCapacityBytes() const noexcept
{
  size_t uTotalCapacity = 0u;
  for (const ArenaBlock& rBlock : m_vctArenaBlocks)
  {
    uTotalCapacity += rBlock.m_uCapacity;
  }
  return uTotalCapacity;
}

bool CCommandBuffer::IsEmpty() const noexcept
{
  return m_vctCommands.empty();
}

void* CCommandBuffer::AllocatePayload(size_t _uSize, size_t _uAlignment)
{
  const size_t uActualSize = (_uSize == 0u) ? 1u : _uSize;
  const size_t uActualAlignment = (_uAlignment == 0u) ? 1u : _uAlignment;

  assert(((uActualAlignment & (uActualAlignment - 1u)) == 0u) &&
         "Payload alignment must be a power of two.");
  assert((uActualAlignment <= kArenaBlockAlignment) &&
         "Payload alignment exceeds kArenaBlockAlignment.");

  for (ArenaBlock& rBlock : m_vctArenaBlocks)
  {
    const size_t uAlignedOffset = AlignUp(rBlock.m_uOffset, uActualAlignment);
    if ((uAlignedOffset <= rBlock.m_uCapacity) &&
        ((rBlock.m_uCapacity - uAlignedOffset) >= uActualSize))
    {
      void* pResult = rBlock.m_pData + uAlignedOffset;
      rBlock.m_uOffset = uAlignedOffset + uActualSize;
      assert((reinterpret_cast<uintptr_t>(pResult) % uActualAlignment) == 0u);
      return pResult;
    }
  }

  size_t uNextCapacity = kDefaultArenaBlockBytes;
  if (!m_vctArenaBlocks.empty())
  {
    const size_t uDoubledPrevious = m_vctArenaBlocks.back().m_uCapacity * 2u;
    if (uDoubledPrevious > uNextCapacity)
    {
      uNextCapacity = uDoubledPrevious;
    }
  }

  const size_t uMinRequired = AlignUp(uActualSize, kArenaBlockAlignment);
  if (uMinRequired > uNextCapacity)
  {
    uNextCapacity = uMinRequired;
  }
  uNextCapacity = AlignUp(uNextCapacity, kArenaBlockAlignment);

  ArenaBlock oNewBlock{};
  oNewBlock.m_pData = AllocateAlignedBlock(uNextCapacity, kArenaBlockAlignment);
  oNewBlock.m_uCapacity = (oNewBlock.m_pData != nullptr) ? uNextCapacity : 0u;
  oNewBlock.m_uOffset = (oNewBlock.m_pData != nullptr) ? uActualSize : 0u;
  m_vctArenaBlocks.push_back(oNewBlock);

  return oNewBlock.m_pData;
}

void CCommandBuffer::ResetArenaOffsetsAndCoalesce() noexcept
{
  if (m_vctArenaBlocks.empty())
  {
    return;
  }

  if (m_vctArenaBlocks.size() == 1u)
  {
    m_vctArenaBlocks[0].m_uOffset = 0u;
    return;
  }

  const size_t uTotalCapacity = AlignUp(ArenaCapacityBytes(), kArenaBlockAlignment);
  std::byte* pCoalescedData = AllocateAlignedBlock(uTotalCapacity, kArenaBlockAlignment);
  if (pCoalescedData != nullptr)
  {
    FreeArenaBlocks();
    ArenaBlock oCoalescedBlock{};
    oCoalescedBlock.m_pData = pCoalescedData;
    oCoalescedBlock.m_uCapacity = uTotalCapacity;
    oCoalescedBlock.m_uOffset = 0u;
    m_vctArenaBlocks.push_back(oCoalescedBlock);
    return;
  }

  for (ArenaBlock& rBlock : m_vctArenaBlocks)
  {
    rBlock.m_uOffset = 0u;
  }
}

void CCommandBuffer::FreeArenaBlocks() noexcept
{
  for (ArenaBlock& rBlock : m_vctArenaBlocks)
  {
    FreeAlignedBlock(rBlock.m_pData, kArenaBlockAlignment);
    rBlock.m_pData = nullptr;
    rBlock.m_uCapacity = 0u;
    rBlock.m_uOffset = 0u;
  }
  m_vctArenaBlocks.clear();
}

Entity CCommandBuffer::ResolveTarget(
  const CommandTarget& _rTarget,
  const Entity* _pResolvedEntities,
  uint32_t _uResolvedCount) noexcept
{
  if (_rTarget.m_eKind == ETargetKind::LiveEntity)
  {
    return _rTarget.m_hLiveEntity;
  }

  if (_rTarget.m_eKind == ETargetKind::DeferredEntity)
  {
    const uint32_t uTempIndex = _rTarget.m_hDeferredEntity.TempIndex();
    if ((_pResolvedEntities != nullptr) && (uTempIndex < _uResolvedCount))
    {
      return _pResolvedEntities[uTempIndex];
    }
  }

  return Entity::Invalid();
}

} // namespace ecs
