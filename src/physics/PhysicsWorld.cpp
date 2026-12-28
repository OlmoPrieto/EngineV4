#include "physics/PhysicsWorld.h"

#include "core/jobs/JobSystem.h"
#include "core/math/MathCommon.h"
#include "ecs/Registry.h"
#include "scene/RigidBody.h"
#include "scene/Transform.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace physics
{

namespace
{

[[nodiscard]] bool IsFiniteVec3(const core::math::Vec3& _v3Value) noexcept
{
  return std::isfinite(_v3Value.m_fX) &&
         std::isfinite(_v3Value.m_fY) &&
         std::isfinite(_v3Value.m_fZ);
}

[[nodiscard]] bool IsFiniteQuat(const core::math::Quat& _qValue) noexcept
{
  return std::isfinite(_qValue.m_fX) &&
         std::isfinite(_qValue.m_fY) &&
         std::isfinite(_qValue.m_fZ) &&
         std::isfinite(_qValue.m_fW);
}

[[nodiscard]] core::math::Vec3 ApplyRotationLocks(
    const core::math::Vec3& _v3AngularVelocity,
    uint32_t _uFlags) noexcept
{
  return core::math::Vec3(
      ((_uFlags & EBodyFlags::LockRotationX) != 0u) ? 0.0f : _v3AngularVelocity.m_fX,
      ((_uFlags & EBodyFlags::LockRotationY) != 0u) ? 0.0f : _v3AngularVelocity.m_fY,
      ((_uFlags & EBodyFlags::LockRotationZ) != 0u) ? 0.0f : _v3AngularVelocity.m_fZ);
}

[[nodiscard]] SPhysicsWorldConfig SanitizeConfig(const SPhysicsWorldConfig& _oConfig) noexcept
{
  SPhysicsWorldConfig oClean = _oConfig;
  if (!IsFiniteVec3(oClean.m_v3Gravity))
  {
    oClean.m_v3Gravity = core::math::Vec3(0.0f, kDefaultGravityY, 0.0f);
  }
  if (!std::isfinite(oClean.m_fFixedTimeStep) || (oClean.m_fFixedTimeStep <= 0.0f))
  {
    oClean.m_fFixedTimeStep = kDefaultFixedTimeStep;
  }
  if (!std::isfinite(oClean.m_fMaxFrameDeltaTime) || (oClean.m_fMaxFrameDeltaTime < 0.0f))
  {
    oClean.m_fMaxFrameDeltaTime = 0.0f;
  }
  if (oClean.m_uMaxSubSteps == 0u)
  {
    oClean.m_uMaxSubSteps = 1u;
  }
  if (!std::isfinite(oClean.m_fBaumgarteBeta) || (oClean.m_fBaumgarteBeta < 0.0f))
  {
    oClean.m_fBaumgarteBeta = 0.2f;
  }
  if (!std::isfinite(oClean.m_fPenetrationSlop) || (oClean.m_fPenetrationSlop < 0.0f))
  {
    oClean.m_fPenetrationSlop = 0.005f;
  }
  if (!std::isfinite(oClean.m_fRestitutionVelocityThreshold) ||
      (oClean.m_fRestitutionVelocityThreshold < 0.0f))
  {
    oClean.m_fRestitutionVelocityThreshold = kDefaultRestitutionVelocityThreshold;
  }
  if (!std::isfinite(oClean.m_fMaxDepenetrationVelocity) ||
      (oClean.m_fMaxDepenetrationVelocity < 0.0f))
  {
    oClean.m_fMaxDepenetrationVelocity = kDefaultMaxDepenetrationVelocity;
  }
  if (!std::isfinite(oClean.m_fPositionSteeringFactor))
  {
    oClean.m_fPositionSteeringFactor = kDefaultPositionSteeringFactor;
  }
  else
  {
    oClean.m_fPositionSteeringFactor = core::math::Clamp(oClean.m_fPositionSteeringFactor, 0.0f, 1.0f);
  }
  if (!std::isfinite(oClean.m_fMaxPositionCorrection) ||
      (oClean.m_fMaxPositionCorrection < 0.0f))
  {
    oClean.m_fMaxPositionCorrection = kDefaultMaxPositionCorrection;
  }
  if (!std::isfinite(oClean.m_fWarmStartFactor))
  {
    oClean.m_fWarmStartFactor = kDefaultWarmStartFactor;
  }
  else
  {
    oClean.m_fWarmStartFactor = core::math::Clamp(oClean.m_fWarmStartFactor, 0.0f, 1.0f);
  }
  return oClean;
}

} // namespace

CPhysicsWorld::CPhysicsWorld(const SPhysicsWorldConfig& _oConfig)
  : m_oBroadphase(_oConfig.m_oBVHConfig)
  , m_oConfig(SanitizeConfig(_oConfig))
{
  Reserve(m_oConfig.m_uInitialBodyCapacity, m_oConfig.m_uInitialConvexHullCapacity);
}

void CPhysicsWorld::Reserve(uint32_t _uBodyCapacity, uint32_t _uConvexHullCapacity)
{
  const uint32_t uPairCapacity = _uBodyCapacity * 2u;
  m_oBodies.Reserve(_uBodyCapacity);
  m_oBroadphase.Reserve(_uBodyCapacity);
  m_oContactSolver.Reserve(_uBodyCapacity, uPairCapacity);
  m_vctConvexHulls.reserve(_uConvexHullCapacity);
  m_vctBroadphasePairs.reserve(static_cast<size_t>(uPairCapacity));
  m_vctContactManifolds.reserve(static_cast<size_t>(uPairCapacity));
}

void CPhysicsWorld::Clear() noexcept
{
  m_oBodies.Clear();
  m_oBroadphase.Clear();
  m_oContactSolver.Clear();
  m_vctBroadphasePairs.clear();
  m_vctContactManifolds.clear();
  m_fAccumulator = 0.0f;
  m_uTotalFixedSteps = 0ull;
  m_oLastStepStats = SPhysicsStepStats{};
}

void CPhysicsWorld::SetConfig(const SPhysicsWorldConfig& _oConfig) noexcept
{
  m_oConfig = SanitizeConfig(_oConfig);
  m_oBroadphase.SetConfig(m_oConfig.m_oBVHConfig);
}

const SPhysicsWorldConfig& CPhysicsWorld::GetConfig() const noexcept
{
  return m_oConfig;
}

void CPhysicsWorld::SetGravity(const core::math::Vec3& _v3Gravity) noexcept
{
  if (IsFiniteVec3(_v3Gravity))
  {
    m_oConfig.m_v3Gravity = _v3Gravity;
  }
}

const core::math::Vec3& CPhysicsWorld::GetGravity() const noexcept
{
  return m_oConfig.m_v3Gravity;
}

void CPhysicsWorld::SetFixedTimeStep(float _fFixedTimeStep) noexcept
{
  if (std::isfinite(_fFixedTimeStep) && (_fFixedTimeStep > 0.0f))
  {
    m_oConfig.m_fFixedTimeStep = _fFixedTimeStep;
  }
}

float CPhysicsWorld::GetFixedTimeStep() const noexcept
{
  return m_oConfig.m_fFixedTimeStep;
}

uint16_t CPhysicsWorld::RegisterConvexHull(const SConvexHull& _oHull)
{
  if (!_oHull.IsValid())
  {
    return kInvalidConvexHullIndex;
  }
  if (m_vctConvexHulls.size() >= static_cast<size_t>(kInvalidConvexHullIndex))
  {
    return kInvalidConvexHullIndex;
  }

  const uint16_t uIndex = static_cast<uint16_t>(m_vctConvexHulls.size());
  m_vctConvexHulls.push_back(_oHull);
  return uIndex;
}

const SConvexHull* CPhysicsWorld::GetConvexHull(uint16_t _uIndex) const noexcept
{
  if ((_uIndex == kInvalidConvexHullIndex) || (_uIndex >= m_vctConvexHulls.size()))
  {
    return nullptr;
  }
  return &m_vctConvexHulls[_uIndex];
}

uint32_t CPhysicsWorld::GetConvexHullCount() const noexcept
{
  return static_cast<uint32_t>(m_vctConvexHulls.size());
}

PhysicsBodyHandle CPhysicsWorld::CreateBody(const SPhysicsBodyDesc& _oDesc)
{
  if (!IsFiniteVec3(_oDesc.m_v3Position) ||
      !IsFiniteQuat(_oDesc.m_qRotation) ||
      (_oDesc.m_qRotation.LengthSquared() <= core::math::kNormalizeEpsilon) ||
      !IsFiniteVec3(_oDesc.m_v3LinearVelocity) ||
      !IsFiniteVec3(_oDesc.m_v3AngularVelocity) ||
      !std::isfinite(_oDesc.m_fGravityScale) ||
      !_oDesc.m_oShape.IsValid() ||
      !_oDesc.m_oMaterial.IsValid())
  {
    return PhysicsBodyHandle::Invalid();
  }

  if ((_oDesc.m_eType == EBodyType::Dynamic) &&
      (!std::isfinite(_oDesc.m_fMass) || (_oDesc.m_fMass <= 0.0f)))
  {
    return PhysicsBodyHandle::Invalid();
  }

  const SConvexHull* pHull = nullptr;
  if (_oDesc.m_oShape.m_eType == EBodyShapeType::ConvexHull)
  {
    pHull = GetConvexHull(_oDesc.m_oShape.m_uConvexHullIndex);
    if (pHull == nullptr)
    {
      return PhysicsBodyHandle::Invalid();
    }
  }

  const core::math::Vec3 v3LocalInvInertia = ComputeLocalInverseInertiaDiagonal(
      _oDesc.m_eType,
      _oDesc.m_oShape,
      _oDesc.m_fMass,
      _oDesc.m_uFlags,
      pHull);

  uint32_t uDenseIndex = 0u;
  const PhysicsBodyHandle hBody = m_oBodies.Allocate(_oDesc, v3LocalInvInertia, &uDenseIndex);
  if (!hBody.IsValid())
  {
    return PhysicsBodyHandle::Invalid();
  }

  if (_oDesc.m_eType == EBodyType::Dynamic)
  {
    m_oBodies.AngularVelocities()[uDenseIndex] =
        ApplyRotationLocks(m_oBodies.AngularVelocities()[uDenseIndex], _oDesc.m_uFlags);
  }

  if ((_oDesc.m_uFlags & EBodyFlags::Enabled) != 0u)
  {
    const core::math::AABB oBounds = ComputeBodyBoundsByDenseIndex(uDenseIndex);
    const ProxyId iProxy = m_oBroadphase.CreateProxy(
        oBounds,
        _oDesc.m_oFilter,
        static_cast<uint64_t>(hBody.Raw()));
    m_oBodies.ProxyIds()[uDenseIndex] = iProxy;
  }

  return hBody;
}

bool CPhysicsWorld::DestroyBody(PhysicsBodyHandle _hBody) noexcept
{
  ProxyId iRemovedProxy = kNullProxy;
  if (!m_oBodies.Free(_hBody, &iRemovedProxy))
  {
    return false;
  }

  if (iRemovedProxy != kNullProxy)
  {
    m_oBroadphase.DestroyProxy(iRemovedProxy);
  }

  return true;
}

bool CPhysicsWorld::IsValidBody(PhysicsBodyHandle _hBody) const noexcept
{
  return m_oBodies.IsValid(_hBody);
}

uint32_t CPhysicsWorld::GetBodyCount() const noexcept
{
  return m_oBodies.Size();
}

bool CPhysicsWorld::SetPosition(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3Position) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3Position) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  const core::math::Vec3 v3Displacement = _v3Position - m_oBodies.Positions()[uDenseIndex];
  m_oBodies.Positions()[uDenseIndex] = _v3Position;
  UpdateBodyProxyByDenseIndex(uDenseIndex, v3Displacement, false);
  return true;
}

