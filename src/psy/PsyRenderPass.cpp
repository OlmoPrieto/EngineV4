#include "psy/PsyRenderPass.h"

#include <algorithm>
#include <cstring>

namespace psy
{

namespace
{

void SetError(std::string* _pOutError, const std::string& _rsMessage)
{
  if (_pOutError != nullptr)
  {
    *_pOutError = _rsMessage;
  }
}

[[nodiscard]] constexpr uint32_t AlignUpU32(uint32_t _uValue, uint32_t _uAlignment) noexcept
{
  return (_uValue + (_uAlignment - 1u)) & ~(_uAlignment - 1u);
}

[[nodiscard]] render::PipelineDesc3D MakePsySpritePipelineDesc(
    render::Shader _oShader,
    render::BlendMode _eBlendMode,
    bool _bDepthWrite,
    render::CullMode _eCullMode) noexcept
{
  render::PipelineDesc3D oDesc{};
  oDesc.shader = _oShader;
  // Pure Vertex Pulling: zero vertex buffer attributes; geometry pulled from SSBO slot 0.
  oDesc.vertexStride = 0u;
  oDesc.attributeCount = 0u;
  oDesc.depth = {
      render::DepthFormat::D32Float,
      true,
      _bDepthWrite,
      render::CompareOp::GreaterOrEqual};
  oDesc.raster = {_eCullMode, false, _eBlendMode, 0.0f, 0.0f, 0.0f};
  oDesc.topology = render::PrimitiveTopology::TriangleList;
  oDesc.hasColorAttachment = true;
  return oDesc;
}

[[nodiscard]] render::ETextureFormat ResolveRenderTextureFormat(
    assets::ETexturePixelFormat _ePixelFormat,
    bool _bSrgb) noexcept
{
  switch (_ePixelFormat)
  {
    case assets::ETexturePixelFormat::RGBA8:
      return _bSrgb ? render::ETextureFormat::RGBA8Srgb : render::ETextureFormat::RGBA8Unorm;
    case assets::ETexturePixelFormat::BC7:
      return _bSrgb ? render::ETextureFormat::BC7Srgb : render::ETextureFormat::BC7Unorm;
    case assets::ETexturePixelFormat::ASTC_4x4:
      return _bSrgb ? render::ETextureFormat::ASTC_4x4_Srgb : render::ETextureFormat::ASTC_4x4_Unorm;
    case assets::ETexturePixelFormat::ASTC_6x6:
      return _bSrgb ? render::ETextureFormat::ASTC_6x6_Srgb : render::ETextureFormat::ASTC_6x6_Unorm;
    case assets::ETexturePixelFormat::ASTC_8x8:
      return _bSrgb ? render::ETextureFormat::ASTC_8x8_Srgb : render::ETextureFormat::ASTC_8x8_Unorm;
  }
  return _bSrgb ? render::ETextureFormat::RGBA8Srgb : render::ETextureFormat::RGBA8Unorm;
}

[[nodiscard]] render::Texture UploadTextureAsset(
    render::IRenderDevice& _roDevice,
    const assets::TextureAsset& _roAsset,
    bool _bSrgbOverride)
{
  if (!_roAsset.IsValid())
  {
    return {};
  }

  std::vector<render::TextureMipData> vctMips;
  vctMips.reserve(_roAsset.m_vctMipLevels.size());
  for (const assets::TextureMipLevel& roLevel : _roAsset.m_vctMipLevels)
  {
    render::TextureMipData oMip{};
    oMip.width = static_cast<int>(roLevel.m_uWidth);
    oMip.height = static_cast<int>(roLevel.m_uHeight);
    oMip.pRgba = roLevel.m_vctRgba.data();
    oMip.uByteSize = roLevel.m_vctRgba.size();
    vctMips.push_back(oMip);
  }

  render::TextureUploadDesc oDesc{};
  oDesc.width = static_cast<int>(_roAsset.m_uWidth);
  oDesc.height = static_cast<int>(_roAsset.m_uHeight);
  oDesc.srgb = _bSrgbOverride;
  oDesc.format = ResolveRenderTextureFormat(_roAsset.m_ePixelFormat, _bSrgbOverride);
  oDesc.mipCount = static_cast<uint32_t>(vctMips.size());
  oDesc.pMips = vctMips.data();

  return _roDevice.CreateTextureWithMips(oDesc);
}

[[nodiscard]] uint32_t ClampIndexCountPerSprite(uint32_t _uCount) noexcept
{
  if (_uCount == 0u)
  {
    return kPsyQuadIndexCount;
  }
  return std::clamp(_uCount, 3u, kPsyMaxCutoutIndexCount);
}

[[nodiscard]] float ComputeBatchCentroidDistSq(
    const SGpuParticleRenderData* _pParticles,
    uint32_t _uCount,
    const core::math::Vec3& _rv3CameraPos) noexcept
{
  if ((_pParticles == nullptr) || (_uCount == 0u))
  {
    return 0.0f;
  }
  core::math::Vec3 v3Sum = core::math::Vec3::Zero();
  for (uint32_t uIdx = 0u; uIdx < _uCount; ++uIdx)
  {
    const core::math::Vec4& rv4Pos = _pParticles[uIdx].m_v4PositionAndRoll;
    v3Sum.m_fX += rv4Pos.m_fX;
    v3Sum.m_fY += rv4Pos.m_fY;
    v3Sum.m_fZ += rv4Pos.m_fZ;
  }
  const float fInvCount = 1.0f / static_cast<float>(_uCount);
  const core::math::Vec3 v3Centroid = v3Sum * fInvCount;
  return (v3Centroid - _rv3CameraPos).LengthSquared();
}

} // namespace

bool CPsyRenderPass::Initialize(
    render::IRenderDevice& _roDevice,
    render::Backend _eBackend,
    const SPsyRenderPassConfig& _roConfig,
    std::string* _pOutError)
{
  Shutdown(_roDevice);
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }

  m_oConfig.m_uMaxParticlesPerFrame = std::max(1u, _roConfig.m_uMaxParticlesPerFrame);
  m_oConfig.m_uMaxBatchesPerFrame = std::max(1u, _roConfig.m_uMaxBatchesPerFrame);
  m_oConfig.m_bEnableSoftParticles = _roConfig.m_bEnableSoftParticles;

