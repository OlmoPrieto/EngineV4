#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "core/math/Quat.h"
#include "core/math/Vec3.h"
#include "ecs/Registry.h"
#include "render/LightSyncSystem.h"
#include "render/PbrPass.h"
#include "render/PbrSphereDemo.h"
#include "render/PbrTypes.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "scene/Light.h"
#include "scene/SceneComponents.h"
#include "scene/SceneSerializer.h"
#include "scene/Transform.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{
  [[nodiscard]] bool IsFiniteVec3(const core::math::Vec3 &v) noexcept
  {
    return std::isfinite(v.m_fX) && std::isfinite(v.m_fY) && std::isfinite(v.m_fZ);
  }

  // Minimal forwarding spy device over CHeadlessDevice to capture the exact
  // SGpuLightSceneData SSBO payload bound at slot 2 during CPbrPass::Execute.
  class CLightCaptureDevice final : public render::IRenderDevice
  {
  public:
    CLightCaptureDevice() : m_spInner(render::CreateHeadlessDevice())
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
      m_bCapturedLightScene = false;
      m_uLightBindCount = 0u;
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
    void DrawRect(render::Rect r, render::Color c, float rad, float b) override
    {
      m_spInner->DrawRect(r, c, rad, b);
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
      return m_spInner->LoadShader(sVert, sFrag);
    }
    void DestroyShader(render::Shader s) override
    {
      m_spInner->DestroyShader(s);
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
      if (oAlloc && oBuf.id != 0u)
      {
        m_vctRingWrites.push_back({oBuf.id, oAlloc.offset, oAlloc.size, oAlloc.pData});
      }
      return oAlloc;
    }
    render::Pipeline3D CreatePipeline3D(const render::PipelineDesc3D &oDesc) override
    {
      return m_spInner->CreatePipeline3D(oDesc);
    }
    void DestroyPipeline3D(render::Pipeline3D p) override
    {
      m_spInner->DestroyPipeline3D(p);
    }
    bool BeginScene3D(render::Color oClear) override
    {
      return m_spInner->BeginScene3D(oClear);
    }
    void EndScene3D() override
    {
      m_spInner->EndScene3D();
    }
    void BindPipeline3D(render::Pipeline3D p) override
    {
      m_spInner->BindPipeline3D(p);
    }
    void SetPushConstants(const void *pData, std::uint32_t uSize) override
    {
      m_spInner->SetPushConstants(pData, uSize);
    }
    void BindStorageBuffer(std::uint32_t uSlot, const render::BufferRange &oRange) override
    {
      if (uSlot == render::kPbrLightStorageSlot && oRange.size >= sizeof(render::SGpuLightSceneData))
      {
        ++m_uLightBindCount;
        for (auto it = m_vctRingWrites.rbegin(); it != m_vctRingWrites.rend(); ++it)
        {
          if (it->m_uBufferId == oRange.buffer.id && it->m_uOffset == oRange.offset && it->m_pData != nullptr)
          {
            std::memcpy(&m_oCapturedLightScene, it->m_pData, sizeof(render::SGpuLightSceneData));
            m_bCapturedLightScene = true;
            break;
          }
        }
      }
      m_spInner->BindStorageBuffer(uSlot, oRange);
    }
    void DrawIndexed(const render::DrawIndexedDesc &oDesc) override
    {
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

    struct SRingWrite
    {
      std::uint64_t m_uBufferId = 0u;
      std::uint32_t m_uOffset = 0u;
      std::uint32_t m_uSize = 0u;
      void *m_pData = nullptr;
    };

    std::unique_ptr<render::IRenderDevice> m_spInner;
    std::vector<SRingWrite> m_vctRingWrites;
    render::SGpuLightSceneData m_oCapturedLightScene{};
    bool m_bCapturedLightScene = false;
    std::uint32_t m_uLightBindCount = 0u;
  };
} // namespace

