#pragma once

namespace ecs
{

constexpr DeferredEntity::DeferredEntity(uint32_t _uTempIndex) noexcept
  : m_uTempIndex(_uTempIndex)
{
}

constexpr DeferredEntity DeferredEntity::Invalid() noexcept
{
  return DeferredEntity(kInvalidDeferredEntityIndex);
}

constexpr uint32_t DeferredEntity::TempIndex() const noexcept
{
  return m_uTempIndex;
}

constexpr bool DeferredEntity::IsValid() const noexcept
{
  return m_uTempIndex != kInvalidDeferredEntityIndex;
}

constexpr DeferredEntity::operator bool() const noexcept
{
  return IsValid();
}

constexpr bool DeferredEntity::operator==(const DeferredEntity& _hRhs) const noexcept
{
  return m_uTempIndex == _hRhs.m_uTempIndex;
}

constexpr bool DeferredEntity::operator!=(const DeferredEntity& _hRhs) const noexcept
{
  return m_uTempIndex != _hRhs.m_uTempIndex;
}

constexpr bool DeferredEntity::operator<(const DeferredEntity& _hRhs) const noexcept
{
  return m_uTempIndex < _hRhs.m_uTempIndex;
}

} // namespace ecs
