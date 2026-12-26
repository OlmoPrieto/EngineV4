#include "core/math/Mat4.h"
#include "core/math/Quat.h"
#include "core/math/Vec2.h"
#include "core/math/Vec3.h"
#include "core/math/Vec4.h"
#include "ecs/ComponentReflection.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/HierarchyPanel.h"
#include "editor/InspectorPanel.h"
#include "editor/ReflectionInspector.h"
#include "render/CubeOrbitDemo.h"
#include "render/ImGuiPass.h"
#include "render/RenderDevice.h"
#include "scene/SceneComponents.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace
{

struct STestReflectedComponent
{
  bool m_bFlag = false;
  int32_t m_iCounter = 0;
  uint32_t m_uMask = 0u;
  float m_fSpeed = 1.0f;
  core::math::Vec2 m_v2Uv{ 0.0f, 0.0f };
  core::math::Vec3 m_v3Offset{ 0.0f, 0.0f, 0.0f };
  core::math::Vec4 m_v4Color{ 1.0f, 1.0f, 1.0f, 1.0f };
  core::math::Quat m_qOrient = core::math::Quat::Identity();
  char m_acTag[32]{};
};

struct STestStringComponent
{
  std::string m_sNote;
};

} // namespace

TEST_CASE("Hierarchy builder produces deterministic DFS tree respecting Transform parent-child links",
          "[editor][hierarchy]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);

  std::vector<editor::SHierarchyNode> vctNodes;
  editor::BuildHierarchyNodes(oRegistry, vctNodes);
  CHECK(vctNodes.empty());

  const ecs::Entity hRootA = editor::CreateSceneEntity(oRegistry, "RootA");
  const ecs::Entity hChildA1 = editor::CreateSceneEntity(oRegistry, "ChildA1", hRootA);
  const ecs::Entity hGrandChild = editor::CreateSceneEntity(oRegistry, "GrandChild", hChildA1);
  const ecs::Entity hChildA2 = editor::CreateSceneEntity(oRegistry, "ChildA2", hRootA);
  const ecs::Entity hRootB = editor::CreateSceneEntity(oRegistry, "RootB");

  // Entity without Transform must still appear at depth 0.
  const ecs::Entity hNoTransform = oRegistry.CreateEntity();

  editor::BuildHierarchyNodes(oRegistry, vctNodes);
  REQUIRE(vctNodes.size() == 6u);

  CHECK(vctNodes[0].m_hEntity == hRootA);
  CHECK(vctNodes[0].m_uDepth == 0u);
  CHECK(vctNodes[0].m_bHasChildren);
  CHECK(vctNodes[0].m_bHasTransform);

  CHECK(vctNodes[1].m_hEntity == hChildA1);
  CHECK(vctNodes[1].m_hParent == hRootA);
  CHECK(vctNodes[1].m_uDepth == 1u);
  CHECK(vctNodes[1].m_bHasChildren);

  CHECK(vctNodes[2].m_hEntity == hGrandChild);
  CHECK(vctNodes[2].m_hParent == hChildA1);
  CHECK(vctNodes[2].m_uDepth == 2u);
  CHECK_FALSE(vctNodes[2].m_bHasChildren);

  CHECK(vctNodes[3].m_hEntity == hChildA2);
  CHECK(vctNodes[3].m_hParent == hRootA);
  CHECK(vctNodes[3].m_uDepth == 1u);
  CHECK_FALSE(vctNodes[3].m_bHasChildren);

  CHECK(vctNodes[4].m_hEntity == hRootB);
  CHECK(vctNodes[4].m_uDepth == 0u);
  CHECK_FALSE(vctNodes[4].m_bHasChildren);

  CHECK(vctNodes[5].m_hEntity == hNoTransform);
  CHECK(vctNodes[5].m_uDepth == 0u);
  CHECK_FALSE(vctNodes[5].m_bHasTransform);

  CHECK(editor::FormatEntityLabel(oRegistry, hRootA) == "RootA");
  CHECK(editor::FormatEntityLabel(oRegistry, hNoTransform) == "Entity #" + std::to_string(hNoTransform.Index()));
}

