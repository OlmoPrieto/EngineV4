#include <catch2/catch_test_macros.hpp>

#include "core/jobs/JobSystem.h"
#include "core/math/AABB.h"
#include "core/math/Frustum.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Vec3.h"
#include "render/FrustumCuller.h"
#include "render/PbrPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{

[[nodiscard]] std::uint32_t XorShift32(std::uint32_t& _ruState) noexcept
{
  std::uint32_t uX = _ruState;
  uX ^= uX << 13u;
  uX ^= uX >> 17u;
  uX ^= uX << 5u;
  _ruState = uX;
  return uX;
}

[[nodiscard]] float RandRange(std::uint32_t& _ruState, float _fMin, float _fMax) noexcept
{
  const float fUnit = static_cast<float>(XorShift32(_ruState) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
  return _fMin + fUnit * (_fMax - _fMin);
}

[[nodiscard]] core::math::Mat4 MakeDefaultReverseZViewProj() noexcept
{
  const core::math::Mat4 m4View = core::math::Mat4::LookAt(
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3(0.0f, 0.0f, -1.0f),
      core::math::Vec3(0.0f, 1.0f, 0.0f));
  const core::math::Mat4 m4Proj = core::math::Mat4::PerspectiveReverseZ(
      core::math::Radians(60.0f),
      16.0f / 9.0f,
      1.0f,
      100.0f);
  return m4Proj * m4View;
}

} // namespace

