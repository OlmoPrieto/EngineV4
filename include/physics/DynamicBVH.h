#pragma once

#include "core/math/AABB.h"
#include "core/math/Vec3.h"
#include "physics/CollisionLayer.h"

#include <cstdint>
#if __cplusplus >= 202002L
#include <span>
#endif
#include <type_traits>
#include <vector>

namespace core::jobs
{
class CJobSystem;
} // namespace core::jobs

namespace physics
{

// Integer handle identifying a leaf proxy inside CDynamicBVH (no raw pointers).
using ProxyId = int32_t;

inline constexpr int32_t kNullNode = -1;
inline constexpr ProxyId kNullProxy = kNullNode;

// Per-node status flags stored in BVHNode::m_uFlags.
inline constexpr uint32_t kBVHNodeFlagNone = 0u;
inline constexpr uint32_t kBVHNodeFlagMoved = 1u << 0u;

// Configuration parameters for CDynamicBVH fat AABBs and initial pool sizing.
struct BVHConfig
{
  // Uniform margin added to all 6 faces of a tight AABB when constructing its fat AABB.
  // Set to 0.0f for exact tight-bounds broadphase testing.
  float m_fFatMargin = 0.1f;

  // Predictive displacement multiplier applied along the motion vector in UpdateProxy().
  float m_fDisplacementMultiplier = 2.0f;

  // Initial proxy capacity hint passed to Reserve() on construction (allocates 2 * capacity nodes).
  uint32_t m_uInitialProxyCapacity = 256u;
};

// Contiguous-pool BVH node laid out to occupy exactly one 64-byte CPU cache line.
// All tree links and the intrusive free-list use integer indices (kNullNode == -1).
struct alignas(16) BVHNode
{
  // Fat AABB for leaves; exact union of children's fat AABBs for internal nodes.
  core::math::AABB m_oFatBounds;

  // Leaf collision filter; bitwise-OR union of descendant filters on internal nodes
  // for conservative subtree pruning during queries and pair generation.
  CollisionFilter m_oFilter = CollisionFilter::None();

  // Parent node index while allocated; next free node index while in the free-list (m_iHeight < 0).
  int32_t m_iParent = kNullNode;
  int32_t m_iChild1 = kNullNode;
  int32_t m_iChild2 = kNullNode;

  // -1 = free node in free-list, 0 = leaf proxy, > 0 = internal node subtree height.
  int32_t m_iHeight = -1;

  // Caller-defined payload for leaves (e.g. packed PhysicsBodyHandle or ecs::Entity raw bits).
  uint64_t m_uUserData = 0ull;

  // Bitmask of kBVHNodeFlag* flags (reserved for incremental broadphase tracking in F4-04).
  uint32_t m_uFlags = kBVHNodeFlagNone;
  uint32_t m_uReserved = 0u;

  [[nodiscard]] constexpr bool IsLeaf() const noexcept
  {
    return m_iChild1 == kNullNode && m_iHeight == 0;
  }

  [[nodiscard]] constexpr bool IsFree() const noexcept
  {
    return m_iHeight < 0;
  }
};

static_assert(sizeof(BVHNode) == 64, "BVHNode must occupy exactly one 64-byte cache line.");
static_assert(alignof(BVHNode) == 16, "BVHNode must be 16-byte aligned for SIMD loads.");
static_assert(std::is_trivially_copyable_v<BVHNode>, "BVHNode must be trivially copyable.");
static_assert(std::is_standard_layout_v<BVHNode>, "BVHNode must have standard layout.");

// Canonical unordered pair of overlapping proxies (always ordered m_iProxyA <= m_iProxyB).
struct BVHOverlapPair
{
  ProxyId m_iProxyA = kNullProxy;
  ProxyId m_iProxyB = kNullProxy;

  constexpr BVHOverlapPair() noexcept = default;

  constexpr BVHOverlapPair(ProxyId _iProxyA, ProxyId _iProxyB) noexcept
    : m_iProxyA(_iProxyA < _iProxyB ? _iProxyA : _iProxyB)
    , m_iProxyB(_iProxyA < _iProxyB ? _iProxyB : _iProxyA)
  {
  }