  if (_eBackend == render::Backend::Metal)
  {
    m_oSpriteShader =
        _roDevice.LoadShader("assets/shaders/psy_particle.metal", "assets/shaders/psy_particle.metal");
  }
  else
  {
    m_oSpriteShader =
        _roDevice.LoadShader("shaders/psy_particle.vert.spv", "shaders/psy_particle.frag.spv");
  }

  if (!m_oSpriteShader)
  {
    SetError(_pOutError, "CPsyRenderPass failed to load psy_particle shader.");
    Shutdown(_roDevice);
    return false;
  }

  // Pre-warm all 5 Vertex-Pulling PSO variants up front (zero runtime PSO hitches).
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::OpaqueBackCull)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Opaque, true, render::CullMode::Back));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::OpaqueDoubleSided)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Opaque, true, render::CullMode::None));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Alpha, false, render::CullMode::None));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentAdditive)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(m_oSpriteShader, render::BlendMode::Additive, false, render::CullMode::None));
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentPremultiplied)] = _roDevice.CreatePipeline3D(
      MakePsySpritePipelineDesc(
          m_oSpriteShader,
          render::BlendMode::PremultipliedAlpha,
          false,
          render::CullMode::None));

  if (!AreAllPipelinesValid())
  {
    SetError(_pOutError, "CPsyRenderPass failed to create one or more 3D particle pipelines.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO sized for Opaque + Transparent passes (+1 alignment quantum
  // so two independent RingAllocate calls in the same frame never overflow on alignment rounding).
  const uint32_t uPayloadBytes =
      m_oConfig.m_uMaxParticlesPerFrame * static_cast<uint32_t>(sizeof(SGpuParticleRenderData));
  render::BufferDesc oRingDesc{};
  oRingDesc.size = AlignUpU32(uPayloadBytes, render::kRingMinAlignment) + render::kRingMinAlignment;
  oRingDesc.usage = render::BufferUsage::Storage;
  oRingDesc.ring = true;
  m_oParticleRingBuffer = _roDevice.CreateBuffer(oRingDesc);
  if (!m_oParticleRingBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped particle ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO for F6-03c convex cutout polygon table (slot 1, 80B/entry).
  // Sized for 2 aligned uploads per frame (Opaque + Transparent passes).
  const uint32_t uCutoutPayloadBytes =
      (m_oConfig.m_uMaxBatchesPerFrame + 1u) * static_cast<uint32_t>(sizeof(SGpuParticleCutout));
  const uint32_t uAlignedCutoutBytes = AlignUpU32(uCutoutPayloadBytes, render::kRingMinAlignment);
  render::BufferDesc oCutoutDesc{};
  oCutoutDesc.size = uAlignedCutoutBytes * 2u;
  oCutoutDesc.usage = render::BufferUsage::Storage;
  oCutoutDesc.ring = true;
  m_oCutoutRingBuffer = _roDevice.CreateBuffer(oCutoutDesc);
  if (!m_oCutoutRingBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped cutout ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // Persistently-mapped ring SSBO for F3-02 global scene lighting (slot 2, 1 directional + 64 point lights).
  // Sized for 2 aligned slots per frame so Opaque and Transparent passes never collide in the same frame.
  const uint32_t uAlignedLightBytes =
      AlignUpU32(static_cast<uint32_t>(sizeof(render::SGpuLightSceneData)), render::kRingMinAlignment);
  render::BufferDesc oLightDesc{};
  oLightDesc.size = uAlignedLightBytes * 2u;
  oLightDesc.usage = render::BufferUsage::Storage;
  oLightDesc.ring = true;
  m_oLightBuffer = _roDevice.CreateBuffer(oLightDesc);
  if (!m_oLightBuffer)
  {
    SetError(_pOutError, "CPsyRenderPass failed to allocate persistently-mapped light scene ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // 1x1 white fallback texture for untextured sprites or unresolved virtual texture paths.
  m_oFallbackWhite = _roDevice.CreateTexture(render::ImageData{1, 1, {255u, 255u, 255u, 255u}});
  if (!m_oFallbackWhite)
  {
    SetError(_pOutError, "CPsyRenderPass failed to create 1x1 white fallback texture.");
    Shutdown(_roDevice);
    return false;
  }

  // Pre-reserve CPU staging & scratch buffers once so per-frame Submit/Sort/Execute performs zero heap allocations.
  m_vctOpaqueParticles.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctTransparentParticles.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctOpaqueBatches.reserve(m_oConfig.m_uMaxBatchesPerFrame);
  m_vctTransparentBatches.reserve(m_oConfig.m_uMaxBatchesPerFrame);
  m_vctFrameCutouts.reserve(m_oConfig.m_uMaxBatchesPerFrame + 1u);
  m_vctSortScratch.reserve(m_oConfig.m_uMaxParticlesPerFrame);
  m_vctFrameCutouts.push_back(MakeDefaultQuadGpuCutout());
  m_uNextSubmitOrder = 0u;

  m_oFrameAccumStats = {};
  m_oLastFrameStats = {};
  m_bInitialized = true;
  return true;
}

void CPsyRenderPass::Shutdown(render::IRenderDevice& _roDevice)
{
  for (render::Pipeline3D& roPipe : m_aoPipelines)
  {
    if (roPipe)
    {
      _roDevice.DestroyPipeline3D(roPipe);
    }
    roPipe = {};
  }

  for (const render::Texture& roTex : m_vctOwnedTextures)
  {
    if (roTex)
    {
      _roDevice.DestroyTexture(roTex);
    }
  }
  m_vctOwnedTextures.clear();
  m_dctTextureCache.clear();

  if (m_oFallbackWhite)
  {
    _roDevice.DestroyTexture(m_oFallbackWhite);
    m_oFallbackWhite = {};
  }
  if (m_oLightBuffer)
  {
    _roDevice.DestroyBuffer(m_oLightBuffer);
    m_oLightBuffer = {};
  }
  if (m_oCutoutRingBuffer)
  {
    _roDevice.DestroyBuffer(m_oCutoutRingBuffer);
    m_oCutoutRingBuffer = {};
  }
  if (m_oParticleRingBuffer)
  {
    _roDevice.DestroyBuffer(m_oParticleRingBuffer);
    m_oParticleRingBuffer = {};
  }
  m_oExternalLightRange = {};
  m_bHasExternalLightRange = false;
  if (m_oSpriteShader)
  {
    _roDevice.DestroyShader(m_oSpriteShader);
    m_oSpriteShader = {};
  }

  m_vctOpaqueParticles.clear();
  m_vctTransparentParticles.clear();
  m_vctOpaqueBatches.clear();
  m_vctTransparentBatches.clear();
  m_vctFrameCutouts.clear();
  m_vctSortScratch.clear();
  m_uNextSubmitOrder = 0u;
  m_oFrameAccumStats = {};
  m_oLastFrameStats = {};
  m_bInitialized = false;
}

bool CPsyRenderPass::PrewarmAsset(
    render::IRenderDevice& _roDevice,
    const CParticleSystemAsset& _roAsset,
    const assets::CAssetManager* _pAssetManager,
    std::string* _pOutError)
{
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }
  if (!m_bInitialized)
  {
    SetError(_pOutError, "CPsyRenderPass::PrewarmAsset called before Initialize().");
    return false;
  }

  const uint32_t uSetCount = _roAsset.GetSetCount();
  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSet = _roAsset.GetSet(uSetIdx);
    if (pSet == nullptr)
    {
      continue;
    }

    for (const SParticleRenderBinding& roBinding : pSet->m_vctRenderPackers)
    {
      const SPsySpriteRenderModuleDesc* pSpriteDesc = TryGetSpriteRenderModuleDesc(roBinding);
      if (pSpriteDesc == nullptr)
      {
        continue;
      }
      (void)ResolveModuleTexture(_roDevice, *pSpriteDesc, _pAssetManager);
    }
  }

  return true;
}

void CPsyRenderPass::BeginPass(const SPsyCameraViewDesc& _roCameraView) noexcept
{
  m_oCameraView = _roCameraView;
  m_vctOpaqueParticles.clear();
  m_vctTransparentParticles.clear();
  m_vctOpaqueBatches.clear();
  m_vctTransparentBatches.clear();
  m_vctSortScratch.clear();
  m_vctFrameCutouts.clear();
  if (m_vctFrameCutouts.capacity() > 0u)
  {
    m_vctFrameCutouts.push_back(MakeDefaultQuadGpuCutout());
  }
  m_uNextSubmitOrder = 0u;
  m_oFrameAccumStats = {};
}

uint16_t CPsyRenderPass::RegisterFrameCutout(const SPsyCutoutPolygon& _roCutout) noexcept
{
  if (!_roCutout.IsCustom())
  {
    return 0u;
  }
  if ((m_vctFrameCutouts.size() >= m_vctFrameCutouts.capacity()) ||
      (m_vctFrameCutouts.size() >= 65535u))
  {
    return 0u;
  }
  const uint16_t uIndex = static_cast<uint16_t>(m_vctFrameCutouts.size());
  m_vctFrameCutouts.push_back(MakeGpuParticleCutout(_roCutout));
  return uIndex;
}

uint32_t CPsyRenderPass::SubmitInstance(
    render::IRenderDevice& _roDevice,
    const CParticleSystemInstance& _roInstance,
    const assets::CAssetManager* _pAssetManager)
{
  if (!m_bInitialized || !_roInstance.IsInitialized() || _roInstance.IsStopped())
  {
    return 0u;
  }

  const CParticleSystemAsset* pAsset = _roInstance.GetAsset();
  if (pAsset == nullptr)
  {
    return 0u;
  }

  uint32_t uTotalSubmitted = 0u;
  const uint32_t uSetCount = _roInstance.GetSetCount();
  const core::math::Mat4& rm4World = _roInstance.GetWorldTransform();

  for (uint32_t uSetIdx = 0u; uSetIdx < uSetCount; ++uSetIdx)
  {
    const SParticleSetAssetDesc* pSetDesc = pAsset->GetSet(uSetIdx);
    const SParticleSetRuntimeState* pSetState = _roInstance.GetSetState(uSetIdx);
    if ((pSetDesc == nullptr) || (pSetState == nullptr))
    {
      continue;
    }

    const uint32_t uAliveInSet = pSetState->m_oStorage.AliveCount();
    if (uAliveInSet == 0u)
    {
      continue;
    }

    const SActiveSpans oSpans = pSetState->m_oStorage.GetActiveSpans();
    if (oSpans.IsEmpty())
    {
      continue;
    }

    const ESimulationSpace eSimSpace = pAsset->ResolveSetSimulationSpace(uSetIdx);

    // Support 1..N RenderModule:Sprite bindings per ParticleSet without duplicating simulation SoA.
    for (const SParticleRenderBinding& roBinding : pSetDesc->m_vctRenderPackers)
    {
      const SPsySpriteRenderModuleDesc* pSpriteDesc = TryGetSpriteRenderModuleDesc(roBinding);
      if (pSpriteDesc == nullptr)
      {
        continue;
      }

      const uint32_t uUsedBatches =
          static_cast<uint32_t>(m_vctOpaqueBatches.size() + m_vctTransparentBatches.size());
      const uint32_t uUsedParticles =
          static_cast<uint32_t>(m_vctOpaqueParticles.size() + m_vctTransparentParticles.size());

      if ((uUsedBatches >= m_oConfig.m_uMaxBatchesPerFrame) ||
          (uUsedParticles >= m_oConfig.m_uMaxParticlesPerFrame))
      {
        m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
        continue;
      }

      render::Texture oResolvedTex = m_oFallbackWhite;
      uint32_t uBindlessTexIdx = m_oFallbackWhite.bindlessIndex;
      if (pSpriteDesc->m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
      {
        uBindlessTexIdx = pSpriteDesc->m_uTextureBindlessIndex;
      }
      else
      {
        oResolvedTex = ResolveModuleTexture(_roDevice, *pSpriteDesc, _pAssetManager);
        if (oResolvedTex)
        {
          uBindlessTexIdx = (oResolvedTex.bindlessIndex != render::kInvalidBindlessIndex)
                                ? oResolvedTex.bindlessIndex
                                : _roDevice.GetBindlessTextureIndex(oResolvedTex);
        }
      }

      const bool bIsOpaque = IsOpaquePsyBlendMode(pSpriteDesc->m_eBlendMode);
      std::vector<SGpuParticleRenderData>& rvctTargetParticles =
          bIsOpaque ? m_vctOpaqueParticles : m_vctTransparentParticles;
      std::vector<SPendingBatch>& rvctTargetBatches =
          bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

      const uint32_t uRemainingBudget = m_oConfig.m_uMaxParticlesPerFrame - uUsedParticles;
      const uint32_t uCapacityBudget =
          static_cast<uint32_t>(rvctTargetParticles.capacity() - rvctTargetParticles.size());
      const uint32_t uCanWrite = std::min(uRemainingBudget, std::min(uCapacityBudget, uAliveInSet));
      if (uCanWrite == 0u)
      {
        m_oFrameAccumStats.m_uDroppedParticleCount += uAliveInSet;
        continue;
      }

      const uint16_t uCutoutIndex = RegisterFrameCutout(pSpriteDesc->m_oCutout);
      const bool bSortIntraSet = ShouldSortPsyParticles(pSpriteDesc->m_eBlendMode, pSpriteDesc->m_eSortMode);

      const uint32_t uStartOffset = static_cast<uint32_t>(rvctTargetParticles.size());
      rvctTargetParticles.resize(uStartOffset + uCanWrite);

      uint32_t uWritten = 0u;
      if (bSortIntraSet && (m_vctSortScratch.capacity() >= uCanWrite))
      {
        m_vctSortScratch.resize(uCanWrite);
        uWritten = PackPsySpriteParticlesSorted(
            *pSpriteDesc,
            pSetState->m_oStorage,
            oSpans,
            eSimSpace,
            rm4World,
            m_oCameraView.m_v3CameraPos,
            uBindlessTexIdx,
            m_vctSortScratch.data(),
            uCanWrite,
            rvctTargetParticles.data() + uStartOffset,
            uCanWrite,
            uCutoutIndex);
        m_oFrameAccumStats.m_uSortedParticleCount += uWritten;
      }
      else
      {
        uWritten = PackPsySpriteParticles(
            *pSpriteDesc,
            pSetState->m_oStorage,
            oSpans,
            eSimSpace,
            rm4World,
            uBindlessTexIdx,
            rvctTargetParticles.data() + uStartOffset,
            uCanWrite,
            uCutoutIndex);
      }

      rvctTargetParticles.resize(uStartOffset + uWritten);

      if (uWritten < uAliveInSet && uCanWrite < uAliveInSet)
      {
        m_oFrameAccumStats.m_uDroppedParticleCount += (uAliveInSet - uCanWrite);
      }

      if (uWritten > 0u)
      {
        SPendingBatch oBatch{};
        oBatch.m_uParticleOffset = uStartOffset;
        oBatch.m_uParticleCount = uWritten;
        oBatch.m_uIndexCountPerSprite =
            (uCutoutIndex != 0u)
                ? pSpriteDesc->m_oCutout.GetIndexCount()
                : ClampIndexCountPerSprite(pSpriteDesc->m_uIndexCountPerSprite);
        oBatch.m_uTextureBindlessIndex = uBindlessTexIdx;
        oBatch.m_fAlphaCutoff = pSpriteDesc->m_fAlphaCutoff;
        oBatch.m_fDistanceSq = bIsOpaque
                                   ? 0.0f
                                   : ComputeBatchCentroidDistSq(
                                         rvctTargetParticles.data() + uStartOffset,
                                         uWritten,
                                         m_oCameraView.m_v3CameraPos);
        oBatch.m_fSortBias = pSpriteDesc->m_fSortBias;
        oBatch.m_iSortPriority = pSpriteDesc->m_iSortPriority;
        oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
        oBatch.m_eBlendMode = pSpriteDesc->m_eBlendMode;
        oBatch.m_bDoubleSided = pSpriteDesc->m_bDoubleSided;
        oBatch.m_bSoftParticles = pSpriteDesc->IsSoftParticlesActive() && m_oConfig.m_bEnableSoftParticles;
        oBatch.m_oFallbackTexture = oResolvedTex ? oResolvedTex : m_oFallbackWhite;
        rvctTargetBatches.push_back(oBatch);
        uTotalSubmitted += uWritten;
      }
    }
  }

  return uTotalSubmitted;
}

uint32_t CPsyRenderPass::SubmitPool(
    render::IRenderDevice& _roDevice,
    const CParticleSystemPool& _roPool,
    const assets::CAssetManager* _pAssetManager)
{
  if (!m_bInitialized || !_roPool.IsInitialized())
  {
    return 0u;
  }

  uint32_t uTotalSubmitted = 0u;
  const uint32_t uActiveCount = _roPool.ActiveCount();
  for (uint32_t uIdx = 0u; uIdx < uActiveCount; ++uIdx)
  {
    const CParticleSystemInstance* pInst = _roPool.GetActiveInstanceAt(uIdx);
    if (pInst != nullptr)
    {
      uTotalSubmitted += SubmitInstance(_roDevice, *pInst, _pAssetManager);
    }
  }
  return uTotalSubmitted;
}

bool CPsyRenderPass::SubmitBatch(
    const SGpuParticleRenderData* _pParticles,
    uint32_t _uParticleCount,
    const SPsyDrawBatchDesc& _roBatchDesc) noexcept
{
  if (!m_bInitialized || (_pParticles == nullptr) || (_uParticleCount == 0u))
  {
    return false;
  }

  const uint32_t uUsedBatches =
      static_cast<uint32_t>(m_vctOpaqueBatches.size() + m_vctTransparentBatches.size());
  const uint32_t uUsedParticles =
      static_cast<uint32_t>(m_vctOpaqueParticles.size() + m_vctTransparentParticles.size());

  if ((uUsedBatches >= m_oConfig.m_uMaxBatchesPerFrame) ||
      (uUsedParticles >= m_oConfig.m_uMaxParticlesPerFrame))
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uParticleCount;
    return false;
  }

  const bool bIsOpaque = IsOpaquePsyBlendMode(_roBatchDesc.m_eBlendMode);
  std::vector<SGpuParticleRenderData>& rvctTargetParticles =
      bIsOpaque ? m_vctOpaqueParticles : m_vctTransparentParticles;
  std::vector<SPendingBatch>& rvctTargetBatches =
      bIsOpaque ? m_vctOpaqueBatches : m_vctTransparentBatches;

  const uint32_t uRemainingBudget = m_oConfig.m_uMaxParticlesPerFrame - uUsedParticles;
  const uint32_t uCapacityBudget =
      static_cast<uint32_t>(rvctTargetParticles.capacity() - rvctTargetParticles.size());
  const uint32_t uWriteCount = std::min(_uParticleCount, std::min(uRemainingBudget, uCapacityBudget));
  if (uWriteCount == 0u)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += _uParticleCount;
    return false;
  }
  if (uWriteCount < _uParticleCount)
  {
    m_oFrameAccumStats.m_uDroppedParticleCount += (_uParticleCount - uWriteCount);
  }

  const uint16_t uCutoutIndex = RegisterFrameCutout(_roBatchDesc.m_oCutout);
  const bool bSortIntraSet = ShouldSortPsyParticles(_roBatchDesc.m_eBlendMode, _roBatchDesc.m_eSortMode);

  const uint32_t uStartOffset = static_cast<uint32_t>(rvctTargetParticles.size());
  rvctTargetParticles.resize(uStartOffset + uWriteCount);
  SGpuParticleRenderData* pDst = rvctTargetParticles.data() + uStartOffset;

  if (bSortIntraSet && (m_vctSortScratch.capacity() >= uWriteCount))
  {
    m_vctSortScratch.resize(uWriteCount);
    for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
    {
      const core::math::Vec4& rv4Pos = _pParticles[uIdx].m_v4PositionAndRoll;
      const core::math::Vec3 v3Delta(
          rv4Pos.m_fX - m_oCameraView.m_v3CameraPos.m_fX,
          rv4Pos.m_fY - m_oCameraView.m_v3CameraPos.m_fY,
          rv4Pos.m_fZ - m_oCameraView.m_v3CameraPos.m_fZ);
      m_vctSortScratch[uIdx] = SPsySortKey{v3Delta.LengthSquared(), uIdx};
    }
    std::sort(
        m_vctSortScratch.begin(),
        m_vctSortScratch.begin() + static_cast<std::ptrdiff_t>(uWriteCount),
        [](const SPsySortKey& _roA, const SPsySortKey& _roB) noexcept {
          if (_roA.m_fDistSq != _roB.m_fDistSq)
          {
            return _roA.m_fDistSq > _roB.m_fDistSq;
          }
          return _roA.m_uSlotIndex < _roB.m_uSlotIndex;
        });
    for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
    {
      pDst[uIdx] = _pParticles[m_vctSortScratch[uIdx].m_uSlotIndex];
      if (uCutoutIndex != 0u)
      {
        pDst[uIdx].m_uAuxData0 =
            (pDst[uIdx].m_uAuxData0 & 0xFFFFu) | (static_cast<uint32_t>(uCutoutIndex) << 16u);
      }
    }
    m_oFrameAccumStats.m_uSortedParticleCount += uWriteCount;
  }
  else
  {
    std::memcpy(
        pDst,
        _pParticles,
        static_cast<size_t>(uWriteCount) * sizeof(SGpuParticleRenderData));
    if (uCutoutIndex != 0u)
    {
      for (uint32_t uIdx = 0u; uIdx < uWriteCount; ++uIdx)
      {
        pDst[uIdx].m_uAuxData0 =
            (pDst[uIdx].m_uAuxData0 & 0xFFFFu) | (static_cast<uint32_t>(uCutoutIndex) << 16u);
      }
    }
  }

  SPendingBatch oBatch{};
  oBatch.m_uParticleOffset = uStartOffset;
  oBatch.m_uParticleCount = uWriteCount;
  oBatch.m_uIndexCountPerSprite =
      (uCutoutIndex != 0u)
          ? _roBatchDesc.m_oCutout.GetIndexCount()
          : ClampIndexCountPerSprite(_roBatchDesc.m_uIndexCountPerSprite);
  oBatch.m_uTextureBindlessIndex =
      (_roBatchDesc.m_uTextureBindlessIndex != render::kInvalidBindlessIndex)
          ? _roBatchDesc.m_uTextureBindlessIndex
          : m_oFallbackWhite.bindlessIndex;
  oBatch.m_fAlphaCutoff = _roBatchDesc.m_fAlphaCutoff;
  oBatch.m_fDistanceSq = bIsOpaque
                             ? 0.0f
                             : ComputeBatchCentroidDistSq(pDst, uWriteCount, m_oCameraView.m_v3CameraPos);
  oBatch.m_fSortBias = _roBatchDesc.m_fSortBias;
  oBatch.m_iSortPriority = _roBatchDesc.m_iSortPriority;
  oBatch.m_uSubmitOrder = m_uNextSubmitOrder++;
  oBatch.m_eBlendMode = _roBatchDesc.m_eBlendMode;
  oBatch.m_bDoubleSided = _roBatchDesc.m_bDoubleSided;
  oBatch.m_bSoftParticles =
      IsTransparentPsyBlendMode(_roBatchDesc.m_eBlendMode) &&
      _roBatchDesc.m_bSoftParticles &&
      m_oConfig.m_bEnableSoftParticles;
  oBatch.m_oFallbackTexture =
      _roBatchDesc.m_oFallbackTexture ? _roBatchDesc.m_oFallbackTexture : m_oFallbackWhite;
  rvctTargetBatches.push_back(oBatch);
  return true;
}

render::RGPassHandle CPsyRenderPass::AddOpaquePassToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::RGResourceHandle _hColorTarget,
    render::RGResourceHandle _hDepthTarget,
    render::ELoadOp _eColorLoadOp,
    render::Color _oClearColor,
    render::ELoadOp _eDepthLoadOp,
    const char* _pPassName)
{
  return _roGraph.AddPass(
      (_pPassName != nullptr) ? _pPassName : "PsyOpaquePass",
      [_hColorTarget, _hDepthTarget, _eColorLoadOp, _oClearColor, _eDepthLoadOp](
          render::CRGPassBuilder& _roBuilder) {
        _roBuilder.WriteColor(_hColorTarget, _eColorLoadOp, _oClearColor, render::EStoreOp::Store);
        _roBuilder.WriteDepth(
            _hDepthTarget,
            _eDepthLoadOp,
            render::kReverseZClearDepth,
            render::EStoreOp::Store);
      },
      [this](render::IRenderDevice& _roDev, const render::CRGPassContext&) {
        ExecuteOpaque(_roDev);
      });
}

SPsyRenderGraphPasses CPsyRenderPass::AddTransparentPassToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::IRenderDevice& _roDevice,
    render::RGResourceHandle _hColorTarget,
    render::RGResourceHandle _hDepthTarget,
    int _iTargetWidth,
    int _iTargetHeight,
    const char* _pPassName,
    const char* _pCopyPassName)
{
  SPsyRenderGraphPasses oPasses{};
  const bool bSoftEnabled = m_oConfig.m_bEnableSoftParticles;
  const bool bSimultaneousDepth = _roDevice.SupportsSimultaneousDepthReadAndTest();

  if (bSoftEnabled && !bSimultaneousDepth)
  {
    // Metal / non-simultaneous depth path: copy scene depth into a transient sampleable D32Float texture
    // outside any active render pass encoder before binding read-only depth in PsyTransparentPass.
    render::RGTextureDesc oCopyDesc{};
    oCopyDesc.m_pName = "PsySoftParticleDepthCopy";
    oCopyDesc.m_iWidth = std::max(1, _iTargetWidth);
    oCopyDesc.m_iHeight = std::max(1, _iTargetHeight);
    oCopyDesc.m_eFormat = render::ETextureFormat::D32Float;
    const render::RGResourceHandle hDepthCopy = _roGraph.CreateTransientTexture(oCopyDesc);

    oPasses.m_hDepthCopyPass = _roGraph.AddDepthCopyPass(
        _hDepthTarget,
        hDepthCopy,
        (_pCopyPassName != nullptr) ? _pCopyPassName : "PsyDepthCopyPass");
    oPasses.m_hSampledDepth = hDepthCopy;

    oPasses.m_hTransparentPass = _roGraph.AddPass(
        (_pPassName != nullptr) ? _pPassName : "PsyTransparentPass",
        [_hColorTarget, _hDepthTarget, hDepthCopy](render::CRGPassBuilder& _roBuilder) {
          _roBuilder.Read(hDepthCopy, render::EResourceState::ShaderRead);
          _roBuilder.WriteColor(
              _hColorTarget,
              render::ELoadOp::Load,
              render::Color{0, 0, 0, 255},
              render::EStoreOp::Store);
          _roBuilder.ReadDepthAttachment(_hDepthTarget, render::ELoadOp::Load, render::EStoreOp::Store);
        },
        [this, hDepthCopy](render::IRenderDevice& _roDev, const render::CRGPassContext& _roCtx) {
          m_oFrameAccumStats.m_bUsedDepthCopy = true;
          const render::Texture oSampledDepth = _roCtx.GetTexture(hDepthCopy);
          ExecuteTransparent(_roDev, oSampledDepth);
        });
  }
  else
  {
    // Vulkan simultaneous read-only depth path (DEPTH_STENCIL_READ_ONLY_OPTIMAL, zero texture copy),
    // or soft-particles-disabled read-only depth testing path.
    oPasses.m_hSampledDepth = _hDepthTarget;

    oPasses.m_hTransparentPass = _roGraph.AddPass(
        (_pPassName != nullptr) ? _pPassName : "PsyTransparentPass",
        [_hColorTarget, _hDepthTarget](render::CRGPassBuilder& _roBuilder) {
          _roBuilder.WriteColor(
              _hColorTarget,
              render::ELoadOp::Load,
              render::Color{0, 0, 0, 255},
              render::EStoreOp::Store);
          _roBuilder.ReadDepthAttachment(_hDepthTarget, render::ELoadOp::Load, render::EStoreOp::Store);
        },
        [this, _hDepthTarget, bSoftEnabled, bSimultaneousDepth](
            render::IRenderDevice& _roDev,
            const render::CRGPassContext& _roCtx) {
          m_oFrameAccumStats.m_bUsedDepthReadOnly = bSoftEnabled && bSimultaneousDepth;
          render::Texture oSampledDepth{};
          if (bSoftEnabled)
          {
            oSampledDepth = _roCtx.GetTexture(_hDepthTarget);
            if (!oSampledDepth)
            {
              oSampledDepth = _roDev.GetDefaultDepthTexture();
            }
          }
          ExecuteTransparent(_roDev, oSampledDepth);
        });
  }

  return oPasses;
}