TEST_CASE("F5-03a: Frustum culling classifies inside, 6 outside planes, and partial intersections (Reverse-Z)",
          "[render][frustum_culling]")
{
  const core::math::Mat4 m4ViewProj = MakeDefaultReverseZViewProj();
  const core::math::Frustum oRefFrustum = core::math::Frustum::FromViewProj(m4ViewProj, true);
  const render::SCullFrustum oCullFrustum = render::SCullFrustum::FromViewProj(m4ViewProj, true);

  // At z = -10 with fovY = 60 deg, halfHeight = 10 * tan(30 deg) ~= 5.7735,
  // halfWidth = halfHeight * (16/9) ~= 10.264.
  const std::vector<core::math::AABB> vctBoxes = {
      // 0: Fully inside frustum.
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -10.0f), core::math::Vec3(1.0f)),
      // 1: Outside Left plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(-25.0f, 0.0f, -10.0f), core::math::Vec3(1.0f)),
      // 2: Outside Right plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(25.0f, 0.0f, -10.0f), core::math::Vec3(1.0f)),
      // 3: Outside Bottom plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, -15.0f, -10.0f), core::math::Vec3(1.0f)),
      // 4: Outside Top plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 15.0f, -10.0f), core::math::Vec3(1.0f)),
      // 5: Outside Reverse-Z Near plane (in front of near = 1.0, i.e. z > -1.0).
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -0.25f), core::math::Vec3(0.25f)),
      // 6: Behind camera completely.
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, 10.0f), core::math::Vec3(1.0f)),
      // 7: Outside Reverse-Z Far plane (beyond far = 100.0, i.e. z < -100.0).
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -110.0f), core::math::Vec3(2.0f)),
      // 8: Partially intersecting Left plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(-10.5f, 0.0f, -10.0f), core::math::Vec3(1.5f)),
      // 9: Partially intersecting Right plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(10.5f, 0.0f, -10.0f), core::math::Vec3(1.5f)),
      // 10: Partially intersecting Bottom plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, -6.0f, -10.0f), core::math::Vec3(1.0f)),
      // 11: Partially intersecting Top plane.
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 6.0f, -10.0f), core::math::Vec3(1.0f)),
      // 12: Partially intersecting Reverse-Z Near plane (straddles z = -1.0).
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -1.0f), core::math::Vec3(0.5f)),
      // 13: Partially intersecting Reverse-Z Far plane (straddles z = -100.0).
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -100.0f), core::math::Vec3(1.5f)),
      // 14: Huge AABB enclosing the entire frustum.
      core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -50.0f), core::math::Vec3(200.0f)),
  };

  const std::vector<std::uint8_t> vctExpected = {
      1u, // 0: inside
      0u, // 1: outside left
      0u, // 2: outside right
      0u, // 3: outside bottom
      0u, // 4: outside top
      0u, // 5: outside near
      0u, // 6: behind camera
      0u, // 7: outside far
      1u, // 8: intersecting left
      1u, // 9: intersecting right
      1u, // 10: intersecting bottom
      1u, // 11: intersecting top
      1u, // 12: intersecting near
      1u, // 13: intersecting far
      1u, // 14: encloses frustum
  };

  render::CFrustumCuller oCuller;
  oCuller.Reserve(static_cast<std::uint32_t>(vctBoxes.size()));

  SECTION("AoS CullAABBs matches expected and Frustum::IntersectsAABB")
  {
    const render::SFrustumCullStats oStats = oCuller.CullAABBs(
        oRefFrustum, vctBoxes.data(), static_cast<std::uint32_t>(vctBoxes.size()), nullptr, true);

    REQUIRE(oStats.m_uTotalCount == 15u);
    REQUIRE(oStats.m_uVisibleCount == 8u);
    REQUIRE(oStats.m_uCulledCount == 7u);
    REQUIRE_FALSE(oStats.m_bUsedParallelFor);

    for (std::uint32_t uIdx = 0u; uIdx < vctBoxes.size(); ++uIdx)
    {
      CHECK(oCuller.GetVisibilityFlags()[uIdx] == vctExpected[uIdx]);
      CHECK(oCuller.IsVisible(uIdx) == (vctExpected[uIdx] != 0u));
      CHECK(oRefFrustum.IntersectsAABB(vctBoxes[uIdx]) == (vctExpected[uIdx] != 0u));
    }

    const std::vector<std::uint32_t> vctExpectedIndices = {0u, 8u, 9u, 10u, 11u, 12u, 13u, 14u};
    CHECK(oCuller.GetVisibleIndices() == vctExpectedIndices);
  }

  SECTION("SoA CullSoA matches AoS and Frustum::IntersectsAABB")
  {
    render::SCullBoundsSoA oSoA;
    oSoA.SetFromAABBs(vctBoxes.data(), static_cast<std::uint32_t>(vctBoxes.size()));

    const render::SFrustumCullStats oStats = oCuller.CullSoA(oCullFrustum, oSoA, nullptr, true);
    REQUIRE(oStats.m_uTotalCount == 15u);
    REQUIRE(oStats.m_uVisibleCount == 8u);
    REQUIRE(oStats.m_uCulledCount == 7u);
    CHECK(oCuller.GetVisibilityFlags() == vctExpected);
  }

  SECTION("Infinite Reverse-Z perspective keeps very distant AABBs visible")
  {
    const core::math::Mat4 m4View = core::math::Mat4::LookAt(
        core::math::Vec3(0.0f, 0.0f, 0.0f),
        core::math::Vec3(0.0f, 0.0f, -1.0f),
        core::math::Vec3(0.0f, 1.0f, 0.0f));
    const core::math::Mat4 m4InfProj = core::math::Mat4::PerspectiveReverseZInfinite(
        core::math::Radians(60.0f), 16.0f / 9.0f, 1.0f);
    const render::SCullFrustum oInfFrustum = render::SCullFrustum::FromViewProj(m4InfProj * m4View, true);

    const core::math::AABB aBoxes[2] = {
        core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -50000.0f), core::math::Vec3(2.0f)),
        core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, 5.0f), core::math::Vec3(1.0f)),
    };
    const render::SFrustumCullStats oStats = oCuller.CullAABBs(oInfFrustum, aBoxes, 2u, nullptr, true);
    REQUIRE(oStats.m_uVisibleCount == 1u);
    CHECK(oCuller.IsVisible(0u));
    CHECK_FALSE(oCuller.IsVisible(1u));
  }

  SECTION("Orthographic Reverse-Z projection culls accurately on all 6 faces")
  {
    const core::math::Mat4 m4Ortho = core::math::Mat4::OrthographicReverseZ(-10.0f, 10.0f, -5.0f, 5.0f, 1.0f, 50.0f);
    const render::SCullFrustum oOrthoFrustum = render::SCullFrustum::FromViewProj(m4Ortho, true);

    const core::math::AABB aBoxes[4] = {
        core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -25.0f), core::math::Vec3(1.0f)),
        core::math::AABB::FromCenterExtents(core::math::Vec3(12.0f, 0.0f, -25.0f), core::math::Vec3(1.0f)),
        core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -0.2f), core::math::Vec3(0.2f)),
        core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -55.0f), core::math::Vec3(1.0f)),
    };
    const render::SFrustumCullStats oStats = oCuller.CullAABBs(oOrthoFrustum, aBoxes, 4u, nullptr, true);
    REQUIRE(oStats.m_uVisibleCount == 1u);
    CHECK(oCuller.IsVisible(0u));
    CHECK_FALSE(oCuller.IsVisible(1u));
    CHECK_FALSE(oCuller.IsVisible(2u));
    CHECK_FALSE(oCuller.IsVisible(3u));
  }
}