TEST_CASE("Hierarchy entity lifecycle: rename, selection validation, recursive destroy and orphan recovery",
          "[editor][hierarchy]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);

  const ecs::Entity hParent = editor::CreateSceneEntity(oRegistry, "Parent");
  const ecs::Entity hChild = editor::CreateSceneEntity(oRegistry, "Child", hParent);
  const ecs::Entity hGrandChild = editor::CreateSceneEntity(oRegistry, "GrandChild", hChild);
  const ecs::Entity hSibling = editor::CreateSceneEntity(oRegistry, "Sibling");

  editor::CEditorState oState;
  oState.SelectEntity(hChild);
  CHECK(oState.ValidateSelection(oRegistry));
  CHECK(oState.GetSelectedEntity() == hChild);

  REQUIRE(editor::RenameEntity(oRegistry, hChild, "RenamedChild"));
  CHECK(editor::FormatEntityLabel(oRegistry, hChild) == "RenamedChild");

  // Recursive destroy removes Parent, Child, and GrandChild while leaving Sibling alive.
  REQUIRE(editor::DestroyEntityRecursive(oRegistry, hParent));
  CHECK_FALSE(oRegistry.IsAlive(hParent));
  CHECK_FALSE(oRegistry.IsAlive(hChild));
  CHECK_FALSE(oRegistry.IsAlive(hGrandChild));
  CHECK(oRegistry.IsAlive(hSibling));

  // Stale selection is cleared automatically.
  CHECK_FALSE(oState.ValidateSelection(oRegistry));
  CHECK_FALSE(oState.HasSelection());

  // Direct parent destruction (orphan) is handled safely by BuildHierarchyNodes.
  const ecs::Entity hOrphanParent = editor::CreateSceneEntity(oRegistry, "OrphanParent");
  const ecs::Entity hOrphanChild = editor::CreateSceneEntity(oRegistry, "OrphanChild", hOrphanParent);
  REQUIRE(oRegistry.DestroyEntity(hOrphanParent));

  std::vector<editor::SHierarchyNode> vctNodes;
  editor::BuildHierarchyNodes(oRegistry, vctNodes);
  REQUIRE(vctNodes.size() == 2u);
  bool bFoundSibling = false;
  bool bFoundOrphanChild = false;
  for (const editor::SHierarchyNode& rNode : vctNodes)
  {
    if (rNode.m_hEntity == hSibling)
    {
      bFoundSibling = true;
      CHECK(rNode.m_uDepth == 0u);
    }
    else if (rNode.m_hEntity == hOrphanChild)
    {
      bFoundOrphanChild = true;
      CHECK(rNode.m_uDepth == 0u);
      CHECK_FALSE(rNode.m_hParent.IsValid());
    }
  }
  CHECK(bFoundSibling);
  CHECK(bFoundOrphanChild);
}

