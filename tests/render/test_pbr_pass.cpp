#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/MaterialAsset.h"
#include "core/math/Mat4.h"
#include "core/math/Vec3.h"
#include "render/MaterialBindlessSystem.h"
#include "render/PbrPass.h"
#include "render/PbrSphereDemo.h"
#include "render/PbrTypes.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace
{
  [[nodiscard]] bool IsFiniteVec3(const core::math::Vec3 &v) noexcept
  {
    return std::isfinite(v.m_fX) && std::isfinite(v.m_fY) && std::isfinite(v.m_fZ);
  }

  // Forwarding spy device over CHeadlessDevice to verify exact RHI storage bindings,
  // SSBO byte payloads, push constants, and draw counts without requiring a GPU window.
  class CPbrRecordingDevice final : public render::IRenderDevice
  {
  public:
    CPbrRecordingDevice() : m_spInner(render::CreateHeadlessDevice())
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
      m_vctBoundSlots.clear();
      m_vctPushConstants.clear();
      m_vctDrawCalls.clear();
      m_vctBoundPipelines.clear();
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
    render::Texture CreateDepthTexture(const render::SDepthTextureDesc &oDesc) override
    {
      return m_spInner->CreateDepthTexture(oDesc);
    }
    void DestroyTexture(render::Texture oTex) override
    {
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
      m_sLastVertShader = sVert;
      m_sLastFragShader = sFrag;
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
      const render::RingAllocation oAlloc = m_spInner->RingAllocate(oBuf, uSize, uAlign);
      if (oAlloc)
        m_dctLastRingPtr[oBuf.id] = oAlloc;
      return oAlloc;
    }
    render::Pipeline3D CreatePipeline3D(const render::PipelineDesc3D &oDesc) override
    {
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
      m_vctBoundPipelines.push_back(oPipe.id);
      m_spInner->BindPipeline3D(oPipe);
    }
    void BindStorageBuffer(std::uint32_t uSlot, const render::BufferRange &oRange) override
    {
      m_vctBoundSlots.push_back({uSlot, oRange});
      if (uSlot == render::kPbrMaterialStorageSlot)
      {
        const auto it = m_dctLastRingPtr.find(oRange.buffer.id);
        if (it != m_dctLastRingPtr.end() && it->second.pData != nullptr)
        {
          const std::size_t uCount = oRange.size / sizeof(render::SGpuMaterialData);
          m_vctCapturedMaterials.resize(uCount);
          if (uCount > 0u)
            std::memcpy(m_vctCapturedMaterials.data(), it->second.pData, uCount * sizeof(render::SGpuMaterialData));
        }
      }
      else if (uSlot == render::kPbrLightStorageSlot)
      {
        const auto it = m_dctLastRingPtr.find(oRange.buffer.id);
        if (it != m_dctLastRingPtr.end() && it->second.pData != nullptr &&
            oRange.size >= sizeof(render::SGpuLightSceneData))
        {
          std::memcpy(&m_oCapturedLightScene, it->second.pData, sizeof(render::SGpuLightSceneData));
          m_bCapturedLightScene = true;
        }
      }
      m_spInner->BindStorageBuffer(uSlot, oRange);
    }
    void SetPushConstants(const void *pData, std::uint32_t uSize) override
    {
      if (pData != nullptr && uSize == sizeof(render::SPbrPushConstants))
      {
        render::SPbrPushConstants oPush{};
        std::memcpy(&oPush, pData, sizeof(render::SPbrPushConstants));
        m_vctPushConstants.push_back(oPush);
      }
      m_spInner->SetPushConstants(pData, uSize);
    }
    void DrawIndexed(const render::DrawIndexedDesc &oDesc) override
    {
      m_vctDrawCalls.push_back(oDesc);
      m_spInner->DrawIndexed(oDesc);
    }
    void BindTexture3D(std::uint32_t uSlot, render::Texture oTexture) override
    {
      m_vctBoundTextures.push_back({uSlot, oTexture});
      m_spInner->BindTexture3D(uSlot, oTexture);
    }
    bool SupportsBindless() const override
    {
      return m_bForceNoBindless ? false : m_spInner->SupportsBindless();
    }
    std::uint32_t GetBindlessTextureCapacity() const override
    {
      return m_bForceNoBindless ? 0u : m_spInner->GetBindlessTextureCapacity();
    }
    std::uint32_t GetBindlessTextureIndex(render::Texture oTex) const override
    {
      return m_bForceNoBindless ? render::kInvalidBindlessIndex : m_spInner->GetBindlessTextureIndex(oTex);
    }
    void EmitRenderGraphBarriers(const render::RGBarrierDesc *pB, std::uint32_t uC) override
    {
      m_spInner->EmitRenderGraphBarriers(pB, uC);
    }
    bool BeginRenderGraphPass(const render::RGRenderPassDesc &oDesc) override
    {
      return m_spInner->BeginRenderGraphPass(oDesc);
    }
    void EndRenderGraphPass() override
    {
      m_spInner->EndRenderGraphPass();
    }
    void *NativeWindow() const override
    {
      return m_spInner->NativeWindow();
    }

    struct SBoundSlotRecord
    {
      std::uint32_t m_uSlot = 0u;
      render::BufferRange m_oRange{};
    };

    struct SBoundTextureRecord
    {
      std::uint32_t m_uSlot = 0u;
      render::Texture m_oTexture{};
    };

    std::unique_ptr<render::IRenderDevice> m_spInner;
    std::unordered_map<std::uint64_t, render::RingAllocation> m_dctLastRingPtr;
    std::vector<SBoundSlotRecord> m_vctBoundSlots;
    std::vector<SBoundTextureRecord> m_vctBoundTextures;
    std::vector<render::SPbrPushConstants> m_vctPushConstants;
    std::vector<render::DrawIndexedDesc> m_vctDrawCalls;
    std::vector<std::uint64_t> m_vctBoundPipelines;
    std::vector<render::SGpuMaterialData> m_vctCapturedMaterials;
    render::SGpuLightSceneData m_oCapturedLightScene{};
    bool m_bCapturedLightScene = false;
    bool m_bForceNoBindless = false;
    std::string m_sLastVertShader;
    std::string m_sLastFragShader;
  };
} // namespace

