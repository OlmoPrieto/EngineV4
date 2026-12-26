#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

namespace ecs
{

// Unique runtime component identifier assigned deterministically without C++ RTTI.
using ComponentTypeId = uint32_t;

inline constexpr ComponentTypeId kInvalidComponentTypeId = 0xFFFFFFFFu;

namespace detail
{

// Process-local monotonic counter for assigning unique ComponentTypeIds without typeid.
[[nodiscard]] ComponentTypeId NextComponentTypeId() noexcept;

} // namespace detail

// Static type-to-ID resolver without RTTI.
// Strips cv-qualifiers so TComponent and const TComponent resolve to the same ID.
template <typename TComponent>
struct ComponentType
{
  using CleanType = std::remove_cv_t<TComponent>;

  static_assert(!std::is_reference_v<TComponent>,
                "ComponentType cannot be instantiated with a reference type.");
  static_assert(!std::is_polymorphic_v<CleanType>,
                "ECS components must be non-polymorphic plain data structs (no virtual functions).");

  [[nodiscard]] static ComponentTypeId Id() noexcept;
};

// Primitive and engine value categories exposed to the Editor Inspector (F3-03)
// and JSON Scene Serializer (F3-04).
enum class EFieldType : uint8_t
{
  Bool = 0,
  Int32,
  UInt32,
  Float,
  Vec2,
  Vec3,
  Vec4,
  Quat,
  Mat4,
  Entity,
  Handle32,
  AssetId64,
  FixedString,
  String,
  Custom
};

// Byte-level reflection metadata for a single member variable of a component struct.
struct FieldDescriptor
{
  const char* m_szName = nullptr;
  EFieldType m_eType = EFieldType::Custom;
  uint32_t m_uOffset = 0u;
  uint32_t m_uSize = 0u;
};

static_assert(std::is_trivially_copyable_v<FieldDescriptor>,
              "ecs::FieldDescriptor must be trivially copyable.");
static_assert(std::is_standard_layout_v<FieldDescriptor>,
              "ecs::FieldDescriptor must have standard layout.");

[[nodiscard]] constexpr FieldDescriptor MakeFieldDescriptor(
    const char* _szName,
    EFieldType _eType,
    uint32_t _uOffset,
    uint32_t _uSize) noexcept;

// Helper macro computing member offset and byte size without RTTI or old-style casts.
#define ECS_FIELD(ComponentStruct, MemberName, FieldTypeEnum)                    \
  ::ecs::MakeFieldDescriptor(                                                    \
      #MemberName,                                                               \
      (FieldTypeEnum),                                                           \
      static_cast<uint32_t>(offsetof(ComponentStruct, MemberName)),              \
      static_cast<uint32_t>(sizeof(std::declval<ComponentStruct>().MemberName)))

// Type-level reflection metadata for a registered ECS component type.
struct ComponentDescriptor
{
  ComponentTypeId m_uTypeId = kInvalidComponentTypeId;
  const char* m_szName = nullptr;
  uint32_t m_uSize = 0u;
  uint32_t m_uAlignment = 0u;
  bool m_bIsTriviallyCopyable = false;
  std::vector<FieldDescriptor> m_vctFields;

  [[nodiscard]] const FieldDescriptor* FindField(const char* _szFieldName) const noexcept;
};

} // namespace ecs

#include "ecs/ComponentReflection.inl"