TEST_CASE("F5-03a: Deterministic 100% parity between sequential and ParallelFor on large AABB array",
          "[render][frustum_culling]")
{
  // Intentionally non-multiple of 4 and non-multiple of batch size to exercise SIMD + tail paths.
  constexpr std::uint32_t kBoxCount = 10003u;

  std::vector<core::math::AABB> vctBoxes;
  vctBoxes.reserve(kBoxCount);

  std::uint32_t uSeed = 0x5A17C0DEu;
  for (std::uint32_t uIdx = 0u; uIdx < kBoxCount; ++uIdx)
  {
    const core::math::Vec3 v3Center(
        RandRange(uSeed, -120.0f, 120.0f),
        RandRange(uSeed, -80.0f, 80.0f),
        RandRange(uSeed, -160.0f, 40.0f));
    const core::math::Vec3 v3Extents(
        RandRange(uSeed, 0.05f, 4.0f),
        RandRange(uSeed, 0.05f, 4.0f),
        RandRange(uSeed, 0.05f, 4.0f));
    vctBoxes.push_back(core::math::AABB::FromCenterExtents(v3Center, v3Extents));
  }

  const core::math::Mat4 m4View = core::math::Mat4::LookAt(
      core::math::Vec3(12.0f, 8.0f, 15.0f),
      core::math::Vec3(-5.0f, 2.0f, -45.0f),
      core::math::Vec3(0.0f, 1.0f, 0.0f));
  const core::math::Mat4 m4Proj = core::math::Mat4::PerspectiveReverseZ(
      core::math::Radians(65.0f),
      16.0f / 9.0f,
      0.5f,
      140.0f);
  const core::math::Mat4 m4ViewProj = m4Proj * m4View;
  const core::math::Frustum oRefFrustum = core::math::Frustum::FromViewProj(m4ViewProj, true);
  const render::SCullFrustum oCullFrustum = render::SCullFrustum::FromFrustum(oRefFrustum);

  render::SCullBoundsSoA oBoundsSoA;
  oBoundsSoA.Reserve(kBoxCount);
  oBoundsSoA.SetFromAABBs(vctBoxes.data(), kBoxCount);

  // Reference via core::math::Frustum::IntersectsAABB.
  std::vector<std::uint8_t> vctRefVisibility(kBoxCount, 0u);
  std::uint32_t uRefVisible = 0u;
  for (std::uint32_t uIdx = 0u; uIdx < kBoxCount; ++uIdx)
  {
    const bool bVis = oRefFrustum.IntersectsAABB(vctBoxes[uIdx]);
    vctRefVisibility[uIdx] = static_cast<std::uint8_t>(bVis ? 1u : 0u);
    uRefVisible += static_cast<std::uint32_t>(bVis);
  }
  REQUIRE(uRefVisible > 500u);
  REQUIRE(uRefVisible < kBoxCount - 500u);

  render::CFrustumCuller oSeqCuller;
  oSeqCuller.Reserve(kBoxCount);
  const render::SFrustumCullStats oSeqSoAStats =
      oSeqCuller.CullSoA(oCullFrustum, oBoundsSoA, nullptr, true);

  REQUIRE(oSeqSoAStats.m_uTotalCount == kBoxCount);
  REQUIRE(oSeqSoAStats.m_uVisibleCount == uRefVisible);
  REQUIRE(oSeqSoAStats.m_uCulledCount == kBoxCount - uRefVisible);
  REQUIRE_FALSE(oSeqSoAStats.m_bUsedParallelFor);
  REQUIRE(oSeqCuller.GetVisibilityFlags() == vctRefVisibility);

  // Single-threaded CJobSystem (workerCount == 0) fallback must stay deterministic and inline.
  core::jobs::CJobSystem oSingleJobSystem;
  REQUIRE(oSingleJobSystem.Init(0u));
  render::CFrustumCuller oSingleCuller;
  oSingleCuller.Reserve(kBoxCount);
  const render::SFrustumCullStats oSingleStats =
      oSingleCuller.CullSoA(oCullFrustum, oBoundsSoA, &oSingleJobSystem, true);
  REQUIRE_FALSE(oSingleStats.m_bUsedParallelFor);
  REQUIRE(oSingleCuller.GetVisibilityFlags() == oSeqCuller.GetVisibilityFlags());
  REQUIRE(oSingleCuller.GetVisibleIndices() == oSeqCuller.GetVisibleIndices());
  oSingleJobSystem.Shutdown();

  // Multi-threaded CJobSystem (4 workers) via ParallelFor.
  core::jobs::CJobSystem oParallelJobSystem;
  REQUIRE(oParallelJobSystem.Init(4u));

  render::SFrustumCullConfig oConfig{};
  oConfig.m_uParallelThreshold = 256u;
  oConfig.m_uParallelBatchSize = 128u;

  render::CFrustumCuller oParSoACuller;
  oParSoACuller.Reserve(kBoxCount);
  oParSoACuller.SetConfig(oConfig);
  const render::SFrustumCullStats oParSoAStats =
      oParSoACuller.CullSoA(oCullFrustum, oBoundsSoA, &oParallelJobSystem, true);

  REQUIRE(oParSoAStats.m_bUsedParallelFor);
  REQUIRE(oParSoAStats.m_uTotalCount == oSeqSoAStats.m_uTotalCount);
  REQUIRE(oParSoAStats.m_uVisibleCount == oSeqSoAStats.m_uVisibleCount);
  REQUIRE(oParSoAStats.m_uCulledCount == oSeqSoAStats.m_uCulledCount);
  REQUIRE(oParSoACuller.GetVisibilityFlags() == oSeqCuller.GetVisibilityFlags());
  REQUIRE(oParSoACuller.GetVisibleIndices() == oSeqCuller.GetVisibleIndices());

  render::CFrustumCuller oParAoSCuller;
  oParAoSCuller.Reserve(kBoxCount);
  oParAoSCuller.SetConfig(oConfig);
  const render::SFrustumCullStats oParAoSStats =
      oParAoSCuller.CullAABBs(oCullFrustum, vctBoxes.data(), kBoxCount, &oParallelJobSystem, true);

  REQUIRE(oParAoSStats.m_bUsedParallelFor);
  REQUIRE(oParAoSStats.m_uVisibleCount == oSeqSoAStats.m_uVisibleCount);
  REQUIRE(oParAoSCuller.GetVisibilityFlags() == oSeqCuller.GetVisibilityFlags());
  REQUIRE(oParAoSCuller.GetVisibleIndices() == oSeqCuller.GetVisibleIndices());

  oParallelJobSystem.Shutdown();
}