TEST_CASE("scene::Light ECS registration, reflection, factories, and JSON serialization round-trip",
          "[scene][ecs][light]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);

  const ecs::ComponentDescriptor *pDesc = oRegistry.GetComponentDescriptor<scene::Light>();
  REQUIRE(pDesc != nullptr);
  REQUIRE(std::strcmp(pDesc->m_szName, "Light") == 0);
  REQUIRE(pDesc->m_uSize == sizeof(scene::Light));
  REQUIRE(pDesc->m_bIsTriviallyCopyable);
  REQUIRE(pDesc->FindField("m_v3Color") != nullptr);
  REQUIRE(pDesc->FindField("m_fIntensity") != nullptr);
  REQUIRE(pDesc->FindField("m_fRange") != nullptr);
  REQUIRE(pDesc->FindField("m_eType") != nullptr);
  REQUIRE(pDesc->FindField("m_bEnabled") != nullptr);
  REQUIRE(pDesc->FindField("m_bCastShadows") != nullptr);

  const ecs::Entity hSun = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hSun);
  oRegistry.Emplace<scene::Light>(
      hSun, scene::Light::MakeDirectional(core::math::Vec3(1.0f, 0.9f, 0.8f), 4.5f, true));

  const ecs::Entity hLamp = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hLamp);
  scene::Light oLamp = scene::Light::MakePoint(core::math::Vec3(0.2f, 0.6f, 1.0f), 18.0f, 12.5f, false);
  oLamp.m_bEnabled = false;
  oRegistry.Emplace<scene::Light>(hLamp, oLamp);

  std::string sJson;
  std::string sError;
  REQUIRE(scene::CSceneSerializer::SerializeToJsonString(oRegistry, sJson, {}, &sError));
  REQUIRE(sError.empty());

  ecs::CRegistry oLoadedRegistry;
  REQUIRE(scene::CSceneSerializer::DeserializeFromJsonString(sJson, oLoadedRegistry, {}, nullptr, &sError));
  REQUIRE(sError.empty());

  std::uint32_t uDirCount = 0u;
  std::uint32_t uPointCount = 0u;
  oLoadedRegistry.View<const scene::Light>().Each([&](ecs::Entity, const scene::Light &rLight) {
    if (rLight.m_eType == scene::ELightType::Directional)
    {
      ++uDirCount;
      REQUIRE(rLight.m_v3Color.m_fX == Catch::Approx(1.0f));
      REQUIRE(rLight.m_v3Color.m_fY == Catch::Approx(0.9f));
      REQUIRE(rLight.m_v3Color.m_fZ == Catch::Approx(0.8f));
      REQUIRE(rLight.m_fIntensity == Catch::Approx(4.5f));
      REQUIRE(rLight.m_bEnabled);
      REQUIRE(rLight.m_bCastShadows);
    }
    else
    {
      ++uPointCount;
      REQUIRE(rLight.m_eType == scene::ELightType::Point);
      REQUIRE(rLight.m_v3Color.m_fX == Catch::Approx(0.2f));
      REQUIRE(rLight.m_v3Color.m_fY == Catch::Approx(0.6f));
      REQUIRE(rLight.m_v3Color.m_fZ == Catch::Approx(1.0f));
      REQUIRE(rLight.m_fIntensity == Catch::Approx(18.0f));
      REQUIRE(rLight.m_fRange == Catch::Approx(12.5f));
      REQUIRE(!rLight.m_bEnabled);
      REQUIRE(!rLight.m_bCastShadows);
    }
  });
  REQUIRE(uDirCount == 1u);
  REQUIRE(uPointCount == 1u);
}

