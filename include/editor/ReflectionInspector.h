#pragma once

#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/ComponentReflection.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"

#include <cstdint>
#include <string>

namespace editor::reflection
{

// Returns a bounds-checked pointer to the field inside a raw component instance, or nullptr on mismatch.
[[nodiscard]] void* GetFieldPtr(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField) noexcept;

[[nodiscard]] const void* GetFieldPtr(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField) noexcept;

// Converts an engine member identifier (e.g. "m_v3LocalPosition") into a readable label ("Local Position").
[[nodiscard]] std::string FormatFieldLabel(const char* _szRawFieldName);

// Returns true when a reflected field should be displayed read-only in the Inspector
// (e.g. cached matrices, intrusive hierarchy links, handles, or opaque custom fields).
[[nodiscard]] bool IsFieldReadOnly(
    const ecs::ComponentDescriptor& _rCompDesc,
    const ecs::FieldDescriptor& _rField) noexcept;

// Formats any reflected field value into a human-readable string (suitable for UI display and logging).
[[nodiscard]] std::string FormatFieldValue(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const ecs::CRegistry* _pRegistry = nullptr);

// -----------------------------------------------------------------------------
// Type-Erased Bounds-Checked Field Readers & Writers (RTTI-free, noexcept)
// -----------------------------------------------------------------------------

bool TryReadFieldBool(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    bool& _rbOutValue) noexcept;

bool TryWriteFieldBool(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    bool _bValue) noexcept;

bool TryReadFieldInt32(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    int32_t& _riOutValue) noexcept;

bool TryWriteFieldInt32(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    int32_t _iValue) noexcept;

bool TryReadFieldUInt32(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    uint32_t& _ruOutValue) noexcept;

bool TryWriteFieldUInt32(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    uint32_t _uValue) noexcept;

bool TryReadFieldFloat(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    float& _rfOutValue) noexcept;

bool TryWriteFieldFloat(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    float _fValue) noexcept;

bool TryReadFieldVec2(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Vec2& _rv2OutValue) noexcept;

bool TryWriteFieldVec2(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Vec2& _v2Value) noexcept;

bool TryReadFieldVec3(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Vec3& _rv3OutValue) noexcept;

bool TryWriteFieldVec3(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Vec3& _v3Value) noexcept;

bool TryReadFieldVec4(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Vec4& _rv4OutValue) noexcept;

bool TryWriteFieldVec4(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Vec4& _v4Value) noexcept;

bool TryReadFieldQuat(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Quat& _rqOutValue) noexcept;

bool TryWriteFieldQuat(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const core::math::Quat& _qValue) noexcept;

bool TryReadFieldMat4(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    core::math::Mat4& _rm4OutValue) noexcept;

bool TryReadFieldEntity(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    ecs::Entity& _rhOutValue) noexcept;

bool TryReadFieldString(
    const void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    std::string& _rsOutValue);

bool TryWriteFieldString(
    void* _pComponentData,
    uint32_t _uComponentSize,
    const ecs::FieldDescriptor& _rField,
    const char* _szValue);

// Notifies engine subsystems after a reflected component was mutated in-place
// (e.g. marks scene::Transform dirty so CTransformHierarchy propagates local/world matrices).
void OnComponentEdited(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    ecs::ComponentTypeId _uTypeId) noexcept;

} // namespace editor::reflection
