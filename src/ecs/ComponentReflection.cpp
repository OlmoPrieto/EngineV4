#include "ecs/ComponentReflection.h"

#include <atomic>
#include <cstring>

namespace ecs
{

namespace detail
{

ComponentTypeId NextComponentTypeId() noexcept
{
  static std::atomic<ComponentTypeId> s_uCounter{ 0u };
  return s_uCounter.fetch_add(1u, std::memory_order_relaxed);
}

} // namespace detail

const FieldDescriptor* ComponentDescriptor::FindField(const char* _szFieldName) const noexcept
{
  if (_szFieldName == nullptr)
  {
    return nullptr;
  }

  for (const FieldDescriptor& rField : m_vctFields)
  {
    if ((rField.m_szName != nullptr) && (std::strcmp(rField.m_szName, _szFieldName) == 0))
    {
      return &rField;
    }
  }

  return nullptr;
}

} // namespace ecs
