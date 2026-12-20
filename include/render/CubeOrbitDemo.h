#pragma once

#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstdint>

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

  private:
    core::math::Vec3 m_v3Target{0.0f, 0.0f, 0.0f};
    float m_fDistance = 3.5f;
    float m_fYaw = 0.65f;
    float m_fPitch = 0.45f;
    float m_fFovYRadians = 1.04719755f; // 60 degrees
    float m_fNear = 0.1f;
    float m_fFar = 100.0f;
    float m_fAutoOrbitSpeed = 0.65f;
    bool m_bDragging = false;
    Vec2 m_v2LastMouse{};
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
    // When pImGuiPass is non-null and initialized, appends it as the final RenderGraph pass over the 3D scene.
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

  private:
    CRenderGraph m_oRenderGraph;
    COrbitCamera m_oCamera;
    Shader m_oShader{};
    Pipeline3D m_oPipeline{};
    Buffer m_oVertexBuffer{};
    Buffer m_oIndexBuffer{};
    Buffer m_oInstanceBuffer{};
    std::uint32_t m_uIndexCount = 0;
    std::uint32_t m_uDrawCount = 0;
    bool m_bInitialized = false;
  };
} // namespace render
