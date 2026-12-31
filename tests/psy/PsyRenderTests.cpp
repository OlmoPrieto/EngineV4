#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "assets/AssetManager.h"
#include "assets/TextureAsset.h"
#include "core/math/Mat4.h"
#include "core/math/MathCommon.h"
#include "ecs/Registry.h"
#include "psy/ParticleStorage.h"
#include "psy/ParticleSystemAsset.h"
#include "psy/ParticleSystemInstance.h"
#include "psy/ParticleSystemPool.h"
#include "psy/PsyCutout.h"
#include "psy/PsyEmitter.h"
#include "psy/PsyLoader.h"
#include "psy/PsyRenderPass.h"
#include "psy/PsyRenderTypes.h"
#include "render/LightSyncSystem.h"
#include "render/RenderDevice.h"
#include "render/RenderGraph.h"
#include "scene/SceneComponents.h"
#include "scene/Transform.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace
{

// Spy wrapper over CreateHeadlessDevice() allowing deterministic verification of:
// - Pre-warmed 5 PSO descriptors (vertexStride == 0, attributeCount == 0, depth/blend/cull states)
// - Ring SSBO creation & upload
// - Pure Vertex-Pulling Draw calls & SPsyParticlePushConstants
// - Simulated Vulkan (SupportsSimultaneousDepthReadAndTest = true) vs Metal (= false) depth paths
class CSpyRenderDevice final : public render::IRenderDevice
{
public:
  explicit CSpyRenderDevice(bool _bSimultaneousDepthReadAndTest)
    : m_spInner(render::CreateHeadlessDevice()),
      m_bSimultaneousDepthReadAndTest(_bSimultaneousDepthReadAndTest)
  {
  }

  bool Initialize(const render::WindowDesc& _roDesc) override
  {
    return m_spInner->Initialize(_roDesc);
  }
  void Shutdown() override
  {
    m_spInner->Shutdown();
  }
  bool BeginFrame(render::Color _oClear) override
  {
    return m_spInner->BeginFrame(_oClear);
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
  void DrawRect(render::Rect _oR, render::Color _oC, float _fRad, float _fB) override
  {
    m_spInner->DrawRect(_oR, _oC, _fRad, _fB);
  }
  void DrawLine(render::Vec2 _vA, render::Vec2 _vB, float _fT, render::Color _oC) override
  {
    m_spInner->DrawLine(_vA, _vB, _fT, _oC);
  }
  void DrawTriangleFilled(render::Vec2 _vA, render::Vec2 _vB, render::Vec2 _vC, render::Color _oC) override
  {
    m_spInner->DrawTriangleFilled(_vA, _vB, _vC, _oC);
  }
  void DrawTexture(render::Texture _oT, render::Rect _oS, render::Rect _oD, render::Color _oC) override
  {
    m_spInner->DrawTexture(_oT, _oS, _oD, _oC);
  }
  void DrawText(const char* _pT, render::Vec2 _vP, float _fS, render::Color _oC) override
  {
    m_spInner->DrawText(_pT, _vP, _fS, _oC);
  }
  render::Vec2 MeasureText(const char* _pT, float _fS) const override
  {
    return m_spInner->MeasureText(_pT, _fS);
  }
  render::Texture CreateTexture(const render::ImageData& _roImg) override
  {
    return m_spInner->CreateTexture(_roImg);
  }
  render::Texture CreateTextureWithMips(const render::TextureUploadDesc& _roDesc) override
  {
    return m_spInner->CreateTextureWithMips(_roDesc);
  }
  render::RenderTexture CreateRenderTexture(int _iW, int _iH) override
  {
    return m_spInner->CreateRenderTexture(_iW, _iH);
  }
  void DestroyRenderTexture(render::RenderTexture _oRt) override
  {
    m_spInner->DestroyRenderTexture(_oRt);
  }
  void DestroyTexture(render::Texture _oTex) override
  {
    m_spInner->DestroyTexture(_oTex);
  }
  void PushScissor(render::Rect _oR) override
  {
    m_spInner->PushScissor(_oR);
  }
  void PopScissor() override
  {
    m_spInner->PopScissor();
  }
  void SetBlendMode(render::BlendMode _eMode) override
  {
    m_spInner->SetBlendMode(_eMode);
  }
  render::Shader LoadShader(const std::string& _rsV, const std::string& _rsF) override
  {
    m_vctLoadedShaders.push_back({_rsV, _rsF});
    return m_spInner->LoadShader(_rsV, _rsF);
  }
  void DestroyShader(render::Shader _oS) override
  {
    m_spInner->DestroyShader(_oS);
  }
  render::Buffer CreateBuffer(const render::BufferDesc& _roDesc) override
  {
    m_vctCreatedBuffers.push_back(_roDesc);
    return m_spInner->CreateBuffer(_roDesc);
  }
  void DestroyBuffer(render::Buffer _oB) override
  {
    m_spInner->DestroyBuffer(_oB);
  }
  render::RingAllocation RingAllocate(
      render::Buffer _oB,
      std::uint32_t _uSize,
      std::uint32_t _uAlign) override
  {
    ++m_uRingAllocateCalls;
    render::RingAllocation oAlloc = m_spInner->RingAllocate(_oB, _uSize, _uAlign);
    if (oAlloc)
    {
      m_dctLastRingAllocs[_oB.id] = oAlloc;
    }
    return oAlloc;
  }
  render::Pipeline3D CreatePipeline3D(const render::PipelineDesc3D& _roDesc) override
  {
    m_vctCreatedPipelines.push_back(_roDesc);
    return m_spInner->CreatePipeline3D(_roDesc);
  }
  void DestroyPipeline3D(render::Pipeline3D _oP) override
  {
    m_spInner->DestroyPipeline3D(_oP);
  }
  bool BeginScene3D(render::Color _oC) override
  {
    return m_spInner->BeginScene3D(_oC);
  }
  void EndScene3D() override
  {
    m_spInner->EndScene3D();
  }
  void BindPipeline3D(render::Pipeline3D _oP) override
  {
    m_vctBoundPipelines.push_back(_oP);
    m_spInner->BindPipeline3D(_oP);
  }
  void BindStorageBuffer(std::uint32_t _uSlot, const render::BufferRange& _roRange) override
  {
    m_vctBoundStorageSlots.push_back(_uSlot);
    auto it = m_dctLastRingAllocs.find(_roRange.buffer.id);
    if ((it != m_dctLastRingAllocs.end()) && (it->second.pData != nullptr))
    {
      if ((_uSlot == psy::kPsyParticleStorageSlot) &&
          (_roRange.size >= sizeof(psy::SGpuParticleRenderData)))
      {
        const size_t uCount = _roRange.size / sizeof(psy::SGpuParticleRenderData);
        m_vctLastUploadedParticles.resize(uCount);
        std::memcpy(
            m_vctLastUploadedParticles.data(),
            it->second.pData,
            uCount * sizeof(psy::SGpuParticleRenderData));
      }
      else if ((_uSlot == psy::kPsyCutoutStorageSlot) &&
               (_roRange.size >= sizeof(psy::SGpuParticleCutout)))
      {
        const size_t uCount = _roRange.size / sizeof(psy::SGpuParticleCutout);
        m_vctLastUploadedCutouts.resize(uCount);
        std::memcpy(
            m_vctLastUploadedCutouts.data(),
            it->second.pData,
            uCount * sizeof(psy::SGpuParticleCutout));
      }
    }
    m_spInner->BindStorageBuffer(_uSlot, _roRange);
  }
  void SetPushConstants(const void* _pData, std::uint32_t _uSize) override
  {
    if ((_pData != nullptr) && (_uSize == sizeof(psy::SPsyParticlePushConstants)))
    {
      psy::SPsyParticlePushConstants oPush{};
      std::memcpy(&oPush, _pData, sizeof(oPush));
      m_vctPushConstants.push_back(oPush);
    }
    m_spInner->SetPushConstants(_pData, _uSize);
  }
  void Draw(const render::DrawDesc& _roDesc) override
  {
    m_vctDraws.push_back(_roDesc);
    m_spInner->Draw(_roDesc);
  }
  void DrawIndexed(const render::DrawIndexedDesc& _roDesc) override
  {
    m_vctIndexedDraws.push_back(_roDesc);
    m_spInner->DrawIndexed(_roDesc);
  }
  bool SupportsBindless() const override
  {
    return m_spInner->SupportsBindless();
  }
  std::uint32_t GetBindlessTextureCapacity() const override
  {
    return m_spInner->GetBindlessTextureCapacity();
  }
  std::uint32_t GetBindlessTextureIndex(render::Texture _oT) const override
  {
    return m_spInner->GetBindlessTextureIndex(_oT);
  }
  void EmitRenderGraphBarriers(const render::RGBarrierDesc* _pB, std::uint32_t _uCount) override
  {
    for (std::uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
    {
      m_vctBarriers.push_back(_pB[uIdx]);
    }
    m_spInner->EmitRenderGraphBarriers(_pB, _uCount);
  }
  bool BeginRenderGraphPass(const render::RGRenderPassDesc& _roDesc) override
  {
    m_vctRenderPasses.push_back(_roDesc);
    return m_spInner->BeginRenderGraphPass(_roDesc);
  }
  void EndRenderGraphPass() override
  {
    m_spInner->EndRenderGraphPass();
  }
  render::Texture CreateDepthTexture(const render::SDepthTextureDesc& _roDesc) override
  {
    return m_spInner->CreateDepthTexture(_roDesc);
  }
  bool SupportsSimultaneousDepthReadAndTest() const noexcept override
  {
    return m_bSimultaneousDepthReadAndTest;
  }
  render::Texture GetDefaultDepthTexture() const override
  {
    return m_spInner->GetDefaultDepthTexture();
  }
  bool CopyDepthTexture(render::Texture _oSrc, render::Texture _oDst) override
  {
    const bool bOk = m_spInner->CopyDepthTexture(_oSrc, _oDst);
    if (bOk)
    {
      ++m_uDepthCopyCalls;
    }
    return bOk;
  }
  render::SRhiBarrierStats GetRhiBarrierStats() const noexcept override
  {
    return m_spInner->GetRhiBarrierStats();
  }
  void ResetRhiBarrierStats() noexcept override
  {
    m_spInner->ResetRhiBarrierStats();
  }
  void* NativeWindow() const override
  {
    return nullptr;
  }

  void ClearFrameCaptures()
  {
    m_vctBoundPipelines.clear();
    m_vctBoundStorageSlots.clear();
    m_vctPushConstants.clear();
    m_vctDraws.clear();
    m_vctIndexedDraws.clear();
    m_vctBarriers.clear();
    m_vctRenderPasses.clear();
    m_vctLastUploadedParticles.clear();
    m_vctLastUploadedCutouts.clear();
    m_uRingAllocateCalls = 0u;
    m_uDepthCopyCalls = 0u;
  }

  std::unique_ptr<render::IRenderDevice> m_spInner;
  bool m_bSimultaneousDepthReadAndTest = false;
  std::vector<std::pair<std::string, std::string>> m_vctLoadedShaders;
  std::vector<render::BufferDesc> m_vctCreatedBuffers;
  std::vector<render::PipelineDesc3D> m_vctCreatedPipelines;
  std::vector<render::Pipeline3D> m_vctBoundPipelines;
  std::vector<std::uint32_t> m_vctBoundStorageSlots;
  std::vector<psy::SPsyParticlePushConstants> m_vctPushConstants;
  std::vector<render::DrawDesc> m_vctDraws;
  std::vector<render::DrawIndexedDesc> m_vctIndexedDraws;
  std::vector<render::RGBarrierDesc> m_vctBarriers;
  std::vector<render::RGRenderPassDesc> m_vctRenderPasses;
  std::unordered_map<std::uint64_t, render::RingAllocation> m_dctLastRingAllocs;
  std::vector<psy::SGpuParticleRenderData> m_vctLastUploadedParticles;
  std::vector<psy::SGpuParticleCutout> m_vctLastUploadedCutouts;
  std::uint32_t m_uRingAllocateCalls = 0u;
  std::uint32_t m_uDepthCopyCalls = 0u;
};

psy::CParticleSystemAsset MakeMultiSpriteTestAsset()
{
  psy::CParticleSystemAsset oAsset;
  oAsset.SetName("MultiSpriteTest");

  psy::SParticleSystemConfig oSysCfg{};
  oSysCfg.m_fDuration = 5.0f;
  oSysCfg.m_bLoop = true;
  oSysCfg.m_eSimulationSpace = psy::ESimulationSpace::World;
  oAsset.SetConfig(oSysCfg);

  psy::SParticleSetAssetDesc oSet{};
  oSet.m_sName = "CoreAndHalo";
  oSet.m_uMaxParticles = 32u;
  oSet.m_fDuration = 5.0f;
  oSet.m_bLoop = true;
  oSet.m_uInitialBurstCount = 5u;
  oSet.AddChannel(psy::EBuiltInChannel::Age);
  oSet.AddChannel(psy::EBuiltInChannel::Lifetime);
  oSet.AddChannel(psy::EBuiltInChannel::PosX);
  oSet.AddChannel(psy::EBuiltInChannel::PosY);
  oSet.AddChannel(psy::EBuiltInChannel::PosZ);
  oSet.AddChannel(psy::EBuiltInChannel::ColorR);
  oSet.AddChannel(psy::EBuiltInChannel::ColorG);
  oSet.AddChannel(psy::EBuiltInChannel::ColorB);
  oSet.AddChannel(psy::EBuiltInChannel::ColorA);
  oSet.AddChannel(psy::EBuiltInChannel::SizeX);
  oSet.AddChannel(psy::EBuiltInChannel::SizeY);
  oSet.AddChannel(psy::EBuiltInChannel::Roll);

  // Module 1: Opaque AlphaTest core sprite
  psy::SPsyModuleDesc oCoreMod{};
  oCoreMod.m_eStage = psy::EPsyModuleStage::Render;
  oCoreMod.m_sType = "Sprite";
  {
    psy::SPsyModuleParam oBlend{};
    oBlend.m_sName = "blendMode";
    oBlend.m_bIsString = true;
    oBlend.m_sStringValue = "AlphaTest";
    oCoreMod.m_vctParams.push_back(oBlend);

    psy::SPsyModuleParam oCutoff{};
    oCutoff.m_sName = "alphaCutoff";
    oCutoff.m_v4Value = core::math::Vec4(0.35f, 0.0f, 0.0f, 0.0f);
    oCoreMod.m_vctParams.push_back(oCutoff);

    psy::SPsyModuleParam oDoubleSided{};
    oDoubleSided.m_sName = "doubleSided";
    oDoubleSided.m_v4Value = core::math::Vec4(0.0f, 0.0f, 0.0f, 0.0f);
    oCoreMod.m_vctParams.push_back(oDoubleSided);
  }
  oSet.m_vctDeclarativeModules.push_back(oCoreMod);

  // Module 2: Transparent Additive soft halo sprite reading the SAME ParticleSet SoA
  psy::SPsyModuleDesc oHaloMod{};
  oHaloMod.m_eStage = psy::EPsyModuleStage::Render;
  oHaloMod.m_sType = "RenderSprite";
  {
    psy::SPsyModuleParam oBlend{};
    oBlend.m_sName = "blendMode";
    oBlend.m_bIsString = true;
    oBlend.m_sStringValue = "Additive";
    oHaloMod.m_vctParams.push_back(oBlend);

    psy::SPsyModuleParam oSoft{};
    oSoft.m_sName = "softFadeDistance";
    oSoft.m_v4Value = core::math::Vec4(0.75f, 0.0f, 0.0f, 0.0f);
    oHaloMod.m_vctParams.push_back(oSoft);

    psy::SPsyModuleParam oScale{};
    oScale.m_sName = "sizeScale";
    oScale.m_uComponentCount = 2u;
    oScale.m_v4Value = core::math::Vec4(2.5f, 2.5f, 0.0f, 0.0f);
    oHaloMod.m_vctParams.push_back(oScale);

    psy::SPsyModuleParam oIdxCount{};
    oIdxCount.m_sName = "indexCountPerSprite";
    oIdxCount.m_v4Value = core::math::Vec4(12.0f, 0.0f, 0.0f, 0.0f);
    oHaloMod.m_vctParams.push_back(oIdxCount);
  }
  oSet.m_vctDeclarativeModules.push_back(oHaloMod);

  REQUIRE(oAsset.AddSet(oSet) == 0u);
  REQUIRE(psy::BindDeclarativeModules(oAsset));
  return oAsset;
}

} // namespace

TEST_CASE("F6-03a: GPU struct layouts, alignment, flags, and blend routing", "[psy][render][F6-03a]")
{
  REQUIRE(sizeof(psy::SGpuParticleRenderData) == 128u);
  REQUIRE(alignof(psy::SGpuParticleRenderData) == 16u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_v4PositionAndRoll) == 0u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_v4Color) == 16u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_v4SizeAndFade) == 32u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_v4UvRect) == 48u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_uTextureIndex) == 64u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_uRenderFlags) == 68u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_uAuxData0) == 72u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_uParticleId) == 76u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_v4AxisAndBlend) == 80u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_v4UvRectNext) == 96u);
  REQUIRE(offsetof(psy::SGpuParticleRenderData, m_v4PivotAndProcParams) == 112u);

  REQUIRE(sizeof(psy::SPsyParticlePushConstants) == 128u);
  REQUIRE(alignof(psy::SPsyParticlePushConstants) == 16u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_m4ViewProj) == 0u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_v4CameraRightAndProj22) == 64u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_v4CameraUpAndProj32) == 80u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_v4CameraPosAndAlphaCutoff) == 96u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_uParticleOffset) == 112u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_uParticleCount) == 116u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_uIndexCountPerSprite) == 120u);
  REQUIRE(offsetof(psy::SPsyParticlePushConstants, m_uDepthTextureIndex) == 124u);

  REQUIRE(sizeof(psy::SGpuParticleIndirectCommand) == 16u);
  REQUIRE(alignof(psy::SGpuParticleIndirectCommand) == 16u);
  REQUIRE(sizeof(psy::SPsySpriteRenderModuleDesc) == 336u);
  REQUIRE(sizeof(psy::SGpuParticleCutout) == 80u);
  REQUIRE(alignof(psy::SGpuParticleCutout) == 16u);
  REQUIRE(sizeof(psy::SPsyCutoutPolygon) == 80u);

  REQUIRE(psy::IsOpaquePsyBlendMode(psy::EPsyBlendMode::Opaque));
  REQUIRE(psy::IsOpaquePsyBlendMode(psy::EPsyBlendMode::AlphaTest));
  REQUIRE(psy::IsTransparentPsyBlendMode(psy::EPsyBlendMode::AlphaBlend));
  REQUIRE(psy::IsTransparentPsyBlendMode(psy::EPsyBlendMode::Additive));
  REQUIRE(psy::IsTransparentPsyBlendMode(psy::EPsyBlendMode::PremultipliedAlpha));

  REQUIRE(psy::ToRhiBlendMode(psy::EPsyBlendMode::Opaque) == render::BlendMode::Opaque);
  REQUIRE(psy::ToRhiBlendMode(psy::EPsyBlendMode::AlphaTest) == render::BlendMode::Opaque);
  REQUIRE(psy::ToRhiBlendMode(psy::EPsyBlendMode::AlphaBlend) == render::BlendMode::Alpha);
  REQUIRE(psy::ToRhiBlendMode(psy::EPsyBlendMode::Additive) == render::BlendMode::Additive);
  REQUIRE(psy::ToRhiBlendMode(psy::EPsyBlendMode::PremultipliedAlpha) == render::BlendMode::PremultipliedAlpha);

  const uint32_t uAlphaTestFlags = psy::PackGpuParticleRenderFlags(psy::EPsyBlendMode::AlphaTest, true);
  REQUIRE((uAlphaTestFlags & psy::kGpuParticleFlagAlphaTest) != 0u);
  // Opaque/AlphaTest never enable soft particles.
  REQUIRE((uAlphaTestFlags & psy::kGpuParticleFlagSoftParticles) == 0u);

  const uint32_t uPremulFlags = psy::PackGpuParticleRenderFlags(psy::EPsyBlendMode::PremultipliedAlpha, true);
  REQUIRE((uPremulFlags & psy::kGpuParticleFlagSoftParticles) != 0u);
  REQUIRE((uPremulFlags & psy::kGpuParticleFlagPremultipliedRgb) != 0u);
}

