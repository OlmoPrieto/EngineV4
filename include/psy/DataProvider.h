#pragma once

#include "core/containers/Handle.h"
#include "core/math/Vec3.h"
#include "psy/VfxBlackboard.h"

#include <cstdint>
#include <type_traits>

namespace psy
{

// Backend-agnostic ray query descriptor for particle world collision queries (ready for F6-05a CDynamicBVH).
struct alignas(16) SPsyRayQuery
{
  core::math::Vec3 m_v3Origin = core::math::Vec3::Zero();
  float m_fMaxDistance = 0.0f;
  core::math::Vec3 m_v3Direction = core::math::Vec3::Forward();
  uint32_t m_uCollisionMask = 0xFFFFFFFFu;
};

static_assert(sizeof(SPsyRayQuery) == 32u, "SPsyRayQuery must occupy 32 bytes.");
static_assert(alignof(SPsyRayQuery) == 16u, "SPsyRayQuery must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyRayQuery>, "SPsyRayQuery must be trivially copyable.");

// Backend-agnostic ray hit payload returned by IDataProvider::QueryRay.
struct alignas(16) SPsyRayHit
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  float m_fDistance = 0.0f;
  core::math::Vec3 m_v3Normal = core::math::Vec3::Up();
  uint32_t m_uSurfaceMaterialId = 0u;
};

static_assert(sizeof(SPsyRayHit) == 32u, "SPsyRayHit must occupy 32 bytes.");
static_assert(alignof(SPsyRayHit) == 16u, "SPsyRayHit must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsyRayHit>, "SPsyRayHit must be trivially copyable.");

// Decoupled surface point/normal/velocity sample for Static/Skeletal Mesh emitters in F6-05a.
struct alignas(16) SPsySurfaceSample
{
  core::math::Vec3 m_v3Position = core::math::Vec3::Zero();
  float m_fAreaWeight = 1.0f;
  core::math::Vec3 m_v3Normal = core::math::Vec3::Up();
  uint32_t m_uSourceElementIndex = 0u;
  core::math::Vec3 m_v3Velocity = core::math::Vec3::Zero();
  uint32_t m_uFlags = 0u;
};

static_assert(sizeof(SPsySurfaceSample) == 48u, "SPsySurfaceSample must occupy 48 bytes.");
static_assert(alignof(SPsySurfaceSample) == 16u, "SPsySurfaceSample must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SPsySurfaceSample>, "SPsySurfaceSample must be trivially copyable.");

// Lightweight, read-only external world & gameplay interface consumed during PSY simulation ticks.
//
// Decoupling & thread-safety invariants:
// - Zero dependency on physics (CDynamicBVH), skeletal animation, ECS, or RHI headers.
// - All query methods are const noexcept and must remain lock-free / thread-safe for concurrent
//   worker calls when ParticleSets are simulated in parallel across CJobSystem (F6-02b / F6-05a).
class IDataProvider
{
public:
  virtual ~IDataProvider() noexcept = default;

  // Optional global/world gameplay blackboard (fallback behind per-instance CVfxBlackboard overrides).
  [[nodiscard]] virtual const CVfxBlackboard* GetGlobalBlackboard() const noexcept
  {
    return nullptr;
  }

  // World collision ray query hook (returns false when unimplemented or on miss; wired to CDynamicBVH in F6-05a).
  [[nodiscard]] virtual bool QueryRay(
      const SPsyRayQuery& _roQuery,
      SPsyRayHit& _roOutHit) const noexcept
  {
    (void)_roQuery;
    (void)_roOutHit;
    return false;
  }

  // Surface / skeletal mesh point sampling hook indexed by an opaque generational handle + [0, 1)^2 random UVs.
  [[nodiscard]] virtual bool SampleSurface(
      core::containers::RawHandle _hSource,
      float _fRandomU,
      float _fRandomV,
      SPsySurfaceSample& _roOutSample) const noexcept
  {
    (void)_hSource;
    (void)_fRandomU;
    (void)_fRandomV;
    (void)_roOutSample;
    return false;
  }

  // Scalar audio / environment channel query hook (e.g. audio spectrum band or wind intensity by ParamId).
  [[nodiscard]] virtual bool QueryExternalScalar(
      ParamId _uChannelId,
      float& _rfOutValue) const noexcept
  {
    const CVfxBlackboard* pGlobal = GetGlobalBlackboard();
    if (pGlobal != nullptr)
    {
      return pGlobal->TryGetFloat(_uChannelId, _rfOutValue);
    }
    return false;
  }
};

// Default headless / standalone data provider with optional global CVfxBlackboard binding and zero allocations.
class CNullDataProvider final : public IDataProvider
{
public:
  CNullDataProvider() noexcept = default;
  explicit CNullDataProvider(const CVfxBlackboard* _pGlobalBlackboard) noexcept
    : m_pGlobalBlackboard(_pGlobalBlackboard)
  {
  }

  void SetGlobalBlackboard(const CVfxBlackboard* _pGlobalBlackboard) noexcept
  {
    m_pGlobalBlackboard = _pGlobalBlackboard;
  }

  [[nodiscard]] const CVfxBlackboard* GetGlobalBlackboard() const noexcept override
  {
    return m_pGlobalBlackboard;
  }

  // Shared immutable singleton fallback when callers pass nullptr to Tick().
  [[nodiscard]] static const CNullDataProvider& GetDefault() noexcept
  {
    static const CNullDataProvider s_oDefault{};
    return s_oDefault;
  }

private:
  const CVfxBlackboard* m_pGlobalBlackboard = nullptr;
};

using NullDataProvider = CNullDataProvider;

} // namespace psy