TEST_CASE("CLightSyncSystem handles zero lights, disabled lights, and non-finite sanitization",
          "[render][pbr][light][sync]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);

  render::SGpuLightSceneData oGpuScene = render::MakeDefaultPbrLightScene();
  render::SLightSyncConfig oConfig{};
  oConfig.m_v3AmbientColor = core::math::Vec3(0.25f, 0.30f, 0.35f);
  oConfig.m_fAmbientIntensity = 0.20f;

  // Empty registry -> directional disabled, 0 point lights, ambient preserved.
  const render::SLightSyncStats oEmptyStats =
      render::CLightSyncSystem::SyncFromRegistry(oRegistry, oGpuScene, oConfig);
  REQUIRE(oEmptyStats.m_uActiveDirectionalLights == 0u);
  REQUIRE(oEmptyStats.m_uTotalDirectionalLights == 0u);
  REQUIRE(oEmptyStats.m_uUploadedPointLights == 0u);
  REQUIRE(oEmptyStats.m_uTotalPointLights == 0u);
  REQUIRE(oEmptyStats.m_uDroppedPointLights == 0u);
  REQUIRE((oGpuScene.m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) == 0u);
  REQUIRE(oGpuScene.m_uPointLightCount == 0u);
  REQUIRE(oGpuScene.m_afAmbientColorIntensity[0] == Catch::Approx(0.25f));
  REQUIRE(oGpuScene.m_afAmbientColorIntensity[3] == Catch::Approx(0.20f));

  // Add disabled directional and disabled point light -> still 0 active.
  const ecs::Entity hDisabledDir = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hDisabledDir);
  scene::Light oDisabledDir = scene::Light::MakeDirectional();
  oDisabledDir.m_bEnabled = false;
  oRegistry.Emplace<scene::Light>(hDisabledDir, oDisabledDir);

  const ecs::Entity hDisabledPt = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hDisabledPt);
  scene::Light oDisabledPt = scene::Light::MakePoint();
  oDisabledPt.m_bEnabled = false;
  oRegistry.Emplace<scene::Light>(hDisabledPt, oDisabledPt);

  const render::SLightSyncStats oDisabledStats =
      render::CLightSyncSystem::SyncFromRegistry(oRegistry, oGpuScene, oConfig);
  REQUIRE(oDisabledStats.m_uActiveDirectionalLights == 0u);
  REQUIRE(oDisabledStats.m_uUploadedPointLights == 0u);
  REQUIRE((oGpuScene.m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) == 0u);

  // Add an enabled point light with negative/NaN fields -> safely clamped to non-negative finite values.
  const ecs::Entity hDirtyPt = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hDirtyPt);
  scene::Light oDirtyPt = scene::Light::MakePoint(
      core::math::Vec3(-1.0f, std::numeric_limits<float>::quiet_NaN(), 0.5f), -5.0f, -2.0f);
  oRegistry.Emplace<scene::Light>(hDirtyPt, oDirtyPt);

  const render::SLightSyncStats oSanitizedStats =
      render::CLightSyncSystem::SyncFromRegistry(oRegistry, oGpuScene, oConfig);
  REQUIRE(oSanitizedStats.m_uUploadedPointLights == 1u);
  REQUIRE(oGpuScene.m_aPointLights[0].m_afColorIntensity[0] == Catch::Approx(0.0f));
  REQUIRE(oGpuScene.m_aPointLights[0].m_afColorIntensity[1] == Catch::Approx(0.0f));
  REQUIRE(oGpuScene.m_aPointLights[0].m_afColorIntensity[2] == Catch::Approx(0.5f));
  REQUIRE(oGpuScene.m_aPointLights[0].m_afColorIntensity[3] == Catch::Approx(0.0f));
  REQUIRE(oGpuScene.m_aPointLights[0].m_afPositionRadius[3] >= 1e-4f);
}

