#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/TransformGizmo.h"
#include "editor/TransformGizmoContext.h"
#include "render/CubeOrbitDemo.h"
#include "render/ImGuiPass.h"
#include "render/RenderDevice.h"
#include "scene/SceneComponents.h"
#include "scene/Transform.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "ImGuizmo.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <memory>

namespace
{

constexpr float kMatrixTol = 1.0e-4f;
constexpr float kVecTol = 1.0e-4f;

bool Vec3NearlyEqual(
    const core::math::Vec3& _v3A,
    const core::math::Vec3& _v3B,
    float _fTol = kVecTol) noexcept
{
  return std::fabs(_v3A.m_fX - _v3B.m_fX) <= _fTol &&
         std::fabs(_v3A.m_fY - _v3B.m_fY) <= _fTol &&
         std::fabs(_v3A.m_fZ - _v3B.m_fZ) <= _fTol;
}

bool Mat4NearlyEqual(
    const core::math::Mat4& _m4A,
    const core::math::Mat4& _m4B,
    float _fTol = kMatrixTol) noexcept
{
  const float* pA = _m4A.Data();
  const float* pB = _m4B.Data();
  for (uint32_t uIdx = 0u; uIdx < 16u; ++uIdx)
  {
    if (std::fabs(pA[uIdx] - pB[uIdx]) > _fTol)
    {
      return false;
    }
  }
  return true;
}

} // namespace

TEST_CASE("DecomposeTRS handles identity, general TRS, reflections, and invalid matrices", "[editor][gizmo]")
{
  SECTION("Identity matrix decomposes to default TRS")
  {
    editor::SDecomposedTRS oTrs{};
    REQUIRE(editor::DecomposeTRS(core::math::Mat4::Identity(), oTrs));
    CHECK(Vec3NearlyEqual(oTrs.m_v3Position, core::math::Vec3::Zero()));
    CHECK(Vec3NearlyEqual(oTrs.m_v3Scale, core::math::Vec3::One()));
    CHECK(std::fabs(core::math::Dot(oTrs.m_qRotation, core::math::Quat::Identity())) == Catch::Approx(1.0f).margin(1.0e-5f));
  }

  SECTION("Arbitrary translation, rotation, and non-uniform scale round-trips cleanly")
  {
    const core::math::Vec3 v3Pos(3.25f, -1.5f, 7.75f);
    const core::math::Quat qRot =
        core::math::Quat::FromAxisAngle(core::math::Vec3(0.3f, 0.8f, -0.5f).Normalize(), 1.15f);
    const core::math::Vec3 v3Scale(2.5f, 0.75f, 1.4f);
    const core::math::Mat4 m4Original = core::math::Mat4::TRS(v3Pos, qRot, v3Scale);

    editor::SDecomposedTRS oTrs{};
    REQUIRE(editor::DecomposeTRS(m4Original, oTrs));
    CHECK(Vec3NearlyEqual(oTrs.m_v3Position, v3Pos));
    CHECK(Vec3NearlyEqual(oTrs.m_v3Scale, v3Scale));
    CHECK(std::fabs(core::math::Dot(oTrs.m_qRotation, qRot)) == Catch::Approx(1.0f).margin(1.0e-4f));

    const core::math::Mat4 m4Rebuilt =
        core::math::Mat4::TRS(oTrs.m_v3Position, oTrs.m_qRotation, oTrs.m_v3Scale);
    CHECK(Mat4NearlyEqual(m4Original, m4Rebuilt));
  }

  SECTION("Negative scale (reflection) preserves matrix reconstruction")
  {
    const core::math::Vec3 v3Pos(-2.0f, 4.0f, 1.0f);
    const core::math::Quat qRot = core::math::Quat::FromEulerXYZ(core::math::Vec3(0.4f, -0.7f, 0.25f));
    const core::math::Vec3 v3Scale(-1.5f, 2.0f, 0.8f);
    const core::math::Mat4 m4Reflected = core::math::Mat4::TRS(v3Pos, qRot, v3Scale);

    editor::SDecomposedTRS oTrs{};
    REQUIRE(editor::DecomposeTRS(m4Reflected, oTrs));
    CHECK(oTrs.m_v3Scale.m_fX < 0.0f);

    const core::math::Mat4 m4Rebuilt =
        core::math::Mat4::TRS(oTrs.m_v3Position, oTrs.m_qRotation, oTrs.m_v3Scale);
    CHECK(Mat4NearlyEqual(m4Reflected, m4Rebuilt));
  }

  SECTION("Degenerate zero-scale and non-finite matrices are rejected")
  {
    editor::SDecomposedTRS oTrs{};
    const core::math::Mat4 m4ZeroScale =
        core::math::Mat4::TRS(core::math::Vec3(1.0f, 2.0f, 3.0f), core::math::Quat::Identity(), core::math::Vec3(1.0f, 0.0f, 1.0f));
    CHECK_FALSE(editor::DecomposeTRS(m4ZeroScale, oTrs));

    core::math::Mat4 m4Nan = core::math::Mat4::Identity();
    m4Nan(3u, 0u) = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(editor::DecomposeTRS(m4Nan, oTrs));
  }
}