TEST_CASE("F6-03a: Reverse-Z linearization and Soft-Particle zero-division guards", "[psy][render][F6-03a]")
{
  const float fNear = 0.1f;
  const float fFar = 100.0f;
  float fProj22 = 0.0f;
  float fProj32 = 0.0f;
  psy::MakeReverseZLinearizationParamsFromNearFar(fNear, fFar, fProj22, fProj32);

  // Near plane: z_ndc = 1.0 -> linear depth == fNear.
  REQUIRE(psy::LinearizeReverseZDepth(1.0f, fProj22, fProj32) == Catch::Approx(fNear).margin(1e-4f));
  // Far plane: z_ndc = 0.0 -> linear depth == fFar.
  REQUIRE(psy::LinearizeReverseZDepth(0.0f, fProj22, fProj32) == Catch::Approx(fFar).margin(1e-2f));

  // Infinite Reverse-Z (far <= 0): z_ndc = 1.0 -> near; z_ndc = 0.0 -> clamped safely without Inf/NaN.
  float fInfProj22 = 0.0f;
  float fInfProj32 = 0.0f;
  psy::MakeReverseZLinearizationParamsFromNearFar(0.25f, 0.0f, fInfProj22, fInfProj32);
  REQUIRE(fInfProj22 == Catch::Approx(0.0f));
  REQUIRE(fInfProj32 == Catch::Approx(0.25f));
  REQUIRE(psy::LinearizeReverseZDepth(1.0f, fInfProj22, fInfProj32) == Catch::Approx(0.25f).margin(1e-5f));
  const float fInfFarDepth = psy::LinearizeReverseZDepth(0.0f, fInfProj22, fInfProj32);
  REQUIRE(std::isfinite(fInfFarDepth));
  REQUIRE(fInfFarDepth > 0.0f);

  // NaN / Inf inputs never propagate NaN.
  const float fNan = std::numeric_limits<float>::quiet_NaN();
  REQUIRE(psy::LinearizeReverseZDepth(fNan, fProj22, fProj32) == 0.0f);

  // Soft-particle fade smoothstep and zero-division guards.
  REQUIRE(psy::ComputeSoftParticleFade(10.0f, 5.0f, 0.0f) == 1.0f);
  REQUIRE(psy::ComputeSoftParticleFade(10.0f, 5.0f, -2.0f) == 1.0f);
  REQUIRE(psy::ComputeSoftParticleFade(10.0f, 5.0f, 1e-9f) == 1.0f);
  REQUIRE(psy::ComputeSoftParticleFade(10.0f, 5.0f, fNan) == 1.0f);
  // Occluded particle (sceneDepth <= particleDepth) -> fade == 0.0.
  REQUIRE(psy::ComputeSoftParticleFade(5.0f, 6.0f, 1.0f) == 0.0f);
  REQUIRE(psy::ComputeSoftParticleFade(5.0f, 5.0f, 1.0f) == 0.0f);
  // Halfway through fade distance (t = 0.5) -> smoothstep(0.5) = 0.5.
  REQUIRE(psy::ComputeSoftParticleFade(5.5f, 5.0f, 1.0f) == Catch::Approx(0.5f).margin(1e-5f));
  // Beyond fade distance (t >= 1.0) -> 1.0.
  REQUIRE(psy::ComputeSoftParticleFade(8.0f, 5.0f, 1.0f) == 1.0f);
}

TEST_CASE("F6-03a: PackPsySpriteParticles handles RingBufferFIFO wrap, HiddenDead, Alpha<=0, and Local space",
          "[psy][render][F6-03a]")
{
  psy::CChannelRegistry oRegistry;
  const psy::ChannelId aChannels[] = {
      psy::ToChannelId(psy::EBuiltInChannel::PosX),
      psy::ToChannelId(psy::EBuiltInChannel::PosY),
      psy::ToChannelId(psy::EBuiltInChannel::PosZ),
      psy::ToChannelId(psy::EBuiltInChannel::ColorR),
      psy::ToChannelId(psy::EBuiltInChannel::ColorG),
      psy::ToChannelId(psy::EBuiltInChannel::ColorB),
      psy::ToChannelId(psy::EBuiltInChannel::ColorA),
      psy::ToChannelId(psy::EBuiltInChannel::SizeX),
      psy::ToChannelId(psy::EBuiltInChannel::SizeY),
      psy::ToChannelId(psy::EBuiltInChannel::Roll),
  };

  psy::SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 6u;
  oCfg.m_eCompactionMode = psy::ECompactionMode::RingBufferFIFO;
  oCfg.m_eOverflowPolicy = psy::EOverflowPolicy::RecycleOldest;
  oCfg.m_puChannels = aChannels;
  oCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  oCfg.m_pRegistry = &oRegistry;

  psy::CParticleStorage oStorage;
  REQUIRE(oStorage.Initialize(oCfg));

  // Spawn 4, kill head 2, spawn 4 more -> forces RingBufferFIFO wrap-around (2 active spans).
  REQUIRE(oStorage.Spawn(4u).m_uSpawnedCount == 4u);
  REQUIRE(oStorage.KillAt(0u));
  REQUIRE(oStorage.KillAt(1u));
  REQUIRE(oStorage.Spawn(4u).m_uSpawnedCount == 4u);

  const psy::SActiveSpans oSpansBeforeHide = oStorage.GetActiveSpans();
  REQUIRE(oSpansBeforeHide.m_uSpanCount == 2u);
  REQUIRE(oStorage.AliveCount() == 6u);

  // Kill an interior node -> becomes kParticleFlagHiddenDead inside RingBufferFIFO.
  const uint32_t uInteriorSlot = (oStorage.HeadIndex() + 2u) % oStorage.MaxParticles();
  REQUIRE(oStorage.KillAt(uInteriorSlot));
  REQUIRE(oStorage.IsNodeHidden(uInteriorSlot));
  REQUIRE(oStorage.AliveCount() == 5u);

  // Also set another live node's ColorA to 0.0f to verify alpha <= 0 culling.
  const uint32_t uZeroAlphaSlot = (oStorage.HeadIndex() + 3u) % oStorage.MaxParticles();
  float* pfColorA = oStorage.GetStore().GetFloat(psy::EBuiltInChannel::ColorA);
  REQUIRE(pfColorA != nullptr);
  pfColorA[uZeroAlphaSlot] = 0.0f;

  // Set local positions to (1, 2, 3) and test Local->World transform via translation (+10, +20, +30).
  float* pfPosX = oStorage.GetStore().GetFloat(psy::EBuiltInChannel::PosX);
  float* pfPosY = oStorage.GetStore().GetFloat(psy::EBuiltInChannel::PosY);
  float* pfPosZ = oStorage.GetStore().GetFloat(psy::EBuiltInChannel::PosZ);
  for (uint32_t uIdx = 0u; uIdx < oStorage.MaxParticles(); ++uIdx)
  {
    pfPosX[uIdx] = 1.0f;
    pfPosY[uIdx] = 2.0f;
    pfPosZ[uIdx] = 3.0f;
  }

  psy::SPsySpriteRenderModuleDesc oMod{};
  oMod.m_eBlendMode = psy::EPsyBlendMode::AlphaBlend;
  oMod.m_fSoftFadeDistance = 0.5f;
  oMod.m_v2SizeScale = core::math::Vec2(2.0f, 3.0f);

  const core::math::Mat4 m4World = core::math::Mat4::Translate(core::math::Vec3(10.0f, 20.0f, 30.0f));
  psy::SGpuParticleRenderData aOut[8]{};
  const uint32_t uPacked = psy::PackPsySpriteParticles(
      oMod,
      oStorage,
      oStorage.GetActiveSpans(),
      psy::ESimulationSpace::Local,
      m4World,
      42u,
      aOut,
      8u);

  // 6 occupied - 1 HiddenDead - 1 zero-alpha = 4 visible packed particles.
  REQUIRE(uPacked == 4u);
  for (uint32_t uIdx = 0u; uIdx < uPacked; ++uIdx)
  {
    REQUIRE(aOut[uIdx].m_v4PositionAndRoll.m_fX == Catch::Approx(11.0f));
    REQUIRE(aOut[uIdx].m_v4PositionAndRoll.m_fY == Catch::Approx(22.0f));
    REQUIRE(aOut[uIdx].m_v4PositionAndRoll.m_fZ == Catch::Approx(33.0f));
    REQUIRE(aOut[uIdx].m_v4SizeAndFade.m_fX == Catch::Approx(2.0f));
    REQUIRE(aOut[uIdx].m_v4SizeAndFade.m_fY == Catch::Approx(3.0f));
    REQUIRE(aOut[uIdx].m_v4SizeAndFade.m_fZ == Catch::Approx(0.5f));
    REQUIRE(aOut[uIdx].m_uTextureIndex == 42u);
    REQUIRE(aOut[uIdx].m_uParticleId >= psy::kFirstParticleId);
  }
}

TEST_CASE("F6-03a: CPsyRenderPass prewarms 5 Vertex-Pulling PSOs, ring SSBO, multi-module sets & Vulkan DepthReadOnly path",
          "[psy][render][F6-03a]")
{
  CSpyRenderDevice oDevice(true); // Simulate Vulkan: SupportsSimultaneousDepthReadAndTest() == true
  render::WindowDesc oWinDesc{};
  oWinDesc.width = 640;
  oWinDesc.height = 360;
  REQUIRE(oDevice.Initialize(oWinDesc));

  psy::CPsyRenderPass oPass;
  psy::SPsyRenderPassConfig oPassCfg{};
  oPassCfg.m_uMaxParticlesPerFrame = 256u;
  oPassCfg.m_uMaxBatchesPerFrame = 32u;
  oPassCfg.m_bEnableSoftParticles = true;

  std::string sError;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Vulkan, oPassCfg, &sError));
  REQUIRE(sError.empty());
  REQUIRE(oPass.IsInitialized());
  REQUIRE(oPass.AreAllPipelinesValid());
  REQUIRE(static_cast<bool>(oPass.GetFallbackWhiteTexture()));

  // Verify exact 15 pre-warmed PSOs (5 Sprite Vertex-Pulling + 5 Mesh Instanced + 5 Ribbon Vertex-Pulling).
  REQUIRE(oDevice.m_vctCreatedPipelines.size() == 15u);
  for (size_t uIdx = 0u; uIdx < oDevice.m_vctCreatedPipelines.size(); ++uIdx)
  {
    const render::PipelineDesc3D& roPipe = oDevice.m_vctCreatedPipelines[uIdx];
    const bool bIsMeshPipe = (uIdx >= 5u) && (uIdx < 10u);
    if (bIsMeshPipe)
    {
      REQUIRE(roPipe.vertexStride == static_cast<uint32_t>(sizeof(assets::MeshVertex)));
      REQUIRE(roPipe.attributeCount == 4u);
    }
    else
    {
      REQUIRE(roPipe.vertexStride == 0u);
      REQUIRE(roPipe.attributeCount == 0u);
    }
    REQUIRE(roPipe.depth.format == render::DepthFormat::D32Float);
    REQUIRE(roPipe.depth.test == true);
    REQUIRE(roPipe.depth.compare == render::CompareOp::GreaterOrEqual);
  }
  // Variant 0: Opaque BackCull (depth write ON)
  REQUIRE(oDevice.m_vctCreatedPipelines[0].depth.write == true);
  REQUIRE(oDevice.m_vctCreatedPipelines[0].raster.cull == render::CullMode::Back);
  REQUIRE(oDevice.m_vctCreatedPipelines[0].raster.blend == render::BlendMode::Opaque);
  // Variant 1: Opaque DoubleSided (depth write ON)
  REQUIRE(oDevice.m_vctCreatedPipelines[1].depth.write == true);
  REQUIRE(oDevice.m_vctCreatedPipelines[1].raster.cull == render::CullMode::None);
  REQUIRE(oDevice.m_vctCreatedPipelines[1].raster.blend == render::BlendMode::Opaque);
  // Variant 2..4: Transparent (depth write OFF, Cull None, Alpha / Additive / PremultipliedAlpha)
  REQUIRE(oDevice.m_vctCreatedPipelines[2].depth.write == false);
  REQUIRE(oDevice.m_vctCreatedPipelines[2].raster.cull == render::CullMode::None);
  REQUIRE(oDevice.m_vctCreatedPipelines[2].raster.blend == render::BlendMode::Alpha);
  REQUIRE(oDevice.m_vctCreatedPipelines[3].depth.write == false);
  REQUIRE(oDevice.m_vctCreatedPipelines[3].raster.blend == render::BlendMode::Additive);
  REQUIRE(oDevice.m_vctCreatedPipelines[4].depth.write == false);
  REQUIRE(oDevice.m_vctCreatedPipelines[4].raster.blend == render::BlendMode::PremultipliedAlpha);

  // Verify buffers created: 5 ring SSBOs (Sprite, Cutout, Light, MeshInstance, RibbonNode)
  // + 2 static fallback unit cube mesh buffers (Vertex, Index).
  REQUIRE(oDevice.m_vctCreatedBuffers.size() == 7u);
  for (size_t uIdx = 0u; uIdx < 5u; ++uIdx)
  {
    REQUIRE(oDevice.m_vctCreatedBuffers[uIdx].ring == true);
    REQUIRE(oDevice.m_vctCreatedBuffers[uIdx].usage == render::BufferUsage::Storage);
  }
  REQUIRE(oDevice.m_vctCreatedBuffers[5].ring == false);
  REQUIRE(oDevice.m_vctCreatedBuffers[5].usage == render::BufferUsage::Vertex);
  REQUIRE(oDevice.m_vctCreatedBuffers[6].ring == false);
  REQUIRE(oDevice.m_vctCreatedBuffers[6].usage == render::BufferUsage::Index);

  // Build multi-sprite asset (AlphaTest core + Additive halo on 1 ParticleSet), prewarm & tick.
  psy::CParticleSystemAsset oAsset = MakeMultiSpriteTestAsset();
  REQUIRE(oAsset.GetSet(0u)->m_vctRenderPackers.size() == 2u);
  REQUIRE(oPass.PrewarmAsset(oDevice, oAsset, nullptr, &sError));

  psy::CParticleSystemPool oPool;
  REQUIRE(oPool.Initialize(4u));
  const psy::ParticleSystemInstanceHandle hInst = oPool.Spawn(oAsset);
  REQUIRE(static_cast<bool>(hInst));

  psy::SPsyFrameTime oFrameTime{};
  oFrameTime.m_fScaledDt = 0.016f;
  oFrameTime.m_fUnscaledDt = 0.016f;
  oPool.TickAll(oFrameTime);
  REQUIRE(oPool.TryGet(hInst)->GetTotalAliveParticles() == 5u);

  // Execute frame through CRenderGraph (Vulkan DepthReadOnly path).
  const size_t uPsoCountBeforeFrame = oDevice.m_vctCreatedPipelines.size();
  oDevice.ClearFrameCaptures();
  oDevice.ResetRhiBarrierStats();
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));

  const core::math::Mat4 m4View = core::math::Mat4::LookAt(
      core::math::Vec3(0.0f, 1.0f, 5.0f),
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3::UnitY());
  const core::math::Mat4 m4Proj = core::math::Mat4::PerspectiveReverseZ(
      core::math::kPi / 3.0f,
      16.0f / 9.0f,
      0.1f,
      100.0f);
  oPass.BeginPass(psy::SPsyCameraViewDesc::FromViewAndProj(m4View, m4Proj, core::math::Vec3(0.0f, 1.0f, 5.0f)));

  // 5 particles x 2 RenderModule:Sprite bindings = 10 packed particles (5 opaque, 5 transparent).
  const uint32_t uSubmitted = oPass.SubmitPool(oDevice, oPool);
  REQUIRE(uSubmitted == 10u);
  REQUIRE(oPass.GetPendingOpaqueBatchCount() == 1u);
  REQUIRE(oPass.GetPendingTransparentBatchCount() == 1u);
  REQUIRE(oPass.GetPendingOpaqueParticleCount() == 5u);
  REQUIRE(oPass.GetPendingTransparentParticleCount() == 5u);

  render::CRenderGraph oGraph;
  const render::RGResourceHandle hColor = oGraph.ImportBackbuffer();
  const render::RGResourceHandle hDepth = oGraph.ImportDepthTexture("MainDepth");
  const psy::SPsyRenderGraphPasses oRgPasses = oPass.AddPassesToRenderGraph(
      oGraph,
      oDevice,
      hColor,
      hDepth,
      640,
      360,
      render::ELoadOp::Clear,
      render::Color{0, 0, 0, 255},
      render::ELoadOp::Clear);

  // Vulkan path: no depth copy pass, sampled depth is the original hDepth.
  REQUIRE(static_cast<bool>(oRgPasses.m_hOpaquePass));
  REQUIRE_FALSE(static_cast<bool>(oRgPasses.m_hDepthCopyPass));
  REQUIRE(static_cast<bool>(oRgPasses.m_hTransparentPass));
  REQUIRE(oRgPasses.m_hSampledDepth == hDepth);

  REQUIRE(oGraph.Compile());
  REQUIRE(oGraph.Execute(oDevice));
  oDevice.EndFrame();

  // Zero runtime PSO creation hitches!
  REQUIRE(oDevice.m_vctCreatedPipelines.size() == uPsoCountBeforeFrame);

  // Verify Vulkan DepthReadOnly synchronization & zero depth copies.
  const render::SRhiBarrierStats oBarrierStats = oDevice.GetRhiBarrierStats();
  REQUIRE(oBarrierStats.m_uToDepthReadOnlyCount >= 1u);
  REQUIRE(oBarrierStats.m_uDepthCopyCount == 0u);
  REQUIRE(oDevice.m_uDepthCopyCalls == 0u);

  REQUIRE(oDevice.m_vctRenderPasses.size() == 2u);
  REQUIRE(oDevice.m_vctRenderPasses[0].m_bDepthReadOnly == false);
  REQUIRE(oDevice.m_vctRenderPasses[1].m_bDepthReadOnly == true);

  // Verify pure Vertex-Pulling draws: 5 * 6 = 30 (opaque quad) + 5 * 12 = 60 (transparent cutout) = 90 verts.
  REQUIRE(oDevice.m_vctDraws.size() == 2u);
  REQUIRE(oDevice.m_vctDraws[0].vertices.buffer.id == 0u);
  REQUIRE(oDevice.m_vctDraws[0].vertexCount == 30u);
  REQUIRE(oDevice.m_vctDraws[0].instanceCount == 1u);
  REQUIRE(oDevice.m_vctDraws[1].vertices.buffer.id == 0u);
  REQUIRE(oDevice.m_vctDraws[1].vertexCount == 60u);
  REQUIRE(oDevice.m_vctDraws[1].instanceCount == 1u);

  // Verify push constants: opaque disables depth sampling, transparent gets valid default depth bindless index.
  REQUIRE(oDevice.m_vctPushConstants.size() == 2u);
  REQUIRE(oDevice.m_vctPushConstants[0].m_uIndexCountPerSprite == 6u);
  REQUIRE(oDevice.m_vctPushConstants[0].m_uDepthTextureIndex == render::kInvalidBindlessIndex);
  REQUIRE(oDevice.m_vctPushConstants[1].m_uIndexCountPerSprite == 12u);
  REQUIRE(oDevice.m_vctPushConstants[1].m_uDepthTextureIndex != render::kInvalidBindlessIndex);

  const psy::SPsyRenderStats oStats = oPass.GetLastFrameStats();
  REQUIRE(oStats.m_uOpaqueBatchCount == 1u);
  REQUIRE(oStats.m_uTransparentBatchCount == 1u);
  REQUIRE(oStats.m_uOpaqueParticleCount == 5u);
  REQUIRE(oStats.m_uTransparentParticleCount == 5u);
  REQUIRE(oStats.m_uTotalVerticesPulled == 90u);
  REQUIRE(oStats.m_uRingBytesUploaded == 10u * sizeof(psy::SGpuParticleRenderData));
  REQUIRE(oStats.m_bUsedDepthReadOnly == true);
  REQUIRE(oStats.m_bUsedDepthCopy == false);

  oGraph.ReleaseTransientResources(oDevice);
  oPass.Shutdown(oDevice);
  oPool.Shutdown();
  oDevice.Shutdown();
}

