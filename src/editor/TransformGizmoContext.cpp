#include "editor/TransformGizmoContext.h"

#include "scene/Transform.h"

#include <cmath>

namespace editor
{

namespace
{

constexpr float kMinScaleAxisLength = 1.0e-5f;
constexpr float kMinSnapValue = 0.001f;

[[nodiscard]] bool IsFiniteMat4(const core::math::Mat4& _m4Matrix) noexcept
{
  const float* pData = _m4Matrix.Data();
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    if (!std::isfinite(pData[uIdx]))
    {
      return false;
    }
  }
  return true;
}

[[nodiscard]] core::math::Mat4 ComputeEffectiveLocalMatrix(const scene::Transform& _rTransform) noexcept
{
  if (_rTransform.IsLocalDirty())
  {
    return core::math::Mat4::TRS(
        _rTransform.m_v3LocalPosition,
        _rTransform.m_qLocalRotation,
        _rTransform.m_v3LocalScale);
  }
  return _rTransform.m_m4LocalMatrix;
}

} // namespace

void CTransformGizmoState::SetOperation(EGizmoOperation _eOperation) noexcept
{
  m_eOperation = _eOperation;
}

EGizmoOperation CTransformGizmoState::GetOperation() const noexcept
{
  return m_eOperation;
}

void CTransformGizmoState::SetSpace(EGizmoSpace _eSpace) noexcept
{
  m_eSpace = _eSpace;
}

EGizmoSpace CTransformGizmoState::GetSpace() const noexcept
{
  return m_eSpace;
}

void CTransformGizmoState::ToggleSpace() noexcept
{
  m_eSpace = (m_eSpace == EGizmoSpace::Local) ? EGizmoSpace::World : EGizmoSpace::Local;
}

EGizmoSpace CTransformGizmoState::GetEffectiveSpace() const noexcept
{
  if (m_eOperation == EGizmoOperation::Scale)
  {
    return EGizmoSpace::Local;
  }
  return m_eSpace;
}

void CTransformGizmoState::SetSnapEnabled(bool _bEnabled) noexcept
{
  m_bSnapEnabled = _bEnabled;
}

bool CTransformGizmoState::IsSnapEnabled() const noexcept
{
  return m_bSnapEnabled;
}

void CTransformGizmoState::SetTranslateSnap(float _fUnits) noexcept
{
  if (std::isfinite(_fUnits) && _fUnits >= kMinSnapValue)
  {
    m_fTranslateSnap = _fUnits;
  }
}

float CTransformGizmoState::GetTranslateSnap() const noexcept
{
  return m_fTranslateSnap;
}

void CTransformGizmoState::SetRotateSnapDegrees(float _fDegrees) noexcept
{
  if (std::isfinite(_fDegrees) && _fDegrees >= kMinSnapValue)
  {
    m_fRotateSnapDegrees = _fDegrees;
  }
}

float CTransformGizmoState::GetRotateSnapDegrees() const noexcept
{
  return m_fRotateSnapDegrees;
}

void CTransformGizmoState::SetScaleSnap(float _fStep) noexcept
{
  if (std::isfinite(_fStep) && _fStep >= kMinSnapValue)
  {
    m_fScaleSnap = _fStep;
  }
}

float CTransformGizmoState::GetScaleSnap() const noexcept
{
  return m_fScaleSnap;
}

void CTransformGizmoState::GetSnapValues(float (&_afOutSnap)[3]) const noexcept
{
  switch (m_eOperation)
  {
    case EGizmoOperation::Translate:
      _afOutSnap[0] = m_fTranslateSnap;
      _afOutSnap[1] = m_fTranslateSnap;
      _afOutSnap[2] = m_fTranslateSnap;
      break;
    case EGizmoOperation::Rotate:
      _afOutSnap[0] = m_fRotateSnapDegrees;
      _afOutSnap[1] = m_fRotateSnapDegrees;
      _afOutSnap[2] = m_fRotateSnapDegrees;
      break;
    case EGizmoOperation::Scale:
      _afOutSnap[0] = m_fScaleSnap;
      _afOutSnap[1] = m_fScaleSnap;
      _afOutSnap[2] = m_fScaleSnap;
      break;
  }
}

