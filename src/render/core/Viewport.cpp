#include "render/Viewport.h"

#include <algorithm>
#include <utility>

namespace render
{
  namespace
  {
    int ClampSize(int iValue, int iMin, int iMax) noexcept
    {
      return std::max(iMin, std::min(iMax, iValue));
    }
  } // namespace

  bool CViewport::Initialize(IRenderDevice &oDevice, const SConfig &oConfig)
  {
    if (m_bInitialized)
      Shutdown(oDevice);

    m_oConfig = oConfig;
    m_oConfig.m_iMinSize = std::max(1, m_oConfig.m_iMinSize);
    m_oConfig.m_iMaxSize = std::max(m_oConfig.m_iMinSize, m_oConfig.m_iMaxSize);

    const int iWidth = ClampSize(m_oConfig.m_iInitialWidth, m_oConfig.m_iMinSize, m_oConfig.m_iMaxSize);
    const int iHeight = ClampSize(m_oConfig.m_iInitialHeight, m_oConfig.m_iMinSize, m_oConfig.m_iMaxSize);

    SRenderTargetDesc oDesc{};
    oDesc.m_iWidth = iWidth;
    oDesc.m_iHeight = iHeight;
    oDesc.m_pName = "Viewport";
    m_oTarget = oDevice.CreateRenderTarget(oDesc);
    if (!m_oTarget)
    {
      m_oTarget = {};
      return false;
    }

    m_iPendingWidth = iWidth;
    m_iPendingHeight = iHeight;
    m_uStableFrames = 0;
    m_uVersion = 1;
    m_bInitialized = true;
    return true;
  }

  void CViewport::Shutdown(IRenderDevice &oDevice)
  {
    if (m_oTarget)
      oDevice.DestroyRenderTarget(m_oTarget);
    m_oTarget = {};
    m_iPendingWidth = 0;
    m_iPendingHeight = 0;
    m_uStableFrames = 0;
    m_bInitialized = false;
  }

  void CViewport::RequestResize(int iWidth, int iHeight) noexcept
  {
    const int iClampedW = ClampSize(iWidth, m_oConfig.m_iMinSize, m_oConfig.m_iMaxSize);
    const int iClampedH = ClampSize(iHeight, m_oConfig.m_iMinSize, m_oConfig.m_iMaxSize);
    if (iClampedW != m_iPendingWidth || iClampedH != m_iPendingHeight)
    {
      m_iPendingWidth = iClampedW;
      m_iPendingHeight = iClampedH;
      m_uStableFrames = 0;
    }
  }

  bool CViewport::BeginFrame(IRenderDevice &oDevice)
  {
    if (!m_bInitialized)
      return false;
    if (m_iPendingWidth == m_oTarget.m_iWidth && m_iPendingHeight == m_oTarget.m_iHeight)
      return false;
    if (m_uStableFrames < m_oConfig.m_uResizeDebounceFrames)
    {
      ++m_uStableFrames;
      return false;
    }

    SRenderTargetDesc oDesc{};
    oDesc.m_iWidth = m_iPendingWidth;
    oDesc.m_iHeight = m_iPendingHeight;
    oDesc.m_pName = "Viewport";
    SRenderTarget oNew = oDevice.CreateRenderTarget(oDesc);
    if (!oNew)
    {
      // Keep the current target and stop retrying until the UI asks for a different size.
      m_iPendingWidth = m_oTarget.m_iWidth;
      m_iPendingHeight = m_oTarget.m_iHeight;
      m_uStableFrames = 0;
      return false;
    }

    // Deferred by the backend: frames in flight may still reference the old textures.
    oDevice.DestroyRenderTarget(m_oTarget);
    m_oTarget = oNew;
    m_uStableFrames = 0;
    ++m_uVersion;
    return true;
  }

  RGResourceHandle CViewport::AddToRenderGraph(CRenderGraph &oGraph, RecordCallback fnRecord, const char *pPassName,
                                               EStoreOp eDepthStoreOp, RGResourceHandle *pOutDepth)
  {
    if (!m_bInitialized || !m_oTarget)
    {
      if (pOutDepth)
        *pOutDepth = {};
      return {};
    }

    const CRenderGraph::SImportedRenderTarget oImported = oGraph.ImportRenderTarget("ViewportTarget", m_oTarget);
    if (!oImported.m_hColor || !oImported.m_hDepth)
    {
      if (pOutDepth)
        *pOutDepth = {};
      return {};
    }

    SPassInfo oInfo{};
    oInfo.m_iWidth = m_oTarget.m_iWidth;
    oInfo.m_iHeight = m_oTarget.m_iHeight;
    oInfo.m_fAspect = GetAspect();

    const RGResourceHandle hColor = oImported.m_hColor;
    const RGResourceHandle hDepth = oImported.m_hDepth;
    if (pOutDepth)
      *pOutDepth = hDepth;

    oGraph.AddPass(
        pPassName ? pPassName : "OffscreenViewport",
        [hColor, hDepth, eDepthStoreOp](CRGPassBuilder &oBuilder) {
          oBuilder.WriteColor(hColor, ELoadOp::Clear, Color{24, 28, 38, 255}, EStoreOp::Store);
          oBuilder.WriteDepth(hDepth, ELoadOp::Clear, kReverseZClearDepth, eDepthStoreOp);
        },
        [fnRecord = std::move(fnRecord), oInfo](IRenderDevice &oDev, const CRGPassContext &oContext) {
          if (fnRecord)
            fnRecord(oDev, oContext, oInfo);
        });
    return hColor;
  }

  UiTextureId CViewport::GetUiTextureId(IRenderDevice &oDevice) const
  {
    if (!m_bInitialized || !m_oTarget)
      return kInvalidUiTextureId;
    return oDevice.GetUiTextureId(m_oTarget.m_oColor.texture);
  }
} // namespace render