bool CPhysicsWorld::GetPosition(
    PhysicsBodyHandle _hBody,
    core::math::Vec3& _rv3OutPosition) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _rv3OutPosition = m_oBodies.Positions()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetRotation(
    PhysicsBodyHandle _hBody,
    const core::math::Quat& _qRotation) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteQuat(_qRotation) ||
      (_qRotation.LengthSquared() <= core::math::kNormalizeEpsilon) ||
      !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  m_oBodies.Rotations()[uDenseIndex] = _qRotation.Normalize();
  UpdateBodyProxyByDenseIndex(uDenseIndex, core::math::Vec3::Zero(), false);
  return true;
}

bool CPhysicsWorld::GetRotation(
    PhysicsBodyHandle _hBody,
    core::math::Quat& _rqOutRotation) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _rqOutRotation = m_oBodies.Rotations()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetPose(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3Position,
    const core::math::Quat& _qRotation) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3Position) ||
      !IsFiniteQuat(_qRotation) ||
      (_qRotation.LengthSquared() <= core::math::kNormalizeEpsilon) ||
      !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  const core::math::Quat qUnit = _qRotation.Normalize();
  m_oBodies.Positions()[uDenseIndex] = _v3Position;
  m_oBodies.Rotations()[uDenseIndex] = qUnit;
  m_oBodies.PrevPositions()[uDenseIndex] = _v3Position;
  m_oBodies.PrevRotations()[uDenseIndex] = qUnit;

  UpdateBodyProxyByDenseIndex(uDenseIndex, core::math::Vec3::Zero(), true);
  return true;
}

bool CPhysicsWorld::GetInterpolatedPose(
    PhysicsBodyHandle _hBody,
    float _fAlpha,
    core::math::Vec3& _rv3OutPosition,
    core::math::Quat& _rqOutRotation) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  const float fClampedAlpha = std::isfinite(_fAlpha)
      ? core::math::Clamp(_fAlpha, 0.0f, 1.0f)
      : 0.0f;

  _rv3OutPosition = core::math::Lerp(
      m_oBodies.PrevPositions()[uDenseIndex],
      m_oBodies.Positions()[uDenseIndex],
      fClampedAlpha);
  _rqOutRotation = core::math::Slerp(
      m_oBodies.PrevRotations()[uDenseIndex],
      m_oBodies.Rotations()[uDenseIndex],
      fClampedAlpha);
  return true;
}

bool CPhysicsWorld::SetLinearVelocity(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3Velocity) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3Velocity) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  if (m_oBodies.BodyTypes()[uDenseIndex] == EBodyType::Static)
  {
    return false;
  }

  m_oBodies.LinearVelocities()[uDenseIndex] = _v3Velocity;
  if (_v3Velocity.LengthSquared() > 0.0f)
  {
    m_oBodies.Flags()[uDenseIndex] &= ~EBodyFlags::Sleeping;
  }
  return true;
}

bool CPhysicsWorld::GetLinearVelocity(
    PhysicsBodyHandle _hBody,
    core::math::Vec3& _rv3OutVelocity) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _rv3OutVelocity = m_oBodies.LinearVelocities()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetAngularVelocity(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3AngularVelocity) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3AngularVelocity) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  if (m_oBodies.BodyTypes()[uDenseIndex] == EBodyType::Static)
  {
    return false;
  }

  const core::math::Vec3 v3Masked =
      ApplyRotationLocks(_v3AngularVelocity, m_oBodies.Flags()[uDenseIndex]);
  m_oBodies.AngularVelocities()[uDenseIndex] = v3Masked;
  if (v3Masked.LengthSquared() > 0.0f)
  {
    m_oBodies.Flags()[uDenseIndex] &= ~EBodyFlags::Sleeping;
  }
  return true;
}

bool CPhysicsWorld::GetAngularVelocity(
    PhysicsBodyHandle _hBody,
    core::math::Vec3& _rv3OutAngularVelocity) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _rv3OutAngularVelocity = m_oBodies.AngularVelocities()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::ApplyForce(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3Force) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3Force) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  if (m_oBodies.BodyTypes()[uDenseIndex] != EBodyType::Dynamic)
  {
    return false;
  }

  m_oBodies.ForceAccumulators()[uDenseIndex] += _v3Force;
  m_oBodies.Flags()[uDenseIndex] &= ~EBodyFlags::Sleeping;
  return true;
}

bool CPhysicsWorld::ApplyTorque(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3Torque) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3Torque) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  if (m_oBodies.BodyTypes()[uDenseIndex] != EBodyType::Dynamic)
  {
    return false;
  }

  m_oBodies.TorqueAccumulators()[uDenseIndex] += _v3Torque;
  m_oBodies.Flags()[uDenseIndex] &= ~EBodyFlags::Sleeping;
  return true;
}

bool CPhysicsWorld::ApplyImpulse(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3Impulse) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3Impulse) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  if (m_oBodies.BodyTypes()[uDenseIndex] != EBodyType::Dynamic)
  {
    return false;
  }

  m_oBodies.LinearVelocities()[uDenseIndex] +=
      _v3Impulse * m_oBodies.InverseMasses()[uDenseIndex];
  m_oBodies.Flags()[uDenseIndex] &= ~EBodyFlags::Sleeping;
  return true;
}

bool CPhysicsWorld::ApplyAngularImpulse(
    PhysicsBodyHandle _hBody,
    const core::math::Vec3& _v3AngularImpulse) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!IsFiniteVec3(_v3AngularImpulse) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  if (m_oBodies.BodyTypes()[uDenseIndex] != EBodyType::Dynamic)
  {
    return false;
  }

  const core::math::Quat qRot = m_oBodies.Rotations()[uDenseIndex];
  const core::math::Vec3 v3LocalImpulse = qRot.Conjugate().Rotate(_v3AngularImpulse);
  const core::math::Vec3 v3WorldDeltaOmega =
      qRot.Rotate(v3LocalImpulse * m_oBodies.LocalInvInertias()[uDenseIndex]);

  m_oBodies.AngularVelocities()[uDenseIndex] = ApplyRotationLocks(
      m_oBodies.AngularVelocities()[uDenseIndex] + v3WorldDeltaOmega,
      m_oBodies.Flags()[uDenseIndex]);
  m_oBodies.Flags()[uDenseIndex] &= ~EBodyFlags::Sleeping;
  return true;
}

bool CPhysicsWorld::ClearForces(PhysicsBodyHandle _hBody) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  m_oBodies.ForceAccumulators()[uDenseIndex] = core::math::Vec3::Zero();
  m_oBodies.TorqueAccumulators()[uDenseIndex] = core::math::Vec3::Zero();
  return true;
}

bool CPhysicsWorld::SetCollisionFilter(
    PhysicsBodyHandle _hBody,
    const CollisionFilter& _oFilter) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  m_oBodies.Filters()[uDenseIndex] = _oFilter;
  const ProxyId iProxy = m_oBodies.ProxyIds()[uDenseIndex];
  if (iProxy != kNullProxy)
  {
    m_oBroadphase.SetProxyFilter(iProxy, _oFilter);
  }
  return true;
}

bool CPhysicsWorld::GetCollisionFilter(
    PhysicsBodyHandle _hBody,
    CollisionFilter& _roOutFilter) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _roOutFilter = m_oBodies.Filters()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetBodyType(
    PhysicsBodyHandle _hBody,
    EBodyType _eType,
    float _fMass) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  if ((_eType == EBodyType::Dynamic) && (!std::isfinite(_fMass) || (_fMass <= 0.0f)))
  {
    return false;
  }

  m_oBodies.BodyTypes()[uDenseIndex] = _eType;
  if (_eType == EBodyType::Dynamic)
  {
    const SBodyShape& rShape = m_oBodies.Shapes()[uDenseIndex];
    const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
        ? GetConvexHull(rShape.m_uConvexHullIndex)
        : nullptr;
    m_oBodies.InverseMasses()[uDenseIndex] = 1.0f / _fMass;
    m_oBodies.LocalInvInertias()[uDenseIndex] = ComputeLocalInverseInertiaDiagonal(
        _eType,
        rShape,
        _fMass,
        m_oBodies.Flags()[uDenseIndex],
        pHull);
  }
  else
  {
    m_oBodies.InverseMasses()[uDenseIndex] = 0.0f;
    m_oBodies.LocalInvInertias()[uDenseIndex] = core::math::Vec3::Zero();
    m_oBodies.ForceAccumulators()[uDenseIndex] = core::math::Vec3::Zero();
    m_oBodies.TorqueAccumulators()[uDenseIndex] = core::math::Vec3::Zero();
    if (_eType == EBodyType::Static)
    {
      m_oBodies.LinearVelocities()[uDenseIndex] = core::math::Vec3::Zero();
      m_oBodies.AngularVelocities()[uDenseIndex] = core::math::Vec3::Zero();
    }
  }

  return true;
}

