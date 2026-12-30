#pragma once

#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "render/PbrTypes.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace render
{
  inline constexpr std::uint32_t kShadowInstanceStorageSlot = 0u;
  inline constexpr std::uint32_t kShadowSkinningStorageSlot = kPbrSkinningStorageSlot; // slot 4 (F5-02)
  inline constexpr std::uint32_t kShadowMaxDrawsPerFrame = 512u;
  inline constexpr int kShadowDefaultResolution = 2048;
  inline constexpr int kShadowMinResolution = 64;
  inline constexpr int kShadowMaxResolution = 8192;

  // Per-draw push constants for the directional depth-only shadow pass (80 bytes <= 128-byte RHI limit).
  // GLSL: layout(push_constant) uniform ShadowPush
  // MSL : constant ShadowPush &oPush [[buffer(8)]]
  // Per-caster world matrices are bound via ring SSBO at kShadowInstanceStorageSlot (slot 0);
  // skinning bone palettes are bound via ring SSBO at kShadowSkinningStorageSlot (slot 4).
  struct alignas(16) SShadowPushConstants
  {
    float m_afLightViewProj[16] = {};
    std::uint32_t m_uSkinningOffset = 0u;     // Base mat4 index in slot 4 skinning palette SSBO (F5-02).
    std::uint32_t m_uSkinningJointCount = 0u; // Valid joint count for defensive shader-side clamping (F5-02).
    std::uint32_t m_auPad[2] = {0u, 0u};
  };

  static_assert(sizeof(SShadowPushConstants) == 80u, "SShadowPushConstants must be 80 bytes (<= 128).");
  static_assert(alignof(SShadowPushConstants) == 16u, "SShadowPushConstants must be 16-byte aligned.");
  static_assert(offsetof(SShadowPushConstants, m_afLightViewProj) == 0u);
  static_assert(offsetof(SShadowPushConstants, m_uSkinningOffset) == 64u);
  static_assert(offsetof(SShadowPushConstants, m_uSkinningJointCount) == 68u);
  static_assert(offsetof(SShadowPushConstants, m_auPad) == 72u);

  // Orthographic directional shadow frustum parameters in Right-Handed, Y-Up world space.
  // v3DirectionToLight (passed to ComputeDirectionalLightViewProj) points FROM the surface TOWARD the
  // directional light source (matching SGpuDirectionalLight::m_afDirectionIntensity.xyz), so light rays
  // propagate along -v3DirectionToLight.
  struct SDirectionalShadowFrustumDesc
  {
    core::math::Vec3 m_v3FocusCenter = core::math::Vec3::Zero();
    float m_fHalfExtentX = 12.0f;       // Half-width of orthographic box in meters (> 0).
    float m_fHalfExtentY = 12.0f;       // Half-height of orthographic box in meters (> 0).
    float m_fBackDistance = 25.0f;      // Eye distance from focus center toward light source (> m_fNearPlane).
    float m_fForwardDistance = 25.0f;   // Distance past focus center along light ray (> 0).
    float m_fNearPlane = 0.5f;          // Near plane offset from light eye (> 0); maps to Reverse-Z depth 1.0f.
    std::uint32_t m_uShadowMapResolution = static_cast<std::uint32_t>(kShadowDefaultResolution);
    bool m_bStabilizeTexels = true;     // Snaps light-space X/Y origin to shadow-map texel increments.
  };

  // Computes a Right-Handed, Y-Up, Reverse-Z ([0, 1], near -> 1.0f, far -> 0.0f) column-major
  // OrthographicReverseZ * LookAt matrix for a directional light.
  // Automatically selects a non-collinear Up basis when v3DirectionToLight is nearly vertical (|L.y| > 0.99).
  [[nodiscard]] core::math::Mat4 ComputeDirectionalLightViewProj(
      const core::math::Vec3 &v3DirectionToLight,
      const SDirectionalShadowFrustumDesc &rDesc = {}) noexcept;

  // Fits a tight Right-Handed, Reverse-Z ([0, 1]) directional light orthographic matrix around rWorldBounds,
  // extending the light eye backward by fBackMargin meters to capture upstream shadow casters.
  [[nodiscard]] core::math::Mat4 ComputeDirectionalLightViewProjForBounds(
      const core::math::Vec3 &v3DirectionToLight,
      const core::math::AABB &rWorldBounds,
      float fBackMargin = 10.0f,
      std::uint32_t uShadowMapResolution = static_cast<std::uint32_t>(kShadowDefaultResolution),
      bool bStabilizeTexels = true) noexcept;

  // Projects a world-space point through rLightViewProj into shadow texture UV + Reverse-Z receiver depth:
  //   x = ndc.x * 0.5f + 0.5f  (texel U, [0, 1] left-to-right)
  //   y = 0.5f - ndc.y * 0.5f  (texel V, [0, 1] top-to-bottom; identical in Vulkan negative-viewport & Metal)
  //   z = ndc.z                (Reverse-Z depth in [0, 1]: near = 1.0f, far = 0.0f)
  [[nodiscard]] core::math::Vec3 ProjectWorldToShadowUvDepth(const core::math::Mat4 &rLightViewProj,
                                                             const core::math::Vec3 &v3WorldPos) noexcept;

  [[nodiscard]] constexpr bool IsShadowUvDepthInFrustum(const core::math::Vec3 &v3UvDepth) noexcept
  {
    return v3UvDepth.m_fX >= 0.0f && v3UvDepth.m_fX <= 1.0f &&
           v3UvDepth.m_fY >= 0.0f && v3UvDepth.m_fY <= 1.0f &&
           v3UvDepth.m_fZ >= 0.0f && v3UvDepth.m_fZ <= 1.0f;
  }

  // Applies grazing-angle-scaled world-space normal offset bias (1:1 parity with pbr.frag / pbr.metal).
  // v3GeomNormal and v3DirToLight should be unit-length vectors.
  [[nodiscard]] inline core::math::Vec3 ApplyShadowNormalOffsetBias(const core::math::Vec3 &v3WorldPos,
                                                                    const core::math::Vec3 &v3GeomNormal,
                                                                    const core::math::Vec3 &v3DirToLight,
                                                                    float fNormalOffsetBias) noexcept
  {
    const float fNdotL = std::clamp(core::math::Dot(v3GeomNormal, v3DirToLight), 0.0f, 1.0f);
    const float fSlopeFactor = 1.0f - fNdotL;
    const float fSafeOffset = std::max(fNormalOffsetBias, 0.0f);
    return v3WorldPos + v3GeomNormal * (fSafeOffset * fSlopeFactor);
  }

  // Computes slope-scaled Reverse-Z receiver depth bias (1:1 parity with pbr.frag / pbr.metal).
  [[nodiscard]] inline float ComputeShadowReceiverDepthBias(float fReceiverDepthBias, float fNdotLGeom) noexcept
  {
    const float fClampedNdotL = std::clamp(fNdotLGeom, 0.0f, 1.0f);
    const float fSlopeFactor = 1.0f - fClampedNdotL;
    return std::max(fReceiverDepthBias, 0.0f) * (1.0f + fSlopeFactor);
  }

  // CPU reference directional shadow visibility evaluator (Reverse-Z, normal offset bias, 1-tap or PCF 3x3),
  // 1:1 parity with SampleDirectionalShadow in assets/shaders/pbr.frag and assets/shaders/pbr.metal.
  // pShadowDepthMap stores row-major D32Float Reverse-Z depths (size >= width * height, v = 0 at row 0).
  [[nodiscard]] float EvaluateDirectionalShadowVisibility(const SGpuDirectionalShadowData &rShadowData,
                                                          const float *pShadowDepthMap,
                                                          const core::math::Vec3 &v3WorldPos,
                                                          const core::math::Vec3 &v3GeomNormal,
                                                          const core::math::Vec3 &v3DirToLight) noexcept;

  // Initialization and bias settings for CShadowDepthPass (F3-03a / F3-03b).
  struct SShadowPassConfig
  {
    int m_iResolution = kShadowDefaultResolution; // Clamped to [kShadowMinResolution, kShadowMaxResolution].
    float m_fReceiverDepthBias = 0.0015f;         // Reverse-Z NDC receiver bias (>= 0) exported to slot 3 SSBO.
    float m_fNormalOffsetBias = 0.025f;           // World-space normal offset bias (>= 0) exported to slot 3 SSBO.
    // Optional hardware rasterizer depth bias during caster rendering (Reverse-Z: <= 0 pushes away from light).
    float m_fRasterDepthBiasConstant = 0.0f;
    float m_fRasterDepthBiasSlope = 0.0f;
    bool m_bEnablePcf3x3 = true;
  };

  // Single shadow-caster mesh draw submission (POD, zero dynamic allocations).
  struct SShadowDrawItem
  {
    BufferRange m_oVertices{};
    BufferRange m_oIndices{};
    IndexType m_eIndexType = IndexType::U32;
    std::uint32_t m_uIndexCount = 0u;
    std::int32_t m_iBaseVertex = 0;
    core::math::Mat4 m_m4WorldMatrix = core::math::Mat4::Identity();
    bool m_bDoubleSided = false;
    bool m_bCastShadows = true;
    // GPU skinning palette slice (F5-02). When m_bSkinned is true, m_oVertices must contain
    // assets::SkinnedMeshVertex elements (80-byte stride: location 0 position, location 4 JOINTS_0,
    // location 5 WEIGHTS_0) and the skinned shadow shader reads slot 4 at m_uSkinningOffset.
    std::uint32_t m_uSkinningOffset = 0u;
    std::uint32_t m_uSkinningJointCount = 0u;
    bool m_bSkinned = false;
  };

  // Directional depth-only shadow pass (F3-03a) integrated with CRenderGraph.
  //
  // Memory & Synchronization Ownership:
  //   - Owns one sampleable D32Float Reverse-Z depth texture (m_oShadowDepthMap) created via
  //     IRenderDevice::CreateDepthTexture (registered in the global Bindless table) and retired via
  //     IRenderDevice::DestroyTexture (deferred kMaxFramesInFlight frames on resize/shutdown).
  //   - Owns two pre-baked depth-only 3D pipelines (hasColorAttachment = false, CompareOp::GreaterOrEqual,
  //     BackCull / DoubleSided) and a persistently mapped ring SSBO for per-caster world matrices.
  //   - AddToRenderGraph imports m_oShadowDepthMap in EResourceState::ShaderRead (initial & final) and
  //     declares WriteDepth(Clear, kReverseZClearDepth = 0.0f, Store), guaranteeing:
  //       1. ShaderRead -> DepthAttachment barrier before shadow caster rasterization.
  //       2. DepthAttachment -> ShaderRead barrier before downstream readers (e.g. CPbrPass) or frame end.
  //   - Performs zero dynamic allocations during BeginPass / SubmitDraw / AddToRenderGraph / Execute.
  class CShadowDepthPass
  {
  public:
    CShadowDepthPass() = default;
    ~CShadowDepthPass() = default;

    CShadowDepthPass(const CShadowDepthPass &) = delete;
    CShadowDepthPass &operator=(const CShadowDepthPass &) = delete;

    bool Initialize(IRenderDevice &oDevice,
                    Backend eBackend,
                    const SShadowPassConfig &rConfig = {},
                    std::string *pOutError = nullptr);

    void Shutdown(IRenderDevice &oDevice);

    // Recreates m_oShadowDepthMap at a new clamped square resolution and retires the previous texture
    // through IRenderDevice::DestroyTexture (deferred kMaxFramesInFlight frames).
    // Must not be called between BeginRenderGraphPass / EndRenderGraphPass.
    bool ResizeShadowMap(IRenderDevice &oDevice, int iNewResolution, std::string *pOutError = nullptr);

    // Resets per-frame caster submissions (retaining capacity), latches an explicit lightViewProj matrix,
    // and updates GetGpuShadowData() for CPbrPass::SetDirectionalShadowData.
    void BeginPass(const core::math::Mat4 &rLightViewProj, bool bDirectionalShadowEnabled = true) noexcept;

    // Convenience overload: inspects rLightScene (enabled directional light + m_afColorFlags[3] > 0.5f),
    // computes lightViewProj via ComputeDirectionalLightViewProj, and updates GetGpuShadowData().
    void BeginPass(const SGpuLightSceneData &rLightScene,
                   const SDirectionalShadowFrustumDesc &rFrustumDesc = {}) noexcept;

    // Latches a non-owning view of the frame's flat GPU skinning matrix palette (produced by
    // CSkinningSystem::GetPaletteData()) to be uploaded once per frame to SSBO slot 4
    // (kShadowSkinningStorageSlot) during Execute(). Memory must remain valid until Execute() returns.
    void SetSkinningPalette(const core::math::Mat4 *pMatrices, std::uint32_t uMatrixCount) noexcept;

    // Appends a shadow caster draw item. Items with !m_bCastShadows are ignored (returns true).
    // Returns false if invalid buffers/count or if kShadowMaxDrawsPerFrame is exceeded.
    bool SubmitDraw(const SShadowDrawItem &rItem) noexcept;

    // Imports the shadow depth texture into rGraph and declares the depth-only pass
    // (WriteDepth with ELoadOp::Clear to kReverseZClearDepth = 0.0f and EStoreOp::Store).
    // Returns the RGResourceHandle so downstream passes (CPbrPass) can declare Read(..., ShaderRead).
    RGResourceHandle AddToRenderGraph(CRenderGraph &rGraph,
                                      const char *pPassName = "DirectionalShadowPass");

    // Executes all submitted caster draws (invoked automatically by the RenderGraph pass callback).
    void Execute(IRenderDevice &oDevice);

    void SetBiasParameters(float fReceiverDepthBias, float fNormalOffsetBias, bool bEnablePcf3x3 = true) noexcept;

    [[nodiscard]] bool IsInitialized() const noexcept
    {
      return m_bInitialized;
    }

    [[nodiscard]] bool IsShadowActive() const noexcept
    {
      return m_bInitialized && m_bShadowActive && static_cast<bool>(m_oShadowDepthMap);
    }

    [[nodiscard]] int GetResolution() const noexcept
    {
      return m_oShadowDepthMap.width;
    }

    [[nodiscard]] Texture GetShadowDepthTexture() const noexcept
    {
      return m_oShadowDepthMap;
    }

    [[nodiscard]] std::uint32_t GetShadowMapBindlessIndex() const noexcept
    {
      return m_oShadowDepthMap.bindlessIndex;
    }

    [[nodiscard]] const core::math::Mat4 &GetLightViewProj() const noexcept
    {
      return m_m4LightViewProj;
    }

    [[nodiscard]] const SGpuDirectionalShadowData &GetGpuShadowData() const noexcept
    {
      return m_oGpuShadowData;
    }

    [[nodiscard]] const SShadowPassConfig &GetConfig() const noexcept
    {
      return m_oConfig;
    }

    [[nodiscard]] std::uint32_t GetSubmittedDrawCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctDrawItems.size());
    }

    [[nodiscard]] std::uint32_t GetLastFrameDrawCount() const noexcept
    {
      return m_uLastFrameDrawCount;
    }

    [[nodiscard]] std::uint64_t GetLastFrameTriangleCount() const noexcept
    {
      return m_uLastFrameTriangleCount;
    }

  private:
    enum class EPipelineVariant : std::uint8_t
    {
      BackCull = 0u,
      DoubleSided = 1u,
      Count = 2u
    };

    void RebuildGpuShadowData() noexcept;

    SShadowPassConfig m_oConfig{};
    Texture m_oShadowDepthMap{};
    Shader m_oShader{};
    Shader m_oSkinnedShader{};
    Pipeline3D m_aPipelines[static_cast<std::size_t>(EPipelineVariant::Count)]{};
    Pipeline3D m_aSkinnedPipelines[static_cast<std::size_t>(EPipelineVariant::Count)]{};
    Buffer m_oInstanceBuffer{};
    Buffer m_oSkinningBuffer{};

    core::math::Mat4 m_m4LightViewProj = core::math::Mat4::Identity();
    SGpuDirectionalShadowData m_oGpuShadowData{};
    const core::math::Mat4 *m_pSkinningMatrices = nullptr;
    std::uint32_t m_uSkinningMatrixCount = 0u;
    std::vector<SShadowDrawItem> m_vctDrawItems;

    std::uint32_t m_uLastFrameDrawCount = 0u;
    std::uint64_t m_uLastFrameTriangleCount = 0u;
    bool m_bShadowActive = false;
    bool m_bInitialized = false;
  };
} // namespace render
