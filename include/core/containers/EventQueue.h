#pragma once

#include <cstdint>
#include <type_traits>
#include <vector>

namespace core::containers
{

// Flat contiguous per-frame event queue with explicit capacity retention.
// Events are plain data records processed linearly without virtual dispatch or callbacks.
template <typename TEvent>
class CEventQueue
{
public:
  using EventType = TEvent;

  static_assert(!std::is_reference_v<TEvent>,
                "CEventQueue event type cannot be a reference.");
  static_assert(!std::is_polymorphic_v<TEvent>,
                "CEventQueue events must be non-polymorphic flat structs (no virtual functions).");
  static_assert(std::is_nothrow_destructible_v<TEvent>,
                "CEventQueue requires nothrow-destructible TEvent (no exceptions).");

  CEventQueue() noexcept = default;
  ~CEventQueue() = default;

  CEventQueue(const CEventQueue&) = delete;
  CEventQueue& operator=(const CEventQueue&) = delete;

  CEventQueue(CEventQueue&& _oOther) noexcept = default;
  CEventQueue& operator=(CEventQueue&& _oOther) noexcept = default;

  // Preallocates contiguous storage for _uCapacity events.
  void Reserve(uint32_t _uCapacity);

  void Push(const TEvent& _oEvent);
  void Push(TEvent&& _oEvent);

  template <typename... TArgs>
  TEvent& Emplace(TArgs&&... _oArgs);

  // Clears all queued events for the current frame while preserving allocated capacity
  // so subsequent frames incur zero heap allocations.
  void Clear() noexcept;

  [[nodiscard]] uint32_t Size() const noexcept;
  [[nodiscard]] uint32_t Capacity() const noexcept;
  [[nodiscard]] bool IsEmpty() const noexcept;

  [[nodiscard]] TEvent* Data() noexcept;
  [[nodiscard]] const TEvent* Data() const noexcept;

  [[nodiscard]] TEvent& operator[](uint32_t _uIndex) noexcept;
  [[nodiscard]] const TEvent& operator[](uint32_t _uIndex) const noexcept;

  [[nodiscard]] TEvent* begin() noexcept;
  [[nodiscard]] TEvent* end() noexcept;
  [[nodiscard]] const TEvent* begin() const noexcept;
  [[nodiscard]] const TEvent* end() const noexcept;
  [[nodiscard]] const TEvent* cbegin() const noexcept;
  [[nodiscard]] const TEvent* cend() const noexcept;

private:
  std::vector<TEvent> m_vctEvents;
};

template <typename TEvent>
using EventQueue = CEventQueue<TEvent>;

} // namespace core::containers

#include "core/containers/EventQueue.inl"