bool CPhysicsWorld::GetBodyType(PhysicsBodyHandle _hBody, EBodyType& _reOutType) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _reOutType = m_oBodies.BodyTypes()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetBodyEnabled(PhysicsBodyHandle _hBody, bool _bEnabled) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  uint32_t& ruFlags = m_oBodies.Flags()[uDenseIndex];
  const bool bWasEnabled = ((ruFlags & EBodyFlags::Enabled) != 0u);
  if (bWasEnabled == _bEnabled)
  {
    return true;
  }

  if (_bEnabled)
  {
    ruFlags |= ToBodyFlags(EBodyFlags::Enabled);
    if (m_oBodies.ProxyIds()[uDenseIndex] == kNullProxy)
    {
      const core::math::AABB oBounds = ComputeBodyBoundsByDenseIndex(uDenseIndex);
      m_oBodies.ProxyIds()[uDenseIndex] = m_oBroadphase.CreateProxy(
          oBounds,
          m_oBodies.Filters()[uDenseIndex],
          static_cast<uint64_t>(_hBody.Raw()));
    }
  }
  else
  {
    ruFlags &= ~EBodyFlags::Enabled;
    const ProxyId iProxy = m_oBodies.ProxyIds()[uDenseIndex];
    if (iProxy != kNullProxy)
    {
      m_oBroadphase.DestroyProxy(iProxy);
      m_oBodies.ProxyIds()[uDenseIndex] = kNullProxy;
    }
  }

  return true;
}

bool CPhysicsWorld::IsBodyEnabled(PhysicsBodyHandle _hBody) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  return (m_oBodies.Flags()[uDenseIndex] & EBodyFlags::Enabled) != 0u;
}

bool CPhysicsWorld::SetGravityScale(PhysicsBodyHandle _hBody, float _fGravityScale) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!std::isfinite(_fGravityScale) || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  m_oBodies.GravityScales()[uDenseIndex] = _fGravityScale;
  return true;
}

bool CPhysicsWorld::GetGravityScale(
    PhysicsBodyHandle _hBody,
    float& _rfOutGravityScale) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _rfOutGravityScale = m_oBodies.GravityScales()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetMaterial(
    PhysicsBodyHandle _hBody,
    const SPhysicsMaterial& _oMaterial) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!_oMaterial.IsValid() || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  m_oBodies.Materials()[uDenseIndex] = _oMaterial;
  return true;
}

bool CPhysicsWorld::GetMaterial(
    PhysicsBodyHandle _hBody,
    SPhysicsMaterial& _roOutMaterial) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _roOutMaterial = m_oBodies.Materials()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetShape(
    PhysicsBodyHandle _hBody,
    const SBodyShape& _oShape,
    float _fMass) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!_oShape.IsValid() || !m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  const SConvexHull* pHull = nullptr;
  if (_oShape.m_eType == EBodyShapeType::ConvexHull)
  {
    pHull = GetConvexHull(_oShape.m_uConvexHullIndex);
    if (pHull == nullptr)
    {
      return false;
    }
  }

  const EBodyType eType = m_oBodies.BodyTypes()[uDenseIndex];
  if (eType == EBodyType::Dynamic)
  {
    if (!std::isfinite(_fMass) || (_fMass <= 0.0f))
    {
      return false;
    }
    m_oBodies.InverseMasses()[uDenseIndex] = 1.0f / _fMass;
    m_oBodies.LocalInvInertias()[uDenseIndex] = ComputeLocalInverseInertiaDiagonal(
        eType,
        _oShape,
        _fMass,
        m_oBodies.Flags()[uDenseIndex],
        pHull);
  }

  m_oBodies.Shapes()[uDenseIndex] = _oShape;
  UpdateBodyProxyByDenseIndex(uDenseIndex, core::math::Vec3::Zero(), true);
  return true;
}

bool CPhysicsWorld::GetShape(PhysicsBodyHandle _hBody, SBodyShape& _roOutShape) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _roOutShape = m_oBodies.Shapes()[uDenseIndex];
  return true;
}

bool CPhysicsWorld::SetUserEntity(PhysicsBodyHandle _hBody, ecs::Entity _hEntity) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  m_oBodies.Entities()[uDenseIndex] = _hEntity;
  return true;
}

ecs::Entity CPhysicsWorld::GetUserEntity(PhysicsBodyHandle _hBody) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return ecs::Entity::Invalid();
  }

  return m_oBodies.Entities()[uDenseIndex];
}

bool CPhysicsWorld::GetBodyWorldBounds(
    PhysicsBodyHandle _hBody,
    core::math::AABB& _roOutBounds) const noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!m_oBodies.TryGetDenseIndex(_hBody, uDenseIndex))
  {
    return false;
  }

  _roOutBounds = ComputeBodyBoundsByDenseIndex(uDenseIndex);
  return true;
}

uint32_t CPhysicsWorld::Step(float _fFrameDeltaTime)
{
  const float fSafeDt =
      (std::isfinite(_fFrameDeltaTime) && (_fFrameDeltaTime > 0.0f)) ? _fFrameDeltaTime : 0.0f;
  const float fClampedDt = core::math::Min(fSafeDt, m_oConfig.m_fMaxFrameDeltaTime);

  m_fAccumulator += fClampedDt;

  const float fFixedDt = m_oConfig.m_fFixedTimeStep;
  uint32_t uSubSteps = 0u;

  while ((m_fAccumulator >= fFixedDt) && (uSubSteps < m_oConfig.m_uMaxSubSteps))
  {
    StepFixed(fFixedDt);
    m_fAccumulator -= fFixedDt;
    ++uSubSteps;
  }

  // Drop residual time beyond max substeps to prevent spiral-of-death lag buildup.
  if ((uSubSteps == m_oConfig.m_uMaxSubSteps) && (m_fAccumulator >= fFixedDt))
  {
    m_fAccumulator = 0.0f;
  }

  m_oLastStepStats.m_uSubStepsExecuted = uSubSteps;
  m_oLastStepStats.m_fInterpolationAlpha = GetInterpolationAlpha();
  return uSubSteps;
}