TEST_CASE("Reflection inspector helpers format labels, read/write fields, and guard bounds without RTTI",
          "[editor][reflection]")
{
  CHECK(editor::reflection::FormatFieldLabel("m_v3LocalPosition") == "Local Position");
  CHECK(editor::reflection::FormatFieldLabel("m_qLocalRotation") == "Local Rotation");
  CHECK(editor::reflection::FormatFieldLabel("m_bCastShadows") == "Cast Shadows");
  CHECK(editor::reflection::FormatFieldLabel("m_fEmissionRateScale") == "Emission Rate Scale");
  CHECK(editor::reflection::FormatFieldLabel("m_hMaterial") == "Material");
  CHECK(editor::reflection::FormatFieldLabel("m_uLayerMask") == "Layer Mask");
  CHECK(editor::reflection::FormatFieldLabel("m_acName") == "Name");

  ecs::CRegistry oRegistry;
  const ecs::ComponentDescriptor& rDesc = oRegistry.RegisterComponent<STestReflectedComponent>(
      "TestReflected",
      {
          ECS_FIELD(STestReflectedComponent, m_bFlag, ecs::EFieldType::Bool),
          ECS_FIELD(STestReflectedComponent, m_iCounter, ecs::EFieldType::Int32),
          ECS_FIELD(STestReflectedComponent, m_uMask, ecs::EFieldType::UInt32),
          ECS_FIELD(STestReflectedComponent, m_fSpeed, ecs::EFieldType::Float),
          ECS_FIELD(STestReflectedComponent, m_v2Uv, ecs::EFieldType::Vec2),
          ECS_FIELD(STestReflectedComponent, m_v3Offset, ecs::EFieldType::Vec3),
          ECS_FIELD(STestReflectedComponent, m_v4Color, ecs::EFieldType::Vec4),
          ECS_FIELD(STestReflectedComponent, m_qOrient, ecs::EFieldType::Quat),
          ECS_FIELD(STestReflectedComponent, m_acTag, ecs::EFieldType::FixedString),
      });
  const uint32_t uReflectedSize = rDesc.m_uSize;

  const ecs::Entity hEntity = oRegistry.CreateEntity();
  STestReflectedComponent& rComp = oRegistry.Emplace<STestReflectedComponent>(hEntity);
  void* pRaw = oRegistry.TryGetRawById(hEntity, rDesc.m_uTypeId);
  REQUIRE(pRaw != nullptr);

  // Bool
  const ecs::FieldDescriptor* pFlag = rDesc.FindField("m_bFlag");
  REQUIRE(pFlag != nullptr);
  CHECK_FALSE(editor::reflection::IsFieldReadOnly(rDesc, *pFlag));
  REQUIRE(editor::reflection::TryWriteFieldBool(pRaw, rDesc.m_uSize, *pFlag, true));
  bool bRead = false;
  REQUIRE(editor::reflection::TryReadFieldBool(pRaw, rDesc.m_uSize, *pFlag, bRead));
  CHECK(bRead);
  CHECK(rComp.m_bFlag);

  // Int32 & UInt32 & Float
  const ecs::FieldDescriptor* pCounter = rDesc.FindField("m_iCounter");
  const ecs::FieldDescriptor* pMask = rDesc.FindField("m_uMask");
  const ecs::FieldDescriptor* pSpeed = rDesc.FindField("m_fSpeed");
  REQUIRE(pCounter != nullptr);
  REQUIRE(pMask != nullptr);
  REQUIRE(pSpeed != nullptr);
  REQUIRE(editor::reflection::TryWriteFieldInt32(pRaw, rDesc.m_uSize, *pCounter, -42));
  REQUIRE(editor::reflection::TryWriteFieldUInt32(pRaw, rDesc.m_uSize, *pMask, 0x1234u));
  REQUIRE(editor::reflection::TryWriteFieldFloat(pRaw, rDesc.m_uSize, *pSpeed, 3.5f));
  CHECK(rComp.m_iCounter == -42);
  CHECK(rComp.m_uMask == 0x1234u);
  CHECK(rComp.m_fSpeed == Catch::Approx(3.5f));

  // Vec2, Vec3, Vec4, Quat
  const ecs::FieldDescriptor* pUv = rDesc.FindField("m_v2Uv");
  const ecs::FieldDescriptor* pOffset = rDesc.FindField("m_v3Offset");
  const ecs::FieldDescriptor* pColor = rDesc.FindField("m_v4Color");
  const ecs::FieldDescriptor* pOrient = rDesc.FindField("m_qOrient");
  REQUIRE(editor::reflection::TryWriteFieldVec2(pRaw, rDesc.m_uSize, *pUv, core::math::Vec2(0.25f, 0.75f)));
  REQUIRE(editor::reflection::TryWriteFieldVec3(pRaw, rDesc.m_uSize, *pOffset, core::math::Vec3(1.0f, 2.0f, 3.0f)));
  REQUIRE(editor::reflection::TryWriteFieldVec4(pRaw, rDesc.m_uSize, *pColor, core::math::Vec4(0.1f, 0.2f, 0.3f, 1.0f)));
  REQUIRE(editor::reflection::TryWriteFieldQuat(pRaw, rDesc.m_uSize, *pOrient, core::math::Quat(0.0f, 2.0f, 0.0f, 2.0f)));
  CHECK(rComp.m_v2Uv.m_fX == Catch::Approx(0.25f));
  CHECK(rComp.m_v3Offset.m_fZ == Catch::Approx(3.0f));
  CHECK(rComp.m_v4Color.m_fY == Catch::Approx(0.2f));
  CHECK(rComp.m_qOrient.Length() == Catch::Approx(1.0f).margin(1e-4f));

  // FixedString
  const ecs::FieldDescriptor* pTag = rDesc.FindField("m_acTag");
  REQUIRE(editor::reflection::TryWriteFieldString(pRaw, rDesc.m_uSize, *pTag, "HeroTag"));
  std::string sReadTag;
  REQUIRE(editor::reflection::TryReadFieldString(pRaw, rDesc.m_uSize, *pTag, sReadTag));
  CHECK(sReadTag == "HeroTag");

  // std::string field via explicit FieldDescriptor (zero offsetof warnings on non-standard-layout types).
  const ecs::ComponentDescriptor& rStrDesc = oRegistry.RegisterComponent<STestStringComponent>(
      "TestString",
      {
          ecs::MakeFieldDescriptor("m_sNote", ecs::EFieldType::String, 0u, static_cast<uint32_t>(sizeof(std::string))),
      });
  oRegistry.Emplace<STestStringComponent>(hEntity);
  void* pStrRaw = oRegistry.TryGetRawById(hEntity, rStrDesc.m_uTypeId);
  const ecs::FieldDescriptor* pNoteField = rStrDesc.FindField("m_sNote");
  REQUIRE(pStrRaw != nullptr);
  REQUIRE(pNoteField != nullptr);
  REQUIRE(editor::reflection::TryWriteFieldString(pStrRaw, rStrDesc.m_uSize, *pNoteField, "DynamicNote"));
  std::string sReadNote;
  REQUIRE(editor::reflection::TryReadFieldString(pStrRaw, rStrDesc.m_uSize, *pNoteField, sReadNote));
  CHECK(sReadNote == "DynamicNote");

  // Bounds check rejects out-of-range descriptor safely.
  const ecs::FieldDescriptor oBadField = ecs::MakeFieldDescriptor("m_fBad", ecs::EFieldType::Float, 4096u, 4u);
  float fOut = 0.0f;
  CHECK_FALSE(editor::reflection::TryReadFieldFloat(pRaw, uReflectedSize, oBadField, fOut));
  CHECK_FALSE(editor::reflection::TryWriteFieldFloat(pRaw, uReflectedSize, oBadField, 1.0f));
}