SPsyRenderGraphPasses CPsyRenderPass::AddPassesToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::IRenderDevice& _roDevice,
    render::RGResourceHandle _hColorTarget,
    render::RGResourceHandle _hDepthTarget,
    int _iTargetWidth,
    int _iTargetHeight,
    render::ELoadOp _eOpaqueColorLoadOp,
    render::Color _oClearColor,
    render::ELoadOp _eOpaqueDepthLoadOp)
{
  const render::RGPassHandle hOpaque = AddOpaquePassToRenderGraph(
      _roGraph,
      _hColorTarget,
      _hDepthTarget,
      _eOpaqueColorLoadOp,
      _oClearColor,
      _eOpaqueDepthLoadOp);

  SPsyRenderGraphPasses oPasses = AddTransparentPassToRenderGraph(
      _roGraph,
      _roDevice,
      _hColorTarget,
      _hDepthTarget,
      _iTargetWidth,
      _iTargetHeight);
  oPasses.m_hOpaquePass = hOpaque;
  return oPasses;
}

void CPsyRenderPass::ExecuteOpaque(render::IRenderDevice& _roDevice)
{
  ExecuteBatchList(
      _roDevice,
      m_vctOpaqueParticles,
      m_vctOpaqueBatches,
      render::kInvalidBindlessIndex,
      {},
      false);
  m_oLastFrameStats = m_oFrameAccumStats;
}