void CPhysicsWorld::StepFixed(float _fFixedDt)
{
  if (!std::isfinite(_fFixedDt) || (_fFixedDt <= 0.0f))
  {
    return;
  }

  const uint32_t uCount = m_oBodies.Size();
  core::math::Vec3* pPositions = m_oBodies.Positions();
  core::math::Quat* pRotations = m_oBodies.Rotations();
  core::math::Vec3* pPrevPositions = m_oBodies.PrevPositions();
  core::math::Quat* pPrevRotations = m_oBodies.PrevRotations();
  core::math::Vec3* pLinVels = m_oBodies.LinearVelocities();
  core::math::Vec3* pAngVels = m_oBodies.AngularVelocities();
  core::math::Vec3* pForces = m_oBodies.ForceAccumulators();
  core::math::Vec3* pTorques = m_oBodies.TorqueAccumulators();
  const float* pInvMasses = m_oBodies.InverseMasses();
  const core::math::Vec3* pLocalInvInertias = m_oBodies.LocalInvInertias();
  const float* pGravityScales = m_oBodies.GravityScales();
  const SPhysicsMaterial* pMaterials = m_oBodies.Materials();
  const EBodyType* pBodyTypes = m_oBodies.BodyTypes();
  const uint32_t* pFlags = m_oBodies.Flags();

  uint32_t uActiveCount = 0u;
  uint32_t uDynamicCount = 0u;

  // 1 & 2. Snapshot previous poses, integrate external forces/torques/gravity/damping into
  //        velocities, and clear per-step accumulators.
  for (uint32_t uI = 0u; uI < uCount; ++uI)
  {
    pPrevPositions[uI] = pPositions[uI];
    pPrevRotations[uI] = pRotations[uI];

    const uint32_t uBodyFlags = pFlags[uI];
    if ((uBodyFlags & EBodyFlags::Enabled) != 0u)
    {
      ++uActiveCount;

      if (pBodyTypes[uI] == EBodyType::Dynamic)
      {
        ++uDynamicCount;

        if (((uBodyFlags & EBodyFlags::Sleeping) == 0u) && (pInvMasses[uI] > 0.0f))
        {
          core::math::Vec3 v3LinearAccel = pForces[uI] * pInvMasses[uI];
          if ((uBodyFlags & EBodyFlags::UseGravity) != 0u)
          {
            v3LinearAccel += m_oConfig.m_v3Gravity * pGravityScales[uI];
          }

          core::math::Vec3 v3LinVel = pLinVels[uI] + (v3LinearAccel * _fFixedDt);
          const float fLinDamping = pMaterials[uI].m_fLinearDamping;
          if (fLinDamping > 0.0f)
          {
            v3LinVel *= (1.0f / (1.0f + fLinDamping * _fFixedDt));
          }
          pLinVels[uI] = v3LinVel;

          const core::math::Quat qRot = pRotations[uI];
          const core::math::Vec3 v3LocalTorque = qRot.Conjugate().Rotate(pTorques[uI]);
          const core::math::Vec3 v3WorldAngAccel =
              qRot.Rotate(v3LocalTorque * pLocalInvInertias[uI]);

          core::math::Vec3 v3AngVel = pAngVels[uI] + (v3WorldAngAccel * _fFixedDt);
          const float fAngDamping = pMaterials[uI].m_fAngularDamping;
          if (fAngDamping > 0.0f)
          {
            v3AngVel *= (1.0f / (1.0f + fAngDamping * _fFixedDt));
          }
          v3AngVel = ApplyRotationLocks(v3AngVel, uBodyFlags);
          pAngVels[uI] = v3AngVel;
        }
      }
    }

    pForces[uI] = core::math::Vec3::Zero();
    pTorques[uI] = core::math::Vec3::Zero();
  }

  // 3. Broadphase overlap pair gathering + narrowphase contact manifold generation.
  m_oBroadphase.ComputeOverlapPairs(m_vctBroadphasePairs);
  GenerateContactManifolds();

  // 4. Sequential impulse velocity constraint solver (warm start + PGS iterations).
  const SContactSolverConfig oSolverConfig = BuildSolverConfig();
  m_oContactSolver.BuildConstraints(
      m_oBodies,
      m_vctContactManifolds.data(),
      static_cast<uint32_t>(m_vctContactManifolds.size()),
      _fFixedDt,
      oSolverConfig);
  m_oContactSolver.WarmStart(oSolverConfig);
  m_oContactSolver.SolveVelocities(m_oBodies, oSolverConfig);

  // 5. Semi-implicit Euler pose integration from constrained velocities.
  for (uint32_t uI = 0u; uI < uCount; ++uI)
  {
    const uint32_t uBodyFlags = pFlags[uI];
    if (((uBodyFlags & EBodyFlags::Enabled) != 0u) &&
        (pBodyTypes[uI] == EBodyType::Dynamic) &&
        ((uBodyFlags & EBodyFlags::Sleeping) == 0u) &&
        (pInvMasses[uI] > 0.0f))
    {
      pPositions[uI] += pLinVels[uI] * _fFixedDt;

      const core::math::Vec3 v3AngVel = pAngVels[uI];
      if (v3AngVel.LengthSquared() > 0.0f)
      {
        const core::math::Quat qRot = pRotations[uI];
        const core::math::Quat qOmega(v3AngVel.m_fX, v3AngVel.m_fY, v3AngVel.m_fZ, 0.0f);
        const core::math::Quat qDelta = (qOmega * qRot) * (0.5f * _fFixedDt);
        pRotations[uI] = (qRot + qDelta).Normalize();
      }
    }
  }

  // 6. Post-integration NGS position stabilization (eliminates residual penetration > slop).
  m_oContactSolver.SolvePositions(m_oBodies, oSolverConfig);

  // 7. Incremental broadphase proxy updates for moved/rotated dynamic bodies.
  for (uint32_t uI = 0u; uI < uCount; ++uI)
  {
    const uint32_t uBodyFlags = pFlags[uI];
    if (((uBodyFlags & EBodyFlags::Enabled) != 0u) &&
        (pBodyTypes[uI] == EBodyType::Dynamic) &&
        ((uBodyFlags & EBodyFlags::Sleeping) == 0u) &&
        (pInvMasses[uI] > 0.0f))
    {
      const core::math::Vec3 v3Displacement = pPositions[uI] - pPrevPositions[uI];
      UpdateBodyProxyByDenseIndex(uI, v3Displacement, false);
    }
  }

  const SContactSolverStats& rSolverStats = m_oContactSolver.GetLastStats();
  ++m_uTotalFixedSteps;
  m_oLastStepStats.m_uSubStepsExecuted = 1u;
  m_oLastStepStats.m_uActiveBodyCount = uActiveCount;
  m_oLastStepStats.m_uDynamicBodyCount = uDynamicCount;
  m_oLastStepStats.m_uBroadphasePairCount = static_cast<uint32_t>(m_vctBroadphasePairs.size());
  m_oLastStepStats.m_uContactManifoldCount = rSolverStats.m_uManifoldCount;
  m_oLastStepStats.m_uContactPointCount = rSolverStats.m_uContactPointCount;
  m_oLastStepStats.m_uWarmStartedPointCount = rSolverStats.m_uWarmStartedPointCount;
  m_oLastStepStats.m_fMaxPenetration = rSolverStats.m_fMaxPenetration;
  m_oLastStepStats.m_fInterpolationAlpha = GetInterpolationAlpha();
}

void CPhysicsWorld::ResetAccumulator() noexcept
{
  m_fAccumulator = 0.0f;
}

float CPhysicsWorld::GetAccumulator() const noexcept
{
  return m_fAccumulator;
}

float CPhysicsWorld::GetInterpolationAlpha() const noexcept
{
  if (m_oConfig.m_fFixedTimeStep <= 0.0f)
  {
    return 0.0f;
  }
  return core::math::Clamp(m_fAccumulator / m_oConfig.m_fFixedTimeStep, 0.0f, 1.0f);
}

uint64_t CPhysicsWorld::GetTotalFixedSteps() const noexcept
{
  return m_uTotalFixedSteps;
}

const SPhysicsStepStats& CPhysicsWorld::GetLastStepStats() const noexcept
{
  return m_oLastStepStats;
}

void CPhysicsWorld::SyncFromECS(ecs::CRegistry& _rRegistry) noexcept
{
  auto oView = _rRegistry.View<const scene::Transform, const scene::RigidBody>();
  oView.Each(
      [this](
          ecs::Entity,
          const scene::Transform& _rTransform,
          const scene::RigidBody& _rRigidBody) noexcept
      {
        if (!_rRigidBody.m_bSyncFromTransform || !_rRigidBody.m_hBody.IsValid())
        {
          return;
        }

        uint32_t uDenseIndex = 0u;
        if (!m_oBodies.TryGetDenseIndex(_rRigidBody.m_hBody, uDenseIndex))
        {
          return;
        }

        const core::math::Vec3 v3Pos =
            _rTransform.HasParent() ? _rTransform.WorldPosition() : _rTransform.m_v3LocalPosition;
        const core::math::Quat qRot =
            (_rTransform.m_qLocalRotation.LengthSquared() > core::math::kNormalizeEpsilon)
                ? _rTransform.m_qLocalRotation.Normalize()
                : core::math::Quat::Identity();

        const core::math::Vec3 v3Displacement = v3Pos - m_oBodies.Positions()[uDenseIndex];
        m_oBodies.Positions()[uDenseIndex] = v3Pos;
        m_oBodies.Rotations()[uDenseIndex] = qRot;
        UpdateBodyProxyByDenseIndex(uDenseIndex, v3Displacement, false);
      });
}

void CPhysicsWorld::SyncToECS(ecs::CRegistry& _rRegistry, bool _bUseInterpolation) noexcept
{
  const float fAlpha = GetInterpolationAlpha();
  auto oView = _rRegistry.View<scene::Transform, const scene::RigidBody>();
  oView.Each(
      [this, _bUseInterpolation, fAlpha](
          ecs::Entity,
          scene::Transform& _rTransform,
          const scene::RigidBody& _rRigidBody) noexcept
      {
        if (!_rRigidBody.m_bSyncToTransform || !_rRigidBody.m_hBody.IsValid())
        {
          return;
        }

        uint32_t uDenseIndex = 0u;
        if (!m_oBodies.TryGetDenseIndex(_rRigidBody.m_hBody, uDenseIndex))
        {
          return;
        }

        const bool bInterpolate = _bUseInterpolation || _rRigidBody.m_bInterpolate;
        core::math::Vec3 v3Pos = m_oBodies.Positions()[uDenseIndex];
        core::math::Quat qRot = m_oBodies.Rotations()[uDenseIndex];

        if (bInterpolate)
        {
          v3Pos = core::math::Lerp(m_oBodies.PrevPositions()[uDenseIndex], v3Pos, fAlpha);
          qRot = core::math::Slerp(m_oBodies.PrevRotations()[uDenseIndex], qRot, fAlpha);
        }

        scene::CTransformHierarchy::SetLocalPosition(_rTransform, v3Pos);
        scene::CTransformHierarchy::SetLocalRotation(_rTransform, qRot);
      });
}

uint32_t CPhysicsWorld::Update(
    ecs::CRegistry& _rRegistry,
    float _fFrameDeltaTime,
    bool _bUseInterpolation)
{
  SyncFromECS(_rRegistry);
  const uint32_t uSubSteps = Step(_fFrameDeltaTime);
  SyncToECS(_rRegistry, _bUseInterpolation);
  return uSubSteps;
}

// ============================================================================
// Spatial Queries (Raycast & Capsule Sweep, F4-05a)
// ============================================================================

