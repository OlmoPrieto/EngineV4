#pragma once

#include "core/containers/Handle.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Entity.h"
#include "physics/CollisionLayer.h"
#include "physics/DynamicBVH.h"
#include "physics/PhysicsBody.h"

#include <cstdint>
#include <vector>

namespace physics
{

// Structure-of-Arrays (SoA) rigid body storage indexed by 32-bit generational PhysicsBodyHandle.
//
// Memory & lookup architecture:
// - Sparse-to-dense table (m_vctSparseToDense, m_vctGenerations, m_vctFreeSlots): O(1) handle
//   validation and resolution with deterministic use-after-free detection via 12-bit generations.
// - Synchronized dense SoA channels [0 .. Size() - 1]: O(1) swap-and-pop removal across all
//   arrays and linear, cache-friendly traversal for integration (F4-04a), sequential impulse
//   solving (F4-04b), and spatial queries (F4-05a).
// - Ownership: CRigidBodyPool owns all per-body simulation data; non-copyable, noexcept-movable.
//   Reserve() preallocates every channel so simulation loops perform zero heap allocations.
class CRigidBodyPool
{
public:
  static constexpr uint32_t kMaxBodies = core::containers::kMaxHandleSlots;

  CRigidBodyPool() noexcept = default;
  ~CRigidBodyPool() noexcept = default;

  CRigidBodyPool(const CRigidBodyPool&) = delete;
  CRigidBodyPool& operator=(const CRigidBodyPool&) = delete;

  CRigidBodyPool(CRigidBodyPool&&) noexcept = default;
  CRigidBodyPool& operator=(CRigidBodyPool&&) noexcept = default;

  // Preallocates all dense SoA channels and sparse lookup tables for at least _uCapacity bodies.
  void Reserve(uint32_t _uCapacity);

  // Destroys all live bodies, advances generations of occupied slots so existing handles become
  // stale immediately, and preserves all reserved vector capacities.
  void Clear() noexcept;

  // Allocates a new rigid body slot initialized from _oDesc and _v3LocalInvInertia.
  // Returns PhysicsBodyHandle::Invalid() if kMaxBodies would be exceeded.
  [[nodiscard]] PhysicsBodyHandle Allocate(
      const SPhysicsBodyDesc& _oDesc,
      const core::math::Vec3& _v3LocalInvInertia,
      uint32_t* _pOutDenseIndex = nullptr);

  // Frees _hBody in O(1) via synchronized swap-and-pop across all SoA channels and advances
  // the slot generation. Optionally returns the removed body's BVH ProxyId via _pOutRemovedProxy.
  bool Free(PhysicsBodyHandle _hBody, ProxyId* _pOutRemovedProxy = nullptr) noexcept;

  // O(1) generational validation and sparse -> dense resolution.
  [[nodiscard]] bool IsValid(PhysicsBodyHandle _hBody) const noexcept;
  [[nodiscard]] bool TryGetDenseIndex(
      PhysicsBodyHandle _hBody,
      uint32_t& _ruOutDenseIndex) const noexcept;
  [[nodiscard]] PhysicsBodyHandle GetHandleAt(uint32_t _uDenseIndex) const noexcept;

  [[nodiscard]] uint32_t Size() const noexcept;
  [[nodiscard]] uint32_t Capacity() const noexcept;
  [[nodiscard]] bool IsEmpty() const noexcept;
  [[nodiscard]] uint32_t FreeSlotCount() const noexcept;

  // --- Direct contiguous SoA channel accessors (for linear DOD passes & solver F4-04b) ---
  // Note: dense indices may change when Free() performs swap-and-pop.

  [[nodiscard]] const PhysicsBodyHandle* DenseHandles() const noexcept;

  [[nodiscard]] core::math::Vec3* Positions() noexcept;
  [[nodiscard]] const core::math::Vec3* Positions() const noexcept;

  [[nodiscard]] core::math::Quat* Rotations() noexcept;
  [[nodiscard]] const core::math::Quat* Rotations() const noexcept;

  [[nodiscard]] core::math::Vec3* PrevPositions() noexcept;
  [[nodiscard]] const core::math::Vec3* PrevPositions() const noexcept;

