#pragma once

namespace core::containers
{

constexpr uint32_t PackHandle(uint32_t _uIndex, uint32_t _uGeneration) noexcept
{
  return ((_uGeneration & kHandleGenerationMask) << kHandleGenerationShift) |
         (_uIndex & kHandleIndexMask);
}

constexpr uint32_t UnpackHandleIndex(uint32_t _uPacked) noexcept
{
  return _uPacked & kHandleIndexMask;
}

constexpr uint32_t UnpackHandleGeneration(uint32_t _uPacked) noexcept
{
  return (_uPacked >> kHandleGenerationShift) & kHandleGenerationMask;
}

constexpr bool IsPackedHandleValid(uint32_t _uPacked) noexcept
{
  return UnpackHandleGeneration(_uPacked) != static_cast<uint32_t>(kInvalidHandleGeneration);
}

constexpr uint16_t NextGeneration(uint16_t _uCurrentGeneration) noexcept
{
  const uint16_t uNext = static_cast<uint16_t>(
    (static_cast<uint32_t>(_uCurrentGeneration) + 1u) & kHandleGenerationMask);
  return (uNext == kInvalidHandleGeneration) ? kMinValidHandleGeneration : uNext;
}

// -----------------------------------------------------------------------------
// RawHandle
// -----------------------------------------------------------------------------

constexpr RawHandle::RawHandle(uint32_t _uPacked) noexcept
  : m_uPacked(_uPacked)
{
}

constexpr RawHandle RawHandle::Invalid() noexcept
{
  return RawHandle(kInvalidPackedHandle);
}

constexpr RawHandle RawHandle::FromParts(uint32_t _uIndex, uint32_t _uGeneration) noexcept
{
  return RawHandle(PackHandle(_uIndex, _uGeneration));
}

constexpr RawHandle RawHandle::FromRaw(uint32_t _uPacked) noexcept
{
  return RawHandle(_uPacked);
}

constexpr uint32_t RawHandle::Index() const noexcept
{
  return UnpackHandleIndex(m_uPacked);
}

constexpr uint32_t RawHandle::Generation() const noexcept
{
  return UnpackHandleGeneration(m_uPacked);
}

constexpr uint32_t RawHandle::Raw() const noexcept
{
  return m_uPacked;
}

constexpr bool RawHandle::IsValid() const noexcept
{
  return IsPackedHandleValid(m_uPacked);
}

constexpr RawHandle::operator bool() const noexcept
{
  return IsValid();
}

constexpr bool RawHandle::operator==(const RawHandle& _hRhs) const noexcept
{
  return m_uPacked == _hRhs.m_uPacked;
}

constexpr bool RawHandle::operator!=(const RawHandle& _hRhs) const noexcept
{
  return m_uPacked != _hRhs.m_uPacked;
}

constexpr bool RawHandle::operator<(const RawHandle& _hRhs) const noexcept
{
  return m_uPacked < _hRhs.m_uPacked;
}

// -----------------------------------------------------------------------------
// Handle<TTag>
// -----------------------------------------------------------------------------

template <typename TTag>
constexpr Handle<TTag>::Handle(uint32_t _uPacked) noexcept
  : m_uPacked(_uPacked)
{
}

template <typename TTag>
constexpr Handle<TTag> Handle<TTag>::Invalid() noexcept
{
  return Handle(kInvalidPackedHandle);
}

template <typename TTag>
constexpr Handle<TTag> Handle<TTag>::FromParts(uint32_t _uIndex, uint32_t _uGeneration) noexcept
{
  return Handle(PackHandle(_uIndex, _uGeneration));
}

template <typename TTag>
constexpr Handle<TTag> Handle<TTag>::FromRaw(uint32_t _uPacked) noexcept
{
  return Handle(_uPacked);
}

template <typename TTag>
constexpr uint32_t Handle<TTag>::Index() const noexcept
{
  return UnpackHandleIndex(m_uPacked);
}

template <typename TTag>
constexpr uint32_t Handle<TTag>::Generation() const noexcept
{
  return UnpackHandleGeneration(m_uPacked);
}

template <typename TTag>
constexpr uint32_t Handle<TTag>::Raw() const noexcept
{
  return m_uPacked;
}

template <typename TTag>
constexpr RawHandle Handle<TTag>::ToRawHandle() const noexcept
{
  return RawHandle(m_uPacked);
}

template <typename TTag>
constexpr bool Handle<TTag>::IsValid() const noexcept
{
  return IsPackedHandleValid(m_uPacked);
}

template <typename TTag>
constexpr Handle<TTag>::operator bool() const noexcept
{
  return IsValid();
}

template <typename TTag>
constexpr bool Handle<TTag>::operator==(const Handle& _hRhs) const noexcept
{
  return m_uPacked == _hRhs.m_uPacked;
}

template <typename TTag>
constexpr bool Handle<TTag>::operator!=(const Handle& _hRhs) const noexcept
{
  return m_uPacked != _hRhs.m_uPacked;
}

template <typename TTag>
constexpr bool Handle<TTag>::operator<(const Handle& _hRhs) const noexcept
{
  return m_uPacked < _hRhs.m_uPacked;
}

} // namespace core::containers

namespace std
{

template <typename TTag>
size_t hash<core::containers::Handle<TTag>>::operator()(
  const core::containers::Handle<TTag>& _hHandle) const noexcept
{
  return hash<core::containers::RawHandle>{}(_hHandle.ToRawHandle());
}

} // namespace std