namespace
{

[[nodiscard]] bool BuildNormalizedBVHRay(
    const SRay& _oRay,
    CollisionMask _uLayerMask,
    SRay& _roOutNormalizedRay,
    BVHRayInput& _roOutBVHRay) noexcept
{
  if (!_oRay.IsValid() || (_uLayerMask == kCollisionMaskNone))
  {
    return false;
  }

  const float fLenSq = _oRay.m_v3Direction.LengthSquared();
  if (!std::isfinite(fLenSq) || (fLenSq <= kDegenerateAxisEpsilonSq))
  {
    return false;
  }

  const core::math::Vec3 v3UnitDir = _oRay.m_v3Direction / std::sqrt(fLenSq);
  _roOutNormalizedRay = SRay(_oRay.m_v3Origin, v3UnitDir, _oRay.m_fMaxDistance);

  _roOutBVHRay.m_v3Origin = _oRay.m_v3Origin;
  _roOutBVHRay.m_v3Direction = v3UnitDir;
  _roOutBVHRay.m_fMaxDistance = _oRay.m_fMaxDistance;
  _roOutBVHRay.m_uLayerMask = _uLayerMask;
  return true;
}

[[nodiscard]] bool BuildNormalizedBVHSweep(
    const SCapsuleSweep& _oSweep,
    CollisionMask _uLayerMask,
    SCapsuleSweep& _roOutNormalizedSweep,
    BVHRayInput& _roOutBVHRay,
    core::math::Vec3& _rv3OutHalfExtents) noexcept
{
  if (!_oSweep.IsValid() || (_uLayerMask == kCollisionMaskNone))
  {
    return false;
  }

  core::math::Vec3 v3UnitDir(0.0f, -1.0f, 0.0f);
  if (_oSweep.m_fMaxDistance > 0.0f)
  {
    const float fLenSq = _oSweep.m_v3Direction.LengthSquared();
    if (!std::isfinite(fLenSq) || (fLenSq <= kDegenerateAxisEpsilonSq))
    {
      return false;
    }
    v3UnitDir = _oSweep.m_v3Direction / std::sqrt(fLenSq);
  }
  else
  {
    const float fLenSq = _oSweep.m_v3Direction.LengthSquared();
    if (std::isfinite(fLenSq) && (fLenSq > kDegenerateAxisEpsilonSq))
    {
      v3UnitDir = _oSweep.m_v3Direction / std::sqrt(fLenSq);
    }
  }

  _roOutNormalizedSweep = SCapsuleSweep(
      _oSweep.m_oCapsule,
      v3UnitDir,
      _oSweep.m_fMaxDistance,
      _oSweep.m_fSkinWidth);

  core::math::Vec3 v3Origin;
  _roOutNormalizedSweep.ComputeBroadphaseOriginAndExtents(v3Origin, _rv3OutHalfExtents);

  _roOutBVHRay.m_v3Origin = v3Origin;
  _roOutBVHRay.m_v3Direction = v3UnitDir;
  _roOutBVHRay.m_fMaxDistance = _oSweep.m_fMaxDistance;
  _roOutBVHRay.m_uLayerMask = _uLayerMask;
  return true;
}

template <typename THit>
[[nodiscard]] bool CompareHitDistance(const THit& _rA, const THit& _rB) noexcept
{
  if (_rA.m_fDistance != _rB.m_fDistance)
  {
    return _rA.m_fDistance < _rB.m_fDistance;
  }
  return _rA.m_hBody.Raw() < _rB.m_hBody.Raw();
}

} // namespace

bool CPhysicsWorld::Raycast(
    const SRay& _oRay,
    SRaycastHit& _roOutHit,
    const SQueryFilter& _oFilter) const noexcept
{
  _roOutHit.Reset();

  SRay oNormRay;
  BVHRayInput oBVHRay;
  if (!BuildNormalizedBVHRay(_oRay, _oFilter.m_uLayerMask, oNormRay, oBVHRay))
  {
    return false;
  }

  struct SRaycastClosestContext
  {
    const CPhysicsWorld* m_pWorld;
    SRay m_oRay;
    SQueryFilter m_oFilter;
    SRaycastHit* m_pBestHit;
    float m_fBestDistance;
    bool m_bHasHit;
  };

  SRaycastClosestContext oCtx{
      this,
      oNormRay,
      _oFilter,
      &_roOutHit,
      oNormRay.m_fMaxDistance,
      false};

  m_oBroadphase.QueryRayRaw(
      oBVHRay,
      core::math::Vec3::Zero(),
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rCtx = *static_cast<SRaycastClosestContext*>(_pContext);
        const CPhysicsWorld& rWorld = *rCtx.m_pWorld;

        const PhysicsBodyHandle hBody = rWorld.ResolveProxyBody(_iProxyId);
        uint32_t uDenseIndex = 0u;
        if (!hBody.IsValid() || !rWorld.m_oBodies.TryGetDenseIndex(hBody, uDenseIndex))
        {
          return _fMaxDistance;
        }

        const uint32_t uFlags = rWorld.m_oBodies.Flags()[uDenseIndex];
        const CollisionFilter& rBodyFilter = rWorld.m_oBodies.Filters()[uDenseIndex];
        if (!rCtx.m_oFilter.MatchesBody(hBody, rBodyFilter, uFlags))
        {
          return _fMaxDistance;
        }

        const SBodyShape& rShape = rWorld.m_oBodies.Shapes()[uDenseIndex];
        const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
            ? rWorld.GetConvexHull(rShape.m_uConvexHullIndex)
            : nullptr;

        const SRay oActiveRay(rCtx.m_oRay.m_v3Origin, rCtx.m_oRay.m_v3Direction, _fMaxDistance);
        SRaycastHit oCandidate;
        if (!RaycastBodyShape(
                oActiveRay,
                rShape,
                rWorld.m_oBodies.Positions()[uDenseIndex],
                rWorld.m_oBodies.Rotations()[uDenseIndex],
                pHull,
                oCandidate,
                rCtx.m_oFilter.m_bHitInitialOverlap))
        {
          return _fMaxDistance;
        }

        const bool bBetter =
            !rCtx.m_bHasHit ||
            (oCandidate.m_fDistance < rCtx.m_fBestDistance) ||
            ((oCandidate.m_fDistance == rCtx.m_fBestDistance) &&
             (hBody.Raw() < rCtx.m_pBestHit->m_hBody.Raw()));
        if (!bBetter)
        {
          return _fMaxDistance;
        }

        oCandidate.m_hBody = hBody;
        oCandidate.m_hEntity = rWorld.m_oBodies.Entities()[uDenseIndex];
        oCandidate.m_iProxyId = _iProxyId;
        oCandidate.m_uLayerBits = rBodyFilter.m_uCategoryBits;
        if ((uFlags & EBodyFlags::IsTrigger) != 0u)
        {
          oCandidate.m_uFlags |= kQueryHitFlagTrigger;
        }

        *rCtx.m_pBestHit = oCandidate;
        rCtx.m_fBestDistance = oCandidate.m_fDistance;
        rCtx.m_bHasHit = true;

        return (rCtx.m_fBestDistance <= 0.0f) ? -1.0f : rCtx.m_fBestDistance;
      },
      &oCtx);

  if (oCtx.m_bHasHit)
  {
    _roOutHit.m_fFraction = (oNormRay.m_fMaxDistance > 0.0f)
        ? core::math::Clamp(_roOutHit.m_fDistance / oNormRay.m_fMaxDistance, 0.0f, 1.0f)
        : 0.0f;
  }

  return oCtx.m_bHasHit;
}

bool CPhysicsWorld::RaycastAny(
    const SRay& _oRay,
    const SQueryFilter& _oFilter) const noexcept
{
  SRay oNormRay;
  BVHRayInput oBVHRay;
  if (!BuildNormalizedBVHRay(_oRay, _oFilter.m_uLayerMask, oNormRay, oBVHRay))
  {
    return false;
  }

  struct SRaycastAnyContext
  {
    const CPhysicsWorld* m_pWorld;
    SRay m_oRay;
    SQueryFilter m_oFilter;
    bool m_bHit;
  };

  SRaycastAnyContext oCtx{this, oNormRay, _oFilter, false};

  m_oBroadphase.QueryRayRaw(
      oBVHRay,
      core::math::Vec3::Zero(),
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rCtx = *static_cast<SRaycastAnyContext*>(_pContext);
        const CPhysicsWorld& rWorld = *rCtx.m_pWorld;

        const PhysicsBodyHandle hBody = rWorld.ResolveProxyBody(_iProxyId);
        uint32_t uDenseIndex = 0u;
        if (!hBody.IsValid() || !rWorld.m_oBodies.TryGetDenseIndex(hBody, uDenseIndex))
        {
          return _fMaxDistance;
        }

        const uint32_t uFlags = rWorld.m_oBodies.Flags()[uDenseIndex];
        const CollisionFilter& rBodyFilter = rWorld.m_oBodies.Filters()[uDenseIndex];
        if (!rCtx.m_oFilter.MatchesBody(hBody, rBodyFilter, uFlags))
        {
          return _fMaxDistance;
        }

        const SBodyShape& rShape = rWorld.m_oBodies.Shapes()[uDenseIndex];
        const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
            ? rWorld.GetConvexHull(rShape.m_uConvexHullIndex)
            : nullptr;

        SRaycastHit oHit;
        if (RaycastBodyShape(
                rCtx.m_oRay,
                rShape,
                rWorld.m_oBodies.Positions()[uDenseIndex],
                rWorld.m_oBodies.Rotations()[uDenseIndex],
                pHull,
                oHit,
                rCtx.m_oFilter.m_bHitInitialOverlap))
        {
          rCtx.m_bHit = true;
          return -1.0f;
        }

        return _fMaxDistance;
      },
      &oCtx);

  return oCtx.m_bHit;
}

uint32_t CPhysicsWorld::RaycastAllRaw(
    const SRay& _oRay,
    RaycastHitCallbackFn _pfncCallback,
    void* _pUserContext,
    const SQueryFilter& _oFilter) const noexcept
{
  if (_pfncCallback == nullptr)
  {
    return 0u;
  }

  SRay oNormRay;
  BVHRayInput oBVHRay;
  if (!BuildNormalizedBVHRay(_oRay, _oFilter.m_uLayerMask, oNormRay, oBVHRay))
  {
    return 0u;
  }

  struct SRaycastAllContext
  {
    const CPhysicsWorld* m_pWorld;
    SRay m_oRay;
    SQueryFilter m_oFilter;
    RaycastHitCallbackFn m_pfncCallback;
    void* m_pUserContext;
    uint32_t m_uHitCount;
  };

  SRaycastAllContext oCtx{this, oNormRay, _oFilter, _pfncCallback, _pUserContext, 0u};

  m_oBroadphase.QueryRayRaw(
      oBVHRay,
      core::math::Vec3::Zero(),
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rCtx = *static_cast<SRaycastAllContext*>(_pContext);
        const CPhysicsWorld& rWorld = *rCtx.m_pWorld;

        const PhysicsBodyHandle hBody = rWorld.ResolveProxyBody(_iProxyId);
        uint32_t uDenseIndex = 0u;
        if (!hBody.IsValid() || !rWorld.m_oBodies.TryGetDenseIndex(hBody, uDenseIndex))
        {
          return _fMaxDistance;
        }

        const uint32_t uFlags = rWorld.m_oBodies.Flags()[uDenseIndex];
        const CollisionFilter& rBodyFilter = rWorld.m_oBodies.Filters()[uDenseIndex];
        if (!rCtx.m_oFilter.MatchesBody(hBody, rBodyFilter, uFlags))
        {
          return _fMaxDistance;
        }

        const SBodyShape& rShape = rWorld.m_oBodies.Shapes()[uDenseIndex];
        const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
            ? rWorld.GetConvexHull(rShape.m_uConvexHullIndex)
            : nullptr;

        SRaycastHit oHit;
        if (!RaycastBodyShape(
                rCtx.m_oRay,
                rShape,
                rWorld.m_oBodies.Positions()[uDenseIndex],
                rWorld.m_oBodies.Rotations()[uDenseIndex],
                pHull,
                oHit,
                rCtx.m_oFilter.m_bHitInitialOverlap))
        {
          return _fMaxDistance;
        }

        oHit.m_hBody = hBody;
        oHit.m_hEntity = rWorld.m_oBodies.Entities()[uDenseIndex];
        oHit.m_iProxyId = _iProxyId;
        oHit.m_uLayerBits = rBodyFilter.m_uCategoryBits;
        if ((uFlags & EBodyFlags::IsTrigger) != 0u)
        {
          oHit.m_uFlags |= kQueryHitFlagTrigger;
        }

        ++rCtx.m_uHitCount;
        if (!rCtx.m_pfncCallback(oHit, rCtx.m_pUserContext))
        {
          return -1.0f;
        }

        return _fMaxDistance;
      },
      &oCtx);

  return oCtx.m_uHitCount;
}