void CPsyRenderPass::ExecuteTransparent(
    render::IRenderDevice& _roDevice,
    render::Texture _oSampledDepthTexture)
{
  // Global level transparency sort (F6-03c, PLAN_PSY.md §5.3):
  // Sort transparent batches in-place (zero heap allocations):
  //   1. m_iSortPriority ascending (lower priority layers draw first, higher draw on top)
  //   2. (m_fDistanceSq + m_fSortBias) descending (back-to-front by squared distance, no sqrt)
  //   3. m_uSubmitOrder ascending (deterministic tie-breaker)
  if (m_vctTransparentBatches.size() > 1u)
  {
    std::sort(
        m_vctTransparentBatches.begin(),
        m_vctTransparentBatches.end(),
        [](const SPendingBatch& _roA, const SPendingBatch& _roB) noexcept {
          if (_roA.m_iSortPriority != _roB.m_iSortPriority)
          {
            return _roA.m_iSortPriority < _roB.m_iSortPriority;
          }
          const float fEffA = _roA.m_fDistanceSq + _roA.m_fSortBias;
          const float fEffB = _roB.m_fDistanceSq + _roB.m_fSortBias;
          if (fEffA != fEffB)
          {
            return fEffA > fEffB;
          }
          return _roA.m_uSubmitOrder < _roB.m_uSubmitOrder;
        });
  }
  m_oFrameAccumStats.m_uSortedTransparentBatchCount =
      static_cast<uint32_t>(m_vctTransparentBatches.size());

  uint32_t uDepthBindlessIdx = render::kInvalidBindlessIndex;
  if (m_oConfig.m_bEnableSoftParticles && _oSampledDepthTexture)
  {
    uDepthBindlessIdx =
        (_oSampledDepthTexture.bindlessIndex != render::kInvalidBindlessIndex)
            ? _oSampledDepthTexture.bindlessIndex
            : _roDevice.GetBindlessTextureIndex(_oSampledDepthTexture);
  }

  ExecuteBatchList(
      _roDevice,
      m_vctTransparentParticles,
      m_vctTransparentBatches,
      uDepthBindlessIdx,
      _oSampledDepthTexture,
      true);
  m_oLastFrameStats = m_oFrameAccumStats;
}

