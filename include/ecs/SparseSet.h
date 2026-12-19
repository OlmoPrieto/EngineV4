#pragma once

#include "ecs/Entity.h"

#include <cstdint>
#include <type_traits>
#include <vector>

namespace ecs
{

inline constexpr uint32_t kInvalidDenseIndex = core::containers::kInvalidSparseIndex;

// Contiguous component storage backed by a sparse entity-slot lookup table.
//
// Memory & lookup architecture:
// - m_vctSparse: indexed by Entity::Index(), maps slot -> dense index (or kInvalidDenseIndex).
// - m_vctDenseEntities: packed [0 .. Size() - 1] entity handles owning each dense component.
// - m_vctDenseComponents: packed [0 .. Size() - 1] component payloads aligned in contiguous
//   memory for cache-friendly O(N) iteration and SIMD/GPU uploads.
// - Removal uses O(1) swap-and-pop on both dense arrays and updates the moved entity's sparse slot.
// - Lookups validate full Entity equality (slot index + 12-bit generation) to reject stale handles.
template <typename TComponent>
class CSparseSet
{
public:
  using ComponentValueType = TComponent;

  static_assert(!std::is_reference_v<TComponent>,
                "CSparseSet component type cannot be a reference.");
  static_assert(!std::is_const_v<TComponent> && !std::is_volatile_v<TComponent>,
                "CSparseSet stores unqualified component types.");
  static_assert(!std::is_polymorphic_v<TComponent>,
                "ECS components must be non-polymorphic plain data structs (no virtual functions).");
  static_assert(std::is_nothrow_destructible_v<TComponent>,
                "CSparseSet requires nothrow-destructible TComponent (no exceptions).");
  static_assert(std::is_move_constructible_v<TComponent> && std::is_move_assignable_v<TComponent>,
                "CSparseSet requires move-constructible and move-assignable TComponent for O(1) swap-and-pop.");

  CSparseSet() noexcept = default;
  ~CSparseSet() = default;

  CSparseSet(const CSparseSet&) = delete;
  CSparseSet& operator=(const CSparseSet&) = delete;

  CSparseSet(CSparseSet&& _oOther) noexcept = default;
  CSparseSet& operator=(CSparseSet&& _oOther) noexcept = default;

  // Preallocates sparse lookup capacity up to _uMaxEntityIndex (clamped to kMaxEntities)
  // and dense storage for _uComponentCapacity components to prevent runtime reallocations.
  void Reserve(uint32_t _uMaxEntityIndex, uint32_t _uComponentCapacity);

  // Inserts a new component for _hEntity in O(1), or replaces the existing component
  // in-place in O(1) if _hEntity already owns one in this set.
  template <typename... TArgs>
  TComponent& Emplace(Entity _hEntity, TArgs&&... _oArgs);

  // Removes the component owned by _hEntity in O(1) via swap-and-pop.
  // Returns false if _hEntity is invalid, absent, or has a mismatched generation.
  bool Remove(Entity _hEntity) noexcept;

  // Returns true iff _hEntity is valid and matches both slot index and generation.
  [[nodiscard]] bool Contains(Entity _hEntity) const noexcept;

  // Returns the dense array index for _hEntity, or kInvalidDenseIndex if not contained.
  [[nodiscard]] uint32_t GetDenseIndex(Entity _hEntity) const noexcept;

  [[nodiscard]] TComponent* TryGet(Entity _hEntity) noexcept;
  [[nodiscard]] const TComponent* TryGet(Entity _hEntity) const noexcept;

  // Direct unchecked lookup (caller must guarantee Contains(_hEntity) is true).
  [[nodiscard]] TComponent& Get(Entity _hEntity) noexcept;
  [[nodiscard]] const TComponent& Get(Entity _hEntity) const noexcept;

  // Destroys all stored components and resets sparse slots while retaining allocated capacities.
  void Clear() noexcept;

  [[nodiscard]] uint32_t Size() const noexcept;
  [[nodiscard]] uint32_t Capacity() const noexcept;
  [[nodiscard]] uint32_t SparseCapacity() const noexcept;
  [[nodiscard]] bool IsEmpty() const noexcept;

  [[nodiscard]] const Entity* DenseEntities() const noexcept;
  [[nodiscard]] TComponent* DenseData() noexcept;
  [[nodiscard]] const TComponent* DenseData() const noexcept;

  [[nodiscard]] TComponent* begin() noexcept;
  [[nodiscard]] TComponent* end() noexcept;
  [[nodiscard]] const TComponent* begin() const noexcept;
  [[nodiscard]] const TComponent* end() const noexcept;
  [[nodiscard]] const TComponent* cbegin() const noexcept;
  [[nodiscard]] const TComponent* cend() const noexcept;

private:
  std::vector<uint32_t> m_vctSparse;
  std::vector<Entity> m_vctDenseEntities;
  std::vector<TComponent> m_vctDenseComponents;
};

template <typename TComponent>
using SparseSet = CSparseSet<TComponent>;

// Flat non-virtual function-pointer dispatch table used by CRegistry to manage
// heterogeneous CSparseSet<TComponent> pools without inheritance, vtables, or RTTI.
struct SparseSetOps
{
  void (*m_pfncDestroyPool)(void* _pPool) noexcept = nullptr;
  bool (*m_pfncRemoveEntity)(void* _pPool, Entity _hEntity) noexcept = nullptr;
  bool (*m_pfncContainsEntity)(const void* _pPool, Entity _hEntity) noexcept = nullptr;
  void* (*m_pfncGetRaw)(void* _pPool, Entity _hEntity) noexcept = nullptr;
  const void* (*m_pfncGetConstRaw)(const void* _pPool, Entity _hEntity) noexcept = nullptr;
  void (*m_pfncClear)(void* _pPool) noexcept = nullptr;
  uint32_t (*m_pfncSize)(const void* _pPool) noexcept = nullptr;
  const Entity* (*m_pfncDenseEntities)(const void* _pPool) noexcept = nullptr;
};

static_assert(std::is_trivially_copyable_v<SparseSetOps>,
              "ecs::SparseSetOps must remain a flat trivially copyable function table.");

template <typename TComponent>
[[nodiscard]] SparseSetOps MakeSparseSetOps() noexcept;

} // namespace ecs

#include "ecs/SparseSet.inl"