TEST_CASE("Editing Transform via reflection marks dirty and propagates to child world matrix",
          "[editor][reflection][transform]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  editor::RegisterEditorComponents(oRegistry);

  const ecs::Entity hParent = editor::CreateSceneEntity(oRegistry, "Parent");
  const ecs::Entity hChild = editor::CreateSceneEntity(oRegistry, "Child", hParent);
  scene::CTransformHierarchy::SetLocalPosition(oRegistry, hChild, core::math::Vec3(0.0f, 2.0f, 0.0f));

  scene::CTransformHierarchy oHierarchy;
  oHierarchy.UpdateWorldTransforms(oRegistry);
  CHECK(oRegistry.Get<scene::Transform>(hChild).WorldPosition().m_fY == Catch::Approx(2.0f));

  const ecs::ComponentDescriptor* pTrDesc = oRegistry.GetComponentDescriptor<scene::Transform>();
  REQUIRE(pTrDesc != nullptr);
  const ecs::FieldDescriptor* pPosField = pTrDesc->FindField("m_v3LocalPosition");
  REQUIRE(pPosField != nullptr);

  void* pParentRaw = oRegistry.TryGetRawById(hParent, pTrDesc->m_uTypeId);
  REQUIRE(pParentRaw != nullptr);
  REQUIRE(editor::reflection::TryWriteFieldVec3(
      pParentRaw, pTrDesc->m_uSize, *pPosField, core::math::Vec3(5.0f, 1.0f, -3.0f)));
  editor::reflection::OnComponentEdited(oRegistry, hParent, pTrDesc->m_uTypeId);

  oHierarchy.UpdateWorldTransforms(oRegistry);
  const core::math::Vec3 v3ChildWorld = oRegistry.Get<scene::Transform>(hChild).WorldPosition();
  CHECK(v3ChildWorld.m_fX == Catch::Approx(5.0f));
  CHECK(v3ChildWorld.m_fY == Catch::Approx(3.0f));
  CHECK(v3ChildWorld.m_fZ == Catch::Approx(-3.0f));

  // Verify read-only classification and formatting for Transform hierarchy & matrix fields.
  const ecs::FieldDescriptor* pParentField = pTrDesc->FindField("m_hParent");
  const ecs::FieldDescriptor* pWorldField = pTrDesc->FindField("m_m4WorldMatrix");
  REQUIRE(pParentField != nullptr);
  REQUIRE(pWorldField != nullptr);
  CHECK(editor::reflection::IsFieldReadOnly(*pTrDesc, *pParentField));
  CHECK(editor::reflection::IsFieldReadOnly(*pTrDesc, *pWorldField));

  const void* pChildRaw = oRegistry.TryGetRawById(hChild, pTrDesc->m_uTypeId);
  const std::string sFormattedParent =
      editor::reflection::FormatFieldValue(pChildRaw, pTrDesc->m_uSize, *pParentField, &oRegistry);
  CHECK(sFormattedParent.find("Parent") != std::string::npos);
}

