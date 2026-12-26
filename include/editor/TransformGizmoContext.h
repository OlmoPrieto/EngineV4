#pragma once

#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "ecs/Registry.h"

#include <cstdint>

namespace editor
{

enum class EGizmoOperation : uint8_t
{
  Translate = 0u,
  Rotate = 1u,
  Scale = 2u
};

enum class EGizmoSpace : uint8_t
{
  Local = 0u,
  World = 1u
};

struct SDecomposedTRS
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  core::math::Quat m_qRotation = core::math::Quat::Identity();
  core::math::Vec3 m_v3Scale = core::math::Vec3::One();
};

// Headless state for the 3D viewport transform gizmo (operation, coordinate space, snapping).
class CTransformGizmoState
{
public:
  CTransformGizmoState() noexcept = default;

  void SetOperation(EGizmoOperation _eOperation) noexcept;
  [[nodiscard]] EGizmoOperation GetOperation() const noexcept;

  void SetSpace(EGizmoSpace _eSpace) noexcept;
  [[nodiscard]] EGizmoSpace GetSpace() const noexcept;
  void ToggleSpace() noexcept;

  // ImGuizmo always manipulates scale in local space to avoid introducing shear.
  [[nodiscard]] EGizmoSpace GetEffectiveSpace() const noexcept;

  void SetSnapEnabled(bool _bEnabled) noexcept;
  [[nodiscard]] bool IsSnapEnabled() const noexcept;

  void SetTranslateSnap(float _fUnits) noexcept;
  [[nodiscard]] float GetTranslateSnap() const noexcept;

  void SetRotateSnapDegrees(float _fDegrees) noexcept;
  [[nodiscard]] float GetRotateSnapDegrees() const noexcept;

  void SetScaleSnap(float _fStep) noexcept;
  [[nodiscard]] float GetScaleSnap() const noexcept;

  // Fills a 3-float snap vector matching ImGuizmo::Manipulate's snap parameter for the active operation.
  void GetSnapValues(float (&_afOutSnap)[3]) const noexcept;

private:
  EGizmoOperation m_eOperation = EGizmoOperation::Translate;
  EGizmoSpace m_eSpace = EGizmoSpace::World;
  bool m_bSnapEnabled = false;
  float m_fTranslateSnap = 0.5f;
  float m_fRotateSnapDegrees = 15.0f;
  float m_fScaleSnap = 0.1f;
};

// Decomposes an affine column-major 4x4 TRS matrix into translation, unit rotation quaternion, and scale.
// Handles negative-determinant reflections by folding the sign into scale.x so the rotation remains proper.
// Returns false if the matrix contains non-finite values or any near-zero scale axis.
[[nodiscard]] bool DecomposeTRS(const core::math::Mat4& _m4Matrix, SDecomposedTRS& _rOutTrs) noexcept;

// Builds a Right-Handed Y-Up standard [0, 1] depth perspective projection (near -> 0.0, far -> 1.0)
// with the exact same X/Y/W clip mapping as Mat4::PerspectiveReverseZ.
// Used for ImGuizmo::Manipulate so its behind-camera clip-space z check works accurately alongside a Reverse-Z renderer.
[[nodiscard]] core::math::Mat4 BuildGizmoProjectionMatrix(
    float _fFovYRadians,
    float _fAspectRatio,
    float _fNear,
    float _fFar) noexcept;

// Evaluates the up-to-date world matrix of _hEntity (recomputing through its ancestor chain if dirty).
// Returns false if _hEntity is dead or lacks a scene::Transform component.
[[nodiscard]] bool ComputeEntityWorldMatrix(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    core::math::Mat4& _rOutWorldMatrix) noexcept;

// Applies a manipulated world-space matrix to _hEntity's scene::Transform.
// When _hEntity has a live parent with a Transform, converts _m4NewWorldMatrix into parent-local space
// via Inverse(parentWorld) * _m4NewWorldMatrix before decomposing TRS and marking the transform dirty.
// Returns false if _hEntity has no Transform, the parent world matrix is singular, or TRS decomposition fails.
[[nodiscard]] bool ApplyManipulatedWorldMatrix(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Mat4& _m4NewWorldMatrix) noexcept;

} // namespace editor
