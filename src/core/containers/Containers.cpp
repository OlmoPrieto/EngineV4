#include "core/containers/Containers.h"

namespace core::containers::detail
{

struct SCompileTimeContainerProbe
{
  uint32_t m_uId = 0u;
  float m_fPayload = 0.0f;
};

static_assert(!Handle<SCompileTimeContainerProbe>::Invalid().IsValid(),
              "Invalid Handle must evaluate as invalid at compile time.");
static_assert(Handle<SCompileTimeContainerProbe>::FromParts(42u, 1u).IsValid(),
              "Valid Handle must evaluate as valid at compile time.");
static_assert(Handle<SCompileTimeContainerProbe>::FromParts(42u, 1u).Index() == 42u,
              "Handle::Index() must round-trip at compile time.");
static_assert(Handle<SCompileTimeContainerProbe>::FromParts(42u, 1u).Generation() == 1u,
              "Handle::Generation() must round-trip at compile time.");
static_assert(NextGeneration(kMaxHandleGeneration) == kMinValidHandleGeneration,
              "NextGeneration must wrap 4095 -> 1 skipping 0.");
static_assert(!std::is_copy_constructible_v<CResourcePool<SCompileTimeContainerProbe>>,
              "CResourcePool must not be copy-constructible.");
static_assert(std::is_nothrow_move_constructible_v<CResourcePool<SCompileTimeContainerProbe>>,
              "CResourcePool must be nothrow move-constructible.");
static_assert(!std::is_copy_constructible_v<CEventQueue<SCompileTimeContainerProbe>>,
              "CEventQueue must not be copy-constructible.");
static_assert(std::is_nothrow_move_constructible_v<CEventQueue<SCompileTimeContainerProbe>>,
              "CEventQueue must be nothrow move-constructible.");

} // namespace core::containers::detail

namespace std
{

size_t hash<core::containers::RawHandle>::operator()(
  const core::containers::RawHandle& _hHandle) const noexcept
{
  return hash<uint32_t>{}(_hHandle.Raw());
}

} // namespace std