TEST_CASE("PBR std430 and alignas(16) GPU layouts match GLSL/MSL contracts", "[render][pbr][layout]")
{
  // Storage buffer slot reservation contract.
  STATIC_REQUIRE(render::kPbrInstanceStorageSlot == 0u);
  STATIC_REQUIRE(render::kPbrMaterialStorageSlot == 1u);
  STATIC_REQUIRE(render::kPbrLightStorageSlot == 2u);
  STATIC_REQUIRE(render::kPbrReservedStorageSlot == 3u);
  STATIC_REQUIRE(render::kPbrMaxPointLights == 64u);

  // Material SSBO element layout (80 bytes, 16-byte aligned).
  STATIC_REQUIRE(sizeof(render::SGpuMaterialData) == 80u);
  STATIC_REQUIRE(alignof(render::SGpuMaterialData) == 16u);
  STATIC_REQUIRE(offsetof(render::SGpuMaterialData, m_afAlbedoFactor) == 0u);
  STATIC_REQUIRE(offsetof(render::SGpuMaterialData, m_afEmissiveFactor) == 16u);
  STATIC_REQUIRE(offsetof(render::SGpuMaterialData, m_fMetallicFactor) == 28u);
  STATIC_REQUIRE(offsetof(render::SGpuMaterialData, m_fRoughnessFactor) == 32u);
  STATIC_REQUIRE(offsetof(render::SGpuMaterialData, m_uAlbedoTexIndex) == 48u);
  STATIC_REQUIRE(offsetof(render::SGpuMaterialData, m_uEmissiveTexIndex) == 64u);

  // Push constants (96 bytes <= 128-byte RHI cap, including F5-02 skinning slice).
  STATIC_REQUIRE(sizeof(render::SPbrPushConstants) == 96u);
  STATIC_REQUIRE(alignof(render::SPbrPushConstants) == 16u);
  STATIC_REQUIRE(offsetof(render::SPbrPushConstants, m_afViewProj) == 0u);
  STATIC_REQUIRE(offsetof(render::SPbrPushConstants, m_afCameraPos) == 64u);
  STATIC_REQUIRE(offsetof(render::SPbrPushConstants, m_uMaterialIndex) == 76u);
  STATIC_REQUIRE(offsetof(render::SPbrPushConstants, m_uSkinningOffset) == 80u);
  STATIC_REQUIRE(offsetof(render::SPbrPushConstants, m_uSkinningJointCount) == 84u);

  // Light Scene SSBO layout (F3-01 directional + F3-02 64 point lights).
  STATIC_REQUIRE(sizeof(render::SGpuDirectionalLight) == 32u);
  STATIC_REQUIRE(sizeof(render::SGpuPointLight) == 32u);
  STATIC_REQUIRE(sizeof(render::SGpuLightSceneData) == 2112u);
  STATIC_REQUIRE(alignof(render::SGpuLightSceneData) == 16u);
  STATIC_REQUIRE(offsetof(render::SGpuLightSceneData, m_oDirectionalLight) == 0u);
  STATIC_REQUIRE(offsetof(render::SGpuLightSceneData, m_afAmbientColorIntensity) == 32u);
  STATIC_REQUIRE(offsetof(render::SGpuLightSceneData, m_uPointLightCount) == 48u);
  STATIC_REQUIRE(offsetof(render::SGpuLightSceneData, m_uFlags) == 52u);
  STATIC_REQUIRE(offsetof(render::SGpuLightSceneData, m_aPointLights) == 64u);

  // Default light scene helper.
  render::SGpuLightSceneData oScene = render::MakeDefaultPbrLightScene();
  REQUIRE(oScene.m_uPointLightCount == 0u);
  REQUIRE((oScene.m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) != 0u);
  const core::math::Vec3 v3Dir(oScene.m_oDirectionalLight.m_afDirectionIntensity[0],
                               oScene.m_oDirectionalLight.m_afDirectionIntensity[1],
                               oScene.m_oDirectionalLight.m_afDirectionIntensity[2]);
  REQUIRE(v3Dir.Length() == Catch::Approx(1.0f).margin(1e-5f));
  REQUIRE(oScene.m_oDirectionalLight.m_afDirectionIntensity[3] > 0.0f);

  // Zero-vector directional light falls back safely to +Y and clamps negative intensity.
  render::SetDirectionalLight(oScene, core::math::Vec3::Zero(), core::math::Vec3(1.0f, 0.5f, 0.25f), -5.0f, false);
  REQUIRE(oScene.m_oDirectionalLight.m_afDirectionIntensity[0] == Catch::Approx(0.0f));
  REQUIRE(oScene.m_oDirectionalLight.m_afDirectionIntensity[1] == Catch::Approx(1.0f));
  REQUIRE(oScene.m_oDirectionalLight.m_afDirectionIntensity[2] == Catch::Approx(0.0f));
  REQUIRE(oScene.m_oDirectionalLight.m_afDirectionIntensity[3] == Catch::Approx(0.0f));
  REQUIRE((oScene.m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) == 0u);
}