TEST_CASE("BuildGizmoProjectionMatrix matches Reverse-Z XY projection and works with ImGuizmo rays", "[editor][gizmo]")
{
  const float fFovY = 1.04719755f; // 60 deg
  const float fAspect = 16.0f / 9.0f;
  const float fNear = 0.1f;
  const float fFar = 100.0f;

  const core::math::Mat4 m4ReverseZ = core::math::Mat4::PerspectiveReverseZ(fFovY, fAspect, fNear, fFar);
  const core::math::Mat4 m4GizmoProj = editor::BuildGizmoProjectionMatrix(fFovY, fAspect, fNear, fFar);

  // Right-Handed convention marker expected by ImGuizmo (m[2][3] < 0).
  CHECK(m4GizmoProj(2u, 3u) == Catch::Approx(-1.0f));

  // Verify X/Y/W clip projection matches Reverse-Z identically for points in front of the camera.
  const core::math::Vec4 v4ViewPoint(1.25f, -0.75f, -4.5f, 1.0f);
  const core::math::Vec4 v4ClipRevZ = m4ReverseZ * v4ViewPoint;
  const core::math::Vec4 v4ClipGizmo = m4GizmoProj * v4ViewPoint;

  CHECK(v4ClipGizmo.m_fX == Catch::Approx(v4ClipRevZ.m_fX).margin(1.0e-5f));
  CHECK(v4ClipGizmo.m_fY == Catch::Approx(v4ClipRevZ.m_fY).margin(1.0e-5f));
  CHECK(v4ClipGizmo.m_fW == Catch::Approx(v4ClipRevZ.m_fW).margin(1.0e-5f));

  // Standard [0, 1] depth: in front of camera has positive z_clip; behind camera has negative z_clip.
  CHECK(v4ClipGizmo.m_fZ > 0.001f);
  const float fNdcZ = v4ClipGizmo.m_fZ / v4ClipGizmo.m_fW;
  CHECK(fNdcZ > 0.0f);
  CHECK(fNdcZ < 1.0f);

  const core::math::Vec4 v4BehindCamera(0.0f, 0.0f, 2.0f, 1.0f);
  const core::math::Vec4 v4ClipBehind = m4GizmoProj * v4BehindCamera;
  CHECK(v4ClipBehind.m_fZ < 0.0f);

  // Verify ImGuizmo::ComputeMouseRay at viewport center aims straight from eye toward target.
  const core::math::Vec3 v3Eye(0.0f, 0.0f, 5.0f);
  const core::math::Vec3 v3Target(0.0f, 0.0f, 0.0f);
  const core::math::Mat4 m4View = core::math::Mat4::LookAt(v3Eye, v3Target, core::math::Vec3::Up());

  float afRayOrigin[3]{};
  float afRayDir[3]{};
  ImGuizmo::ComputeMouseRay(
      m4View.Data(),
      m4GizmoProj.Data(),
      ImVec2(640.0f, 360.0f),
      ImVec2(0.0f, 0.0f),
      ImVec2(1280.0f, 720.0f),
      afRayOrigin,
      afRayDir);

  CHECK(afRayOrigin[0] == Catch::Approx(0.0f).margin(1.0e-3f));
  CHECK(afRayOrigin[1] == Catch::Approx(0.0f).margin(1.0e-3f));
  CHECK(afRayOrigin[2] == Catch::Approx(5.0f - fNear).margin(1.0e-2f));
  CHECK(afRayDir[0] == Catch::Approx(0.0f).margin(1.0e-4f));
  CHECK(afRayDir[1] == Catch::Approx(0.0f).margin(1.0e-4f));
  CHECK(afRayDir[2] == Catch::Approx(-1.0f).margin(1.0e-4f));
}