uint32_t CPhysicsWorld::RaycastAll(
    const SRay& _oRay,
    SRaycastHit* _pOutHits,
    uint32_t _uMaxHits,
    const SQueryFilter& _oFilter,
    bool _bSortByDistance) const noexcept
{
  if ((_pOutHits == nullptr) || (_uMaxHits == 0u))
  {
    return 0u;
  }

  struct SSpanCollectContext
  {
    SRaycastHit* m_pData;
    uint32_t m_uCapacity;
    uint32_t m_uCount;
    bool m_bSortByDistance;
  };

  SSpanCollectContext oCtx{
      _pOutHits,
      _uMaxHits,
      0u,
      _bSortByDistance};

  (void)RaycastAllRaw(
      _oRay,
      [](const SRaycastHit& _oHit, void* _pContext) noexcept -> bool
      {
        auto& rCtx = *static_cast<SSpanCollectContext*>(_pContext);
        if (rCtx.m_uCount < rCtx.m_uCapacity)
        {
          rCtx.m_pData[rCtx.m_uCount++] = _oHit;
          if (!rCtx.m_bSortByDistance && (rCtx.m_uCount >= rCtx.m_uCapacity))
          {
            return false;
          }
          return true;
        }

        // Maintain closest K hits in-place when sorted output exceeds span capacity.
        uint32_t uWorstIdx = 0u;
        for (uint32_t uI = 1u; uI < rCtx.m_uCapacity; ++uI)
        {
          if (CompareHitDistance(rCtx.m_pData[uWorstIdx], rCtx.m_pData[uI]))
          {
            uWorstIdx = uI;
          }
        }
        if (CompareHitDistance(_oHit, rCtx.m_pData[uWorstIdx]))
        {
          rCtx.m_pData[uWorstIdx] = _oHit;
        }
        return true;
      },
      &oCtx,
      _oFilter);

  if (_bSortByDistance && (oCtx.m_uCount > 1u))
  {
    std::sort(
        oCtx.m_pData,
        oCtx.m_pData + oCtx.m_uCount,
        CompareHitDistance<SRaycastHit>);
  }

  return oCtx.m_uCount;
}

void CPhysicsWorld::RaycastAll(
    const SRay& _oRay,
    std::vector<SRaycastHit>& _vctOutHits,
    const SQueryFilter& _oFilter,
    bool _bSortByDistance) const
{
  _vctOutHits.clear();

  (void)RaycastAllRaw(
      _oRay,
      [](const SRaycastHit& _oHit, void* _pContext) noexcept -> bool
      {
        auto* pOut = static_cast<std::vector<SRaycastHit>*>(_pContext);
        pOut->push_back(_oHit);
        return true;
      },
      &_vctOutHits,
      _oFilter);

  if (_bSortByDistance && (_vctOutHits.size() > 1u))
  {
    std::sort(
        _vctOutHits.begin(),
        _vctOutHits.end(),
        CompareHitDistance<SRaycastHit>);
  }
}

uint32_t CPhysicsWorld::RaycastBatch(
    const SRay* _pRays,
    SRaycastHit* _pOutHits,
    uint32_t _uCount,
    const SQueryFilter& _oFilter,
    uint8_t* _pOutHitFlags) const noexcept
{
  if ((_pRays == nullptr) || (_pOutHits == nullptr) || (_uCount == 0u))
  {
    return 0u;
  }

  uint32_t uHitCount = 0u;
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const bool bHit = Raycast(_pRays[uIdx], _pOutHits[uIdx], _oFilter);
    if (_pOutHitFlags != nullptr)
    {
      _pOutHitFlags[uIdx] = bHit ? 1u : 0u;
    }
    if (bHit)
    {
      ++uHitCount;
    }
  }
  return uHitCount;
}

uint32_t CPhysicsWorld::RaycastBatch(
    const SRay* _pRays,
    SRaycastHit* _pOutHits,
    uint32_t _uCount,
    core::jobs::CJobSystem& _rJobSystem,
    const SQueryFilter& _oFilter,
    uint8_t* _pOutHitFlags,
    uint32_t _uBatchSize) const noexcept
{
  if ((_pRays == nullptr) || (_pOutHits == nullptr) || (_uCount == 0u))
  {
    return 0u;
  }

  const uint32_t uEffectiveBatch = (_uBatchSize == 0u) ? 1u : _uBatchSize;
  if (!_rJobSystem.IsInitialized() ||
      _rJobSystem.IsSingleThreaded() ||
      (_uCount <= uEffectiveBatch))
  {
    return RaycastBatch(_pRays, _pOutHits, _uCount, _oFilter, _pOutHitFlags);
  }

  std::atomic<uint32_t> oTotalHits{0u};
  _rJobSystem.ParallelFor(
      _uCount,
      uEffectiveBatch,
      [this, _pRays, _pOutHits, _oFilter, _pOutHitFlags, &oTotalHits](
          uint32_t _uBegin,
          uint32_t _uEnd) noexcept
      {
        uint32_t uLocalHits = 0u;
        for (uint32_t uIdx = _uBegin; uIdx < _uEnd; ++uIdx)
        {
          const bool bHit = Raycast(_pRays[uIdx], _pOutHits[uIdx], _oFilter);
          if (_pOutHitFlags != nullptr)
          {
            _pOutHitFlags[uIdx] = bHit ? 1u : 0u;
          }
          if (bHit)
          {
            ++uLocalHits;
          }
        }
        if (uLocalHits > 0u)
        {
          oTotalHits.fetch_add(uLocalHits, std::memory_order_relaxed);
        }
      });

  return oTotalHits.load(std::memory_order_relaxed);
}

bool CPhysicsWorld::SweepCapsule(
    const SCapsuleSweep& _oSweep,
    SSweepHit& _roOutHit,
    const SQueryFilter& _oFilter) const noexcept
{
  _roOutHit.Reset();

  SCapsuleSweep oNormSweep;
  BVHRayInput oBVHRay;
  core::math::Vec3 v3HalfExtents;
  if (!BuildNormalizedBVHSweep(
          _oSweep,
          _oFilter.m_uLayerMask,
          oNormSweep,
          oBVHRay,
          v3HalfExtents))
  {
    return false;
  }

  struct SSweepClosestContext
  {
    const CPhysicsWorld* m_pWorld;
    SCapsuleSweep m_oSweep;
    SQueryFilter m_oFilter;
    SSweepHit* m_pBestHit;
    float m_fBestDistance;
    bool m_bHasHit;
  };

  SSweepClosestContext oCtx{
      this,
      oNormSweep,
      _oFilter,
      &_roOutHit,
      oNormSweep.m_fMaxDistance,
      false};

  m_oBroadphase.QueryRayRaw(
      oBVHRay,
      v3HalfExtents,
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rCtx = *static_cast<SSweepClosestContext*>(_pContext);
        const CPhysicsWorld& rWorld = *rCtx.m_pWorld;

        const PhysicsBodyHandle hBody = rWorld.ResolveProxyBody(_iProxyId);
        uint32_t uDenseIndex = 0u;
        if (!hBody.IsValid() || !rWorld.m_oBodies.TryGetDenseIndex(hBody, uDenseIndex))
        {
          return _fMaxDistance;
        }

        const uint32_t uFlags = rWorld.m_oBodies.Flags()[uDenseIndex];
        const CollisionFilter& rBodyFilter = rWorld.m_oBodies.Filters()[uDenseIndex];
        if (!rCtx.m_oFilter.MatchesBody(hBody, rBodyFilter, uFlags))
        {
          return _fMaxDistance;
        }

        const SBodyShape& rShape = rWorld.m_oBodies.Shapes()[uDenseIndex];
        const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
            ? rWorld.GetConvexHull(rShape.m_uConvexHullIndex)
            : nullptr;

        const SCapsuleSweep oActiveSweep(
            rCtx.m_oSweep.m_oCapsule,
            rCtx.m_oSweep.m_v3Direction,
            _fMaxDistance,
            rCtx.m_oSweep.m_fSkinWidth);
        SSweepHit oCandidate;
        if (!SweepCapsuleBodyShape(
                oActiveSweep,
                rShape,
                rWorld.m_oBodies.Positions()[uDenseIndex],
                rWorld.m_oBodies.Rotations()[uDenseIndex],
                pHull,
                oCandidate,
                rCtx.m_oFilter.m_bHitInitialOverlap))
        {
          return _fMaxDistance;
        }

        const bool bBetter =
            !rCtx.m_bHasHit ||
            (oCandidate.m_fDistance < rCtx.m_fBestDistance) ||
            ((oCandidate.m_fDistance == rCtx.m_fBestDistance) &&
             (hBody.Raw() < rCtx.m_pBestHit->m_hBody.Raw()));
        if (!bBetter)
        {
          return _fMaxDistance;
        }

        oCandidate.m_hBody = hBody;
        oCandidate.m_hEntity = rWorld.m_oBodies.Entities()[uDenseIndex];
        oCandidate.m_iProxyId = _iProxyId;
        oCandidate.m_uLayerBits = rBodyFilter.m_uCategoryBits;
        if ((uFlags & EBodyFlags::IsTrigger) != 0u)
        {
          oCandidate.m_uFlags |= kQueryHitFlagTrigger;
        }

        *rCtx.m_pBestHit = oCandidate;
        rCtx.m_fBestDistance = oCandidate.m_fDistance;
        rCtx.m_bHasHit = true;

        return (rCtx.m_fBestDistance <= 0.0f) ? -1.0f : rCtx.m_fBestDistance;
      },
      &oCtx);

  if (oCtx.m_bHasHit)
  {
    _roOutHit.m_fFraction = (oNormSweep.m_fMaxDistance > 0.0f)
        ? core::math::Clamp(_roOutHit.m_fDistance / oNormSweep.m_fMaxDistance, 0.0f, 1.0f)
        : 0.0f;
  }

  return oCtx.m_bHasHit;
}