TEST_CASE("F5-03a: Edge cases (0 elements, tail sizes, degenerate, invalid, NaN, infinite AABBs)",
          "[render][frustum_culling]")
{
  const core::math::Mat4 m4ViewProj = MakeDefaultReverseZViewProj();
  const render::SCullFrustum oFrustum = render::SCullFrustum::FromViewProj(m4ViewProj, true);

  render::CFrustumCuller oCuller;

  SECTION("Empty / null inputs return zero stats cleanly")
  {
    render::SCullBoundsSoA oEmptyBounds;
    const render::SFrustumCullStats oStatsSoA = oCuller.CullSoA(oFrustum, oEmptyBounds, nullptr, true);
    CHECK(oStatsSoA.m_uTotalCount == 0u);
    CHECK(oStatsSoA.m_uVisibleCount == 0u);
    CHECK(oStatsSoA.m_uCulledCount == 0u);
    CHECK(oCuller.GetVisibilityFlags().empty());
    CHECK(oCuller.GetVisibleIndices().empty());
    CHECK_FALSE(oCuller.IsVisible(0u));

    const render::SFrustumCullStats oStatsAoS = oCuller.CullAABBs(oFrustum, nullptr, 0u, nullptr, true);
    CHECK(oStatsAoS.m_uTotalCount == 0u);
    CHECK(oStatsAoS.m_uVisibleCount == 0u);
    CHECK(oStatsAoS.m_uCulledCount == 0u);
  }

  SECTION("Degenerate, invalid, NaN, and infinite AABBs behave deterministically")
  {
    const float fInf = std::numeric_limits<float>::infinity();
    const float fNan = std::numeric_limits<float>::quiet_NaN();

    const std::vector<core::math::AABB> vctEdgeBoxes = {
        // 0: Degenerate point AABB inside frustum.
        core::math::AABB(core::math::Vec3(0.0f, 0.0f, -10.0f), core::math::Vec3(0.0f, 0.0f, -10.0f)),
        // 1: Degenerate point AABB outside frustum.
        core::math::AABB(core::math::Vec3(0.0f, 0.0f, 10.0f), core::math::Vec3(0.0f, 0.0f, 10.0f)),
        // 2: Zero-thickness horizontal plane inside frustum.
        core::math::AABB(core::math::Vec3(-5.0f, 0.0f, -15.0f), core::math::Vec3(5.0f, 0.0f, -5.0f)),
        // 3: Inverted / empty AABB (AABB::Empty()).
        core::math::AABB::Empty(),
        // 4: Inverted finite AABB (min > max).
        core::math::AABB(core::math::Vec3(2.0f, 2.0f, -8.0f), core::math::Vec3(-2.0f, -2.0f, -12.0f)),
        // 5: NaN AABB.
        core::math::AABB(core::math::Vec3(fNan, 0.0f, -10.0f), core::math::Vec3(1.0f, 1.0f, -9.0f)),
        // 6: Infinite AABB (-inf, +inf) covering all space -> must be visible without NaN.
        core::math::AABB(core::math::Vec3(-fInf, -fInf, -fInf), core::math::Vec3(fInf, fInf, fInf)),
    };

    const std::vector<std::uint8_t> vctExpected = {1u, 0u, 1u, 0u, 0u, 0u, 1u};

    // Test both AoS and SoA paths (7 items exercises 4-wide SIMD + 3-item scalar tail).
    const render::SFrustumCullStats oAoSStats = oCuller.CullAABBs(
        oFrustum, vctEdgeBoxes.data(), static_cast<std::uint32_t>(vctEdgeBoxes.size()), nullptr, true);
    REQUIRE(oAoSStats.m_uTotalCount == 7u);
    REQUIRE(oAoSStats.m_uVisibleCount == 3u);
    CHECK(oCuller.GetVisibilityFlags() == vctExpected);

    render::SCullBoundsSoA oSoA;
    oSoA.SetFromAABBs(vctEdgeBoxes.data(), static_cast<std::uint32_t>(vctEdgeBoxes.size()));
    const render::SFrustumCullStats oSoAStats = oCuller.CullSoA(oFrustum, oSoA, nullptr, true);
    REQUIRE(oSoAStats.m_uVisibleCount == 3u);
    CHECK(oCuller.GetVisibilityFlags() == vctExpected);
  }

  SECTION("Unnormalized frustum planes produce identical visibility")
  {
    const render::SCullFrustum oUnnormFrustum = render::SCullFrustum::FromViewProj(m4ViewProj, false);
    const core::math::AABB aBoxes[3] = {
        core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -15.0f), core::math::Vec3(1.0f)),
        core::math::AABB::FromCenterExtents(core::math::Vec3(50.0f, 0.0f, -15.0f), core::math::Vec3(1.0f)),
        core::math::AABB::FromCenterExtents(core::math::Vec3(0.0f, 0.0f, -120.0f), core::math::Vec3(1.0f)),
    };
    const render::SFrustumCullStats oStats = oCuller.CullAABBs(oUnnormFrustum, aBoxes, 3u, nullptr, false);
    REQUIRE(oStats.m_uVisibleCount == 1u);
    CHECK(oCuller.IsVisible(0u));
    CHECK_FALSE(oCuller.IsVisible(1u));
    CHECK_FALSE(oCuller.IsVisible(2u));
  }
}