TEST_CASE("CLightSyncSystem propagates directional orientation and hierarchical point light positions",
          "[render][pbr][light][sync][hierarchy]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(16u, 8u);

  // Directional light rotated -90 deg around X -> local -Z (forward) points straight down (0, -1, 0).
  // Therefore L = -WorldForward() = (0, +1, 0) (sun overhead).
  const ecs::Entity hSun = oRegistry.CreateEntity();
  scene::Transform &rSunTr = oRegistry.Emplace<scene::Transform>(hSun);
  scene::CTransformHierarchy::SetLocalRotation(
      rSunTr, core::math::Quat::FromAxisAngle(core::math::Vec3(1.0f, 0.0f, 0.0f), -core::math::kHalfPi));
  oRegistry.Emplace<scene::Light>(
      hSun, scene::Light::MakeDirectional(core::math::Vec3(1.0f, 0.95f, 0.9f), 3.75f, true));

  // Second directional light (enabled) should be counted in total, but only 1 uploaded.
  const ecs::Entity hSecondSun = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hSecondSun);
  oRegistry.Emplace<scene::Light>(hSecondSun, scene::Light::MakeDirectional(core::math::Vec3(0.0f, 0.0f, 1.0f), 9.0f));

  // Hierarchical point light: parent at (10, 2, -4), child offset (0, 3, 1) -> world pos (10, 5, -3).
  const ecs::Entity hRig = oRegistry.CreateEntity();
  scene::Transform &rRigTr = oRegistry.Emplace<scene::Transform>(hRig);
  scene::CTransformHierarchy::SetLocalPosition(rRigTr, core::math::Vec3(10.0f, 2.0f, -4.0f));

  const ecs::Entity hChildLight = oRegistry.CreateEntity();
  scene::Transform &rChildTr = oRegistry.Emplace<scene::Transform>(hChildLight);
  scene::CTransformHierarchy::SetLocalPosition(rChildTr, core::math::Vec3(0.0f, 3.0f, 1.0f));
  REQUIRE(oHierarchy.SetParent(oRegistry, hChildLight, hRig));
  oRegistry.Emplace<scene::Light>(
      hChildLight, scene::Light::MakePoint(core::math::Vec3(0.1f, 0.8f, 0.4f), 22.0f, 15.0f));

  oHierarchy.UpdateWorldTransforms(oRegistry);

  // Un-propagated root point light (dirty world, no parent) -> fallback to local position (-3, 1, 7).
  const ecs::Entity hRootLight = oRegistry.CreateEntity();
  scene::Transform &rRootTr = oRegistry.Emplace<scene::Transform>(hRootLight);
  scene::CTransformHierarchy::SetLocalPosition(rRootTr, core::math::Vec3(-3.0f, 1.0f, 7.0f));
  oRegistry.Emplace<scene::Light>(
      hRootLight, scene::Light::MakePoint(core::math::Vec3(1.0f, 0.2f, 0.3f), 8.0f, 6.0f));

  render::SGpuLightSceneData oGpuScene{};
  const render::SLightSyncStats oStats = render::CLightSyncSystem::SyncFromRegistry(oRegistry, oGpuScene);

  REQUIRE(oStats.m_uActiveDirectionalLights == 1u);
  REQUIRE(oStats.m_uTotalDirectionalLights == 2u);
  REQUIRE(oStats.m_uUploadedPointLights == 2u);
  REQUIRE(oStats.m_uTotalPointLights == 2u);
  REQUIRE(oStats.m_uDroppedPointLights == 0u);

  REQUIRE((oGpuScene.m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) != 0u);
  REQUIRE(oGpuScene.m_oDirectionalLight.m_afDirectionIntensity[0] == Catch::Approx(0.0f).margin(1e-4f));
  REQUIRE(oGpuScene.m_oDirectionalLight.m_afDirectionIntensity[1] == Catch::Approx(1.0f).margin(1e-4f));
  REQUIRE(oGpuScene.m_oDirectionalLight.m_afDirectionIntensity[2] == Catch::Approx(0.0f).margin(1e-4f));
  REQUIRE(oGpuScene.m_oDirectionalLight.m_afDirectionIntensity[3] == Catch::Approx(3.75f));
  REQUIRE(oGpuScene.m_oDirectionalLight.m_afColorFlags[3] == Catch::Approx(1.0f));

  REQUIRE(oGpuScene.m_uPointLightCount == 2u);
  bool bFoundChild = false;
  bool bFoundRoot = false;
  for (std::uint32_t i = 0u; i < oGpuScene.m_uPointLightCount; ++i)
  {
    const render::SGpuPointLight &rPl = oGpuScene.m_aPointLights[i];
    if (std::abs(rPl.m_afPositionRadius[0] - 10.0f) < 1e-3f)
    {
      bFoundChild = true;
      REQUIRE(rPl.m_afPositionRadius[1] == Catch::Approx(5.0f));
      REQUIRE(rPl.m_afPositionRadius[2] == Catch::Approx(-3.0f));
      REQUIRE(rPl.m_afPositionRadius[3] == Catch::Approx(15.0f));
      REQUIRE(rPl.m_afColorIntensity[3] == Catch::Approx(22.0f));
    }
    else if (std::abs(rPl.m_afPositionRadius[0] - (-3.0f)) < 1e-3f)
    {
      bFoundRoot = true;
      REQUIRE(rPl.m_afPositionRadius[1] == Catch::Approx(1.0f));
      REQUIRE(rPl.m_afPositionRadius[2] == Catch::Approx(7.0f));
      REQUIRE(rPl.m_afPositionRadius[3] == Catch::Approx(6.0f));
      REQUIRE(rPl.m_afColorIntensity[3] == Catch::Approx(8.0f));
    }
  }
  REQUIRE(bFoundChild);
  REQUIRE(bFoundRoot);
}