bool CPhysicsWorld::SweepCapsuleAny(
    const SCapsuleSweep& _oSweep,
    const SQueryFilter& _oFilter) const noexcept
{
  SCapsuleSweep oNormSweep;
  BVHRayInput oBVHRay;
  core::math::Vec3 v3HalfExtents;
  if (!BuildNormalizedBVHSweep(
          _oSweep,
          _oFilter.m_uLayerMask,
          oNormSweep,
          oBVHRay,
          v3HalfExtents))
  {
    return false;
  }

  struct SSweepAnyContext
  {
    const CPhysicsWorld* m_pWorld;
    SCapsuleSweep m_oSweep;
    SQueryFilter m_oFilter;
    bool m_bHit;
  };

  SSweepAnyContext oCtx{this, oNormSweep, _oFilter, false};

  m_oBroadphase.QueryRayRaw(
      oBVHRay,
      v3HalfExtents,
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rCtx = *static_cast<SSweepAnyContext*>(_pContext);
        const CPhysicsWorld& rWorld = *rCtx.m_pWorld;

        const PhysicsBodyHandle hBody = rWorld.ResolveProxyBody(_iProxyId);
        uint32_t uDenseIndex = 0u;
        if (!hBody.IsValid() || !rWorld.m_oBodies.TryGetDenseIndex(hBody, uDenseIndex))
        {
          return _fMaxDistance;
        }

        const uint32_t uFlags = rWorld.m_oBodies.Flags()[uDenseIndex];
        const CollisionFilter& rBodyFilter = rWorld.m_oBodies.Filters()[uDenseIndex];
        if (!rCtx.m_oFilter.MatchesBody(hBody, rBodyFilter, uFlags))
        {
          return _fMaxDistance;
        }

        const SBodyShape& rShape = rWorld.m_oBodies.Shapes()[uDenseIndex];
        const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
            ? rWorld.GetConvexHull(rShape.m_uConvexHullIndex)
            : nullptr;

        SSweepHit oHit;
        if (SweepCapsuleBodyShape(
                rCtx.m_oSweep,
                rShape,
                rWorld.m_oBodies.Positions()[uDenseIndex],
                rWorld.m_oBodies.Rotations()[uDenseIndex],
                pHull,
                oHit,
                rCtx.m_oFilter.m_bHitInitialOverlap))
        {
          rCtx.m_bHit = true;
          return -1.0f;
        }

        return _fMaxDistance;
      },
      &oCtx);

  return oCtx.m_bHit;
}

uint32_t CPhysicsWorld::SweepCapsuleAllRaw(
    const SCapsuleSweep& _oSweep,
    SweepHitCallbackFn _pfncCallback,
    void* _pUserContext,
    const SQueryFilter& _oFilter) const noexcept
{
  if (_pfncCallback == nullptr)
  {
    return 0u;
  }

  SCapsuleSweep oNormSweep;
  BVHRayInput oBVHRay;
  core::math::Vec3 v3HalfExtents;
  if (!BuildNormalizedBVHSweep(
          _oSweep,
          _oFilter.m_uLayerMask,
          oNormSweep,
          oBVHRay,
          v3HalfExtents))
  {
    return 0u;
  }

  struct SSweepAllContext
  {
    const CPhysicsWorld* m_pWorld;
    SCapsuleSweep m_oSweep;
    SQueryFilter m_oFilter;
    SweepHitCallbackFn m_pfncCallback;
    void* m_pUserContext;
    uint32_t m_uHitCount;
  };

  SSweepAllContext oCtx{this, oNormSweep, _oFilter, _pfncCallback, _pUserContext, 0u};

  m_oBroadphase.QueryRayRaw(
      oBVHRay,
      v3HalfExtents,
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rCtx = *static_cast<SSweepAllContext*>(_pContext);
        const CPhysicsWorld& rWorld = *rCtx.m_pWorld;

        const PhysicsBodyHandle hBody = rWorld.ResolveProxyBody(_iProxyId);
        uint32_t uDenseIndex = 0u;
        if (!hBody.IsValid() || !rWorld.m_oBodies.TryGetDenseIndex(hBody, uDenseIndex))
        {
          return _fMaxDistance;
        }

        const uint32_t uFlags = rWorld.m_oBodies.Flags()[uDenseIndex];
        const CollisionFilter& rBodyFilter = rWorld.m_oBodies.Filters()[uDenseIndex];
        if (!rCtx.m_oFilter.MatchesBody(hBody, rBodyFilter, uFlags))
        {
          return _fMaxDistance;
        }

        const SBodyShape& rShape = rWorld.m_oBodies.Shapes()[uDenseIndex];
        const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
            ? rWorld.GetConvexHull(rShape.m_uConvexHullIndex)
            : nullptr;

        SSweepHit oHit;
        if (!SweepCapsuleBodyShape(
                rCtx.m_oSweep,
                rShape,
                rWorld.m_oBodies.Positions()[uDenseIndex],
                rWorld.m_oBodies.Rotations()[uDenseIndex],
                pHull,
                oHit,
                rCtx.m_oFilter.m_bHitInitialOverlap))
        {
          return _fMaxDistance;
        }

        oHit.m_hBody = hBody;
        oHit.m_hEntity = rWorld.m_oBodies.Entities()[uDenseIndex];
        oHit.m_iProxyId = _iProxyId;
        oHit.m_uLayerBits = rBodyFilter.m_uCategoryBits;
        if ((uFlags & EBodyFlags::IsTrigger) != 0u)
        {
          oHit.m_uFlags |= kQueryHitFlagTrigger;
        }

        ++rCtx.m_uHitCount;
        if (!rCtx.m_pfncCallback(oHit, rCtx.m_pUserContext))
        {
          return -1.0f;
        }

        return _fMaxDistance;
      },
      &oCtx);

  return oCtx.m_uHitCount;
}

uint32_t CPhysicsWorld::SweepCapsuleAll(
    const SCapsuleSweep& _oSweep,
    SSweepHit* _pOutHits,
    uint32_t _uMaxHits,
    const SQueryFilter& _oFilter,
    bool _bSortByDistance) const noexcept
{
  if ((_pOutHits == nullptr) || (_uMaxHits == 0u))
  {
    return 0u;
  }

  struct SSpanCollectContext
  {
    SSweepHit* m_pData;
    uint32_t m_uCapacity;
    uint32_t m_uCount;
    bool m_bSortByDistance;
  };

  SSpanCollectContext oCtx{
      _pOutHits,
      _uMaxHits,
      0u,
      _bSortByDistance};

  (void)SweepCapsuleAllRaw(
      _oSweep,
      [](const SSweepHit& _oHit, void* _pContext) noexcept -> bool
      {
        auto& rCtx = *static_cast<SSpanCollectContext*>(_pContext);
        if (rCtx.m_uCount < rCtx.m_uCapacity)
        {
          rCtx.m_pData[rCtx.m_uCount++] = _oHit;
          if (!rCtx.m_bSortByDistance && (rCtx.m_uCount >= rCtx.m_uCapacity))
          {
            return false;
          }
          return true;
        }

        uint32_t uWorstIdx = 0u;
        for (uint32_t uI = 1u; uI < rCtx.m_uCapacity; ++uI)
        {
          if (CompareHitDistance(rCtx.m_pData[uWorstIdx], rCtx.m_pData[uI]))
          {
            uWorstIdx = uI;
          }
        }
        if (CompareHitDistance(_oHit, rCtx.m_pData[uWorstIdx]))
        {
          rCtx.m_pData[uWorstIdx] = _oHit;
        }
        return true;
      },
      &oCtx,
      _oFilter);

  if (_bSortByDistance && (oCtx.m_uCount > 1u))
  {
    std::sort(
        oCtx.m_pData,
        oCtx.m_pData + oCtx.m_uCount,
        CompareHitDistance<SSweepHit>);
  }

  return oCtx.m_uCount;
}

void CPhysicsWorld::SweepCapsuleAll(
    const SCapsuleSweep& _oSweep,
    std::vector<SSweepHit>& _vctOutHits,
    const SQueryFilter& _oFilter,
    bool _bSortByDistance) const
{
  _vctOutHits.clear();

  (void)SweepCapsuleAllRaw(
      _oSweep,
      [](const SSweepHit& _oHit, void* _pContext) noexcept -> bool
      {
        auto* pOut = static_cast<std::vector<SSweepHit>*>(_pContext);
        pOut->push_back(_oHit);
        return true;
      },
      &_vctOutHits,
      _oFilter);

  if (_bSortByDistance && (_vctOutHits.size() > 1u))
  {
    std::sort(
        _vctOutHits.begin(),
        _vctOutHits.end(),
        CompareHitDistance<SSweepHit>);
  }
}