TEST_CASE("Cook-Torrance PBR BRDF terms satisfy physical properties and stability", "[render][pbr][brdf]")
{
  SECTION("GGX NDF peak decreases as roughness increases")
  {
    const float fSmoothPeak = render::DistributionGGX(1.0f, 0.1f);
    const float fMidPeak = render::DistributionGGX(1.0f, 0.5f);
    const float fRoughPeak = render::DistributionGGX(1.0f, 0.95f);
    REQUIRE(std::isfinite(fSmoothPeak));
    REQUIRE(fSmoothPeak > fMidPeak);
    REQUIRE(fMidPeak > fRoughPeak);
    REQUIRE(fRoughPeak > 0.0f);

    // Clamping at roughness = 0 avoids NaN/Inf.
    const float fZeroR = render::DistributionGGX(1.0f, 0.0f);
    REQUIRE(std::isfinite(fZeroR));
    REQUIRE(fZeroR > 0.0f);
  }

  SECTION("Schlick-Fresnel matches F0 at normal incidence and approaches 1 at grazing")
  {
    const core::math::Vec3 v3F0(0.04f, 0.04f, 0.04f);
    const core::math::Vec3 v3Normal = render::FresnelSchlick(1.0f, v3F0);
    const core::math::Vec3 v3Grazing = render::FresnelSchlick(0.0f, v3F0);
    REQUIRE(v3Normal.m_fX == Catch::Approx(0.04f).margin(1e-5f));
    REQUIRE(v3Grazing.m_fX == Catch::Approx(1.0f).margin(1e-5f));
    REQUIRE(v3Grazing.m_fY == Catch::Approx(1.0f).margin(1e-5f));
    REQUIRE(v3Grazing.m_fZ == Catch::Approx(1.0f).margin(1e-5f));
  }

  SECTION("Smith geometry stays within [0, 1] and vanishes at grazing")
  {
    const float fGFull = render::GeometrySmith(1.0f, 1.0f, 0.5f);
    const float fGMid = render::GeometrySmith(0.5f, 0.5f, 0.5f);
    const float fGZero = render::GeometrySmith(0.5f, 0.0f, 0.5f);
    REQUIRE(fGFull > 0.0f);
    REQUIRE(fGFull <= 1.0f);
    REQUIRE(fGMid > 0.0f);
    REQUIRE(fGMid < fGFull);
    REQUIRE(fGZero == Catch::Approx(0.0f));
  }

  SECTION("Metallic vs dielectric and roughness response to directional light")
  {
    const core::math::Vec3 v3N(0.0f, 1.0f, 0.0f);
    const core::math::Vec3 v3V(0.0f, 1.0f, 0.0f);
    const core::math::Vec3 v3L(0.0f, 1.0f, 0.0f);
    const core::math::Vec3 v3Radiance(3.0f, 3.0f, 3.0f);
    const core::math::Vec3 v3GoldAlbedo(1.0f, 0.78f, 0.34f);

    // Smooth gold produces a much stronger specular highlight than rough gold at half-vector alignment.
    const core::math::Vec3 v3SmoothGold =
        render::EvaluatePbrDirectBRDF(v3N, v3V, v3L, v3Radiance, v3GoldAlbedo, 1.0f, 0.12f);
    const core::math::Vec3 v3RoughGold =
        render::EvaluatePbrDirectBRDF(v3N, v3V, v3L, v3Radiance, v3GoldAlbedo, 1.0f, 0.90f);
    REQUIRE(IsFiniteVec3(v3SmoothGold));
    REQUIRE(IsFiniteVec3(v3RoughGold));
    REQUIRE(v3SmoothGold.m_fX > v3RoughGold.m_fX * 5.0f);
    // Metallic reflection tints specular by gold albedo (R > G > B).
    REQUIRE(v3SmoothGold.m_fX > v3SmoothGold.m_fY);
    REQUIRE(v3SmoothGold.m_fY > v3SmoothGold.m_fZ);

    // Dielectric off-peak (diffuse dominated) vs metal off-peak: dielectric retains strong diffuse.
    const core::math::Vec3 v3LOff = core::math::Vec3(0.8f, 0.6f, 0.0f).Normalize();
    const core::math::Vec3 v3VOff = core::math::Vec3(-0.2f, 0.98f, 0.0f).Normalize();
    const core::math::Vec3 v3Dielectric =
        render::EvaluatePbrDirectBRDF(v3N, v3VOff, v3LOff, v3Radiance, core::math::Vec3(0.9f, 0.9f, 0.9f), 0.0f, 0.8f);
    const core::math::Vec3 v3Metal =
        render::EvaluatePbrDirectBRDF(v3N, v3VOff, v3LOff, v3Radiance, core::math::Vec3(0.9f, 0.9f, 0.9f), 1.0f, 0.8f);
    REQUIRE(v3Dielectric.m_fX > v3Metal.m_fX);

    // Back-lit surface receives zero direct radiance.
    const core::math::Vec3 v3BackLit =
        render::EvaluatePbrDirectBRDF(v3N, v3V, core::math::Vec3(0.0f, -1.0f, 0.0f), v3Radiance, v3GoldAlbedo, 0.0f, 0.5f);
    REQUIRE(v3BackLit.m_fX == Catch::Approx(0.0f));
    REQUIRE(v3BackLit.m_fY == Catch::Approx(0.0f));
    REQUIRE(v3BackLit.m_fZ == Catch::Approx(0.0f));

    // Edge cases: NdotV == 0, roughness == 0 -> finite non-NaN.
    const core::math::Vec3 v3Edge = render::EvaluatePbrDirectBRDF(
        v3N, core::math::Vec3(1.0f, 0.0f, 0.0f), v3L, v3Radiance, v3GoldAlbedo, 1.0f, 0.0f);
    REQUIRE(IsFiniteVec3(v3Edge));

    // Tone mapping + gamma remain bounded in [0, 1].
    const core::math::Vec3 v3Mapped = render::LinearToSrgb(render::ToneMapACES(v3SmoothGold));
    REQUIRE(IsFiniteVec3(v3Mapped));
    REQUIRE(v3Mapped.m_fX >= 0.0f);
    REQUIRE(v3Mapped.m_fX <= 1.0f);
  }
}

