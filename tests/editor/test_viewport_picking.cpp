#include "assets/AssetLoader.h"
#include "assets/AssetManager.h"
#include "assets/MeshAsset.h"
#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/ViewportPicking.h"
#include "render/CubeOrbitDemo.h"
#include "render/ImGuiPass.h"
#include "render/RenderDevice.h"
#include "scene/MeshRenderer.h"
#include "scene/SceneComponents.h"
#include "scene/Transform.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <memory>

namespace
{

class CFakeMeshBoundsLoader final : public assets::IAssetLoader<assets::MeshAsset>
{
public:
  explicit CFakeMeshBoundsLoader(const core::math::AABB& _oBounds) noexcept
    : m_oBounds(_oBounds)
  {
  }

  bool Load(const assets::AssetLoadContext&, assets::MeshAsset& _rOutAsset) override
  {
    _rOutAsset.Clear();
    _rOutAsset.m_oLocalBounds = m_oBounds;
    return true;
  }

private:
  core::math::AABB m_oBounds;
};

} // namespace

TEST_CASE("IntersectRayAABB handles hits, misses, parallel rays, inside origins, and invalid boxes", "[editor][picking]")
{
  const core::math::AABB oBox(core::math::Vec3(-1.0f, -1.0f, -1.0f), core::math::Vec3(1.0f, 1.0f, 1.0f));

  SECTION("Frontal hit returns exact entry distance")
  {
    editor::SRay oRay{};
    oRay.m_v3Origin = core::math::Vec3(0.0f, 0.0f, 5.0f);
    oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);

    float fDist = -1.0f;
    REQUIRE(editor::IntersectRayAABB(oRay, oBox, fDist));
    CHECK(fDist == Catch::Approx(4.0f).margin(1.0e-5f));
  }

  SECTION("Ray missing the box returns false")
  {
    editor::SRay oRay{};
    oRay.m_v3Origin = core::math::Vec3(3.0f, 0.0f, 5.0f);
    oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);

    float fDist = 0.0f;
    CHECK_FALSE(editor::IntersectRayAABB(oRay, oBox, fDist));
  }

  SECTION("Parallel ray inside slab hits, parallel ray outside slab misses")
  {
    editor::SRay oParallelHit{};
    oParallelHit.m_v3Origin = core::math::Vec3(0.5f, 0.5f, 4.0f);
    oParallelHit.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
    float fDist = 0.0f;
    REQUIRE(editor::IntersectRayAABB(oParallelHit, oBox, fDist));
    CHECK(fDist == Catch::Approx(3.0f).margin(1.0e-5f));

    editor::SRay oParallelMiss{};
    oParallelMiss.m_v3Origin = core::math::Vec3(1.5f, 0.0f, 4.0f);
    oParallelMiss.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
    CHECK_FALSE(editor::IntersectRayAABB(oParallelMiss, oBox, fDist));
  }

  SECTION("Ray originating inside AABB returns distance 0.0f")
  {
    editor::SRay oInsideRay{};
    oInsideRay.m_v3Origin = core::math::Vec3(0.25f, -0.25f, 0.1f);
    oInsideRay.m_v3Direction = core::math::Vec3(1.0f, 0.0f, 0.0f);

    float fDist = 99.0f;
    REQUIRE(editor::IntersectRayAABB(oInsideRay, oBox, fDist));
    CHECK(fDist == Catch::Approx(0.0f).margin(1.0e-6f));
  }

  SECTION("AABB completely behind ray returns false")
  {
    editor::SRay oBehindRay{};
    oBehindRay.m_v3Origin = core::math::Vec3(0.0f, 0.0f, -5.0f);
    oBehindRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);

    float fDist = 0.0f;
    CHECK_FALSE(editor::IntersectRayAABB(oBehindRay, oBox, fDist));
  }

  SECTION("Invalid/empty AABB and zero-length ray are rejected")
  {
    editor::SRay oRay{};
    oRay.m_v3Origin = core::math::Vec3(0.0f, 0.0f, 5.0f);
    oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);
    float fDist = 0.0f;
    CHECK_FALSE(editor::IntersectRayAABB(oRay, core::math::AABB::Empty(), fDist));

    editor::SRay oZeroRay{};
    oZeroRay.m_v3Origin = core::math::Vec3(0.0f, 0.0f, 5.0f);
    oZeroRay.m_v3Direction = core::math::Vec3::Zero();
    CHECK_FALSE(editor::IntersectRayAABB(oZeroRay, oBox, fDist));
  }
}

