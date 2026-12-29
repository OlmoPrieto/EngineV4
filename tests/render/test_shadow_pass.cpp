#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/MeshAsset.h"
#include "core/math/AABB.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "render/PbrPass.h"
#include "render/PbrTypes.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "render/ShadowPass.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
  [[nodiscard]] bool IsFiniteMat4(const core::math::Mat4 &m) noexcept
  {
    const float *p = m.Data();
    for (int i = 0; i < 16; ++i)
    {
      if (!std::isfinite(p[i]))
        return false;
    }
    return true;
  }

  // Forwarding spy device over CHeadlessDevice capturing RHI depth textures, depth-only pipelines,
  // RenderGraph barriers, RenderGraph pass descriptors, storage slot bindings, push constants, and draws.
  class CShadowRecordingDevice final : public render::IRenderDevice
  {
  public:
    CShadowRecordingDevice() : m_spInner(render::CreateHeadlessDevice())
    {
    }

    bool Initialize(const render::WindowDesc &oDesc) override
    {
      return m_spInner->Initialize(oDesc);
    }
    void Shutdown() override
    {
      m_spInner->Shutdown();
    }
    bool BeginFrame(render::Color oClear) override
    {
      m_vctBarriers.clear();
      m_vctPassDescs.clear();
      m_vctBoundSlots.clear();
      m_vctPushConstants.clear();
      m_vctDrawCalls.clear();
      return m_spInner->BeginFrame(oClear);
    }
    void EndFrame() override
    {
      m_spInner->EndFrame();
    }
    void DrawTriangle() override
    {
      m_spInner->DrawTriangle();
    }
    bool WindowShouldClose() const override
    {
      return m_spInner->WindowShouldClose();
    }
    void PollEvents() override
    {
      m_spInner->PollEvents();
    }
    int GetScreenWidth() const override
    {
      return m_spInner->GetScreenWidth();
    }
    int GetScreenHeight() const override
    {
      return m_spInner->GetScreenHeight();
    }
    void DrawRect(render::Rect oRect, render::Color oColor, float fR, float fB) override
    {
      m_spInner->DrawRect(oRect, oColor, fR, fB);
    }
    void DrawLine(render::Vec2 a, render::Vec2 b, float t, render::Color c) override
    {
      m_spInner->DrawLine(a, b, t, c);
    }
    void DrawTriangleFilled(render::Vec2 a, render::Vec2 b, render::Vec2 c, render::Color col) override
    {
      m_spInner->DrawTriangleFilled(a, b, c, col);
    }
    void DrawTexture(render::Texture t, render::Rect s, render::Rect d, render::Color tint) override
    {
      m_spInner->DrawTexture(t, s, d, tint);
    }
    void DrawText(const char *p, render::Vec2 pos, float sz, render::Color c) override
    {
      m_spInner->DrawText(p, pos, sz, c);
    }
    render::Vec2 MeasureText(const char *p, float sz) const override
    {
      return m_spInner->MeasureText(p, sz);
    }
    render::Texture CreateTexture(const render::ImageData &oImg) override
    {
      return m_spInner->CreateTexture(oImg);
    }
    render::Texture CreateTextureWithMips(const render::TextureUploadDesc &oDesc) override
    {
      return m_spInner->CreateTextureWithMips(oDesc);
    }
    render::RenderTexture CreateRenderTexture(int iW, int iH) override
    {
      return m_spInner->CreateRenderTexture(iW, iH);
    }
    void DestroyRenderTexture(render::RenderTexture oRt) override
    {
      m_spInner->DestroyRenderTexture(oRt);
    }
    render::Texture CreateDepthTexture(const render::SDepthTextureDesc &oDesc) override
    {
      ++m_uDepthTexturesCreated;
      m_vctDepthTexDescs.push_back(oDesc);
      return m_spInner->CreateDepthTexture(oDesc);
    }
    void DestroyTexture(render::Texture oTex) override
    {
      if (oTex)
        ++m_uTexturesDestroyed;
      m_spInner->DestroyTexture(oTex);
    }
    void PushScissor(render::Rect oRect) override
    {
      m_spInner->PushScissor(oRect);
    }
    void PopScissor() override
    {
      m_spInner->PopScissor();
    }
    void SetBlendMode(render::BlendMode eMode) override
    {
      m_spInner->SetBlendMode(eMode);
    }
    render::Shader LoadShader(const std::string &sVert, const std::string &sFrag) override
    {
      m_vctLoadedShaders.push_back({sVert, sFrag});
      return m_spInner->LoadShader(sVert, sFrag);
    }
    void DestroyShader(render::Shader oShader) override
    {
      m_spInner->DestroyShader(oShader);
    }
    render::Buffer CreateBuffer(const render::BufferDesc &oDesc) override
    {
      return m_spInner->CreateBuffer(oDesc);
    }
    void DestroyBuffer(render::Buffer oBuf) override
    {
      m_spInner->DestroyBuffer(oBuf);
    }
    render::RingAllocation RingAllocate(render::Buffer oBuf, std::uint32_t uSize, std::uint32_t uAlign) override
    {
      render::RingAllocation oAlloc = m_spInner->RingAllocate(oBuf, uSize, uAlign);
      if (oAlloc)
        m_dctRingData[oBuf.id] = oAlloc;
      return oAlloc;
    }
    render::Pipeline3D CreatePipeline3D(const render::PipelineDesc3D &oDesc) override
    {
      m_vctPipelineDescs.push_back(oDesc);
      return m_spInner->CreatePipeline3D(oDesc);
    }
    void DestroyPipeline3D(render::Pipeline3D oPipe) override
    {
      m_spInner->DestroyPipeline3D(oPipe);
    }
    bool BeginScene3D(render::Color oClear) override
    {
      return m_spInner->BeginScene3D(oClear);
    }
    void EndScene3D() override
    {
      m_spInner->EndScene3D();
    }
    void BindPipeline3D(render::Pipeline3D oPipe) override
    {
      m_spInner->BindPipeline3D(oPipe);
    }
    void BindStorageBuffer(std::uint32_t uSlot, const render::BufferRange &oRange) override
    {
      m_vctBoundSlots.push_back({uSlot, oRange});
      auto it = m_dctRingData.find(oRange.buffer.id);
      if (it != m_dctRingData.end() && it->second.pData != nullptr && oRange.size > 0u)
      {
        std::vector<std::uint8_t> vctBytes(oRange.size);
        std::memcpy(vctBytes.data(), it->second.pData, oRange.size);
        m_dctSlotPayloads[uSlot] = std::move(vctBytes);
      }
      m_spInner->BindStorageBuffer(uSlot, oRange);
    }
    void BindTexture3D(std::uint32_t uSlot, render::Texture oTex) override
    {
      m_spInner->BindTexture3D(uSlot, oTex);
    }
    void SetPushConstants(const void *pData, std::uint32_t uSize) override
    {
      std::vector<std::uint8_t> vctBytes(uSize);
      if (pData && uSize > 0u)
        std::memcpy(vctBytes.data(), pData, uSize);
      m_vctPushConstants.push_back(std::move(vctBytes));
      m_spInner->SetPushConstants(pData, uSize);
    }
    void DrawIndexed(const render::DrawIndexedDesc &oDesc) override
    {
      m_vctDrawCalls.push_back(oDesc);
      m_spInner->DrawIndexed(oDesc);
    }
    bool SupportsBindless() const override
    {
      return m_spInner->SupportsBindless();
    }
    std::uint32_t GetBindlessTextureCapacity() const override
    {
      return m_spInner->GetBindlessTextureCapacity();
    }
    std::uint32_t GetBindlessTextureIndex(render::Texture oTex) const override
    {
      return m_spInner->GetBindlessTextureIndex(oTex);
    }
    void EmitRenderGraphBarriers(const render::RGBarrierDesc *pBarriers, std::uint32_t uCount) override
    {
      if (pBarriers && uCount > 0u)
      {
        for (std::uint32_t i = 0u; i < uCount; ++i)
          m_vctBarriers.push_back(pBarriers[i]);
      }
      m_spInner->EmitRenderGraphBarriers(pBarriers, uCount);
    }
    bool BeginRenderGraphPass(const render::RGRenderPassDesc &oDesc) override
    {
      m_vctPassDescs.push_back(oDesc);
      return m_spInner->BeginRenderGraphPass(oDesc);
    }
    void EndRenderGraphPass() override
    {
      m_spInner->EndRenderGraphPass();
    }
    render::SRhiBarrierStats GetRhiBarrierStats() const noexcept override
    {
      return m_spInner->GetRhiBarrierStats();
    }
    void ResetRhiBarrierStats() noexcept override
    {
      m_spInner->ResetRhiBarrierStats();
    }
    void *NativeWindow() const override
    {
      return nullptr;
    }

    struct SBoundSlot
    {
      std::uint32_t m_uSlot = 0u;
      render::BufferRange m_oRange{};
    };

    std::unique_ptr<render::IRenderDevice> m_spInner;
    std::uint32_t m_uDepthTexturesCreated = 0u;
    std::uint32_t m_uTexturesDestroyed = 0u;
    std::vector<render::SDepthTextureDesc> m_vctDepthTexDescs;
    std::vector<std::pair<std::string, std::string>> m_vctLoadedShaders;
    std::vector<render::PipelineDesc3D> m_vctPipelineDescs;
    std::vector<render::RGBarrierDesc> m_vctBarriers;
    std::vector<render::RGRenderPassDesc> m_vctPassDescs;
    std::vector<SBoundSlot> m_vctBoundSlots;
    std::unordered_map<std::uint64_t, render::RingAllocation> m_dctRingData;
    std::unordered_map<std::uint32_t, std::vector<std::uint8_t>> m_dctSlotPayloads;
    std::vector<std::vector<std::uint8_t>> m_vctPushConstants;
    std::vector<render::DrawIndexedDesc> m_vctDrawCalls;
  };
} // namespace

