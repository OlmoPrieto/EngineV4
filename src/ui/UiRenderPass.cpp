#include "ui/UiRenderPass.h"

#include "assets/AssetManager.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace ui
{

namespace
{

void SetError(std::string* _pOutError, std::string_view _svMessage)
{
  if (_pOutError != nullptr)
  {
    _pOutError->assign(_svMessage.data(), _svMessage.size());
  }
}

// Resolves a unified logical UI shader path (e.g. "shaders/ui_quad.metal" or
// "shaders/ui_quad.vert.spv") through CAssetManager (multi-root F7-05c).
// Phase 8 entry point: replace/extend this lookup with CVirtualFileSystem / .shdb
// shader bundle resolution before falling back to raw logical paths in isolated tests.
[[nodiscard]] std::string ResolveUiShaderPath(
    const assets::CAssetManager* _pAssetManager,
    std::string_view _svLogicalPath)
{
  if (_pAssetManager != nullptr)
  {
    const std::string sResolved = _pAssetManager->ResolvePath(_svLogicalPath);
    if (!sResolved.empty())
    {
      return sResolved;
    }
  }

  return std::string(_svLogicalPath);
}

[[nodiscard]] render::PipelineDesc3D MakeUiPipelineDesc(
    render::Shader _oShader,
    render::DepthFormat _eDepthFormat,
    bool _bDepthTest,
    render::CompareOp _eDepthCompare,
    render::CullMode _eCullMode) noexcept
{
  render::PipelineDesc3D oDesc{};
  oDesc.shader = _oShader;
  // Pure Vertex Pulling: zero vertex buffer attributes; geometry pulled from SSBO slot 0.
  oDesc.vertexStride = 0u;
  oDesc.attributeCount = 0u;
  oDesc.depth = {
      _eDepthFormat,
      _bDepthTest,
      false, // UI never writes depth
      _eDepthCompare};
  oDesc.raster = {
      _eCullMode,
      false,
      render::BlendMode::Alpha,
      0.0f,
      0.0f,
      0.0f};
  oDesc.topology = render::PrimitiveTopology::TriangleList;
  oDesc.hasColorAttachment = true;
  return oDesc;
}

// Builds a column-major 2D orthographic matrix mapping virtual canvas pixels
// [0..W] x [0..H] (origin top-left, +X right, +Y down) into NDC [-1..+1] x [+1..-1] (Z = 0.5).
[[nodiscard]] core::math::Mat4 BuildScreenCanvasToClipMatrix(
    float _fVirtualWidth,
    float _fVirtualHeight) noexcept
{
  const float fW = (_fVirtualWidth > 0.0f) ? _fVirtualWidth : 1.0f;
  const float fH = (_fVirtualHeight > 0.0f) ? _fVirtualHeight : 1.0f;

  return core::math::Mat4(
      core::math::Vec4(2.0f / fW, 0.0f, 0.0f, 0.0f),
      core::math::Vec4(0.0f, -2.0f / fH, 0.0f, 0.0f),
      core::math::Vec4(0.0f, 0.0f, 1.0f, 0.0f),
      core::math::Vec4(-1.0f, 1.0f, 0.5f, 1.0f));
}

} // namespace

bool CUiRenderPass::Initialize(
    render::IRenderDevice& _roDevice,
    render::Backend _eBackend,
    const SUiRenderPassConfig& _roConfig,
    std::string* _pOutError)
{
  Shutdown(_roDevice);
  if (_pOutError != nullptr)
  {
    _pOutError->clear();
  }

  m_oConfig.m_uMaxQuadsPerFrame = std::max(1u, _roConfig.m_uMaxQuadsPerFrame);
  m_oConfig.m_uMaxCanvasesPerFrame = std::max(1u, _roConfig.m_uMaxCanvasesPerFrame);
  m_oConfig.m_pAssetManager = _roConfig.m_pAssetManager;

  if (_eBackend == render::Backend::Metal)
  {
    const std::string sMetalPath = ResolveUiShaderPath(m_oConfig.m_pAssetManager, "shaders/ui_quad.metal");
    m_oUiShader = _roDevice.LoadShader(sMetalPath, sMetalPath);
  }
  else
  {
    const std::string sVertPath = ResolveUiShaderPath(m_oConfig.m_pAssetManager, "shaders/ui_quad.vert.spv");
    const std::string sFragPath = ResolveUiShaderPath(m_oConfig.m_pAssetManager, "shaders/ui_quad.frag.spv");
    m_oUiShader = _roDevice.LoadShader(sVertPath, sFragPath);
  }

  if (!m_oUiShader)
  {
    SetError(_pOutError, "CUiRenderPass failed to load ui_quad shader.");
    Shutdown(_roDevice);
    return false;
  }

  // Pre-warm all 4 Vertex-Pulling PSOs up front:
  // 0: Screen-Space 2D overlay (no depth attachment, cull none, alpha blend)
  // 1: World-Space 3D with Reverse-Z depth test + back-face culling
  // 2: World-Space 3D with Reverse-Z depth test + double-sided (cull none)
  // 3: World-Space 3D without depth test (always-on-top diegetic/XR overlay)
  m_aoPipelines[static_cast<size_t>(EPipelineVariant::ScreenSpaceOverlay)] = _roDevice.CreatePipeline3D(
      MakeUiPipelineDesc(
          m_oUiShader,
          render::DepthFormat::None,
          false,
          render::CompareOp::Always,
          render::CullMode::None));

  m_aoPipelines[static_cast<size_t>(EPipelineVariant::WorldSpaceDepthBackCull)] = _roDevice.CreatePipeline3D(
      MakeUiPipelineDesc(
          m_oUiShader,
          render::DepthFormat::D32Float,
          true,
          render::CompareOp::GreaterOrEqual,
          render::CullMode::Back));

  m_aoPipelines[static_cast<size_t>(EPipelineVariant::WorldSpaceDepthDoubleSided)] = _roDevice.CreatePipeline3D(
      MakeUiPipelineDesc(
          m_oUiShader,
          render::DepthFormat::D32Float,
          true,
          render::CompareOp::GreaterOrEqual,
          render::CullMode::None));

  m_aoPipelines[static_cast<size_t>(EPipelineVariant::WorldSpaceNoDepth)] = _roDevice.CreatePipeline3D(
      MakeUiPipelineDesc(
          m_oUiShader,
          render::DepthFormat::D32Float,
          false,
          render::CompareOp::Always,
          render::CullMode::None));

  for (size_t uIdx = 0u; uIdx < static_cast<size_t>(EPipelineVariant::Count); ++uIdx)
  {
    if (!m_aoPipelines[uIdx])
    {
      SetError(_pOutError, "CUiRenderPass failed to create one or more UI Vertex-Pulling PSOs.");
      Shutdown(_roDevice);
      return false;
    }
  }

  // Persistently-mapped Ring SSBO for SGpuUiQuad instances (64 bytes per quad).
  render::BufferDesc oRingDesc{};
  oRingDesc.size = m_oConfig.m_uMaxQuadsPerFrame * static_cast<uint32_t>(sizeof(SGpuUiQuad));
  oRingDesc.usage = render::BufferUsage::Storage;
  oRingDesc.ring = true;
  m_oQuadRingBuffer = _roDevice.CreateBuffer(oRingDesc);
  if (!m_oQuadRingBuffer)
  {
    SetError(_pOutError, "CUiRenderPass failed to create SGpuUiQuad ring SSBO.");
    Shutdown(_roDevice);
    return false;
  }

  // 1x1 white fallback texture for untextured/missing-bindless quads.
  render::ImageData oWhiteImage{};
  oWhiteImage.width = 1;
  oWhiteImage.height = 1;
  oWhiteImage.rgba = {255u, 255u, 255u, 255u};
  m_oFallbackWhite = _roDevice.CreateTexture(oWhiteImage);
  if (!m_oFallbackWhite)
  {
    SetError(_pOutError, "CUiRenderPass failed to create fallback white texture.");
    Shutdown(_roDevice);
    return false;
  }

  // Built-in procedural ASCII SDF font & linear RGBA8 atlas.
  std::vector<uint8_t> vctFontAtlasRgba8;
  uint32_t uAtlasWidth = 0u;
  uint32_t uAtlasHeight = 0u;
  m_oBuiltinFont = CUiFontAsset::CreateBuiltinAsciiSdfFont(&vctFontAtlasRgba8, &uAtlasWidth, &uAtlasHeight);

  render::TextureMipData oFontMip{};
  oFontMip.width = static_cast<int>(uAtlasWidth);
  oFontMip.height = static_cast<int>(uAtlasHeight);
  oFontMip.pRgba = vctFontAtlasRgba8.data();
  oFontMip.uByteSize = vctFontAtlasRgba8.size();

  render::TextureUploadDesc oFontTexDesc{};
  oFontTexDesc.width = static_cast<int>(uAtlasWidth);
  oFontTexDesc.height = static_cast<int>(uAtlasHeight);
  oFontTexDesc.srgb = false;
  oFontTexDesc.format = render::ETextureFormat::RGBA8Unorm;
  oFontTexDesc.mipCount = 1u;
  oFontTexDesc.pMips = &oFontMip;

  m_oBuiltinFontAtlasTexture = _roDevice.CreateTextureWithMips(oFontTexDesc);
  if (!m_oBuiltinFontAtlasTexture)
  {
    SetError(_pOutError, "CUiRenderPass failed to upload built-in procedural SDF font atlas.");
    Shutdown(_roDevice);
    return false;
  }
  _roDevice.SetTextureFilter(m_oBuiltinFontAtlasTexture, render::Filter::Linear);
  m_oBuiltinFont.m_uAtlasBindlessIndex = _roDevice.GetBindlessTextureIndex(m_oBuiltinFontAtlasTexture);

  m_vctScreenQuads.reserve(m_oConfig.m_uMaxQuadsPerFrame);
  m_vctWorldQuads.reserve(std::min(m_oConfig.m_uMaxQuadsPerFrame, 4096u));
  m_vctScreenCanvases.reserve(m_oConfig.m_uMaxCanvasesPerFrame);
  m_vctWorldCanvases.reserve(m_oConfig.m_uMaxCanvasesPerFrame);

  m_oAccumStats = {};
  m_oLastFrameStats = {};
  m_m4WorldViewProj = core::math::Mat4::Identity();
  m_bInitialized = true;
  return true;
}

void CUiRenderPass::Shutdown(render::IRenderDevice& _roDevice)
{
  for (size_t uIdx = 0u; uIdx < static_cast<size_t>(EPipelineVariant::Count); ++uIdx)
  {
    if (m_aoPipelines[uIdx])
    {
      _roDevice.DestroyPipeline3D(m_aoPipelines[uIdx]);
      m_aoPipelines[uIdx] = {};
    }
  }

  if (m_oQuadRingBuffer)
  {
    _roDevice.DestroyBuffer(m_oQuadRingBuffer);
    m_oQuadRingBuffer = {};
  }

  if (m_oBuiltinFontAtlasTexture)
  {
    _roDevice.DestroyTexture(m_oBuiltinFontAtlasTexture);
    m_oBuiltinFontAtlasTexture = {};
  }

  if (m_oFallbackWhite)
  {
    _roDevice.DestroyTexture(m_oFallbackWhite);
    m_oFallbackWhite = {};
  }

  if (m_oUiShader)
  {
    _roDevice.DestroyShader(m_oUiShader);
    m_oUiShader = {};
  }

  m_oBuiltinFont.Clear();
  m_vctScreenQuads.clear();
  m_vctScreenCanvases.clear();
  m_vctWorldQuads.clear();
  m_vctWorldCanvases.clear();
  m_oAccumStats = {};
  m_oLastFrameStats = {};
  m_bInitialized = false;
}

void CUiRenderPass::BeginPass(const core::math::Mat4& _rm4WorldViewProj) noexcept
{
  m_m4WorldViewProj = _rm4WorldViewProj;
  m_vctScreenQuads.clear();
  m_vctScreenCanvases.clear();
  m_vctWorldQuads.clear();
  m_vctWorldCanvases.clear();
  m_oAccumStats = {};
}

uint32_t CUiRenderPass::SubmitLayoutContext(const CUiLayoutContext& _roLayoutContext) noexcept
{
  const std::vector<SGpuUiQuad>& rvctQuads = _roLayoutContext.GetQuads();
  const std::vector<SUiCanvasDrawSlice>& rvctSlices = _roLayoutContext.GetCanvasSlices();

  uint32_t uTotalSubmitted = 0u;
  for (const SUiCanvasDrawSlice& roSlice : rvctSlices)
  {
    if (roSlice.m_uQuadCount == 0u)
    {
      continue;
    }
    if ((roSlice.m_uFirstQuad >= rvctQuads.size()) ||
        (roSlice.m_uQuadCount > (rvctQuads.size() - roSlice.m_uFirstQuad)))
    {
      continue;
    }

    const uint32_t uBeforeCount =
        static_cast<uint32_t>(m_vctScreenQuads.size() + m_vctWorldQuads.size());
    if (SubmitCanvasQuads(rvctQuads.data() + roSlice.m_uFirstQuad, roSlice.m_uQuadCount, roSlice))
    {
      const uint32_t uAfterCount =
          static_cast<uint32_t>(m_vctScreenQuads.size() + m_vctWorldQuads.size());
      uTotalSubmitted += (uAfterCount - uBeforeCount);
    }
  }

  return uTotalSubmitted;
}

bool CUiRenderPass::SubmitCanvasQuads(
    const SGpuUiQuad* _pQuads,
    uint32_t _uQuadCount,
    const SUiCanvasDrawSlice& _roCanvasDesc) noexcept
{
  if ((_pQuads == nullptr) || (_uQuadCount == 0u))
  {
    return false;
  }

  const uint32_t uTotalCanvases =
      static_cast<uint32_t>(m_vctScreenCanvases.size() + m_vctWorldCanvases.size());
  if (uTotalCanvases >= m_oConfig.m_uMaxCanvasesPerFrame)
  {
    m_oAccumStats.m_uDroppedQuadCount += _uQuadCount;
    return false;
  }

  const uint32_t uCurrentQuads =
      static_cast<uint32_t>(m_vctScreenQuads.size() + m_vctWorldQuads.size());
  if (uCurrentQuads >= m_oConfig.m_uMaxQuadsPerFrame)
  {
    m_oAccumStats.m_uDroppedQuadCount += _uQuadCount;
    return false;
  }

  const uint32_t uRemainingBudget = m_oConfig.m_uMaxQuadsPerFrame - uCurrentQuads;
  const uint32_t uAcceptedQuads = std::min(_uQuadCount, uRemainingBudget);
  if (uAcceptedQuads < _uQuadCount)
  {
    m_oAccumStats.m_uDroppedQuadCount += (_uQuadCount - uAcceptedQuads);
  }

  SUiCanvasDrawSlice oLocalSlice = _roCanvasDesc;
  oLocalSlice.m_uQuadCount = uAcceptedQuads;

  if (_roCanvasDesc.m_eProjectionMode == EUiProjectionMode::WorldSpace3D)
  {
    oLocalSlice.m_uFirstQuad = static_cast<uint32_t>(m_vctWorldQuads.size());
    m_vctWorldQuads.insert(m_vctWorldQuads.end(), _pQuads, _pQuads + uAcceptedQuads);
    m_vctWorldCanvases.push_back(oLocalSlice);
    ++m_oAccumStats.m_uWorldSpaceCanvasCount;
    m_oAccumStats.m_uWorldSpaceQuadCount += uAcceptedQuads;
  }
  else
  {
    oLocalSlice.m_uFirstQuad = static_cast<uint32_t>(m_vctScreenQuads.size());
    m_vctScreenQuads.insert(m_vctScreenQuads.end(), _pQuads, _pQuads + uAcceptedQuads);
    m_vctScreenCanvases.push_back(oLocalSlice);
    ++m_oAccumStats.m_uScreenSpaceCanvasCount;
    m_oAccumStats.m_uScreenSpaceQuadCount += uAcceptedQuads;
  }

  return true;
}

render::RGPassHandle CUiRenderPass::AddWorldSpacePassToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::RGResourceHandle _hColorTarget,
    render::RGResourceHandle _hDepthTarget,
    const char* _pPassName)
{
  return _roGraph.AddPass(
      (_pPassName != nullptr) ? _pPassName : "UiWorldSpacePass",
      [_hColorTarget, _hDepthTarget](render::CRGPassBuilder& _roBuilder)
      {
        if (_hColorTarget)
        {
          _roBuilder.WriteColor(
              _hColorTarget,
              render::ELoadOp::Load,
              render::Color{0, 0, 0, 255},
              render::EStoreOp::Store);
        }
        if (_hDepthTarget)
        {
          _roBuilder.ReadDepthAttachment(
              _hDepthTarget,
              render::ELoadOp::Load,
              render::EStoreOp::Store);
        }
      },
      [this](render::IRenderDevice& _roDevice, const render::CRGPassContext&)
      {
        ExecuteWorldSpace(_roDevice);
      });
}