bool DecomposeTRS(const core::math::Mat4& _m4Matrix, SDecomposedTRS& _rOutTrs) noexcept
{
  if (!IsFiniteMat4(_m4Matrix))
  {
    return false;
  }

  const core::math::Vec3 v3Position = _m4Matrix.Column(3u).XYZ();
  core::math::Vec3 v3Col0 = _m4Matrix.Column(0u).XYZ();
  core::math::Vec3 v3Col1 = _m4Matrix.Column(1u).XYZ();
  core::math::Vec3 v3Col2 = _m4Matrix.Column(2u).XYZ();

  float fScaleX = v3Col0.Length();
  const float fScaleY = v3Col1.Length();
  const float fScaleZ = v3Col2.Length();

  if (fScaleX < kMinScaleAxisLength || fScaleY < kMinScaleAxisLength || fScaleZ < kMinScaleAxisLength)
  {
    return false;
  }

  // Flip X axis if the upper-left 3x3 has negative determinant (reflection) so rotation stays proper orthogonal.
  const float fDet3x3 = core::math::Dot(core::math::Cross(v3Col0, v3Col1), v3Col2);
  if (fDet3x3 < 0.0f)
  {
    fScaleX = -fScaleX;
  }

  v3Col0 /= fScaleX;
  v3Col1 /= fScaleY;
  v3Col2 /= fScaleZ;

  // Re-orthogonalize basis (Gram-Schmidt) to absorb any minor shear from parent non-uniform scale.
  v3Col0 = v3Col0.Normalize();
  v3Col1 = (v3Col1 - v3Col0 * core::math::Dot(v3Col0, v3Col1)).Normalize();
  v3Col2 = core::math::Cross(v3Col0, v3Col1).Normalize();

  const core::math::Mat4 m4Rotation(
      core::math::Vec4(v3Col0, 0.0f),
      core::math::Vec4(v3Col1, 0.0f),
      core::math::Vec4(v3Col2, 0.0f),
      core::math::Vec4(0.0f, 0.0f, 0.0f, 1.0f));

  const core::math::Quat qRotation = core::math::Quat::FromMat4(m4Rotation).Normalize();

  _rOutTrs.m_v3Position = v3Position;
  _rOutTrs.m_qRotation = qRotation;
  _rOutTrs.m_v3Scale = core::math::Vec3(fScaleX, fScaleY, fScaleZ);
  return true;
}

core::math::Mat4 BuildGizmoProjectionMatrix(
    float _fFovYRadians,
    float _fAspectRatio,
    float _fNear,
    float _fFar) noexcept
{
  const float fSafeAspect = (_fAspectRatio > 0.001f) ? _fAspectRatio : 1.0f;
  const float fSafeNear = (_fNear > 0.0001f) ? _fNear : 0.1f;
  const float fSafeFar = (_fFar > fSafeNear + 0.001f) ? _fFar : (fSafeNear + 100.0f);
  const float fTanHalfFov = std::tan(_fFovYRadians * 0.5f);
  const float fFocalLength = (std::fabs(fTanHalfFov) > 1.0e-6f) ? (1.0f / fTanHalfFov) : 1.0f;
  const float fRangeInv = 1.0f / (fSafeFar - fSafeNear);

  // Right-Handed Y-Up perspective with standard [0, 1] depth (near -> 0.0, far -> 1.0).
  // X, Y, and W rows match Mat4::PerspectiveReverseZ identically while keeping z_clip > 0 in front of camera.
  return core::math::Mat4(
      core::math::Vec4(fFocalLength / fSafeAspect, 0.0f, 0.0f, 0.0f),
      core::math::Vec4(0.0f, fFocalLength, 0.0f, 0.0f),
      core::math::Vec4(0.0f, 0.0f, -fSafeFar * fRangeInv, -1.0f),
      core::math::Vec4(0.0f, 0.0f, -(fSafeFar * fSafeNear) * fRangeInv, 0.0f));
}

bool ComputeEntityWorldMatrix(
    const ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    core::math::Mat4& _rOutWorldMatrix) noexcept
{
  const scene::Transform* pTransform = _rRegistry.TryGet<scene::Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }

  core::math::Mat4 m4World = ComputeEffectiveLocalMatrix(*pTransform);
  ecs::Entity hParent = pTransform->m_hParent;
  uint32_t uSteps = 0u;
  const uint32_t uMaxSteps = _rRegistry.AliveCount() + 1u;

  while (hParent.IsValid() && uSteps < uMaxSteps)
  {
    ++uSteps;
    const scene::Transform* pParent = _rRegistry.TryGet<scene::Transform>(hParent);
    if (pParent == nullptr)
    {
      break;
    }
    m4World = ComputeEffectiveLocalMatrix(*pParent) * m4World;
    hParent = pParent->m_hParent;
  }

  _rOutWorldMatrix = m4World;
  return true;
}

bool ApplyManipulatedWorldMatrix(
    ecs::CRegistry& _rRegistry,
    ecs::Entity _hEntity,
    const core::math::Mat4& _m4NewWorldMatrix) noexcept
{
  scene::Transform* pTransform = _rRegistry.TryGet<scene::Transform>(_hEntity);
  if (pTransform == nullptr)
  {
    return false;
  }

  core::math::Mat4 m4Local = _m4NewWorldMatrix;
  if (pTransform->HasParent())
  {
    core::math::Mat4 m4ParentWorld = core::math::Mat4::Identity();
    if (ComputeEntityWorldMatrix(_rRegistry, pTransform->m_hParent, m4ParentWorld))
    {
      core::math::Mat4 m4ParentWorldInverse = core::math::Mat4::Identity();
      if (!m4ParentWorld.TryInverse(m4ParentWorldInverse))
      {
        return false;
      }
      m4Local = m4ParentWorldInverse * _m4NewWorldMatrix;
    }
  }

  SDecomposedTRS oTrs{};
  if (!DecomposeTRS(m4Local, oTrs))
  {
    return false;
  }

  // Keep quaternion hemisphere continuous with the previous local rotation to avoid Euler sign flips.
  if (core::math::Dot(oTrs.m_qRotation, pTransform->m_qLocalRotation) < 0.0f)
  {
    oTrs.m_qRotation = -oTrs.m_qRotation;
  }

  scene::CTransformHierarchy::SetLocalTRS(
      *pTransform,
      oTrs.m_v3Position,
      oTrs.m_qRotation,
      oTrs.m_v3Scale);
  return true;
}

} // namespace editor