TEST_CASE("CLightSyncSystem enforces 64-point-light SSBO cap and nearest-64 prioritization",
          "[render][pbr][light][sync][cap]")
{
  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(100u, 8u);

  constexpr std::uint32_t kSpawnedPointLights = 80u;
  for (std::uint32_t i = 0u; i < kSpawnedPointLights; ++i)
  {
    const ecs::Entity hEntity = oRegistry.CreateEntity();
    scene::Transform &rTr = oRegistry.Emplace<scene::Transform>(hEntity);
    // Place lights at increasing distances along +X: x = 1, 2, ..., 80.
    // Invert order by placing the farthest ones first so nearest-64 replacement is exercised.
    const float fDist = static_cast<float>(kSpawnedPointLights - i);
    scene::CTransformHierarchy::SetLocalPosition(rTr, core::math::Vec3(fDist, 0.0f, 0.0f));
    oRegistry.Emplace<scene::Light>(hEntity, scene::Light::MakePoint(core::math::Vec3::One(), 10.0f, 20.0f));
  }
  oHierarchy.UpdateWorldTransforms(oRegistry);

  // Default mode: capped at 64, 16 dropped.
  render::SGpuLightSceneData oDefaultScene{};
  const render::SLightSyncStats oDefaultStats =
      render::CLightSyncSystem::SyncFromRegistry(oRegistry, oDefaultScene);
  REQUIRE(oDefaultStats.m_uTotalPointLights == kSpawnedPointLights);
  REQUIRE(oDefaultStats.m_uUploadedPointLights == render::kPbrMaxPointLights);
  REQUIRE(oDefaultStats.m_uDroppedPointLights == kSpawnedPointLights - render::kPbrMaxPointLights);
  REQUIRE(oDefaultScene.m_uPointLightCount == render::kPbrMaxPointLights);

  // Nearest-64 prioritization mode around origin (0, 0, 0): every uploaded light must have x <= 64.
  render::SLightSyncConfig oNearConfig{};
  oNearConfig.m_bPrioritizeNearestPointLights = true;
  oNearConfig.m_v3ReferencePosition = core::math::Vec3::Zero();

  render::SGpuLightSceneData oNearScene{};
  const render::SLightSyncStats oNearStats =
      render::CLightSyncSystem::SyncFromRegistry(oRegistry, oNearScene, oNearConfig);
  REQUIRE(oNearStats.m_uUploadedPointLights == render::kPbrMaxPointLights);
  REQUIRE(oNearStats.m_uDroppedPointLights == kSpawnedPointLights - render::kPbrMaxPointLights);

  float fMaxUploadedX = 0.0f;
  for (std::uint32_t i = 0u; i < oNearScene.m_uPointLightCount; ++i)
  {
    fMaxUploadedX = std::max(fMaxUploadedX, oNearScene.m_aPointLights[i].m_afPositionRadius[0]);
  }
  REQUIRE(fMaxUploadedX == Catch::Approx(static_cast<float>(render::kPbrMaxPointLights)));
}