TEST_CASE("CCubeOrbitDemo runs Viewport, Hierarchy and Inspector panels headless without errors",
          "[editor][imgui][demo]")
{
  auto pDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(pDevice->Initialize(oWin));

  render::CCubeOrbitDemo oDemo;
  REQUIRE(oDemo.Initialize(*pDevice, render::Backend::Headless));

  render::CImGuiPass oImGuiPass;
  render::SImGuiPassConfig oConfig{};
  oConfig.m_bEnableDocking = true;
  oConfig.m_bShowDemoWindow = false;
  oConfig.m_pIniFilename = "";
  REQUIRE(oImGuiPass.Initialize(*pDevice, oConfig));

  // Demo scene starts with 4 entities (Root Cube -> Child Cube, Audio Emitter, Particle Stub) and Root Cube selected.
  CHECK(oDemo.GetRegistry().AliveCount() == 4u);
  CHECK(oDemo.GetEditorState().HasSelection());
  CHECK(editor::FormatEntityLabel(oDemo.GetRegistry(), oDemo.GetEditorState().GetSelectedEntity()) == "Root Cube");

  // Frame 1: only Root Cube is visible -> 1 draw.
  REQUIRE(pDevice->BeginFrame(render::Color{ 24, 28, 38, 255 }));
  REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f, &oImGuiPass));
  pDevice->EndFrame();
  CHECK(oDemo.GetDrawCount() == 1u);

  // Toggle Child Cube visibility via reflection and verify 2 draws on the next frame.
  std::vector<editor::SHierarchyNode> vctNodes;
  editor::BuildHierarchyNodes(oDemo.GetRegistry(), vctNodes);
  ecs::Entity hChildCube = ecs::Entity::Invalid();
  for (const editor::SHierarchyNode& rNode : vctNodes)
  {
    if (editor::FormatEntityLabel(oDemo.GetRegistry(), rNode.m_hEntity) == "Child Cube")
    {
      hChildCube = rNode.m_hEntity;
      break;
    }
  }
  REQUIRE(hChildCube.IsValid());

  const ecs::ComponentDescriptor* pMeshDesc = oDemo.GetRegistry().GetComponentDescriptor<scene::MeshRenderer>();
  REQUIRE(pMeshDesc != nullptr);
  const ecs::FieldDescriptor* pVisibleField = pMeshDesc->FindField("m_bVisible");
  REQUIRE(pVisibleField != nullptr);
  void* pChildMeshRaw = oDemo.GetRegistry().TryGetRawById(hChildCube, pMeshDesc->m_uTypeId);
  REQUIRE(pChildMeshRaw != nullptr);
  REQUIRE(editor::reflection::TryWriteFieldBool(pChildMeshRaw, pMeshDesc->m_uSize, *pVisibleField, true));

  oDemo.GetEditorState().SelectEntity(hChildCube);
  REQUIRE(pDevice->BeginFrame(render::Color{ 24, 28, 38, 255 }));
  REQUIRE(oDemo.RenderFrame(*pDevice, 1.0f / 60.0f, &oImGuiPass));
  pDevice->EndFrame();
  CHECK(oDemo.GetDrawCount() == 3u);
  CHECK(oImGuiPass.GetRenderedFrameCount() == 2u);

  oImGuiPass.Shutdown(*pDevice);
  oDemo.Shutdown(*pDevice);
  pDevice->Shutdown();
}
