#pragma once

#include "ecs/Entity.h"
#include "ecs/SparseSet.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <tuple>
#include <type_traits>

namespace ecs
{

namespace detail
{

template <typename TComponent>
using ViewPoolPtr = std::conditional_t<
    std::is_const_v<TComponent>,
    const CSparseSet<std::remove_const_t<TComponent>>*,
    CSparseSet<std::remove_const_t<TComponent>>*>;

} // namespace detail

// Lightweight non-owning multi-component view over one or more CSparseSet pools.
//
// Traversal architecture:
// - Automatically selects the smallest sparse set as the lead iteration pool to minimize
//   candidate checks across large entity populations.
// - Safe when one or more component pools have not been registered yet (nullptr pool -> empty view).
// - Supports both mutable (T) and read-only (const T) component access.
// - Structural changes (adding/removing viewed components or destroying entities) during
//   traversal must be deferred through CCommandBuffer to keep dense arrays stable.
template <typename... TComponents>
class CView
{
public:
  static_assert(sizeof...(TComponents) >= 1,
                "CView requires at least one component type.");
  static_assert((!std::is_reference_v<TComponents> && ...),
                "CView component types must not be references (pass T or const T).");
  static_assert((!std::is_volatile_v<TComponents> && ...),
                "CView component types must not be volatile-qualified.");

  using PoolTuple = std::tuple<detail::ViewPoolPtr<TComponents>...>;
  using ValueTuple = std::tuple<Entity, TComponents&...>;

  // Forward iterator compatible with C++20 range-for structured bindings:
  //   for (auto [hEntity, rCompA, rCompB] : registry.View<CompA, CompB>())
  class CIterator
  {
  public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = ValueTuple;
    using difference_type = std::ptrdiff_t;

    CIterator() noexcept = default;
    CIterator(const CView* _pView, uint32_t _uLeadDenseIndex) noexcept;

    [[nodiscard]] value_type operator*() const noexcept;

    CIterator& operator++() noexcept;
    CIterator operator++(int) noexcept;

    [[nodiscard]] bool operator==(const CIterator& _oRhs) const noexcept;
    [[nodiscard]] bool operator!=(const CIterator& _oRhs) const noexcept;

  private:
    void AdvanceToValid() noexcept;

    const CView* m_pView = nullptr;
    uint32_t m_uLeadDenseIndex = 0u;
  };

  CView() noexcept = default;
  explicit CView(detail::ViewPoolPtr<TComponents>... _pPools) noexcept;

  [[nodiscard]] CIterator begin() const noexcept;
  [[nodiscard]] CIterator end() const noexcept;

  // High-throughput callback iteration invoking _fnCallback(Entity, TComponents&...)
  // directly over the smallest lead pool without iterator object overhead.
  template <typename TFunc>
  void Each(TFunc&& _fnCallback) const;

  // Upper bound on matching entities (size of the smallest participating component pool,
  // or 0 if any required component pool is null or empty).
  [[nodiscard]] uint32_t SizeHint() const noexcept;
  [[nodiscard]] bool IsEmptyHint() const noexcept;

private:
  [[nodiscard]] bool MatchesAllOtherPools(Entity _hEntity) const noexcept;
  [[nodiscard]] ValueTuple DereferenceAtLeadIndex(uint32_t _uLeadDenseIndex) const noexcept;

  PoolTuple m_tplPools{};
  const Entity* m_pLeadEntities = nullptr;
  uint32_t m_uLeadCount = 0u;
  uint32_t m_uLeadPoolIndex = 0u;
};

template <typename... TComponents>
using View = CView<TComponents...>;

} // namespace ecs

#include "ecs/View.inl"
