#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <type_traits>

namespace core::containers
{

// Bit layout constants for 32-bit generational handles:
// [31 ........ 20][19 ................. 0]
//   12-bit gen          20-bit index
inline constexpr uint32_t kHandleIndexBits = 20u;
inline constexpr uint32_t kHandleGenerationBits = 12u;
inline constexpr uint32_t kHandleIndexMask = (1u << kHandleIndexBits) - 1u;
inline constexpr uint32_t kHandleGenerationShift = kHandleIndexBits;
inline constexpr uint32_t kHandleGenerationMask = (1u << kHandleGenerationBits) - 1u;

inline constexpr uint32_t kMaxHandleSlots = 1u << kHandleIndexBits;
inline constexpr uint16_t kInvalidHandleGeneration = 0u;
inline constexpr uint16_t kMinValidHandleGeneration = 1u;
inline constexpr uint16_t kMaxHandleGeneration = static_cast<uint16_t>(kHandleGenerationMask);

inline constexpr uint32_t kInvalidPackedHandle = 0u;
inline constexpr uint32_t kInvalidSparseIndex = 0xFFFFFFFFu;

static_assert(kHandleIndexBits + kHandleGenerationBits == 32u,
              "Generational handle bit layout must occupy exactly 32 bits.");
static_assert(kHandleIndexMask == 0x000FFFFFu,
              "Handle index mask must cover the lower 20 bits.");
static_assert(kHandleGenerationMask == 0x00000FFFu,
              "Handle generation mask must cover 12 bits.");

// Low-level packing helpers (implemented by @cpp_dev in Handle.inl).
// Generation 0 is reserved for invalid/null handles; NextGeneration wraps 4095 -> 1.
[[nodiscard]] constexpr uint32_t PackHandle(uint32_t _uIndex, uint32_t _uGeneration) noexcept;
[[nodiscard]] constexpr uint32_t UnpackHandleIndex(uint32_t _uPacked) noexcept;
[[nodiscard]] constexpr uint32_t UnpackHandleGeneration(uint32_t _uPacked) noexcept;
[[nodiscard]] constexpr bool IsPackedHandleValid(uint32_t _uPacked) noexcept;
[[nodiscard]] constexpr uint16_t NextGeneration(uint16_t _uCurrentGeneration) noexcept;

// Untyped 32-bit generational handle for type-erased tables, serialization, and tooling.
struct RawHandle
{
  uint32_t m_uPacked = kInvalidPackedHandle;

  constexpr RawHandle() noexcept = default;
  explicit constexpr RawHandle(uint32_t _uPacked) noexcept;

  [[nodiscard]] static constexpr RawHandle Invalid() noexcept;
  [[nodiscard]] static constexpr RawHandle FromParts(uint32_t _uIndex, uint32_t _uGeneration) noexcept;
  [[nodiscard]] static constexpr RawHandle FromRaw(uint32_t _uPacked) noexcept;

  [[nodiscard]] constexpr uint32_t Index() const noexcept;
  [[nodiscard]] constexpr uint32_t Generation() const noexcept;
  [[nodiscard]] constexpr uint32_t Raw() const noexcept;
  [[nodiscard]] constexpr bool IsValid() const noexcept;

  [[nodiscard]] explicit constexpr operator bool() const noexcept;

  [[nodiscard]] constexpr bool operator==(const RawHandle& _hRhs) const noexcept;
  [[nodiscard]] constexpr bool operator!=(const RawHandle& _hRhs) const noexcept;
  [[nodiscard]] constexpr bool operator<(const RawHandle& _hRhs) const noexcept;
};

static_assert(sizeof(RawHandle) == 4, "RawHandle must be 4 bytes.");
static_assert(alignof(RawHandle) == 4, "RawHandle alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<RawHandle>, "RawHandle must be trivially copyable.");
static_assert(std::is_standard_layout_v<RawHandle>, "RawHandle must have standard layout.");

// Strongly-typed 32-bit generational handle (20-bit slot index + 12-bit generation).
// Default-initialized handles have m_uPacked == 0 (generation 0) and are always invalid.
template <typename TTag>
struct Handle
{
  using TagType = TTag;

  uint32_t m_uPacked = kInvalidPackedHandle;

  constexpr Handle() noexcept = default;
  explicit constexpr Handle(uint32_t _uPacked) noexcept;

  [[nodiscard]] static constexpr Handle Invalid() noexcept;
  [[nodiscard]] static constexpr Handle FromParts(uint32_t _uIndex, uint32_t _uGeneration) noexcept;
  [[nodiscard]] static constexpr Handle FromRaw(uint32_t _uPacked) noexcept;

  [[nodiscard]] constexpr uint32_t Index() const noexcept;
  [[nodiscard]] constexpr uint32_t Generation() const noexcept;
  [[nodiscard]] constexpr uint32_t Raw() const noexcept;
  [[nodiscard]] constexpr RawHandle ToRawHandle() const noexcept;
  [[nodiscard]] constexpr bool IsValid() const noexcept;

  [[nodiscard]] explicit constexpr operator bool() const noexcept;

  [[nodiscard]] constexpr bool operator==(const Handle& _hRhs) const noexcept;
  [[nodiscard]] constexpr bool operator!=(const Handle& _hRhs) const noexcept;
  [[nodiscard]] constexpr bool operator<(const Handle& _hRhs) const noexcept;
};

namespace detail
{

struct HandleLayoutProbeTag;

} // namespace detail

static_assert(sizeof(Handle<detail::HandleLayoutProbeTag>) == 4,
              "Handle<TTag> must be tightly packed into 4 bytes.");
static_assert(alignof(Handle<detail::HandleLayoutProbeTag>) == 4,
              "Handle<TTag> alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<Handle<detail::HandleLayoutProbeTag>>,
              "Handle<TTag> must be trivially copyable.");
static_assert(std::is_standard_layout_v<Handle<detail::HandleLayoutProbeTag>>,
              "Handle<TTag> must have standard layout.");

} // namespace core::containers

namespace std
{

template <>
struct hash<core::containers::RawHandle>
{
  [[nodiscard]] size_t operator()(const core::containers::RawHandle& _hHandle) const noexcept;
};

template <typename TTag>
struct hash<core::containers::Handle<TTag>>
{
  [[nodiscard]] size_t operator()(const core::containers::Handle<TTag>& _hHandle) const noexcept;
};

} // namespace std

#include "core/containers/Handle.inl"
