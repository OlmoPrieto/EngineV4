#pragma once

#include "core/containers/Handle.h"

#include <cstdint>
#include <type_traits>
#include <vector>

namespace core::containers
{

// Contiguous dense resource pool indexed by 32-bit generational handles.
//
// Memory & lookup architecture:
// - Dense storage (m_vctDenseValues + m_vctDenseHandles): tightly packed [0 .. Size() - 1]
//   for cache-friendly O(N) DOD iteration and O(1) swap-and-pop removal.
// - Sparse table (m_vctSparseToDense + m_vctGenerations + m_vctFreeSlots): O(1) resolution
//   from Handle::Index() to dense index and deterministic use-after-free detection.
// - Destroying an element or calling Clear() immediately advances the slot generation via
//   NextGeneration() (4095 -> 1, skipping 0) and marks m_vctSparseToDense[slot] as
//   kInvalidSparseIndex so all stale handles become invalid immediately.
template <typename TValue, typename TTag = TValue>
class CResourcePool
{
public:
  using ValueType = TValue;
  using TagType = TTag;
  using HandleType = Handle<TTag>;

  static constexpr uint32_t kMaxSlots = kMaxHandleSlots;

  static_assert(!std::is_reference_v<TValue>,
                "CResourcePool value type cannot be a reference.");
  static_assert(std::is_nothrow_destructible_v<TValue>,
                "CResourcePool requires nothrow-destructible TValue (no exceptions).");
  static_assert(std::is_move_constructible_v<TValue> && std::is_move_assignable_v<TValue>,
                "CResourcePool requires move-constructible and move-assignable TValue for O(1) swap-and-pop.");

  CResourcePool() noexcept = default;
  ~CResourcePool() = default;

  CResourcePool(const CResourcePool&) = delete;
  CResourcePool& operator=(const CResourcePool&) = delete;

  CResourcePool(CResourcePool&& _oOther) noexcept = default;
  CResourcePool& operator=(CResourcePool&& _oOther) noexcept = default;

  // Preallocates dense, sparse, generation, and free-list storage (clamped to kMaxSlots)
  // to avoid dynamic reallocations inside hot simulation or render loops.
  void Reserve(uint32_t _uCapacity);

  // Inserts a new resource, recycling a free slot in O(1) when available.
  // Returns HandleType::Invalid() if kMaxSlots (1,048,576) would be exceeded.
  [[nodiscard]] HandleType Create(const TValue& _oValue);
  [[nodiscard]] HandleType Create(TValue&& _oValue);

  template <typename... TArgs>
  [[nodiscard]] HandleType Emplace(TArgs&&... _oArgs);

  // Destroys the resource referenced by _hHandle in O(1) via swap-and-pop and increments
  // the slot generation. Returns false if _hHandle is invalid, free, or stale.
  bool Destroy(HandleType _hHandle) noexcept;

  // Destroys all live resources, increments generations of all previously occupied slots
  // so existing handles become stale, and retains reserved vector capacities.
  void Clear() noexcept;

  [[nodiscard]] bool IsValid(HandleType _hHandle) const noexcept;

  [[nodiscard]] TValue* TryGet(HandleType _hHandle) noexcept;
  [[nodiscard]] const TValue* TryGet(HandleType _hHandle) const noexcept;

  [[nodiscard]] uint32_t Size() const noexcept;
  [[nodiscard]] uint32_t Capacity() const noexcept;
  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] uint32_t FreeSlotCount() const noexcept;

  // Direct access to contiguous dense arrays for linear DOD systems.
  // Note: dense indices may change when Destroy() performs swap-and-pop.
  [[nodiscard]] TValue* DenseData() noexcept;
  [[nodiscard]] const TValue* DenseData() const noexcept;
  [[nodiscard]] const HandleType* DenseHandles() const noexcept;

  [[nodiscard]] TValue* begin() noexcept;
  [[nodiscard]] TValue* end() noexcept;
  [[nodiscard]] const TValue* begin() const noexcept;
  [[nodiscard]] const TValue* end() const noexcept;
  [[nodiscard]] const TValue* cbegin() const noexcept;
  [[nodiscard]] const TValue* cend() const noexcept;

private:
  std::vector<TValue> m_vctDenseValues;
  std::vector<HandleType> m_vctDenseHandles;
  std::vector<uint32_t> m_vctSparseToDense;
  std::vector<uint16_t> m_vctGenerations;
  std::vector<uint32_t> m_vctFreeSlots;
};

template <typename TValue, typename TTag = TValue>
using ResourcePool = CResourcePool<TValue, TTag>;

} // namespace core::containers

#include "core/containers/ResourcePool.inl"
