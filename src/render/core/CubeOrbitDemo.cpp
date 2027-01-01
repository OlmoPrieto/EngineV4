#include "render/CubeOrbitDemo.h"

#ifndef ENGINEV4_ENABLE_IMGUI
#define ENGINEV4_ENABLE_IMGUI 1
#endif

#if ENGINEV4_ENABLE_IMGUI
#include "assets/MaterialLoader.h"
#include "assets/MeshAsset.h"
#include "assets/TextureLoader.h"
#include "editor/ViewportPicking.h"
#include "render/ImGuiPass.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"

#include "imgui.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>

namespace render
{
  namespace
  {
    constexpr float kMaxPitchRadians = 1.45f;
    constexpr float kMinDistance = 1.2f;
    constexpr float kMaxDistance = 25.0f;

#if ENGINEV4_ENABLE_IMGUI

    constexpr CCubeOrbitDemo::SVertex kCubeVertices[24] = {
        // +Z (front)
        {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
        {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
        {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
        {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}},
        // -Z (back)
        {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}},
        {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}},
        {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}},
        {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}},
        // +X (right)
        {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}},
        {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}},
        {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}},
        {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}},
        // -X (left)
        {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}},
        {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}},
        {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}},
        {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}},
        // +Y (top)
        {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}},
        {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}},
        {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        // -Y (bottom)
        {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}},
        {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}},
        {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}},
        {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}},
    };

    constexpr std::uint32_t kCubeIndices[36] = {
        0,  1,  2,  0,  2,  3,  // +Z
        4,  5,  6,  4,  6,  7,  // -Z
        8,  9,  10, 8,  10, 11, // +X
        12, 13, 14, 12, 14, 15, // -X
        16, 17, 18, 16, 18, 19, // +Y
        20, 21, 22, 20, 22, 23  // -Y
    };

    struct alignas(16) SMaterialCubePushConstants
    {
      float m_afViewProj[16] = {};
      float m_afCameraPos[3] = {0.0f, 0.0f, 0.0f};
      std::uint32_t m_uMaterialIndex = 0u;
    };

    static_assert(sizeof(SMaterialCubePushConstants) == 80u, "Material push constants must be 80 bytes.");

    void BuildTexturedCubeVertices(assets::MeshVertex (&aOutVerts)[24]) noexcept
    {
      constexpr float aFaceTangents[6][4] = {
          {1.0f, 0.0f, 0.0f, 1.0f},  // +Z
          {-1.0f, 0.0f, 0.0f, 1.0f}, // -Z
          {0.0f, 0.0f, -1.0f, 1.0f}, // +X
          {0.0f, 0.0f, 1.0f, 1.0f},  // -X
          {1.0f, 0.0f, 0.0f, 1.0f},  // +Y
          {1.0f, 0.0f, 0.0f, 1.0f},  // -Y
      };
      constexpr float aCornerUvs[4][2] = {
          {0.0f, 1.0f},
          {1.0f, 1.0f},
          {1.0f, 0.0f},
          {0.0f, 0.0f},
      };

      for (std::uint32_t uIdx = 0u; uIdx < 24u; ++uIdx)
      {
        const std::uint32_t uFace = uIdx / 4u;
        const std::uint32_t uCorner = uIdx % 4u;
        aOutVerts[uIdx].m_v3Position = core::math::Vec3(
            kCubeVertices[uIdx].m_afPosition[0],
            kCubeVertices[uIdx].m_afPosition[1],
            kCubeVertices[uIdx].m_afPosition[2]);
        aOutVerts[uIdx].m_v3Normal = core::math::Vec3(
            kCubeVertices[uIdx].m_afNormal[0],
            kCubeVertices[uIdx].m_afNormal[1],
            kCubeVertices[uIdx].m_afNormal[2]);
        aOutVerts[uIdx].m_v2Uv = core::math::Vec2(aCornerUvs[uCorner][0], aCornerUvs[uCorner][1]);
        aOutVerts[uIdx].m_v4Tangent = core::math::Vec4(
            aFaceTangents[uFace][0],
            aFaceTangents[uFace][1],
            aFaceTangents[uFace][2],
            aFaceTangents[uFace][3]);
      }
    }

    bool MaterialNeedsTextureResolution(const assets::MaterialAsset &rMat) noexcept
    {
      auto fnSlotPending = [](const assets::MaterialTextureSlot &rSlot) noexcept {
        return rSlot.HasTexturePath() && !rSlot.HasBindlessIndex();
      };
      return fnSlotPending(rMat.m_oAlbedoMap) ||
             fnSlotPending(rMat.m_oMetallicMap) ||
             fnSlotPending(rMat.m_oRoughnessMap) ||
             fnSlotPending(rMat.m_oNormalMap) ||
             fnSlotPending(rMat.m_oEmissiveMap);
    }