render::Pipeline3D CPsyRenderPass::SelectPipeline(
    EPsyBlendMode _eBlendMode,
    bool _bDoubleSided) const noexcept
{
  switch (_eBlendMode)
  {
    case EPsyBlendMode::Opaque:
    case EPsyBlendMode::AlphaTest:
      return _bDoubleSided
                 ? m_aoPipelines[static_cast<size_t>(EPipelineVariant::OpaqueDoubleSided)]
                 : m_aoPipelines[static_cast<size_t>(EPipelineVariant::OpaqueBackCull)];
    case EPsyBlendMode::AlphaBlend:
      return m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)];
    case EPsyBlendMode::Additive:
      return m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentAdditive)];
    case EPsyBlendMode::PremultipliedAlpha:
      return m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentPremultiplied)];
  }
  return m_aoPipelines[static_cast<size_t>(EPipelineVariant::TransparentAlphaBlend)];
}

render::Texture CPsyRenderPass::ResolveModuleTexture(
    render::IRenderDevice& _roDevice,
    const SPsySpriteRenderModuleDesc& _roModuleDesc,
    const assets::CAssetManager* _pAssetManager)
{
  if (_roModuleDesc.m_uTextureAssetId == assets::kInvalidAssetID)
  {
    return m_oFallbackWhite;
  }

  const STextureCacheKey oKey{_roModuleDesc.m_uTextureAssetId, _roModuleDesc.m_bSrgbTexture};
  auto it = m_dctTextureCache.find(oKey);
  if (it != m_dctTextureCache.end())
  {
    return it->second;
  }

  if (_pAssetManager != nullptr)
  {
    const assets::AssetHandle<assets::TextureAsset> hTex =
        _pAssetManager->FindHandle<assets::TextureAsset>(_roModuleDesc.m_uTextureAssetId);
    if (hTex)
    {
      const assets::TextureAsset* pCpuTex = _pAssetManager->Get<assets::TextureAsset>(hTex);
      if ((pCpuTex != nullptr) && pCpuTex->IsValid())
      {
        const render::Texture oUploaded =
            UploadTextureAsset(_roDevice, *pCpuTex, _roModuleDesc.m_bSrgbTexture);
        if (oUploaded)
        {
          m_dctTextureCache.emplace(oKey, oUploaded);
          m_vctOwnedTextures.push_back(oUploaded);
          return oUploaded;
        }
      }
    }
  }

  return m_oFallbackWhite;
}

