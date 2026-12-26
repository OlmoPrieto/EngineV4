#pragma once

#include "ecs/ComponentReflection.h"
#include "ecs/Entity.h"
#include "ecs/SparseSet.h"
#include "ecs/View.h"

#include <cstdint>
#include <initializer_list>
#include <type_traits>
#include <vector>

namespace ecs
{

// Central DOD Entity-Component registry managing generational Entity lifetimes,
// heterogeneous CSparseSet<TComponent> storage pools, and RTTI-free reflection metadata.
//
// Ownership & lifetime rules:
// - Owns all registered component pools via flat SparseSetOps function tables (zero virtuals).
// - Non-copyable; move-constructible and move-assignable (noexcept).
// - Destroying an entity removes all of its components in O(P_registered) and advances its
//   12-bit slot generation (4095 -> 1, skipping 0) so stale Entity handles fail IsAlive()
//   and Has()/TryGet() deterministically.
class CRegistry
{
public:
  static constexpr uint32_t kMaxEntities = ecs::kMaxEntities;

  CRegistry() noexcept = default;
  ~CRegistry() noexcept;

  CRegistry(const CRegistry&) = delete;
  CRegistry& operator=(const CRegistry&) = delete;

  CRegistry(CRegistry&& _oOther) noexcept;
  CRegistry& operator=(CRegistry&& _oOther) noexcept;

  // ---------------------------------------------------------------------------
  // Entity Lifecycle
  // ---------------------------------------------------------------------------

  // Preallocates entity slot tables and free-list storage up to _uCapacity (clamped to kMaxEntities).
  void ReserveEntities(uint32_t _uCapacity);

  // Creates a new live Entity, recycling a free slot in O(1) when available.
  // Returns Entity::Invalid() if kMaxEntities (1,048,576) would be exceeded.
  [[nodiscard]] Entity CreateEntity();

  // Destroys _hEntity, removes all attached components across registered pools,
  // advances the slot generation, and recycles the slot index.
  // Returns false if _hEntity is invalid, dead, or stale.
  bool DestroyEntity(Entity _hEntity) noexcept;

  [[nodiscard]] bool IsAlive(Entity _hEntity) const noexcept;
  [[nodiscard]] uint32_t AliveCount() const noexcept;
  [[nodiscard]] uint32_t EntitySlotCapacity() const noexcept;

  // Populates _rOutEntities with all currently alive entities in deterministic slot order.
  void GetAliveEntities(std::vector<Entity>& _rOutEntities) const;

  // Destroys all components and live entities, advances generations of all allocated slots
  // to invalidate existing Entity handles, and retains reserved vector capacities.
  void Clear() noexcept;

  // ---------------------------------------------------------------------------
  // Component Registration & Reflection (RTTI-free)
  // ---------------------------------------------------------------------------

  // Explicitly registers TComponent with human-readable name and optional field descriptors.
  // Safe to call multiple times or after TComponent was implicitly auto-registered by Emplace
  // (updates the stored name and field list).
  template <typename TComponent>
  const ComponentDescriptor& RegisterComponent(
      const char* _szName,
      std::initializer_list<FieldDescriptor> _oFields = {});

  template <typename TComponent>
  [[nodiscard]] const ComponentDescriptor* GetComponentDescriptor() const noexcept;

  [[nodiscard]] const ComponentDescriptor* GetComponentDescriptor(
      ComponentTypeId _uTypeId) const noexcept;

  [[nodiscard]] const std::vector<ComponentDescriptor>& GetRegisteredComponents() const noexcept;

  // Type-erased component queries by ComponentTypeId for Inspector (F3-03) and Serializer (F3-04).
  [[nodiscard]] bool HasById(Entity _hEntity, ComponentTypeId _uTypeId) const noexcept;
  [[nodiscard]] void* TryGetRawById(Entity _hEntity, ComponentTypeId _uTypeId) noexcept;
  [[nodiscard]] const void* TryGetRawById(Entity _hEntity, ComponentTypeId _uTypeId) const noexcept;
  bool RemoveById(Entity _hEntity, ComponentTypeId _uTypeId) noexcept;