TEST_CASE("F6-03a: CPsyRenderPass Metal depth-copy Soft-Particles path and multi-frame ring cycling",
          "[psy][render][F6-03a]")
{
  CSpyRenderDevice oDevice(false); // Simulate Metal: SupportsSimultaneousDepthReadAndTest() == false
  render::WindowDesc oWinDesc{};
  oWinDesc.width = 320;
  oWinDesc.height = 180;
  REQUIRE(oDevice.Initialize(oWinDesc));

  psy::CPsyRenderPass oPass;
  psy::SPsyRenderPassConfig oPassCfg{};
  oPassCfg.m_uMaxParticlesPerFrame = 64u;
  oPassCfg.m_uMaxBatchesPerFrame = 16u;
  oPassCfg.m_bEnableSoftParticles = true;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Metal, oPassCfg));

  render::CRenderGraph oGraph;

  // Run 3 consecutive frames (> kMaxFramesInFlight = 2) to verify ring SSBO recycling & transient depth copy reuse.
  for (uint32_t uFrame = 0u; uFrame < 3u; ++uFrame)
  {
    oDevice.ClearFrameCaptures();
    oDevice.ResetRhiBarrierStats();
    REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));

    psy::SPsyCameraViewDesc oCam{};
    psy::MakeReverseZLinearizationParamsFromNearFar(0.1f, 50.0f, oCam.m_fProj22, oCam.m_fProj32);
    oPass.BeginPass(oCam);

    psy::SGpuParticleRenderData aParticles[4]{};
    for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
    {
      aParticles[uIdx].m_v4PositionAndRoll = core::math::Vec4(static_cast<float>(uIdx), 0.0f, -3.0f, 0.0f);
      aParticles[uIdx].m_v4SizeAndFade = core::math::Vec4(1.0f, 1.0f, 0.6f, 0.0f);
      aParticles[uIdx].m_uRenderFlags =
          psy::PackGpuParticleRenderFlags(psy::EPsyBlendMode::PremultipliedAlpha, true);
      aParticles[uIdx].m_uParticleId = uIdx + 1u;
    }

    psy::SPsyDrawBatchDesc oBatchDesc{};
    oBatchDesc.m_eBlendMode = psy::EPsyBlendMode::PremultipliedAlpha;
    oBatchDesc.m_bSoftParticles = true;
    oBatchDesc.m_uIndexCountPerSprite = 18u; // Max cutout fan vertex count
    REQUIRE(oPass.SubmitBatch(aParticles, 4u, oBatchDesc));

    oGraph.Reset();
    const render::RGResourceHandle hColor = oGraph.ImportBackbuffer();
    const render::RGResourceHandle hDepth = oGraph.ImportDepthTexture("MainDepth");
    const psy::SPsyRenderGraphPasses oRgPasses = oPass.AddPassesToRenderGraph(
        oGraph,
        oDevice,
        hColor,
        hDepth,
        320,
        180,
        render::ELoadOp::Clear,
        render::Color{0, 0, 0, 255},
        render::ELoadOp::Clear);

    // Metal path: explicit PsyDepthCopyPass inserted before PsyTransparentPass.
    REQUIRE(static_cast<bool>(oRgPasses.m_hOpaquePass));
    REQUIRE(static_cast<bool>(oRgPasses.m_hDepthCopyPass));
    REQUIRE(static_cast<bool>(oRgPasses.m_hTransparentPass));
    REQUIRE(oRgPasses.m_hSampledDepth != hDepth);

    REQUIRE(oGraph.Compile());
    const auto& rvctOrder = oGraph.GetExecutionOrder();
    REQUIRE(rvctOrder.size() == 3u);
    REQUIRE(rvctOrder[0] == oRgPasses.m_hOpaquePass.m_uIndex);
    REQUIRE(rvctOrder[1] == oRgPasses.m_hDepthCopyPass.m_uIndex);
    REQUIRE(rvctOrder[2] == oRgPasses.m_hTransparentPass.m_uIndex);

    REQUIRE(oGraph.Execute(oDevice));
    oDevice.EndFrame();

    const render::SRhiBarrierStats oBarrierStats = oDevice.GetRhiBarrierStats();
    REQUIRE(oBarrierStats.m_uDepthCopyCount == 1u);
    REQUIRE(oDevice.m_uDepthCopyCalls == 1u);

    REQUIRE(oDevice.m_vctDraws.size() == 1u);
    REQUIRE(oDevice.m_vctDraws[0].vertices.buffer.id == 0u);
    REQUIRE(oDevice.m_vctDraws[0].vertexCount == 4u * 18u);

    REQUIRE(oDevice.m_vctPushConstants.size() == 1u);
    REQUIRE(oDevice.m_vctPushConstants[0].m_uIndexCountPerSprite == 18u);
    REQUIRE(oDevice.m_vctPushConstants[0].m_uDepthTextureIndex != render::kInvalidBindlessIndex);

    const psy::SPsyRenderStats oStats = oPass.GetLastFrameStats();
    REQUIRE(oStats.m_uTransparentBatchCount == 1u);
    REQUIRE(oStats.m_uTransparentParticleCount == 4u);
    REQUIRE(oStats.m_uTotalVerticesPulled == 72u);
    REQUIRE(oStats.m_bUsedDepthCopy == true);
    REQUIRE(oStats.m_bUsedDepthReadOnly == false);
  }

  oGraph.ReleaseTransientResources(oDevice);
  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE("F6-03b: Billboard basis modes, pivot-before-roll/scale, and anti-NaN collinearity guards",
          "[psy][render][F6-03b]")
{
  const core::math::Vec3 v3CamRight(1.0f, 0.0f, 0.0f);
  const core::math::Vec3 v3CamUp(0.0f, 1.0f, 0.0f);
  const core::math::Vec3 v3CamPos(0.0f, 0.0f, 10.0f);
  const core::math::Vec3 v3Center(0.0f, 0.0f, 0.0f);

  auto fnCheckOrthonormal = [](const psy::SPsyBillboardBasis& _roB) {
    REQUIRE(std::isfinite(_roB.m_v3Right.m_fX));
    REQUIRE(std::isfinite(_roB.m_v3Right.m_fY));
    REQUIRE(std::isfinite(_roB.m_v3Right.m_fZ));
    REQUIRE(std::isfinite(_roB.m_v3Up.m_fX));
    REQUIRE(std::isfinite(_roB.m_v3Up.m_fY));
    REQUIRE(std::isfinite(_roB.m_v3Up.m_fZ));
    REQUIRE(std::isfinite(_roB.m_v3Normal.m_fX));
    REQUIRE(std::isfinite(_roB.m_v3Normal.m_fY));
    REQUIRE(std::isfinite(_roB.m_v3Normal.m_fZ));
    REQUIRE(_roB.m_v3Right.Length() == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(_roB.m_v3Up.Length() == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(_roB.m_v3Normal.Length() == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(std::fabs(core::math::Dot(_roB.m_v3Right, _roB.m_v3Up)) < 1e-4f);
    REQUIRE(std::fabs(core::math::Dot(_roB.m_v3Right, _roB.m_v3Normal)) < 1e-4f);
    REQUIRE(std::fabs(core::math::Dot(_roB.m_v3Up, _roB.m_v3Normal)) < 1e-4f);
    // Right-handed check: dot(cross(Right, Up), Normal) == +1.
    REQUIRE(core::math::Dot(core::math::Cross(_roB.m_v3Right, _roB.m_v3Up), _roB.m_v3Normal) ==
            Catch::Approx(1.0f).margin(1e-4f));
  };

  // 1. CameraFacing
  {
    const psy::SPsyBillboardBasis oBasis = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::CameraFacing,
        v3Center,
        core::math::Vec3::Zero(),
        v3CamRight,
        v3CamUp,
        v3CamPos);
    fnCheckOrthonormal(oBasis);
    REQUIRE(oBasis.m_v3Right.m_fX == Catch::Approx(1.0f));
    REQUIRE(oBasis.m_v3Up.m_fY == Catch::Approx(1.0f));
    REQUIRE(oBasis.m_v3Normal.m_fZ == Catch::Approx(1.0f));
  }

  // 2. VelocityAligned (normal velocity + zero velocity fallback + collinear with view fallback)
  {
    const psy::SPsyBillboardBasis oBasis = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::VelocityAligned,
        v3Center,
        core::math::Vec3(0.0f, 5.0f, 0.0f),
        v3CamRight,
        v3CamUp,
        v3CamPos);
    fnCheckOrthonormal(oBasis);
    REQUIRE(oBasis.m_v3Up.m_fY == Catch::Approx(1.0f));
    REQUIRE(oBasis.m_v3Right.m_fX == Catch::Approx(1.0f));

    // Near-zero velocity -> stable fallback to CameraFacing (no NaN)
    const psy::SPsyBillboardBasis oZeroVel = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::VelocityAligned,
        v3Center,
        core::math::Vec3(1e-9f, 0.0f, 0.0f),
        v3CamRight,
        v3CamUp,
        v3CamPos);
    fnCheckOrthonormal(oZeroVel);
    REQUIRE(oZeroVel.m_v3Right.m_fX == Catch::Approx(1.0f));
    REQUIRE(oZeroVel.m_v3Up.m_fY == Catch::Approx(1.0f));

    // Velocity collinear with toCam (+Z) -> stable non-NaN orthonormal fallback
    const psy::SPsyBillboardBasis oCollinearVel = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::VelocityAligned,
        v3Center,
        core::math::Vec3(0.0f, 0.0f, 8.0f),
        v3CamRight,
        v3CamUp,
        v3CamPos);
    fnCheckOrthonormal(oCollinearVel);
    REQUIRE(oCollinearVel.m_v3Up.m_fZ == Catch::Approx(1.0f));
  }

  // 3. WorldAligned (XZ ground plane with +Y normal, plus zero normal fallback)
  {
    const psy::SPsyBillboardBasis oGround = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::WorldAligned,
        v3Center,
        core::math::Vec3(0.0f, 1.0f, 0.0f),
        v3CamRight,
        v3CamUp,
        v3CamPos);
    fnCheckOrthonormal(oGround);
    REQUIRE(oGround.m_v3Normal.m_fY == Catch::Approx(1.0f));
    REQUIRE(oGround.m_v3Right.m_fX == Catch::Approx(1.0f));
    REQUIRE(oGround.m_v3Up.m_fZ == Catch::Approx(-1.0f));

    const psy::SPsyBillboardBasis oZeroNorm = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::WorldAligned,
        v3Center,
        core::math::Vec3::Zero(),
        v3CamRight,
        v3CamUp,
        v3CamPos);
    fnCheckOrthonormal(oZeroNorm);
    REQUIRE(oZeroNorm.m_v3Normal.m_fY == Catch::Approx(1.0f));
  }

  // 4. Axial (fixed +Y axis, plus camera directly above particle looking straight down +Y)
  {
    const psy::SPsyBillboardBasis oAxial = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::Axial,
        v3Center,
        core::math::Vec3(0.0f, 1.0f, 0.0f),
        v3CamRight,
        v3CamUp,
        core::math::Vec3(10.0f, 0.0f, 0.0f));
    fnCheckOrthonormal(oAxial);
    REQUIRE(oAxial.m_v3Up.m_fY == Catch::Approx(1.0f));
    // Facing camera at +X means normal points toward +X.
    REQUIRE(oAxial.m_v3Normal.m_fX == Catch::Approx(1.0f));

    // Collinear view: camera directly on +Y axis looking down
    const psy::SPsyBillboardBasis oAxialCollinear = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::Axial,
        v3Center,
        core::math::Vec3(0.0f, 1.0f, 0.0f),
        v3CamRight,
        core::math::Vec3(0.0f, 0.0f, -1.0f),
        core::math::Vec3(0.0f, 10.0f, 0.0f));
    fnCheckOrthonormal(oAxialCollinear);
    REQUIRE(oAxialCollinear.m_v3Up.m_fY == Catch::Approx(1.0f));

    // Camera on top of particle (zero toCam)
    const psy::SPsyBillboardBasis oSamePos = psy::ComputePsyBillboardBasis(
        psy::EPsyBillboardMode::Axial,
        v3Center,
        core::math::Vec3(0.0f, 1.0f, 0.0f),
        v3CamRight,
        v3CamUp,
        v3Center);
    fnCheckOrthonormal(oSamePos);
  }

  // 5. Pivot applied in local space BEFORE roll rotation and scaling
  {
    const psy::SPsyBillboardBasis oBasis{};
    // Pivot at bottom-center (0, -0.5): bottom-left corner (-0.5, -0.5) shifts to (-0.5, 0.0).
    // With 90 deg CCW roll (+pi/2), (-0.5, 0.0) rotates to (0.0, -0.5).
    // Scaled by (width=2, height=4) -> (0.0, -2.0).
    const core::math::Vec3 v3Pos = psy::ComputePsyBillboardVertexPosition(
        core::math::Vec3(1.0f, 2.0f, 3.0f),
        oBasis,
        core::math::Vec2(-0.5f, -0.5f),
        core::math::Vec2(0.0f, -0.5f),
        core::math::kHalfPi,
        2.0f,
        4.0f);
    REQUIRE(v3Pos.m_fX == Catch::Approx(1.0f).margin(1e-4f));
    REQUIRE(v3Pos.m_fY == Catch::Approx(0.0f).margin(1e-4f));
    REQUIRE(v3Pos.m_fZ == Catch::Approx(3.0f).margin(1e-4f));

    // Pivot point itself (localCorner == pivot) must stay fixed at worldCenter for any roll & scale!
    const core::math::Vec3 v3PivotFixed = psy::ComputePsyBillboardVertexPosition(
        core::math::Vec3(5.0f, -3.0f, 2.0f),
        oBasis,
        core::math::Vec2(0.25f, -0.5f),
        core::math::Vec2(0.25f, -0.5f),
        1.2345f,
        10.0f,
        20.0f);
    REQUIRE(v3PivotFixed.m_fX == Catch::Approx(5.0f).margin(1e-5f));
    REQUIRE(v3PivotFixed.m_fY == Catch::Approx(-3.0f).margin(1e-5f));
    REQUIRE(v3PivotFixed.m_fZ == Catch::Approx(2.0f).margin(1e-5f));
  }
}