#endif
  } // namespace

  // ---- COrbitCamera ---------------------------------------------------------------------------

  void COrbitCamera::Update(float fDeltaSeconds,
                            const IRenderDevice &oDevice,
                            bool bAllowMouseInput,
                            bool bAllowKeyboardInput)
  {
    const float fClampedDt = std::max(0.0f, std::min(fDeltaSeconds, 0.1f));
    bool bManualOrbit = false;

    const std::size_t uTouchCount = bAllowMouseInput ? oDevice.GetTouchCount() : 0u;
    if (uTouchCount >= 2u)
    {
      m_bDragging = false;
      m_bTouchDragging = false;
      m_iActiveTouchId = -1;

      const TouchPoint oTouch0 = oDevice.GetTouch(0u);
      const TouchPoint oTouch1 = oDevice.GetTouch(1u);
      const float fDx = oTouch1.position.x - oTouch0.position.x;
      const float fDy = oTouch1.position.y - oTouch0.position.y;
      const float fPinchDist = std::sqrt(fDx * fDx + fDy * fDy);
      if (m_bPinching && fPinchDist > 1.0f && m_fLastPinchDistance > 1.0f)
        SetDistance(m_fDistance - (fPinchDist - m_fLastPinchDistance) * 0.02f);

      m_bPinching = true;
      m_fLastPinchDistance = fPinchDist;
      bManualOrbit = true;
    }
    else if (uTouchCount == 1u)
    {
      m_bDragging = false;
      m_bPinching = false;
      m_fLastPinchDistance = 0.0f;

      const TouchPoint oTouch = oDevice.GetTouch(0u);
      if (m_bTouchDragging && m_iActiveTouchId == oTouch.id)
      {
        const float fDx = oTouch.position.x - m_v2LastTouch.x;
        const float fDy = oTouch.position.y - m_v2LastTouch.y;
        Orbit(-fDx * 0.008f, fDy * 0.008f);
      }
      m_bTouchDragging = true;
      m_iActiveTouchId = oTouch.id;
      m_v2LastTouch = oTouch.position;
      bManualOrbit = true;
    }
    else
    {
      m_bTouchDragging = false;
      m_iActiveTouchId = -1;
      m_bPinching = false;
      m_fLastPinchDistance = 0.0f;

      if (bAllowMouseInput && oDevice.IsMouseButtonDown(MouseButton::Left))
      {
        const Vec2 v2Mouse = oDevice.GetMousePosition();
        if (m_bDragging)
        {
          const float fDx = v2Mouse.x - m_v2LastMouse.x;
          const float fDy = v2Mouse.y - m_v2LastMouse.y;
          Orbit(-fDx * 0.008f, fDy * 0.008f);
        }
        m_bDragging = true;
        m_v2LastMouse = v2Mouse;
        bManualOrbit = true;
      }
      else
      {
        m_bDragging = false;
      }
    }

    if (bAllowKeyboardInput && oDevice.IsKeyDown(Key::Left))
    {
      Orbit(-1.8f * fClampedDt, 0.0f);
      bManualOrbit = true;
    }
    if (bAllowKeyboardInput && oDevice.IsKeyDown(Key::Right))
    {
      Orbit(1.8f * fClampedDt, 0.0f);
      bManualOrbit = true;
    }

    if (m_bAutoOrbitEnabled && !bManualOrbit)
      Orbit(m_fAutoOrbitSpeed * fClampedDt, 0.0f);
  }

  void COrbitCamera::Orbit(float fDeltaYaw, float fDeltaPitch) noexcept
  {
    m_fYaw += fDeltaYaw;
    m_fPitch = std::max(-kMaxPitchRadians, std::min(kMaxPitchRadians, m_fPitch + fDeltaPitch));
  }

  void COrbitCamera::SetAngles(float fYawRadians, float fPitchRadians) noexcept
  {
    m_fYaw = fYawRadians;
    m_fPitch = std::max(-kMaxPitchRadians, std::min(kMaxPitchRadians, fPitchRadians));
  }

  void COrbitCamera::SetDistance(float fDistance) noexcept
  {
    m_fDistance = std::max(kMinDistance, std::min(kMaxDistance, fDistance));
  }

  void COrbitCamera::SetTarget(const core::math::Vec3 &v3Target) noexcept
  {
    m_v3Target = v3Target;
  }

  core::math::Vec3 COrbitCamera::GetEyePosition() const noexcept
  {
    const float fCosPitch = std::cos(m_fPitch);
    const float fX = m_fDistance * fCosPitch * std::sin(m_fYaw);
    const float fY = m_fDistance * std::sin(m_fPitch);
    const float fZ = m_fDistance * fCosPitch * std::cos(m_fYaw);
    return core::math::Vec3(m_v3Target.m_fX + fX, m_v3Target.m_fY + fY, m_v3Target.m_fZ + fZ);
  }

  core::math::Mat4 COrbitCamera::GetViewMatrix() const noexcept
  {
    return core::math::Mat4::LookAt(GetEyePosition(), m_v3Target, core::math::Vec3::Up());
  }

  core::math::Mat4 COrbitCamera::GetProjectionMatrix(float fAspectRatio) const noexcept
  {
    const float fSafeAspect = (fAspectRatio > 0.001f) ? fAspectRatio : 1.0f;
    return core::math::Mat4::PerspectiveReverseZ(m_fFovYRadians, fSafeAspect, m_fNear, m_fFar);
  }

  core::math::Mat4 COrbitCamera::GetViewProjectionMatrix(float fAspectRatio) const noexcept
  {
    return GetProjectionMatrix(fAspectRatio) * GetViewMatrix();
  }

  // ---- CCubeOrbitDemo -------------------------------------------------------------------------