  // ---------------------------------------------------------------------------
  // Typed Component Operations
  // ---------------------------------------------------------------------------

  // Preallocates sparse and dense capacity for TComponent (auto-registering if needed).
  template <typename TComponent>
  void ReserveComponent(uint32_t _uEntityCapacity, uint32_t _uComponentCapacity);

  // Constructs or replaces TComponent on a live _hEntity in O(1).
  // Auto-registers TComponent with default metadata if not previously registered.
  // Caller must pass a live _hEntity (IsAlive(_hEntity) == true).
  template <typename TComponent, typename... TArgs>
  TComponent& Emplace(Entity _hEntity, TArgs&&... _oArgs);

  template <typename TComponent, typename... TArgs>
  TComponent& AddOrReplace(Entity _hEntity, TArgs&&... _oArgs);

  // Removes TComponent from _hEntity in O(1). Returns false if _hEntity is dead or lacks TComponent.
  template <typename TComponent>
  bool Remove(Entity _hEntity) noexcept;

  template <typename TComponent>
  [[nodiscard]] bool Has(Entity _hEntity) const noexcept;

  template <typename... TComponents>
  [[nodiscard]] bool HasAll(Entity _hEntity) const noexcept;

  template <typename TComponent>
  [[nodiscard]] TComponent* TryGet(Entity _hEntity) noexcept;

  template <typename TComponent>
  [[nodiscard]] const TComponent* TryGet(Entity _hEntity) const noexcept;

  // Direct unchecked access (caller must guarantee Has<TComponent>(_hEntity) is true).
  template <typename TComponent>
  [[nodiscard]] TComponent& Get(Entity _hEntity) noexcept;

  template <typename TComponent>
  [[nodiscard]] const TComponent& Get(Entity _hEntity) const noexcept;

  template <typename TComponent>
  [[nodiscard]] CSparseSet<TComponent>* TryGetPool() noexcept;

  template <typename TComponent>
  [[nodiscard]] const CSparseSet<TComponent>* TryGetPool() const noexcept;

  // ---------------------------------------------------------------------------
  // Multi-Component Views
  // ---------------------------------------------------------------------------

  // Canonical UpperCamelCase view factory (supports T and const T component arguments).
  template <typename... TComponents>
  [[nodiscard]] CView<TComponents...> View() noexcept;

  template <typename... TComponents>
  [[nodiscard]] CView<const std::remove_const_t<TComponents>...> View() const noexcept;

  // Lowercase compatibility wrapper matching PLAN.md specification (view<A, B>()).
  template <typename... TComponents>
  [[nodiscard]] CView<TComponents...> view() noexcept;

  template <typename... TComponents>
  [[nodiscard]] CView<const std::remove_const_t<TComponents>...> view() const noexcept;

private:
  struct PoolEntry
  {
    void* m_pPool = nullptr;
    SparseSetOps m_oOps{};
    uint32_t m_uDescriptorIndex = 0xFFFFFFFFu;
  };

  template <typename TComponent>
  CSparseSet<TComponent>& EnsurePool(const char* _szFallbackName);

  std::vector<uint16_t> m_vctGenerations;
  std::vector<uint8_t> m_vctAliveFlags;
  std::vector<uint32_t> m_vctFreeSlots;
  uint32_t m_uAliveCount = 0u;

  // Direct O(1) lookup table indexed by ComponentTypeId.
  std::vector<PoolEntry> m_vctPoolsByTypeId;
  // Compact list of active ComponentTypeIds registered in this CRegistry instance.
  std::vector<ComponentTypeId> m_vctActiveTypeIds;
  // Contiguous reflection descriptors for all registered component types.
  std::vector<ComponentDescriptor> m_vctDescriptors;
};

using Registry = CRegistry;

} // namespace ecs

#include "ecs/Registry.inl"