TEST_CASE("BuildViewportRay unprojects Reverse-Z camera center and corners accurately", "[editor][picking]")
{
  const core::math::Vec3 v3Eye(0.0f, 0.0f, 5.0f);
  const core::math::Vec3 v3Target(0.0f, 0.0f, 0.0f);
  const core::math::Mat4 m4View = core::math::Mat4::LookAt(v3Eye, v3Target, core::math::Vec3::Up());
  const float fAspect = 16.0f / 9.0f;
  const float fNear = 0.1f;
  const float fFar = 100.0f;
  const core::math::Mat4 m4Proj = core::math::Mat4::PerspectiveReverseZ(1.04719755f, fAspect, fNear, fFar);

  const editor::SGizmoViewportRect oRect{100.0f, 50.0f, 800.0f, 450.0f};

  SECTION("Viewport center ray aligns with camera forward")
  {
    editor::SRay oCenterRay{};
    REQUIRE(editor::BuildViewportRay(
        oRect.m_fX + oRect.m_fWidth * 0.5f,
        oRect.m_fY + oRect.m_fHeight * 0.5f,
        oRect,
        m4View,
        m4Proj,
        oCenterRay));

    CHECK(oCenterRay.m_v3Origin.m_fX == Catch::Approx(0.0f).margin(1.0e-4f));
    CHECK(oCenterRay.m_v3Origin.m_fY == Catch::Approx(0.0f).margin(1.0e-4f));
    CHECK(oCenterRay.m_v3Origin.m_fZ == Catch::Approx(5.0f - fNear).margin(1.0e-3f));
    CHECK(oCenterRay.m_v3Direction.m_fX == Catch::Approx(0.0f).margin(1.0e-4f));
    CHECK(oCenterRay.m_v3Direction.m_fY == Catch::Approx(0.0f).margin(1.0e-4f));
    CHECK(oCenterRay.m_v3Direction.m_fZ == Catch::Approx(-1.0f).margin(1.0e-4f));
    CHECK(oCenterRay.m_v3Direction.Length() == Catch::Approx(1.0f).margin(1.0e-5f));
  }

  SECTION("Viewport corners diverge symmetrically in world space")
  {
    editor::SRay oTopRight{};
    editor::SRay oBottomLeft{};
    REQUIRE(editor::BuildViewportRay(
        oRect.m_fX + oRect.m_fWidth,
        oRect.m_fY,
        oRect,
        m4View,
        m4Proj,
        oTopRight));
    REQUIRE(editor::BuildViewportRay(
        oRect.m_fX,
        oRect.m_fY + oRect.m_fHeight,
        oRect,
        m4View,
        m4Proj,
        oBottomLeft));

    CHECK(oTopRight.m_v3Direction.m_fX > 0.3f);
    CHECK(oTopRight.m_v3Direction.m_fY > 0.2f);
    CHECK(oTopRight.m_v3Direction.m_fZ < 0.0f);

    CHECK(oBottomLeft.m_v3Direction.m_fX == Catch::Approx(-oTopRight.m_v3Direction.m_fX).margin(1.0e-4f));
    CHECK(oBottomLeft.m_v3Direction.m_fY == Catch::Approx(-oTopRight.m_v3Direction.m_fY).margin(1.0e-4f));
    CHECK(oBottomLeft.m_v3Direction.m_fZ == Catch::Approx(oTopRight.m_v3Direction.m_fZ).margin(1.0e-4f));
  }

  SECTION("Rejects degenerate viewport rect and singular matrix")
  {
    editor::SRay oRay{};
    const editor::SGizmoViewportRect oBadRect{0.0f, 0.0f, 0.5f, 100.0f};
    CHECK_FALSE(editor::BuildViewportRay(0.0f, 0.0f, oBadRect, m4View, m4Proj, oRay));
    CHECK_FALSE(editor::BuildViewportRay(500.0f, 275.0f, oRect, m4View, core::math::Mat4::Zero(), oRay));
  }
}