TEST_CASE("F6-03b: Flipbook UV half-texel Clamp and multi-frame packing", "[psy][render][F6-03b]")
{
  // 4x4 atlas on a 256x256 texture -> each cell is 64x64 texels (0.25 UV wide), half-texel = 0.5 / 256.
  const core::math::Vec4 v4Cell1(0.25f, 0.0f, 0.25f, 0.25f);
  const float fHalfTexel = 0.5f / 256.0f;

  // Local UV (0, 0) clamps strictly inside cell min + halfTexel.
  const core::math::Vec2 v2MinClamped = psy::ClampFlipbookCellUv(core::math::Vec2(0.0f, 0.0f), v4Cell1, 256u, 256u);
  REQUIRE(v2MinClamped.m_fX == Catch::Approx(0.25f + fHalfTexel).margin(1e-6f));
  REQUIRE(v2MinClamped.m_fY == Catch::Approx(0.0f + fHalfTexel).margin(1e-6f));

  // Local UV (1, 1) clamps strictly inside cell max - halfTexel.
  const core::math::Vec2 v2MaxClamped = psy::ClampFlipbookCellUv(core::math::Vec2(1.0f, 1.0f), v4Cell1, 256u, 256u);
  REQUIRE(v2MaxClamped.m_fX == Catch::Approx(0.50f - fHalfTexel).margin(1e-6f));
  REQUIRE(v2MaxClamped.m_fY == Catch::Approx(0.25f - fHalfTexel).margin(1e-6f));

  // Out-of-range local UV (-0.2, 1.5) cannot bleed into adjacent cells.
  const core::math::Vec2 v2OutClamped = psy::ClampFlipbookCellUv(core::math::Vec2(-0.2f, 1.5f), v4Cell1, 256u, 256u);
  REQUIRE(v2OutClamped.m_fX >= 0.25f + fHalfTexel - 1e-6f);
  REQUIRE(v2OutClamped.m_fY <= 0.25f - fHalfTexel + 1e-6f);

  // Sub-texel cell safety: 1x1 texture with a tiny 0.25 cell clamps to cell midpoint without inversion/NaN.
  const core::math::Vec2 v2SubTexel = psy::ClampFlipbookCellUv(core::math::Vec2(0.0f, 1.0f), v4Cell1, 1u, 1u);
  REQUIRE(std::isfinite(v2SubTexel.m_fX));
  REQUIRE(std::isfinite(v2SubTexel.m_fY));
  REQUIRE(v2SubTexel.m_fX == Catch::Approx(0.375f).margin(1e-6f));
  REQUIRE(v2SubTexel.m_fY == Catch::Approx(0.125f).margin(1e-6f));

  // Verify PackPsySpriteParticles packs SubUvFrame into frame0, frame1, and frameBlend.
  psy::CChannelRegistry oRegistry;
  const psy::ChannelId aChannels[] = {
      psy::ToChannelId(psy::EBuiltInChannel::PosX),
      psy::ToChannelId(psy::EBuiltInChannel::PosY),
      psy::ToChannelId(psy::EBuiltInChannel::PosZ),
      psy::ToChannelId(psy::EBuiltInChannel::SubUvFrame),
  };
  psy::SParticleStorageConfig oCfg{};
  oCfg.m_uMaxParticles = 4u;
  oCfg.m_puChannels = aChannels;
  oCfg.m_uChannelCount = 4u;
  oCfg.m_pRegistry = &oRegistry;

  psy::CParticleStorage oStorage;
  REQUIRE(oStorage.Initialize(oCfg));
  REQUIRE(oStorage.Spawn(1u).m_uSpawnedCount == 1u);

  float* pfSubUv = oStorage.GetStore().GetFloat(psy::EBuiltInChannel::SubUvFrame);
  REQUIRE(pfSubUv != nullptr);
  pfSubUv[0] = 5.4f; // Frame 5 (col=1, row=1 in 4x2 grid) blending 0.4 toward Frame 6 (col=2, row=1)

  psy::SPsySpriteRenderModuleDesc oMod{};
  oMod.m_uFlipbookColumns = 4u;
  oMod.m_uFlipbookRows = 2u;
  oMod.m_fFrameBlending = 1.0f;

  psy::SGpuParticleRenderData oOut{};
  const uint32_t uPacked = psy::PackPsySpriteParticles(
      oMod,
      oStorage,
      oStorage.GetActiveSpans(),
      psy::ESimulationSpace::World,
      core::math::Mat4::Identity(),
      7u,
      &oOut,
      1u);
  REQUIRE(uPacked == 1u);
  REQUIRE((oOut.m_uRenderFlags & psy::kGpuParticleFlagFlipbookBlend) != 0u);
  // Frame 5 in 4x2: col = 1 -> u0 = 0.25, row = 1 -> v0 = 0.5, scale = (0.25, 0.5)
  REQUIRE(oOut.m_v4UvRect.m_fX == Catch::Approx(0.25f));
  REQUIRE(oOut.m_v4UvRect.m_fY == Catch::Approx(0.50f));
  REQUIRE(oOut.m_v4UvRect.m_fZ == Catch::Approx(0.25f));
  REQUIRE(oOut.m_v4UvRect.m_fW == Catch::Approx(0.50f));
  // Frame 6 in 4x2: col = 2 -> u1 = 0.50, row = 1 -> v1 = 0.5
  REQUIRE(oOut.m_v4UvRectNext.m_fX == Catch::Approx(0.50f));
  REQUIRE(oOut.m_v4UvRectNext.m_fY == Catch::Approx(0.50f));
  REQUIRE(oOut.m_v4AxisAndBlend.m_fW == Catch::Approx(0.4f).margin(1e-5f));
}

TEST_CASE("F6-03b: Lit mode F3-02 Light SSBO sync, slot 2 binding, and wrap diffuse math",
          "[psy][render][F6-03b]")
{
  // Build ECS registry with 1 directional light + 1 point light (F3-02).
  ecs::CRegistry oRegistry;
  const ecs::Entity oDirEntity = oRegistry.CreateEntity();
  {
    auto& roTr = oRegistry.Emplace<scene::Transform>(oDirEntity);
    scene::CTransformHierarchy::SetLocalRotation(
        roTr,
        core::math::Quat::FromAxisAngle(core::math::Vec3::UnitX(), -core::math::kHalfPi));
    auto& roLight = oRegistry.Emplace<scene::Light>(oDirEntity);
    roLight.m_eType = scene::ELightType::Directional;
    roLight.m_v3Color = core::math::Vec3(1.0f, 0.9f, 0.8f);
    roLight.m_fIntensity = 2.0f;
    roLight.m_bEnabled = true;
  }
  const ecs::Entity oPointEntity = oRegistry.CreateEntity();
  {
    auto& roTr = oRegistry.Emplace<scene::Transform>(oPointEntity);
    scene::CTransformHierarchy::SetLocalPosition(roTr, core::math::Vec3(0.0f, 2.0f, 0.0f));
    auto& roLight = oRegistry.Emplace<scene::Light>(oPointEntity);
    roLight.m_eType = scene::ELightType::Point;
    roLight.m_v3Color = core::math::Vec3(0.2f, 0.6f, 1.0f);
    roLight.m_fIntensity = 5.0f;
    roLight.m_fRange = 10.0f;
    roLight.m_bEnabled = true;
  }
  scene::CTransformHierarchy oHierarchy;
  oHierarchy.UpdateWorldTransforms(oRegistry);

  CSpyRenderDevice oDevice(true);
  render::WindowDesc oWinDesc{};
  oWinDesc.width = 320;
  oWinDesc.height = 180;
  REQUIRE(oDevice.Initialize(oWinDesc));

  psy::CPsyRenderPass oPass;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Vulkan));

  const render::SLightSyncStats oLightStats = oPass.SyncLights(oRegistry);
  REQUIRE(oLightStats.m_uActiveDirectionalLights == 1u);
  REQUIRE(oLightStats.m_uUploadedPointLights == 1u);

  // Verify wrap diffuse evaluation is positive & strictly brighter than ambient alone.
  const core::math::Vec3 v3Lit = psy::EvaluatePsySpriteWrapLighting(
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3(0.0f, 1.0f, 0.0f),
      oPass.GetLightScene(),
      0.5f);
  REQUIRE(std::isfinite(v3Lit.m_fX));
  REQUIRE(std::isfinite(v3Lit.m_fY));
  REQUIRE(std::isfinite(v3Lit.m_fZ));
  REQUIRE(v3Lit.m_fX > 0.1f);
  REQUIRE(v3Lit.m_fZ > 0.1f);

  // Verify executing a batch binds both slot 0 (particles) and slot 2 (F3-02 lights) with zero extra RG passes.
  oDevice.ClearFrameCaptures();
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  oPass.BeginPass(psy::SPsyCameraViewDesc{});

  psy::SGpuParticleRenderData oLitParticle{};
  oLitParticle.m_uRenderFlags = psy::PackGpuParticleRenderFlags(
      psy::EPsyBlendMode::AlphaBlend,
      false,
      true,
      false,
      psy::EPsyBillboardMode::CameraFacing,
      psy::EPsyProceduralShape::SoftCircle);
  oLitParticle.m_uAuxData0 = psy::PackPsyLightingWrapAux(0.6f);
  REQUIRE(psy::UnpackPsyLightingWrapAux(oLitParticle.m_uAuxData0) == Catch::Approx(0.6f).margin(1e-4f));
  REQUIRE(psy::UnpackPsyLightingWrapAux(0u) == Catch::Approx(psy::kPsyDefaultLightingWrap));

  psy::SPsyDrawBatchDesc oBatchDesc{};
  oBatchDesc.m_eBlendMode = psy::EPsyBlendMode::AlphaBlend;
  REQUIRE(oPass.SubmitBatch(&oLitParticle, 1u, oBatchDesc));
  oPass.ExecuteTransparent(oDevice);
  oDevice.EndFrame();

  bool bBoundSlot0 = false;
  bool bBoundSlot2 = false;
  for (uint32_t uSlot : oDevice.m_vctBoundStorageSlots)
  {
    if (uSlot == psy::kPsyParticleStorageSlot)
    {
      bBoundSlot0 = true;
    }
    if (uSlot == render::kPbrLightStorageSlot)
    {
      bBoundSlot2 = true;
    }
  }
  REQUIRE(bBoundSlot0);
  REQUIRE(bBoundSlot2);

  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE("F6-03b: PsyLoader JSON parses billboard, pivot, Lit, procedural shapes, and flipbook params",
          "[psy][render][F6-03b]")
{
  const char* pJson = R"json(
  {
    "schemaVersion": 1,
    "name": "F6_03b_ShaderFeatures",
    "system": {
      "duration": 4.0,
      "loop": true,
      "simulationSpace": "World"
    },
    "sets": [
      {
        "name": "SparksAndSmoke",
        "maxParticles": 16,
        "duration": 4.0,
        "loop": true,
        "initialBurstCount": 2,
        "channels": [
          "Particle.PosX", "Particle.PosY", "Particle.PosZ",
          "Particle.VelX", "Particle.VelY", "Particle.VelZ",
          "Particle.ColorR", "Particle.ColorG", "Particle.ColorB", "Particle.ColorA",
          "Particle.SizeX", "Particle.SizeY", "Particle.Roll", "Particle.SubUvFrame"
        ],
        "modules": [
          {
            "stage": "Render",
            "type": "Sprite",
            "params": {
              "blendMode": "Additive",
              "billboardMode": "VelocityAligned",
              "pivot": [0.0, -0.5],
              "velocityStretch": 0.25,
              "proceduralShape": "Spark4Point",
              "sharpness": 8.0,
              "coreRadius": 0.3,
              "lit": false
            }
          },
          {
            "stage": "Render",
            "type": "RenderSprite",
            "params": {
              "blendMode": "AlphaBlend",
              "billboardMode": "Axial",
              "alignmentAxis": [0.0, 1.0, 0.0],
              "lit": true,
              "lightingWrap": 0.75,
              "proceduralShape": "NoiseDissolve",
              "dissolveThreshold": 0.4,
              "noiseScale": 6.0,
              "flipbookGrid": [4, 4],
              "frameBlending": 0.8
            }
          }
        ]
      }
    ]
  }
  )json";

  psy::CParticleSystemAsset oAsset;
  psy::SPsyLoadResult oLoadRes{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(pJson, oAsset, &oLoadRes));
  REQUIRE(oLoadRes.m_bSuccess);
  REQUIRE(psy::BindDeclarativeModules(oAsset));

  const psy::SParticleSetAssetDesc* pSet = oAsset.GetSet(0u);
  REQUIRE(pSet != nullptr);
  REQUIRE(pSet->m_vctRenderPackers.size() == 2u);

  // Module 0: VelocityAligned Additive Spark4Point (Unlit)
  const psy::SPsySpriteRenderModuleDesc* pMod0 =
      psy::TryGetSpriteRenderModuleDesc(pSet->m_vctRenderPackers[0]);
  REQUIRE(pMod0 != nullptr);
  REQUIRE(pMod0->m_eBlendMode == psy::EPsyBlendMode::Additive);
  REQUIRE(pMod0->m_eBillboardMode == psy::EPsyBillboardMode::VelocityAligned);
  REQUIRE(pMod0->m_v2Pivot.m_fX == Catch::Approx(0.0f));
  REQUIRE(pMod0->m_v2Pivot.m_fY == Catch::Approx(-0.5f));
  REQUIRE(pMod0->m_fVelocityStretch == Catch::Approx(0.25f));
  REQUIRE(pMod0->m_eProceduralShape == psy::EPsyProceduralShape::Spark4Point);
  REQUIRE(pMod0->m_fProceduralParam0 == Catch::Approx(8.0f));
  REQUIRE(pMod0->m_fProceduralParam1 == Catch::Approx(0.3f));
  REQUIRE(pMod0->m_bLit == false);

  // Module 1: Axial Lit NoiseDissolve + 4x4 Flipbook blending
  const psy::SPsySpriteRenderModuleDesc* pMod1 =
      psy::TryGetSpriteRenderModuleDesc(pSet->m_vctRenderPackers[1]);
  REQUIRE(pMod1 != nullptr);
  REQUIRE(pMod1->m_eBlendMode == psy::EPsyBlendMode::AlphaBlend);
  REQUIRE(pMod1->m_eBillboardMode == psy::EPsyBillboardMode::Axial);
  REQUIRE(pMod1->m_v3AlignmentAxis.m_fY == Catch::Approx(1.0f));
  REQUIRE(pMod1->m_bLit == true);
  REQUIRE(pMod1->m_fLightingWrap == Catch::Approx(0.75f));
  REQUIRE(pMod1->m_eProceduralShape == psy::EPsyProceduralShape::NoiseDissolve);
  REQUIRE(pMod1->m_fProceduralParam0 == Catch::Approx(0.4f));
  REQUIRE(pMod1->m_fProceduralParam1 == Catch::Approx(6.0f));
  REQUIRE(pMod1->m_uFlipbookColumns == 4u);
  REQUIRE(pMod1->m_uFlipbookRows == 4u);
  REQUIRE(pMod1->m_fFrameBlending == Catch::Approx(0.8f));
}

// =============================================================================
// F6-03c Tests: Two-Level Transparency Sorting & Particle Cutouts
// =============================================================================