TEST_CASE("Directional shadow orthographic Reverse-Z math and UV projection invariants", "[render][shadow][math]")
{
  SECTION("Reverse-Z depth ordering: near -> 1.0, far -> 0.0, focus center inside (0, 1)")
  {
    render::SDirectionalShadowFrustumDesc oDesc{};
    oDesc.m_v3FocusCenter = core::math::Vec3(0.0f, 0.0f, 0.0f);
    oDesc.m_fHalfExtentX = 10.0f;
    oDesc.m_fHalfExtentY = 10.0f;
    oDesc.m_fBackDistance = 20.0f;
    oDesc.m_fForwardDistance = 20.0f;
    oDesc.m_fNearPlane = 1.0f;
    oDesc.m_bStabilizeTexels = false;

    const core::math::Vec3 v3DirToLight = core::math::Vec3(0.0f, 0.0f, 1.0f); // Light at +Z shining toward -Z.
    const core::math::Mat4 m4LightVP = render::ComputeDirectionalLightViewProj(v3DirToLight, oDesc);
    REQUIRE(IsFiniteMat4(m4LightVP));

    const core::math::Vec3 v3Eye = oDesc.m_v3FocusCenter + v3DirToLight * oDesc.m_fBackDistance;
    const core::math::Vec3 v3NearPt = v3Eye - v3DirToLight * oDesc.m_fNearPlane;
    const core::math::Vec3 v3FarPt = v3Eye - v3DirToLight * (oDesc.m_fBackDistance + oDesc.m_fForwardDistance);

    const core::math::Vec3 v3UvNear = render::ProjectWorldToShadowUvDepth(m4LightVP, v3NearPt);
    const core::math::Vec3 v3UvCenter = render::ProjectWorldToShadowUvDepth(m4LightVP, oDesc.m_v3FocusCenter);
    const core::math::Vec3 v3UvFar = render::ProjectWorldToShadowUvDepth(m4LightVP, v3FarPt);

    CHECK(v3UvNear.m_fX == Catch::Approx(0.5f).margin(1e-4f));
    CHECK(v3UvNear.m_fY == Catch::Approx(0.5f).margin(1e-4f));
    CHECK(v3UvNear.m_fZ == Catch::Approx(1.0f).margin(1e-4f));

    CHECK(v3UvFar.m_fZ == Catch::Approx(0.0f).margin(1e-4f));

    CHECK(v3UvCenter.m_fX == Catch::Approx(0.5f).margin(1e-4f));
    CHECK(v3UvCenter.m_fY == Catch::Approx(0.5f).margin(1e-4f));
    CHECK(v3UvCenter.m_fZ > 0.0f);
    CHECK(v3UvCenter.m_fZ < 1.0f);
    CHECK(v3UvNear.m_fZ > v3UvCenter.m_fZ);
    CHECK(v3UvCenter.m_fZ > v3UvFar.m_fZ);

    // Verify +Y up -> top of shadow map (v = 0.0) and -Y -> bottom (v = 1.0) (Vulkan negative viewport == Metal).
    const core::math::Vec3 v3TopPt(0.0f, 10.0f, 0.0f);
    const core::math::Vec3 v3RightPt(10.0f, 0.0f, 0.0f);
    const core::math::Vec3 v3UvTop = render::ProjectWorldToShadowUvDepth(m4LightVP, v3TopPt);
    const core::math::Vec3 v3UvRight = render::ProjectWorldToShadowUvDepth(m4LightVP, v3RightPt);
    CHECK(v3UvTop.m_fY == Catch::Approx(0.0f).margin(1e-4f));
    CHECK(v3UvRight.m_fX == Catch::Approx(1.0f).margin(1e-4f));
  }

  SECTION("Stability for nearly vertical and degenerate light directions (|L.y| > 0.99)")
  {
    const core::math::Vec3 av3Dirs[] = {
        core::math::Vec3(0.0f, 1.0f, 0.0f),
        core::math::Vec3(0.0f, -1.0f, 0.0f),
        core::math::Vec3(0.002f, 0.99999f, -0.001f),
        core::math::Vec3(0.0f, 0.0f, 0.0f)};

    render::SDirectionalShadowFrustumDesc oDesc{};
    for (const core::math::Vec3 &v3Dir : av3Dirs)
    {
      const core::math::Mat4 m4LightVP = render::ComputeDirectionalLightViewProj(v3Dir, oDesc);
      REQUIRE(IsFiniteMat4(m4LightVP));
      CHECK(std::fabs(m4LightVP.Determinant()) > 1e-8f);
      const core::math::Vec3 v3Uv = render::ProjectWorldToShadowUvDepth(m4LightVP, core::math::Vec3::Zero());
      CHECK(render::IsShadowUvDepthInFrustum(v3Uv));
    }
  }

  SECTION("Texel snapping aligns world origin to exact integer shadow-map texels")
  {
    render::SDirectionalShadowFrustumDesc oDesc{};
    oDesc.m_v3FocusCenter = core::math::Vec3(1.37f, -0.83f, 2.19f);
    oDesc.m_fHalfExtentX = 16.0f;
    oDesc.m_fHalfExtentY = 16.0f;
    oDesc.m_uShadowMapResolution = 1024u;
    oDesc.m_bStabilizeTexels = true;

    const core::math::Vec3 v3Dir(0.45f, 0.80f, 0.38f);
    const core::math::Mat4 m4LightVP = render::ComputeDirectionalLightViewProj(v3Dir, oDesc);
    const core::math::Vec3 v3OriginUv = render::ProjectWorldToShadowUvDepth(m4LightVP, core::math::Vec3::Zero());

    const float fTexelU = v3OriginUv.m_fX * static_cast<float>(oDesc.m_uShadowMapResolution);
    const float fTexelV = v3OriginUv.m_fY * static_cast<float>(oDesc.m_uShadowMapResolution);
    CHECK(std::fabs(fTexelU - std::round(fTexelU)) < 1e-3f);
    CHECK(std::fabs(fTexelV - std::round(fTexelV)) < 1e-3f);
  }

  SECTION("ComputeDirectionalLightViewProjForBounds encloses all 8 AABB corners inside [0, 1]^3")
  {
    const core::math::AABB oBounds =
        core::math::AABB::FromMinMax(core::math::Vec3(-4.5f, -1.2f, -3.0f), core::math::Vec3(6.0f, 5.5f, 7.2f));
    const core::math::Vec3 v3Dir(0.55f, 0.78f, 0.30f);

    for (bool bSnap : {false, true})
    {
      const core::math::Mat4 m4LightVP =
          render::ComputeDirectionalLightViewProjForBounds(v3Dir, oBounds, 8.0f, 1024u, bSnap);
      REQUIRE(IsFiniteMat4(m4LightVP));
      for (std::uint32_t uCorner = 0u; uCorner < 8u; ++uCorner)
      {
        const core::math::Vec3 v3Corner((uCorner & 1u) ? oBounds.m_v3Max.m_fX : oBounds.m_v3Min.m_fX,
                                        (uCorner & 2u) ? oBounds.m_v3Max.m_fY : oBounds.m_v3Min.m_fY,
                                        (uCorner & 4u) ? oBounds.m_v3Max.m_fZ : oBounds.m_v3Min.m_fZ);
        const core::math::Vec3 v3UvDepth = render::ProjectWorldToShadowUvDepth(m4LightVP, v3Corner);
        CHECK(render::IsShadowUvDepthInFrustum(v3UvDepth));
      }
    }
  }

  SECTION("IsShadowUvDepthInFrustum boundary checks")
  {
    CHECK(render::IsShadowUvDepthInFrustum(core::math::Vec3(0.0f, 0.0f, 0.0f)));
    CHECK(render::IsShadowUvDepthInFrustum(core::math::Vec3(1.0f, 1.0f, 1.0f)));
    CHECK(render::IsShadowUvDepthInFrustum(core::math::Vec3(0.5f, 0.5f, 0.5f)));
    CHECK_FALSE(render::IsShadowUvDepthInFrustum(core::math::Vec3(-0.001f, 0.5f, 0.5f)));
    CHECK_FALSE(render::IsShadowUvDepthInFrustum(core::math::Vec3(1.001f, 0.5f, 0.5f)));
    CHECK_FALSE(render::IsShadowUvDepthInFrustum(core::math::Vec3(0.5f, -0.001f, 0.5f)));
    CHECK_FALSE(render::IsShadowUvDepthInFrustum(core::math::Vec3(0.5f, 1.001f, 0.5f)));
    CHECK_FALSE(render::IsShadowUvDepthInFrustum(core::math::Vec3(0.5f, 0.5f, -0.001f)));
    CHECK_FALSE(render::IsShadowUvDepthInFrustum(core::math::Vec3(0.5f, 0.5f, 1.001f)));
  }
}

