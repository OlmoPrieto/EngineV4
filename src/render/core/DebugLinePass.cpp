#include "render/DebugLinePass.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace render
{
  namespace
  {
    void SetError(std::string *pOutError, const std::string &sMessage)
    {
      if (pOutError)
        *pOutError = sMessage;
    }

    [[nodiscard]] constexpr std::uint32_t AlignUpU32(std::uint32_t uValue, std::uint32_t uAlignment) noexcept
    {
      return (uValue + (uAlignment - 1u)) & ~(uAlignment - 1u);
    }

    [[nodiscard]] PipelineDesc3D MakeDebugLinePipelineDesc(Shader oShader, bool bDepthTest) noexcept
    {
      PipelineDesc3D oDesc{};
      oDesc.shader = oShader;
      oDesc.vertexStride = static_cast<std::uint32_t>(sizeof(SDebugLineVertex));
      oDesc.attributeCount = 2u;
      oDesc.attributes[0] = {0u, VertexFormat::Float3,
                             static_cast<std::uint32_t>(offsetof(SDebugLineVertex, m_afPosition))};
      oDesc.attributes[1] = {1u, VertexFormat::UByte4Norm,
                             static_cast<std::uint32_t>(offsetof(SDebugLineVertex, m_auColor))};
      oDesc.depth = {DepthFormat::D32Float, bDepthTest, false,
                     bDepthTest ? CompareOp::GreaterOrEqual : CompareOp::Always};
      oDesc.raster = {CullMode::None, false, BlendMode::Alpha, 0.0f, 0.0f, 0.0f};
      oDesc.topology = PrimitiveTopology::LineList;
      oDesc.hasColorAttachment = true;
      return oDesc;
    }
  } // namespace

  bool CDebugLinePass::Initialize(IRenderDevice &oDevice,
                                  Backend eBackend,
                                  std::uint32_t uMaxSegments,
                                  std::string *pOutError)
  {
    Shutdown(oDevice);
    if (pOutError)
      pOutError->clear();

    m_uMaxSegments = std::max(uMaxSegments, 64u);

    if (eBackend == Backend::Metal)
      m_oShader = oDevice.LoadShader("assets/shaders/debug_lines.metal", "assets/shaders/debug_lines.metal");
    else
      m_oShader = oDevice.LoadShader("shaders/debug_lines.vert.spv", "shaders/debug_lines.frag.spv");

    if (!m_oShader)
    {
      SetError(pOutError, "CDebugLinePass failed to load debug line shader.");
      Shutdown(oDevice);
      return false;
    }

    m_oDepthTestedPipeline = oDevice.CreatePipeline3D(MakeDebugLinePipelineDesc(m_oShader, true));
    m_oOverlayPipeline = oDevice.CreatePipeline3D(MakeDebugLinePipelineDesc(m_oShader, false));
    if (!m_oDepthTestedPipeline || !m_oOverlayPipeline)
    {
      SetError(pOutError, "CDebugLinePass failed to create LineList 3D pipelines.");
      Shutdown(oDevice);
      return false;
    }

    const std::uint32_t uFrameBytes = AlignUpU32(
        m_uMaxSegments * 2u * static_cast<std::uint32_t>(sizeof(SDebugLineVertex)), kRingMinAlignment);
    BufferDesc oVbDesc{};
    oVbDesc.size = uFrameBytes;
    oVbDesc.usage = BufferUsage::Vertex;
    oVbDesc.ring = true;
    m_oVertexRingBuffer = oDevice.CreateBuffer(oVbDesc);
    if (!m_oVertexRingBuffer)
    {
      SetError(pOutError, "CDebugLinePass failed to allocate per-frame vertex ring buffer.");
      Shutdown(oDevice);
      return false;
    }

    m_uLastFrameSegmentCount = 0u;
    m_bDepthTestEnabled = true;
    m_bInitialized = true;
    return true;
  }

  void CDebugLinePass::Shutdown(IRenderDevice &oDevice)
  {
    if (m_oVertexRingBuffer)
      oDevice.DestroyBuffer(m_oVertexRingBuffer);
    if (m_oOverlayPipeline)
      oDevice.DestroyPipeline3D(m_oOverlayPipeline);
    if (m_oDepthTestedPipeline)
      oDevice.DestroyPipeline3D(m_oDepthTestedPipeline);
    if (m_oShader)
      oDevice.DestroyShader(m_oShader);

    m_oVertexRingBuffer = {};
    m_oOverlayPipeline = {};
    m_oDepthTestedPipeline = {};
    m_oShader = {};
    m_uMaxSegments = 0u;
    m_uLastFrameSegmentCount = 0u;
    m_bInitialized = false;
  }

  RGPassHandle CDebugLinePass::AddToRenderGraph(CRenderGraph &rGraph,
                                                RGResourceHandle hColorTarget,
                                                RGResourceHandle hDepthTarget,
                                                const CDebugDraw &rDebugDraw,
                                                const char *pPassName,
                                                EStoreOp eDepthStoreOp)
  {
    if (!m_bInitialized || !hColorTarget)
      return {};

    const CDebugDraw *pDebugDraw = &rDebugDraw;
    return rGraph.AddPass(
        pPassName ? pPassName : "DebugLinesPass",
        [hColorTarget, hDepthTarget, eDepthStoreOp](CRGPassBuilder &rBuilder) {
          rBuilder.WriteColor(hColorTarget, ELoadOp::Load, Color{0, 0, 0, 0}, EStoreOp::Store);
          if (hDepthTarget)
            rBuilder.WriteDepth(hDepthTarget, ELoadOp::Load, kReverseZClearDepth, eDepthStoreOp);
        },
        [this, pDebugDraw](IRenderDevice &rDevice, const CRGPassContext &) {
          if (pDebugDraw != nullptr)
            Execute(rDevice, *pDebugDraw);
        });
  }

  void CDebugLinePass::Execute(IRenderDevice &oDevice, const CDebugDraw &rDebugDraw)
  {
    m_uLastFrameSegmentCount = 0u;
    if (!m_bInitialized)
      return;

    const std::uint32_t uAvailableSegments = rDebugDraw.GetSegmentCount();
    const std::uint32_t uDrawSegments = std::min(uAvailableSegments, m_uMaxSegments);
    if (uDrawSegments == 0u)
      return;

    const std::uint32_t uVertexCount = uDrawSegments * 2u;
    const std::uint32_t uByteSize = uVertexCount * static_cast<std::uint32_t>(sizeof(SDebugLineVertex));
    const RingAllocation oAlloc = oDevice.RingAllocate(m_oVertexRingBuffer, uByteSize, 16u);
    if (!oAlloc)
      return;

    std::memcpy(oAlloc.pData, rDebugDraw.GetVertexData(), uByteSize);

    oDevice.BindPipeline3D(m_bDepthTestEnabled ? m_oDepthTestedPipeline : m_oOverlayPipeline);

    SDebugLinePushConstants oPush{};
    std::memcpy(oPush.m_afViewProj, m_m4ViewProj.Data(), sizeof(oPush.m_afViewProj));
    oDevice.SetPushConstants(&oPush, static_cast<std::uint32_t>(sizeof(SDebugLinePushConstants)));

    DrawDesc oDraw{};
    oDraw.vertices = {oAlloc.buffer, oAlloc.offset, uByteSize};
    oDraw.vertexCount = uVertexCount;
    oDraw.instanceCount = 1u;
    oDraw.firstVertex = 0u;
    oDevice.Draw(oDraw);

    m_uLastFrameSegmentCount = uDrawSegments;
  }
} // namespace render