TEST_CASE("F6-03c: Two-level transparency sorting (global + intra-set) without mutating SoA",
          "[psy][render][F6-03c]")
{
  // Verify ShouldSortPsyParticles policy matrix.
  REQUIRE_FALSE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::Opaque, psy::EPsySortMode::Auto));
  REQUIRE_FALSE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::AlphaTest, psy::EPsySortMode::Auto));
  REQUIRE_FALSE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::Additive, psy::EPsySortMode::Auto));
  REQUIRE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::AlphaBlend, psy::EPsySortMode::Auto));
  REQUIRE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::PremultipliedAlpha, psy::EPsySortMode::Auto));

  REQUIRE_FALSE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::AlphaBlend, psy::EPsySortMode::None));
  REQUIRE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::Additive, psy::EPsySortMode::BackToFront));
  REQUIRE_FALSE(psy::ShouldSortPsyParticles(psy::EPsyBlendMode::Opaque, psy::EPsySortMode::BackToFront));

  // Build a CParticleStorage with 4 particles at distinct Z positions and verify:
  // 1) Intra-set gather sorts back-to-front when camera moves from +Z to -Z.
  // 2) ChannelStore SoA order & ParticleIDs are NEVER mutated.
  psy::CChannelRegistry oRegistry;
  const psy::ChannelId aChannels[] = {
      psy::ToChannelId(psy::EBuiltInChannel::PosX),
      psy::ToChannelId(psy::EBuiltInChannel::PosY),
      psy::ToChannelId(psy::EBuiltInChannel::PosZ),
      psy::ToChannelId(psy::EBuiltInChannel::ColorR),
      psy::ToChannelId(psy::EBuiltInChannel::ColorG),
      psy::ToChannelId(psy::EBuiltInChannel::ColorB),
      psy::ToChannelId(psy::EBuiltInChannel::ColorA),
      psy::ToChannelId(psy::EBuiltInChannel::SizeX),
      psy::ToChannelId(psy::EBuiltInChannel::SizeY),
  };

  psy::SParticleStorageConfig oStorageCfg{};
  oStorageCfg.m_uMaxParticles = 16u;
  oStorageCfg.m_eCompactionMode = psy::ECompactionMode::OverwriteAndPop;
  oStorageCfg.m_puChannels = aChannels;
  oStorageCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  oStorageCfg.m_pRegistry = &oRegistry;

  psy::CParticleStorage oStorage;
  REQUIRE(oStorage.Initialize(oStorageCfg));
  REQUIRE(oStorage.Spawn(4u).m_uSpawnedCount == 4u);

  psy::SPsySpriteRenderModuleDesc oAlphaMod{};
  oAlphaMod.m_eBlendMode = psy::EPsyBlendMode::AlphaBlend;
  oAlphaMod.m_eSortMode = psy::EPsySortMode::Auto;

  psy::CChannelStore& roStore = oStorage.GetStore();
  float* pfPosZ = roStore.GetFloat(psy::EBuiltInChannel::PosZ);
  float* pfColorA = roStore.GetFloat(psy::EBuiltInChannel::ColorA);
  uint32_t* puFlags = roStore.GetUInt(psy::EBuiltInChannel::Flags);
  const uint32_t* puIds = roStore.GetUInt(psy::EBuiltInChannel::ParticleId);
  REQUIRE(pfPosZ != nullptr);
  REQUIRE(pfColorA != nullptr);
  REQUIRE(puFlags != nullptr);
  REQUIRE(puIds != nullptr);

  // Place particles in scrambled Z order: slot 0 at z=2, slot 1 at z=-5, slot 2 at z=8, slot 3 at z=0.
  const float afInitialZ[4] = {2.0f, -5.0f, 8.0f, 0.0f};
  uint32_t auInitialIds[4]{};
  for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
  {
    pfPosZ[uIdx] = afInitialZ[uIdx];
    pfColorA[uIdx] = 1.0f;
    puFlags[uIdx] = psy::kParticleFlagVisible;
    auInitialIds[uIdx] = puIds[uIdx];
  }

  // Camera at (0, 0, +20): farthest is z=-5 (distSq=625), then z=0 (400), z=2 (324), z=8 (144).
  psy::SPsySortKey aScratch[4]{};
  psy::SGpuParticleRenderData aOutPosZ[4]{};
  const uint32_t uCountA = psy::PackPsySpriteParticlesSorted(
      oAlphaMod,
      oStorage,
      oStorage.GetActiveSpans(),
      psy::ESimulationSpace::World,
      core::math::Mat4::Identity(),
      core::math::Vec3(0.0f, 0.0f, 20.0f),
      render::kInvalidBindlessIndex,
      aScratch,
      4u,
      aOutPosZ,
      4u);
  REQUIRE(uCountA == 4u);
  REQUIRE(aOutPosZ[0].m_v4PositionAndRoll.m_fZ == Catch::Approx(-5.0f));
  REQUIRE(aOutPosZ[1].m_v4PositionAndRoll.m_fZ == Catch::Approx(0.0f));
  REQUIRE(aOutPosZ[2].m_v4PositionAndRoll.m_fZ == Catch::Approx(2.0f));
  REQUIRE(aOutPosZ[3].m_v4PositionAndRoll.m_fZ == Catch::Approx(8.0f));

  // Rotate/move camera to opposite side (0, 0, -20): order MUST completely reverse!
  // Farthest is now z=8 (distSq=784), then z=2 (484), z=0 (400), z=-5 (225).
  psy::SGpuParticleRenderData aOutNegZ[4]{};
  const uint32_t uCountB = psy::PackPsySpriteParticlesSorted(
      oAlphaMod,
      oStorage,
      oStorage.GetActiveSpans(),
      psy::ESimulationSpace::World,
      core::math::Mat4::Identity(),
      core::math::Vec3(0.0f, 0.0f, -20.0f),
      render::kInvalidBindlessIndex,
      aScratch,
      4u,
      aOutNegZ,
      4u);
  REQUIRE(uCountB == 4u);
  REQUIRE(aOutNegZ[0].m_v4PositionAndRoll.m_fZ == Catch::Approx(8.0f));
  REQUIRE(aOutNegZ[1].m_v4PositionAndRoll.m_fZ == Catch::Approx(2.0f));
  REQUIRE(aOutNegZ[2].m_v4PositionAndRoll.m_fZ == Catch::Approx(0.0f));
  REQUIRE(aOutNegZ[3].m_v4PositionAndRoll.m_fZ == Catch::Approx(-5.0f));

  // SoA channels must remain 100% untouched.
  for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
  {
    REQUIRE(pfPosZ[uIdx] == Catch::Approx(afInitialZ[uIdx]));
    REQUIRE(puIds[uIdx] == auInitialIds[uIdx]);
  }

  // Now verify two-level global + intra-set sorting in CPsyRenderPass with camera movement,
  // sortPriority, sortBias, and skipping intra-set sort on Additive.
  CSpyRenderDevice oDevice(true);
  REQUIRE(oDevice.Initialize(render::WindowDesc{320, 240, "F6_03c_SortTest", false}));

  psy::CPsyRenderPass oPass;
  psy::SPsyRenderPassConfig oCfg{};
  oCfg.m_uMaxParticlesPerFrame = 64u;
  oCfg.m_uMaxBatchesPerFrame = 16u;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Vulkan, oCfg));

  const auto MakeParticle = [](float _fZ, uint32_t _uId) {
    psy::SGpuParticleRenderData oP{};
    oP.m_v4PositionAndRoll = core::math::Vec4(0.0f, 0.0f, _fZ, 0.0f);
    oP.m_v4Color = core::math::Vec4(1.0f, 1.0f, 1.0f, 0.5f);
    oP.m_uParticleId = _uId;
    return oP;
  };

  // Batch A (near camera at z=10): 2 AlphaBlend particles [z=11, z=9]
  const psy::SGpuParticleRenderData aBatchA[2] = {MakeParticle(11.0f, 101u), MakeParticle(9.0f, 102u)};
  // Batch B (far from camera at z=-10): 2 AlphaBlend particles [z=-9, z=-11]
  const psy::SGpuParticleRenderData aBatchB[2] = {MakeParticle(-9.0f, 201u), MakeParticle(-11.0f, 202u)};
  // Batch C (Additive at z=0): Auto mode should skip intra-set sorting (preserve [z=1, z=-1])
  const psy::SGpuParticleRenderData aBatchC[2] = {MakeParticle(1.0f, 301u), MakeParticle(-1.0f, 302u)};
  // Batch D (High sortPriority = +1, even though very far at z=-50, must draw LAST / on top!)
  const psy::SGpuParticleRenderData aBatchD[1] = {MakeParticle(-50.0f, 401u)};

  psy::SPsyDrawBatchDesc oDescA{};
  oDescA.m_eBlendMode = psy::EPsyBlendMode::AlphaBlend;
  oDescA.m_eSortMode = psy::EPsySortMode::Auto;
  oDescA.m_iSortPriority = 0;

  psy::SPsyDrawBatchDesc oDescB = oDescA;

  psy::SPsyDrawBatchDesc oDescC{};
  oDescC.m_eBlendMode = psy::EPsyBlendMode::Additive;
  oDescC.m_eSortMode = psy::EPsySortMode::Auto;
  oDescC.m_iSortPriority = 0;

  psy::SPsyDrawBatchDesc oDescD = oDescA;
  oDescD.m_iSortPriority = 1;

  // Frame 1: Camera at (0, 0, +20)
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  REQUIRE(oDevice.BeginScene3D(render::Color{0, 0, 0, 255}));
  oDevice.ClearFrameCaptures();

  psy::SPsyCameraViewDesc oCamPosZ{};
  oCamPosZ.m_v3CameraPos = core::math::Vec3(0.0f, 0.0f, 20.0f);
  oPass.BeginPass(oCamPosZ);
  REQUIRE(oPass.SubmitBatch(aBatchA, 2u, oDescA)); // offset 0
  REQUIRE(oPass.SubmitBatch(aBatchB, 2u, oDescB)); // offset 2
  REQUIRE(oPass.SubmitBatch(aBatchC, 2u, oDescC)); // offset 4
  REQUIRE(oPass.SubmitBatch(aBatchD, 1u, oDescD)); // offset 6
  oPass.ExecuteTransparent(oDevice);
  oDevice.EndScene3D();
  oDevice.EndFrame();

  // Expected global draw order for cam at +20:
  //   Priority 0 back-to-front: Batch B (z=-10, offset 2), Batch C (z=0, offset 4), Batch A (z=+10, offset 0)
  //   Priority +1 on top:       Batch D (z=-50, offset 6)
  REQUIRE(oDevice.m_vctPushConstants.size() == 4u);
  REQUIRE(oDevice.m_vctPushConstants[0].m_uParticleOffset == 2u); // Batch B
  REQUIRE(oDevice.m_vctPushConstants[1].m_uParticleOffset == 4u); // Batch C
  REQUIRE(oDevice.m_vctPushConstants[2].m_uParticleOffset == 0u); // Batch A
  REQUIRE(oDevice.m_vctPushConstants[3].m_uParticleOffset == 6u); // Batch D

  // Verify intra-set particle ordering in uploaded SSBO:
  REQUIRE(oDevice.m_vctLastUploadedParticles.size() >= 7u);
  // Batch A (offset 0..1): AlphaBlend sorted back-to-front -> z=9 (id 102) before z=11 (id 101)
  REQUIRE(oDevice.m_vctLastUploadedParticles[0].m_uParticleId == 102u);
  REQUIRE(oDevice.m_vctLastUploadedParticles[1].m_uParticleId == 101u);
  // Batch B (offset 2..3): AlphaBlend sorted back-to-front -> z=-11 (id 202) before z=-9 (id 201)
  REQUIRE(oDevice.m_vctLastUploadedParticles[2].m_uParticleId == 202u);
  REQUIRE(oDevice.m_vctLastUploadedParticles[3].m_uParticleId == 201u);
  // Batch C (offset 4..5): Additive (Auto) skipped intra-set sort -> original order [301, 302]
  REQUIRE(oDevice.m_vctLastUploadedParticles[4].m_uParticleId == 301u);
  REQUIRE(oDevice.m_vctLastUploadedParticles[5].m_uParticleId == 302u);

  const psy::SPsyRenderStats oStats1 = oPass.GetLastFrameStats();
  REQUIRE(oStats1.m_uSortedTransparentBatchCount == 4u);
  REQUIRE(oStats1.m_uSortedParticleCount == 5u); // 2 (A) + 2 (B) + 0 (C Additive) + 1 (D)

  // Frame 2: Move camera to (0, 0, -20) -> priority 0 order must flip to A, C, B, then D!
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  REQUIRE(oDevice.BeginScene3D(render::Color{0, 0, 0, 255}));
  oDevice.ClearFrameCaptures();

  psy::SPsyCameraViewDesc oCamNegZ{};
  oCamNegZ.m_v3CameraPos = core::math::Vec3(0.0f, 0.0f, -20.0f);
  oPass.BeginPass(oCamNegZ);
  REQUIRE(oPass.SubmitBatch(aBatchA, 2u, oDescA)); // offset 0
  REQUIRE(oPass.SubmitBatch(aBatchB, 2u, oDescB)); // offset 2
  REQUIRE(oPass.SubmitBatch(aBatchC, 2u, oDescC)); // offset 4
  REQUIRE(oPass.SubmitBatch(aBatchD, 1u, oDescD)); // offset 6
  oPass.ExecuteTransparent(oDevice);
  oDevice.EndScene3D();
  oDevice.EndFrame();

  REQUIRE(oDevice.m_vctPushConstants.size() == 4u);
  REQUIRE(oDevice.m_vctPushConstants[0].m_uParticleOffset == 0u); // Batch A (now farthest)
  REQUIRE(oDevice.m_vctPushConstants[1].m_uParticleOffset == 4u); // Batch C
  REQUIRE(oDevice.m_vctPushConstants[2].m_uParticleOffset == 2u); // Batch B (now closest)
  REQUIRE(oDevice.m_vctPushConstants[3].m_uParticleOffset == 6u); // Batch D (priority +1)

  // Intra-set order for Batch A also reversed: z=11 (101) now farther than z=9 (102)
  REQUIRE(oDevice.m_vctLastUploadedParticles[0].m_uParticleId == 101u);
  REQUIRE(oDevice.m_vctLastUploadedParticles[1].m_uParticleId == 102u);

  // Frame 3: Verify sortBias shifts batch order when priority is equal.
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  REQUIRE(oDevice.BeginScene3D(render::Color{0, 0, 0, 255}));
  oDevice.ClearFrameCaptures();

  psy::SPsyDrawBatchDesc oDescABiased = oDescA;
  oDescABiased.m_fSortBias = 2000.0f; // Pushes Batch A behind Batch B even from +20!
  oPass.BeginPass(oCamPosZ);
  REQUIRE(oPass.SubmitBatch(aBatchA, 2u, oDescABiased)); // offset 0
  REQUIRE(oPass.SubmitBatch(aBatchB, 2u, oDescB));       // offset 2
  oPass.ExecuteTransparent(oDevice);
  oDevice.EndScene3D();
  oDevice.EndFrame();

  REQUIRE(oDevice.m_vctPushConstants.size() == 2u);
  REQUIRE(oDevice.m_vctPushConstants[0].m_uParticleOffset == 0u); // Biased Batch A draws first
  REQUIRE(oDevice.m_vctPushConstants[1].m_uParticleOffset == 2u); // Batch B draws second

  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE("F6-03c: Explicit .psy JSON cutout validation (valid polygons & invalid rollback)",
          "[psy][render][loader][F6-03c]")
{
  const char* pValidHexagonJson = R"json(
  {
    "schemaVersion": 1,
    "name": "ValidCutoutEffect",
    "sets": [
      {
        "name": "HexSet",
        "maxParticles": 16,
        "modules": [
          {
            "stage": "Render",
            "type": "Sprite",
            "params": {
              "blendMode": "AlphaBlend",
              "sortPriority": 2,
              "sortBias": -5.0,
              "sortMode": "BackToFront"
            },
            "cutout": [
              [0.5, 0.05],
              [0.9, 0.25],
              [0.9, 0.75],
              [0.5, 0.95],
              [0.1, 0.75],
              [0.1, 0.25]
            ]
          }
        ]
      }
    ]
  }
  )json";

  psy::CParticleSystemAsset oAsset;
  psy::SPsyLoadResult oLoadRes{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(pValidHexagonJson, oAsset, &oLoadRes));
  REQUIRE(oLoadRes.m_bSuccess);

  const psy::SParticleSetAssetDesc* pSet = oAsset.GetSet(0u);
  REQUIRE(pSet != nullptr);
  REQUIRE(pSet->m_vctRenderPackers.size() == 1u);

  const psy::SPsySpriteRenderModuleDesc* pMod =
      psy::TryGetSpriteRenderModuleDesc(pSet->m_vctRenderPackers[0]);
  REQUIRE(pMod != nullptr);
  REQUIRE(pMod->m_iSortPriority == 2);
  REQUIRE(pMod->m_fSortBias == Catch::Approx(-5.0f));
  REQUIRE(pMod->m_eSortMode == psy::EPsySortMode::BackToFront);
  REQUIRE(pMod->m_oCutout.IsCustom());
  REQUIRE(pMod->m_oCutout.GetVertexCount() == 6u);
  REQUIRE(pMod->m_oCutout.GetIndexCount() == 12u); // (6 - 2) * 3 = 12
  REQUIRE(pMod->m_uIndexCountPerSprite == 12u);
  REQUIRE(pMod->m_oCutout.m_fArea < 0.7f);
  // Canonicalized winding: CW in top-down UV space (signedAreaUv < 0) == CCW in billboard XY space.
  REQUIRE(psy::ComputePolygonSignedAreaUv(pMod->m_oCutout.m_av2Vertices, pMod->m_oCutout.GetVertexCount()) < 0.0f);

  // Invalid cutout cases must fail with diagnostics AND leave oAsset untouched (rollback).
  const char* apInvalidJsons[] = {
      // Concave arrow polygon
      R"json({"schemaVersion":1,"sets":[{"name":"Bad","maxParticles":8,"modules":[{"stage":"Render","type":"Sprite","cutout":[[0.1,0.1],[0.9,0.1],[0.5,0.4],[0.9,0.9],[0.1,0.9]]}]}]})json",
      // Out-of-range coordinate (> 1.0)
      R"json({"schemaVersion":1,"sets":[{"name":"Bad","maxParticles":8,"modules":[{"stage":"Render","type":"Sprite","cutout":[[0.0,0.0],[1.2,0.5],[0.0,1.0]]}]}]})json",
      // Out-of-range coordinate (< 0.0)
      R"json({"schemaVersion":1,"sets":[{"name":"Bad","maxParticles":8,"modules":[{"stage":"Render","type":"Sprite","cutout":[[-0.1,0.2],[0.8,0.2],[0.5,0.8]]}]}]})json",
      // Too few vertices (< 3)
      R"json({"schemaVersion":1,"sets":[{"name":"Bad","maxParticles":8,"modules":[{"stage":"Render","type":"Sprite","cutout":[[0.1,0.1],[0.9,0.9]]}]}]})json",
      // Too many vertices (> 8)
      R"json({"schemaVersion":1,"sets":[{"name":"Bad","maxParticles":8,"modules":[{"stage":"Render","type":"Sprite","cutout":[[0.5,0.0],[0.8,0.1],[0.95,0.35],[0.95,0.65],[0.8,0.9],[0.5,1.0],[0.2,0.9],[0.05,0.65],[0.05,0.35]]}]}]})json",
      // Self-intersecting bowtie (inconsistent winding)
      R"json({"schemaVersion":1,"sets":[{"name":"Bad","maxParticles":8,"modules":[{"stage":"Render","type":"Sprite","cutout":[[0.1,0.1],[0.9,0.9],[0.9,0.1],[0.1,0.9]]}]}]})json",
      // Collinear degenerate triangle (zero area)
      R"json({"schemaVersion":1,"sets":[{"name":"Bad","maxParticles":8,"modules":[{"stage":"Render","type":"Sprite","cutout":[[0.1,0.5],[0.5,0.5],[0.9,0.5]]}]}]})json"
  };

  for (const char* pInvalid : apInvalidJsons)
  {
    psy::SPsyLoadResult oBadRes{};
    REQUIRE_FALSE(psy::CPsyLoader::LoadFromJsonString(pInvalid, oAsset, &oBadRes));
    REQUIRE(oBadRes.HasErrors());
    // Rollback invariant: previously valid asset remains intact.
    REQUIRE(oAsset.GetName() == "ValidCutoutEffect");
    REQUIRE(oAsset.GetSetCount() == 1u);
  }
}