#if ENGINEV4_ENABLE_IMGUI

  bool CCubeOrbitDemo::Initialize(IRenderDevice &oDevice, Backend eBackend)
  {
    Shutdown(oDevice);

    // Configure asset manager and material catalog for live ".mat" selection & editing (F2-03b).
    m_oAssetManager.SetAssetRoot("assets");
    (void)m_oAssetManager.RegisterLoader<assets::MaterialAsset>(
        assets::kExtMat, std::make_unique<assets::CMaterialLoader>());
    (void)assets::CTextureLoader::RegisterDefaultExtensions(m_oAssetManager);
    m_oMaterialContext.BindAssetManager(&m_oAssetManager);
    (void)m_oMaterialContext.RefreshCatalog();

    // Prefer the Bindless material_mesh pipeline so live .mat edits reflect immediately in the viewport.
    m_bUseMaterialPipeline = false;
    if (oDevice.SupportsBindless() && m_oMaterialSystem.Initialize(oDevice))
    {
      if (eBackend == Backend::Metal)
        m_oShader = oDevice.LoadShader("assets/shaders/material_mesh.metal", "assets/shaders/material_mesh.metal");
      else
        m_oShader = oDevice.LoadShader("shaders/material_mesh.vert.spv", "shaders/material_mesh.frag.spv");

      if (m_oShader)
      {
        m_bUseMaterialPipeline = true;
      }
      else
      {
        m_oMaterialSystem.Shutdown(oDevice);
      }
    }

    if (!m_bUseMaterialPipeline)
    {
      if (eBackend == Backend::Metal)
        m_oShader = oDevice.LoadShader("assets/shaders/mesh.metal", "assets/shaders/mesh.metal");
      else
        m_oShader = oDevice.LoadShader("shaders/mesh.vert.spv", "shaders/mesh.frag.spv");
    }

    if (!m_oShader)
    {
      Shutdown(oDevice);
      return false;
    }

    assets::MeshVertex aTexturedCubeVerts[24]{};
    BufferDesc oVbDesc{};
    if (m_bUseMaterialPipeline)
    {
      BuildTexturedCubeVertices(aTexturedCubeVerts);
      oVbDesc.size = sizeof(aTexturedCubeVerts);
      oVbDesc.initialData = aTexturedCubeVerts;
    }
    else
    {
      oVbDesc.size = sizeof(kCubeVertices);
      oVbDesc.initialData = kCubeVertices;
    }
    oVbDesc.usage = BufferUsage::Vertex;
    oVbDesc.ring = false;
    m_oVertexBuffer = oDevice.CreateBuffer(oVbDesc);

    BufferDesc oIbDesc{};
    oIbDesc.size = sizeof(kCubeIndices);
    oIbDesc.usage = BufferUsage::Index;
    oIbDesc.ring = false;
    oIbDesc.initialData = kCubeIndices;
    m_oIndexBuffer = oDevice.CreateBuffer(oIbDesc);
    m_uIndexCount = static_cast<std::uint32_t>(sizeof(kCubeIndices) / sizeof(kCubeIndices[0]));

    BufferDesc oInstanceDesc{};
    oInstanceDesc.size = kRingMinAlignment * 64u;
    oInstanceDesc.usage = BufferUsage::Storage;
    oInstanceDesc.ring = true;
    m_oInstanceBuffer = oDevice.CreateBuffer(oInstanceDesc);

    if (m_bUseMaterialPipeline)
    {
      BufferDesc oMaterialDesc{};
      oMaterialDesc.size = kRingMinAlignment * 64u;
      oMaterialDesc.usage = BufferUsage::Storage;
      oMaterialDesc.ring = true;
      m_oMaterialBuffer = oDevice.CreateBuffer(oMaterialDesc);
    }

    PipelineDesc3D oPipeDesc{};
    oPipeDesc.shader = m_oShader;
    if (m_bUseMaterialPipeline)
    {
      oPipeDesc.vertexStride = static_cast<std::uint32_t>(sizeof(assets::MeshVertex));
      oPipeDesc.attributeCount = 4;
      oPipeDesc.attributes[0] = {0, VertexFormat::Float3, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v3Position))};
      oPipeDesc.attributes[1] = {1, VertexFormat::Float3, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v3Normal))};
      oPipeDesc.attributes[2] = {2, VertexFormat::Float2, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v2Uv))};
      oPipeDesc.attributes[3] = {3, VertexFormat::Float4, static_cast<std::uint32_t>(offsetof(assets::MeshVertex, m_v4Tangent))};
    }
    else
    {
      oPipeDesc.vertexStride = sizeof(SVertex);
      oPipeDesc.attributeCount = 2;
      oPipeDesc.attributes[0] = {0, VertexFormat::Float3, 0};
      oPipeDesc.attributes[1] = {1, VertexFormat::Float3, static_cast<std::uint32_t>(sizeof(float) * 3)};
    }
    oPipeDesc.depth = {DepthFormat::D32Float, true, true, CompareOp::GreaterOrEqual};
    oPipeDesc.raster = {CullMode::Back, false, BlendMode::Opaque};
    m_oPipeline = oDevice.CreatePipeline3D(oPipeDesc);

    if (!m_oVertexBuffer || !m_oIndexBuffer || !m_oInstanceBuffer || !m_oPipeline ||
        (m_bUseMaterialPipeline && !m_oMaterialBuffer))
    {
      Shutdown(oDevice);
      return false;
    }

    (void)m_oDebugLinePass.Initialize(oDevice, eBackend, kDefaultDebugLineMaxSegments);
    InitializeDemoScene();
    InitializePhysicsSandbox();

    m_uDrawCount = 0;
    m_bViewportCanvasHovered = false;
    m_bViewportDragging = false;
    m_bViewportClickPending = false;
    m_bInitialized = true;
    return true;
  }

  void CCubeOrbitDemo::InitializeDemoScene()
  {
    m_oRegistry.Clear();
    m_oEditorState.ClearSelection();

    scene::RegisterSceneComponents(m_oRegistry);
    editor::RegisterEditorComponents(m_oRegistry);
    m_oTransformHierarchy.Reserve(64u);

    // Preload default ".mat" materials when discovered in assets/materials/.
    scene::MaterialHandle hDefaultMat = scene::MaterialHandle::Invalid();
    scene::MaterialHandle hSecondaryMat = scene::MaterialHandle::Invalid();
    const auto &vctCatalog = m_oMaterialContext.GetCatalog();
    if (!vctCatalog.empty())
    {
      if (m_oMaterialContext.FindEntryByPath("materials/default_white.mat") != nullptr)
        hDefaultMat = m_oMaterialContext.LoadOrSelectMaterial("materials/default_white.mat");
      else
        hDefaultMat = m_oMaterialContext.LoadOrSelectMaterial(vctCatalog[0].m_sVirtualPath);

      if (m_oMaterialContext.FindEntryByPath("materials/copper.mat") != nullptr)
        hSecondaryMat = m_oMaterialContext.LoadOrSelectMaterial("materials/copper.mat");
      else if (vctCatalog.size() > 1u)
        hSecondaryMat = m_oMaterialContext.LoadOrSelectMaterial(vctCatalog[1].m_sVirtualPath);

      if (hDefaultMat.IsValid())
        m_oMaterialContext.SelectMaterial(hDefaultMat);
    }

    const ecs::Entity hRootCube = editor::CreateSceneEntity(m_oRegistry, "Root Cube");
    if (hRootCube.IsValid())
    {
      scene::MeshRenderer oRootMesh{};
      oRootMesh.m_hMaterial = hDefaultMat;
      oRootMesh.m_bVisible = true;
      m_oRegistry.Emplace<scene::MeshRenderer>(hRootCube, oRootMesh);
      m_oEditorState.SelectEntity(hRootCube);
    }

    const ecs::Entity hChildCube = editor::CreateSceneEntity(m_oRegistry, "Child Cube", hRootCube);
    if (hChildCube.IsValid())
    {
      scene::CTransformHierarchy::SetLocalPosition(m_oRegistry, hChildCube, core::math::Vec3(1.6f, 0.4f, 0.0f));
      scene::CTransformHierarchy::SetLocalScale(m_oRegistry, hChildCube, core::math::Vec3(0.45f, 0.45f, 0.45f));
      scene::MeshRenderer oChildMesh{};
      oChildMesh.m_hMaterial = hSecondaryMat.IsValid() ? hSecondaryMat : hDefaultMat;
      oChildMesh.m_bVisible = false;
      m_oRegistry.Emplace<scene::MeshRenderer>(hChildCube, oChildMesh);
    }

    const ecs::Entity hAudioEmitter = editor::CreateSceneEntity(m_oRegistry, "Audio Emitter");
    if (hAudioEmitter.IsValid())
    {
      scene::CTransformHierarchy::SetLocalPosition(m_oRegistry, hAudioEmitter, core::math::Vec3(-1.5f, 0.0f, 0.0f));
      m_oRegistry.Emplace<scene::AudioSource>(hAudioEmitter);
    }

    const ecs::Entity hParticles = editor::CreateSceneEntity(m_oRegistry, "Particle Stub");
    if (hParticles.IsValid())
    {
      scene::CTransformHierarchy::SetLocalPosition(m_oRegistry, hParticles, core::math::Vec3(0.0f, 1.5f, 0.0f));
      m_oRegistry.Emplace<scene::ParticleEmitter>(hParticles);
    }

    m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);
  }

  void CCubeOrbitDemo::SetPhysicsDebugEnabled(bool bEnabled) noexcept
  {
    m_bPhysicsDebugEnabled = bEnabled;
    if (bEnabled && !m_bPhysicsSandboxInitialized)
      InitializePhysicsSandbox();
  }

  void CCubeOrbitDemo::InitializePhysicsSandbox()
  {
    m_oPhysicsWorld.Clear();
    m_oPhysicsWorld.Reserve(32u);

    // 1. Flat ground floor (top surface at y = 0.0).
    {
      physics::SPhysicsBodyDesc oFloorDesc{};
      oFloorDesc.m_eType = physics::EBodyType::Static;
      oFloorDesc.m_v3Position = core::math::Vec3(0.0f, -0.25f, 0.0f);
      oFloorDesc.m_oShape = physics::SBodyShape::MakeBox(core::math::Vec3(10.0f, 0.25f, 6.0f));
      oFloorDesc.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
      (void)m_oPhysicsWorld.CreateBody(oFloorDesc);
    }

    // 2. Ascending ramp connecting (x = -1.5, y = 0.0) to (x = 1.5, y = 1.2) (~21.8 deg).
    const float fRampSpanX = 3.0f;
    const float fRampRiseY = 1.2f;
    const float fRampAngle = std::atan2(fRampRiseY, fRampSpanX);
    const float fRampHalfLen = 0.5f * std::sqrt(fRampSpanX * fRampSpanX + fRampRiseY * fRampRiseY);
    const float fRampHalfThick = 0.1f;
    const float fSinA = std::sin(fRampAngle);
    const float fCosA = std::cos(fRampAngle);

    {
      physics::SPhysicsBodyDesc oRampUpDesc{};
      oRampUpDesc.m_eType = physics::EBodyType::Static;
      oRampUpDesc.m_v3Position =
          core::math::Vec3(fRampHalfThick * fSinA, 0.5f * fRampRiseY - fRampHalfThick * fCosA, 0.0f);
      oRampUpDesc.m_qRotation = core::math::Quat::FromAxisAngle(core::math::Vec3::UnitZ(), fRampAngle);
      oRampUpDesc.m_oShape = physics::SBodyShape::MakeBox(core::math::Vec3(fRampHalfLen, fRampHalfThick, 1.8f));
      oRampUpDesc.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
      (void)m_oPhysicsWorld.CreateBody(oRampUpDesc);
    }

    // 3. Raised platform at y = 1.2 spanning x in [1.5, 4.5].
    {
      physics::SPhysicsBodyDesc oPlatformDesc{};
      oPlatformDesc.m_eType = physics::EBodyType::Static;
      oPlatformDesc.m_v3Position = core::math::Vec3(3.0f, 0.6f, 0.0f);
      oPlatformDesc.m_oShape = physics::SBodyShape::MakeBox(core::math::Vec3(1.5f, 0.6f, 1.8f));
      oPlatformDesc.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
      (void)m_oPhysicsWorld.CreateBody(oPlatformDesc);
    }

    // 4. Descending ramp connecting (x = 4.5, y = 1.2) back to (x = 7.5, y = 0.0).
    {
      physics::SPhysicsBodyDesc oRampDownDesc{};
      oRampDownDesc.m_eType = physics::EBodyType::Static;
      oRampDownDesc.m_v3Position =
          core::math::Vec3(6.0f - fRampHalfThick * fSinA, 0.5f * fRampRiseY - fRampHalfThick * fCosA, 0.0f);
      oRampDownDesc.m_qRotation = core::math::Quat::FromAxisAngle(core::math::Vec3::UnitZ(), -fRampAngle);
      oRampDownDesc.m_oShape = physics::SBodyShape::MakeBox(core::math::Vec3(fRampHalfLen, fRampHalfThick, 1.8f));
      oRampDownDesc.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
      (void)m_oPhysicsWorld.CreateBody(oRampDownDesc);
    }

    // 5. Back wall obstacle for wall-slide demonstration.
    {
      physics::SPhysicsBodyDesc oWallDesc{};
      oWallDesc.m_eType = physics::EBodyType::Static;
      oWallDesc.m_v3Position = core::math::Vec3(2.0f, 1.0f, -3.2f);
      oWallDesc.m_oShape = physics::SBodyShape::MakeBox(core::math::Vec3(4.0f, 1.0f, 0.25f));
      oWallDesc.m_oFilter = physics::CollisionFilter::FromLayer(physics::ECollisionLayer::Static);
      (void)m_oPhysicsWorld.CreateBody(oWallDesc);
    }

    physics::SCapsuleControllerConfig oCapCfg{};
    oCapCfg.m_fRadius = 0.35f;
    oCapCfg.m_fTotalHeight = 1.6f;
    oCapCfg.m_fMoveSpeed = 3.2f;
    m_oCapsuleController.SetConfig(oCapCfg);
    m_oCapsuleController.SetBasePosition(core::math::Vec3(-4.0f, 0.05f, 0.0f));
    m_fPatrolDirection = 1.0f;
    m_v3CapsuleFacing = core::math::Vec3::UnitX();
    m_bPhysicsSandboxInitialized = true;
  }

  void CCubeOrbitDemo::StepPhysicsSandbox(IRenderDevice &oDevice, float fDeltaSeconds, bool bAllowKeyboardInput)
  {
    if (!m_bPhysicsSandboxInitialized)
      InitializePhysicsSandbox();

    const float fDt = std::clamp(fDeltaSeconds, 0.0f, 0.05f);
    if (fDt <= 0.0f)
      return;

    core::math::Vec3 v3MoveInput = core::math::Vec3::Zero();
    bool bJump = false;
    bool bManualKey = false;

    (void)oDevice;
    if (bAllowKeyboardInput && ImGui::GetCurrentContext() != nullptr)
    {
      if (ImGui::IsKeyDown(ImGuiKey_W))
      {
        v3MoveInput.m_fZ -= 1.0f;
        bManualKey = true;
      }
      if (ImGui::IsKeyDown(ImGuiKey_S))
      {
        v3MoveInput.m_fZ += 1.0f;
        bManualKey = true;
      }
      if (ImGui::IsKeyDown(ImGuiKey_A))
      {
        v3MoveInput.m_fX -= 1.0f;
        bManualKey = true;
      }
      if (ImGui::IsKeyDown(ImGuiKey_D))
      {
        v3MoveInput.m_fX += 1.0f;
        bManualKey = true;
      }
      if (ImGui::IsKeyPressed(ImGuiKey_Space))
      {
        bJump = true;
        bManualKey = true;
      }
    }

    if (bManualKey)
    {
      m_bPhysicsAutoPatrol = false;
      const float fLen = v3MoveInput.Length();
      if (fLen > 1e-4f)
        v3MoveInput = v3MoveInput / fLen;
    }
    else if (m_bPhysicsAutoPatrol)
    {
      const core::math::Vec3 &v3Pos = m_oCapsuleController.GetBasePosition();
      if (v3Pos.m_fX >= 8.2f)
        m_fPatrolDirection = -1.0f;
      else if (v3Pos.m_fX <= -4.2f)
        m_fPatrolDirection = 1.0f;
      v3MoveInput = core::math::Vec3(m_fPatrolDirection, 0.0f, 0.0f);
    }

    if (v3MoveInput.LengthSquared() > 1e-4f)
      m_v3CapsuleFacing = v3MoveInput.Normalize();

    const core::math::Vec3 v3DesiredVel = v3MoveInput * m_oCapsuleController.GetConfig().m_fMoveSpeed;
    (void)m_oCapsuleController.Move(m_oPhysicsWorld, v3DesiredVel, bJump, fDt, physics::SQueryFilter::Default());
  }

  void CCubeOrbitDemo::BuildPhysicsDebugLines()
  {
    m_oDebugDraw.Clear();

    if (m_bDebugDrawGrid)
      m_oDebugDraw.DrawGrid(10.0f, 1.0f, 0.002f, Color{60, 72, 92, 130});

    // Draw BVH fat AABBs, static world colliders, contacts, and velocities.
    m_oDebugDraw.DrawPhysicsWorld(m_oPhysicsWorld, m_oPhysicsDebugOptions);

    // Draw the walking character capsule collider and its tight world AABB.
    const physics::SCapsule oCapsule = m_oCapsuleController.GetWorldCapsule();
    if (m_oPhysicsDebugOptions.m_bDrawColliders)
    {
      const Color oCapColor =
          m_oCapsuleController.IsGrounded() ? Color{95, 255, 130, 255} : Color{255, 215, 70, 255};
      m_oDebugDraw.DrawCapsule(oCapsule, oCapColor, 16u);
    }
    if (m_oPhysicsDebugOptions.m_bDrawBroadphaseAABBs)
    {
      m_oDebugDraw.DrawAABB(oCapsule.ComputeBounds(), Color{255, 210, 80, 180});
    }

    if (m_bDebugDrawVectors)
    {
      const core::math::Vec3 v3Center = m_oCapsuleController.GetCenterPosition();
      const core::math::Vec3 &v3Vel = m_oCapsuleController.GetVelocity();
      if (v3Vel.LengthSquared() > 1e-4f)
        m_oDebugDraw.DrawVector(v3Center, v3Vel * 0.35f, Color{90, 175, 255, 255}, 0.22f);

      if (m_oCapsuleController.IsGrounded())
      {
        m_oDebugDraw.DrawVector(m_oCapsuleController.GetGroundPoint(),
                                m_oCapsuleController.GetGroundNormal() * 0.75f,
                                Color{255, 85, 180, 255}, 0.22f);
      }

      // Forward look-ahead raycast probe from capsule chest.
      const physics::SRay oProbeRay(v3Center, m_v3CapsuleFacing, 3.0f);
      physics::SRaycastHit oRayHit{};
      if (m_oPhysicsWorld.Raycast(oProbeRay, oRayHit))
      {
        (void)m_oDebugDraw.DrawLine(oProbeRay.m_v3Origin, oRayHit.m_v3Point, Color{255, 90, 90, 255});
        m_oDebugDraw.DrawVector(oRayHit.m_v3Point, oRayHit.m_v3Normal * 0.5f, Color{255, 180, 70, 255}, 0.25f);
      }
      else
      {
        (void)m_oDebugDraw.DrawLine(oProbeRay.m_v3Origin, oProbeRay.PointAt(oProbeRay.m_fMaxDistance),
                                    Color{150, 220, 255, 160});
      }
    }
  }

  bool CCubeOrbitDemo::SaveSceneToFile(const char *_szPath)
  {
    if (_szPath == nullptr || _szPath[0] == '\0')
    {
      m_sSceneStatus = "Scene path is empty.";
      m_bSceneStatusError = true;
      return false;
    }

    const std::filesystem::path oFilePath(_szPath);
    const std::filesystem::path oParentDir = oFilePath.parent_path();
    if (!oParentDir.empty())
    {
      std::error_code oEc;
      std::filesystem::create_directories(oParentDir, oEc);
      if (oEc)
      {
        m_sSceneStatus = "Failed to create directory: " + oParentDir.string();
        m_bSceneStatusError = true;
        return false;
      }
    }

    scene::SSceneSerializeOptions oOptions{};
    oOptions.m_pAssetManager = &m_oAssetManager;
    oOptions.m_sSceneName = "DemoScene";
    oOptions.m_bPrettyPrint = true;

    std::string sError;
    if (!scene::CSceneSerializer::SaveToFile(_szPath, m_oRegistry, oOptions, &sError))
    {
      m_sSceneStatus = sError.empty() ? "Failed to save scene." : sError;
      m_bSceneStatusError = true;
      return false;
    }

    m_sSceneStatus = std::string("Saved: ") + _szPath;
    m_bSceneStatusError = false;
    return true;
  }

  bool CCubeOrbitDemo::LoadSceneFromFile(const char *_szPath)
  {
    if (_szPath == nullptr || _szPath[0] == '\0')
    {
      m_sSceneStatus = "Scene path is empty.";
      m_bSceneStatusError = true;
      return false;
    }

    scene::SSceneDeserializeOptions oOptions{};
    oOptions.m_pAssetManager = &m_oAssetManager;
    oOptions.m_bLoadReferencedAssets = true;
    oOptions.m_bFailOnMissingAssets = false;
    oOptions.m_bClearRegistryBeforeLoad = true;
    oOptions.m_bUpdateWorldTransforms = true;
    oOptions.m_bPreserveRuntimeHandles = false;

    scene::SSceneDeserializeResult oResult;
    std::string sError;
    if (!scene::CSceneSerializer::LoadFromFile(_szPath, m_oRegistry, oOptions, &oResult, &sError))
    {
      m_sSceneStatus = sError.empty() ? "Failed to load scene." : sError;
      m_bSceneStatusError = true;
      return false;
    }

    if (!oResult.m_vctCreatedEntities.empty())
      m_oEditorState.SelectEntity(oResult.m_vctCreatedEntities.front());
    else
      m_oEditorState.ClearSelection();

    m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);
    m_sSceneStatus = std::string("Loaded ") + std::to_string(oResult.m_uEntityCount) + " entities";
    m_bSceneStatusError = false;
    return true;
  }

  void CCubeOrbitDemo::Shutdown(IRenderDevice &oDevice)
  {
    m_oRegistry.Clear();
    m_oEditorState.ClearSelection();
    m_oMaterialContext.BindAssetManager(nullptr);
    if (m_oViewport.IsInitialized())
      m_oViewport.Shutdown(oDevice);
    if (m_oDebugLinePass.IsInitialized())
      m_oDebugLinePass.Shutdown(oDevice);
    m_oDebugDraw.Clear();
    m_oPhysicsWorld.Clear();
    m_bPhysicsSandboxInitialized = false;
    m_bViewportInitFailed = false;
    m_oRenderGraph.ReleaseTransientResources(oDevice);
    m_oRenderGraph.Reset();
    if (m_oPipeline)
      oDevice.DestroyPipeline3D(m_oPipeline);
    if (m_oMaterialBuffer)
      oDevice.DestroyBuffer(m_oMaterialBuffer);
    if (m_oInstanceBuffer)
      oDevice.DestroyBuffer(m_oInstanceBuffer);
    if (m_oIndexBuffer)
      oDevice.DestroyBuffer(m_oIndexBuffer);
    if (m_oVertexBuffer)
      oDevice.DestroyBuffer(m_oVertexBuffer);
    if (m_oShader)
      oDevice.DestroyShader(m_oShader);
    if (m_oMaterialSystem.IsInitialized())
      m_oMaterialSystem.Shutdown(oDevice);
    m_oAssetManager.UnloadAll();
    m_oPipeline = {};
    m_oMaterialBuffer = {};
    m_oInstanceBuffer = {};
    m_oIndexBuffer = {};
    m_oVertexBuffer = {};
    m_oShader = {};
    m_uIndexCount = 0;
    m_bInitialized = false;
    m_bUseMaterialPipeline = false;
    m_bViewportCanvasHovered = false;
    m_bViewportDragging = false;
    m_bViewportClickPending = false;
    m_sSceneStatus.clear();
    m_bSceneStatusError = false;
  }

  void CCubeOrbitDemo::RecordCube(IRenderDevice &oDevice, const core::math::Mat4 &m4ViewProj)
  {
    oDevice.BindPipeline3D(m_oPipeline);

    SMaterialCubePushConstants oMatPush{};
    if (m_bUseMaterialPipeline)
    {
      const core::math::Vec3 v3Eye = m_oCamera.GetEyePosition();
      std::memcpy(oMatPush.m_afViewProj, m4ViewProj.Data(), sizeof(oMatPush.m_afViewProj));
      oMatPush.m_afCameraPos[0] = v3Eye.m_fX;
      oMatPush.m_afCameraPos[1] = v3Eye.m_fY;
      oMatPush.m_afCameraPos[2] = v3Eye.m_fZ;
      oMatPush.m_uMaterialIndex = 0u;
      oDevice.SetPushConstants(&oMatPush, sizeof(SMaterialCubePushConstants));
    }
    else
    {
      oDevice.SetPushConstants(m4ViewProj.Data(), sizeof(core::math::Mat4));
    }

    DrawIndexedDesc oDraw{};
    oDraw.vertices = {m_oVertexBuffer, 0, m_oVertexBuffer.size};
    oDraw.indices = {m_oIndexBuffer, 0, m_oIndexBuffer.size};
    oDraw.indexType = IndexType::U32;
    oDraw.indexCount = m_uIndexCount;
    oDraw.instanceCount = 1;
    oDraw.baseVertex = 0;

    const assets::MaterialAsset oFallbackMaterial{};

    m_oRegistry.View<const scene::Transform, const scene::MeshRenderer>().Each(
        [&](ecs::Entity, const scene::Transform &rTransform, const scene::MeshRenderer &rMesh) {
          if (!rMesh.m_bVisible)
            return;

          const RingAllocation oAlloc = oDevice.RingAllocate(m_oInstanceBuffer, sizeof(core::math::Mat4), 16);
          if (!oAlloc)
            return;

          std::memcpy(oAlloc.pData, rTransform.m_m4WorldMatrix.Data(), sizeof(core::math::Mat4));
          oDevice.BindStorageBuffer(0, {oAlloc.buffer, oAlloc.offset, oAlloc.size});

          if (m_bUseMaterialPipeline)
          {
            SGpuMaterialData oGpuMat{};
            assets::MaterialAsset *pMaterial =
                rMesh.m_hMaterial.IsValid() ? m_oAssetManager.Get(rMesh.m_hMaterial) : nullptr;
            if (pMaterial != nullptr)
            {
              if (MaterialNeedsTextureResolution(*pMaterial))
              {
                // Best-effort resolve for newly edited texture paths; falls back to 1x1 defaults on missing files.
                (void)m_oMaterialSystem.ResolveMaterial(oDevice, m_oAssetManager, *pMaterial, oGpuMat, nullptr);
              }
              oGpuMat = m_oMaterialSystem.BuildGpuMaterialData(*pMaterial);
            }
            else
            {
              oGpuMat = m_oMaterialSystem.BuildGpuMaterialData(oFallbackMaterial);
            }

            const RingAllocation oMatAlloc = oDevice.RingAllocate(m_oMaterialBuffer, sizeof(SGpuMaterialData), 16);
            if (!oMatAlloc)
              return;

            std::memcpy(oMatAlloc.pData, &oGpuMat, sizeof(SGpuMaterialData));
            oDevice.BindStorageBuffer(1, {oMatAlloc.buffer, oMatAlloc.offset, oMatAlloc.size});
          }

          oDevice.DrawIndexed(oDraw);
          ++m_uDrawCount;
        });
  }

  bool CCubeOrbitDemo::RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass)
  {
    if (!m_bInitialized)
      return false;

    const auto oRenderStart = std::chrono::steady_clock::now();

    const bool bRunImGui = (pImGuiPass != nullptr && pImGuiPass->IsInitialized());
    bool bImGuiFrameStarted = false;
    if (bRunImGui)
      bImGuiFrameStarted = pImGuiPass->BeginFrame(oDevice, fDeltaSeconds);

    if (bImGuiFrameStarted)
      m_oTransformGizmo.BeginFrame();

    // With ImGui active the scene goes to an offscreen viewport shown in an ImGui window (F2-02).
    bool bUseViewport = false;
    bool bViewportActive = false;
    if (bImGuiFrameStarted)
    {
      if (!m_oViewport.IsInitialized() && !m_bViewportInitFailed)
        m_bViewportInitFailed = !m_oViewport.Initialize(oDevice);
      bUseViewport = m_oViewport.IsInitialized();
    }

    if (bUseViewport)
    {
      const ImGuiWindowFlags iViewportFlags =
          (m_bViewportCanvasHovered || m_bViewportDragging || m_oTransformGizmo.IsUsing() || m_oTransformGizmo.IsOver())
              ? ImGuiWindowFlags_NoMove
              : ImGuiWindowFlags_None;
      m_bViewportCanvasHovered = false;
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
      if (ImGui::Begin("Viewport", nullptr, iViewportFlags))
      {
        m_oTransformGizmo.DrawToolbar(m_oGizmoState, true);

        ImGui::Indent(4.0f);
        const bool bAutoOrbit = m_oCamera.IsAutoOrbitEnabled();
        if (ImGui::Button(bAutoOrbit ? "Pause Rotation" : "Resume Rotation"))
          m_oCamera.SetAutoOrbitEnabled(!bAutoOrbit);

        ImGui::SameLine();
        ImGui::SetNextItemWidth(200.0f);
        ImGui::InputText("##ScenePath", m_acScenePath, sizeof(m_acScenePath));
        ImGui::SameLine();
        if (ImGui::Button("Save Scene"))
          (void)SaveSceneToFile(m_acScenePath);
        ImGui::SameLine();
        if (ImGui::Button("Load Scene"))
          (void)LoadSceneFromFile(m_acScenePath);
        if (!m_sSceneStatus.empty())
        {
          ImGui::SameLine();
          if (m_bSceneStatusError)
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%s", m_sSceneStatus.c_str());
          else
            ImGui::TextColored(ImVec4(0.5f, 0.9f, 0.5f, 1.0f), "%s", m_sSceneStatus.c_str());
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Physics Debug", &m_bPhysicsDebugEnabled))
        {
          if (m_bPhysicsDebugEnabled && !m_bPhysicsSandboxInitialized)
            InitializePhysicsSandbox();
        }
        ImGui::Unindent(4.0f);

        const ImVec2 v2Avail = ImGui::GetContentRegionAvail();
        const ImGuiIO &rViewportIo = ImGui::GetIO();
        const float fFbScaleX =
            (rViewportIo.DisplayFramebufferScale.x > 0.0f) ? rViewportIo.DisplayFramebufferScale.x : 1.0f;
        const float fFbScaleY =
            (rViewportIo.DisplayFramebufferScale.y > 0.0f) ? rViewportIo.DisplayFramebufferScale.y : 1.0f;
        m_oViewport.RequestResize(
            static_cast<int>(std::lround(v2Avail.x * fFbScaleX)),
            static_cast<int>(std::lround(v2Avail.y * fFbScaleY)));
        const UiTextureId uTexture = m_oViewport.GetUiTextureId(oDevice);
        if (v2Avail.x >= 1.0f && v2Avail.y >= 1.0f)
        {
          const ImVec2 v2Cursor = ImGui::GetCursorScreenPos();
          if (uTexture != kInvalidUiTextureId)
          {
            ImGui::GetWindowDrawList()->AddImage(
                static_cast<ImTextureID>(uTexture),
                v2Cursor,
                ImVec2(v2Cursor.x + v2Avail.x, v2Cursor.y + v2Avail.y));
          }
          ImGui::Dummy(v2Avail);

          // Update smoothed FPS and CPU/GPU frame time metrics for the viewport overlay.
          const float fAlpha = std::clamp(1.0f - std::exp(-std::max(fDeltaSeconds, 0.0f) * 8.0f), 0.02f, 1.0f);
          const float fInstantFps = (fDeltaSeconds > 1e-5f) ? (1.0f / fDeltaSeconds) : 0.0f;
          const float fBackendCpuMs = oDevice.GetCpuFrameTimeMs();
          const float fRawCpuMs = (fBackendCpuMs > 0.0f) ? fBackendCpuMs : m_fLastRenderCpuMs;
          const float fRawGpuMs = oDevice.GetGpuFrameTimeMs();
          m_fSmoothedFps = (m_fSmoothedFps <= 0.0f) ? fInstantFps : (m_fSmoothedFps + fAlpha * (fInstantFps - m_fSmoothedFps));
          m_fSmoothedCpuMs = (m_fSmoothedCpuMs <= 0.0f) ? fRawCpuMs : (m_fSmoothedCpuMs + fAlpha * (fRawCpuMs - m_fSmoothedCpuMs));
          if (fRawGpuMs > 0.0f)
            m_fSmoothedGpuMs = (m_fSmoothedGpuMs <= 0.0f) ? fRawGpuMs : (m_fSmoothedGpuMs + fAlpha * (fRawGpuMs - m_fSmoothedGpuMs));

          if (v2Avail.x >= 140.0f && v2Avail.y >= 70.0f)
          {
            char acStats[128];
            if (m_fSmoothedGpuMs > 0.0f)
            {
              std::snprintf(acStats, sizeof(acStats), "FPS: %.1f\nCPU: %.2f ms\nGPU: %.2f ms",
                            m_fSmoothedFps, m_fSmoothedCpuMs, m_fSmoothedGpuMs);
            }
            else
            {
              std::snprintf(acStats, sizeof(acStats), "FPS: %.1f\nCPU: %.2f ms\nGPU: N/A",
                            m_fSmoothedFps, m_fSmoothedCpuMs);
            }

            const ImVec2 v2TextSize = ImGui::CalcTextSize(acStats);
            const ImVec2 v2Pad(8.0f, 6.0f);
            const ImVec2 v2BoxMin(v2Cursor.x + 10.0f, v2Cursor.y + 10.0f);
            const ImVec2 v2BoxMax(v2BoxMin.x + v2TextSize.x + v2Pad.x * 2.0f, v2BoxMin.y + v2TextSize.y + v2Pad.y * 2.0f);
            ImDrawList *pDrawList = ImGui::GetWindowDrawList();
            pDrawList->AddRectFilled(v2BoxMin, v2BoxMax, IM_COL32(16, 20, 26, 190), 4.0f);
            pDrawList->AddRect(v2BoxMin, v2BoxMax, IM_COL32(80, 96, 118, 200), 4.0f);
            pDrawList->AddText(ImVec2(v2BoxMin.x + v2Pad.x, v2BoxMin.y + v2Pad.y), IM_COL32(230, 238, 248, 255), acStats);
          }

          const float fViewportAspect = v2Avail.x / v2Avail.y;
          const core::math::Mat4 m4View = m_oCamera.GetViewMatrix();
          const core::math::Mat4 m4GizmoProj = editor::BuildGizmoProjectionMatrix(
              m_oCamera.GetFovYRadians(),
              fViewportAspect,
              m_oCamera.GetNear(),
              m_oCamera.GetFar());
          const editor::SGizmoViewportRect oGizmoRect{v2Cursor.x, v2Cursor.y, v2Avail.x, v2Avail.y};
          (void)m_oTransformGizmo.ManipulateSelectedEntity(
              m_oRegistry,
              m_oEditorState,
              m_oGizmoState,
              m4View,
              m4GizmoProj,
              oGizmoRect);

          const bool bCanvasHovered =
              ImGui::IsWindowHovered(ImGuiHoveredFlags_None) &&
              ImGui::IsMouseHoveringRect(v2Cursor, ImVec2(v2Cursor.x + v2Avail.x, v2Cursor.y + v2Avail.y));
          m_bViewportCanvasHovered = bCanvasHovered;

          const bool bGizmoBlocksCamera = m_oTransformGizmo.IsUsing() || m_oTransformGizmo.IsOver();
          if (bGizmoBlocksCamera)
          {
            m_bViewportDragging = false;
            m_bViewportClickPending = false;
          }
          else
          {
            if (bCanvasHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
              const ImVec2 v2MousePos = ImGui::GetMousePos();
              m_bViewportDragging = true;
              m_bViewportClickPending = true;
              m_fViewportClickStartX = v2MousePos.x;
              m_fViewportClickStartY = v2MousePos.y;
            }

            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
            {
              if (m_bViewportClickPending && bCanvasHovered)
              {
                const ImVec2 v2MousePos = ImGui::GetMousePos();
                const float fDx = v2MousePos.x - m_fViewportClickStartX;
                const float fDy = v2MousePos.y - m_fViewportClickStartY;
                constexpr float kMaxClickDragPixels = 4.0f;
                if ((fDx * fDx + fDy * fDy) <= (kMaxClickDragPixels * kMaxClickDragPixels))
                {
                  const core::math::Mat4 m4Proj = m_oCamera.GetProjectionMatrix(fViewportAspect);
                  editor::SRay oPickRay{};
                  if (editor::BuildViewportRay(
                          v2MousePos.x,
                          v2MousePos.y,
                          oGizmoRect,
                          m4View,
                          m4Proj,
                          oPickRay))
                  {
                    const editor::SRaycastHit oHit =
                        editor::PickEntityByRay(m_oRegistry, oPickRay, &m_oAssetManager);
                    if (oHit.m_bHit)
                      m_oEditorState.SelectEntity(oHit.m_hEntity);
                    else
                      m_oEditorState.ClearSelection();
                  }
                }
              }
              m_bViewportDragging = false;
              m_bViewportClickPending = false;
            }
            else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
              m_bViewportDragging = false;
              m_bViewportClickPending = false;
            }
          }

          bViewportActive = m_bViewportDragging && !bGizmoBlocksCamera;
        }
        else
        {
          m_bViewportDragging = false;
          m_bViewportClickPending = false;
        }
      }
      else
      {
        m_bViewportDragging = false;
        m_bViewportClickPending = false;
      }
      ImGui::End();
      ImGui::PopStyleVar();
    }

    if (bImGuiFrameStarted)
    {
      m_oHierarchyPanel.Draw(m_oRegistry, m_oEditorState);
      m_oInspectorPanel.Draw(m_oRegistry, m_oEditorState, "Inspector", &m_oMaterialContext);
      m_oMaterialEditorPanel.Draw(m_oMaterialContext, &m_oRegistry, &m_oEditorState);
      m_oMetricsPanel.Draw("Metrics");

      if (m_bPhysicsDebugEnabled && ImGui::Begin("Physics Debug (F4-05b)"))
      {
        ImGui::Checkbox("Auto Patrol (Floor & Ramps)", &m_bPhysicsAutoPatrol);
        ImGui::Checkbox("Draw BVH AABBs", &m_oPhysicsDebugOptions.m_bDrawBroadphaseAABBs);
        ImGui::Checkbox("Draw Colliders", &m_oPhysicsDebugOptions.m_bDrawColliders);
        ImGui::Checkbox("Draw Vectors & Raycast", &m_bDebugDrawVectors);
        ImGui::Checkbox("Draw Reference Grid", &m_bDebugDrawGrid);
        bool bDepthTest = m_oDebugLinePass.IsDepthTestEnabled();
        if (ImGui::Checkbox("Depth Test (Reverse-Z)", &bDepthTest))
          m_oDebugLinePass.SetDepthTestEnabled(bDepthTest);
        if (ImGui::Button("Reset Capsule"))
          InitializePhysicsSandbox();

        const core::math::Vec3 &v3Pos = m_oCapsuleController.GetBasePosition();
        const core::math::Vec3 &v3Normal = m_oCapsuleController.GetGroundNormal();
        ImGui::Separator();
        ImGui::Text("Capsule Base: (%.2f, %.2f, %.2f)", v3Pos.m_fX, v3Pos.m_fY, v3Pos.m_fZ);
        ImGui::Text("Grounded: %s", m_oCapsuleController.IsGrounded() ? "Yes" : "No");
        ImGui::Text("Ground Normal: (%.2f, %.2f, %.2f)", v3Normal.m_fX, v3Normal.m_fY, v3Normal.m_fZ);
        ImGui::Text("Debug Segments: %u", m_oDebugDraw.GetSegmentCount());
        ImGui::TextDisabled("Controls: WASD move, Space jump");
      }
      if (m_bPhysicsDebugEnabled)
        ImGui::End();
    }

    m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);

    const bool bAllowMouseInput =
        m_oCamera.IsAutoOrbitEnabled() &&
        !m_oTransformGizmo.IsUsing() &&
        (bUseViewport ? bViewportActive : (!bImGuiFrameStarted || !pImGuiPass->WantCaptureMouse()));
    const bool bAllowKeyboardInput = !bImGuiFrameStarted || !pImGuiPass->WantCaptureKeyboard();
    m_oCamera.Update(fDeltaSeconds, oDevice, bAllowMouseInput, bAllowKeyboardInput);

    const bool bRunDebugLinesPass = m_bPhysicsDebugEnabled && m_oDebugLinePass.IsInitialized();
    if (bRunDebugLinesPass)
    {
      StepPhysicsSandbox(oDevice, fDeltaSeconds, bAllowKeyboardInput);
      BuildPhysicsDebugLines();
    }

    m_oRenderGraph.Reset();
    const RGResourceHandle hBackbuffer =
        m_oRenderGraph.ImportBackbuffer("Backbuffer", EResourceState::Present, EResourceState::Present);
    RGResourceHandle hViewportColor{};

    if (bUseViewport)
    {
      // Applies a pending resize BEFORE the graph is built; the old target is retired by the backend.
      m_oViewport.BeginFrame(oDevice);
      RGResourceHandle hViewportDepth{};
      const EStoreOp eDepthStore = bRunDebugLinesPass ? EStoreOp::Store : EStoreOp::DontCare;
      hViewportColor = m_oViewport.AddToRenderGraph(
          m_oRenderGraph,
          [this](IRenderDevice &oDev, const CRGPassContext &, const CViewport::SPassInfo &oInfo) {
            RecordCube(oDev, m_oCamera.GetViewProjectionMatrix(oInfo.m_fAspect));
          },
          "OffscreenViewport",
          eDepthStore,
          &hViewportDepth);

      if (bRunDebugLinesPass && hViewportColor)
      {
        m_oDebugLinePass.SetViewProjection(m_oCamera.GetViewProjectionMatrix(m_oViewport.GetAspect()));
        m_oDebugLinePass.AddToRenderGraph(m_oRenderGraph, hViewportColor, hViewportDepth, m_oDebugDraw,
                                          "DebugLinesPass", EStoreOp::DontCare);
      }
    }
    else
    {
      const int iWidth = oDevice.GetScreenWidth();
      const int iHeight = oDevice.GetScreenHeight();
      const float fAspect =
          (iWidth > 0 && iHeight > 0) ? (static_cast<float>(iWidth) / static_cast<float>(iHeight)) : 1.0f;
      const core::math::Mat4 m4ViewProj = m_oCamera.GetViewProjectionMatrix(fAspect);
      const RGResourceHandle hDepth =
          m_oRenderGraph.ImportDepthTexture("MainDepth", {}, EResourceState::Undefined, EResourceState::Undefined);
      const EStoreOp eDepthStore = bRunDebugLinesPass ? EStoreOp::Store : EStoreOp::DontCare;

      m_oRenderGraph.AddPass(
          "Main3DCubePass",
          [hBackbuffer, hDepth, eDepthStore](CRGPassBuilder &oBuilder) {
            oBuilder.WriteColor(hBackbuffer, ELoadOp::Clear, Color{24, 28, 38, 255}, EStoreOp::Store);
            oBuilder.WriteDepth(hDepth, ELoadOp::Clear, kReverseZClearDepth, eDepthStore);
          },
          [this, m4ViewProj](IRenderDevice &oDev, const CRGPassContext &) { RecordCube(oDev, m4ViewProj); });

      if (bRunDebugLinesPass)
      {
        m_oDebugLinePass.SetViewProjection(m4ViewProj);
        m_oDebugLinePass.AddToRenderGraph(m_oRenderGraph, hBackbuffer, hDepth, m_oDebugDraw, "DebugLinesPass",
                                          EStoreOp::DontCare);
      }
    }

    if (bImGuiFrameStarted)
      pImGuiPass->AddToRenderGraph(m_oRenderGraph, hBackbuffer, "ImGuiPass", hViewportColor);

    if (!m_oRenderGraph.Compile())
    {
      if (bImGuiFrameStarted)
        pImGuiPass->EndFrameIfUnused();
      return false;
    }

    const bool bExecuted = m_oRenderGraph.Execute(oDevice);
    if (!bExecuted && bImGuiFrameStarted)
      pImGuiPass->EndFrameIfUnused();
    m_fLastRenderCpuMs =
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - oRenderStart).count();

    if (bExecuted)
    {
      editor::SMetricsCollectorSources oSources{};
      oSources.m_pRenderGraph = &m_oRenderGraph;
      oSources.m_pDevice = &oDevice;
      oSources.m_uExtraDrawCalls = m_uDrawCount;
      oSources.m_uExtraTriangles = static_cast<std::uint64_t>(m_uIndexCount / 3u) * m_uDrawCount;
      oSources.m_fDeltaSeconds = fDeltaSeconds;
      m_oMetricsPanel.CollectAndRecord(oSources);
    }
    return bExecuted;
  }
#endif // ENGINEV4_ENABLE_IMGUI
} // namespace render