  [[nodiscard]] core::math::Quat* PrevRotations() noexcept;
  [[nodiscard]] const core::math::Quat* PrevRotations() const noexcept;

  [[nodiscard]] core::math::Vec3* LinearVelocities() noexcept;
  [[nodiscard]] const core::math::Vec3* LinearVelocities() const noexcept;

  [[nodiscard]] core::math::Vec3* AngularVelocities() noexcept;
  [[nodiscard]] const core::math::Vec3* AngularVelocities() const noexcept;

  [[nodiscard]] core::math::Vec3* ForceAccumulators() noexcept;
  [[nodiscard]] const core::math::Vec3* ForceAccumulators() const noexcept;

  [[nodiscard]] core::math::Vec3* TorqueAccumulators() noexcept;
  [[nodiscard]] const core::math::Vec3* TorqueAccumulators() const noexcept;

  [[nodiscard]] float* InverseMasses() noexcept;
  [[nodiscard]] const float* InverseMasses() const noexcept;

  [[nodiscard]] core::math::Vec3* LocalInvInertias() noexcept;
  [[nodiscard]] const core::math::Vec3* LocalInvInertias() const noexcept;

  [[nodiscard]] float* GravityScales() noexcept;
  [[nodiscard]] const float* GravityScales() const noexcept;

  [[nodiscard]] SBodyShape* Shapes() noexcept;
  [[nodiscard]] const SBodyShape* Shapes() const noexcept;

  [[nodiscard]] SPhysicsMaterial* Materials() noexcept;
  [[nodiscard]] const SPhysicsMaterial* Materials() const noexcept;

  [[nodiscard]] CollisionFilter* Filters() noexcept;
  [[nodiscard]] const CollisionFilter* Filters() const noexcept;

  [[nodiscard]] ProxyId* ProxyIds() noexcept;
  [[nodiscard]] const ProxyId* ProxyIds() const noexcept;

  [[nodiscard]] ecs::Entity* Entities() noexcept;
  [[nodiscard]] const ecs::Entity* Entities() const noexcept;

  [[nodiscard]] EBodyType* BodyTypes() noexcept;
  [[nodiscard]] const EBodyType* BodyTypes() const noexcept;

  [[nodiscard]] uint32_t* Flags() noexcept;
  [[nodiscard]] const uint32_t* Flags() const noexcept;

private:
  // Sparse handle-resolution tables.
  std::vector<uint32_t> m_vctSparseToDense;
  std::vector<uint16_t> m_vctGenerations;
  std::vector<uint32_t> m_vctFreeSlots;

  // Synchronized dense SoA channels (length == Size()).
  std::vector<PhysicsBodyHandle> m_vctDenseHandles;

  // Hot kinematic & integration state.
  std::vector<core::math::Vec3> m_vctPositions;
  std::vector<core::math::Quat> m_vctRotations;
  std::vector<core::math::Vec3> m_vctPrevPositions;
  std::vector<core::math::Quat> m_vctPrevRotations;
  std::vector<core::math::Vec3> m_vctLinearVelocities;
  std::vector<core::math::Vec3> m_vctAngularVelocities;
  std::vector<core::math::Vec3> m_vctForceAccumulators;
  std::vector<core::math::Vec3> m_vctTorqueAccumulators;

  // Mass & inertia properties (hot in F4-04b sequential impulse solver).
  std::vector<float> m_vctInverseMasses;
  std::vector<core::math::Vec3> m_vctLocalInvInertias;
  std::vector<float> m_vctGravityScales;

  // Collider, filtering, broadphase & ECS linkage metadata.
  std::vector<SBodyShape> m_vctShapes;
  std::vector<SPhysicsMaterial> m_vctMaterials;
  std::vector<CollisionFilter> m_vctFilters;
  std::vector<ProxyId> m_vctProxyIds;
  std::vector<ecs::Entity> m_vctEntities;
  std::vector<EBodyType> m_vctBodyTypes;
  std::vector<uint32_t> m_vctFlags;
};

using RigidBodyPool = CRigidBodyPool;

} // namespace physics