TEST_CASE("GenerateUvSphereMesh builds a valid Right-Handed CCW sphere with orthonormal tangents", "[render][pbr][mesh]")
{
  const float fRadius = 1.25f;
  const assets::MeshAsset oSphere = render::GenerateUvSphereMesh(fRadius, 24u, 12u);

  REQUIRE(!oSphere.IsEmpty());
  REQUIRE(oSphere.VertexCount() == (24u + 1u) * (12u + 1u));
  REQUIRE(oSphere.IndexCount() == 24u * 12u * 6u);
  REQUIRE(oSphere.m_oLocalBounds.IsValid());
  REQUIRE(oSphere.m_oLocalBounds.m_v3Max.m_fY == Catch::Approx(fRadius).margin(1e-3f));
  REQUIRE(oSphere.m_oLocalBounds.m_v3Min.m_fY == Catch::Approx(-fRadius).margin(1e-3f));

  for (const assets::MeshVertex &rVtx : oSphere.m_vctVertices)
  {
    REQUIRE(rVtx.m_v3Position.Length() == Catch::Approx(fRadius).margin(1e-4f));
    REQUIRE(rVtx.m_v3Normal.Length() == Catch::Approx(1.0f).margin(1e-4f));

    const core::math::Vec3 v3T(rVtx.m_v4Tangent.m_fX, rVtx.m_v4Tangent.m_fY, rVtx.m_v4Tangent.m_fZ);
    REQUIRE(v3T.Length() == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(std::abs(core::math::Dot(rVtx.m_v3Normal, v3T)) < 1e-4f);
    REQUIRE(rVtx.m_v4Tangent.m_fW == Catch::Approx(1.0f));
  }

  // Verify outward-facing CCW winding on non-degenerate equatorial triangles.
  std::uint32_t uOutwardCount = 0u;
  std::uint32_t uChecked = 0u;
  for (std::size_t i = 0u; i + 2u < oSphere.m_vctIndices.size(); i += 3u)
  {
    const auto &v0 = oSphere.m_vctVertices[oSphere.m_vctIndices[i + 0u]];
    const auto &v1 = oSphere.m_vctVertices[oSphere.m_vctIndices[i + 1u]];
    const auto &v2 = oSphere.m_vctVertices[oSphere.m_vctIndices[i + 2u]];
    const core::math::Vec3 v3FaceNormal =
        core::math::Cross(v1.m_v3Position - v0.m_v3Position, v2.m_v3Position - v0.m_v3Position);
    if (v3FaceNormal.LengthSquared() > 1e-8f)
    {
      ++uChecked;
      const core::math::Vec3 v3AvgNormal = (v0.m_v3Normal + v1.m_v3Normal + v2.m_v3Normal);
      if (core::math::Dot(v3FaceNormal, v3AvgNormal) > 0.0f)
        ++uOutwardCount;
    }
  }
  REQUIRE(uChecked > 0u);
  REQUIRE(uOutwardCount == uChecked);
}

TEST_CASE("CPbrPass binds material/light SSBOs and executes multi-material draws via RenderGraph", "[render][pbr][pass]")
{
  CPbrRecordingDevice oDevice;
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(oDevice.Initialize(oWin));

  render::CPbrPass oPass;
  std::string sError;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Metal, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oDevice.m_sLastVertShader == "assets/shaders/pbr_skinned.metal");

  const assets::MeshAsset oSphere = render::GenerateUvSphereMesh(0.5f, 16u, 8u);
  render::BufferDesc oVbDesc{static_cast<std::uint32_t>(oSphere.m_vctVertices.size() * sizeof(assets::MeshVertex)),
                              render::BufferUsage::Vertex, false, oSphere.m_vctVertices.data()};
  render::BufferDesc oIbDesc{static_cast<std::uint32_t>(oSphere.m_vctIndices.size() * sizeof(std::uint32_t)),
                              render::BufferUsage::Index, false, oSphere.m_vctIndices.data()};
  const render::Buffer oVb = oDevice.CreateBuffer(oVbDesc);
  const render::Buffer oIb = oDevice.CreateBuffer(oIbDesc);
  REQUIRE(static_cast<bool>(oVb));
  REQUIRE(static_cast<bool>(oIb));

  render::SGpuMaterialData oMat0{};
  oMat0.m_afAlbedoFactor[0] = 0.9f;
  oMat0.m_fMetallicFactor = 0.0f;
  oMat0.m_fRoughnessFactor = 0.8f;

  render::SGpuMaterialData oMat1{};
  oMat1.m_afAlbedoFactor[0] = 0.95f;
  oMat1.m_afAlbedoFactor[1] = 0.58f;
  oMat1.m_afAlbedoFactor[2] = 0.42f;
  oMat1.m_fMetallicFactor = 0.9f;
  oMat1.m_fRoughnessFactor = 0.25f;

  render::SGpuLightSceneData oLightScene = render::MakeDefaultPbrLightScene();
  render::SetDirectionalLight(oLightScene, core::math::Vec3(0.0f, 1.0f, 1.0f), core::math::Vec3(1.0f, 0.95f, 0.9f),
                              2.5f, true);

  render::CRenderGraph oGraph;
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));

  oPass.BeginPass(oLightScene, core::math::Mat4::Identity(), core::math::Vec3(0.0f, 0.0f, 5.0f));
  const std::uint32_t uIdx0 = oPass.AddMaterial(oMat0);
  const std::uint32_t uIdx1 = oPass.AddMaterial(oMat1);
  REQUIRE(uIdx0 == 0u);
  REQUIRE(uIdx1 == 1u);

  render::SPbrDrawItem oDraw0{};
  oDraw0.m_oVertices = {oVb, 0u, oVb.size};
  oDraw0.m_oIndices = {oIb, 0u, oIb.size};
  oDraw0.m_uIndexCount = oSphere.IndexCount();
  oDraw0.m_m4WorldMatrix = core::math::Mat4::Translate(core::math::Vec3(-1.5f, 0.0f, 0.0f));
  oDraw0.m_uMaterialIndex = uIdx0;
  oDraw0.m_eAlphaMode = assets::EMaterialAlphaMode::Opaque;
  oDraw0.m_bDoubleSided = false;

  render::SPbrDrawItem oDraw1 = oDraw0;
  oDraw1.m_m4WorldMatrix = core::math::Mat4::Translate(core::math::Vec3(1.5f, 0.0f, 0.0f));
  oDraw1.m_uMaterialIndex = uIdx1;
  oDraw1.m_eAlphaMode = assets::EMaterialAlphaMode::Blend;
  oDraw1.m_bDoubleSided = true;

  REQUIRE(oPass.SubmitDraw(oDraw0));
  REQUIRE(oPass.SubmitDraw(oDraw1));

  oGraph.Reset();
  const render::RGResourceHandle hColor =
      oGraph.ImportBackbuffer("Backbuffer", render::EResourceState::Present, render::EResourceState::Present);
  const render::RGResourceHandle hDepth =
      oGraph.ImportDepthTexture("MainDepth", {}, render::EResourceState::Undefined, render::EResourceState::Undefined);
  oPass.AddToRenderGraph(oGraph, hColor, hDepth);

  REQUIRE(oGraph.Compile());
  REQUIRE(oGraph.Execute(oDevice));
  oDevice.EndFrame();

  REQUIRE(oPass.GetLastFrameDrawCount() == 2u);
  REQUIRE(oDevice.m_vctDrawCalls.size() == 2u);
  REQUIRE(oDevice.m_vctPushConstants.size() == 2u);
  REQUIRE(oDevice.m_vctPushConstants[0].m_uMaterialIndex == 0u);
  REQUIRE(oDevice.m_vctPushConstants[1].m_uMaterialIndex == 1u);

  // Two distinct pipeline variants should have been bound (OpaqueBackCull vs BlendDoubleSided).
  REQUIRE(oDevice.m_vctBoundPipelines.size() == 2u);
  REQUIRE(oDevice.m_vctBoundPipelines[0] != oDevice.m_vctBoundPipelines[1]);

  // Verify captured Material SSBO payload (slot 1) and LightScene SSBO payload (slot 2).
  REQUIRE(oDevice.m_vctCapturedMaterials.size() == 2u);
  REQUIRE(oDevice.m_vctCapturedMaterials[0].m_fMetallicFactor == Catch::Approx(0.0f));
  REQUIRE(oDevice.m_vctCapturedMaterials[0].m_fRoughnessFactor == Catch::Approx(0.8f));
  REQUIRE(oDevice.m_vctCapturedMaterials[1].m_fMetallicFactor == Catch::Approx(0.9f));
  REQUIRE(oDevice.m_vctCapturedMaterials[1].m_fRoughnessFactor == Catch::Approx(0.25f));

  REQUIRE(oDevice.m_bCapturedLightScene);
  REQUIRE(oDevice.m_oCapturedLightScene.m_uPointLightCount == 0u);
  REQUIRE(oDevice.m_oCapturedLightScene.m_oDirectionalLight.m_afDirectionIntensity[3] == Catch::Approx(2.5f));

  oDevice.DestroyBuffer(oIb);
  oDevice.DestroyBuffer(oVb);
  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE("CPbrSphereDemo loads distinct .mat assets and renders multiple frames headlessly", "[render][pbr][demo]")
{
  std::unique_ptr<render::IRenderDevice> spDevice = render::CreateHeadlessDevice();
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(spDevice->Initialize(oWin));

  // Locate repository assets directory regardless of test working directory.
  std::string sAssetRoot = "assets";
  if (!std::filesystem::exists(sAssetRoot + "/materials/copper.mat"))
  {
    if (std::filesystem::exists("../assets/materials/copper.mat"))
      sAssetRoot = "../assets";
    else if (std::filesystem::exists("../../assets/materials/copper.mat"))
      sAssetRoot = "../../assets";
  }

  render::CPbrSphereDemo oDemo;
  std::string sError;
  REQUIRE(oDemo.Initialize(*spDevice, render::Backend::Vulkan, sAssetRoot, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oDemo.IsInitialized());
  REQUIRE(oDemo.GetSphereCount() == 5u);

  for (int iFrame = 0; iFrame < 4; ++iFrame)
  {
    REQUIRE(spDevice->BeginFrame(render::Color{16, 20, 28, 255}));
    REQUIRE(oDemo.RenderFrame(*spDevice, 1.0f / 60.0f, nullptr));
    spDevice->EndFrame();
  }

  REQUIRE(oDemo.GetTotalDrawCount() == 4u * 6u);
  REQUIRE(oDemo.GetShadowPass().IsInitialized());
  REQUIRE(oDemo.GetShadowPass().IsShadowActive());
  REQUIRE(oDemo.GetShadowPass().GetLastFrameDrawCount() == 5u);
  REQUIRE(oDemo.GetPointLightCount() == 6u);
  REQUIRE(oDemo.GetLightScene().m_uPointLightCount == 6u);
  REQUIRE(oDemo.GetLightSyncStats().m_uActiveDirectionalLights == 1u);
  REQUIRE(oDemo.GetLightSyncStats().m_uUploadedPointLights == 6u);
  REQUIRE((oDemo.GetLightScene().m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) != 0u);

  oDemo.Shutdown(*spDevice);
  REQUIRE(!oDemo.IsInitialized());
  spDevice->Shutdown();
}

TEST_CASE("CPbrSphereDemo and CPbrPass support non-bindless fallback without overhead on Bindless", "[render][pbr][fallback]")
{
  std::string sAssetRoot = "assets";
  if (!std::filesystem::exists(sAssetRoot + "/materials/copper.mat"))
  {
    if (std::filesystem::exists("../assets/materials/copper.mat"))
      sAssetRoot = "../assets";
    else if (std::filesystem::exists("../../assets/materials/copper.mat"))
      sAssetRoot = "../../assets";
  }

  // 1. Bindless path must issue zero BindTexture3D calls.
  {
    CPbrRecordingDevice oBindlessDev;
    render::WindowDesc oWin{};
    oWin.width = 1280;
    oWin.height = 720;
    REQUIRE(oBindlessDev.Initialize(oWin));
    REQUIRE(oBindlessDev.SupportsBindless());

    render::CPbrSphereDemo oDemo;
    std::string sError;
    REQUIRE(oDemo.Initialize(oBindlessDev, render::Backend::Metal, sAssetRoot, &sError));
    REQUIRE(sError.empty());

    REQUIRE(oBindlessDev.BeginFrame(render::Color{16, 20, 28, 255}));
    REQUIRE(oDemo.RenderFrame(oBindlessDev, 1.0f / 60.0f, nullptr));
    oBindlessDev.EndFrame();

    REQUIRE(oBindlessDev.m_vctBoundTextures.empty());
    REQUIRE(oDemo.GetTotalDrawCount() == 6u);
    REQUIRE(oDemo.GetShadowPass().IsShadowActive());
    REQUIRE(oDemo.GetShadowPass().GetLastFrameDrawCount() == 5u);

    oDemo.Shutdown(oBindlessDev);
    oBindlessDev.Shutdown();
  }

  // 2. Non-bindless fallback path (e.g. Metal Tier 1 Intel GPU) binds slots 0..4 and deduplicates identical textures.
  {
    CPbrRecordingDevice oLegacyDev;
    oLegacyDev.m_bForceNoBindless = true;
    render::WindowDesc oWin{};
    oWin.width = 1280;
    oWin.height = 720;
    REQUIRE(oLegacyDev.Initialize(oWin));
    REQUIRE(!oLegacyDev.SupportsBindless());

    render::CPbrSphereDemo oDemo;
    std::string sError;
    REQUIRE(oDemo.Initialize(oLegacyDev, render::Backend::Metal, sAssetRoot, &sError));
    REQUIRE(sError.empty());
    REQUIRE(oDemo.IsInitialized());

    REQUIRE(oLegacyDev.BeginFrame(render::Color{16, 20, 28, 255}));
    REQUIRE(oDemo.RenderFrame(oLegacyDev, 1.0f / 60.0f, nullptr));
    oLegacyDev.EndFrame();

    REQUIRE(oDemo.GetTotalDrawCount() == 6u);
    REQUIRE(oDemo.GetShadowPass().IsShadowActive());
    REQUIRE(oDemo.GetShadowPass().GetLastFrameDrawCount() == 5u);
    // 5 shadow caster draws + 6 PBR draws (5 spheres + 1 ground plane).
    REQUIRE(oLegacyDev.m_vctDrawCalls.size() == 11u);
    // All 5 default sphere materials and the ground plane share the same 1x1 white/normal textures, so slots 0..4 bind once per frame,
    // plus slot 5 (kPbrMaterialTextureSlotCount) for the non-bindless directional shadow texture/fallback.
    REQUIRE(oLegacyDev.m_vctBoundTextures.size() == render::kPbrMaterialTextureSlotCount + 1u);
    REQUIRE(oLegacyDev.m_vctBoundTextures[0].m_uSlot == render::kPbrMaterialTextureSlotCount);
    REQUIRE(oLegacyDev.m_vctBoundTextures[0].m_oTexture.id != 0u);
    for (std::uint32_t uSlot = 0u; uSlot < render::kPbrMaterialTextureSlotCount; ++uSlot)
    {
      REQUIRE(oLegacyDev.m_vctBoundTextures[uSlot + 1u].m_uSlot == uSlot);
      REQUIRE(oLegacyDev.m_vctBoundTextures[uSlot + 1u].m_oTexture.id != 0u);
    }

    oDemo.Shutdown(oLegacyDev);
    oLegacyDev.Shutdown();
  }
}