TEST_CASE("CTransformGizmoState switches operation, space, effective space, and snap settings", "[editor][gizmo]")
{
  editor::CTransformGizmoState oState;
  CHECK(oState.GetOperation() == editor::EGizmoOperation::Translate);
  CHECK(oState.GetSpace() == editor::EGizmoSpace::World);
  CHECK(oState.GetEffectiveSpace() == editor::EGizmoSpace::World);
  CHECK_FALSE(oState.IsSnapEnabled());

  oState.ToggleSpace();
  CHECK(oState.GetSpace() == editor::EGizmoSpace::Local);
  oState.ToggleSpace();
  CHECK(oState.GetSpace() == editor::EGizmoSpace::World);

  // Scale forces effective space to Local without losing the user's World preference.
  oState.SetOperation(editor::EGizmoOperation::Scale);
  CHECK(oState.GetEffectiveSpace() == editor::EGizmoSpace::Local);
  CHECK(oState.GetSpace() == editor::EGizmoSpace::World);

  oState.SetOperation(editor::EGizmoOperation::Rotate);
  CHECK(oState.GetEffectiveSpace() == editor::EGizmoSpace::World);

  oState.SetSnapEnabled(true);
  oState.SetTranslateSnap(1.0f);
  oState.SetRotateSnapDegrees(30.0f);
  oState.SetScaleSnap(0.25f);
  // Invalid snap values are ignored.
  oState.SetTranslateSnap(-5.0f);
  oState.SetRotateSnapDegrees(0.0f);
  oState.SetScaleSnap(std::numeric_limits<float>::quiet_NaN());

  float afSnap[3]{};
  oState.SetOperation(editor::EGizmoOperation::Translate);
  oState.GetSnapValues(afSnap);
  CHECK(afSnap[0] == Catch::Approx(1.0f));
  CHECK(afSnap[1] == Catch::Approx(1.0f));
  CHECK(afSnap[2] == Catch::Approx(1.0f));

  oState.SetOperation(editor::EGizmoOperation::Rotate);
  oState.GetSnapValues(afSnap);
  CHECK(afSnap[0] == Catch::Approx(30.0f));

  oState.SetOperation(editor::EGizmoOperation::Scale);
  oState.GetSnapValues(afSnap);
  CHECK(afSnap[0] == Catch::Approx(0.25f));
}