  [[nodiscard]] constexpr bool operator==(const BVHOverlapPair& _oRhs) const noexcept
  {
    return (m_iProxyA == _oRhs.m_iProxyA) && (m_iProxyB == _oRhs.m_iProxyB);
  }

  [[nodiscard]] constexpr bool operator!=(const BVHOverlapPair& _oRhs) const noexcept
  {
    return !(*this == _oRhs);
  }

  [[nodiscard]] constexpr bool operator<(const BVHOverlapPair& _oRhs) const noexcept
  {
    return (m_iProxyA < _oRhs.m_iProxyA) ||
           (m_iProxyA == _oRhs.m_iProxyA && m_iProxyB < _oRhs.m_iProxyB);
  }
};

static_assert(sizeof(BVHOverlapPair) == 8, "BVHOverlapPair must be 8 bytes.");
static_assert(alignof(BVHOverlapPair) == 4, "BVHOverlapPair alignment must be 4 bytes.");
static_assert(std::is_trivially_copyable_v<BVHOverlapPair>,
              "BVHOverlapPair must be trivially copyable.");
static_assert(std::is_standard_layout_v<BVHOverlapPair>,
              "BVHOverlapPair must have standard layout.");

// World-space ray input (Right-Handed Y-Up) for BVH ray and swept-AABB traversal (F4-05).
struct BVHRayInput
{
  core::math::Vec3 m_v3Origin = core::math::Vec3::Zero();
  core::math::Vec3 m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
  float m_fMaxDistance = 10000.0f;
  CollisionMask m_uLayerMask = kCollisionMaskAll;
};

// Closest-hit broadphase (fat AABB) raycast result for single and parallel batch BVH queries
// (32 bytes, 16-byte aligned, trivially copyable, zero raw pointers).
struct alignas(16) SBVHRayHit
{
  core::math::Vec3 m_v3Point = core::math::Vec3::Zero();
  float m_fDistance = 0.0f;
  uint64_t m_uUserData = 0ull;
  ProxyId m_iProxyId = kNullProxy;
  uint8_t m_bHit = 0u;
  uint8_t m_auReserved[3] = {};

  constexpr SBVHRayHit() noexcept = default;

  constexpr void Reset() noexcept
  {
    m_v3Point = core::math::Vec3::Zero();
    m_fDistance = 0.0f;
    m_uUserData = 0ull;
    m_iProxyId = kNullProxy;
    m_bHit = 0u;
    m_auReserved[0] = 0u;
    m_auReserved[1] = 0u;
    m_auReserved[2] = 0u;
  }

  [[nodiscard]] constexpr bool HasHit() const noexcept
  {
    return m_bHit != 0u;
  }
};

using BVHRayHit = SBVHRayHit;

static_assert(sizeof(SBVHRayHit) == 32, "SBVHRayHit must be 32 bytes.");
static_assert(alignof(SBVHRayHit) == 16, "SBVHRayHit must be 16-byte aligned.");
static_assert(std::is_trivially_copyable_v<SBVHRayHit>,
              "SBVHRayHit must be trivially copyable.");
static_assert(std::is_standard_layout_v<SBVHRayHit>,
              "SBVHRayHit must have standard layout.");

// Non-virtual, allocation-free function-pointer callbacks used by raw query entry points.
// Return false to stop traversal early; return true to continue.
using BVHQueryCallbackFn = bool (*)(ProxyId _iProxyId, void* _pUserContext) noexcept;
using BVHPairCallbackFn = bool (*)(ProxyId _iProxyA, ProxyId _iProxyB, void* _pUserContext) noexcept;

// Ray/sweep callback receives candidate leaf proxy and current max ray distance.
// Return the updated max distance (shrink to closest hit, or <= 0.0f to terminate early).
using BVHRayCallbackFn = float (*)(ProxyId _iProxyId, float _fMaxDistance, void* _pUserContext) noexcept;

// Dynamic Bounding Volume Hierarchy backed by a single contiguous node pool (std::vector<BVHNode>).
// - Zero raw pointers or per-node heap allocations; all references use integer indices.
// - SAH (Surface Area Heuristic) leaf insertion + AVL-style tree rotations for balanced height.
// - Fat AABBs with optional predictive displacement expansion minimize re-insertions.
// - Const spatial queries use stack-local traversal buffers and are thread-safe for concurrent reads.
// - Completely decoupled from rendering backends (Vulkan/Metal/raylib) and ECS.
class CDynamicBVH
{
public:
  static constexpr uint32_t kDefaultParallelRayBatchSize = 32u;

