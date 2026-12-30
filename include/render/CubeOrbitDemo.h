#pragma once

#include "assets/AssetManager.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "ecs/Registry.h"
#include "editor/EditorContext.h"
#include "editor/HierarchyPanel.h"
#include "editor/InspectorPanel.h"
#include "editor/MaterialEditorContext.h"
#include "editor/MaterialEditorPanel.h"
#include "editor/MetricsPanel.h"
#include "editor/TransformGizmo.h"
#include "physics/CapsuleController.h"
#include "physics/PhysicsWorld.h"
#include "render/DebugDraw.h"
#include "render/DebugLinePass.h"
#include "render/MaterialBindlessSystem.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/Viewport.h"
#include "scene/Transform.h"

#include <cstdint>
#include <string>

namespace render
{
  class CImGuiPass;

  // Orbital camera in Right-Handed Y-Up coordinates with Reverse-Z perspective projection.
  class COrbitCamera
  {
  public:
    void Update(float fDeltaSeconds,
                const IRenderDevice &oDevice,
                bool bAllowMouseInput = true,
                bool bAllowKeyboardInput = true);
    void Orbit(float fDeltaYaw, float fDeltaPitch) noexcept;
    void SetAngles(float fYawRadians, float fPitchRadians) noexcept;
    void SetDistance(float fDistance) noexcept;
    void SetTarget(const core::math::Vec3 &v3Target) noexcept;
    void SetAutoOrbitEnabled(bool bEnabled) noexcept
    {
      m_bAutoOrbitEnabled = bEnabled;
    }
    bool IsAutoOrbitEnabled() const noexcept
    {
      return m_bAutoOrbitEnabled;
    }

    core::math::Vec3 GetEyePosition() const noexcept;
    core::math::Mat4 GetViewMatrix() const noexcept;
    core::math::Mat4 GetProjectionMatrix(float fAspectRatio) const noexcept;
    core::math::Mat4 GetViewProjectionMatrix(float fAspectRatio) const noexcept;

    float GetYaw() const noexcept
    {
      return m_fYaw;
    }
    float GetPitch() const noexcept
    {
      return m_fPitch;
    }
    float GetDistance() const noexcept
    {
      return m_fDistance;
    }
    float GetFovYRadians() const noexcept
    {
      return m_fFovYRadians;
    }
    float GetNear() const noexcept
    {
      return m_fNear;
    }
    float GetFar() const noexcept
    {
      return m_fFar;
    }

  private:
    core::math::Vec3 m_v3Target{0.0f, 0.0f, 0.0f};
    float m_fDistance = 3.5f;
    float m_fYaw = 0.65f;
    float m_fPitch = 0.45f;
    float m_fFovYRadians = 1.04719755f; // 60 degrees
    float m_fNear = 0.1f;
    float m_fFar = 100.0f;
    float m_fAutoOrbitSpeed = 0.65f;
    bool m_bAutoOrbitEnabled = true;
    bool m_bDragging = false;
    Vec2 m_v2LastMouse{};
    bool m_bTouchDragging = false;
    std::int64_t m_iActiveTouchId = -1;
    Vec2 m_v2LastTouch{};
    bool m_bPinching = false;
    float m_fLastPinchDistance = 0.0f;
  };

  // Minimal 3D cube + orbital camera demo executed through CRenderGraph (F0-05 DoD).
  class CCubeOrbitDemo
  {
  public:
    struct SVertex
    {
      float m_afPosition[3];
      float m_afNormal[3];
    };

    bool Initialize(IRenderDevice &oDevice, Backend eBackend);
    void Shutdown(IRenderDevice &oDevice);

    // Builds, compiles, and executes the RenderGraph for one frame (must be called inside BeginFrame/EndFrame).
    // When pImGuiPass is non-null and initialized, the 3D scene is rendered into an offscreen CViewport (F2-02)
    // shown inside an ImGui "Viewport" window, and ImGui is appended as the final backbuffer pass.
    bool RenderFrame(IRenderDevice &oDevice, float fDeltaSeconds, CImGuiPass *pImGuiPass = nullptr);

    COrbitCamera &GetCamera() noexcept
    {
      return m_oCamera;
    }
    const COrbitCamera &GetCamera() const noexcept
    {
      return m_oCamera;
    }
    const CRenderGraph &GetRenderGraph() const noexcept
    {
      return m_oRenderGraph;
    }
    std::uint32_t GetDrawCount() const noexcept
    {
      return m_uDrawCount;
    }

    const CViewport &GetViewport() const noexcept
    {
      return m_oViewport;
    }

    ecs::CRegistry &GetRegistry() noexcept
    {
      return m_oRegistry;
    }
    const ecs::CRegistry &GetRegistry() const noexcept
    {
      return m_oRegistry;
    }
    editor::CEditorState &GetEditorState() noexcept
    {
      return m_oEditorState;
    }
    const editor::CEditorState &GetEditorState() const noexcept
    {
      return m_oEditorState;
    }

