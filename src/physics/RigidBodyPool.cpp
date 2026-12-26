#include "physics/RigidBodyPool.h"

#include "core/math/MathCommon.h"

#include <cmath>

namespace physics
{

void CRigidBodyPool::Reserve(uint32_t _uCapacity)
{
  const uint32_t uClamped = (_uCapacity > kMaxBodies) ? kMaxBodies : _uCapacity;

  m_vctSparseToDense.reserve(uClamped);
  m_vctGenerations.reserve(uClamped);
  m_vctFreeSlots.reserve(uClamped);

  m_vctDenseHandles.reserve(uClamped);
  m_vctPositions.reserve(uClamped);
  m_vctRotations.reserve(uClamped);
  m_vctPrevPositions.reserve(uClamped);
  m_vctPrevRotations.reserve(uClamped);
  m_vctLinearVelocities.reserve(uClamped);
  m_vctAngularVelocities.reserve(uClamped);
  m_vctForceAccumulators.reserve(uClamped);
  m_vctTorqueAccumulators.reserve(uClamped);

  m_vctInverseMasses.reserve(uClamped);
  m_vctLocalInvInertias.reserve(uClamped);
  m_vctGravityScales.reserve(uClamped);

  m_vctShapes.reserve(uClamped);
  m_vctMaterials.reserve(uClamped);
  m_vctFilters.reserve(uClamped);
  m_vctProxyIds.reserve(uClamped);
  m_vctEntities.reserve(uClamped);
  m_vctBodyTypes.reserve(uClamped);
  m_vctFlags.reserve(uClamped);
}

void CRigidBodyPool::Clear() noexcept
{
  // Advance generation for every live body and return its slot to the free-list.
  // m_vctFreeSlots capacity is maintained >= m_vctGenerations.size() during Allocate(),
  // so push_back here never allocates.
  for (const PhysicsBodyHandle hBody : m_vctDenseHandles)
  {
    const uint32_t uSlot = hBody.Index();
    m_vctSparseToDense[uSlot] = core::containers::kInvalidSparseIndex;
    m_vctGenerations[uSlot] = core::containers::NextGeneration(m_vctGenerations[uSlot]);
    m_vctFreeSlots.push_back(uSlot);
  }

  m_vctDenseHandles.clear();
  m_vctPositions.clear();
  m_vctRotations.clear();
  m_vctPrevPositions.clear();
  m_vctPrevRotations.clear();
  m_vctLinearVelocities.clear();
  m_vctAngularVelocities.clear();
  m_vctForceAccumulators.clear();
  m_vctTorqueAccumulators.clear();

  m_vctInverseMasses.clear();
  m_vctLocalInvInertias.clear();
  m_vctGravityScales.clear();

  m_vctShapes.clear();
  m_vctMaterials.clear();
  m_vctFilters.clear();
  m_vctProxyIds.clear();
  m_vctEntities.clear();
  m_vctBodyTypes.clear();
  m_vctFlags.clear();
}

PhysicsBodyHandle CRigidBodyPool::Allocate(
    const SPhysicsBodyDesc& _oDesc,
    const core::math::Vec3& _v3LocalInvInertia,
    uint32_t* _pOutDenseIndex)
{
  uint32_t uSlot = 0u;
  uint16_t uGeneration = core::containers::kMinValidHandleGeneration;

  if (!m_vctFreeSlots.empty())
  {
    uSlot = m_vctFreeSlots.back();
    m_vctFreeSlots.pop_back();
    uGeneration = m_vctGenerations[uSlot];
  }
  else
  {
    if (m_vctGenerations.size() >= kMaxBodies)
    {
      if (_pOutDenseIndex != nullptr)
      {
        *_pOutDenseIndex = core::containers::kInvalidSparseIndex;
      }
      return PhysicsBodyHandle::Invalid();
    }

    uSlot = static_cast<uint32_t>(m_vctGenerations.size());
    uGeneration = core::containers::kMinValidHandleGeneration;
    m_vctSparseToDense.push_back(core::containers::kInvalidSparseIndex);
    m_vctGenerations.push_back(uGeneration);

    // Pre-reserve free-list capacity so Free() and Clear() never allocate memory.
    if (m_vctFreeSlots.capacity() < m_vctGenerations.size())
    {
      const size_t uTargetCapacity =
          (m_vctGenerations.capacity() > kMaxBodies)
              ? static_cast<size_t>(kMaxBodies)
              : m_vctGenerations.capacity();
      m_vctFreeSlots.reserve(uTargetCapacity);
    }
  }

  const uint32_t uDenseIndex = static_cast<uint32_t>(m_vctDenseHandles.size());
  const PhysicsBodyHandle hBody =
      PhysicsBodyHandle::FromParts(uSlot, static_cast<uint32_t>(uGeneration));
  m_vctSparseToDense[uSlot] = uDenseIndex;

  const core::math::Quat qUnitRot =
      (_oDesc.m_qRotation.LengthSquared() > core::math::kNormalizeEpsilon)
          ? _oDesc.m_qRotation.Normalize()
          : core::math::Quat::Identity();

  const bool bIsDynamic = (_oDesc.m_eType == EBodyType::Dynamic);
  const bool bIsStatic = (_oDesc.m_eType == EBodyType::Static);
  const float fInvMass =
      (bIsDynamic && std::isfinite(_oDesc.m_fMass) && (_oDesc.m_fMass > 0.0f))
          ? (1.0f / _oDesc.m_fMass)
          : 0.0f;

  m_vctDenseHandles.push_back(hBody);
  m_vctPositions.push_back(_oDesc.m_v3Position);
  m_vctRotations.push_back(qUnitRot);
  m_vctPrevPositions.push_back(_oDesc.m_v3Position);
  m_vctPrevRotations.push_back(qUnitRot);
  m_vctLinearVelocities.push_back(bIsStatic ? core::math::Vec3::Zero() : _oDesc.m_v3LinearVelocity);
  m_vctAngularVelocities.push_back(
      bIsStatic ? core::math::Vec3::Zero() : _oDesc.m_v3AngularVelocity);
  m_vctForceAccumulators.push_back(core::math::Vec3::Zero());
  m_vctTorqueAccumulators.push_back(core::math::Vec3::Zero());

  m_vctInverseMasses.push_back(fInvMass);
  m_vctLocalInvInertias.push_back(bIsDynamic ? _v3LocalInvInertia : core::math::Vec3::Zero());
  m_vctGravityScales.push_back(_oDesc.m_fGravityScale);

  m_vctShapes.push_back(_oDesc.m_oShape);
  m_vctMaterials.push_back(_oDesc.m_oMaterial);
  m_vctFilters.push_back(_oDesc.m_oFilter);
  m_vctProxyIds.push_back(kNullProxy);
  m_vctEntities.push_back(_oDesc.m_hEntity);
  m_vctBodyTypes.push_back(_oDesc.m_eType);
  m_vctFlags.push_back(_oDesc.m_uFlags);

  if (_pOutDenseIndex != nullptr)
  {
    *_pOutDenseIndex = uDenseIndex;
  }

  return hBody;
}

bool CRigidBodyPool::Free(PhysicsBodyHandle _hBody, ProxyId* _pOutRemovedProxy) noexcept
{
  uint32_t uDenseIndex = 0u;
  if (!TryGetDenseIndex(_hBody, uDenseIndex))
  {
    if (_pOutRemovedProxy != nullptr)
    {
      *_pOutRemovedProxy = kNullProxy;
    }
    return false;
  }

  if (_pOutRemovedProxy != nullptr)
  {
    *_pOutRemovedProxy = m_vctProxyIds[uDenseIndex];
  }

  const uint32_t uLastDense = static_cast<uint32_t>(m_vctDenseHandles.size()) - 1u;
  if (uDenseIndex != uLastDense)
  {
    const PhysicsBodyHandle hMovedHandle = m_vctDenseHandles[uLastDense];

    m_vctDenseHandles[uDenseIndex] = hMovedHandle;
    m_vctPositions[uDenseIndex] = m_vctPositions[uLastDense];
    m_vctRotations[uDenseIndex] = m_vctRotations[uLastDense];
    m_vctPrevPositions[uDenseIndex] = m_vctPrevPositions[uLastDense];
    m_vctPrevRotations[uDenseIndex] = m_vctPrevRotations[uLastDense];
    m_vctLinearVelocities[uDenseIndex] = m_vctLinearVelocities[uLastDense];
    m_vctAngularVelocities[uDenseIndex] = m_vctAngularVelocities[uLastDense];
    m_vctForceAccumulators[uDenseIndex] = m_vctForceAccumulators[uLastDense];
    m_vctTorqueAccumulators[uDenseIndex] = m_vctTorqueAccumulators[uLastDense];

    m_vctInverseMasses[uDenseIndex] = m_vctInverseMasses[uLastDense];
    m_vctLocalInvInertias[uDenseIndex] = m_vctLocalInvInertias[uLastDense];
    m_vctGravityScales[uDenseIndex] = m_vctGravityScales[uLastDense];

    m_vctShapes[uDenseIndex] = m_vctShapes[uLastDense];
    m_vctMaterials[uDenseIndex] = m_vctMaterials[uLastDense];
    m_vctFilters[uDenseIndex] = m_vctFilters[uLastDense];
    m_vctProxyIds[uDenseIndex] = m_vctProxyIds[uLastDense];
    m_vctEntities[uDenseIndex] = m_vctEntities[uLastDense];
    m_vctBodyTypes[uDenseIndex] = m_vctBodyTypes[uLastDense];
    m_vctFlags[uDenseIndex] = m_vctFlags[uLastDense];

    m_vctSparseToDense[hMovedHandle.Index()] = uDenseIndex;
  }

  m_vctDenseHandles.pop_back();
  m_vctPositions.pop_back();
  m_vctRotations.pop_back();
  m_vctPrevPositions.pop_back();
  m_vctPrevRotations.pop_back();
  m_vctLinearVelocities.pop_back();
  m_vctAngularVelocities.pop_back();
  m_vctForceAccumulators.pop_back();
  m_vctTorqueAccumulators.pop_back();

  m_vctInverseMasses.pop_back();
  m_vctLocalInvInertias.pop_back();
  m_vctGravityScales.pop_back();

  m_vctShapes.pop_back();
  m_vctMaterials.pop_back();
  m_vctFilters.pop_back();
  m_vctProxyIds.pop_back();
  m_vctEntities.pop_back();
  m_vctBodyTypes.pop_back();
  m_vctFlags.pop_back();

  const uint32_t uSlot = _hBody.Index();
  m_vctSparseToDense[uSlot] = core::containers::kInvalidSparseIndex;
  m_vctGenerations[uSlot] = core::containers::NextGeneration(m_vctGenerations[uSlot]);
  m_vctFreeSlots.push_back(uSlot);

  return true;
}

bool CRigidBodyPool::IsValid(PhysicsBodyHandle _hBody) const noexcept
{
  uint32_t uUnusedDense = 0u;
  return TryGetDenseIndex(_hBody, uUnusedDense);
}

bool CRigidBodyPool::TryGetDenseIndex(
    PhysicsBodyHandle _hBody,
    uint32_t& _ruOutDenseIndex) const noexcept
{
  if (!_hBody.IsValid())
  {
    return false;
  }

  const uint32_t uSlot = _hBody.Index();
  if (uSlot >= m_vctGenerations.size())
  {
    return false;
  }

  if (static_cast<uint32_t>(m_vctGenerations[uSlot]) != _hBody.Generation())
  {
    return false;
  }

  const uint32_t uDenseIndex = m_vctSparseToDense[uSlot];
  if (uDenseIndex >= m_vctDenseHandles.size())
  {
    return false;
  }

  _ruOutDenseIndex = uDenseIndex;
  return true;
}

PhysicsBodyHandle CRigidBodyPool::GetHandleAt(uint32_t _uDenseIndex) const noexcept
{
  if (_uDenseIndex >= m_vctDenseHandles.size())
  {
    return PhysicsBodyHandle::Invalid();
  }
  return m_vctDenseHandles[_uDenseIndex];
}

uint32_t CRigidBodyPool::Size() const noexcept
{
  return static_cast<uint32_t>(m_vctDenseHandles.size());
}

uint32_t CRigidBodyPool::Capacity() const noexcept
{
  return static_cast<uint32_t>(m_vctDenseHandles.capacity());
}

bool CRigidBodyPool::IsEmpty() const noexcept
{
  return m_vctDenseHandles.empty();
}

uint32_t CRigidBodyPool::FreeSlotCount() const noexcept
{
  return static_cast<uint32_t>(m_vctFreeSlots.size());
}

const PhysicsBodyHandle* CRigidBodyPool::DenseHandles() const noexcept
{
  return m_vctDenseHandles.data();
}

core::math::Vec3* CRigidBodyPool::Positions() noexcept
{
  return m_vctPositions.data();
}

const core::math::Vec3* CRigidBodyPool::Positions() const noexcept
{
  return m_vctPositions.data();
}

core::math::Quat* CRigidBodyPool::Rotations() noexcept
{
  return m_vctRotations.data();
}

const core::math::Quat* CRigidBodyPool::Rotations() const noexcept
{
  return m_vctRotations.data();
}

core::math::Vec3* CRigidBodyPool::PrevPositions() noexcept
{
  return m_vctPrevPositions.data();
}

const core::math::Vec3* CRigidBodyPool::PrevPositions() const noexcept
{
  return m_vctPrevPositions.data();
}

core::math::Quat* CRigidBodyPool::PrevRotations() noexcept
{
  return m_vctPrevRotations.data();
}

const core::math::Quat* CRigidBodyPool::PrevRotations() const noexcept
{
  return m_vctPrevRotations.data();
}

core::math::Vec3* CRigidBodyPool::LinearVelocities() noexcept
{
  return m_vctLinearVelocities.data();
}

const core::math::Vec3* CRigidBodyPool::LinearVelocities() const noexcept
{
  return m_vctLinearVelocities.data();
}

core::math::Vec3* CRigidBodyPool::AngularVelocities() noexcept
{
  return m_vctAngularVelocities.data();
}

const core::math::Vec3* CRigidBodyPool::AngularVelocities() const noexcept
{
  return m_vctAngularVelocities.data();
}

core::math::Vec3* CRigidBodyPool::ForceAccumulators() noexcept
{
  return m_vctForceAccumulators.data();
}

const core::math::Vec3* CRigidBodyPool::ForceAccumulators() const noexcept
{
  return m_vctForceAccumulators.data();
}

core::math::Vec3* CRigidBodyPool::TorqueAccumulators() noexcept
{
  return m_vctTorqueAccumulators.data();
}

const core::math::Vec3* CRigidBodyPool::TorqueAccumulators() const noexcept
{
  return m_vctTorqueAccumulators.data();
}

float* CRigidBodyPool::InverseMasses() noexcept
{
  return m_vctInverseMasses.data();
}

const float* CRigidBodyPool::InverseMasses() const noexcept
{
  return m_vctInverseMasses.data();
}

core::math::Vec3* CRigidBodyPool::LocalInvInertias() noexcept
{
  return m_vctLocalInvInertias.data();
}

const core::math::Vec3* CRigidBodyPool::LocalInvInertias() const noexcept
{
  return m_vctLocalInvInertias.data();
}

float* CRigidBodyPool::GravityScales() noexcept
{
  return m_vctGravityScales.data();
}

const float* CRigidBodyPool::GravityScales() const noexcept
{
  return m_vctGravityScales.data();
}

SBodyShape* CRigidBodyPool::Shapes() noexcept
{
  return m_vctShapes.data();
}

const SBodyShape* CRigidBodyPool::Shapes() const noexcept
{
  return m_vctShapes.data();
}

SPhysicsMaterial* CRigidBodyPool::Materials() noexcept
{
  return m_vctMaterials.data();
}

const SPhysicsMaterial* CRigidBodyPool::Materials() const noexcept
{
  return m_vctMaterials.data();
}

CollisionFilter* CRigidBodyPool::Filters() noexcept
{
  return m_vctFilters.data();
}

const CollisionFilter* CRigidBodyPool::Filters() const noexcept
{
  return m_vctFilters.data();
}

ProxyId* CRigidBodyPool::ProxyIds() noexcept
{
  return m_vctProxyIds.data();
}

const ProxyId* CRigidBodyPool::ProxyIds() const noexcept
{
  return m_vctProxyIds.data();
}

ecs::Entity* CRigidBodyPool::Entities() noexcept
{
  return m_vctEntities.data();
}

const ecs::Entity* CRigidBodyPool::Entities() const noexcept
{
  return m_vctEntities.data();
}

EBodyType* CRigidBodyPool::BodyTypes() noexcept
{
  return m_vctBodyTypes.data();
}

const EBodyType* CRigidBodyPool::BodyTypes() const noexcept
{
  return m_vctBodyTypes.data();
}

uint32_t* CRigidBodyPool::Flags() noexcept
{
  return m_vctFlags.data();
}

const uint32_t* CRigidBodyPool::Flags() const noexcept
{
  return m_vctFlags.data();
}

} // namespace physics