void CPsyRenderPass::ExecuteBatchList(
    render::IRenderDevice& _roDevice,
    const std::vector<SGpuParticleRenderData>& _rvctParticles,
    const std::vector<SPendingBatch>& _rvctBatches,
    uint32_t _uDepthBindlessIndex,
    render::Texture _oDepthFallbackTexture,
    bool _bIsTransparentPass)
{
  if (!m_bInitialized || _rvctParticles.empty() || _rvctBatches.empty())
  {
    return;
  }

  const uint32_t uUploadBytes =
      static_cast<uint32_t>(_rvctParticles.size() * sizeof(SGpuParticleRenderData));
  const render::RingAllocation oRingAlloc =
      _roDevice.RingAllocate(m_oParticleRingBuffer, uUploadBytes, 16u);
  if (!oRingAlloc)
  {
    return;
  }

  std::memcpy(oRingAlloc.pData, _rvctParticles.data(), uUploadBytes);
  _roDevice.BindStorageBuffer(
      kPsyParticleStorageSlot,
      render::BufferRange{oRingAlloc.buffer, oRingAlloc.offset, oRingAlloc.size});
  m_oFrameAccumStats.m_uRingBytesUploaded += uUploadBytes;

  // Upload & bind F6-03c convex cutout polygon table SSBO at slot 1 (kPsyCutoutStorageSlot).
  // Entry 0 is always the default 4-vertex unit quad.
  if (m_oCutoutRingBuffer && !m_vctFrameCutouts.empty())
  {
    const uint32_t uCutoutBytes =
        static_cast<uint32_t>(m_vctFrameCutouts.size() * sizeof(SGpuParticleCutout));
    const render::RingAllocation oCutoutAlloc =
        _roDevice.RingAllocate(m_oCutoutRingBuffer, uCutoutBytes, 16u);
    if (oCutoutAlloc)
    {
      std::memcpy(oCutoutAlloc.pData, m_vctFrameCutouts.data(), uCutoutBytes);
      _roDevice.BindStorageBuffer(
          kPsyCutoutStorageSlot,
          render::BufferRange{oCutoutAlloc.buffer, oCutoutAlloc.offset, oCutoutAlloc.size});
      m_oFrameAccumStats.m_uActiveCutoutCount =
          (m_vctFrameCutouts.size() > 1u) ? static_cast<uint32_t>(m_vctFrameCutouts.size() - 1u) : 0u;
    }
  }

  // Bind F3-02 global light scene SSBO at slot 2 (kPbrLightStorageSlot) for optional Lit particles.
  if (m_bHasExternalLightRange && static_cast<bool>(m_oExternalLightRange.buffer))
  {
    _roDevice.BindStorageBuffer(render::kPbrLightStorageSlot, m_oExternalLightRange);
  }
  else if (m_oLightBuffer)
  {
    const uint32_t uLightBytes = static_cast<uint32_t>(sizeof(render::SGpuLightSceneData));
    const render::RingAllocation oLightAlloc =
        _roDevice.RingAllocate(m_oLightBuffer, uLightBytes, 16u);
    if (oLightAlloc)
    {
      std::memcpy(oLightAlloc.pData, &m_oLightScene, uLightBytes);
      _roDevice.BindStorageBuffer(
          render::kPbrLightStorageSlot,
          render::BufferRange{oLightAlloc.buffer, oLightAlloc.offset, oLightAlloc.size});
    }
  }

  const bool bUseBindless = _roDevice.SupportsBindless();
  if (!bUseBindless && _bIsTransparentPass)
  {
    const render::Texture oDepthTex =
        _oDepthFallbackTexture ? _oDepthFallbackTexture : m_oFallbackWhite;
    if (oDepthTex)
    {
      _roDevice.BindTexture3D(1u, oDepthTex);
    }
  }

  SPsyParticlePushConstants oPush{};
  oPush.m_m4ViewProj = m_oCameraView.m_m4ViewProj;
  oPush.m_v4CameraRightAndProj22 = core::math::Vec4(
      m_oCameraView.m_v3CameraRight.m_fX,
      m_oCameraView.m_v3CameraRight.m_fY,
      m_oCameraView.m_v3CameraRight.m_fZ,
      m_oCameraView.m_fProj22);
  oPush.m_v4CameraUpAndProj32 = core::math::Vec4(
      m_oCameraView.m_v3CameraUp.m_fX,
      m_oCameraView.m_v3CameraUp.m_fY,
      m_oCameraView.m_v3CameraUp.m_fZ,
      m_oCameraView.m_fProj32);

  uint64_t uBoundPipelineId = 0u;
  uint64_t uBoundFallbackTexId = 0u;

  for (const SPendingBatch& roBatch : _rvctBatches)
  {
    if (roBatch.m_uParticleCount == 0u)
    {
      continue;
    }

    const render::Pipeline3D oPipe = SelectPipeline(roBatch.m_eBlendMode, roBatch.m_bDoubleSided);
    if (oPipe.id != uBoundPipelineId)
    {
      _roDevice.BindPipeline3D(oPipe);
      uBoundPipelineId = oPipe.id;
    }

    if (!bUseBindless)
    {
      const render::Texture oTex =
          roBatch.m_oFallbackTexture ? roBatch.m_oFallbackTexture : m_oFallbackWhite;
      if (oTex && (oTex.id != uBoundFallbackTexId))
      {
        _roDevice.BindTexture3D(0u, oTex);
        uBoundFallbackTexId = oTex.id;
      }
    }

    oPush.m_v4CameraPosAndAlphaCutoff = core::math::Vec4(
        m_oCameraView.m_v3CameraPos.m_fX,
        m_oCameraView.m_v3CameraPos.m_fY,
        m_oCameraView.m_v3CameraPos.m_fZ,
        roBatch.m_fAlphaCutoff);
    oPush.m_uParticleOffset = roBatch.m_uParticleOffset;
    oPush.m_uParticleCount = roBatch.m_uParticleCount;
    oPush.m_uIndexCountPerSprite = roBatch.m_uIndexCountPerSprite;
    oPush.m_uDepthTextureIndex =
        (_bIsTransparentPass && roBatch.m_bSoftParticles)
            ? _uDepthBindlessIndex
            : render::kInvalidBindlessIndex;

    _roDevice.SetPushConstants(&oPush, static_cast<uint32_t>(sizeof(SPsyParticlePushConstants)));

    // Pure Vertex Pulling: vertices.buffer.id == 0, vertexCount = particleCount * indexCountPerSprite.
    render::DrawDesc oDraw{};
    oDraw.vertices = {};
    oDraw.vertexCount = roBatch.m_uParticleCount * roBatch.m_uIndexCountPerSprite;
    oDraw.instanceCount = 1u;
    oDraw.firstVertex = 0u;
    _roDevice.Draw(oDraw);

    if (_bIsTransparentPass)
    {
      ++m_oFrameAccumStats.m_uTransparentBatchCount;
      m_oFrameAccumStats.m_uTransparentParticleCount += roBatch.m_uParticleCount;
    }
    else
    {
      ++m_oFrameAccumStats.m_uOpaqueBatchCount;
      m_oFrameAccumStats.m_uOpaqueParticleCount += roBatch.m_uParticleCount;
    }
    m_oFrameAccumStats.m_uTotalVerticesPulled += oDraw.vertexCount;
  }
}

} // namespace psy