TEST_CASE("F6-03c: Automatic alpha-mask convex hull + conservative reduction & quad fallback",
          "[psy][render][loader][F6-03c]")
{
  const auto Verify100PercentPixelContainment =
      [](const std::vector<uint8_t>& _rvctRgba,
         uint32_t _uW,
         uint32_t _uH,
         uint8_t _uThreshold,
         const psy::SPsyCutoutPolygon& _roPoly) {
        const float fInvW = 1.0f / static_cast<float>(_uW);
        const float fInvH = 1.0f / static_cast<float>(_uH);
        for (uint32_t uY = 0u; uY < _uH; ++uY)
        {
          for (uint32_t uX = 0u; uX < _uW; ++uX)
          {
            const uint8_t uAlpha = _rvctRgba[((uY * _uW) + uX) * 4u + 3u];
            if (uAlpha > _uThreshold)
            {
              const float fU0 = static_cast<float>(uX) * fInvW;
              const float fU1 = static_cast<float>(uX + 1u) * fInvW;
              const float fV0 = static_cast<float>(uY) * fInvH;
              const float fV1 = static_cast<float>(uY + 1u) * fInvH;
              REQUIRE(psy::IsPointInsideCutoutPolygon(_roPoly, core::math::Vec2(fU0, fV0), 1e-4f));
              REQUIRE(psy::IsPointInsideCutoutPolygon(_roPoly, core::math::Vec2(fU1, fV0), 1e-4f));
              REQUIRE(psy::IsPointInsideCutoutPolygon(_roPoly, core::math::Vec2(fU0, fV1), 1e-4f));
              REQUIRE(psy::IsPointInsideCutoutPolygon(_roPoly, core::math::Vec2(fU1, fV1), 1e-4f));
            }
          }
        }
      };

  // 1. Circle silhouette (64x64, radius 0.42): raw convex hull has > 8 vertices;
  //    must conservatively reduce to <= 8 vertices with 100% pixel containment & measurable overdraw savings.
  constexpr uint32_t kSize = 64u;
  std::vector<uint8_t> vctCircle(static_cast<size_t>(kSize) * kSize * 4u, 0u);
  for (uint32_t uY = 0u; uY < kSize; ++uY)
  {
    for (uint32_t uX = 0u; uX < kSize; ++uX)
    {
      const float fDx = ((static_cast<float>(uX) + 0.5f) / static_cast<float>(kSize)) - 0.5f;
      const float fDy = ((static_cast<float>(uY) + 0.5f) / static_cast<float>(kSize)) - 0.5f;
      if (((fDx * fDx) + (fDy * fDy)) <= (0.42f * 0.42f))
      {
        const size_t uBase = ((static_cast<size_t>(uY) * kSize) + uX) * 4u;
        vctCircle[uBase + 0u] = 255u;
        vctCircle[uBase + 1u] = 255u;
        vctCircle[uBase + 2u] = 255u;
        vctCircle[uBase + 3u] = 255u;
      }
    }
  }

  psy::SPsyCutoutBuildConfig oBuildCfg{};
  oBuildCfg.m_uAlphaThreshold = 10u;
  oBuildCfg.m_uMaxVertices = 8u;
  oBuildCfg.m_fMinAreaSavings = 0.05f;

  psy::SPsyCutoutBuildResult oCircleRes{};
  const psy::SPsyCutoutPolygon oCircleCutout =
      psy::ComputeCutoutFromAlphaMask(vctCircle.data(), kSize, kSize, oBuildCfg, &oCircleRes);

  REQUIRE(oCircleRes.m_bSuccess);
  REQUIRE_FALSE(oCircleRes.m_bUsedQuadFallback);
  REQUIRE(oCircleRes.m_uRawHullVertexCount > 8u);
  REQUIRE(oCircleCutout.IsCustom());
  REQUIRE(oCircleCutout.GetVertexCount() <= 8u);
  REQUIRE(oCircleCutout.GetVertexCount() >= 3u);
  REQUIRE(oCircleCutout.m_fArea < 0.75f); // Measurable overdraw reduction vs full quad (1.0)
  Verify100PercentPixelContainment(vctCircle, kSize, kSize, oBuildCfg.m_uAlphaThreshold, oCircleCutout);

  // 2. Diamond silhouette (64x64): ~50% overdraw reduction!
  std::vector<uint8_t> vctDiamond(static_cast<size_t>(kSize) * kSize * 4u, 0u);
  for (uint32_t uY = 0u; uY < kSize; ++uY)
  {
    for (uint32_t uX = 0u; uX < kSize; ++uX)
    {
      const float fDx = std::fabs(((static_cast<float>(uX) + 0.5f) / static_cast<float>(kSize)) - 0.5f);
      const float fDy = std::fabs(((static_cast<float>(uY) + 0.5f) / static_cast<float>(kSize)) - 0.5f);
      if ((fDx + fDy) <= 0.45f)
      {
        const size_t uBase = ((static_cast<size_t>(uY) * kSize) + uX) * 4u;
        vctDiamond[uBase + 3u] = 200u;
      }
    }
  }

  psy::SPsyCutoutBuildResult oDiamondRes{};
  const psy::SPsyCutoutPolygon oDiamondCutout =
      psy::ComputeCutoutFromAlphaMask(vctDiamond.data(), kSize, kSize, oBuildCfg, &oDiamondRes);
  REQUIRE(oDiamondRes.m_bSuccess);
  REQUIRE_FALSE(oDiamondRes.m_bUsedQuadFallback);
  REQUIRE(oDiamondCutout.IsCustom());
  REQUIRE(oDiamondCutout.GetVertexCount() <= 8u);
  REQUIRE(oDiamondCutout.m_fArea < 0.55f);
  Verify100PercentPixelContainment(vctDiamond, kSize, kSize, oBuildCfg.m_uAlphaThreshold, oDiamondCutout);

  // 3. Fallback cases: fully opaque texture (no area savings) and fully transparent texture (no visible pixels).
  const std::vector<uint8_t> vctOpaque(static_cast<size_t>(16u) * 16u * 4u, 255u);
  psy::SPsyCutoutBuildResult oOpaqueRes{};
  const psy::SPsyCutoutPolygon oOpaqueCutout =
      psy::ComputeCutoutFromAlphaMask(vctOpaque.data(), 16u, 16u, oBuildCfg, &oOpaqueRes);
  REQUIRE(oOpaqueRes.m_bUsedQuadFallback);
  REQUIRE_FALSE(oOpaqueCutout.IsCustom());
  REQUIRE(oOpaqueCutout.GetVertexCount() == 4u);
  REQUIRE(oOpaqueCutout.GetIndexCount() == 6u);

  const std::vector<uint8_t> vctEmpty(static_cast<size_t>(16u) * 16u * 4u, 0u);
  psy::SPsyCutoutBuildResult oEmptyRes{};
  const psy::SPsyCutoutPolygon oEmptyCutout =
      psy::ComputeCutoutFromAlphaMask(vctEmpty.data(), 16u, 16u, oBuildCfg, &oEmptyRes);
  REQUIRE(oEmptyRes.m_bUsedQuadFallback);
  REQUIRE_FALSE(oEmptyCutout.IsCustom());
  REQUIRE(oEmptyCutout.GetIndexCount() == 6u);

  // 4. End-to-end auto-cutout baking through CPsyLoader + CAssetManager.
  class CTestDiamondTextureLoader final : public assets::IAssetLoader<assets::TextureAsset>
  {
  public:
    explicit CTestDiamondTextureLoader(std::vector<uint8_t> _vctRgba, uint32_t _uSize)
      : m_vctRgba(std::move(_vctRgba)),
        m_uSize(_uSize)
    {
    }
    bool Load(const assets::AssetLoadContext&, assets::TextureAsset& _roOut) override
    {
      _roOut.m_uWidth = m_uSize;
      _roOut.m_uHeight = m_uSize;
      _roOut.m_ePixelFormat = assets::ETexturePixelFormat::RGBA8;
      _roOut.m_vctMipLevels.clear();
      _roOut.m_vctMipLevels.push_back(assets::TextureMipLevel{m_uSize, m_uSize, m_vctRgba});
      return true;
    }

  private:
    std::vector<uint8_t> m_vctRgba;
    uint32_t m_uSize = 0u;
  };

  assets::CAssetManager oAssetMgr;
  REQUIRE(oAssetMgr.RegisterLoader<assets::TextureAsset>(
      ".png",
      std::make_unique<CTestDiamondTextureLoader>(vctDiamond, kSize)));
  REQUIRE(static_cast<bool>(oAssetMgr.Load<assets::TextureAsset>("textures/diamond_spark.png")));

  const char* pAutoCutoutJson = R"json(
  {
    "schemaVersion": 1,
    "name": "AutoCutoutEffect",
    "sets": [
      {
        "name": "Sparks",
        "maxParticles": 8,
        "modules": [
          {
            "stage": "Render",
            "type": "Sprite",
            "params": {
              "blendMode": "AlphaBlend",
              "texturePath": "textures/diamond_spark.png",
              "cutout": {
                "mode": "Auto",
                "alphaThreshold": 10,
                "maxVertices": 6,
                "minAreaSavings": 0.1
              }
            }
          }
        ]
      }
    ]
  }
  )json";

  psy::CParticleSystemAsset oLoadedAsset;
  psy::SPsyLoadOptions oLoadOpts{};
  oLoadOpts.m_pTextureAssetManager = &oAssetMgr;
  psy::SPsyLoadResult oAutoRes{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(pAutoCutoutJson, oLoadedAsset, &oAutoRes, oLoadOpts));
  REQUIRE(oAutoRes.m_bSuccess);

  const psy::SPsySpriteRenderModuleDesc* pBakedMod =
      psy::TryGetSpriteRenderModuleDesc(oLoadedAsset.GetSet(0u)->m_vctRenderPackers[0]);
  REQUIRE(pBakedMod != nullptr);
  REQUIRE(pBakedMod->m_oCutout.IsCustom());
  REQUIRE(pBakedMod->m_oCutout.GetVertexCount() <= 6u);
  REQUIRE(pBakedMod->m_uIndexCountPerSprite == pBakedMod->m_oCutout.GetIndexCount());
  REQUIRE(pBakedMod->m_oCutout.m_fArea < 0.55f);
}

TEST_CASE("F6-03c: Cutout triangle-fan indexing, GPU slot 1 SSBO upload, pivot, roll & Flipbook compatibility",
          "[psy][render][F6-03c]")
{
  // Verify triangle-fan indexing for N = 3..8 matches (N - 2) * 3 and quad N = 4 matches {0,1,2,0,2,3}.
  const uint32_t auExpectedQuad[6] = {0u, 1u, 2u, 0u, 2u, 3u};
  for (uint32_t uIdx = 0u; uIdx < 6u; ++uIdx)
  {
    REQUIRE(psy::ComputeCutoutFanVertexIndex(uIdx, 4u) == auExpectedQuad[uIdx]);
  }
  // N = 6 -> 4 triangles: (0,1,2), (0,2,3), (0,3,4), (0,4,5) = 12 indices.
  const uint32_t auExpectedHex[12] = {0u, 1u, 2u, 0u, 2u, 3u, 0u, 3u, 4u, 0u, 4u, 5u};
  for (uint32_t uIdx = 0u; uIdx < 12u; ++uIdx)
  {
    REQUIRE(psy::ComputeCutoutFanVertexIndex(uIdx, 6u) == auExpectedHex[uIdx]);
  }

  // Verify CutoutUvToLocalCorner matches standard quad corners & works with pivot + roll + Flipbook Clamp.
  REQUIRE(psy::CutoutUvToLocalCorner(core::math::Vec2(0.0f, 1.0f)).m_fX == Catch::Approx(-0.5f));
  REQUIRE(psy::CutoutUvToLocalCorner(core::math::Vec2(0.0f, 1.0f)).m_fY == Catch::Approx(-0.5f));
  REQUIRE(psy::CutoutUvToLocalCorner(core::math::Vec2(1.0f, 0.0f)).m_fX == Catch::Approx(0.5f));
  REQUIRE(psy::CutoutUvToLocalCorner(core::math::Vec2(1.0f, 0.0f)).m_fY == Catch::Approx(0.5f));

  // Build a 5-vertex pentagon cutout (9 indices) and submit via CPsyRenderPass.
  const core::math::Vec2 av2Pentagon[5] = {
      core::math::Vec2(0.5f, 0.05f),
      core::math::Vec2(0.95f, 0.4f),
      core::math::Vec2(0.75f, 0.95f),
      core::math::Vec2(0.25f, 0.95f),
      core::math::Vec2(0.05f, 0.4f)};
  psy::SPsyCutoutPolygon oPentagon{};
  REQUIRE(psy::ValidateAndBuildCutoutPolygon(av2Pentagon, 5u, oPentagon));
  REQUIRE(oPentagon.GetVertexCount() == 5u);
  REQUIRE(oPentagon.GetIndexCount() == 9u);

  // Verify pivot + roll + Flipbook UV clamp on every fan vertex of the pentagon.
  const psy::SPsyBillboardBasis oBasis = psy::ComputePsyBillboardBasis(
      psy::EPsyBillboardMode::CameraFacing,
      core::math::Vec3::Zero(),
      core::math::Vec3::UnitY(),
      core::math::Vec3::UnitX(),
      core::math::Vec3::UnitY(),
      core::math::Vec3(0.0f, 0.0f, 5.0f));
  const core::math::Vec4 v4CellRect(0.25f, 0.5f, 0.25f, 0.25f); // 4x4 atlas cell
  for (uint32_t uV = 0u; uV < oPentagon.GetIndexCount(); ++uV)
  {
    const uint32_t uPolyIdx = psy::ComputeCutoutFanVertexIndex(uV, oPentagon.GetVertexCount());
    const core::math::Vec2 v2Uv = oPentagon.m_av2Vertices[uPolyIdx];
    const core::math::Vec2 v2Corner = psy::CutoutUvToLocalCorner(v2Uv);
    const core::math::Vec3 v3World = psy::ComputePsyBillboardVertexPosition(
        core::math::Vec3(1.0f, 2.0f, 3.0f),
        oBasis,
        v2Corner,
        core::math::Vec2(0.0f, -0.5f),
        core::math::kPi * 0.25f,
        2.0f,
        3.0f);
    REQUIRE(std::isfinite(v3World.m_fX));
    REQUIRE(std::isfinite(v3World.m_fY));
    REQUIRE(std::isfinite(v3World.m_fZ));

    const core::math::Vec2 v2Clamped = psy::ClampFlipbookCellUv(v2Uv, v4CellRect, 128u, 128u);
    REQUIRE(v2Clamped.m_fX >= 0.25f);
    REQUIRE(v2Clamped.m_fX <= 0.50f);
    REQUIRE(v2Clamped.m_fY >= 0.50f);
    REQUIRE(v2Clamped.m_fY <= 0.75f);
  }

  // Verify CPsyRenderPass uploads SGpuParticleCutout[] to slot 1 and emits vertexCount = count * 9.
  CSpyRenderDevice oDevice(true);
  REQUIRE(oDevice.Initialize(render::WindowDesc{320, 240, "F6_03c_CutoutPass", false}));

  psy::CPsyRenderPass oPass;
  psy::SPsyRenderPassConfig oPassCfg{};
  oPassCfg.m_uMaxParticlesPerFrame = 32u;
  oPassCfg.m_uMaxBatchesPerFrame = 8u;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Vulkan, oPassCfg));

  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  REQUIRE(oDevice.BeginScene3D(render::Color{0, 0, 0, 255}));
  oDevice.ClearFrameCaptures();

  oPass.BeginPass(psy::SPsyCameraViewDesc{});

  psy::SGpuParticleRenderData aParticles[3]{};
  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    aParticles[uIdx].m_v4Color = core::math::Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    aParticles[uIdx].m_uAuxData0 = psy::PackPsyLightingWrapAux(0.75f); // Ensure low 16 bits preserved!
  }

  psy::SPsyDrawBatchDesc oCutoutBatch{};
  oCutoutBatch.m_eBlendMode = psy::EPsyBlendMode::AlphaBlend;
  oCutoutBatch.m_oCutout = oPentagon;
  REQUIRE(oPass.SubmitBatch(aParticles, 3u, oCutoutBatch));

  oPass.ExecuteTransparent(oDevice);
  oDevice.EndScene3D();
  oDevice.EndFrame();

  // Slot 1 (kPsyCutoutStorageSlot) must have been bound with entry 0 = quad and entry 1 = pentagon.
  REQUIRE(std::find(
              oDevice.m_vctBoundStorageSlots.begin(),
              oDevice.m_vctBoundStorageSlots.end(),
              psy::kPsyCutoutStorageSlot) != oDevice.m_vctBoundStorageSlots.end());
  REQUIRE(oDevice.m_vctLastUploadedCutouts.size() == 2u);
  REQUIRE(oDevice.m_vctLastUploadedCutouts[0].m_uVertexCount == 4u);
  REQUIRE(oDevice.m_vctLastUploadedCutouts[0].m_uIndexCount == 6u);
  REQUIRE(oDevice.m_vctLastUploadedCutouts[1].m_uVertexCount == 5u);
  REQUIRE(oDevice.m_vctLastUploadedCutouts[1].m_uIndexCount == 9u);

  // Verify Draw call pulled 3 * 9 = 27 vertices and particle auxData0 preserved both Lit wrap & cutout index 1.
  REQUIRE(oDevice.m_vctDraws.size() == 1u);
  REQUIRE(oDevice.m_vctDraws[0].vertexCount == 27u);
  REQUIRE(oDevice.m_vctPushConstants.size() == 1u);
  REQUIRE(oDevice.m_vctPushConstants[0].m_uIndexCountPerSprite == 9u);
  REQUIRE(oDevice.m_vctLastUploadedParticles.size() >= 3u);
  for (uint32_t uIdx = 0u; uIdx < 3u; ++uIdx)
  {
    REQUIRE(psy::UnpackPsyCutoutIndexAux(oDevice.m_vctLastUploadedParticles[uIdx].m_uAuxData0) == 1u);
    REQUIRE(psy::UnpackPsyLightingWrapAux(oDevice.m_vctLastUploadedParticles[uIdx].m_uAuxData0) ==
            Catch::Approx(0.75f).margin(1e-3f));
  }
  REQUIRE(oPass.GetLastFrameStats().m_uActiveCutoutCount == 1u);

  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