    assets::CAssetManager &GetAssetManager() noexcept
    {
      return m_oAssetManager;
    }
    const assets::CAssetManager &GetAssetManager() const noexcept
    {
      return m_oAssetManager;
    }
    editor::CMaterialEditorContext &GetMaterialContext() noexcept
    {
      return m_oMaterialContext;
    }
    const editor::CMaterialEditorContext &GetMaterialContext() const noexcept
    {
      return m_oMaterialContext;
    }
    editor::CTransformGizmoState &GetGizmoState() noexcept
    {
      return m_oGizmoState;
    }
    const editor::CTransformGizmoState &GetGizmoState() const noexcept
    {
      return m_oGizmoState;
    }
    const editor::CTransformGizmo &GetTransformGizmo() const noexcept
    {
      return m_oTransformGizmo;
    }
    const editor::CMetricsPanel &GetMetricsPanel() const noexcept
    {
      return m_oMetricsPanel;
    }
    bool UsesMaterialPipeline() const noexcept
    {
      return m_bUseMaterialPipeline;
    }

    // F4-05b: Physics debug lines pass + capsule walking on floor & ramps inside the editor.
    void SetPhysicsDebugEnabled(bool bEnabled) noexcept;
    [[nodiscard]] bool IsPhysicsDebugEnabled() const noexcept
    {
      return m_bPhysicsDebugEnabled;
    }
    void SetPhysicsAutoPatrol(bool bEnabled) noexcept
    {
      m_bPhysicsAutoPatrol = bEnabled;
    }
    [[nodiscard]] const CDebugDraw &GetDebugDraw() const noexcept
    {
      return m_oDebugDraw;
    }
    [[nodiscard]] const CDebugLinePass &GetDebugLinePass() const noexcept
    {
      return m_oDebugLinePass;
    }
    [[nodiscard]] const physics::CPhysicsWorld &GetPhysicsWorld() const noexcept
    {
      return m_oPhysicsWorld;
    }
    [[nodiscard]] const physics::CCapsuleCharacterController &GetCapsuleController() const noexcept
    {
      return m_oCapsuleController;
    }

  private:
    void InitializeDemoScene();
    void InitializePhysicsSandbox();
    void StepPhysicsSandbox(IRenderDevice &oDevice, float fDeltaSeconds, bool bAllowKeyboardInput);
    void BuildPhysicsDebugLines();
    bool SaveSceneToFile(const char *_szPath);
    bool LoadSceneFromFile(const char *_szPath);
    void RecordCube(IRenderDevice &oDevice, const core::math::Mat4 &m4ViewProj);

    CRenderGraph m_oRenderGraph;
    CViewport m_oViewport;
    COrbitCamera m_oCamera;
    CDebugDraw m_oDebugDraw;
    CDebugLinePass m_oDebugLinePass;
    physics::CPhysicsWorld m_oPhysicsWorld;
    physics::CCapsuleCharacterController m_oCapsuleController;
    SPhysicsDebugDrawOptions m_oPhysicsDebugOptions{};
    ecs::CRegistry m_oRegistry;
    scene::CTransformHierarchy m_oTransformHierarchy;
    assets::CAssetManager m_oAssetManager;
    CMaterialBindlessSystem m_oMaterialSystem;
    editor::CEditorState m_oEditorState;
    editor::CMaterialEditorContext m_oMaterialContext;
    editor::CHierarchyPanel m_oHierarchyPanel;
    editor::CInspectorPanel m_oInspectorPanel;
    editor::CMaterialEditorPanel m_oMaterialEditorPanel;
    editor::CMetricsPanel m_oMetricsPanel;
    editor::CTransformGizmoState m_oGizmoState;
    editor::CTransformGizmo m_oTransformGizmo;
    Shader m_oShader{};
    Pipeline3D m_oPipeline{};
    Buffer m_oVertexBuffer{};
    Buffer m_oIndexBuffer{};
    Buffer m_oInstanceBuffer{};
    Buffer m_oMaterialBuffer{};
    std::uint32_t m_uIndexCount = 0;
    std::uint32_t m_uDrawCount = 0;
    bool m_bInitialized = false;
    bool m_bViewportInitFailed = false;
    bool m_bUseMaterialPipeline = false;
    bool m_bViewportCanvasHovered = false;
    bool m_bViewportDragging = false;
    bool m_bViewportClickPending = false;
    float m_fViewportClickStartX = 0.0f;
    float m_fViewportClickStartY = 0.0f;
    float m_fSmoothedFps = 0.0f;
    float m_fSmoothedCpuMs = 0.0f;
    float m_fSmoothedGpuMs = 0.0f;
    float m_fLastRenderCpuMs = 0.0f;
    char m_acScenePath[256] = "assets/scenes/demo.scene";
    std::string m_sSceneStatus;
    bool m_bSceneStatusError = false;
    bool m_bPhysicsDebugEnabled = false;
    bool m_bPhysicsSandboxInitialized = false;
    bool m_bPhysicsAutoPatrol = true;
    bool m_bDebugDrawGrid = true;
    bool m_bDebugDrawVectors = true;
    float m_fPatrolDirection = 1.0f;
    core::math::Vec3 m_v3CapsuleFacing = core::math::Vec3::UnitX();
  };
} // namespace render