render::RGPassHandle CUiRenderPass::AddScreenSpacePassToRenderGraph(
    render::CRenderGraph& _roGraph,
    render::RGResourceHandle _hColorTarget,
    render::ELoadOp _eColorLoadOp,
    render::Color _oClearColor,
    const char* _pPassName)
{
  return _roGraph.AddPass(
      (_pPassName != nullptr) ? _pPassName : "UiScreenSpacePass",
      [_hColorTarget, _eColorLoadOp, _oClearColor](render::CRGPassBuilder& _roBuilder)
      {
        if (_hColorTarget)
        {
          _roBuilder.WriteColor(
              _hColorTarget,
              _eColorLoadOp,
              _oClearColor,
              render::EStoreOp::Store);
        }
      },
      [this](render::IRenderDevice& _roDevice, const render::CRGPassContext&)
      {
        ExecuteScreenSpace(_roDevice);
      });
}

void CUiRenderPass::ExecuteWorldSpace(render::IRenderDevice& _roDevice)
{
  if (!m_bInitialized || m_vctWorldQuads.empty() || m_vctWorldCanvases.empty())
  {
    m_oLastFrameStats = m_oAccumStats;
    return;
  }

  const uint32_t uUploadBytes =
      static_cast<uint32_t>(m_vctWorldQuads.size() * sizeof(SGpuUiQuad));
  const render::RingAllocation oAlloc = _roDevice.RingAllocate(m_oQuadRingBuffer, uUploadBytes, 16u);
  if (!oAlloc)
  {
    m_oAccumStats.m_uDroppedQuadCount += static_cast<uint32_t>(m_vctWorldQuads.size());
    m_oLastFrameStats = m_oAccumStats;
    return;
  }

  std::memcpy(oAlloc.pData, m_vctWorldQuads.data(), uUploadBytes);
  m_oAccumStats.m_uRingBytesUploaded += uUploadBytes;

  _roDevice.BindStorageBuffer(0u, render::BufferRange{oAlloc.buffer, oAlloc.offset, uUploadBytes});
  _roDevice.BindTexture3D(0u, m_oFallbackWhite);

  const uint32_t uFallbackWhiteIdx = _roDevice.GetBindlessTextureIndex(m_oFallbackWhite);

  for (const SUiCanvasDrawSlice& roCanvas : m_vctWorldCanvases)
  {
    if (roCanvas.m_uQuadCount == 0u)
    {
      continue;
    }

    EPipelineVariant eVariant = EPipelineVariant::WorldSpaceDepthDoubleSided;
    if (!roCanvas.m_oWorldDesc.m_bDepthTest)
    {
      eVariant = EPipelineVariant::WorldSpaceNoDepth;
    }
    else if (!roCanvas.m_oWorldDesc.m_bDoubleSided)
    {
      eVariant = EPipelineVariant::WorldSpaceDepthBackCull;
    }

    const core::math::Mat4 m4CanvasToClip =
        m_m4WorldViewProj * roCanvas.m_oWorldDesc.BuildCanvasToWorldMatrix();

    SGpuUiPushConstants oPush{};
    std::memcpy(oPush.m_afCanvasToClip, m4CanvasToClip.Data(), sizeof(oPush.m_afCanvasToClip));
    oPush.m_fSdfPixelRange = (roCanvas.m_fSdfPixelRange > 0.0f) ? roCanvas.m_fSdfPixelRange : 4.0f;
    oPush.m_uQuadBaseOffset = roCanvas.m_uFirstQuad;
    oPush.m_uFallbackWhiteBindlessIndex = uFallbackWhiteIdx;
    oPush.m_uCanvasFlags = 1u; // World-Space 3D

    _roDevice.BindPipeline3D(m_aoPipelines[static_cast<size_t>(eVariant)]);
    _roDevice.SetPushConstants(&oPush, static_cast<uint32_t>(sizeof(oPush)));

    render::DrawDesc oDraw{};
    oDraw.vertexCount = roCanvas.m_uQuadCount * 6u;
    oDraw.instanceCount = 1u;
    oDraw.firstVertex = 0u;
    _roDevice.Draw(oDraw);

    ++m_oAccumStats.m_uDrawCallCount;
  }

  m_oLastFrameStats = m_oAccumStats;
}

