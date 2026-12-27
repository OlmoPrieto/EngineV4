#include "catch2/catch_approx.hpp"
#include "catch2/catch_test_macros.hpp"

#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "physics/CapsuleController.h"
#include "physics/ConvexHull.h"
#include "physics/PhysicsWorld.h"
#include "render/CubeOrbitDemo.h"
#include "render/DebugDraw.h"
#include "render/DebugLinePass.h"
#include "render/ImGuiPass.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cmath>
#include <limits>
#include <string>

using core::math::AABB;
using core::math::Mat4;
using core::math::Quat;
using core::math::Vec3;

namespace
{
  void BuildFloorAndRampsWorld(physics::CPhysicsWorld &rWorld)
  {
    rWorld.Clear();
    rWorld.Reserve(16u);

    // Flat floor: top at y = 0.0.
    physics::SPhysicsBodyDesc oFloor{};
    oFloor.m_eType = physics::EBodyType::Static;
    oFloor.m_v3Position = Vec3(0.0f, -0.25f, 0.0f);
    oFloor.m_oShape = physics::SBodyShape::MakeBox(Vec3(12.0f, 0.25f, 6.0f));
    oFloor.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
    REQUIRE(rWorld.CreateBody(oFloor).IsValid());

    // Ascending ramp: (x = -1.5, y = 0.0) -> (x = 1.5, y = 1.2) (~21.8 deg).
    const float fSpanX = 3.0f;
    const float fRiseY = 1.2f;
    const float fAngle = std::atan2(fRiseY, fSpanX);
    const float fHalfLen = 0.5f * std::sqrt(fSpanX * fSpanX + fRiseY * fRiseY);
    const float fHalfThick = 0.1f;
    const float fSinA = std::sin(fAngle);
    const float fCosA = std::cos(fAngle);

    physics::SPhysicsBodyDesc oRampUp{};
    oRampUp.m_eType = physics::EBodyType::Static;
    oRampUp.m_v3Position = Vec3(fHalfThick * fSinA, 0.5f * fRiseY - fHalfThick * fCosA, 0.0f);
    oRampUp.m_qRotation = Quat::FromAxisAngle(Vec3::UnitZ(), fAngle);
    oRampUp.m_oShape = physics::SBodyShape::MakeBox(Vec3(fHalfLen, fHalfThick, 2.0f));
    oRampUp.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
    REQUIRE(rWorld.CreateBody(oRampUp).IsValid());

    // Raised platform: x in [1.5, 4.5], top at y = 1.2.
    physics::SPhysicsBodyDesc oPlatform{};
    oPlatform.m_eType = physics::EBodyType::Static;
    oPlatform.m_v3Position = Vec3(3.0f, 0.6f, 0.0f);
    oPlatform.m_oShape = physics::SBodyShape::MakeBox(Vec3(1.5f, 0.6f, 2.0f));
    oPlatform.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
    REQUIRE(rWorld.CreateBody(oPlatform).IsValid());

    // Descending ramp: (x = 4.5, y = 1.2) -> (x = 7.5, y = 0.0).
    physics::SPhysicsBodyDesc oRampDown{};
    oRampDown.m_eType = physics::EBodyType::Static;
    oRampDown.m_v3Position = Vec3(6.0f - fHalfThick * fSinA, 0.5f * fRiseY - fHalfThick * fCosA, 0.0f);
    oRampDown.m_qRotation = Quat::FromAxisAngle(Vec3::UnitZ(), -fAngle);
    oRampDown.m_oShape = physics::SBodyShape::MakeBox(Vec3(fHalfLen, fHalfThick, 2.0f));
    oRampDown.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
    REQUIRE(rWorld.CreateBody(oRampDown).IsValid());

    // Vertical wall at z = -3.0.
    physics::SPhysicsBodyDesc oWall{};
    oWall.m_eType = physics::EBodyType::Static;
    oWall.m_v3Position = Vec3(0.0f, 1.0f, -3.0f);
    oWall.m_oShape = physics::SBodyShape::MakeBox(Vec3(5.0f, 1.0f, 0.25f));
    oWall.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
    REQUIRE(rWorld.CreateBody(oWall).IsValid());
  }
} // namespace