  explicit CDynamicBVH(const BVHConfig& _oConfig = BVHConfig{});
  ~CDynamicBVH() noexcept = default;

  CDynamicBVH(const CDynamicBVH&) = delete;
  CDynamicBVH& operator=(const CDynamicBVH&) = delete;
  CDynamicBVH(CDynamicBVH&&) noexcept = default;
  CDynamicBVH& operator=(CDynamicBVH&&) noexcept = default;

  // Pre-allocates contiguous node storage for at least _uProxyCapacity proxies (2 * capacity nodes).
  void Reserve(uint32_t _uProxyCapacity);

  // Removes all proxies and resets the free-list while retaining allocated pool capacity.
  void Clear() noexcept;

  void SetConfig(const BVHConfig& _oConfig) noexcept;
  [[nodiscard]] const BVHConfig& GetConfig() const noexcept;

  // Inserts a new leaf proxy with fat AABB computed from _oTightBounds + m_fFatMargin.
  // Returns kNullProxy if _oTightBounds is invalid.
  [[nodiscard]] ProxyId CreateProxy(
      const core::math::AABB& _oTightBounds,
      const CollisionFilter& _oFilter = CollisionFilter::Default(),
      uint64_t _uUserData = 0ull);

  // Removes a live leaf proxy and returns its nodes to the contiguous free-list.
  void DestroyProxy(ProxyId _iProxyId) noexcept;

  // Updates a proxy's bounds. If _oTightBounds remains contained inside the current fat AABB
  // and _bForceReinsert is false, no tree mutation occurs and false is returned.
  // Otherwise computes a new fat AABB (expanding by m_fFatMargin and predictive displacement),
  // re-inserts the leaf, and returns true.
  bool UpdateProxy(
      ProxyId _iProxyId,
      const core::math::AABB& _oTightBounds,
      const core::math::Vec3& _v3Displacement = core::math::Vec3::Zero(),
      bool _bForceReinsert = false);

  // Updates a proxy's collision filter and propagates filter unions upward to the root.
  void SetProxyFilter(ProxyId _iProxyId, const CollisionFilter& _oFilter) noexcept;

  void SetProxyUserData(ProxyId _iProxyId, uint64_t _uUserData) noexcept;

  // Proxy inspection (O(1)).
  [[nodiscard]] bool IsValidProxy(ProxyId _iProxyId) const noexcept;
  [[nodiscard]] const core::math::AABB& GetFatAABB(ProxyId _iProxyId) const noexcept;
  [[nodiscard]] CollisionFilter GetProxyFilter(ProxyId _iProxyId) const noexcept;
  [[nodiscard]] uint64_t GetProxyUserData(ProxyId _iProxyId) const noexcept;

  // --- Spatial Queries (const, thread-safe for concurrent reads) ---

  // Visits all leaf proxies whose fat AABB intersects _oQueryBounds and whose CollisionFilter
  // symmetrically matches _oFilter.
  void QueryAABBRaw(
      const core::math::AABB& _oQueryBounds,
      const CollisionFilter& _oFilter,
      BVHQueryCallbackFn _pfncCallback,
      void* _pUserContext) const noexcept;