TEST_CASE("CShadowDepthPass lifecycle, depth-only pipelines, resize, and SGpuDirectionalShadowData",
          "[render][shadow]")
{
  CShadowRecordingDevice oDevice;
  REQUIRE(oDevice.Initialize({1280, 720, "ShadowTest"}));

  render::SShadowPassConfig oCfg{};
  oCfg.m_iResolution = 1024;
  oCfg.m_fReceiverDepthBias = 0.002f;
  oCfg.m_fNormalOffsetBias = 0.03f;
  oCfg.m_fRasterDepthBiasConstant = -1.25f;
  oCfg.m_fRasterDepthBiasSlope = -1.75f;
  oCfg.m_bEnablePcf3x3 = true;

  render::CShadowDepthPass oShadowPass;
  std::string sError;
  REQUIRE(oShadowPass.Initialize(oDevice, render::Backend::Vulkan, oCfg, &sError));
  CHECK(sError.empty());
  CHECK(oShadowPass.IsInitialized());
  CHECK(oShadowPass.GetResolution() == 1024);
  CHECK(static_cast<bool>(oShadowPass.GetShadowDepthTexture()));
  CHECK(oShadowPass.GetShadowMapBindlessIndex() != render::kInvalidBindlessIndex);

  // Verify vertex-only shader loads (static + skinned F5-02) and 4 depth-only Reverse-Z pipelines.
  REQUIRE(oDevice.m_vctLoadedShaders.size() == 2u);
  CHECK(oDevice.m_vctLoadedShaders[0].first == "shaders/shadow_depth.vert.spv");
  CHECK(oDevice.m_vctLoadedShaders[0].second.empty());
  CHECK(oDevice.m_vctLoadedShaders[1].first == "shaders/shadow_depth_skinned.vert.spv");
  CHECK(oDevice.m_vctLoadedShaders[1].second.empty());

  REQUIRE(oDevice.m_vctPipelineDescs.size() == 4u);
  for (const render::PipelineDesc3D &oPipeDesc : oDevice.m_vctPipelineDescs)
  {
    CHECK_FALSE(oPipeDesc.hasColorAttachment);
    CHECK(oPipeDesc.depth.format == render::DepthFormat::D32Float);
    CHECK(oPipeDesc.depth.test);
    CHECK(oPipeDesc.depth.write);
    CHECK(oPipeDesc.depth.compare == render::CompareOp::GreaterOrEqual);
    CHECK(oPipeDesc.raster.depthBiasConstant == Catch::Approx(-1.25f));
    CHECK(oPipeDesc.raster.depthBiasSlope == Catch::Approx(-1.75f));
  }
  CHECK(oDevice.m_vctPipelineDescs[0].raster.cull == render::CullMode::Back);
  CHECK(oDevice.m_vctPipelineDescs[1].raster.cull == render::CullMode::None);
  CHECK(oDevice.m_vctPipelineDescs[2].raster.cull == render::CullMode::Back);
  CHECK(oDevice.m_vctPipelineDescs[3].raster.cull == render::CullMode::None);

  // Verify depth texture descriptor: D32Float, Filter::Nearest, sampleable.
  REQUIRE(oDevice.m_vctDepthTexDescs.size() == 1u);
  CHECK(oDevice.m_vctDepthTexDescs[0].m_iWidth == 1024);
  CHECK(oDevice.m_vctDepthTexDescs[0].m_iHeight == 1024);
  CHECK(oDevice.m_vctDepthTexDescs[0].m_eFormat == render::DepthFormat::D32Float);
  CHECK(oDevice.m_vctDepthTexDescs[0].m_eFilter == render::Filter::Nearest);
  CHECK(oDevice.m_vctDepthTexDescs[0].m_bSampleable);

  // BeginPass(SGpuLightSceneData): disabled when m_afColorFlags[3] <= 0.5f.
  render::SGpuLightSceneData oLightScene = render::MakeDefaultPbrLightScene();
  oLightScene.m_oDirectionalLight.m_afColorFlags[3] = 0.0f;
  oShadowPass.BeginPass(oLightScene);
  CHECK_FALSE(oShadowPass.IsShadowActive());
  CHECK(oShadowPass.GetGpuShadowData().m_uFlags == 0u);
  CHECK(oShadowPass.GetGpuShadowData().m_uShadowMapBindlessIndex == render::kInvalidBindlessIndex);

  // Enable shadow casting on directional light.
  oLightScene.m_oDirectionalLight.m_afColorFlags[3] = 1.0f;
  oShadowPass.BeginPass(oLightScene);
  CHECK(oShadowPass.IsShadowActive());
  const render::SGpuDirectionalShadowData &rGpuData = oShadowPass.GetGpuShadowData();
  CHECK((rGpuData.m_uFlags & render::kGpuDirectionalShadowEnabledBit) != 0u);
  CHECK((rGpuData.m_uFlags & render::kGpuDirectionalShadowPcf3x3Bit) != 0u);
  CHECK(rGpuData.m_uShadowMapBindlessIndex == oShadowPass.GetShadowMapBindlessIndex());
  CHECK(rGpuData.m_uShadowMapWidth == 1024u);
  CHECK(rGpuData.m_uShadowMapHeight == 1024u);
  CHECK(rGpuData.m_afBiasAndTexelSize[0] == Catch::Approx(0.002f));
  CHECK(rGpuData.m_afBiasAndTexelSize[1] == Catch::Approx(0.03f));
  CHECK(rGpuData.m_afBiasAndTexelSize[2] == Catch::Approx(1.0f / 1024.0f));
  CHECK(rGpuData.m_afBiasAndTexelSize[3] == Catch::Approx(1.0f / 1024.0f));

  // ResizeShadowMap clamps and retires the old texture.
  const std::uint64_t uOldTexId = oShadowPass.GetShadowDepthTexture().id;
  REQUIRE(oShadowPass.ResizeShadowMap(oDevice, 2048, &sError));
  CHECK(oShadowPass.GetResolution() == 2048);
  CHECK(oShadowPass.GetShadowDepthTexture().id != uOldTexId);
  CHECK(oDevice.m_uTexturesDestroyed == 1u);
  CHECK(oShadowPass.GetGpuShadowData().m_uShadowMapWidth == 2048u);
  CHECK(oShadowPass.GetGpuShadowData().m_afBiasAndTexelSize[2] == Catch::Approx(1.0f / 2048.0f));

  // Below-minimum resolution is clamped to kShadowMinResolution.
  REQUIRE(oShadowPass.ResizeShadowMap(oDevice, 4, &sError));
  CHECK(oShadowPass.GetResolution() == render::kShadowMinResolution);

  oShadowPass.Shutdown(oDevice);
  CHECK_FALSE(oShadowPass.IsInitialized());
  oDevice.Shutdown();
}

