#include "render/CubeOrbitDemo.h"

#include "render/ImGuiPass.h"
#include "scene/SceneComponents.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace render
{
  namespace
  {
    constexpr float kMaxPitchRadians = 1.45f;
    constexpr float kMinDistance = 1.2f;
    constexpr float kMaxDistance = 25.0f;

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
  } // namespace

  // ---- COrbitCamera ---------------------------------------------------------------------------

  void COrbitCamera::Update(float fDeltaSeconds,
                            const IRenderDevice &oDevice,
                            bool bAllowMouseInput,
                            bool bAllowKeyboardInput)
  {
    const float fClampedDt = std::max(0.0f, std::min(fDeltaSeconds, 0.1f));
    bool bManualOrbit = false;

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

    if (!bManualOrbit)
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

  bool CCubeOrbitDemo::Initialize(IRenderDevice &oDevice, Backend eBackend)
  {
    Shutdown(oDevice);

    if (eBackend == Backend::Metal)
      m_oShader = oDevice.LoadShader("assets/shaders/mesh.metal", "assets/shaders/mesh.metal");
    else
      m_oShader = oDevice.LoadShader("shaders/mesh.vert.spv", "shaders/mesh.frag.spv");

    if (!m_oShader)
      return false;

    BufferDesc oVbDesc{};
    oVbDesc.size = sizeof(kCubeVertices);
    oVbDesc.usage = BufferUsage::Vertex;
    oVbDesc.ring = false;
    oVbDesc.initialData = kCubeVertices;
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

    PipelineDesc3D oPipeDesc{};
    oPipeDesc.shader = m_oShader;
    oPipeDesc.vertexStride = sizeof(SVertex);
    oPipeDesc.attributeCount = 2;
    oPipeDesc.attributes[0] = {0, VertexFormat::Float3, 0};
    oPipeDesc.attributes[1] = {1, VertexFormat::Float3, static_cast<std::uint32_t>(sizeof(float) * 3)};
    oPipeDesc.depth = {DepthFormat::D32Float, true, true, CompareOp::GreaterOrEqual};
    oPipeDesc.raster = {CullMode::Back, false, BlendMode::Opaque};
    m_oPipeline = oDevice.CreatePipeline3D(oPipeDesc);

    if (!m_oVertexBuffer || !m_oIndexBuffer || !m_oInstanceBuffer || !m_oPipeline)
    {
      Shutdown(oDevice);
      return false;
    }

    InitializeDemoScene();

    m_uDrawCount = 0;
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

    const ecs::Entity hRootCube = editor::CreateSceneEntity(m_oRegistry, "Root Cube");
    if (hRootCube.IsValid())
    {
      scene::MeshRenderer oRootMesh{};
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

  void CCubeOrbitDemo::Shutdown(IRenderDevice &oDevice)
  {
    m_oRegistry.Clear();
    m_oEditorState.ClearSelection();
    if (m_oViewport.IsInitialized())
      m_oViewport.Shutdown(oDevice);
    m_bViewportInitFailed = false;
    m_oRenderGraph.ReleaseTransientResources(oDevice);
    m_oRenderGraph.Reset();
    if (m_oPipeline)
      oDevice.DestroyPipeline3D(m_oPipeline);
    if (m_oInstanceBuffer)
      oDevice.DestroyBuffer(m_oInstanceBuffer);
    if (m_oIndexBuffer)
      oDevice.DestroyBuffer(m_oIndexBuffer);
    if (m_oVertexBuffer)
      oDevice.DestroyBuffer(m_oVertexBuffer);
    if (m_oShader)
      oDevice.DestroyShader(m_oShader);
    m_oPipeline = {};
    m_oInstanceBuffer = {};
    m_oIndexBuffer = {};
    m_oVertexBuffer = {};
    m_oShader = {};
    m_uIndexCount = 0;
    m_bInitialized = false;
  }

  void CCubeOrbitDemo::RecordCube(IRenderDevice &oDevice, const core::math::Mat4 &m4ViewProj)
  {
    oDevice.BindPipeline3D(m_oPipeline);
    oDevice.SetPushConstants(m4ViewProj.Data(), sizeof(core::math::Mat4));

    DrawIndexedDesc oDraw{};
    oDraw.vertices = {m_oVertexBuffer, 0, m_oVertexBuffer.size};
    oDraw.indices = {m_oIndexBuffer, 0, m_oIndexBuffer.size};
    oDraw.indexType = IndexType::U32;
    oDraw.indexCount = m_uIndexCount;
    oDraw.instanceCount = 1;
    oDraw.baseVertex = 0;

    m_oRegistry.View<const scene::Transform, const scene::MeshRenderer>().Each(
        [&](ecs::Entity, const scene::Transform &rTransform, const scene::MeshRenderer &rMesh) {
          if (!rMesh.m_bVisible)
            return;

          const RingAllocation oAlloc = oDevice.RingAllocate(m_oInstanceBuffer, sizeof(core::math::Mat4), 16);
          if (!oAlloc)
            return;

          std::memcpy(oAlloc.pData, rTransform.m_m4WorldMatrix.Data(), sizeof(core::math::Mat4));
          oDevice.BindStorageBuffer(0, {oAlloc.buffer, oAlloc.offset, oAlloc.size});
          oDevice.DrawIndexed(oDraw);
          ++m_uDrawCount;
        });
  }

  bool CCubeOrbitDemo::RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass)
  {
    if (!m_bInitialized)
      return false;

    const bool bRunImGui = (pImGuiPass != nullptr && pImGuiPass->IsInitialized());
    bool bImGuiFrameStarted = false;
    if (bRunImGui)
      bImGuiFrameStarted = pImGuiPass->BeginFrame(oDevice, fDeltaSeconds);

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
      ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
      if (ImGui::Begin("Viewport"))
      {
        const ImVec2 v2Avail = ImGui::GetContentRegionAvail();
        m_oViewport.RequestResize(static_cast<int>(v2Avail.x), static_cast<int>(v2Avail.y));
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
          ImGui::InvisibleButton("##ViewportCanvas", v2Avail, ImGuiButtonFlags_MouseButtonLeft);
          bViewportActive = ImGui::IsItemActive();
        }
      }
      ImGui::End();
      ImGui::PopStyleVar();
    }

    if (bImGuiFrameStarted)
    {
      m_oHierarchyPanel.Draw(m_oRegistry, m_oEditorState);
      m_oInspectorPanel.Draw(m_oRegistry, m_oEditorState);
    }

    m_oTransformHierarchy.UpdateWorldTransforms(m_oRegistry);

    const bool bAllowMouseInput =
        bUseViewport ? bViewportActive : (!bImGuiFrameStarted || !pImGuiPass->WantCaptureMouse());
    const bool bAllowKeyboardInput = !bImGuiFrameStarted || !pImGuiPass->WantCaptureKeyboard();
    m_oCamera.Update(fDeltaSeconds, oDevice, bAllowMouseInput, bAllowKeyboardInput);

    m_oRenderGraph.Reset();
    const RGResourceHandle hBackbuffer =
        m_oRenderGraph.ImportBackbuffer("Backbuffer", EResourceState::Present, EResourceState::Present);
    RGResourceHandle hViewportColor{};

    if (bUseViewport)
    {
      // Applies a pending resize BEFORE the graph is built; the old target is retired by the backend.
      m_oViewport.BeginFrame(oDevice);
      hViewportColor = m_oViewport.AddToRenderGraph(
          m_oRenderGraph, [this](IRenderDevice &oDev, const CRGPassContext &, const CViewport::SPassInfo &oInfo) {
            RecordCube(oDev, m_oCamera.GetViewProjectionMatrix(oInfo.m_fAspect));
          });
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

      m_oRenderGraph.AddPass(
          "Main3DCubePass",
          [hBackbuffer, hDepth](CRGPassBuilder &oBuilder) {
            oBuilder.WriteColor(hBackbuffer, ELoadOp::Clear, Color{24, 28, 38, 255}, EStoreOp::Store);
            oBuilder.WriteDepth(hDepth, ELoadOp::Clear, kReverseZClearDepth, EStoreOp::DontCare);
          },
          [this, m4ViewProj](IRenderDevice &oDev, const CRGPassContext &) { RecordCube(oDev, m4ViewProj); });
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
    return bExecuted;
  }
} // namespace render
