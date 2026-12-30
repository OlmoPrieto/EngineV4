#pragma once

#include "psy/PsyTypes.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <type_traits>

#if defined(__has_include)
#if __has_include(<bit>)
#include <bit>
#endif
#endif

namespace psy
{

namespace detail
{

template <typename TDst, typename TSrc>
[[nodiscard]] constexpr TDst BitCast(const TSrc& _roSrc) noexcept
{
  static_assert(sizeof(TDst) == sizeof(TSrc), "BitCast requires equal sizes.");
  static_assert(std::is_trivially_copyable_v<TDst> && std::is_trivially_copyable_v<TSrc>,
                "BitCast requires trivially copyable types.");
#if defined(__cpp_lib_bit_cast) && __cpp_lib_bit_cast >= 201806L
  return std::bit_cast<TDst>(_roSrc);
#elif defined(__has_builtin)
#if __has_builtin(__builtin_bit_cast)
  return __builtin_bit_cast(TDst, _roSrc);
#else
  TDst oDst{};
  std::memcpy(&oDst, &_roSrc, sizeof(TDst));
  return oDst;
#endif
#else
  TDst oDst{};
  std::memcpy(&oDst, &_roSrc, sizeof(TDst));
  return oDst;
#endif
}

} // namespace detail

// Type-erased 32-bit default value stored per scalar channel descriptor.
struct SChannelDefaultValue
{
  uint32_t m_uBits = 0u;

  [[nodiscard]] static constexpr SChannelDefaultValue FromFloat(float _fValue) noexcept
  {
    return SChannelDefaultValue{detail::BitCast<uint32_t>(_fValue)};
  }

  [[nodiscard]] static constexpr SChannelDefaultValue FromUInt(uint32_t _uValue) noexcept
  {
    return SChannelDefaultValue{_uValue};
  }

  [[nodiscard]] static constexpr SChannelDefaultValue FromInt(int32_t _iValue) noexcept
  {
    return SChannelDefaultValue{detail::BitCast<uint32_t>(_iValue)};
  }

  [[nodiscard]] constexpr float AsFloat() const noexcept
  {
    return detail::BitCast<float>(m_uBits);
  }

  [[nodiscard]] constexpr uint32_t AsUInt() const noexcept
  {
    return m_uBits;
  }