TEST_CASE("PickEntityByRay selects closest visible entity, respects hierarchy/transforms, and uses MeshAsset bounds", "[editor][picking]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(16u);

  const ecs::Entity hFar = editor::CreateSceneEntity(oRegistry, "FarCube");
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hFar, core::math::Vec3(0.0f, 0.0f, -4.0f));
  oRegistry.Emplace<scene::MeshRenderer>(hFar, scene::MeshRenderer{});

  const ecs::Entity hNearHidden = editor::CreateSceneEntity(oRegistry, "HiddenNearCube");
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hNearHidden, core::math::Vec3(0.0f, 0.0f, 2.0f));
  scene::MeshRenderer oHiddenMesh{};
  oHiddenMesh.m_bVisible = false;
  oRegistry.Emplace<scene::MeshRenderer>(hNearHidden, oHiddenMesh);

  const ecs::Entity hMid = editor::CreateSceneEntity(oRegistry, "MidCube");
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hMid, core::math::Vec3(0.0f, 0.0f, 0.0f));
  oRegistry.Emplace<scene::MeshRenderer>(hMid, scene::MeshRenderer{});

  oHierarchy.UpdateWorldTransforms(oRegistry);

  SECTION("Selects closest visible entity and skips hidden entities")
  {
    editor::SRay oRay{};
    oRay.m_v3Origin = core::math::Vec3(0.0f, 0.0f, 5.0f);
    oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);

    const editor::SRaycastHit oHit = editor::PickEntityByRay(oRegistry, oRay);
    REQUIRE(oHit.m_bHit);
    CHECK(oHit.m_hEntity == hMid);
    CHECK(oHit.m_fDistance == Catch::Approx(4.5f).margin(1.0e-4f));
    CHECK(oHit.m_v3Point.m_fZ == Catch::Approx(0.5f).margin(1.0e-4f));
  }

  SECTION("Respects parent-child hierarchy, rotation, and scale")
  {
    const ecs::Entity hParent = editor::CreateSceneEntity(oRegistry, "Parent");
    const ecs::Entity hChild = editor::CreateSceneEntity(oRegistry, "Child", hParent);
    oRegistry.Emplace<scene::MeshRenderer>(hChild, scene::MeshRenderer{});

    // Rotate parent 90 deg around Y (+X maps to -Z) and scale by 2.
    scene::CTransformHierarchy::SetLocalPosition(oRegistry, hParent, core::math::Vec3(10.0f, 0.0f, 0.0f));
    scene::CTransformHierarchy::SetLocalRotation(
        oRegistry, hParent, core::math::Quat::FromAxisAngle(core::math::Vec3::Up(), core::math::kHalfPi));
    scene::CTransformHierarchy::SetLocalScale(oRegistry, hParent, core::math::Vec3(2.0f, 2.0f, 2.0f));
    // Child at local (1, 0, 0) ends up at world (10, 0, -2) with half-extents 1.0.
    scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChild, core::math::Vec3(1.0f, 0.0f, 0.0f));
    oHierarchy.UpdateWorldTransforms(oRegistry);

    editor::SRay oRay{};
    oRay.m_v3Origin = core::math::Vec3(10.75f, 0.0f, 5.0f);
    oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);

    const editor::SRaycastHit oHit = editor::PickEntityByRay(oRegistry, oRay);
    REQUIRE(oHit.m_bHit);
    CHECK(oHit.m_hEntity == hChild);
    CHECK(oHit.m_fDistance == Catch::Approx(6.0f).margin(1.0e-3f));
  }

  SECTION("Uses MeshAsset::m_oLocalBounds when CAssetManager resolves mesh handle")
  {
    assets::CAssetManager oAssetManager;
    const core::math::AABB oWideBounds(core::math::Vec3(-4.0f, -0.5f, -0.5f), core::math::Vec3(4.0f, 0.5f, 0.5f));
    REQUIRE(oAssetManager.RegisterLoader<assets::MeshAsset>(
        ".fakemesh", std::make_unique<CFakeMeshBoundsLoader>(oWideBounds)));

    const scene::MeshHandle hWideMesh = oAssetManager.Load<assets::MeshAsset>("meshes/wide.fakemesh");
    REQUIRE(hWideMesh.IsValid());

    const ecs::Entity hWideEntity = editor::CreateSceneEntity(oRegistry, "WideMesh");
    scene::CTransformHierarchy::SetLocalPosition(oRegistry, hWideEntity, core::math::Vec3(0.0f, 5.0f, 0.0f));
    scene::MeshRenderer oWideRenderer{};
    oWideRenderer.m_hMesh = hWideMesh;
    oRegistry.Emplace<scene::MeshRenderer>(hWideEntity, oWideRenderer);
    oHierarchy.UpdateWorldTransforms(oRegistry);

    // Ray at x = 3.0 hits the wide mesh [-4, 4] but misses a default unit cube [-0.5, 0.5].
    editor::SRay oRay{};
    oRay.m_v3Origin = core::math::Vec3(3.0f, 5.0f, 5.0f);
    oRay.m_v3Direction = core::math::Vec3(0.0f, 0.0f, -1.0f);

    CHECK_FALSE(editor::PickEntityByRay(oRegistry, oRay, nullptr).m_bHit);

    const editor::SRaycastHit oHit = editor::PickEntityByRay(oRegistry, oRay, &oAssetManager);
    REQUIRE(oHit.m_bHit);
    CHECK(oHit.m_hEntity == hWideEntity);
    CHECK(oHit.m_fDistance == Catch::Approx(4.5f).margin(1.0e-4f));
  }
}

