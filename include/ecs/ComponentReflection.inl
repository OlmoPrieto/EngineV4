#pragma once

namespace ecs
{

template <typename TComponent>
ComponentTypeId ComponentType<TComponent>::Id() noexcept
{
  if constexpr (!std::is_same_v<TComponent, CleanType>)
  {
    return ComponentType<CleanType>::Id();
  }
  else
  {
    static const ComponentTypeId s_uTypeId = detail::NextComponentTypeId();
    return s_uTypeId;
  }
}

constexpr FieldDescriptor MakeFieldDescriptor(
  const char* _szName,
  EFieldType _eType,
  uint32_t _uOffset,
  uint32_t _uSize) noexcept
{
  FieldDescriptor oDesc{};
  oDesc.m_szName = _szName;
  oDesc.m_eType = _eType;
  oDesc.m_uOffset = _uOffset;
  oDesc.m_uSize = _uSize;
  return oDesc;
}

} // namespace ecs
