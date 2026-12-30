#pragma once

#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

namespace psy
{

// Compact 32-bit FNV-1a parameter identifier for runtime blackboard lookups (zero std::string / zero heap).
using ParamId = uint32_t;

inline constexpr ParamId kInvalidParamId = 0u;
inline constexpr uint32_t kMaxBlackboardEntries = 64u;

// Compile-time / cold-path deterministic FNV-1a 32-bit hash for blackboard parameter names.
// Returns kInvalidParamId (0) only when _svName is empty; remaps a raw 0 hash to 1.
[[nodiscard]] constexpr ParamId HashParamName(std::string_view _svName) noexcept
{
  if (_svName.empty())
  {
    return kInvalidParamId;
  }

  uint32_t uHash = 2166136261u;
  for (char cCh : _svName)
  {
    uHash ^= static_cast<uint32_t>(static_cast<unsigned char>(cCh));
    uHash *= 16777619u;
  }

  return (uHash == kInvalidParamId) ? 1u : uHash;
}

// Supported value types stored inside a CVfxBlackboard slot.
enum class EBlackboardValueType : uint8_t
{
  Float = 0u,
  Vec2 = 1u,
  Vec3 = 2u,
  Vec4 = 3u,
  UInt32 = 4u
};

// Fixed 32-byte SIMD-aligned blackboard entry (zero heap allocations, trivially copyable).
struct alignas(16) SBlackboardEntry
{
  uint32_t m_auBits[4]{0u, 0u, 0u, 0u};
  ParamId m_uId = kInvalidParamId;
  EBlackboardValueType m_eType = EBlackboardValueType::Float;
  uint8_t m_auPad[11]{};
};

static_assert(sizeof(SBlackboardEntry) == 32u, "SBlackboardEntry must be 32 bytes.");
static_assert(alignof(SBlackboardEntry) == 16u, "SBlackboardEntry must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SBlackboardEntry>, "SBlackboardEntry must be trivially copyable.");
static_assert(std::is_standard_layout_v<SBlackboardEntry>, "SBlackboardEntry must have standard layout.");

// Contiguous preallocated gameplay parameter blackboard without std::string or runtime heap allocations.
//
// Architectural & concurrency invariants:
// - Stores up to kMaxBlackboardEntries entries inline in dense order [0 .. m_uCount - 1].
// - Supports optional read-only parent chaining (m_pParent, e.g. per-instance overrides falling back
//   to a global world blackboard exposed by IDataProvider) without copying entries.
// - Read queries (Has, TryGet*, Get*) are const noexcept and safe for concurrent worker reads across
//   CJobSystem as long as mutations happen at the single-threaded frame sync point before Tick.
class alignas(16) CVfxBlackboard
{
public:
  static constexpr uint32_t kCapacity = kMaxBlackboardEntries;

  CVfxBlackboard() noexcept = default;
  explicit CVfxBlackboard(const CVfxBlackboard* _pParent) noexcept
    : m_pParent(_pParent)
  {
  }

  void SetParent(const CVfxBlackboard* _pParent) noexcept
  {
    m_pParent = _pParent;
  }

  [[nodiscard]] const CVfxBlackboard* GetParent() const noexcept
  {
    return m_pParent;
  }

  // Clears all local entries in O(1) without touching parent blackboard or allocating memory.
  void Clear() noexcept
  {
    m_uCount = 0u;
  }

  [[nodiscard]] uint32_t Size() const noexcept
  {
    return m_uCount;
  }

  [[nodiscard]] constexpr uint32_t Capacity() const noexcept
  {
    return kCapacity;
  }

  [[nodiscard]] bool IsEmpty() const noexcept
  {
    return m_uCount == 0u;
  }

  // Typed setters (overwrite existing entry with _uId or append if m_uCount < kCapacity).
  // Return false if _uId == kInvalidParamId or local capacity is full.
  bool SetFloat(ParamId _uId, float _fValue) noexcept;
  bool SetVec2(ParamId _uId, const core::math::Vec2& _rv2Value) noexcept;
  bool SetVec3(ParamId _uId, const core::math::Vec3& _rv3Value) noexcept;
  bool SetVec4(ParamId _uId, const core::math::Vec4& _rv4Value) noexcept;
  bool SetUInt(ParamId _uId, uint32_t _uValue) noexcept;

  // Removes a local entry by swap-and-pop in O(N_entries). Returns false if not present locally.
  bool Remove(ParamId _uId) noexcept;

  // Queries presence locally (or in m_pParent chain when _bSearchParent == true).
  [[nodiscard]] bool Has(ParamId _uId, bool _bSearchParent = true) const noexcept;
  [[nodiscard]] const SBlackboardEntry* FindEntry(ParamId _uId, bool _bSearchParent = true) const noexcept;

  // Strict type-checked readers (search local entries first, then m_pParent chain).
  // Return false and leave output unchanged if _uId is missing or stored with a different EBlackboardValueType.
  [[nodiscard]] bool TryGetFloat(ParamId _uId, float& _rfOutValue) const noexcept;
  [[nodiscard]] bool TryGetVec2(ParamId _uId, core::math::Vec2& _rv2OutValue) const noexcept;
  [[nodiscard]] bool TryGetVec3(ParamId _uId, core::math::Vec3& _rv3OutValue) const noexcept;
  [[nodiscard]] bool TryGetVec4(ParamId _uId, core::math::Vec4& _rv4OutValue) const noexcept;
  [[nodiscard]] bool TryGetUInt(ParamId _uId, uint32_t& _ruOutValue) const noexcept;

  // Fallback convenience readers.
  [[nodiscard]] float GetFloat(ParamId _uId, float _fFallback = 0.0f) const noexcept;
  [[nodiscard]] core::math::Vec2 GetVec2(
      ParamId _uId,
      const core::math::Vec2& _rv2Fallback = core::math::Vec2::Zero()) const noexcept;
  [[nodiscard]] core::math::Vec3 GetVec3(
      ParamId _uId,
      const core::math::Vec3& _rv3Fallback = core::math::Vec3::Zero()) const noexcept;
  [[nodiscard]] core::math::Vec4 GetVec4(
      ParamId _uId,
      const core::math::Vec4& _rv4Fallback = core::math::Vec4::Zero()) const noexcept;
  [[nodiscard]] uint32_t GetUInt(ParamId _uId, uint32_t _uFallback = 0u) const noexcept;

  [[nodiscard]] const SBlackboardEntry* Entries() const noexcept
  {
    return m_aoEntries;
  }

private:
  [[nodiscard]] int32_t FindLocalIndex(ParamId _uId) const noexcept;
  [[nodiscard]] SBlackboardEntry* AcquireSlot(ParamId _uId, EBlackboardValueType _eType) noexcept;

  SBlackboardEntry m_aoEntries[kCapacity]{};
  const CVfxBlackboard* m_pParent = nullptr;
  uint32_t m_uCount = 0u;
};

using VfxBlackboard = CVfxBlackboard;

} // namespace psy