  // Visits all leaf proxies whose fat AABB intersects _oQueryBounds and whose category bits
  // match _uLayerMask ((proxy.m_uCategoryBits & _uLayerMask) != 0).
  void QueryAABBRaw(
      const core::math::AABB& _oQueryBounds,
      CollisionMask _uLayerMask,
      BVHQueryCallbackFn _pfncCallback,
      void* _pUserContext) const noexcept;

  template <typename TCallback>
  void QueryAABB(
      const core::math::AABB& _oQueryBounds,
      const CollisionFilter& _oFilter,
      TCallback&& _fnCallback) const noexcept;

  template <typename TCallback>
  void QueryAABB(
      const core::math::AABB& _oQueryBounds,
      CollisionMask _uLayerMask,
      TCallback&& _fnCallback) const noexcept;

  template <typename TCallback>
  void QueryAABB(
      const core::math::AABB& _oQueryBounds,
      TCallback&& _fnCallback) const noexcept;

  // Clears _vctOutProxies (preserving capacity) and appends all matching proxy IDs.
  void QueryAABB(
      const core::math::AABB& _oQueryBounds,
      const CollisionFilter& _oFilter,
      std::vector<ProxyId>& _vctOutProxies) const;

  void QueryAABB(
      const core::math::AABB& _oQueryBounds,
      CollisionMask _uLayerMask,
      std::vector<ProxyId>& _vctOutProxies) const;

  // Visits every unique overlapping pair (A < B) whose fat AABBs intersect and whose
  // CollisionFilters satisfy ShouldCollide(filterA, filterB).
  void QueryPairsRaw(BVHPairCallbackFn _pfncCallback, void* _pUserContext) const noexcept;

  template <typename TCallback>
  void QueryPairs(TCallback&& _fnCallback) const noexcept;

  // Clears _vctOutPairs (preserving capacity) and outputs all unique overlapping pairs (A < B)
  // that pass both fat AABB intersection and symmetric CollisionFilter compatibility.
  void ComputeOverlapPairs(std::vector<BVHOverlapPair>& _vctOutPairs) const;

  // Ray and swept-AABB traversal against node fat AABBs respecting _oRay.m_uLayerMask (F4-05).
  // Pass _v3HalfExtents == Vec3::Zero() for a pure raycast, or positive half-extents for a sweep.
  void QueryRayRaw(
      const BVHRayInput& _oRay,
      const core::math::Vec3& _v3HalfExtents,
      BVHRayCallbackFn _pfncCallback,
      void* _pUserContext) const noexcept;

  template <
      typename TCallback,
      std::enable_if_t<std::is_invocable_v<TCallback&, ProxyId, float>, int> = 0>
  void QueryRay(const BVHRayInput& _oRay, TCallback&& _fnCallback) const noexcept;

  template <
      typename TCallback,
      std::enable_if_t<std::is_invocable_v<TCallback&, ProxyId, float>, int> = 0>
  void QuerySweptAABB(
      const BVHRayInput& _oRay,
      const core::math::Vec3& _v3HalfExtents,
      TCallback&& _fnCallback) const noexcept;

  // Clears _vctOutProxies (preserving capacity) and appends all candidate leaf proxy IDs
  // intersected by the ray or swept AABB while respecting _oRay.m_uLayerMask.
  void QueryRay(
      const BVHRayInput& _oRay,
      std::vector<ProxyId>& _vctOutProxies) const;

  void QuerySweptAABB(
      const BVHRayInput& _oRay,
      const core::math::Vec3& _v3HalfExtents,
      std::vector<ProxyId>& _vctOutProxies) const;

  // Finds the closest leaf proxy whose fat AABB is intersected by _oRay while respecting
  // _oRay.m_uLayerMask. Zero heap allocations; thread-safe for concurrent read-only calls.
  [[nodiscard]] bool QueryRayClosest(
      const BVHRayInput& _oRay,
      SBVHRayHit& _roOutHit) const noexcept;

  // Sequential batch closest-hit fat-AABB raycasts for _uCount rays into _pOutHits[0.._uCount).
  // Returns the number of rays that hit a leaf proxy. Zero heap allocations.
  uint32_t QueryRayBatch(
      const BVHRayInput* _pRays,
      SBVHRayHit* _pOutHits,
      uint32_t _uCount) const noexcept;