TEST_CASE("ApplyManipulatedWorldMatrix updates root and hierarchical child transforms accurately", "[editor][gizmo]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(16u);

  const ecs::Entity hParent = editor::CreateSceneEntity(oRegistry, "Parent");
  const ecs::Entity hChild = editor::CreateSceneEntity(oRegistry, "Child", hParent);
  const ecs::Entity hGrandChild = editor::CreateSceneEntity(oRegistry, "GrandChild", hChild);
  REQUIRE(hParent.IsValid());
  REQUIRE(hChild.IsValid());
  REQUIRE(hGrandChild.IsValid());

  // Give parent a non-trivial translation, rotation, and uniform scale.
  const core::math::Vec3 v3ParentPos(2.0f, -3.0f, 5.0f);
  const core::math::Quat qParentRot = core::math::Quat::FromAxisAngle(core::math::Vec3::Up(), core::math::kHalfPi);
  const core::math::Vec3 v3ParentScale(2.0f, 2.0f, 2.0f);
  scene::CTransformHierarchy::SetLocalTRS(oRegistry, hParent, v3ParentPos, qParentRot, v3ParentScale);
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hGrandChild, core::math::Vec3(0.0f, 1.0f, 0.0f));
  oHierarchy.UpdateWorldTransforms(oRegistry);

  SECTION("Manipulating root entity writes local TRS and marks transform dirty")
  {
    const core::math::Vec3 v3NewPos(-4.0f, 1.5f, 2.25f);
    const core::math::Quat qNewRot = core::math::Quat::FromEulerXYZ(core::math::Vec3(0.2f, 0.9f, -0.3f));
    const core::math::Vec3 v3NewScale(1.25f, 0.5f, 3.0f);
    const core::math::Mat4 m4TargetWorld = core::math::Mat4::TRS(v3NewPos, qNewRot, v3NewScale);

    REQUIRE(editor::ApplyManipulatedWorldMatrix(oRegistry, hParent, m4TargetWorld));
    const scene::Transform* pParent = oRegistry.TryGet<scene::Transform>(hParent);
    REQUIRE(pParent != nullptr);
    CHECK(pParent->IsLocalDirty());
    CHECK(pParent->IsWorldDirty());
    CHECK(Vec3NearlyEqual(pParent->m_v3LocalPosition, v3NewPos));
    CHECK(Vec3NearlyEqual(pParent->m_v3LocalScale, v3NewScale));

    oHierarchy.UpdateWorldTransforms(oRegistry);
    CHECK(Mat4NearlyEqual(pParent->m_m4WorldMatrix, m4TargetWorld));
  }

  SECTION("Manipulating child entity converts world matrix into rotated/translated/scaled parent space")
  {
    const core::math::Vec3 v3TargetChildWorldPos(6.0f, 1.0f, 3.0f);
    const core::math::Quat qTargetChildWorldRot =
        core::math::Quat::FromAxisAngle(core::math::Vec3(0.0f, 0.0f, 1.0f), 0.75f);
    const core::math::Vec3 v3TargetChildWorldScale(1.0f, 3.0f, 0.5f);
    const core::math::Mat4 m4TargetChildWorld =
        core::math::Mat4::TRS(v3TargetChildWorldPos, qTargetChildWorldRot, v3TargetChildWorldScale);

    REQUIRE(editor::ApplyManipulatedWorldMatrix(oRegistry, hChild, m4TargetChildWorld));
    const scene::Transform* pChild = oRegistry.TryGet<scene::Transform>(hChild);
    REQUIRE(pChild != nullptr);
    CHECK(pChild->IsLocalDirty());
    CHECK(pChild->IsWorldDirty());

    // After TransformHierarchy updates, child's WorldMatrix must equal the exact manipulated world matrix.
    oHierarchy.UpdateWorldTransforms(oRegistry);
    CHECK(Mat4NearlyEqual(pChild->m_m4WorldMatrix, m4TargetChildWorld, 1.0e-3f));

    // Grandchild world matrix must also propagate from the child's updated world matrix.
    const scene::Transform* pGrandChild = oRegistry.TryGet<scene::Transform>(hGrandChild);
    REQUIRE(pGrandChild != nullptr);
    const core::math::Mat4 m4ExpectedGrandChildWorld =
        m4TargetChildWorld * core::math::Mat4::Translate(core::math::Vec3(0.0f, 1.0f, 0.0f));
    CHECK(Mat4NearlyEqual(pGrandChild->m_m4WorldMatrix, m4ExpectedGrandChildWorld, 1.0e-3f));
  }

  SECTION("Rejects dead entities, entities without Transform, and singular parents")
  {
    const ecs::Entity hNoTransform = oRegistry.CreateEntity();
    CHECK_FALSE(editor::ApplyManipulatedWorldMatrix(oRegistry, hNoTransform, core::math::Mat4::Identity()));
    CHECK_FALSE(editor::ApplyManipulatedWorldMatrix(oRegistry, ecs::Entity::Invalid(), core::math::Mat4::Identity()));

    scene::CTransformHierarchy::SetLocalScale(oRegistry, hParent, core::math::Vec3(0.0f, 1.0f, 1.0f));
    oHierarchy.UpdateWorldTransforms(oRegistry);
    CHECK_FALSE(editor::ApplyManipulatedWorldMatrix(oRegistry, hChild, core::math::Mat4::Identity()));
  }
}

TEST_CASE("CCubeOrbitDemo runs ImGuizmo toolbar and manipulator headless across modes", "[editor][gizmo][headless]")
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
  REQUIRE(oDemo.GetEditorState().HasSelection());

  const editor::EGizmoOperation aOps[3] = {
      editor::EGizmoOperation::Translate,
      editor::EGizmoOperation::Rotate,
      editor::EGizmoOperation::Scale
  };
  const editor::EGizmoSpace aSpaces[2] = {
      editor::EGizmoSpace::World,
      editor::EGizmoSpace::Local
  };

  for (uint32_t uFrame = 0u; uFrame < 6u; ++uFrame)
  {
    oDemo.GetGizmoState().SetOperation(aOps[uFrame % 3u]);
    oDemo.GetGizmoState().SetSpace(aSpaces[uFrame % 2u]);
    oDemo.GetGizmoState().SetSnapEnabled((uFrame % 2u) == 1u);

    REQUIRE(pDevice->BeginFrame(render::Color{24, 28, 38, 255}));
    REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f, &oImGuiPass));
    pDevice->EndFrame();
    CHECK_FALSE(oDemo.GetTransformGizmo().IsUsing());
  }

  CHECK(oImGuiPass.GetRenderedFrameCount() == 6u);
  CHECK(oDemo.GetDrawCount() >= 6u);

  oDemo.Shutdown(*pDevice);
  oImGuiPass.Shutdown(*pDevice);
  pDevice->Shutdown();
}