TEST_CASE("CDebugDraw emits exact primitive geometry, rejects NaNs, and respects capacity cap",
          "[render][debugdraw][headless]")
{
  render::CDebugDraw oDraw(64u);
  REQUIRE(oDraw.IsEmpty());
  REQUIRE(oDraw.GetMaxSegments() == 64u);

  const float fNan = std::numeric_limits<float>::quiet_NaN();
  CHECK_FALSE(oDraw.DrawLine(Vec3(fNan, 0.0f, 0.0f), Vec3(1.0f, 0.0f, 0.0f), render::Color{255, 0, 0, 255}));
  CHECK(oDraw.IsEmpty());

  // AABB -> 12 edges.
  oDraw.DrawAABB(AABB(Vec3(-1.0f, -2.0f, -3.0f), Vec3(1.0f, 2.0f, 3.0f)), render::Color{255, 200, 50, 255});
  CHECK(oDraw.GetSegmentCount() == 12u);
  CHECK(oDraw.GetVertexCount() == 24u);

  // OBB -> +12 edges.
  oDraw.DrawOBB(Vec3(2.0f, 1.0f, 0.0f), Vec3(0.5f, 0.5f, 0.5f),
                Quat::FromAxisAngle(Vec3::UnitY(), core::math::kHalfPi * 0.5f), render::Color{80, 220, 240, 255});
  CHECK(oDraw.GetSegmentCount() == 24u);

  // Vector -> +5 edges (shaft + 4 arrowhead prongs); zero vector emits 0.
  oDraw.DrawVector(Vec3::Zero(), Vec3::Zero(), render::Color{255, 255, 255, 255});
  CHECK(oDraw.GetSegmentCount() == 24u);
  oDraw.DrawVector(Vec3::Zero(), Vec3(0.0f, 2.0f, 0.0f), render::Color{0, 255, 0, 255});
  CHECK(oDraw.GetSegmentCount() == 29u);

  // Capacity cap: fill remaining 35 segments, then overflow by 3.
  for (std::uint32_t uIdx = 0u; uIdx < 35u; ++uIdx)
    REQUIRE(oDraw.DrawLine(Vec3::Zero(), Vec3(1.0f, 0.0f, 0.0f), render::Color{255, 255, 255, 255}));
  CHECK(oDraw.GetSegmentCount() == 64u);
  CHECK(oDraw.GetDroppedSegmentCount() == 0u);

  for (std::uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
    CHECK_FALSE(oDraw.DrawLine(Vec3::Zero(), Vec3(1.0f, 0.0f, 0.0f), render::Color{255, 255, 255, 255}));
  CHECK(oDraw.GetSegmentCount() == 64u);
  CHECK(oDraw.GetDroppedSegmentCount() == 3u);

  // Clear retains reserved capacity without reallocating.
  const std::size_t uCapBefore = oDraw.GetVertices().capacity();
  oDraw.Clear();
  CHECK(oDraw.IsEmpty());
  CHECK(oDraw.GetDroppedSegmentCount() == 0u);
  CHECK(oDraw.GetVertices().capacity() == uCapBefore);

  // Sphere (3 * 12 = 36 segments).
  oDraw.DrawSphere(Vec3::Zero(), 1.0f, render::Color{100, 200, 255, 255}, 12u);
  CHECK(oDraw.GetSegmentCount() == 36u);

  // Capsule (2 rings * 8 + 4 rails + 4 half-arcs * 4 = 36 segments -> 28 fit in remaining 28).
  oDraw.Clear();
  oDraw.DrawCapsule(Vec3(0.0f, 0.5f, 0.0f), Vec3(0.0f, 1.5f, 0.0f), 0.35f, render::Color{90, 255, 120, 255}, 8u);
  CHECK(oDraw.GetSegmentCount() == 36u);
}

TEST_CASE("CDebugDraw::DrawPhysicsWorld visualizes BVH AABBs, colliders, and velocity vectors",
          "[render][debugdraw][physics][headless]")
{
  physics::CPhysicsWorld oWorld;
  oWorld.Reserve(16u);

  physics::SPhysicsBodyDesc oStaticBox{};
  oStaticBox.m_eType = physics::EBodyType::Static;
  oStaticBox.m_v3Position = Vec3(0.0f, -0.5f, 0.0f);
  oStaticBox.m_oShape = physics::SBodyShape::MakeBox(Vec3(5.0f, 0.5f, 5.0f));
  REQUIRE(oWorld.CreateBody(oStaticBox).IsValid());

  physics::SPhysicsBodyDesc oDynamicSphere{};
  oDynamicSphere.m_eType = physics::EBodyType::Dynamic;
  oDynamicSphere.m_v3Position = Vec3(0.0f, 2.0f, 0.0f);
  oDynamicSphere.m_v3LinearVelocity = Vec3(2.0f, 0.0f, 0.0f);
  oDynamicSphere.m_oShape = physics::SBodyShape::MakeSphere(0.5f);
  REQUIRE(oWorld.CreateBody(oDynamicSphere).IsValid());

  physics::SPhysicsBodyDesc oKinematicCap{};
  oKinematicCap.m_eType = physics::EBodyType::Kinematic;
  oKinematicCap.m_v3Position = Vec3(2.0f, 1.0f, 0.0f);
  oKinematicCap.m_oShape = physics::SBodyShape::MakeCapsule(0.5f, 0.35f);
  REQUIRE(oWorld.CreateBody(oKinematicCap).IsValid());

  render::CDebugDraw oDraw(4096u);
  render::SPhysicsDebugDrawOptions oOpts{};
  oOpts.m_uCircleSegments = 8u;
  oDraw.DrawPhysicsWorld(oWorld, oOpts);

  // 3 BVH AABBs (36) + Box OBB (12) + Sphere (24) + Capsule (36) + 1 velocity vector (5) = 113 segments.
  CHECK(oDraw.GetSegmentCount() == 113u);
  CHECK(oDraw.GetDroppedSegmentCount() == 0u);
}

TEST_CASE("CDebugLinePass schedules in RenderGraph after scene pass and executes headless",
          "[render][debugdraw][rendergraph][headless]")
{
  auto pDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(pDevice->Initialize(oWin));

  render::CDebugLinePass oLinePass;
  std::string sError;
  REQUIRE(oLinePass.Initialize(*pDevice, render::Backend::Headless, 1024u, &sError));
  REQUIRE(oLinePass.IsInitialized());

  render::CDebugDraw oDraw(1024u);
  oDraw.DrawAABB(AABB(Vec3(-1.0f, -1.0f, -1.0f), Vec3(1.0f, 1.0f, 1.0f)), render::Color{255, 180, 40, 255});
  oDraw.DrawVector(Vec3::Zero(), Vec3(0.0f, 1.0f, 0.0f), render::Color{80, 255, 120, 255});
  REQUIRE(oDraw.GetSegmentCount() == 17u);

  render::CRenderGraph oGraph;
  REQUIRE(pDevice->BeginFrame(render::Color{20, 24, 32, 255}));

  const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");
  const render::RGResourceHandle hDepth = oGraph.ImportDepthTexture("MainDepth");

  oGraph.AddPass(
      "Scene3DPass",
      [hBackbuffer, hDepth](render::CRGPassBuilder &rBuilder) {
        rBuilder.WriteColor(hBackbuffer, render::ELoadOp::Clear, render::Color{20, 24, 32, 255},
                            render::EStoreOp::Store);
        rBuilder.WriteDepth(hDepth, render::ELoadOp::Clear, render::kReverseZClearDepth, render::EStoreOp::Store);
      },
      [](render::IRenderDevice &, const render::CRGPassContext &) {});

  oLinePass.SetViewProjection(Mat4::Identity());
  const render::RGPassHandle hDebugPass =
      oLinePass.AddToRenderGraph(oGraph, hBackbuffer, hDepth, oDraw, "DebugLinesPass");
  REQUIRE(static_cast<bool>(hDebugPass));

  REQUIRE(oGraph.Compile());
  REQUIRE(oGraph.GetPassCount() == 2u);
  const auto &vctOrder = oGraph.GetExecutionOrder();
  REQUIRE(vctOrder.size() == 2u);
  CHECK(std::string(oGraph.GetPassName(vctOrder[0])) == "Scene3DPass");
  CHECK(std::string(oGraph.GetPassName(vctOrder[1])) == "DebugLinesPass");

  const render::RGRenderPassDesc oDebugDesc = oGraph.GetPassRenderDesc(vctOrder[1]);
  CHECK(oDebugDesc.m_bHasColor);
  CHECK(oDebugDesc.m_eColorLoadOp == render::ELoadOp::Load);
  CHECK(oDebugDesc.m_bHasDepth);
  CHECK(oDebugDesc.m_eDepthLoadOp == render::ELoadOp::Load);

  REQUIRE(oGraph.Execute(*pDevice));
  CHECK(oLinePass.GetLastFrameSegmentCount() == 17u);

  pDevice->EndFrame();
  oLinePass.Shutdown(*pDevice);
  pDevice->Shutdown();
}

TEST_CASE("CCapsuleCharacterController walks on flat floor, climbs up ramp, crosses platform, and descends ramp",
          "[physics][capsule][ramp][headless]")
{
  physics::CPhysicsWorld oWorld;
  BuildFloorAndRampsWorld(oWorld);

  physics::SCapsuleControllerConfig oCfg{};
  oCfg.m_fRadius = 0.35f;
  oCfg.m_fTotalHeight = 1.6f;
  oCfg.m_fMoveSpeed = 3.5f;
  physics::CCapsuleCharacterController oController(oCfg);
  oController.SetBasePosition(Vec3(-4.0f, 1.0f, 0.0f));

  const float fDt = 1.0f / 60.0f;

  // 1. Fall under gravity and land cleanly on the flat floor (y == 0.0).
  for (int iStep = 0; iStep < 60; ++iStep)
    (void)oController.Move(oWorld, Vec3::Zero(), false, fDt);

  REQUIRE(oController.IsGrounded());
  CHECK(oController.GetBasePosition().m_fY == Catch::Approx(0.0f).margin(0.05f));
  CHECK(oController.GetGroundNormal().m_fY > 0.99f);

  // 2. Walk in +X: across flat floor -> up ascending ramp -> onto raised platform (y == 1.2).
  bool bSawRampNormal = false;
  float fMaxY = 0.0f;
  for (int iStep = 0; iStep < 140; ++iStep)
  {
    (void)oController.Move(oWorld, Vec3(oCfg.m_fMoveSpeed, 0.0f, 0.0f), false, fDt);
    const float fY = oController.GetBasePosition().m_fY;
    fMaxY = std::max(fMaxY, fY);
    if (oController.IsGrounded() && oController.GetGroundNormal().m_fX < -0.25f)
      bSawRampNormal = true;
    REQUIRE(std::isfinite(fY));
  }

  CHECK(bSawRampNormal);
  CHECK(fMaxY == Catch::Approx(1.2f).margin(0.08f));
  CHECK(oController.IsGrounded());
  CHECK(oController.GetBasePosition().m_fX > 2.0f);
  CHECK(oController.GetBasePosition().m_fY == Catch::Approx(1.2f).margin(0.08f));

  // 3. Continue walking in +X: down descending ramp and back onto the flat floor (y == 0.0).
  int iDownhillGroundedSteps = 0;
  int iDownhillTotalSteps = 0;
  for (int iStep = 0; iStep < 105; ++iStep)
  {
    (void)oController.Move(oWorld, Vec3(oCfg.m_fMoveSpeed, 0.0f, 0.0f), false, fDt);
    const float fX = oController.GetBasePosition().m_fX;
    if (fX > 4.6f && fX < 7.3f)
    {
      ++iDownhillTotalSteps;
      if (oController.IsGrounded())
        ++iDownhillGroundedSteps;
    }
  }

  CHECK(iDownhillTotalSteps > 10);
  CHECK(iDownhillGroundedSteps >= (iDownhillTotalSteps * 8) / 10);
  CHECK(oController.IsGrounded());
  CHECK(oController.GetBasePosition().m_fX > 8.0f);
  CHECK(oController.GetBasePosition().m_fY == Catch::Approx(0.0f).margin(0.08f));
}

TEST_CASE("CCapsuleCharacterController slides along vertical wall and jumps cleanly",
          "[physics][capsule][wall][headless]")
{
  physics::CPhysicsWorld oWorld;
  BuildFloorAndRampsWorld(oWorld);

  physics::SCapsuleControllerConfig oCfg{};
  oCfg.m_fRadius = 0.35f;
  oCfg.m_fTotalHeight = 1.6f;
  physics::CCapsuleCharacterController oController(oCfg);
  // Spawn clear of the ramp (x in [-1.5, 1.5]) and in front of the wall at z = -3.0.
  oController.SetBasePosition(Vec3(-4.0f, 0.05f, -1.8f));

  const float fDt = 1.0f / 60.0f;
  for (int iStep = 0; iStep < 15; ++iStep)
    (void)oController.Move(oWorld, Vec3::Zero(), false, fDt);
  REQUIRE(oController.IsGrounded());

  // Walk diagonally into wall at z = -3.0 (front face at z = -2.75).
  bool bHitWall = false;
  for (int iStep = 0; iStep < 90; ++iStep)
  {
    const physics::SCapsuleMoveResult oRes = oController.Move(oWorld, Vec3(2.0f, 0.0f, -3.0f), false, fDt);
    if (oRes.m_bHitWall)
      bHitWall = true;
  }

  CHECK(bHitWall);
  // Capsule must not penetrate past wall front face (-2.75 + radius 0.35 = -2.40).
  CHECK(oController.GetBasePosition().m_fZ >= -2.45f);
  // Capsule must have slid sideways along +X while blocked in -Z (from x = -4.0 -> > -2.0).
  CHECK(oController.GetBasePosition().m_fX > -2.0f);
  // Capsule must stay on floor (did not climb vertical wall).
  CHECK(oController.GetBasePosition().m_fY == Catch::Approx(0.0f).margin(0.08f));

  // Jump and land back on floor.
  (void)oController.Move(oWorld, Vec3::Zero(), true, fDt);
  CHECK_FALSE(oController.IsGrounded());
  float fPeakY = oController.GetBasePosition().m_fY;
  for (int iStep = 0; iStep < 90; ++iStep)
  {
    (void)oController.Move(oWorld, Vec3::Zero(), false, fDt);
    fPeakY = std::max(fPeakY, oController.GetBasePosition().m_fY);
  }
  CHECK(fPeakY > 0.8f);
  CHECK(oController.IsGrounded());
  CHECK(oController.GetBasePosition().m_fY == Catch::Approx(0.0f).margin(0.06f));
}

TEST_CASE("CCubeOrbitDemo editor runs DebugLinesPass in RenderGraph with capsule walking over ramp",
          "[editor][rendergraph][debugdraw][capsule][headless]")
{
  auto pDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(pDevice->Initialize(oWin));

  render::CCubeOrbitDemo oDemo;
  REQUIRE(oDemo.Initialize(*pDevice, render::Backend::Headless));
  oDemo.SetPhysicsDebugEnabled(true);
  oDemo.SetPhysicsAutoPatrol(true);

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oImGuiCfg{};
  oImGuiCfg.m_bEnableDocking = true;
  oImGuiCfg.m_pIniFilename = "";
  REQUIRE(oImGuiPass.Initialize(*pDevice, oImGuiCfg));

  float fPeakCapsuleY = 0.0f;
  for (int iFrame = 0; iFrame < 150; ++iFrame)
  {
    REQUIRE(pDevice->BeginFrame(render::Color{24, 28, 38, 255}));
    REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f, &oImGuiPass));
    pDevice->EndFrame();
    fPeakCapsuleY = std::max(fPeakCapsuleY, oDemo.GetCapsuleController().GetBasePosition().m_fY);
  }

  // Verify RenderGraph contains OffscreenViewport -> DebugLinesPass -> ImGuiPass.
  const render::CRenderGraph &rGraph = oDemo.GetRenderGraph();
  REQUIRE(rGraph.IsCompiled());
  REQUIRE(rGraph.GetPassCount() == 3u);
  const auto &vctOrder = rGraph.GetExecutionOrder();
  CHECK(std::string(rGraph.GetPassName(vctOrder[0])) == "OffscreenViewport");
  CHECK(std::string(rGraph.GetPassName(vctOrder[1])) == "DebugLinesPass");
  CHECK(std::string(rGraph.GetPassName(vctOrder[2])) == "ImGuiPass");

  // Verify debug lines were drawn and the capsule climbed the ramp onto the platform.
  CHECK(oDemo.GetDebugDraw().GetSegmentCount() > 100u);
  CHECK(oDemo.GetDebugLinePass().GetLastFrameSegmentCount() == oDemo.GetDebugDraw().GetSegmentCount());
  INFO("Final capsule pos: (" << oDemo.GetCapsuleController().GetBasePosition().m_fX << ", "
                              << oDemo.GetCapsuleController().GetBasePosition().m_fY << ", "
                              << oDemo.GetCapsuleController().GetBasePosition().m_fZ << ")");
  CHECK(fPeakCapsuleY > 0.9f);

  oImGuiPass.Shutdown(*pDevice);
  oDemo.Shutdown(*pDevice);
  pDevice->Shutdown();
}