// =============================================================================
// F6-03d Tests: RenderModule:Mesh (Hardware Instancing) & RenderModule:Ribbon
// =============================================================================

TEST_CASE(
    "[F6-03d][PsyRender] Mesh & Ribbon SSBO std430/MSL layouts and .psy JSON loader binding",
    "[psy][render][F6-03d]")
{
  // Strict 16-byte block parity for GLSL std430 and Metal MSL.
  static_assert(sizeof(psy::SGpuParticleMeshInstanceData) == 96u);
  static_assert(alignof(psy::SGpuParticleMeshInstanceData) == 16u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_v4ModelRow0) == 0u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_v4ModelRow1) == 16u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_v4ModelRow2) == 32u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_v4Color) == 48u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_v4MaterialParams) == 64u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_uTextureIndex) == 80u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_uRenderFlags) == 84u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_uAuxData0) == 88u);
  static_assert(offsetof(psy::SGpuParticleMeshInstanceData, m_uParticleId) == 92u);

  static_assert(sizeof(psy::SGpuParticleRibbonNodeData) == 96u);
  static_assert(alignof(psy::SGpuParticleRibbonNodeData) == 16u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_v4PositionAndWidth) == 0u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_v4TangentAndU) == 16u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_v4Color) == 32u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_v4FadeAndUvV) == 48u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_uRibbonId) == 64u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_uSegmentFlags) == 68u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_uTextureIndex) == 72u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_uRenderFlags) == 76u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_uAuxData0) == 80u);
  static_assert(offsetof(psy::SGpuParticleRibbonNodeData, m_uParticleId) == 84u);

  const char* pPsyJson = R"json(
  {
    "schemaVersion": 1,
    "name": "MeshAndRibbonLoaderTest",
    "system": { "duration": 4.0, "loop": true, "simulationSpace": "World" },
    "sets": [
      {
        "name": "DebrisSet",
        "maxParticles": 32,
        "initialBurstCount": 4,
        "channels": ["Particle.Age", "Particle.Lifetime", "Particle.Pos", "Particle.Rot", "Particle.Size", "Particle.Color"],
        "modules": [
          {
            "stage": "Render",
            "type": "Mesh",
            "params": {
              "meshPath": "meshes/rock.glb",
              "texturePath": "textures/rock_albedo.png",
              "blendMode": "Opaque",
              "scaleMultiplier": [1.5, 2.0, 0.5],
              "metallic": 0.25,
              "roughness": 0.7,
              "lit": true,
              "doubleSided": false,
              "orientToVelocity": true
            }
          },
          {
            "stage": "Render",
            "type": "Sprite",
            "params": {
              "blendMode": "Additive",
              "softFadeDistance": 0.5
            }
          }
        ]
      },
      {
        "name": "TrailSet",
        "maxParticles": 64,
        "compactionMode": "RingBufferFIFO",
        "overflowPolicy": "RecycleOldest",
        "channels": ["Particle.Age", "Particle.Lifetime", "Particle.Pos", "Particle.SizeX", "Particle.Color"],
        "modules": [
          {
            "stage": "Render",
            "type": "Ribbon",
            "params": {
              "texturePath": "textures/trail.png",
              "blendMode": "AlphaBlend",
              "widthScale": 0.4,
              "minWidth": 0.05,
              "uvScale": [2.0, 1.0],
              "uvOffset": [0.1, 0.0],
              "tileUvByDistance": true,
              "softFadeDistance": 0.35,
              "lit": false,
              "sortPriority": 2
            }
          }
        ]
      }
    ]
  }
  )json";

  psy::CParticleSystemAsset oAsset;
  psy::SPsyLoadResult oLoadRes{};
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(pPsyJson, oAsset, &oLoadRes));
  REQUIRE(oLoadRes.m_bSuccess);
  REQUIRE(oAsset.GetSetCount() == 2u);

  const psy::SParticleSetAssetDesc* pDebris = oAsset.GetSet(0u);
  REQUIRE(pDebris != nullptr);
  REQUIRE(pDebris->m_vctRenderPackers.size() == 2u);

  const psy::SPsyMeshRenderModuleDesc* pMeshDesc =
      psy::TryGetMeshRenderModuleDesc(pDebris->m_vctRenderPackers[0]);
  const psy::SPsySpriteRenderModuleDesc* pSpriteDesc =
      psy::TryGetSpriteRenderModuleDesc(pDebris->m_vctRenderPackers[1]);
  REQUIRE(pMeshDesc != nullptr);
  REQUIRE(pSpriteDesc != nullptr);
  REQUIRE(pMeshDesc->GetMeshPath() == "meshes/rock.glb");
  REQUIRE(pMeshDesc->GetTexturePath() == "textures/rock_albedo.png");
  REQUIRE(pMeshDesc->m_eBlendMode == psy::EPsyBlendMode::Opaque);
  REQUIRE(pMeshDesc->m_v3ScaleMultiplier.m_fX == Catch::Approx(1.5f));
  REQUIRE(pMeshDesc->m_v3ScaleMultiplier.m_fY == Catch::Approx(2.0f));
  REQUIRE(pMeshDesc->m_v3ScaleMultiplier.m_fZ == Catch::Approx(0.5f));
  REQUIRE(pMeshDesc->m_fMetallic == Catch::Approx(0.25f));
  REQUIRE(pMeshDesc->m_fRoughness == Catch::Approx(0.7f));
  REQUIRE(pMeshDesc->m_bLit == true);
  REQUIRE(pMeshDesc->m_bDoubleSided == false);
  REQUIRE(pMeshDesc->m_bOrientToVelocity == true);

  const psy::SParticleSetAssetDesc* pTrail = oAsset.GetSet(1u);
  REQUIRE(pTrail != nullptr);
  REQUIRE(pTrail->m_eCompactionMode == psy::ECompactionMode::RingBufferFIFO);
  REQUIRE(pTrail->m_vctRenderPackers.size() == 1u);

  const psy::SPsyRibbonRenderModuleDesc* pRibbonDesc =
      psy::TryGetRibbonRenderModuleDesc(pTrail->m_vctRenderPackers[0]);
  REQUIRE(pRibbonDesc != nullptr);
  REQUIRE(pRibbonDesc->GetTexturePath() == "textures/trail.png");
  REQUIRE(pRibbonDesc->m_eBlendMode == psy::EPsyBlendMode::AlphaBlend);
  REQUIRE(pRibbonDesc->m_fWidthScale == Catch::Approx(0.4f));
  REQUIRE(pRibbonDesc->m_fMinWidth == Catch::Approx(0.05f));
  REQUIRE(pRibbonDesc->m_fUvScaleU == Catch::Approx(2.0f));
  REQUIRE(pRibbonDesc->m_fUvOffsetU == Catch::Approx(0.1f));
  REQUIRE(pRibbonDesc->m_bTileUvByDistance == true);
  REQUIRE(pRibbonDesc->m_fSoftFadeDistance == Catch::Approx(0.35f));
  REQUIRE(pRibbonDesc->m_iSortPriority == 2);
}

TEST_CASE(
    "[F6-03d][PsyRender] Simultaneous RenderModule:Mesh + RenderModule:Sprite on one ParticleSet",
    "[psy][render][F6-03d]")
{
  // Build a single ParticleSet with BOTH an Opaque RenderModule:Mesh and a Transparent Additive
  // RenderModule:Sprite reading the exact same SoA simulation storage without conflict.
  const char* pPsyJson = R"json(
  {
    "schemaVersion": 1,
    "name": "DualMeshAndSprite",
    "system": { "duration": 5.0, "loop": true, "simulationSpace": "Local" },
    "sets": [
      {
        "name": "SharedSet",
        "maxParticles": 16,
        "initialBurstCount": 4,
        "channels": ["Particle.Age", "Particle.Lifetime", "Particle.Pos", "Particle.Rot", "Particle.Size", "Particle.Color"],
        "modules": [
          {
            "stage": "Render",
            "type": "Mesh",
            "params": {
              "blendMode": "Opaque",
              "scaleMultiplier": [2.0, 2.0, 2.0],
              "lit": true
            }
          },
          {
            "stage": "Render",
            "type": "Sprite",
            "params": {
              "blendMode": "Additive",
              "sizeScale": [1.2, 1.2],
              "softFadeDistance": 0.5
            }
          }
        ]
      }
    ]
  }
  )json";

  psy::CParticleSystemAsset oAsset;
  REQUIRE(psy::CPsyLoader::LoadFromJsonString(pPsyJson, oAsset));
  REQUIRE(oAsset.GetSet(0u)->m_vctRenderPackers.size() == 2u);

  psy::CParticleSystemInstance oInstance;
  REQUIRE(oInstance.Initialize(oAsset));
  oInstance.SetWorldTransform(core::math::Mat4::Translate(core::math::Vec3(10.0f, 0.0f, 0.0f)));
  oInstance.Play();

  psy::SPsyFrameTime oFt{};
  oFt.m_fScaledDt = 0.016f;
  oFt.m_fUnscaledDt = 0.016f;
  oInstance.Tick(oFt);

  psy::SParticleSetRuntimeState* pSetState = oInstance.GetSetState(0u);
  REQUIRE(pSetState != nullptr);
  REQUIRE(pSetState->m_oStorage.AliveCount() == 4u);

  // Stamp deterministic local positions, 90-deg Y rotation, and sizes into SoA.
  psy::CChannelStore& roStore = pSetState->m_oStorage.GetStore();
  float* pfPosX = roStore.GetFloat(psy::EBuiltInChannel::PosX);
  float* pfPosY = roStore.GetFloat(psy::EBuiltInChannel::PosY);
  float* pfPosZ = roStore.GetFloat(psy::EBuiltInChannel::PosZ);
  float* pfRotX = roStore.GetFloat(psy::EBuiltInChannel::RotX);
  float* pfRotY = roStore.GetFloat(psy::EBuiltInChannel::RotY);
  float* pfRotZ = roStore.GetFloat(psy::EBuiltInChannel::RotZ);
  float* pfRotW = roStore.GetFloat(psy::EBuiltInChannel::RotW);
  float* pfSizeX = roStore.GetFloat(psy::EBuiltInChannel::SizeX);
  float* pfSizeY = roStore.GetFloat(psy::EBuiltInChannel::SizeY);
  float* pfSizeZ = roStore.GetFloat(psy::EBuiltInChannel::SizeZ);
  const core::math::Quat qRotY90 =
      core::math::Quat::FromAxisAngle(core::math::Vec3::UnitY(), core::math::kHalfPi);
  for (uint32_t uIdx = 0u; uIdx < 4u; ++uIdx)
  {
    pfPosX[uIdx] = static_cast<float>(uIdx);
    pfPosY[uIdx] = 1.0f;
    pfPosZ[uIdx] = -2.0f;
    pfRotX[uIdx] = qRotY90.m_fX;
    pfRotY[uIdx] = qRotY90.m_fY;
    pfRotZ[uIdx] = qRotY90.m_fZ;
    pfRotW[uIdx] = qRotY90.m_fW;
    pfSizeX[uIdx] = 1.0f;
    pfSizeY[uIdx] = 1.5f;
    pfSizeZ[uIdx] = 2.0f;
  }

  // Verify PackPsyMeshParticles directly transforms Local -> World and packs 3x4 affine rows.
  const psy::SPsyMeshRenderModuleDesc* pMeshDesc =
      psy::TryGetMeshRenderModuleDesc(oAsset.GetSet(0u)->m_vctRenderPackers[0]);
  REQUIRE(pMeshDesc != nullptr);
  psy::SGpuParticleMeshInstanceData aPacked[4]{};
  const uint32_t uPacked = psy::PackPsyMeshParticles(
      *pMeshDesc,
      pSetState->m_oStorage,
      pSetState->m_oStorage.GetActiveSpans(),
      psy::ESimulationSpace::Local,
      oInstance.GetWorldTransform(),
      render::kInvalidBindlessIndex,
      aPacked,
      4u);
  REQUIRE(uPacked == 4u);
  // Instance 2: local pos (2, 1, -2) + world translation (10, 0, 0) = (12, 1, -2).
  REQUIRE(aPacked[2].m_v4ModelRow0.m_fW == Catch::Approx(12.0f).margin(1e-4f));
  REQUIRE(aPacked[2].m_v4ModelRow1.m_fW == Catch::Approx(1.0f).margin(1e-4f));
  REQUIRE(aPacked[2].m_v4ModelRow2.m_fW == Catch::Approx(-2.0f).margin(1e-4f));
  // Local point (1, 0, 0) scaled by (2, 3, 4) -> (2, 0, 0), rotated +90 deg around Y -> (0, 0, -2),
  // then translated to (12, 1, -4).
  const core::math::Vec4 v4LocalPt(1.0f, 0.0f, 0.0f, 1.0f);
  const float fWx = core::math::Dot(aPacked[2].m_v4ModelRow0, v4LocalPt);
  const float fWy = core::math::Dot(aPacked[2].m_v4ModelRow1, v4LocalPt);
  const float fWz = core::math::Dot(aPacked[2].m_v4ModelRow2, v4LocalPt);
  REQUIRE(fWx == Catch::Approx(12.0f).margin(1e-4f));
  REQUIRE(fWy == Catch::Approx(1.0f).margin(1e-4f));
  REQUIRE(fWz == Catch::Approx(-4.0f).margin(1e-4f));

  // Execute both Opaque (Mesh instanced) and Transparent (Sprite vertex pulled) passes in CPsyRenderPass.
  CSpyRenderDevice oDevice(true);
  REQUIRE(oDevice.Initialize(render::WindowDesc{320, 240, "F6_03d_MeshAndSprite", false}));

  psy::CPsyRenderPass oPass;
  psy::SPsyRenderPassConfig oCfg{};
  oCfg.m_uMaxParticlesPerFrame = 64u;
  oCfg.m_uMaxBatchesPerFrame = 16u;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Vulkan, oCfg));
  REQUIRE(oPass.PrewarmAsset(oDevice, oAsset));

  const size_t uPsoCountBefore = oDevice.m_vctCreatedPipelines.size();
  oDevice.ClearFrameCaptures();
  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  REQUIRE(oDevice.BeginScene3D(render::Color{0, 0, 0, 255}));

  oPass.BeginPass(psy::SPsyCameraViewDesc{});
  const uint32_t uSubmitted = oPass.SubmitInstance(oDevice, oInstance);
  REQUIRE(uSubmitted == 8u); // 4 mesh instances + 4 sprites from the SAME 4-particle set!
  REQUIRE(oPass.GetPendingOpaqueMeshInstanceCount() == 4u);
  REQUIRE(oPass.GetPendingTransparentParticleCount() == 4u);

  oPass.ExecuteOpaque(oDevice);
  oPass.ExecuteTransparent(oDevice);
  oDevice.EndScene3D();
  oDevice.EndFrame();

  // Zero runtime PSO creation.
  REQUIRE(oDevice.m_vctCreatedPipelines.size() == uPsoCountBefore);

  // Verify 1 hardware-instanced DrawIndexed call (4 instances of 36-index unit cube)
  // AND 1 vertex-pulled Draw call (4 sprites * 6 = 24 vertices) with zero conflict!
  REQUIRE(oDevice.m_vctIndexedDraws.size() == 1u);
  REQUIRE(oDevice.m_vctIndexedDraws[0].instanceCount == 4u);
  REQUIRE(oDevice.m_vctIndexedDraws[0].indexCount == 36u);
  REQUIRE(oDevice.m_vctDraws.size() == 1u);
  REQUIRE(oDevice.m_vctDraws[0].vertexCount == 24u);
  REQUIRE(oDevice.m_vctDraws[0].instanceCount == 1u);

  const psy::SPsyRenderStats& roStats = oPass.GetLastFrameStats();
  REQUIRE(roStats.m_uMeshBatchCount == 1u);
  REQUIRE(roStats.m_uMeshInstanceCount == 4u);
  REQUIRE(roStats.m_uOpaqueBatchCount == 1u);
  REQUIRE(roStats.m_uTransparentBatchCount == 1u);
  REQUIRE(roStats.m_uTotalVerticesPulled == 24u);

  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}