void CUiRenderPass::ExecuteScreenSpace(render::IRenderDevice& _roDevice)
{
  if (!m_bInitialized || m_vctScreenQuads.empty() || m_vctScreenCanvases.empty())
  {
    m_oLastFrameStats = m_oAccumStats;
    return;
  }

  const uint32_t uUploadBytes =
      static_cast<uint32_t>(m_vctScreenQuads.size() * sizeof(SGpuUiQuad));
  const render::RingAllocation oAlloc = _roDevice.RingAllocate(m_oQuadRingBuffer, uUploadBytes, 16u);
  if (!oAlloc)
  {
    m_oAccumStats.m_uDroppedQuadCount += static_cast<uint32_t>(m_vctScreenQuads.size());
    m_oLastFrameStats = m_oAccumStats;
    return;
  }

  std::memcpy(oAlloc.pData, m_vctScreenQuads.data(), uUploadBytes);
  m_oAccumStats.m_uRingBytesUploaded += uUploadBytes;

  _roDevice.BindStorageBuffer(0u, render::BufferRange{oAlloc.buffer, oAlloc.offset, uUploadBytes});
  _roDevice.BindTexture3D(0u, m_oFallbackWhite);

  const uint32_t uFallbackWhiteIdx = _roDevice.GetBindlessTextureIndex(m_oFallbackWhite);

  _roDevice.BindPipeline3D(m_aoPipelines[static_cast<size_t>(EPipelineVariant::ScreenSpaceOverlay)]);

  for (const SUiCanvasDrawSlice& roCanvas : m_vctScreenCanvases)
  {
    if (roCanvas.m_uQuadCount == 0u)
    {
      continue;
    }

    const core::math::Mat4 m4CanvasToClip =
        BuildScreenCanvasToClipMatrix(roCanvas.m_fVirtualWidth, roCanvas.m_fVirtualHeight);

    SGpuUiPushConstants oPush{};
    std::memcpy(oPush.m_afCanvasToClip, m4CanvasToClip.Data(), sizeof(oPush.m_afCanvasToClip));
    oPush.m_fSdfPixelRange = (roCanvas.m_fSdfPixelRange > 0.0f) ? roCanvas.m_fSdfPixelRange : 4.0f;
    oPush.m_uQuadBaseOffset = roCanvas.m_uFirstQuad;
    oPush.m_uFallbackWhiteBindlessIndex = uFallbackWhiteIdx;
    oPush.m_uCanvasFlags = 0u; // Screen-Space 2D

    _roDevice.SetPushConstants(&oPush, static_cast<uint32_t>(sizeof(oPush)));

    render::DrawDesc oDraw{};
    oDraw.vertexCount = roCanvas.m_uQuadCount * 6u;
    oDraw.instanceCount = 1u;
    oDraw.firstVertex = 0u;
    _roDevice.Draw(oDraw);

    ++m_oAccumStats.m_uDrawCallCount;
  }

  m_oLastFrameStats = m_oAccumStats;
}

} // namespace ui