TEST_CASE("RenderGraph schedules directional shadow pass before CPbrPass and verifies DEPTH_ATTACHMENT -> SHADER_READ",
          "[render][shadow][render_graph]")
{
  CShadowRecordingDevice oDevice;
  REQUIRE(oDevice.Initialize({1280, 720, "ShadowRGTest"}));

  render::CShadowDepthPass oShadowPass;
  render::CPbrPass oPbrPass;
  std::string sError;
  REQUIRE(oShadowPass.Initialize(oDevice, render::Backend::Metal, {}, &sError));
  REQUIRE(oPbrPass.Initialize(oDevice, render::Backend::Metal, &sError));

  // Create a unit sphere vertex/index buffer pair to submit both caster and PBR draws.
  const assets::MeshAsset oSphere = render::GenerateUvSphereMesh(1.0f, 12u, 8u);
  render::BufferDesc oVbDesc{};
  oVbDesc.size = static_cast<std::uint32_t>(oSphere.m_vctVertices.size() * sizeof(assets::MeshVertex));
  oVbDesc.usage = render::BufferUsage::Vertex;
  oVbDesc.initialData = oSphere.m_vctVertices.data();
  const render::Buffer oVb = oDevice.CreateBuffer(oVbDesc);

  render::BufferDesc oIbDesc{};
  oIbDesc.size = static_cast<std::uint32_t>(oSphere.m_vctIndices.size() * sizeof(std::uint32_t));
  oIbDesc.usage = render::BufferUsage::Index;
  oIbDesc.initialData = oSphere.m_vctIndices.data();
  const render::Buffer oIb = oDevice.CreateBuffer(oIbDesc);
  REQUIRE(static_cast<bool>(oVb));
  REQUIRE(static_cast<bool>(oIb));

  render::SGpuLightSceneData oLightScene = render::MakeDefaultPbrLightScene();
  oLightScene.m_oDirectionalLight.m_afColorFlags[3] = 1.0f;

  REQUIRE(oDevice.BeginFrame({0, 0, 0, 255}));
  oDevice.ResetRhiBarrierStats();

  oShadowPass.BeginPass(oLightScene);

  // Submit 2 casters (1 with m_bCastShadows = false should be ignored, 1 valid).
  render::SShadowDrawItem oSkippedCaster{};
  oSkippedCaster.m_oVertices = {oVb, 0u, oVb.size};
  oSkippedCaster.m_oIndices = {oIb, 0u, oIb.size};
  oSkippedCaster.m_uIndexCount = static_cast<std::uint32_t>(oSphere.m_vctIndices.size());
  oSkippedCaster.m_bCastShadows = false;
  CHECK(oShadowPass.SubmitDraw(oSkippedCaster));
  CHECK(oShadowPass.GetSubmittedDrawCount() == 0u);

  render::SShadowDrawItem oCaster{};
  oCaster.m_oVertices = {oVb, 0u, oVb.size};
  oCaster.m_oIndices = {oIb, 0u, oIb.size};
  oCaster.m_uIndexCount = static_cast<std::uint32_t>(oSphere.m_vctIndices.size());
  oCaster.m_m4WorldMatrix = core::math::Mat4::Translate(core::math::Vec3(0.0f, 1.5f, 0.0f));
  oCaster.m_bCastShadows = true;
  REQUIRE(oShadowPass.SubmitDraw(oCaster));
  CHECK(oShadowPass.GetSubmittedDrawCount() == 1u);

  // Configure CPbrPass and verify BeginPass resets shadow data to disabled before SetDirectionalShadowData.
  oPbrPass.BeginPass(oLightScene, core::math::Mat4::Identity(), core::math::Vec3(0.0f, 2.0f, 5.0f));
  CHECK(oPbrPass.GetDirectionalShadowData().m_uFlags == 0u);

  oPbrPass.SetDirectionalShadowData(oShadowPass.GetGpuShadowData(), oShadowPass.GetShadowDepthTexture());
  CHECK((oPbrPass.GetDirectionalShadowData().m_uFlags & render::kGpuDirectionalShadowEnabledBit) != 0u);
  CHECK(oPbrPass.GetDirectionalShadowData().m_uShadowMapBindlessIndex == oShadowPass.GetShadowMapBindlessIndex());

  const std::uint32_t uMatIdx = oPbrPass.AddMaterial(render::SGpuMaterialData{});
  REQUIRE(uMatIdx == 0u);
  render::SPbrDrawItem oPbrDraw{};
  oPbrDraw.m_oVertices = {oVb, 0u, oVb.size};
  oPbrDraw.m_oIndices = {oIb, 0u, oIb.size};
  oPbrDraw.m_uIndexCount = static_cast<std::uint32_t>(oSphere.m_vctIndices.size());
  oPbrDraw.m_uMaterialIndex = uMatIdx;
  REQUIRE(oPbrPass.SubmitDraw(oPbrDraw));

  // Build RenderGraph: shadow pass writes depth, PBR pass reads shadow depth in ShaderRead.
  render::CRenderGraph oGraph;
  const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");
  const render::RGResourceHandle hMainDepth = oGraph.ImportDepthTexture("MainDepth");
  const render::RGResourceHandle hShadowMap = oShadowPass.AddToRenderGraph(oGraph, "DirectionalShadowPass");
  REQUIRE(static_cast<bool>(hShadowMap));
  oPbrPass.AddToRenderGraph(oGraph, hBackbuffer, hMainDepth, render::ELoadOp::Clear, {18, 22, 30, 255},
                            render::ELoadOp::Clear, "PbrPass", hShadowMap);

  REQUIRE(oGraph.Compile());
  const auto &vctOrder = oGraph.GetExecutionOrder();
  REQUIRE(vctOrder.size() == 2u);
  CHECK(std::string(oGraph.GetPassName(vctOrder[0])) == "DirectionalShadowPass");
  CHECK(std::string(oGraph.GetPassName(vctOrder[1])) == "PbrPass");

  // Verify compiled pass render desc for DirectionalShadowPass (depth-only, Clear to 0.0f, Store).
  const render::RGRenderPassDesc oShadowPassDesc = oGraph.GetPassRenderDesc(vctOrder[0]);
  CHECK_FALSE(oShadowPassDesc.m_bHasColor);
  CHECK(oShadowPassDesc.m_bHasDepth);
  CHECK(oShadowPassDesc.m_oDepthTarget.id == oShadowPass.GetShadowDepthTexture().id);
  CHECK(oShadowPassDesc.m_eDepthLoadOp == render::ELoadOp::Clear);
  CHECK(oShadowPassDesc.m_eDepthStoreOp == render::EStoreOp::Store);
  CHECK(oShadowPassDesc.m_fClearDepth == Catch::Approx(render::kReverseZClearDepth));

  // Verify compiled barriers on the shadow map resource.
  const auto &vctShadowBarriers = oGraph.GetPassBarriers(vctOrder[0]);
  bool bFoundToDepthCompiled = false;
  for (const render::RGCompiledBarrier &oB : vctShadowBarriers)
  {
    if (oB.m_hResource == hShadowMap && oB.m_eBefore == render::EResourceState::ShaderRead &&
        oB.m_eAfter == render::EResourceState::DepthAttachment)
      bFoundToDepthCompiled = true;
  }
  CHECK(bFoundToDepthCompiled);

  const auto &vctPbrBarriers = oGraph.GetPassBarriers(vctOrder[1]);
  bool bFoundDepthToReadCompiled = false;
  for (const render::RGCompiledBarrier &oB : vctPbrBarriers)
  {
    if (oB.m_hResource == hShadowMap && oB.m_eBefore == render::EResourceState::DepthAttachment &&
        oB.m_eAfter == render::EResourceState::ShaderRead)
      bFoundDepthToReadCompiled = true;
  }
  CHECK(bFoundDepthToReadCompiled);

  // Execute the graph and validate RHI barriers, barrier stats, push constants, and slot 3 SSBO payload.
  REQUIRE(oGraph.Execute(oDevice));
  CHECK(oShadowPass.GetLastFrameDrawCount() == 1u);
  CHECK(oPbrPass.GetLastFrameDrawCount() == 1u);

  const render::SRhiBarrierStats oStats = oDevice.GetRhiBarrierStats();
  CHECK(oStats.m_uDepthOnlyPassesBegun == 1u);
  CHECK(oStats.m_uToDepthAttachmentCount == 1u);
  CHECK(oStats.m_uDepthAttachmentToShaderReadCount == 1u);
  CHECK(oStats.m_uTotalBarriersEmitted >= 2u);

  bool bSawValidToDepth = false;
  bool bSawValidDepthToRead = false;
  for (const render::RGBarrierDesc &oB : oDevice.m_vctBarriers)
  {
    if (oB.m_oTexture.id == oShadowPass.GetShadowDepthTexture().id)
    {
      if (render::IsToDepthAttachmentBarrier(oB))
        bSawValidToDepth = true;
      if (render::IsDepthAttachmentToShaderReadBarrier(oB))
        bSawValidDepthToRead = true;
    }
  }
  CHECK(bSawValidToDepth);
  CHECK(bSawValidDepthToRead);

  // Verify shadow push constants (64 bytes) and PBR slot 3 SSBO (96 bytes).
  REQUIRE(oDevice.m_vctPushConstants.size() == 2u);
  CHECK(oDevice.m_vctPushConstants[0].size() == sizeof(render::SShadowPushConstants));
  CHECK(oDevice.m_vctPushConstants[1].size() == sizeof(render::SPbrPushConstants));

  auto itSlot3 = oDevice.m_dctSlotPayloads.find(render::kPbrShadowStorageSlot);
  REQUIRE(itSlot3 != oDevice.m_dctSlotPayloads.end());
  REQUIRE(itSlot3->second.size() == sizeof(render::SGpuDirectionalShadowData));
  render::SGpuDirectionalShadowData oUploadedShadow{};
  std::memcpy(&oUploadedShadow, itSlot3->second.data(), sizeof(oUploadedShadow));
  CHECK(oUploadedShadow.m_uFlags == oShadowPass.GetGpuShadowData().m_uFlags);
  CHECK(oUploadedShadow.m_uShadowMapBindlessIndex == oShadowPass.GetShadowMapBindlessIndex());
  CHECK(oUploadedShadow.m_uShadowMapWidth == static_cast<std::uint32_t>(oShadowPass.GetResolution()));

  oDevice.EndFrame();

  oDevice.DestroyBuffer(oIb);
  oDevice.DestroyBuffer(oVb);
  oPbrPass.Shutdown(oDevice);
  oShadowPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE("RenderGraph transient D32Float depth texture pooling and barrier emission", "[render][shadow][render_graph]")
{
  CShadowRecordingDevice oDevice;
  REQUIRE(oDevice.Initialize({800, 600, "TransientDepthRGTest"}));

  render::CRenderGraph oGraph;
  for (int iFrame = 0; iFrame < 2; ++iFrame)
  {
    REQUIRE(oDevice.BeginFrame({0, 0, 0, 255}));
    oDevice.ResetRhiBarrierStats();
    oGraph.Reset();

    const render::RGResourceHandle hTransientDepth =
        oGraph.CreateTransientTexture({"TransientShadow", 512, 512, render::ETextureFormat::D32Float});
    const render::RGResourceHandle hBackbuffer = oGraph.ImportBackbuffer("Backbuffer");

    // Register reader BEFORE writer to confirm out-of-order RAW scheduling.
    oGraph.AddPass(
        "ReaderPass",
        [hTransientDepth, hBackbuffer](render::CRGPassBuilder &oBuilder) {
          oBuilder.Read(hTransientDepth, render::EResourceState::ShaderRead);
          oBuilder.WriteColor(hBackbuffer, render::ELoadOp::Clear, {0, 0, 0, 255}, render::EStoreOp::Store);
        },
        [hTransientDepth](render::IRenderDevice &, const render::CRGPassContext &oCtx) {
          const render::Texture oDepthTex = oCtx.GetTexture(hTransientDepth);
          CHECK(static_cast<bool>(oDepthTex));
          CHECK(oDepthTex.width == 512);
          CHECK(oDepthTex.height == 512);
        });

    oGraph.AddPass(
        "DepthWriterPass",
        [hTransientDepth](render::CRGPassBuilder &oBuilder) {
          oBuilder.WriteDepth(hTransientDepth, render::ELoadOp::Clear, render::kReverseZClearDepth,
                              render::EStoreOp::Store);
        },
        [](render::IRenderDevice &, const render::CRGPassContext &) {});

    REQUIRE(oGraph.Compile());
    REQUIRE(oGraph.GetExecutionOrder().size() == 2u);
    CHECK(std::string(oGraph.GetPassName(oGraph.GetExecutionOrder()[0])) == "DepthWriterPass");
    CHECK(std::string(oGraph.GetPassName(oGraph.GetExecutionOrder()[1])) == "ReaderPass");

    REQUIRE(oGraph.Execute(oDevice));
    const render::SRhiBarrierStats oStats = oDevice.GetRhiBarrierStats();
    CHECK(oStats.m_uDepthOnlyPassesBegun == 1u);
    CHECK(oStats.m_uToDepthAttachmentCount == 1u);
    CHECK(oStats.m_uDepthAttachmentToShaderReadCount == 1u);

    oDevice.EndFrame();
  }

  // Transient depth target must be pooled and allocated only once across both frames.
  CHECK(oDevice.m_uDepthTexturesCreated == 1u);

  oGraph.ReleaseTransientResources(oDevice);
  CHECK(oDevice.m_uTexturesDestroyed == 1u);
  oDevice.Shutdown();
}

TEST_CASE("Directional shadow sampling: PCF 3x3, normal offset bias, acne prevention, and PBR modulation",
          "[render][shadow][pcf]")
{
  // Build a deterministic Reverse-Z directional light matrix shining from +Y/+Z down toward origin.
  const core::math::Vec3 v3DirToLight = core::math::Vec3(0.0f, 0.70710678f, 0.70710678f);
  render::SDirectionalShadowFrustumDesc oFrustum{};
  oFrustum.m_v3FocusCenter = core::math::Vec3(0.0f, 0.0f, 0.0f);
  oFrustum.m_fHalfExtentX = 8.0f;
  oFrustum.m_fHalfExtentY = 8.0f;
  oFrustum.m_fBackDistance = 20.0f;
  oFrustum.m_fForwardDistance = 20.0f;
  oFrustum.m_fNearPlane = 0.5f;
  oFrustum.m_uShadowMapResolution = 64u;
  oFrustum.m_bStabilizeTexels = false;

  const core::math::Mat4 m4LightVP = render::ComputeDirectionalLightViewProj(v3DirToLight, oFrustum);

  auto MakeShadowData = [&](std::uint32_t uRes, float fDepthBias, float fNormalOffset, bool bPcf3x3,
                            bool bEnabled = true) {
    render::SGpuDirectionalShadowData oSd{};
    std::memcpy(oSd.m_afLightViewProj, m4LightVP.Data(), sizeof(oSd.m_afLightViewProj));
    oSd.m_afBiasAndTexelSize[0] = fDepthBias;
    oSd.m_afBiasAndTexelSize[1] = fNormalOffset;
    oSd.m_afBiasAndTexelSize[2] = 1.0f / static_cast<float>(uRes);
    oSd.m_afBiasAndTexelSize[3] = 1.0f / static_cast<float>(uRes);
    oSd.m_uShadowMapBindlessIndex = 7u;
    oSd.m_uFlags = bEnabled ? (render::kGpuDirectionalShadowEnabledBit |
                               (bPcf3x3 ? render::kGpuDirectionalShadowPcf3x3Bit : 0u))
                            : 0u;
    oSd.m_uShadowMapWidth = uRes;
    oSd.m_uShadowMapHeight = uRes;
    return oSd;
  };

  SECTION("Normal offset bias and slope-scaled depth bias invariants")
  {
    const core::math::Vec3 v3Pos(1.0f, 2.0f, 3.0f);
    const core::math::Vec3 v3N(0.0f, 1.0f, 0.0f);
    // Perpendicular to light (NdotL = 1): zero normal offset, base receiver depth bias.
    const core::math::Vec3 v3Perp =
        render::ApplyShadowNormalOffsetBias(v3Pos, v3N, core::math::Vec3(0.0f, 1.0f, 0.0f), 0.05f);
    CHECK(v3Perp.m_fX == Catch::Approx(v3Pos.m_fX));
    CHECK(v3Perp.m_fY == Catch::Approx(v3Pos.m_fY));
    CHECK(v3Perp.m_fZ == Catch::Approx(v3Pos.m_fZ));
    CHECK(render::ComputeShadowReceiverDepthBias(0.002f, 1.0f) == Catch::Approx(0.002f));

    // Grazing angle (NdotL = 0): full normal offset along N, 2x depth bias.
    const core::math::Vec3 v3Grazing =
        render::ApplyShadowNormalOffsetBias(v3Pos, v3N, core::math::Vec3(1.0f, 0.0f, 0.0f), 0.05f);
    CHECK(v3Grazing.m_fY == Catch::Approx(v3Pos.m_fY + 0.05f));
    CHECK(render::ComputeShadowReceiverDepthBias(0.002f, 0.0f) == Catch::Approx(0.004f));

    // Intermediate angle (NdotL = 0.5): half normal offset, 1.5x depth bias.
    CHECK(render::ComputeShadowReceiverDepthBias(0.002f, 0.5f) == Catch::Approx(0.003f));
  }

  SECTION("Reverse-Z cleared map, umbra occlusion, out-of-frustum, and PCF 3x3 penumbra")
  {
    constexpr std::uint32_t kRes = 64u;
    std::vector<float> vctDepthMap(static_cast<std::size_t>(kRes) * kRes, render::kReverseZClearDepth);

    const core::math::Vec3 v3Receiver(0.0f, 0.0f, 0.0f);
    const core::math::Vec3 v3Normal(0.0f, 1.0f, 0.0f);
    const render::SGpuDirectionalShadowData oPcfSd = MakeShadowData(kRes, 0.0015f, 0.025f, true, true);
    const render::SGpuDirectionalShadowData oTapSd = MakeShadowData(kRes, 0.0015f, 0.025f, false, true);

    // Cleared Reverse-Z map (0.0 everywhere) -> fully lit.
    CHECK(render::EvaluateDirectionalShadowVisibility(oPcfSd, vctDepthMap.data(), v3Receiver, v3Normal, v3DirToLight) ==
          Catch::Approx(1.0f));

    // Disabled shadow data -> always fully lit.
    const render::SGpuDirectionalShadowData oDisabledSd = MakeShadowData(kRes, 0.0015f, 0.025f, true, false);
    CHECK(render::EvaluateDirectionalShadowVisibility(oDisabledSd, vctDepthMap.data(), v3Receiver, v3Normal,
                                                      v3DirToLight) == Catch::Approx(1.0f));

    // Rasterize a shadow caster block closer to the light (higher Reverse-Z depth) covering left half x < 32.
    const core::math::Vec3 v3UvReceiver = render::ProjectWorldToShadowUvDepth(
        m4LightVP, render::ApplyShadowNormalOffsetBias(v3Receiver, v3Normal, v3DirToLight, 0.025f));
    const float fOccluderDepth = std::min(v3UvReceiver.m_fZ + 0.15f, 0.99f);
    for (std::uint32_t y = 0u; y < kRes; ++y)
    {
      for (std::uint32_t x = 0u; x < kRes / 2u; ++x)
        vctDepthMap[static_cast<std::size_t>(y) * kRes + x] = fOccluderDepth;
    }

    // Deep inside occluded left half -> umbra (0.0) for both 1-tap and PCF 3x3.
    const core::math::Vec3 v3InShadow(-3.0f, 0.0f, 0.0f);
    CHECK(render::EvaluateDirectionalShadowVisibility(oTapSd, vctDepthMap.data(), v3InShadow, v3Normal, v3DirToLight) ==
          Catch::Approx(0.0f));
    CHECK(render::EvaluateDirectionalShadowVisibility(oPcfSd, vctDepthMap.data(), v3InShadow, v3Normal, v3DirToLight) ==
          Catch::Approx(0.0f));

    // Deep inside lit right half -> fully lit (1.0) for both 1-tap and PCF 3x3.
    const core::math::Vec3 v3Lit(+3.0f, 0.0f, 0.0f);
    CHECK(render::EvaluateDirectionalShadowVisibility(oTapSd, vctDepthMap.data(), v3Lit, v3Normal, v3DirToLight) ==
          Catch::Approx(1.0f));
    CHECK(render::EvaluateDirectionalShadowVisibility(oPcfSd, vctDepthMap.data(), v3Lit, v3Normal, v3DirToLight) ==
          Catch::Approx(1.0f));

    // Right on the shadow boundary (u = 0.5): 1-tap is binary (0 or 1), PCF 3x3 produces smooth fractional penumbra.
    const float fVis1Tap =
        render::EvaluateDirectionalShadowVisibility(oTapSd, vctDepthMap.data(), v3Receiver, v3Normal, v3DirToLight);
    const float fVisPcf =
        render::EvaluateDirectionalShadowVisibility(oPcfSd, vctDepthMap.data(), v3Receiver, v3Normal, v3DirToLight);
    CHECK((fVis1Tap == Catch::Approx(0.0f) || fVis1Tap == Catch::Approx(1.0f)));
    CHECK(fVisPcf > 0.0f);
    CHECK(fVisPcf < 1.0f);
    // 3x3 kernel straddling a vertical half-plane edge has 3 occluded + 6 lit (or 6 occluded + 3 lit) taps.
    CHECK((fVisPcf == Catch::Approx(3.0f / 9.0f).margin(1e-4f) ||
           fVisPcf == Catch::Approx(6.0f / 9.0f).margin(1e-4f)));

    // Point far outside the orthographic shadow frustum -> deterministically lit (1.0).
    const core::math::Vec3 v3OutOfFrustum(100.0f, 0.0f, 0.0f);
    CHECK(render::EvaluateDirectionalShadowVisibility(oPcfSd, vctDepthMap.data(), v3OutOfFrustum, v3Normal,
                                                      v3DirToLight) == Catch::Approx(1.0f));
  }

  SECTION("Normal offset + depth bias prevents self-shadowing acne on a sloped surface without losing real shadows")
  {
    constexpr std::uint32_t kRes = 64u;
    std::vector<float> vctDepthMap(static_cast<std::size_t>(kRes) * kRes, render::kReverseZClearDepth);

    // Sloped receiver plane: y = 0.5 * z, normal = normalize(0, 1, -0.5) (grazing relative to light at (0, 0.707, 0.707)).
    const core::math::Vec3 v3SlopeN = core::math::Vec3(0.0f, 1.0f, -0.5f).Normalize();
    const core::math::Vec3 v3PointOnSlope(0.0f, 0.0f, 0.0f);
    const core::math::Vec3 v3UvCenter = render::ProjectWorldToShadowUvDepth(m4LightVP, v3PointOnSlope);

    // Simulate shadow map rasterization of the sloped surface itself: texels adjacent along light-space slope
    // have slightly higher Reverse-Z depth (+0.0008 quantization/slope delta) than the exact receiver center.
    for (std::uint32_t y = 0u; y < kRes; ++y)
    {
      for (std::uint32_t x = 0u; x < kRes; ++x)
        vctDepthMap[static_cast<std::size_t>(y) * kRes + x] = v3UvCenter.m_fZ + 0.0008f;
    }

    // With ZERO bias, the sloped surface suffers self-shadowing (shadow acne: visibility == 0.0).
    const render::SGpuDirectionalShadowData oZeroBiasSd = MakeShadowData(kRes, 0.0f, 0.0f, true, true);
    CHECK(render::EvaluateDirectionalShadowVisibility(oZeroBiasSd, vctDepthMap.data(), v3PointOnSlope, v3SlopeN,
                                                      v3DirToLight) == Catch::Approx(0.0f));

    // With default normal offset bias + receiver depth bias, shadow acne is completely eliminated (visibility == 1.0).
    const render::SGpuDirectionalShadowData oBiasedSd = MakeShadowData(kRes, 0.0015f, 0.025f, true, true);
    CHECK(render::EvaluateDirectionalShadowVisibility(oBiasedSd, vctDepthMap.data(), v3PointOnSlope, v3SlopeN,
                                                      v3DirToLight) == Catch::Approx(1.0f));

    // Meanwhile, a real upstream occluder 2 meters closer to the light still casts a clean full shadow (0.0).
    const core::math::Vec3 v3UpstreamCaster = v3PointOnSlope + v3DirToLight * 2.0f;
    const core::math::Vec3 v3UvCaster = render::ProjectWorldToShadowUvDepth(m4LightVP, v3UpstreamCaster);
    std::fill(vctDepthMap.begin(), vctDepthMap.end(), v3UvCaster.m_fZ);
    CHECK(render::EvaluateDirectionalShadowVisibility(oBiasedSd, vctDepthMap.data(), v3PointOnSlope, v3SlopeN,
                                                      v3DirToLight) == Catch::Approx(0.0f));
  }

  SECTION("EvaluatePbrSceneLighting attenuates only directional light by shadow visibility, keeping point + ambient")
  {
    render::SGpuLightSceneData oScene = render::MakeDefaultPbrLightScene();
    REQUIRE(render::AddPointLight(oScene, core::math::Vec3(0.0f, 2.0f, 0.0f), 10.0f,
                                  core::math::Vec3(0.2f, 0.4f, 1.0f), 8.0f));

    const core::math::Vec3 v3Pos(0.0f, 0.0f, 0.0f);
    const core::math::Vec3 v3N(0.0f, 1.0f, 0.0f);
    const core::math::Vec3 v3V(0.0f, 1.0f, 0.0f);
    const core::math::Vec3 v3Albedo(0.8f, 0.8f, 0.8f);

    const core::math::Vec3 v3Lit =
        render::EvaluatePbrSceneLighting(oScene, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f, 1.0f);
    const core::math::Vec3 v3Half =
        render::EvaluatePbrSceneLighting(oScene, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f, 0.5f);
    const core::math::Vec3 v3Shadowed =
        render::EvaluatePbrSceneLighting(oScene, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f, 0.0f);

    // Shadowed must be strictly darker than lit, yet still non-zero due to point light + ambient.
    CHECK(v3Shadowed.m_fX < v3Lit.m_fX);
    CHECK(v3Shadowed.m_fY < v3Lit.m_fY);
    CHECK(v3Shadowed.m_fZ < v3Lit.m_fZ);
    CHECK(v3Shadowed.m_fZ > 0.0f);

    // 50% shadow visibility must be the exact midpoint between 0% and 100% directional visibility.
    CHECK(v3Half.m_fX == Catch::Approx(0.5f * (v3Lit.m_fX + v3Shadowed.m_fX)).margin(1e-5f));
    CHECK(v3Half.m_fY == Catch::Approx(0.5f * (v3Lit.m_fY + v3Shadowed.m_fY)).margin(1e-5f));
    CHECK(v3Half.m_fZ == Catch::Approx(0.5f * (v3Lit.m_fZ + v3Shadowed.m_fZ)).margin(1e-5f));

    // When directional light is disabled, shadow visibility has zero effect.
    render::SGpuLightSceneData oNoDirScene = oScene;
    oNoDirScene.m_uFlags &= ~render::kGpuLightSceneDirectionalEnabledBit;
    const core::math::Vec3 v3NoDir =
        render::EvaluatePbrSceneLighting(oNoDirScene, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f, 1.0f);
    CHECK(v3Shadowed.m_fX == Catch::Approx(v3NoDir.m_fX).margin(1e-5f));
    CHECK(v3Shadowed.m_fY == Catch::Approx(v3NoDir.m_fY).margin(1e-5f));
    CHECK(v3Shadowed.m_fZ == Catch::Approx(v3NoDir.m_fZ).margin(1e-5f));
  }
}

TEST_CASE("Shadow depth and PBR shadow-sampling shader source parity (Vulkan GLSL + Metal MSL)",
          "[render][shadow][shaders]")
{
  auto ReadAll = [](const std::filesystem::path &oPath) -> std::string {
    std::ifstream oFile(oPath);
    if (!oFile.is_open())
      return {};
    std::ostringstream oSs;
    oSs << oFile.rdbuf();
    return oSs.str();
  };

  if (std::filesystem::exists("assets/shaders"))
  {
    CHECK(std::filesystem::exists("assets/shaders/shadow_depth.vert"));
    CHECK(std::filesystem::exists("assets/shaders/shadow_depth.metal"));

    const std::string sPbrFrag = ReadAll("assets/shaders/pbr.frag");
    REQUIRE_FALSE(sPbrFrag.empty());
    CHECK(sPbrFrag.find("binding = 3") != std::string::npos);
    CHECK(sPbrFrag.find("GpuDirectionalShadowData") != std::string::npos);
    CHECK(sPbrFrag.find("SampleDirectionalShadow") != std::string::npos);
    CHECK(sPbrFrag.find("SHADOW_PCF3X3_BIT") != std::string::npos);
    CHECK(sPbrFrag.find("textureLod") != std::string::npos);
    CHECK(sPbrFrag.find("normalOffsetBias") != std::string::npos);

    const std::string sPbrMetal = ReadAll("assets/shaders/pbr.metal");
    REQUIRE_FALSE(sPbrMetal.empty());
    CHECK(sPbrMetal.find("buffer(4)") != std::string::npos);
    CHECK(sPbrMetal.find("GpuDirectionalShadowData") != std::string::npos);
    CHECK(sPbrMetal.find("SampleDirectionalShadow") != std::string::npos);
    CHECK(sPbrMetal.find("kShadowPcf3x3Bit") != std::string::npos);
    CHECK(sPbrMetal.find("level(0.0f)") != std::string::npos);
    CHECK(sPbrMetal.find("fNormalOffsetBias") != std::string::npos);
    CHECK(sPbrMetal.find("texture(5)") != std::string::npos);
    CHECK(sPbrMetal.find("sampler(5)") != std::string::npos);
  }
}