TEST_CASE("F5-03a: CPbrPass optional CPU frustum culling skips out-of-frustum draws",
          "[render][frustum_culling][pbr]")
{
  std::unique_ptr<render::IRenderDevice> spDevice = render::CreateHeadlessDevice();
  REQUIRE(spDevice != nullptr);
  render::WindowDesc oWinDesc{};
  oWinDesc.width = 640;
  oWinDesc.height = 360;
  oWinDesc.title = "FrustumCullTest";
  REQUIRE(spDevice->Initialize(oWinDesc));

  render::CPbrPass oPbrPass;
  std::string sError;
  REQUIRE(oPbrPass.Initialize(*spDevice, render::Backend::Vulkan, &sError));
  REQUIRE_FALSE(oPbrPass.IsFrustumCullingEnabled());

  // Create dummy vertex/index buffers for submission.
  render::BufferDesc oVbDesc{};
  oVbDesc.size = 256u;
  oVbDesc.usage = render::BufferUsage::Vertex;
  const render::Buffer oVb = spDevice->CreateBuffer(oVbDesc);

  render::BufferDesc oIbDesc{};
  oIbDesc.size = 64u;
  oIbDesc.usage = render::BufferUsage::Index;
  const render::Buffer oIb = spDevice->CreateBuffer(oIbDesc);
  REQUIRE(oVb);
  REQUIRE(oIb);

  oPbrPass.SetFrustumCullingEnabled(true, nullptr);
  REQUIRE(oPbrPass.IsFrustumCullingEnabled());

  const core::math::Mat4 m4Proj = core::math::Mat4::PerspectiveReverseZ(
      core::math::Radians(60.0f), 16.0f / 9.0f, 0.5f, 100.0f);
  const core::math::Mat4 m4ViewForward = core::math::Mat4::LookAt(
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3(0.0f, 0.0f, -1.0f),
      core::math::Vec3(0.0f, 1.0f, 0.0f));
  const core::math::Mat4 m4ViewBackward = core::math::Mat4::LookAt(
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3(0.0f, 0.0f, 1.0f),
      core::math::Vec3(0.0f, 1.0f, 0.0f));

  auto fnRunFrame = [&](const core::math::Mat4& _m4ViewProj) {
    REQUIRE(spDevice->BeginFrame(render::Color{0, 0, 0, 255}));
    oPbrPass.BeginPass(render::MakeDefaultPbrLightScene(), _m4ViewProj, core::math::Vec3::Zero());
    const std::uint32_t uMatIdx = oPbrPass.AddMaterial(render::SGpuMaterialData{});
    REQUIRE(uMatIdx != render::kInvalidBindlessIndex);

    // Draw 0: In front of camera (-Z) with world bounds.
    render::SPbrDrawItem oInFront{};
    oInFront.m_oVertices = {oVb, 0u, 256u};
    oInFront.m_oIndices = {oIb, 0u, 64u};
    oInFront.m_uIndexCount = 3u;
    oInFront.m_uMaterialIndex = uMatIdx;
    oInFront.m_bHasWorldBounds = true;
    oInFront.m_oWorldBounds = core::math::AABB::FromCenterExtents(
        core::math::Vec3(0.0f, 0.0f, -10.0f), core::math::Vec3(1.0f));
    REQUIRE(oPbrPass.SubmitDraw(oInFront));

    // Draw 1: Far to the side (outside both forward and backward frustums) with world bounds.
    render::SPbrDrawItem oOffSide{};
    oOffSide = oInFront;
    oOffSide.m_oWorldBounds = core::math::AABB::FromCenterExtents(
        core::math::Vec3(500.0f, 0.0f, -10.0f), core::math::Vec3(1.0f));
    REQUIRE(oPbrPass.SubmitDraw(oOffSide));

    // Draw 2: Unbounded draw (m_bHasWorldBounds == false) -> never culled.
    render::SPbrDrawItem oUnbounded{};
    oUnbounded = oInFront;
    oUnbounded.m_bHasWorldBounds = false;
    REQUIRE(oPbrPass.SubmitDraw(oUnbounded));

    oPbrPass.Execute(*spDevice);
    spDevice->EndFrame();
  };

  // Looking towards -Z: Draw 0 (visible) + Draw 2 (unbounded) drawn; Draw 1 culled.
  fnRunFrame(m4Proj * m4ViewForward);
  CHECK(oPbrPass.GetLastFrameDrawCount() == 2u);
  CHECK(oPbrPass.GetLastFrameCulledDrawCount() == 1u);

  // Looking away (+Z): Draw 0 and Draw 1 both culled; only unbounded Draw 2 drawn.
  fnRunFrame(m4Proj * m4ViewBackward);
  CHECK(oPbrPass.GetLastFrameDrawCount() == 1u);
  CHECK(oPbrPass.GetLastFrameCulledDrawCount() == 2u);

  // Disabling frustum culling draws all 3 items even when looking away.
  oPbrPass.SetFrustumCullingEnabled(false, nullptr);
  fnRunFrame(m4Proj * m4ViewBackward);
  CHECK(oPbrPass.GetLastFrameDrawCount() == 3u);
  CHECK(oPbrPass.GetLastFrameCulledDrawCount() == 0u);

  spDevice->DestroyBuffer(oIb);
  spDevice->DestroyBuffer(oVb);
  oPbrPass.Shutdown(*spDevice);
  spDevice->Shutdown();
}
