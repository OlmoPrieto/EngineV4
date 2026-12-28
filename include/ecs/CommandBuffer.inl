#pragma once

#include <cassert>
#include <cstdint>
#include <new>
#include <utility>

namespace ecs
{

template <typename TComponent, typename... TArgs>
void CCommandBuffer::Emplace(Entity _hEntity, TArgs&&... _oArgs)
{
  static_assert(!std::is_reference_v<TComponent>,
                "CCommandBuffer::Emplace component type cannot be a reference.");
  static_assert(!std::is_const_v<TComponent> && !std::is_volatile_v<TComponent>,
                "CCommandBuffer::Emplace requires an unqualified component type.");
  static_assert(!std::is_polymorphic_v<TComponent>,
                "ECS components must be non-polymorphic plain data structs (no virtual functions).");
  static_assert(std::is_nothrow_destructible_v<TComponent>,
                "CCommandBuffer::Emplace requires nothrow-destructible TComponent.");
  static_assert(std::is_move_constructible_v<TComponent> && std::is_move_assignable_v<TComponent>,
                "CCommandBuffer::Emplace requires move-constructible and move-assignable TComponent.");
  static_assert(alignof(TComponent) <= kArenaBlockAlignment,
                "Component alignment exceeds CCommandBuffer::kArenaBlockAlignment (64 bytes).");

  if (m_vctCommands.empty() && !m_vctResolvedEntities.empty())
  {
    m_vctResolvedEntities.clear();
  }

  void* pRawMemory = AllocatePayload(sizeof(TComponent), alignof(TComponent));
  assert((pRawMemory != nullptr) && "Arena payload allocation returned nullptr.");
  assert(((reinterpret_cast<uintptr_t>(pRawMemory) % alignof(TComponent)) == 0u) &&
         "Arena payload pointer violates TComponent alignment.");

  TComponent* pConstructed = nullptr;
  if constexpr (std::is_constructible_v<TComponent, TArgs...>)
  {
    pConstructed = new (pRawMemory) TComponent(std::forward<TArgs>(_oArgs)...);
  }
  else
  {
    pConstructed = new (pRawMemory) TComponent{ std::forward<TArgs>(_oArgs)... };
  }

  CommandRecord oRecord{};
  oRecord.m_uOrderKey = m_uCurrentOrderKey;
  oRecord.m_oTarget.m_eKind = ETargetKind::LiveEntity;
  oRecord.m_oTarget.m_hLiveEntity = _hEntity;
  oRecord.m_pPayload = pConstructed;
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
    TComponent* pTypedPayload = static_cast<TComponent*>(_pPayload);
    const Entity hTarget = ResolveTarget(_rTarget, _pResolvedEntities, _uResolvedCount);
    if (_rRegistry.IsAlive(hTarget))
    {
      _rRegistry.Emplace<TComponent>(hTarget, std::move(*pTypedPayload));
    }
    pTypedPayload->~TComponent();
  };

  oRecord.m_pfncDiscard = [](void* _pPayload) noexcept
  {
    static_cast<TComponent*>(_pPayload)->~TComponent();
  };

  m_vctCommands.push_back(oRecord);
}

template <typename TComponent, typename... TArgs>
void CCommandBuffer::Emplace(DeferredEntity _hDeferred, TArgs&&... _oArgs)
{
  static_assert(!std::is_reference_v<TComponent>,
                "CCommandBuffer::Emplace component type cannot be a reference.");
  static_assert(!std::is_const_v<TComponent> && !std::is_volatile_v<TComponent>,
                "CCommandBuffer::Emplace requires an unqualified component type.");
  static_assert(!std::is_polymorphic_v<TComponent>,
                "ECS components must be non-polymorphic plain data structs (no virtual functions).");
  static_assert(std::is_nothrow_destructible_v<TComponent>,
                "CCommandBuffer::Emplace requires nothrow-destructible TComponent.");
  static_assert(std::is_move_constructible_v<TComponent> && std::is_move_assignable_v<TComponent>,
                "CCommandBuffer::Emplace requires move-constructible and move-assignable TComponent.");
  static_assert(alignof(TComponent) <= kArenaBlockAlignment,
                "Component alignment exceeds CCommandBuffer::kArenaBlockAlignment (64 bytes).");

  if (m_vctCommands.empty() && !m_vctResolvedEntities.empty())
  {
    m_vctResolvedEntities.clear();
  }

  void* pRawMemory = AllocatePayload(sizeof(TComponent), alignof(TComponent));
  assert((pRawMemory != nullptr) && "Arena payload allocation returned nullptr.");
  assert(((reinterpret_cast<uintptr_t>(pRawMemory) % alignof(TComponent)) == 0u) &&
         "Arena payload pointer violates TComponent alignment.");

  TComponent* pConstructed = nullptr;
  if constexpr (std::is_constructible_v<TComponent, TArgs...>)
  {
    pConstructed = new (pRawMemory) TComponent(std::forward<TArgs>(_oArgs)...);
  }
  else
  {
    pConstructed = new (pRawMemory) TComponent{ std::forward<TArgs>(_oArgs)... };
  }

  CommandRecord oRecord{};
  oRecord.m_uOrderKey = m_uCurrentOrderKey;
  oRecord.m_oTarget.m_eKind = ETargetKind::DeferredEntity;
  oRecord.m_oTarget.m_hDeferredEntity = _hDeferred;
  oRecord.m_pPayload = pConstructed;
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
    TComponent* pTypedPayload = static_cast<TComponent*>(_pPayload);
    const Entity hTarget = ResolveTarget(_rTarget, _pResolvedEntities, _uResolvedCount);
    if (_rRegistry.IsAlive(hTarget))
    {
      _rRegistry.Emplace<TComponent>(hTarget, std::move(*pTypedPayload));
    }
    pTypedPayload->~TComponent();
  };

  oRecord.m_pfncDiscard = [](void* _pPayload) noexcept
  {
    static_cast<TComponent*>(_pPayload)->~TComponent();
  };

  m_vctCommands.push_back(oRecord);
}

template <typename TComponent>
void CCommandBuffer::Remove(Entity _hEntity)
{
  static_assert(!std::is_reference_v<TComponent>,
                "CCommandBuffer::Remove component type cannot be a reference.");
  static_assert(!std::is_const_v<TComponent> && !std::is_volatile_v<TComponent>,
                "CCommandBuffer::Remove requires an unqualified component type.");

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
    if (_rRegistry.IsAlive(hTarget))
    {
      _rRegistry.Remove<TComponent>(hTarget);
    }
  };

  m_vctCommands.push_back(oRecord);
}

template <typename TComponent>
void CCommandBuffer::Remove(DeferredEntity _hDeferred)
{
  static_assert(!std::is_reference_v<TComponent>,
                "CCommandBuffer::Remove component type cannot be a reference.");
  static_assert(!std::is_const_v<TComponent> && !std::is_volatile_v<TComponent>,
                "CCommandBuffer::Remove requires an unqualified component type.");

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
    if (_rRegistry.IsAlive(hTarget))
    {
      _rRegistry.Remove<TComponent>(hTarget);
    }
  };

  m_vctCommands.push_back(oRecord);
}

} // namespace ecs
