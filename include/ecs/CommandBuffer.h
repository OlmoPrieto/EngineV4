#pragma once

#include "ecs/Entity.h"
#include "ecs/Registry.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace ecs
{

// Deterministic FIFO deferred structural command buffer for ECS phase boundaries.
//
// Memory & execution architecture:
// - Component payloads are placement-constructed into 64-byte-aligned non-relocating
//   linear arena blocks (supporting alignas(16) SIMD/GPU types such as Mat4, Quat, Vec4,
//   and Frustum without heap allocations per command once Reserve() is called).
// - Commands are stored in a flat contiguous vector using non-virtual function pointers
//   (m_pfncApply / m_pfncDiscard), completely avoiding virtual dispatch and RTTI.
// - Entities queued via CreateEntity() return a temporary DeferredEntity handle that can
//   immediately receive deferred Emplace(), Remove(), or DestroyEntity() commands within
//   the same batch and resolves deterministically during Flush().
class CCommandBuffer
{
public:
  static constexpr size_t kArenaBlockAlignment = 64u;

  CCommandBuffer() noexcept = default;
  ~CCommandBuffer() noexcept;

  CCommandBuffer(const CCommandBuffer&) = delete;
  CCommandBuffer& operator=(const CCommandBuffer&) = delete;

  CCommandBuffer(CCommandBuffer&& _oOther) noexcept;
  CCommandBuffer& operator=(CCommandBuffer&& _oOther) noexcept;

  // Preallocates storage for _uCommandCapacity commands and _uArenaBytes of aligned
  // component payload memory so recording incurs zero heap allocations in steady state.
  void Reserve(uint32_t _uCommandCapacity, uint32_t _uArenaBytes);

  // Queues creation of a new entity and returns a temporary DeferredEntity handle usable
  // in subsequent Emplace / Remove / DestroyEntity calls before Flush().
  [[nodiscard]] DeferredEntity CreateEntity();

  // Queues destruction of an existing live Entity or a pending DeferredEntity.
  void DestroyEntity(Entity _hEntity);
  void DestroyEntity(DeferredEntity _hDeferred);

  // Queues construction or replacement of TComponent on a live Entity or pending DeferredEntity.
  // TComponent payload is constructed in-place inside the aligned linear byte arena.
  template <typename TComponent, typename... TArgs>
  void Emplace(Entity _hEntity, TArgs&&... _oArgs);

  template <typename TComponent, typename... TArgs>
  void Emplace(DeferredEntity _hDeferred, TArgs&&... _oArgs);

  // Queues removal of TComponent from a live Entity or pending DeferredEntity.
  template <typename TComponent>
  void Remove(Entity _hEntity);

  template <typename TComponent>
  void Remove(DeferredEntity _hDeferred);

  // Executes all queued commands in strict FIFO order against _rRegistry, resolves all
  // DeferredEntity handles, destroys arena payloads, and resets the command buffer
  // while preserving all reserved command and arena capacities.
  void Flush(CRegistry& _rRegistry);

  // Discards all pending commands without applying them, invokes destructors on any
  // queued component payloads, and preserves reserved capacities.
  void Clear() noexcept;

  // Queries the live Entity created for _hDeferred during the most recent Flush().
  // Returns Entity::Invalid() if _hDeferred is invalid, before Flush(), or after Clear().
  [[nodiscard]] Entity GetResolvedEntity(DeferredEntity _hDeferred) const noexcept;

  // Sets the deterministic ordering key stamped onto all subsequently recorded commands
  // until changed or reset on Flush()/Clear(). Used by CRegistry::FlushCommandBuffers()
  // to merge commands recorded across worker threads in schedule-independent order
  // (e.g. setting the ParallelFor item index or Entity::Raw() before recording).
  // Default key is 0 (flushes worker buffers in ascending thread-slot order, FIFO).
  void SetOrderKey(uint64_t _uOrderKey) noexcept;
  [[nodiscard]] uint64_t GetOrderKey() const noexcept;

  [[nodiscard]] uint32_t CommandCount() const noexcept;
  [[nodiscard]] uint32_t PendingEntityCount() const noexcept;
  [[nodiscard]] size_t ArenaUsedBytes() const noexcept;
  [[nodiscard]] size_t ArenaCapacityBytes() const noexcept;
  [[nodiscard]] bool IsEmpty() const noexcept;

private:
  friend class CRegistry;

  enum class ETargetKind : uint8_t
  {
    None = 0,
    LiveEntity,
    DeferredEntity
  };

  struct CommandTarget
  {
    ETargetKind m_eKind = ETargetKind::None;
    Entity m_hLiveEntity = Entity::Invalid();
    DeferredEntity m_hDeferredEntity = DeferredEntity::Invalid();
  };

  struct CommandRecord
  {
    void (*m_pfncApply)(
        CRegistry& _rRegistry,
        Entity* _pResolvedEntities,
        uint32_t _uResolvedCount,
        const CommandTarget& _rTarget,
        void* _pPayload) = nullptr;
    void (*m_pfncDiscard)(void* _pPayload) noexcept = nullptr;
    uint64_t m_uOrderKey = 0ull;
    CommandTarget m_oTarget{};
    void* m_pPayload = nullptr;
  };

  struct ArenaBlock
  {
    std::byte* m_pData = nullptr;
    size_t m_uCapacity = 0u;
    size_t m_uOffset = 0u;
  };

  [[nodiscard]] void* AllocatePayload(size_t _uSize, size_t _uAlignment);
  void ResetArenaOffsetsAndCoalesce() noexcept;
  void FreeArenaBlocks() noexcept;

  [[nodiscard]] static Entity ResolveTarget(
      const CommandTarget& _rTarget,
      const Entity* _pResolvedEntities,
      uint32_t _uResolvedCount) noexcept;

  std::vector<ArenaBlock> m_vctArenaBlocks;
  std::vector<CommandRecord> m_vctCommands;
  std::vector<Entity> m_vctResolvedEntities;
  uint64_t m_uCurrentOrderKey = 0ull;
  uint32_t m_uPendingDeferredCount = 0u;
  bool m_bHasNonZeroOrderKey = false;
};

using CommandBuffer = CCommandBuffer;

} // namespace ecs

#include "ecs/CommandBuffer.inl"