  [[nodiscard]] constexpr int32_t AsInt() const noexcept
  {
    return detail::BitCast<int32_t>(m_uBits);
  }
};

static_assert(sizeof(SChannelDefaultValue) == 4u, "SChannelDefaultValue must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<SChannelDefaultValue>, "SChannelDefaultValue must be trivially copyable.");

// Exact 64-byte (1 cache line) scalar channel descriptor with inline canonical name (zero heap strings).
struct alignas(16) SChannelDescriptor
{
  uint64_t m_uNameHash = 0ULL;
  uint32_t m_uDefaultBits = 0u;
  ChannelId m_uId = kInvalidChannelId;
  EAttributeNamespace m_eNamespace = EAttributeNamespace::Particle;
  EChannelScalarType m_eScalarType = EChannelScalarType::Float32;
  char m_acName[kMaxChannelNameCapacity]{};
};

static_assert(sizeof(SChannelDescriptor) == 64u, "SChannelDescriptor must occupy exactly 64 bytes.");
static_assert(std::is_trivially_copyable_v<SChannelDescriptor>, "SChannelDescriptor must be trivially copyable.");
static_assert(std::is_standard_layout_v<SChannelDescriptor>, "SChannelDescriptor must have standard layout.");

// Maps a logical vector attribute (e.g. "Particle.Pos", "Particle.Color") to 1..4 decomposed scalar ChannelIds.
struct SVectorChannelGroup
{
  ChannelId m_auChannels[4]{kInvalidChannelId, kInvalidChannelId, kInvalidChannelId, kInvalidChannelId};
  uint8_t m_uComponentCount = 0u;
  EAttributeNamespace m_eNamespace = EAttributeNamespace::Particle;
  EChannelScalarType m_eScalarType = EChannelScalarType::Float32;
  uint8_t m_uReserved = 0u;
};

static_assert(sizeof(SVectorChannelGroup) == 12u, "SVectorChannelGroup must be 12 bytes.");
static_assert(std::is_trivially_copyable_v<SVectorChannelGroup>, "SVectorChannelGroup must be trivially copyable.");

// Cold-path schema registry translating "System.*", "Set.*", and "Particle.*" names into compact ChannelIds.
//
// Invariants:
// - Zero dynamic allocations: stores up to kMaxChannelIds fixed SChannelDescriptor entries inline.
// - Pre-populates all EBuiltInChannel entries on construction (including Particle.ParticleID and
//   Particle.RibbonId / alias "Particle.ribbonId").
// - Hot-path simulation never queries strings: modules resolve ChannelIds at load/bind time.
class CChannelRegistry
{
public:
  CChannelRegistry() noexcept;

  // Resets the registry back to the built-in channel table (discarding custom channels >= BuiltIn::Count).
  void ResetToBuiltIns() noexcept;

  // Shared immutable default registry containing all built-in channels.
  [[nodiscard]] static const CChannelRegistry& GetDefault() noexcept;

  // Validates and splits "<Namespace>.<Attribute>" into EAttributeNamespace + non-empty local attribute name.
  // Returns false if prefix is not "System.", "Set.", or "Particle." or if local attribute name is empty.
  [[nodiscard]] static bool ParseAttributeName(
      std::string_view _svFullName,
      EAttributeNamespace& _reOutNamespace,
      std::string_view* _pOutShortName = nullptr) noexcept;

  // Registers a custom scalar attribute or returns its existing ChannelId if already registered with same type.
  // Returns kInvalidChannelId if name has no valid namespace, exceeds kMaxChannelNameCapacity - 1,
  // conflicts with an existing channel's scalar type, or exceeds kMaxChannelIds.
  [[nodiscard]] ChannelId RegisterChannel(
      std::string_view _svFullName,
      EChannelScalarType _eType,
      SChannelDefaultValue _oDefault = {}) noexcept;

  // Cold-path lookup by canonical name (also accepts alias "Particle.ribbonId" -> EBuiltInChannel::RibbonId).
  [[nodiscard]] ChannelId FindChannel(std::string_view _svFullName) const noexcept;

  // Resolves a decomposed vector attribute prefix (e.g. "Particle.Pos" -> {PosX, PosY, PosZ},
  // "Particle.Color" -> {ColorR, ColorG, ColorB, ColorA}, or custom "<Ns>.<Base>X..W" / "<Ns>.<Base>R..A").
  [[nodiscard]] bool ResolveVectorGroup(
      std::string_view _svVectorName,
      SVectorChannelGroup& _roOutGroup) const noexcept;

  [[nodiscard]] const SChannelDescriptor* GetDescriptor(ChannelId _uId) const noexcept;
  [[nodiscard]] bool IsValidChannel(ChannelId _uId) const noexcept;
  [[nodiscard]] uint32_t GetRegisteredCount() const noexcept
  {
    return m_uCount;
  }

private:
  void RegisterBuiltIn(
      EBuiltInChannel _eBuiltIn,
      std::string_view _svCanonicalName,
      EAttributeNamespace _eNamespace,
      EChannelScalarType _eType,
      SChannelDefaultValue _oDefault) noexcept;

  SChannelDescriptor m_aoDescriptors[kMaxChannelIds]{};
  uint32_t m_uCount = 0u;
};

using ChannelRegistry = CChannelRegistry;

// Metadata for one active channel allocated inside a CChannelStore slab.
struct SActiveChannelSlot
{
  size_t m_uByteOffset = 0u;
  size_t m_uStrideBytes = 0u;
  uint32_t m_uElementCapacity = 0u;
  uint32_t m_uDefaultBits = 0u;
  ChannelId m_uId = kInvalidChannelId;
  EAttributeNamespace m_eNamespace = EAttributeNamespace::Particle;
  EChannelScalarType m_eScalarType = EChannelScalarType::Float32;
  uint8_t m_uReserved = 0u;
};

static_assert(std::is_trivially_copyable_v<SActiveChannelSlot>, "SActiveChannelSlot must be trivially copyable.");

// Dynamic Structure-of-Arrays (SoA) backing store for a single ParticleSet (plus optional Set/System scalars).
//
// Memory & alignment invariants:
// - Single contiguous heap allocation (m_pBuffer) aligned to 64 bytes via ::operator new(size, align_val_t{64}, nothrow).
// - FORBIDDEN: per-channel std::vector or secondary heap buffers. All offset/slot tables are fixed inline arrays.
// - Every channel offset is rounded up to a 64-byte boundary (m_uByteOffset % 64 == 0) with minimum stride
//   kPsyChannelAlignment (64 B, even when _uMaxParticles == 0), guaranteeing that every active channel returns
//   a non-null, distinct, 64-byte aligned pointer (float*, uint32_t*, int32_t*) for SIMD / cache-line safety.
// - Active slots are partitioned so Particle.* channels come first [0 .. m_uParticleSlotCount - 1] and
//   Set.* / System.* 1-element scalar channels follow [m_uParticleSlotCount .. m_uActiveSlotCount - 1].
// - Ownership: exclusive owner of m_pBuffer; non-copyable, noexcept-movable, zero allocations after Initialize().
class CChannelStore
{
public:
  static constexpr size_t kUnallocatedOffset = ~static_cast<size_t>(0u);

  CChannelStore() noexcept;
  ~CChannelStore() noexcept;

  CChannelStore(const CChannelStore&) = delete;
  CChannelStore& operator=(const CChannelStore&) = delete;

  CChannelStore(CChannelStore&& _roOther) noexcept;
  CChannelStore& operator=(CChannelStore&& _roOther) noexcept;

  // Allocates a single 64-byte aligned contiguous buffer sized strictly for the unique valid channels
  // in [_puChannelIds .. _puChannelIds + _uChannelCount). Deduplicates repeated ChannelIds automatically.
  // Initializes scalar Set.* / System.* channels to their descriptor defaults immediately.
  // Returns false on invalid ChannelId, > kMaxActiveChannelsPerStore unique channels, or allocation failure.
  [[nodiscard]] bool Initialize(
      uint32_t _uMaxParticles,
      const ChannelId* _puChannelIds,
      uint32_t _uChannelCount,
      const CChannelRegistry& _roRegistry = CChannelRegistry::GetDefault()) noexcept;

  // Releases the contiguous 64-byte aligned buffer and resets all lookup tables.
  void Shutdown() noexcept;

  [[nodiscard]] bool IsInitialized() const noexcept
  {
    return m_bInitialized;
  }

  [[nodiscard]] uint32_t GetParticleCapacity() const noexcept
  {
    return m_uParticleCapacity;
  }

  [[nodiscard]] uint32_t GetActiveChannelCount() const noexcept
  {
    return m_uActiveSlotCount;
  }

  [[nodiscard]] uint32_t GetParticleChannelCount() const noexcept
  {
    return m_uParticleSlotCount;
  }

  [[nodiscard]] size_t GetParticleChannelStrideBytes() const noexcept
  {
    return m_uParticleStrideBytes;
  }

  [[nodiscard]] size_t GetTotalAllocatedBytes() const noexcept
  {
    return m_uTotalBytes;
  }

  [[nodiscard]] const void* GetRawBuffer() const noexcept
  {
    return m_pBuffer;
  }

  // O(1) channel presence & byte-offset queries (returns kUnallocatedOffset if not allocated).
  [[nodiscard]] bool HasChannel(ChannelId _uId) const noexcept;
  [[nodiscard]] bool HasChannel(EBuiltInChannel _eBuiltIn) const noexcept
  {
    return HasChannel(ToChannelId(_eBuiltIn));
  }

  [[nodiscard]] size_t GetChannelByteOffset(ChannelId _uId) const noexcept;
  [[nodiscard]] const SActiveChannelSlot* GetActiveSlots() const noexcept
  {
    return m_aoActiveSlots;
  }

  // O(1) 64-byte aligned typed SoA channel pointers (returns nullptr if unallocated or scalar type mismatches).
  [[nodiscard]] float* GetFloat(ChannelId _uId) noexcept;
  [[nodiscard]] const float* GetFloat(ChannelId _uId) const noexcept;
  [[nodiscard]] float* GetFloat(EBuiltInChannel _eBuiltIn) noexcept
  {
    return GetFloat(ToChannelId(_eBuiltIn));
  }
  [[nodiscard]] const float* GetFloat(EBuiltInChannel _eBuiltIn) const noexcept
  {
    return GetFloat(ToChannelId(_eBuiltIn));
  }

  [[nodiscard]] uint32_t* GetUInt(ChannelId _uId) noexcept;
  [[nodiscard]] const uint32_t* GetUInt(ChannelId _uId) const noexcept;
  [[nodiscard]] uint32_t* GetUInt(EBuiltInChannel _eBuiltIn) noexcept
  {
    return GetUInt(ToChannelId(_eBuiltIn));
  }
  [[nodiscard]] const uint32_t* GetUInt(EBuiltInChannel _eBuiltIn) const noexcept
  {
    return GetUInt(ToChannelId(_eBuiltIn));
  }

  [[nodiscard]] int32_t* GetInt(ChannelId _uId) noexcept;
  [[nodiscard]] const int32_t* GetInt(ChannelId _uId) const noexcept;
  [[nodiscard]] int32_t* GetInt(EBuiltInChannel _eBuiltIn) noexcept
  {
    return GetInt(ToChannelId(_eBuiltIn));
  }
  [[nodiscard]] const int32_t* GetInt(EBuiltInChannel _eBuiltIn) const noexcept
  {
    return GetInt(ToChannelId(_eBuiltIn));
  }

  // Convenience accessors for 1-element System.* / Set.* scalar attributes stored in this slab.
  bool SetUniformFloat(ChannelId _uId, float _fValue) noexcept;
  [[nodiscard]] float GetUniformFloat(ChannelId _uId, float _fFallback = 0.0f) const noexcept;
  bool SetUniformUInt(ChannelId _uId, uint32_t _uValue) noexcept;
  [[nodiscard]] uint32_t GetUniformUInt(ChannelId _uId, uint32_t _uFallback = 0u) const noexcept;

  // Low-level particle slot maintenance across all active Particle.* channels (zero heap allocations).
  void ResetParticleToDefaults(uint32_t _uIndex) noexcept;
  void ResetParticleSpanToDefaults(uint32_t _uOffset, uint32_t _uCount) noexcept;
  void ResetUniformsToDefaults() noexcept;

  // Copies element _uSrcIndex -> _uDstIndex across every active Particle.* channel (no-op if equal or OOB).
  void CopyParticle(uint32_t _uDstIndex, uint32_t _uSrcIndex) noexcept;

private:
  void ResetMetadata() noexcept;

  uint8_t* m_pBuffer = nullptr;
  size_t m_uTotalBytes = 0u;
  size_t m_uParticleStrideBytes = 0u;
  uint32_t m_uParticleCapacity = 0u;
  uint32_t m_uActiveSlotCount = 0u;
  uint32_t m_uParticleSlotCount = 0u;
  bool m_bInitialized = false;

  // Direct O(1) lookup tables (ChannelId -> byte offset in m_pBuffer & active slot index).
  size_t m_auIdToByteOffset[kMaxChannelIds]{};
  uint16_t m_auIdToSlotIndex[kMaxChannelIds]{};
  EChannelScalarType m_aeIdToScalarType[kMaxChannelIds]{};

  // Dense active slots: [0 .. m_uParticleSlotCount - 1] = Particle.*, followed by Set.* / System.*.
  SActiveChannelSlot m_aoActiveSlots[kMaxActiveChannelsPerStore]{};
};

using ChannelStore = CChannelStore;

} // namespace psy