TEST_CASE("Point light attenuation and multi-light PBR BRDF CPU reference satisfy physical bounds",
          "[render][pbr][light][brdf]")
{
  const float fRadius = 10.0f;

  // Finite at distance 0 (attenuation == 1.0) and strictly monotonic until reaching 0 at radius.
  const float fAtt0 = render::ComputePointLightAttenuation(0.0f, fRadius);
  const float fAtt2 = render::ComputePointLightAttenuation(4.0f, fRadius);
  const float fAtt5 = render::ComputePointLightAttenuation(25.0f, fRadius);
  const float fAtt9 = render::ComputePointLightAttenuation(81.0f, fRadius);
  const float fAtt10 = render::ComputePointLightAttenuation(100.0f, fRadius);
  const float fAtt15 = render::ComputePointLightAttenuation(225.0f, fRadius);

  REQUIRE(std::isfinite(fAtt0));
  REQUIRE(fAtt0 == Catch::Approx(1.0f).margin(1e-3f));
  REQUIRE(fAtt0 > fAtt2);
  REQUIRE(fAtt2 > fAtt5);
  REQUIRE(fAtt5 > fAtt9);
  REQUIRE(fAtt9 > 0.0f);
  REQUIRE(fAtt10 == 0.0f);
  REQUIRE(fAtt15 == 0.0f);

  const core::math::Vec3 v3Pos(0.0f, 0.0f, 0.0f);
  const core::math::Vec3 v3N(0.0f, 1.0f, 0.0f);
  const core::math::Vec3 v3V(0.0f, 1.0f, 0.0f);
  const core::math::Vec3 v3Albedo(0.8f, 0.8f, 0.8f);

  render::SGpuLightSceneData oScene{};
  oScene.m_afAmbientColorIntensity[3] = 0.0f; // isolate direct lighting
  oScene.m_uFlags = 0u;                       // disable directional

  // Light directly above (front-facing).
  REQUIRE(render::AddPointLight(oScene, core::math::Vec3(0.0f, 2.0f, 0.0f), 10.0f,
                                core::math::Vec3(1.0f, 0.0f, 0.0f), 12.0f));
  const core::math::Vec3 v3OneLight =
      render::EvaluatePbrSceneLighting(oScene, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f);
  REQUIRE(IsFiniteVec3(v3OneLight));
  REQUIRE(v3OneLight.m_fX > 0.0f);
  REQUIRE(v3OneLight.m_fY == Catch::Approx(0.0f));
  REQUIRE(v3OneLight.m_fZ == Catch::Approx(0.0f));

  // Add second green point light -> linear superposition increases G channel without altering R.
  REQUIRE(render::AddPointLight(oScene, core::math::Vec3(0.0f, 2.0f, 0.0f), 10.0f,
                                core::math::Vec3(0.0f, 1.0f, 0.0f), 12.0f));
  const core::math::Vec3 v3TwoLights =
      render::EvaluatePbrSceneLighting(oScene, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f);
  REQUIRE(v3TwoLights.m_fX == Catch::Approx(v3OneLight.m_fX));
  REQUIRE(v3TwoLights.m_fY == Catch::Approx(v3OneLight.m_fX));
  REQUIRE(v3TwoLights.m_fZ == Catch::Approx(0.0f));

  // Back-facing point light (below surface y = -2) contributes 0.
  render::SGpuPointLight oBackLight{};
  oBackLight.m_afPositionRadius[1] = -2.0f;
  oBackLight.m_afPositionRadius[3] = 10.0f;
  oBackLight.m_afColorIntensity[0] = 1.0f;
  oBackLight.m_afColorIntensity[3] = 50.0f;
  const core::math::Vec3 v3Back =
      render::EvaluatePointLightBRDF(oBackLight, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f);
  REQUIRE(v3Back.m_fX == 0.0f);
  REQUIRE(v3Back.m_fY == 0.0f);
  REQUIRE(v3Back.m_fZ == 0.0f);

  // Out-of-range point light (y = 20, radius = 10) contributes 0.
  render::SGpuPointLight oFarLight{};
  oFarLight.m_afPositionRadius[1] = 20.0f;
  oFarLight.m_afPositionRadius[3] = 10.0f;
  oFarLight.m_afColorIntensity[2] = 1.0f;
  oFarLight.m_afColorIntensity[3] = 50.0f;
  const core::math::Vec3 v3Far =
      render::EvaluatePointLightBRDF(oFarLight, v3Pos, v3N, v3V, v3Albedo, 0.0f, 0.5f);
  REQUIRE(v3Far.m_fX == 0.0f);
  REQUIRE(v3Far.m_fY == 0.0f);
  REQUIRE(v3Far.m_fZ == 0.0f);
}