const CDynamicBVH& CPhysicsWorld::GetBroadphase() const noexcept
{
  return m_oBroadphase;
}

const CRigidBodyPool& CPhysicsWorld::GetBodyPool() const noexcept
{
  return m_oBodies;
}

CRigidBodyPool& CPhysicsWorld::GetBodyPool() noexcept
{
  return m_oBodies;
}

const std::vector<BVHOverlapPair>& CPhysicsWorld::GetBroadphasePairs() const noexcept
{
  return m_vctBroadphasePairs;
}

const std::vector<SBodyContactManifold>& CPhysicsWorld::GetContactManifolds() const noexcept
{
  return m_vctContactManifolds;
}

const CContactSolver& CPhysicsWorld::GetContactSolver() const noexcept
{
  return m_oContactSolver;
}

SContactSolverConfig CPhysicsWorld::BuildSolverConfig() const noexcept
{
  SContactSolverConfig oSolver;
  oSolver.m_uVelocityIterations = m_oConfig.m_uVelocitySolverIterations;
  oSolver.m_uPositionIterations = m_oConfig.m_uPositionSolverIterations;
  oSolver.m_fBaumgarteBeta = m_oConfig.m_fBaumgarteBeta;
  oSolver.m_fPenetrationSlop = m_oConfig.m_fPenetrationSlop;
  oSolver.m_fRestitutionVelocityThreshold = m_oConfig.m_fRestitutionVelocityThreshold;
  oSolver.m_fMaxDepenetrationVelocity = m_oConfig.m_fMaxDepenetrationVelocity;
  oSolver.m_fPositionSteeringFactor = m_oConfig.m_fPositionSteeringFactor;
  oSolver.m_fMaxPositionCorrection = m_oConfig.m_fMaxPositionCorrection;
  oSolver.m_fWarmStartFactor = m_oConfig.m_fWarmStartFactor;
  oSolver.m_bEnableWarmStarting = m_oConfig.m_bEnableWarmStarting;
  return oSolver;
}

PhysicsBodyHandle CPhysicsWorld::ResolveProxyBody(ProxyId _iProxyId) const noexcept
{
  if (!m_oBroadphase.IsValidProxy(_iProxyId))
  {
    return PhysicsBodyHandle::Invalid();
  }

  const uint64_t uRaw = m_oBroadphase.GetProxyUserData(_iProxyId);
  const PhysicsBodyHandle hBody = PhysicsBodyHandle::FromRaw(static_cast<uint32_t>(uRaw));
  return m_oBodies.IsValid(hBody) ? hBody : PhysicsBodyHandle::Invalid();
}

void CPhysicsWorld::UpdateBodyProxyByDenseIndex(
    uint32_t _uDenseIndex,
    const core::math::Vec3& _v3Displacement,
    bool _bForceReinsert) noexcept
{
  const ProxyId iProxy = m_oBodies.ProxyIds()[_uDenseIndex];
  if (iProxy == kNullProxy)
  {
    return;
  }

  const core::math::AABB oBounds = ComputeBodyBoundsByDenseIndex(_uDenseIndex);
  m_oBroadphase.UpdateProxy(iProxy, oBounds, _v3Displacement, _bForceReinsert);
}

core::math::AABB CPhysicsWorld::ComputeBodyBoundsByDenseIndex(
    uint32_t _uDenseIndex) const noexcept
{
  const SBodyShape& rShape = m_oBodies.Shapes()[_uDenseIndex];
  const SConvexHull* pHull = (rShape.m_eType == EBodyShapeType::ConvexHull)
      ? GetConvexHull(rShape.m_uConvexHullIndex)
      : nullptr;
  return ComputeBodyWorldBounds(
      rShape,
      m_oBodies.Positions()[_uDenseIndex],
      m_oBodies.Rotations()[_uDenseIndex],
      pHull);
}

void CPhysicsWorld::GenerateContactManifolds()
{
  m_vctContactManifolds.clear();
  if (m_vctBroadphasePairs.empty())
  {
    return;
  }

  const core::math::Vec3* pPositions = m_oBodies.Positions();
  const core::math::Quat* pRotations = m_oBodies.Rotations();
  const core::math::Vec3* pLinVels = m_oBodies.LinearVelocities();
  const core::math::Vec3* pAngVels = m_oBodies.AngularVelocities();
  const float* pInvMasses = m_oBodies.InverseMasses();
  const SBodyShape* pShapes = m_oBodies.Shapes();
  const SPhysicsMaterial* pMaterials = m_oBodies.Materials();
  const EBodyType* pBodyTypes = m_oBodies.BodyTypes();
  uint32_t* pFlags = m_oBodies.Flags();

  for (const BVHOverlapPair& rPair : m_vctBroadphasePairs)
  {
    PhysicsBodyHandle hA = ResolveProxyBody(rPair.m_iProxyA);
    PhysicsBodyHandle hB = ResolveProxyBody(rPair.m_iProxyB);
    if (!hA.IsValid() || !hB.IsValid() || (hA == hB))
    {
      continue;
    }

    if (hB.Raw() < hA.Raw())
    {
      std::swap(hA, hB);
    }

    uint32_t uDenseA = 0u;
    uint32_t uDenseB = 0u;
    if (!m_oBodies.TryGetDenseIndex(hA, uDenseA) || !m_oBodies.TryGetDenseIndex(hB, uDenseB))
    {
      continue;
    }

    uint32_t uFlagsA = pFlags[uDenseA];
    uint32_t uFlagsB = pFlags[uDenseB];
    if (((uFlagsA & EBodyFlags::Enabled) == 0u) || ((uFlagsB & EBodyFlags::Enabled) == 0u))
    {
      continue;
    }
    if (((uFlagsA & EBodyFlags::IsTrigger) != 0u) || ((uFlagsB & EBodyFlags::IsTrigger) != 0u))
    {
      continue;
    }

    const EBodyType eTypeA = pBodyTypes[uDenseA];
    const EBodyType eTypeB = pBodyTypes[uDenseB];
    const bool bMovingA =
        ((eTypeA == EBodyType::Dynamic) && ((uFlagsA & EBodyFlags::Sleeping) == 0u)) ||
        ((eTypeA == EBodyType::Kinematic) &&
         ((pLinVels[uDenseA].LengthSquared() > 0.0f) ||
          (pAngVels[uDenseA].LengthSquared() > 0.0f)));
    const bool bMovingB =
        ((eTypeB == EBodyType::Dynamic) && ((uFlagsB & EBodyFlags::Sleeping) == 0u)) ||
        ((eTypeB == EBodyType::Kinematic) &&
         ((pLinVels[uDenseB].LengthSquared() > 0.0f) ||
          (pAngVels[uDenseB].LengthSquared() > 0.0f)));

    // Wake sleeping dynamic bodies when touched by an active moving body.
    if ((eTypeA == EBodyType::Dynamic) && ((uFlagsA & EBodyFlags::Sleeping) != 0u) && bMovingB)
    {
      uFlagsA &= ~EBodyFlags::Sleeping;
      pFlags[uDenseA] = uFlagsA;
    }
    if ((eTypeB == EBodyType::Dynamic) && ((uFlagsB & EBodyFlags::Sleeping) != 0u) && bMovingA)
    {
      uFlagsB &= ~EBodyFlags::Sleeping;
      pFlags[uDenseB] = uFlagsB;
    }

    const bool bActiveDynA =
        (eTypeA == EBodyType::Dynamic) &&
        ((uFlagsA & EBodyFlags::Sleeping) == 0u) &&
        (pInvMasses[uDenseA] > 0.0f);
    const bool bActiveDynB =
        (eTypeB == EBodyType::Dynamic) &&
        ((uFlagsB & EBodyFlags::Sleeping) == 0u) &&
        (pInvMasses[uDenseB] > 0.0f);
    if (!bActiveDynA && !bActiveDynB)
    {
      continue;
    }

    const SBodyShape& rShapeA = pShapes[uDenseA];
    const SBodyShape& rShapeB = pShapes[uDenseB];
    const SConvexHull* pHullA = (rShapeA.m_eType == EBodyShapeType::ConvexHull)
        ? GetConvexHull(rShapeA.m_uConvexHullIndex)
        : nullptr;
    const SConvexHull* pHullB = (rShapeB.m_eType == EBodyShapeType::ConvexHull)
        ? GetConvexHull(rShapeB.m_uConvexHullIndex)
        : nullptr;

    SContactManifold oManifold;
    if (!GenerateBodyShapeManifold(
            rShapeA,
            pPositions[uDenseA],
            pRotations[uDenseA],
            pHullA,
            rShapeB,
            pPositions[uDenseB],
            pRotations[uDenseB],
            pHullB,
            oManifold))
    {
      continue;
    }

    SBodyContactManifold oBodyManifold;
    oBodyManifold.m_oManifold = oManifold;
    oBodyManifold.m_uPairKey = MakeBodyPairKey(hA, hB);
    oBodyManifold.m_hBodyA = hA;
    oBodyManifold.m_hBodyB = hB;
    oBodyManifold.m_uDenseIndexA = uDenseA;
    oBodyManifold.m_uDenseIndexB = uDenseB;
    oBodyManifold.m_fCombinedFriction = CombineFriction(
        pMaterials[uDenseA].m_fFriction,
        pMaterials[uDenseB].m_fFriction);
    oBodyManifold.m_fCombinedRestitution = CombineRestitution(
        pMaterials[uDenseA].m_fRestitution,
        pMaterials[uDenseB].m_fRestitution);

    m_vctContactManifolds.push_back(oBodyManifold);
  }

  std::sort(
      m_vctContactManifolds.begin(),
      m_vctContactManifolds.end(),
      [](const SBodyContactManifold& _rA, const SBodyContactManifold& _rB) noexcept
      {
        return _rA.m_uPairKey < _rB.m_uPairKey;
      });
}

} // namespace physics