TEST_CASE("CCubeOrbitDemo ImGuizmo drag translates, rotates, and scales selected cube", "[editor][gizmo][headless]")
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

  const ecs::Entity hSelected = oDemo.GetEditorState().GetSelectedEntity();
  REQUIRE(hSelected.IsValid());

  auto StepFrame = [&]() {
    REQUIRE(pDevice->BeginFrame(render::Color{24, 28, 38, 255}));
    REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f, &oImGuiPass));
    pDevice->EndFrame();
  };

  // Warm up one frame so Viewport window exists, then size it large enough for the 3D canvas and gizmo.
  StepFrame();
  ImGuiWindow* pViewport = ImGui::FindWindowByName("Viewport");
  REQUIRE(pViewport != nullptr);
  ImGui::SetWindowPos(pViewport, ImVec2(20.0f, 20.0f));
  ImGui::SetWindowSize(pViewport, ImVec2(800.0f, 600.0f));
  StepFrame();
  StepFrame();

  const float fCenterX = 0.5f * (pViewport->InnerRect.Min.x + pViewport->InnerRect.Max.x);
  const float fCenterY = 0.5f * (pViewport->InnerRect.Min.y + 48.0f + pViewport->InnerRect.Max.y);

  auto DragGizmoAndVerify = [&](editor::EGizmoOperation _eOp) {
    oDemo.GetGizmoState().SetOperation(_eOp);
    oDemo.GetGizmoState().SetSnapEnabled(false);
    StepFrame();

    ImGuiIO& rIo = ImGui::GetIO();
    float fHitX = fCenterX;
    float fHitY = fCenterY;
    bool bFoundHit = false;

    for (int iDy = -48; iDy <= 48 && !bFoundHit; iDy += 8)
    {
      for (int iDx = -48; iDx <= 48 && !bFoundHit; iDx += 8)
      {
        fHitX = fCenterX + static_cast<float>(iDx);
        fHitY = fCenterY + static_cast<float>(iDy);
        rIo.AddMousePosEvent(fHitX, fHitY);
        StepFrame();
        StepFrame();
        if (oDemo.GetTransformGizmo().IsOver())
        {
          bFoundHit = true;
        }
      }
    }
    REQUIRE(bFoundHit);

    rIo.AddMouseButtonEvent(0, true);
    StepFrame();
    CHECK(oDemo.GetTransformGizmo().IsUsing());

    rIo.AddMousePosEvent(fHitX + 45.0f, fHitY - 30.0f);
    StepFrame();
    CHECK(oDemo.GetTransformGizmo().IsUsing());

    rIo.AddMouseButtonEvent(0, false);
    StepFrame();
    CHECK_FALSE(oDemo.GetTransformGizmo().IsUsing());
  };

  // 1. Translate
  DragGizmoAndVerify(editor::EGizmoOperation::Translate);
  const scene::Transform* pTr = oDemo.GetRegistry().TryGet<scene::Transform>(hSelected);
  REQUIRE(pTr != nullptr);
  const float fPosMoved = pTr->m_v3LocalPosition.Length();
  CHECK(fPosMoved > 1.0e-3f);

  // 2. Rotate
  DragGizmoAndVerify(editor::EGizmoOperation::Rotate);
  const float fRotDot = std::fabs(core::math::Dot(pTr->m_qLocalRotation, core::math::Quat::Identity()));
  CHECK(fRotDot < 0.9999f);

  // 3. Scale
  DragGizmoAndVerify(editor::EGizmoOperation::Scale);
  const float fScaleDelta = (pTr->m_v3LocalScale - core::math::Vec3(1.0f, 1.0f, 1.0f)).Length();
  CHECK(fScaleDelta > 1.0e-3f);

  oDemo.Shutdown(*pDevice);
  oImGuiPass.Shutdown(*pDevice);
  pDevice->Shutdown();
}
