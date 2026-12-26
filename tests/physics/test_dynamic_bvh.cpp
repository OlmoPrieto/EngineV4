#include <catch2/catch_test_macros.hpp>

#include "physics/CollisionLayer.h"
#include "physics/DynamicBVH.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

using core::math::AABB;
using core::math::Vec3;
using namespace physics;

namespace
{

// Deterministic Xorshift32 PRNG so all tests are 100% reproducible across platforms.
class CXorshift32
{
public:
  explicit constexpr CXorshift32(uint32_t _uSeed = 0x12345678u) noexcept
    : m_uState(_uSeed != 0u ? _uSeed : 0x12345678u)
  {
  }

  [[nodiscard]] uint32_t NextU32() noexcept
  {
    uint32_t uX = m_uState;
    uX ^= uX << 13u;
    uX ^= uX >> 17u;
    uX ^= uX << 5u;
    m_uState = uX;
    return uX;
  }

  [[nodiscard]] float NextFloat01() noexcept
  {
    return static_cast<float>(NextU32() & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
  }

  [[nodiscard]] float NextRange(float _fMin, float _fMax) noexcept
  {
    return _fMin + (_fMax - _fMin) * NextFloat01();
  }

private:
  uint32_t m_uState;
};

struct STrackedProxy
{
  ProxyId m_iProxyId = kNullProxy;
  AABB m_oTightBounds;
  CollisionFilter m_oFilter;
  uint64_t m_uUserData = 0ull;
};

[[nodiscard]] std::vector<BVHOverlapPair> ComputeBruteForcePairs(
    const CDynamicBVH& _oBvh,
    const std::vector<STrackedProxy>& _vctProxies,
    bool _bUseFatBounds)
{
  std::vector<BVHOverlapPair> vctPairs;
  const size_t uCount = _vctProxies.size();

  for (size_t uI = 0u; uI < uCount; ++uI)
  {
    const STrackedProxy& rA = _vctProxies[uI];
    const AABB oBoundsA = _bUseFatBounds ? _oBvh.GetFatAABB(rA.m_iProxyId) : rA.m_oTightBounds;

    for (size_t uJ = uI + 1u; uJ < uCount; ++uJ)
    {
      const STrackedProxy& rB = _vctProxies[uJ];
      if (!ShouldCollide(rA.m_oFilter, rB.m_oFilter))
      {
        continue;
      }

      const AABB oBoundsB = _bUseFatBounds ? _oBvh.GetFatAABB(rB.m_iProxyId) : rB.m_oTightBounds;
      if (oBoundsA.Intersects(oBoundsB))
      {
        vctPairs.emplace_back(rA.m_iProxyId, rB.m_iProxyId);
      }
    }
  }

  std::sort(vctPairs.begin(), vctPairs.end());
  return vctPairs;
}

[[nodiscard]] CollisionFilter MakeTestFilter(uint32_t _uPattern) noexcept
{
  switch (_uPattern % 8u)
  {
    case 0u:
      // Static collides with Dynamic, Character, Projectile (not Static or Trigger).
      return CollisionFilter(
          ECollisionLayer::Static,
          ECollisionLayer::Dynamic | ECollisionLayer::Character | ECollisionLayer::Projectile);
    case 1u:
      // Dynamic collides with Static, Dynamic, Character, Trigger.
      return CollisionFilter(
          ECollisionLayer::Dynamic,
          ECollisionLayer::Static | ECollisionLayer::Dynamic | ECollisionLayer::Character |
              ECollisionLayer::Trigger);
    case 2u:
      // Character collides with Static, Dynamic, Trigger, Terrain.
      return CollisionFilter(
          ECollisionLayer::Character,
          ECollisionLayer::Static | ECollisionLayer::Dynamic | ECollisionLayer::Trigger |
              ECollisionLayer::Terrain);
    case 3u:
      // Trigger only accepts Character and Dynamic (asymmetric vs Projectile/Static).
      return CollisionFilter(
          ECollisionLayer::Trigger,
          ECollisionLayer::Character | ECollisionLayer::Dynamic);
    case 4u:
      // Debris collides only with Static and Terrain (asymmetric: Static does NOT include Debris!).
      return CollisionFilter(
          ECollisionLayer::Debris,
          ECollisionLayer::Static | ECollisionLayer::Terrain);
    case 5u:
      // Projectile collides with Static and Character (asymmetric: Character does NOT include Projectile!).
      return CollisionFilter(
          ECollisionLayer::Projectile,
          ECollisionLayer::Static | ECollisionLayer::Character);
    case 6u:
      // Terrain collides with Character, Debris, Dynamic.
      return CollisionFilter(
          ECollisionLayer::Terrain,
          ECollisionLayer::Character | ECollisionLayer::Debris | ECollisionLayer::Dynamic);
    default:
      // Disabled filter: never collides with anything.
      return CollisionFilter::None();
  }
}

[[nodiscard]] bool ExactRayAABB(
    const BVHRayInput& _oRay,
    const AABB& _oBounds,
    const Vec3& _v3HalfExtents,
    float& _fOutT) noexcept
{
  const Vec3 v3Min = _oBounds.m_v3Min - _v3HalfExtents;
  const Vec3 v3Max = _oBounds.m_v3Max + _v3HalfExtents;

  float fTMin = 0.0f;
  float fTMax = _oRay.m_fMaxDistance;

  for (uint32_t uAxis = 0u; uAxis < 3u; ++uAxis)
  {
    const float fOrigin = _oRay.m_v3Origin[uAxis];
    const float fDir = _oRay.m_v3Direction[uAxis];
    if (std::fabs(fDir) < 1e-12f)
    {
      if (fOrigin < v3Min[uAxis] || fOrigin > v3Max[uAxis])
      {
        return false;
      }
    }
    else
    {
      float fT1 = (v3Min[uAxis] - fOrigin) / fDir;
      float fT2 = (v3Max[uAxis] - fOrigin) / fDir;
      if (fT1 > fT2)
      {
        std::swap(fT1, fT2);
      }
      fTMin = std::max(fTMin, fT1);
      fTMax = std::min(fTMax, fT2);
      if (fTMin > fTMax)
      {
        return false;
      }
    }
  }

  _fOutT = fTMin;
  return true;
}

} // namespace

TEST_CASE("CollisionLayer and CollisionFilter symmetry and unions", "[physics][bvh]")
{
  const CollisionFilter oStatic(ECollisionLayer::Static, ECollisionLayer::Dynamic | ECollisionLayer::Projectile);
  const CollisionFilter oDynamic(ECollisionLayer::Dynamic, kCollisionMaskAll);
  const CollisionFilter oDebris(ECollisionLayer::Debris, ToMask(ECollisionLayer::Static));
  const CollisionFilter oNone = CollisionFilter::None();

  REQUIRE(ShouldCollide(oStatic, oDynamic));
  REQUIRE(ShouldCollide(oDynamic, oStatic));

  // Asymmetric mismatch: Debris wants Static, but Static does not accept Debris.
  REQUIRE_FALSE(ShouldCollide(oStatic, oDebris));
  REQUIRE_FALSE(ShouldCollide(oDebris, oStatic));

  // None never collides with anything, even All.
  REQUIRE_FALSE(ShouldCollide(oNone, CollisionFilter::All()));
  REQUIRE_FALSE(ShouldCollide(CollisionFilter::All(), oNone));

  // One-way query mask checks category bits only.
  REQUIRE(oStatic.MatchesMask(ECollisionLayer::Static | ECollisionLayer::Terrain));
  REQUIRE_FALSE(oStatic.MatchesMask(ToMask(ECollisionLayer::Dynamic)));
  REQUIRE((~ECollisionLayer::Static & ECollisionLayer::Static) == 0u);

  // Conservative union preserves compatibility with any filter matching either child.
  const CollisionFilter oUnion = CollisionFilter::Union(oStatic, oDebris);
  REQUIRE(ShouldCollide(oUnion, oDynamic));
  REQUIRE(oUnion.MatchesMask(ToMask(ECollisionLayer::Static)));
  REQUIRE(oUnion.MatchesMask(ToMask(ECollisionLayer::Debris)));
}

TEST_CASE("CDynamicBVH proxy lifecycle, free-list reuse, Reserve, Clear, Validate", "[physics][bvh]")
{
  BVHConfig oConfig{};
  oConfig.m_fFatMargin = 0.25f;
  oConfig.m_uInitialProxyCapacity = 8u;

  CDynamicBVH oBvh(oConfig);
  REQUIRE(oBvh.GetNodeCapacity() == 16u);
  REQUIRE(oBvh.GetProxyCount() == 0u);
  REQUIRE(oBvh.GetNodeCount() == 0u);
  REQUIRE(oBvh.GetRootIndex() == kNullNode);
  REQUIRE(oBvh.GetTreeHeight() == 0);
  REQUIRE(oBvh.Validate());

  // Invalid AABB must be rejected.
  const ProxyId iInvalid = oBvh.CreateProxy(AABB::Empty());
  REQUIRE(iInvalid == kNullProxy);
  REQUIRE_FALSE(oBvh.IsValidProxy(kNullProxy));
  REQUIRE_FALSE(oBvh.IsValidProxy(9999));
  REQUIRE(oBvh.GetProxyCount() == 0u);

  // Create several proxies and verify userData / filter / fat bounds.
  std::vector<ProxyId> vctIds;
  for (int32_t iIdx = 0; iIdx < 12; ++iIdx)
  {
    const Vec3 v3Min(static_cast<float>(iIdx) * 3.0f, 0.0f, 0.0f);
    const Vec3 v3Max = v3Min + Vec3(1.0f, 1.0f, 1.0f);
    const ProxyId iId = oBvh.CreateProxy(
        AABB(v3Min, v3Max),
        CollisionFilter(ECollisionLayer::Dynamic, kCollisionMaskAll),
        static_cast<uint64_t>(100 + iIdx));
    REQUIRE(iId != kNullProxy);
    REQUIRE(oBvh.IsValidProxy(iId));
    REQUIRE(oBvh.GetProxyUserData(iId) == static_cast<uint64_t>(100 + iIdx));
    REQUIRE(oBvh.GetFatAABB(iId).Contains(AABB(v3Min, v3Max)));
    vctIds.push_back(iId);
  }

  REQUIRE(oBvh.GetProxyCount() == 12u);
  REQUIRE(oBvh.GetNodeCount() == 23u); // Full binary tree with N leaves has 2N - 1 nodes.
  REQUIRE(oBvh.Validate());

  // Destroy half the proxies and verify free-list reuse without growing capacity.
  const uint32_t uCapBeforeDestroy = oBvh.GetNodeCapacity();
  for (size_t uIdx = 0u; uIdx < vctIds.size(); uIdx += 2u)
  {
    oBvh.DestroyProxy(vctIds[uIdx]);
    REQUIRE_FALSE(oBvh.IsValidProxy(vctIds[uIdx]));
  }
  REQUIRE(oBvh.GetProxyCount() == 6u);
  REQUIRE(oBvh.Validate());

  // Re-create 6 proxies; pool capacity should not grow because free-list slots are recycled.
  for (int32_t iIdx = 0; iIdx < 6; ++iIdx)
  {
    const Vec3 v3Min(static_cast<float>(iIdx) * 2.0f, 5.0f, 0.0f);
    const ProxyId iRecycled = oBvh.CreateProxy(AABB(v3Min, v3Min + Vec3(1.0f)));
    REQUIRE(iRecycled != kNullProxy);
    REQUIRE(oBvh.IsValidProxy(iRecycled));
  }
  REQUIRE(oBvh.GetNodeCapacity() == uCapBeforeDestroy);
  REQUIRE(oBvh.GetProxyCount() == 12u);
  REQUIRE(oBvh.Validate());

  // Reserve larger capacity and verify Clear() preserves capacity.
  oBvh.Reserve(128u);
  REQUIRE(oBvh.GetNodeCapacity() >= 256u);
  const uint32_t uCapBeforeClear = oBvh.GetNodeCapacity();

  oBvh.Clear();
  REQUIRE(oBvh.GetProxyCount() == 0u);
  REQUIRE(oBvh.GetNodeCount() == 0u);
  REQUIRE(oBvh.GetRootIndex() == kNullNode);
  REQUIRE(oBvh.GetNodeCapacity() == uCapBeforeClear);
  REQUIRE(oBvh.Validate());
}

TEST_CASE("CDynamicBVH UpdateProxy fat AABB, predictive displacement, SetProxyFilter and UserData",
          "[physics][bvh]")
{
  BVHConfig oConfig{};
  oConfig.m_fFatMargin = 0.5f;
  oConfig.m_fDisplacementMultiplier = 2.0f;
  oConfig.m_uInitialProxyCapacity = 16u;

  CDynamicBVH oBvh(oConfig);

  const AABB oInitialTight(Vec3(0.0f, 0.0f, 0.0f), Vec3(1.0f, 1.0f, 1.0f));
  const ProxyId iProxy = oBvh.CreateProxy(
      oInitialTight,
      CollisionFilter(ECollisionLayer::Dynamic, ToMask(ECollisionLayer::Static)),
      42ull);

  REQUIRE(iProxy != kNullProxy);
  const AABB oInitialFat = oBvh.GetFatAABB(iProxy);
  REQUIRE(core::math::NearlyEqual(oInitialFat.m_v3Min, Vec3(-0.5f, -0.5f, -0.5f)));
  REQUIRE(core::math::NearlyEqual(oInitialFat.m_v3Max, Vec3(1.5f, 1.5f, 1.5f)));

  // Small move staying inside fat AABB: must NOT reinsert.
  const AABB oSmallMove(Vec3(0.2f, 0.1f, -0.2f), Vec3(1.2f, 1.1f, 0.8f));
  REQUIRE_FALSE(oBvh.UpdateProxy(iProxy, oSmallMove, Vec3(0.2f, 0.1f, -0.2f), false));
  REQUIRE(oBvh.GetFatAABB(iProxy) == oInitialFat);
  REQUIRE(oBvh.Validate());

  // Move outside fat AABB with positive X and negative Z displacement: must reinsert & expand predictively.
  const AABB oBigMove(Vec3(3.0f, 0.0f, -2.0f), Vec3(4.0f, 1.0f, -1.0f));
  const Vec3 v3Disp(1.0f, 0.0f, -0.5f);
  REQUIRE(oBvh.UpdateProxy(iProxy, oBigMove, v3Disp, false));

  const AABB oExpandedFat = oBvh.GetFatAABB(iProxy);
  // Expected: min = (3.0 - 0.5, 0.0 - 0.5, -2.0 - 0.5 - 1.0) = (2.5, -0.5, -3.5)
  //           max = (4.0 + 0.5 + 2.0, 1.0 + 0.5, -1.0 + 0.5) = (6.5, 1.5, -0.5)
  REQUIRE(core::math::NearlyEqual(oExpandedFat.m_v3Min, Vec3(2.5f, -0.5f, -3.5f)));
  REQUIRE(core::math::NearlyEqual(oExpandedFat.m_v3Max, Vec3(6.5f, 1.5f, -0.5f)));
  REQUIRE(oBvh.Validate());

  // Force reinsertion even when contained.
  REQUIRE(oBvh.UpdateProxy(iProxy, oBigMove, Vec3::Zero(), true));
  const AABB oTighterFat = oBvh.GetFatAABB(iProxy);
  REQUIRE(core::math::NearlyEqual(oTighterFat.m_v3Min, Vec3(2.5f, -0.5f, -2.5f)));
  REQUIRE(core::math::NearlyEqual(oTighterFat.m_v3Max, Vec3(4.5f, 1.5f, -0.5f)));

  // SetProxyUserData & SetProxyFilter propagation.
  oBvh.SetProxyUserData(iProxy, 9999ull);
  REQUIRE(oBvh.GetProxyUserData(iProxy) == 9999ull);

  const ProxyId iOther = oBvh.CreateProxy(
      AABB(Vec3(3.2f, 0.2f, -1.8f), Vec3(3.8f, 0.8f, -1.2f)),
      CollisionFilter(ECollisionLayer::Trigger, ToMask(ECollisionLayer::Character)),
      77ull);

  std::vector<BVHOverlapPair> vctPairs;
  oBvh.ComputeOverlapPairs(vctPairs);
  REQUIRE(vctPairs.empty());

  // Change iProxy filter to Character matching Trigger -> now they must overlap!
  oBvh.SetProxyFilter(iProxy, CollisionFilter(ECollisionLayer::Character, ToMask(ECollisionLayer::Trigger)));
  REQUIRE(oBvh.Validate());
  oBvh.ComputeOverlapPairs(vctPairs);
  REQUIRE(vctPairs.size() == 1u);
  REQUIRE(vctPairs[0] == BVHOverlapPair(iProxy, iOther));
}

TEST_CASE("CDynamicBVH 1000 AABBs exact parity vs O(N^2) brute force (tight, fat, dynamic, layers)",
          "[physics][bvh][dod]")
{
  constexpr uint32_t kNumProxies = 1000u;

  SECTION("Exact tight bounds (m_fFatMargin = 0.0f) with mixed symmetric & asymmetric filters")
  {
    BVHConfig oConfig{};
    oConfig.m_fFatMargin = 0.0f;
    oConfig.m_fDisplacementMultiplier = 0.0f;
    oConfig.m_uInitialProxyCapacity = kNumProxies;

    CDynamicBVH oBvh(oConfig);
    CXorshift32 oRng(0xCAFEBABEu);

    std::vector<STrackedProxy> vctTracked;
    vctTracked.reserve(kNumProxies);

    for (uint32_t uIdx = 0u; uIdx < kNumProxies; ++uIdx)
    {
      const Vec3 v3Center(
          oRng.NextRange(-25.0f, 25.0f),
          oRng.NextRange(-25.0f, 25.0f),
          oRng.NextRange(-25.0f, 25.0f));
      const Vec3 v3HalfExtents(
          oRng.NextRange(0.4f, 2.2f),
          oRng.NextRange(0.4f, 2.2f),
          oRng.NextRange(0.4f, 2.2f));
      const AABB oBounds = AABB::FromCenterExtents(v3Center, v3HalfExtents);
      const CollisionFilter oFilter = MakeTestFilter(uIdx);

      const ProxyId iProxyId = oBvh.CreateProxy(oBounds, oFilter, static_cast<uint64_t>(uIdx));
      REQUIRE(iProxyId != kNullProxy);
      vctTracked.push_back({ iProxyId, oBounds, oFilter, static_cast<uint64_t>(uIdx) });
    }

    REQUIRE(oBvh.GetProxyCount() == kNumProxies);
    REQUIRE(oBvh.Validate());
    REQUIRE(oBvh.GetTreeHeight() <= 24); // Balanced AVL height for 1000 leaves.

    std::vector<BVHOverlapPair> vctBvhPairs;
    oBvh.ComputeOverlapPairs(vctBvhPairs);
    std::sort(vctBvhPairs.begin(), vctBvhPairs.end());

    // Ensure no duplicates in BVH output.
    const auto itUnique = std::unique(vctBvhPairs.begin(), vctBvhPairs.end());
    REQUIRE(itUnique == vctBvhPairs.end());

    const std::vector<BVHOverlapPair> vctBrutePairs =
        ComputeBruteForcePairs(oBvh, vctTracked, false);

    REQUIRE_FALSE(vctBrutePairs.empty());
    REQUIRE(vctBvhPairs == vctBrutePairs);
  }

  SECTION("Fat AABBs (m_fFatMargin > 0.0f) + rounds of UpdateProxy and DestroyProxy/CreateProxy")
  {
    BVHConfig oConfig{};
    oConfig.m_fFatMargin = 0.25f;
    oConfig.m_fDisplacementMultiplier = 2.0f;
    oConfig.m_uInitialProxyCapacity = kNumProxies;

    CDynamicBVH oBvh(oConfig);
    CXorshift32 oRng(0xDEADBEEFu);

    std::vector<STrackedProxy> vctTracked;
    vctTracked.reserve(kNumProxies);

    for (uint32_t uIdx = 0u; uIdx < kNumProxies; ++uIdx)
    {
      const Vec3 v3Center(
          oRng.NextRange(-20.0f, 20.0f),
          oRng.NextRange(-20.0f, 20.0f),
          oRng.NextRange(-20.0f, 20.0f));
      const Vec3 v3HalfExtents(
          oRng.NextRange(0.3f, 1.5f),
          oRng.NextRange(0.3f, 1.5f),
          oRng.NextRange(0.3f, 1.5f));
      const AABB oBounds = AABB::FromCenterExtents(v3Center, v3HalfExtents);
      const CollisionFilter oFilter = MakeTestFilter(uIdx);

      const ProxyId iProxyId = oBvh.CreateProxy(oBounds, oFilter, static_cast<uint64_t>(uIdx));
      REQUIRE(iProxyId != kNullProxy);
      vctTracked.push_back({ iProxyId, oBounds, oFilter, static_cast<uint64_t>(uIdx) });
    }

    REQUIRE(oBvh.Validate());

    // Perform 3 dynamic simulation rounds: move 400 proxies, destroy 100, create 100 new ones.
    for (uint32_t uRound = 0u; uRound < 3u; ++uRound)
    {
      // Move first 400 proxies.
      for (size_t uIdx = 0u; uIdx < 400u && uIdx < vctTracked.size(); ++uIdx)
      {
        const Vec3 v3Disp(
            oRng.NextRange(-1.5f, 1.5f),
            oRng.NextRange(-1.5f, 1.5f),
            oRng.NextRange(-1.5f, 1.5f));
        vctTracked[uIdx].m_oTightBounds.m_v3Min += v3Disp;
        vctTracked[uIdx].m_oTightBounds.m_v3Max += v3Disp;
        oBvh.UpdateProxy(vctTracked[uIdx].m_iProxyId, vctTracked[uIdx].m_oTightBounds, v3Disp, false);
      }

      // Destroy 100 proxies from the end.
      for (uint32_t uDel = 0u; uDel < 100u; ++uDel)
      {
        oBvh.DestroyProxy(vctTracked.back().m_iProxyId);
        vctTracked.pop_back();
      }

      // Re-create 100 proxies with new positions and filters.
      for (uint32_t uAdd = 0u; uAdd < 100u; ++uAdd)
      {
        const Vec3 v3Center(
            oRng.NextRange(-20.0f, 20.0f),
            oRng.NextRange(-20.0f, 20.0f),
            oRng.NextRange(-20.0f, 20.0f));
        const Vec3 v3HalfExtents(
            oRng.NextRange(0.3f, 1.5f),
            oRng.NextRange(0.3f, 1.5f),
            oRng.NextRange(0.3f, 1.5f));
        const AABB oBounds = AABB::FromCenterExtents(v3Center, v3HalfExtents);
        const CollisionFilter oFilter = MakeTestFilter(uRound * 100u + uAdd);
        const ProxyId iNewId = oBvh.CreateProxy(oBounds, oFilter, static_cast<uint64_t>(uAdd));
        REQUIRE(iNewId != kNullProxy);
        vctTracked.push_back({ iNewId, oBounds, oFilter, static_cast<uint64_t>(uAdd) });
      }

      REQUIRE(oBvh.GetProxyCount() == kNumProxies);
      REQUIRE(oBvh.Validate());

      std::vector<BVHOverlapPair> vctBvhPairs;
      oBvh.ComputeOverlapPairs(vctBvhPairs);
      std::sort(vctBvhPairs.begin(), vctBvhPairs.end());

      const std::vector<BVHOverlapPair> vctBruteFatPairs =
          ComputeBruteForcePairs(oBvh, vctTracked, true);

      REQUIRE_FALSE(vctBruteFatPairs.empty());
      REQUIRE(vctBvhPairs == vctBruteFatPairs);

      // Every tight overlap pair must be a subset of the fat overlap pairs (zero false negatives).
      const std::vector<BVHOverlapPair> vctBruteTightPairs =
          ComputeBruteForcePairs(oBvh, vctTracked, false);
      REQUIRE(std::includes(
          vctBvhPairs.begin(), vctBvhPairs.end(),
          vctBruteTightPairs.begin(), vctBruteTightPairs.end()));
    }

    REQUIRE(oBvh.GetTreeHeight() <= 24);
    REQUIRE(oBvh.ComputeSurfaceAreaRatio() > 0.0f);
  }
}

TEST_CASE("CDynamicBVH QueryAABB by filter, mask, vector reuse, and early termination",
          "[physics][bvh]")
{
  BVHConfig oConfig{};
  oConfig.m_fFatMargin = 0.0f;
  oConfig.m_uInitialProxyCapacity = 128u;
  CDynamicBVH oBvh(oConfig);

  CXorshift32 oRng(0x55AA33CCu);
  std::vector<STrackedProxy> vctTracked;

  for (uint32_t uIdx = 0u; uIdx < 120u; ++uIdx)
  {
    const Vec3 v3Center(
        oRng.NextRange(-10.0f, 10.0f),
        oRng.NextRange(-10.0f, 10.0f),
        oRng.NextRange(-10.0f, 10.0f));
    const Vec3 v3Extents(
        oRng.NextRange(0.5f, 1.5f),
        oRng.NextRange(0.5f, 1.5f),
        oRng.NextRange(0.5f, 1.5f));
    const AABB oBounds = AABB::FromCenterExtents(v3Center, v3Extents);
    const CollisionFilter oFilter = MakeTestFilter(uIdx);
    const ProxyId iId = oBvh.CreateProxy(oBounds, oFilter, uIdx);
    vctTracked.push_back({ iId, oBounds, oFilter, uIdx });
  }

  const AABB oQueryBox(Vec3(-4.0f, -4.0f, -4.0f), Vec3(4.0f, 4.0f, 4.0f));

  // 1. Symmetric CollisionFilter query vs brute force.
  const CollisionFilter oQueryFilter(
      ECollisionLayer::Character,
      ECollisionLayer::Static | ECollisionLayer::Trigger);
  std::vector<ProxyId> vctHits;
  vctHits.reserve(64u);
  const size_t uInitialCap = vctHits.capacity();

  oBvh.QueryAABB(oQueryBox, oQueryFilter, vctHits);
  REQUIRE(vctHits.capacity() >= uInitialCap);
  std::sort(vctHits.begin(), vctHits.end());

  std::vector<ProxyId> vctExpectedFilter;
  for (const STrackedProxy& rItem : vctTracked)
  {
    if (ShouldCollide(rItem.m_oFilter, oQueryFilter) && rItem.m_oTightBounds.Intersects(oQueryBox))
    {
      vctExpectedFilter.push_back(rItem.m_iProxyId);
    }
  }
  std::sort(vctExpectedFilter.begin(), vctExpectedFilter.end());
  REQUIRE(vctHits == vctExpectedFilter);

  // 2. One-way CollisionMask query vs brute force.
  const CollisionMask uQueryMask = ECollisionLayer::Debris | ECollisionLayer::Projectile;
  oBvh.QueryAABB(oQueryBox, uQueryMask, vctHits);
  std::sort(vctHits.begin(), vctHits.end());

  std::vector<ProxyId> vctExpectedMask;
  for (const STrackedProxy& rItem : vctTracked)
  {
    if (rItem.m_oFilter.MatchesMask(uQueryMask) && rItem.m_oTightBounds.Intersects(oQueryBox))
    {
      vctExpectedMask.push_back(rItem.m_iProxyId);
    }
  }
  std::sort(vctExpectedMask.begin(), vctExpectedMask.end());
  REQUIRE(vctHits == vctExpectedMask);

  // 3. Early termination via callback returning false.
  uint32_t uVisitedCount = 0u;
  oBvh.QueryAABB(oQueryBox, [&](ProxyId) noexcept -> bool
  {
    ++uVisitedCount;
    return uVisitedCount < 3u;
  });
  REQUIRE(uVisitedCount <= 3u);
}

TEST_CASE("CDynamicBVH QueryRay and QuerySweptAABB edge cases and layer filtering",
          "[physics][bvh]")
{
  BVHConfig oConfig{};
  oConfig.m_fFatMargin = 0.0f;
  oConfig.m_uInitialProxyCapacity = 32u;
  CDynamicBVH oBvh(oConfig);

  // Place 3 boxes along -Z (Right-Handed Y-Up forward direction) at z = -5, -10, -15,
  // plus one off-axis box at x = 1.5, z = -7 (missed by pure ray, hit by swept AABB with halfExtent 0.8),
  // plus one box behind the ray at z = +5.
  const ProxyId iNear = oBvh.CreateProxy(
      AABB(Vec3(-1.0f, -1.0f, -6.0f), Vec3(1.0f, 1.0f, -4.0f)),
      CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll),
      1ull);
  const ProxyId iMid = oBvh.CreateProxy(
      AABB(Vec3(-1.0f, -1.0f, -11.0f), Vec3(1.0f, 1.0f, -9.0f)),
      CollisionFilter(ECollisionLayer::Dynamic, kCollisionMaskAll),
      2ull);
  const ProxyId iFar = oBvh.CreateProxy(
      AABB(Vec3(-1.0f, -1.0f, -16.0f), Vec3(1.0f, 1.0f, -14.0f)),
      CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll),
      3ull);
  const ProxyId iOffAxis = oBvh.CreateProxy(
      AABB(Vec3(1.2f, -1.0f, -8.0f), Vec3(2.2f, 1.0f, -6.0f)),
      CollisionFilter(ECollisionLayer::Trigger, kCollisionMaskAll),
      4ull);
  const ProxyId iBehind = oBvh.CreateProxy(
      AABB(Vec3(-1.0f, -1.0f, 4.0f), Vec3(1.0f, 1.0f, 6.0f)),
      CollisionFilter(ECollisionLayer::Static, kCollisionMaskAll),
      5ull);
  (void)iBehind;

  REQUIRE(oBvh.Validate());

  // 1. Pure raycast along -Z hitting all 3 aligned boxes, shrinking maxDistance to closest hit.
  BVHRayInput oRay{};
  oRay.m_v3Origin = Vec3(0.0f, 0.0f, 0.0f);
  oRay.m_v3Direction = Vec3::Forward(); // (0, 0, -1)
  oRay.m_fMaxDistance = 50.0f;
  oRay.m_uLayerMask = kCollisionMaskAll;

  ProxyId iClosestProxy = kNullProxy;
  float fClosestT = oRay.m_fMaxDistance;
  oBvh.QueryRay(oRay, [&](ProxyId _iProxy, float _fMaxDist) noexcept -> float
  {
    float fHitT = 0.0f;
    if (ExactRayAABB(oRay, oBvh.GetFatAABB(_iProxy), Vec3::Zero(), fHitT) && fHitT <= _fMaxDist)
    {
      if (fHitT < fClosestT)
      {
        fClosestT = fHitT;
        iClosestProxy = _iProxy;
      }
      return fClosestT;
    }
    return _fMaxDist;
  });

  REQUIRE(iClosestProxy == iNear);
  REQUIRE(core::math::NearlyEqual(fClosestT, 4.0f));

  // 2. Layer mask filtering: ignore Static, so only Dynamic (iMid) should be hit.
  oRay.m_uLayerMask = ToMask(ECollisionLayer::Dynamic);
  std::vector<ProxyId> vctRayHits;
  oBvh.QueryRay(oRay, [&](ProxyId _iProxy, float _fMaxDist) noexcept -> float
  {
    vctRayHits.push_back(_iProxy);
    return _fMaxDist;
  });
  REQUIRE(vctRayHits.size() == 1u);
  REQUIRE(vctRayHits[0] == iMid);

  // 3. MaxDistance cutoff: distance 8.0f reaches iNear (4..6) but not iMid (9..11) or iFar (14..16).
  oRay.m_uLayerMask = kCollisionMaskAll;
  oRay.m_fMaxDistance = 8.0f;
  vctRayHits.clear();
  oBvh.QueryRay(oRay, [&](ProxyId _iProxy, float _fMaxDist) noexcept -> float
  {
    vctRayHits.push_back(_iProxy);
    return _fMaxDist;
  });
  REQUIRE(vctRayHits.size() == 1u);
  REQUIRE(vctRayHits[0] == iNear);

  // 4. Early termination when callback returns 0.0f.
  oRay.m_fMaxDistance = 50.0f;
  uint32_t uEarlyHits = 0u;
  oBvh.QueryRay(oRay, [&](ProxyId, float) noexcept -> float
  {
    ++uEarlyHits;
    return 0.0f;
  });
  REQUIRE(uEarlyHits == 1u);

  // 5. Ray starting inside iNear must report hit at t = 0.
  BVHRayInput oInsideRay{};
  oInsideRay.m_v3Origin = Vec3(0.0f, 0.0f, -5.0f);
  oInsideRay.m_v3Direction = Vec3::Right(); // (1, 0, 0)
  oInsideRay.m_fMaxDistance = 10.0f;
  oInsideRay.m_uLayerMask = kCollisionMaskAll;

  bool bHitNearInside = false;
  oBvh.QueryRay(oInsideRay, [&](ProxyId _iProxy, float _fMaxDist) noexcept -> float
  {
    if (_iProxy == iNear)
    {
      bHitNearInside = true;
    }
    return _fMaxDist;
  });
  REQUIRE(bHitNearInside);

  // 6. Swept AABB with half-extents (0.5, 0.5, 0.5) along -Z: misses iOffAxis (starts at x=1.2).
  //    With half-extents (1.3, 0.5, 0.5), it MUST hit iOffAxis!
  oRay.m_fMaxDistance = 20.0f;
  oRay.m_uLayerMask = ToMask(ECollisionLayer::Trigger);

  vctRayHits.clear();
  oBvh.QuerySweptAABB(oRay, Vec3(0.5f, 0.5f, 0.5f), [&](ProxyId _iProxy, float _fMaxDist) noexcept -> float
  {
    vctRayHits.push_back(_iProxy);
    return _fMaxDist;
  });
  REQUIRE(vctRayHits.empty());

  oBvh.QuerySweptAABB(oRay, Vec3(1.3f, 0.5f, 0.5f), [&](ProxyId _iProxy, float _fMaxDist) noexcept -> float
  {
    vctRayHits.push_back(_iProxy);
    return _fMaxDist;
  });
  REQUIRE(vctRayHits.size() == 1u);
  REQUIRE(vctRayHits[0] == iOffAxis);

  // 7. All-layers pure raycast collects iNear, iMid, iFar (not iOffAxis or iBehind).
  oRay.m_uLayerMask = kCollisionMaskAll;
  vctRayHits.clear();
  oBvh.QueryRay(oRay, [&](ProxyId _iProxy, float _fMaxDist) noexcept -> float
  {
    vctRayHits.push_back(_iProxy);
    return _fMaxDist;
  });
  std::sort(vctRayHits.begin(), vctRayHits.end());
  std::vector<ProxyId> vctExpectedRay = { iNear, iMid, iFar };
  std::sort(vctExpectedRay.begin(), vctExpectedRay.end());
  REQUIRE(vctRayHits == vctExpectedRay);
}