TEST_CASE("ECS Light sync uploads directional + multiple point lights to CPbrPass global SSBO slot 2",
          "[render][pbr][light][ssbo]")
{
  CLightCaptureDevice oDevice;
  render::WindowDesc oWin{};
  oWin.width = 1280;
  oWin.height = 720;
  REQUIRE(oDevice.Initialize(oWin));

  render::CPbrPass oPass;
  std::string sError;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Vulkan, &sError));

  const assets::MeshAsset oSphere = render::GenerateUvSphereMesh(0.5f, 16u, 8u);
  render::BufferDesc oVbDesc{static_cast<std::uint32_t>(oSphere.m_vctVertices.size() * sizeof(assets::MeshVertex)),
                              render::BufferUsage::Vertex, false, oSphere.m_vctVertices.data()};
  render::BufferDesc oIbDesc{static_cast<std::uint32_t>(oSphere.m_vctIndices.size() * sizeof(std::uint32_t)),
                              render::BufferUsage::Index, false, oSphere.m_vctIndices.data()};
  const render::Buffer oVb = oDevice.CreateBuffer(oVbDesc);
  const render::Buffer oIb = oDevice.CreateBuffer(oIbDesc);

  ecs::CRegistry oRegistry;
  scene::RegisterSceneComponents(oRegistry);
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.Reserve(16u, 4u);

  const ecs::Entity hSun = oRegistry.CreateEntity();
  oRegistry.Emplace<scene::Transform>(hSun);
  oRegistry.Emplace<scene::Light>(hSun, scene::Light::MakeDirectional(core::math::Vec3(1.0f, 1.0f, 0.9f), 2.8f));

  for (int i = 0; i < 4; ++i)
  {
    const ecs::Entity hPt = oRegistry.CreateEntity();
    scene::Transform &rTr = oRegistry.Emplace<scene::Transform>(hPt);
    scene::CTransformHierarchy::SetLocalPosition(rTr, core::math::Vec3(static_cast<float>(i) * 2.0f, 1.5f, 0.0f));
    oRegistry.Emplace<scene::Light>(
        hPt, scene::Light::MakePoint(core::math::Vec3(0.2f * static_cast<float>(i + 1), 0.5f, 1.0f), 15.0f, 12.0f));
  }
  oHierarchy.UpdateWorldTransforms(oRegistry);

  render::SGpuLightSceneData oSyncedScene{};
  const render::SLightSyncStats oStats = render::CLightSyncSystem::SyncFromRegistry(oRegistry, oSyncedScene);
  REQUIRE(oStats.m_uActiveDirectionalLights == 1u);
  REQUIRE(oStats.m_uUploadedPointLights == 4u);

  render::CRenderGraph oGraph;
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  oPass.BeginPass(oSyncedScene, core::math::Mat4::Identity(), core::math::Vec3(0.0f, 0.0f, 5.0f));

  render::SGpuMaterialData oMat{};
  const std::uint32_t uMatIdx = oPass.AddMaterial(oMat);
  render::SPbrDrawItem oDraw{};
  oDraw.m_oVertices = {oVb, 0u, oVb.size};
  oDraw.m_oIndices = {oIb, 0u, oIb.size};
  oDraw.m_uIndexCount = oSphere.IndexCount();
  oDraw.m_uMaterialIndex = uMatIdx;
  REQUIRE(oPass.SubmitDraw(oDraw));

  oGraph.Reset();
  const render::RGResourceHandle hColor =
      oGraph.ImportBackbuffer("Backbuffer", render::EResourceState::Present, render::EResourceState::Present);
  const render::RGResourceHandle hDepth =
      oGraph.ImportDepthTexture("MainDepth", {}, render::EResourceState::Undefined, render::EResourceState::Undefined);
  oPass.AddToRenderGraph(oGraph, hColor, hDepth);
  REQUIRE(oGraph.Compile());
  REQUIRE(oGraph.Execute(oDevice));
  oDevice.EndFrame();

  // Verify the SSBO was bound once at slot 2 with the exact synced directional + 4 point lights.
  REQUIRE(oDevice.m_uLightBindCount == 1u);
  REQUIRE(oDevice.m_bCapturedLightScene);
  REQUIRE((oDevice.m_oCapturedLightScene.m_uFlags & render::kGpuLightSceneDirectionalEnabledBit) != 0u);
  REQUIRE(oDevice.m_oCapturedLightScene.m_oDirectionalLight.m_afDirectionIntensity[3] == Catch::Approx(2.8f));
  REQUIRE(oDevice.m_oCapturedLightScene.m_uPointLightCount == 4u);
  REQUIRE(oDevice.m_oCapturedLightScene.m_aPointLights[3].m_afPositionRadius[0] == Catch::Approx(6.0f));
  REQUIRE(oDevice.m_oCapturedLightScene.m_aPointLights[3].m_afPositionRadius[3] == Catch::Approx(12.0f));
  REQUIRE(oDevice.m_oCapturedLightScene.m_aPointLights[3].m_afColorIntensity[3] == Catch::Approx(15.0f));

  oDevice.DestroyBuffer(oIb);
  oDevice.DestroyBuffer(oVb);
  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}