TEST_CASE("CCubeOrbitDemo viewport click selects cube and clicking empty background clears selection", "[editor][picking][headless]")
{
  auto pDevice = render::CreateHeadlessDevice();
  REQUIRE(pDevice != nullptr);
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(pDevice->Initialize(oWin));

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oImGuiCfg{};
  oImGuiCfg.m_pIniFilename = "";
  REQUIRE(oImGuiPass.Initialize(*pDevice, oImGuiCfg));

  render::CCubeOrbitDemo oDemo;
  REQUIRE(oDemo.Initialize(*pDevice, render::Backend::Headless));
  oDemo.GetCamera().SetAutoOrbitEnabled(false);

  const ecs::Entity hRootCube = oDemo.GetEditorState().GetSelectedEntity();
  REQUIRE(hRootCube.IsValid());

  auto StepFrame = [&]() {
    REQUIRE(pDevice->BeginFrame(render::Color{24, 28, 38, 255}));
    REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f, &oImGuiPass));
    pDevice->EndFrame();
  };

  // Warm up and position Viewport window explicitly so coordinates are deterministic.
  StepFrame();
  ImGuiWindow* pViewport = ImGui::FindWindowByName("Viewport");
  REQUIRE(pViewport != nullptr);
  ImGui::SetWindowPos(pViewport, ImVec2(20.0f, 20.0f));
  ImGui::SetWindowSize(pViewport, ImVec2(800.0f, 600.0f));
  StepFrame();
  StepFrame();

  const float fCanvasMinX = pViewport->InnerRect.Min.x;
  const float fCanvasMaxX = pViewport->InnerRect.Max.x;
  const float fCanvasMinY = pViewport->InnerRect.Min.y + 60.0f;
  const float fCanvasMaxY = pViewport->InnerRect.Max.y;
  const float fCenterX = 0.5f * (fCanvasMinX + fCanvasMaxX);
  const float fCenterY = 0.5f * (fCanvasMinY + fCanvasMaxY);
  const float fCornerX = fCanvasMinX + 20.0f;
  const float fCornerY = fCanvasMaxY - 20.0f;

  ImGuiIO& rIo = ImGui::GetIO();

  auto ClickAt = [&](float _fX, float _fY) {
    rIo.AddMousePosEvent(_fX, _fY);
    StepFrame();
    rIo.AddMouseButtonEvent(0, true);
    StepFrame();
    rIo.AddMouseButtonEvent(0, false);
    StepFrame();
  };

  // 1. Click empty background corner -> deselects Root Cube.
  ClickAt(fCornerX, fCornerY);
  CHECK_FALSE(oDemo.GetEditorState().HasSelection());

  // 2. Click viewport center (over Root Cube) -> selects Root Cube again.
  ClickAt(fCenterX, fCenterY);
  CHECK(oDemo.GetEditorState().HasSelection());
  CHECK(oDemo.GetEditorState().GetSelectedEntity() == hRootCube);

  // 3. Dragging > 4 px across empty background should NOT clear selection.
  rIo.AddMousePosEvent(fCornerX, fCornerY);
  StepFrame();
  rIo.AddMouseButtonEvent(0, true);
  StepFrame();
  rIo.AddMousePosEvent(fCornerX + 25.0f, fCornerY - 15.0f);
  StepFrame();
  rIo.AddMouseButtonEvent(0, false);
  StepFrame();
  CHECK(oDemo.GetEditorState().GetSelectedEntity() == hRootCube);

  oDemo.Shutdown(*pDevice);
  oImGuiPass.Shutdown(*pDevice);
  pDevice->Shutdown();
}