TEST_CASE(
    "[F6-03d][PsyRender] RenderModule:Ribbon RingBufferFIFO wrap-around, strict ribbonId cuts & anti-NaN",
    "[psy][render][F6-03d]")
{
  psy::CChannelRegistry oRegistry;
  const psy::ChannelId aChannels[] = {
      psy::ToChannelId(psy::EBuiltInChannel::PosX),
      psy::ToChannelId(psy::EBuiltInChannel::PosY),
      psy::ToChannelId(psy::EBuiltInChannel::PosZ),
      psy::ToChannelId(psy::EBuiltInChannel::SizeX),
      psy::ToChannelId(psy::EBuiltInChannel::ColorR),
      psy::ToChannelId(psy::EBuiltInChannel::ColorG),
      psy::ToChannelId(psy::EBuiltInChannel::ColorB),
      psy::ToChannelId(psy::EBuiltInChannel::ColorA),
  };

  // Small capacity (10) RingBufferFIFO with RecycleOldest to force wrap-around (2 active spans).
  psy::CParticleStorage oStorage;
  psy::SParticleStorageConfig oStoreCfg{};
  oStoreCfg.m_uMaxParticles = 10u;
  oStoreCfg.m_eCompactionMode = psy::ECompactionMode::RingBufferFIFO;
  oStoreCfg.m_eOverflowPolicy = psy::EOverflowPolicy::RecycleOldest;
  oStoreCfg.m_puChannels = aChannels;
  oStoreCfg.m_uChannelCount = static_cast<uint32_t>(sizeof(aChannels) / sizeof(aChannels[0]));
  oStoreCfg.m_pRegistry = &oRegistry;
  REQUIRE(oStorage.Initialize(oStoreCfg));

  // Advance head/tail so that the next 9 nodes wrap around slot 9 -> slot 0!
  // Spawn 7 dummy nodes (slots 0..6), kill slots 0..5 leaving slot 6 alive -> head == 6, tail == 7.
  // Then kill slot 6 after spawning the first real ribbon node at slot 7 (or keep head at 6 by spawning
  // 6 dummy nodes, spawning 1st real node at slot 6, then killing slots 0..5).
  (void)oStorage.Spawn(6u, 1u);
  auto SpawnPoint = [&](uint32_t _uRibbonId, const core::math::Vec3& _rv3Pos, float _fWidth) -> uint32_t {
    const psy::SSpawnResult oRes = oStorage.Spawn(1u, _uRibbonId);
    REQUIRE(oRes.m_uSpawnedCount == 1u);
    const uint32_t uSlot = oRes.m_oSpawnedSpans.m_aoSpans[0].m_uOffset;
    psy::CChannelStore& roStore = oStorage.GetStore();
    roStore.GetFloat(psy::EBuiltInChannel::PosX)[uSlot] = _rv3Pos.m_fX;
    roStore.GetFloat(psy::EBuiltInChannel::PosY)[uSlot] = _rv3Pos.m_fY;
    roStore.GetFloat(psy::EBuiltInChannel::PosZ)[uSlot] = _rv3Pos.m_fZ;
    roStore.GetFloat(psy::EBuiltInChannel::SizeX)[uSlot] = _fWidth;
    roStore.GetFloat(psy::EBuiltInChannel::ColorR)[uSlot] = 1.0f;
    roStore.GetFloat(psy::EBuiltInChannel::ColorG)[uSlot] = 1.0f;
    roStore.GetFloat(psy::EBuiltInChannel::ColorB)[uSlot] = 1.0f;
    roStore.GetFloat(psy::EBuiltInChannel::ColorA)[uSlot] = 1.0f;
    return uSlot;
  };

  // Spawn 1st point of Ribbon 10 at slot 6, then kill dummy slots 0..5 so head advances to 6 without resetting!
  (void)SpawnPoint(10u, core::math::Vec3(0.0f, 0.0f, 0.0f), 0.5f);
  for (uint32_t uIdx = 0u; uIdx < 6u; ++uIdx)
  {
    REQUIRE(oStorage.KillAt(uIdx));
  }
  REQUIRE(oStorage.AliveCount() == 1u);
  REQUIRE(oStorage.HeadIndex() == 6u);

  // Remaining 4 points of Ribbon 10 (slots 7, 8, 9, 0 — crossing ring wrap-around 9 -> 0!)
  (void)SpawnPoint(10u, core::math::Vec3(1.0f, 0.0f, 0.0f), 0.5f);
  (void)SpawnPoint(10u, core::math::Vec3(2.0f, 1.0f, 0.0f), 0.5f);
  (void)SpawnPoint(10u, core::math::Vec3(3.0f, 1.0f, 0.0f), 0.5f);
  (void)SpawnPoint(10u, core::math::Vec3(4.0f, 1.0f, 0.0f), 0.5f);

  // Ribbon 20 (1 point: must emit zero segments!)
  (void)SpawnPoint(20u, core::math::Vec3(10.0f, 5.0f, 0.0f), 0.5f);

  // Ribbon 30 (3 points: first two coincident at (20, 0, 0), third at (20, 0, 2))
  (void)SpawnPoint(30u, core::math::Vec3(20.0f, 0.0f, 0.0f), 0.3f);
  (void)SpawnPoint(30u, core::math::Vec3(20.0f, 0.0f, 0.0f), 0.3f);
  (void)SpawnPoint(30u, core::math::Vec3(20.0f, 0.0f, 2.0f), 0.3f);

  const psy::SActiveSpans oSpans = oStorage.GetActiveSpans();
  REQUIRE(oSpans.m_uSpanCount == 2u); // Confirmed wrap-around across 2 spans!
  REQUIRE(oSpans.TotalCount() == 9u);

  psy::SPsyRibbonRenderModuleDesc oRibbonDesc{};
  oRibbonDesc.m_eBlendMode = psy::EPsyBlendMode::AlphaBlend;
  oRibbonDesc.m_fWidthScale = 1.0f;
  oRibbonDesc.m_bTileUvByDistance = false;

  psy::SGpuParticleRibbonNodeData aNodes[16]{};
  uint32_t uConnectedSegments = 0u;
  const uint32_t uNodeCount = psy::PackPsyRibbonNodes(
      oRibbonDesc,
      oStorage,
      oSpans,
      psy::ESimulationSpace::World,
      core::math::Mat4::Identity(),
      render::kInvalidBindlessIndex,
      aNodes,
      16u,
      &uConnectedSegments);

  REQUIRE(uNodeCount == 9u);
  // Ribbon 10: 5 nodes -> 4 segments; Ribbon 20: 1 node -> 0 segments; Ribbon 30: 3 nodes -> 2 segments.
  REQUIRE(uConnectedSegments == 6u);

  // Strict ribbonId cut invariant: NEVER connect two nodes with different ribbonId,
  // and verify zero NaNs/Infs in every packed node.
  for (uint32_t uIdx = 0u; uIdx < uNodeCount; ++uIdx)
  {
    const psy::SGpuParticleRibbonNodeData& roNode = aNodes[uIdx];
    REQUIRE(std::isfinite(roNode.m_v4PositionAndWidth.m_fX));
    REQUIRE(std::isfinite(roNode.m_v4PositionAndWidth.m_fY));
    REQUIRE(std::isfinite(roNode.m_v4PositionAndWidth.m_fZ));
    REQUIRE(std::isfinite(roNode.m_v4PositionAndWidth.m_fW));
    REQUIRE(std::isfinite(roNode.m_v4TangentAndU.m_fX));
    REQUIRE(std::isfinite(roNode.m_v4TangentAndU.m_fY));
    REQUIRE(std::isfinite(roNode.m_v4TangentAndU.m_fZ));
    REQUIRE(std::isfinite(roNode.m_v4TangentAndU.m_fW));

    const bool bConnectsNext = (roNode.m_uSegmentFlags & psy::kGpuRibbonFlagConnectNext) != 0u;
    if ((uIdx + 1u) < uNodeCount)
    {
      if (roNode.m_uRibbonId != aNodes[uIdx + 1u].m_uRibbonId)
      {
        REQUIRE_FALSE(bConnectsNext); // Strict zero cross-ribbon connection!
      }
    }
    else
    {
      REQUIRE_FALSE(bConnectsNext);
    }
  }

  // Verify chronological wrap-around order for Ribbon 10 (indices 0..4: x = 0, 1, 2, 3, 4).
  for (uint32_t uIdx = 0u; uIdx < 5u; ++uIdx)
  {
    REQUIRE(aNodes[uIdx].m_uRibbonId == 10u);
    REQUIRE(aNodes[uIdx].m_v4PositionAndWidth.m_fX == Catch::Approx(static_cast<float>(uIdx)));
  }
  REQUIRE(aNodes[0].m_v4TangentAndU.m_fW == Catch::Approx(0.0f).margin(1e-5f));
  REQUIRE(aNodes[4].m_v4TangentAndU.m_fW == Catch::Approx(1.0f).margin(1e-5f));
  // Interior smoothed tangent at node 2: P[3] - P[1] = (3,1,0) - (1,0,0) = (2,1,0) normalized.
  const core::math::Vec3 v3ExpectedT2 = core::math::Vec3(2.0f, 1.0f, 0.0f).Normalize();
  REQUIRE(aNodes[2].m_v4TangentAndU.m_fX == Catch::Approx(v3ExpectedT2.m_fX).margin(1e-4f));
  REQUIRE(aNodes[2].m_v4TangentAndU.m_fY == Catch::Approx(v3ExpectedT2.m_fY).margin(1e-4f));
  REQUIRE(aNodes[2].m_v4TangentAndU.m_fZ == Catch::Approx(v3ExpectedT2.m_fZ).margin(1e-4f));

  // Ribbon 20 (single point at index 5) must be strictly isolated.
  REQUIRE(aNodes[5].m_uRibbonId == 20u);
  REQUIRE((aNodes[4].m_uSegmentFlags & psy::kGpuRibbonFlagConnectNext) == 0u);
  REQUIRE((aNodes[5].m_uSegmentFlags & psy::kGpuRibbonFlagConnectNext) == 0u);

  // Ribbon 30 (indices 6..8 with coincident points 6 & 7) must have finite unit tangents and U in [0, 1].
  REQUIRE(aNodes[6].m_uRibbonId == 30u);
  REQUIRE(aNodes[7].m_uRibbonId == 30u);
  REQUIRE(aNodes[8].m_uRibbonId == 30u);
  REQUIRE(aNodes[6].m_v4TangentAndU.m_fW == Catch::Approx(0.0f).margin(1e-5f));
  REQUIRE(aNodes[8].m_v4TangentAndU.m_fW == Catch::Approx(1.0f).margin(1e-5f));
  // Tangent at coincident start scans ahead to node 8 -> (0, 0, 1).
  REQUIRE(aNodes[6].m_v4TangentAndU.m_fZ == Catch::Approx(1.0f).margin(1e-4f));

  // Verify collinear camera/tangent anti-NaN guard in ComputePsyRibbonSideAndNormal.
  core::math::Vec3 v3Side{};
  core::math::Vec3 v3Normal{};
  psy::ComputePsyRibbonSideAndNormal(
      core::math::Vec3(0.0f, 0.0f, 0.0f),
      core::math::Vec3(0.0f, 0.0f, 1.0f), // Tangent pointing directly at camera!
      core::math::Vec3::UnitX(),
      core::math::Vec3::UnitY(),
      core::math::Vec3(0.0f, 0.0f, 10.0f),
      v3Side,
      v3Normal);
  REQUIRE(std::isfinite(v3Side.m_fX));
  REQUIRE(std::isfinite(v3Side.m_fY));
  REQUIRE(std::isfinite(v3Side.m_fZ));
  REQUIRE(v3Side.Length() == Catch::Approx(1.0f).margin(1e-4f));
  REQUIRE(std::isfinite(v3Normal.m_fX));
  REQUIRE(std::isfinite(v3Normal.m_fY));
  REQUIRE(std::isfinite(v3Normal.m_fZ));
  REQUIRE(v3Normal.Length() == Catch::Approx(1.0f).margin(1e-4f));

  // Verify interior HiddenDead node in RingBufferFIFO cleanly breaks a ribbon run (no bridging across dead gap).
  // Kill slot 8 (the 3rd node of Ribbon 10, which is interior to the ring!).
  REQUIRE(oStorage.KillAt(8u));
  REQUIRE(oStorage.HiddenCount() == 1u);
  uint32_t uConnectedAfterKill = 0u;
  const uint32_t uNodesAfterKill = psy::PackPsyRibbonNodes(
      oRibbonDesc,
      oStorage,
      oStorage.GetActiveSpans(),
      psy::ESimulationSpace::World,
      core::math::Mat4::Identity(),
      render::kInvalidBindlessIndex,
      aNodes,
      16u,
      &uConnectedAfterKill);
  // Ribbon 10 split into 2 nodes (slots 6,7 -> 1 seg) + 2 nodes (slots 9,0 -> 1 seg) = 2 segs;
  // Ribbon 20 = 0 segs; Ribbon 30 = 2 segs; Total = 4 connected segments (not 5!).
  REQUIRE(uNodesAfterKill == 8u);
  REQUIRE(uConnectedAfterKill == 4u);
  REQUIRE((aNodes[1].m_uSegmentFlags & psy::kGpuRibbonFlagConnectNext) == 0u); // Cut at dead gap!

  // Verify CPsyRenderPass::SubmitRibbonBatch + ExecuteTransparent emits Vertex-Pulling Draw((N - 1) * 6).
  CSpyRenderDevice oDevice(true);
  REQUIRE(oDevice.Initialize(render::WindowDesc{320, 240, "F6_03d_RibbonPass", false}));
  psy::CPsyRenderPass oPass;
  psy::SPsyRenderPassConfig oPassCfg{};
  oPassCfg.m_uMaxParticlesPerFrame = 64u;
  oPassCfg.m_uMaxBatchesPerFrame = 8u;
  REQUIRE(oPass.Initialize(oDevice, render::Backend::Vulkan, oPassCfg));

  REQUIRE(oDevice.BeginFrame(render::Color{0, 0, 0, 255}));
  REQUIRE(oDevice.BeginScene3D(render::Color{0, 0, 0, 255}));
  oDevice.ClearFrameCaptures();

  oPass.BeginPass(psy::SPsyCameraViewDesc{});
  psy::SPsyRibbonDrawBatchDesc oBatchDesc{};
  oBatchDesc.m_eBlendMode = psy::EPsyBlendMode::AlphaBlend;
  oBatchDesc.m_bSoftParticles = true;
  REQUIRE(oPass.SubmitRibbonBatch(aNodes, uNodesAfterKill, oBatchDesc));
  REQUIRE(oPass.GetPendingTransparentRibbonNodeCount() == uNodesAfterKill);

  oPass.ExecuteTransparent(oDevice);
  oDevice.EndScene3D();
  oDevice.EndFrame();

  REQUIRE(oDevice.m_vctDraws.size() == 1u);
  REQUIRE(oDevice.m_vctDraws[0].vertexCount == (uNodesAfterKill - 1u) * 6u);
  REQUIRE(oDevice.m_vctDraws[0].instanceCount == 1u);
  REQUIRE(oPass.GetLastFrameStats().m_uRibbonBatchCount == 1u);
  REQUIRE(oPass.GetLastFrameStats().m_uRibbonNodeCount == uNodesAfterKill);
  REQUIRE(oPass.GetLastFrameStats().m_uRibbonSegmentCount == uNodesAfterKill - 1u);

  oPass.Shutdown(oDevice);
  oDevice.Shutdown();
}