  // Parallel batch closest-hit fat-AABB raycasts dispatched over _rJobSystem::ParallelFor.
  // Produces 100% bit-identical results to the sequential QueryRayBatch overload.
  // Zero heap allocations; safe as long as CDynamicBVH is not mutated concurrently.
  uint32_t QueryRayBatch(
      const BVHRayInput* _pRays,
      SBVHRayHit* _pOutHits,
      uint32_t _uCount,
      core::jobs::CJobSystem& _rJobSystem,
      uint32_t _uBatchSize = kDefaultParallelRayBatchSize) const noexcept;

#if defined(__cpp_lib_span) && (__cpp_lib_span >= 202002L)
  uint32_t QueryRayBatch(
      std::span<const BVHRayInput> _spnRays,
      std::span<SBVHRayHit> _spnOutHits) const noexcept
  {
    const uint32_t uCount = static_cast<uint32_t>(
        _spnRays.size() < _spnOutHits.size() ? _spnRays.size() : _spnOutHits.size());
    return QueryRayBatch(_spnRays.data(), _spnOutHits.data(), uCount);
  }

  uint32_t QueryRayBatch(
      std::span<const BVHRayInput> _spnRays,
      std::span<SBVHRayHit> _spnOutHits,
      core::jobs::CJobSystem& _rJobSystem,
      uint32_t _uBatchSize = kDefaultParallelRayBatchSize) const noexcept
  {
    const uint32_t uCount = static_cast<uint32_t>(
        _spnRays.size() < _spnOutHits.size() ? _spnRays.size() : _spnOutHits.size());
    return QueryRayBatch(_spnRays.data(), _spnOutHits.data(), uCount, _rJobSystem, _uBatchSize);
  }
#endif

  // --- Diagnostics & Validation ---

  [[nodiscard]] uint32_t GetProxyCount() const noexcept;
  [[nodiscard]] uint32_t GetNodeCount() const noexcept;
  [[nodiscard]] uint32_t GetNodeCapacity() const noexcept;
  [[nodiscard]] int32_t GetRootIndex() const noexcept;
  [[nodiscard]] int32_t GetTreeHeight() const noexcept;
  [[nodiscard]] float ComputeSurfaceAreaRatio() const noexcept;

  // Read-only access to the contiguous node pool (for debug rendering in F4-05b and unit tests).
  [[nodiscard]] const std::vector<BVHNode>& GetNodes() const noexcept;

  // Verifies structural invariants: parent/child symmetry, heights, AABB containment,
  // internal filter unions, and free-list integrity.
  [[nodiscard]] bool Validate() const noexcept;

private:
  [[nodiscard]] int32_t AllocateNode();
  void FreeNode(int32_t _iNodeId) noexcept;
  void GrowPool(uint32_t _uNewNodeCapacity);

  void InsertLeaf(int32_t _iLeafId);
  void RemoveLeaf(int32_t _iLeafId) noexcept;

  [[nodiscard]] int32_t FindBestSibling(const core::math::AABB& _oLeafBounds) const noexcept;
  [[nodiscard]] int32_t BalanceNode(int32_t _iNodeId) noexcept;
  void RefitUpward(int32_t _iStartNodeId) noexcept;
  void RefitFiltersUpward(int32_t _iStartNodeId) noexcept;

  [[nodiscard]] core::math::AABB MakeFatAABB(
      const core::math::AABB& _oTightBounds,
      const core::math::Vec3& _v3Displacement) const noexcept;

  std::vector<BVHNode> m_vctNodes;
  BVHConfig m_oConfig;
  int32_t m_iRoot = kNullNode;
  int32_t m_iFreeList = kNullNode;
  uint32_t m_uNodeCount = 0u;
  uint32_t m_uProxyCount = 0u;
};

using DynamicBVH = CDynamicBVH;

// --- Inline template wrappers forwarding to non-virtual raw entry points ---

template <typename TCallback>
inline void CDynamicBVH::QueryAABB(
    const core::math::AABB& _oQueryBounds,
    const CollisionFilter& _oFilter,
    TCallback&& _fnCallback) const noexcept
{
  using CallbackType = std::remove_reference_t<TCallback>;
  QueryAABBRaw(
      _oQueryBounds,
      _oFilter,
      [](ProxyId _iProxyId, void* _pContext) noexcept -> bool
      {
        auto& rFn = *static_cast<CallbackType*>(_pContext);
        if constexpr (std::is_same_v<std::invoke_result_t<CallbackType&, ProxyId>, bool>)
        {
          return rFn(_iProxyId);
        }
        else
        {
          rFn(_iProxyId);
          return true;
        }
      },
      const_cast<void*>(static_cast<const void*>(&_fnCallback)));
}

template <typename TCallback>
inline void CDynamicBVH::QueryAABB(
    const core::math::AABB& _oQueryBounds,
    CollisionMask _uLayerMask,
    TCallback&& _fnCallback) const noexcept
{
  using CallbackType = std::remove_reference_t<TCallback>;
  QueryAABBRaw(
      _oQueryBounds,
      _uLayerMask,
      [](ProxyId _iProxyId, void* _pContext) noexcept -> bool
      {
        auto& rFn = *static_cast<CallbackType*>(_pContext);
        if constexpr (std::is_same_v<std::invoke_result_t<CallbackType&, ProxyId>, bool>)
        {
          return rFn(_iProxyId);
        }
        else
        {
          rFn(_iProxyId);
          return true;
        }
      },
      const_cast<void*>(static_cast<const void*>(&_fnCallback)));
}

template <typename TCallback>
inline void CDynamicBVH::QueryAABB(
    const core::math::AABB& _oQueryBounds,
    TCallback&& _fnCallback) const noexcept
{
  QueryAABB(_oQueryBounds, CollisionFilter::All(), static_cast<TCallback&&>(_fnCallback));
}

template <typename TCallback>
inline void CDynamicBVH::QueryPairs(TCallback&& _fnCallback) const noexcept
{
  using CallbackType = std::remove_reference_t<TCallback>;
  QueryPairsRaw(
      [](ProxyId _iProxyA, ProxyId _iProxyB, void* _pContext) noexcept -> bool
      {
        auto& rFn = *static_cast<CallbackType*>(_pContext);
        if constexpr (std::is_same_v<std::invoke_result_t<CallbackType&, ProxyId, ProxyId>, bool>)
        {
          return rFn(_iProxyA, _iProxyB);
        }
        else
        {
          rFn(_iProxyA, _iProxyB);
          return true;
        }
      },
      const_cast<void*>(static_cast<const void*>(&_fnCallback)));
}

template <
    typename TCallback,
    std::enable_if_t<std::is_invocable_v<TCallback&, ProxyId, float>, int>>
inline void CDynamicBVH::QueryRay(const BVHRayInput& _oRay, TCallback&& _fnCallback) const noexcept
{
  QuerySweptAABB(_oRay, core::math::Vec3::Zero(), static_cast<TCallback&&>(_fnCallback));
}

template <
    typename TCallback,
    std::enable_if_t<std::is_invocable_v<TCallback&, ProxyId, float>, int>>
inline void CDynamicBVH::QuerySweptAABB(
    const BVHRayInput& _oRay,
    const core::math::Vec3& _v3HalfExtents,
    TCallback&& _fnCallback) const noexcept
{
  using CallbackType = std::remove_reference_t<TCallback>;
  QueryRayRaw(
      _oRay,
      _v3HalfExtents,
      [](ProxyId _iProxyId, float _fMaxDistance, void* _pContext) noexcept -> float
      {
        auto& rFn = *static_cast<CallbackType*>(_pContext);
        return rFn(_iProxyId, _fMaxDistance);
      },
      const_cast<void*>(static_cast<const void*>(&_fnCallback)));
}

} // namespace physics
