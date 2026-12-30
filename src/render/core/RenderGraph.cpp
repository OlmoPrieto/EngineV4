#include "render/RenderGraph.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <queue>
#include <utility>

namespace render
{
  namespace
  {
    bool IsWriteState(EResourceState eState) noexcept
    {
      return eState == EResourceState::ColorAttachment || eState == EResourceState::DepthAttachment ||
             eState == EResourceState::TransferDst;
    }

    void AddUniqueEdge(std::vector<std::vector<std::uint32_t>> &vctAdj, std::vector<std::uint32_t> &vctInDegree,
                       std::uint32_t uFrom, std::uint32_t uTo)
    {
      if (uFrom == uTo)
        return;
      auto &vctNeighbors = vctAdj[uFrom];
      if (std::find(vctNeighbors.begin(), vctNeighbors.end(), uTo) != vctNeighbors.end())
        return;
      vctNeighbors.push_back(uTo);
      ++vctInDegree[uTo];
    }
  } // namespace

  // ---- CRGPassContext -------------------------------------------------------------------------

  CRGPassContext::CRGPassContext(const CRenderGraph &oGraph) noexcept : m_oGraph(oGraph)
  {
  }

  Texture CRGPassContext::GetTexture(RGResourceHandle hResource) const noexcept
  {
    if (!m_oGraph.IsValidResource(hResource))
      return {};
    const auto &oRes = m_oGraph.m_vctResources[hResource.m_uIndex];
    if (oRes.m_oRenderTexture)
      return oRes.m_oRenderTexture.texture;
    return oRes.m_oTexture;
  }

  RenderTexture CRGPassContext::GetRenderTexture(RGResourceHandle hResource) const noexcept
  {
    if (!m_oGraph.IsValidResource(hResource))
      return {};
    return m_oGraph.m_vctResources[hResource.m_uIndex].m_oRenderTexture;
  }

  Buffer CRGPassContext::GetBuffer(RGResourceHandle hResource) const noexcept
  {
    if (!m_oGraph.IsValidResource(hResource))
      return {};
    return m_oGraph.m_vctResources[hResource.m_uIndex].m_oBuffer;
  }

  // ---- CRGPassBuilder -------------------------------------------------------------------------

  CRGPassBuilder::CRGPassBuilder(CRenderGraph &oGraph, std::uint32_t uPassIndex) noexcept
      : m_oGraph(oGraph), m_uPassIndex(uPassIndex)
  {
  }

  CRGPassBuilder &CRGPassBuilder::Read(RGResourceHandle hResource, EResourceState eState)
  {
    m_oGraph.AddPassRead(m_uPassIndex, hResource, eState);
    return *this;
  }

  CRGPassBuilder &CRGPassBuilder::Write(RGResourceHandle hResource, EResourceState eState)
  {
    m_oGraph.AddPassWrite(m_uPassIndex, hResource, eState);
    return *this;
  }

  CRGPassBuilder &CRGPassBuilder::WriteColor(RGResourceHandle hResource, ELoadOp eLoadOp, Color oClearColor,
                                             EStoreOp eStoreOp)
  {
    m_oGraph.AddPassWrite(m_uPassIndex, hResource, EResourceState::ColorAttachment);
    m_oGraph.SetPassColorAttachment(m_uPassIndex, hResource, eLoadOp, oClearColor, eStoreOp);
    return *this;
  }

  CRGPassBuilder &CRGPassBuilder::WriteDepth(RGResourceHandle hResource, ELoadOp eLoadOp, float fClearDepth,
                                             EStoreOp eStoreOp)
  {
    m_oGraph.AddPassWrite(m_uPassIndex, hResource, EResourceState::DepthAttachment);
    m_oGraph.SetPassDepthAttachment(m_uPassIndex, hResource, eLoadOp, fClearDepth, eStoreOp, false);
    return *this;
  }

  CRGPassBuilder &CRGPassBuilder::ReadDepthAttachment(RGResourceHandle hResource, ELoadOp eLoadOp, EStoreOp eStoreOp)
  {
    m_oGraph.AddPassRead(m_uPassIndex, hResource, EResourceState::DepthReadOnly);
    m_oGraph.SetPassDepthAttachment(m_uPassIndex, hResource, eLoadOp, kReverseZClearDepth, eStoreOp, true);
    return *this;
  }

  // ---- CRenderGraph ---------------------------------------------------------------------------

  void CRenderGraph::Reset() noexcept
  {
    m_vctResources.clear();
    m_vctPasses.clear();
    m_vctExecutionOrder.clear();
    m_vctFinalBarriers.clear();
    for (STransientPoolEntry &oEntry : m_vctTransientPool)
      oEntry.m_bInUse = false;
    m_bCompiled = false;
  }

  void CRenderGraph::ReleaseTransientResources(IRenderDevice &oDevice)
  {
    for (STransientPoolEntry &oEntry : m_vctTransientPool)
    {
      if (oEntry.m_oTarget)
        oDevice.DestroyRenderTexture(oEntry.m_oTarget);
      if (oEntry.m_oDepthTexture)
        oDevice.DestroyTexture(oEntry.m_oDepthTexture);
    }
    m_vctTransientPool.clear();
  }

  RGResourceHandle CRenderGraph::ImportBackbuffer(const char *pName, EResourceState eInitialState,
                                                  EResourceState eFinalState)
  {
    SResourceNode oNode{};
    oNode.m_pName = pName ? pName : "Backbuffer";
    oNode.m_eKind = ERGResourceKind::Backbuffer;
    oNode.m_bExternal = true;
    oNode.m_eFormat = ETextureFormat::RGBA8Unorm;
    oNode.m_eInitialState = eInitialState;
    oNode.m_eFinalState = eFinalState;
    const std::uint32_t uIndex = static_cast<std::uint32_t>(m_vctResources.size());
    m_vctResources.push_back(oNode);
    m_bCompiled = false;
    return {uIndex};
  }

  RGResourceHandle CRenderGraph::ImportTexture(const char *pName, RenderTexture oTarget, EResourceState eInitialState,
                                               EResourceState eFinalState)
  {
    SResourceNode oNode{};
    oNode.m_pName = pName ? pName : "ExternalTexture";
    oNode.m_eKind = ERGResourceKind::ColorTexture;
    oNode.m_bExternal = true;
    oNode.m_iWidth = oTarget.texture.width;
    oNode.m_iHeight = oTarget.texture.height;
    oNode.m_eFormat = ETextureFormat::RGBA8Unorm;
    oNode.m_eInitialState = eInitialState;
    oNode.m_eFinalState = eFinalState;
    oNode.m_oRenderTexture = oTarget;
    oNode.m_oTexture = oTarget.texture;
    const std::uint32_t uIndex = static_cast<std::uint32_t>(m_vctResources.size());
    m_vctResources.push_back(oNode);
    m_bCompiled = false;
    return {uIndex};
  }

  RGResourceHandle CRenderGraph::ImportDepthTexture(const char *pName, Texture oDepthTexture,
                                                    EResourceState eInitialState, EResourceState eFinalState)
  {
    SResourceNode oNode{};
    oNode.m_pName = pName ? pName : "ExternalDepth";
    oNode.m_eKind = ERGResourceKind::DepthTexture;
    oNode.m_bExternal = true;
    oNode.m_iWidth = oDepthTexture.width;
    oNode.m_iHeight = oDepthTexture.height;
    oNode.m_eFormat = ETextureFormat::D32Float;
    oNode.m_eInitialState = eInitialState;
    oNode.m_eFinalState = eFinalState;
    oNode.m_oTexture = oDepthTexture;
    const std::uint32_t uIndex = static_cast<std::uint32_t>(m_vctResources.size());
    m_vctResources.push_back(oNode);
    m_bCompiled = false;
    return {uIndex};
  }

  CRenderGraph::SImportedRenderTarget CRenderGraph::ImportRenderTarget(const char *pName,
                                                                       const SRenderTarget &oTarget)
  {
    SImportedRenderTarget oResult{};
    if (!oTarget)
      return oResult;

    SResourceNode oColor{};
    oColor.m_pName = pName ? pName : "ViewportColor";
    oColor.m_eKind = ERGResourceKind::ColorTexture;
    oColor.m_bExternal = true;
    oColor.m_iWidth = oTarget.m_iWidth;
    oColor.m_iHeight = oTarget.m_iHeight;
    oColor.m_eFormat = ETextureFormat::RGBA8Unorm;
    oColor.m_eInitialState = EResourceState::ShaderRead;
    oColor.m_eFinalState = EResourceState::ShaderRead;
    oColor.m_oRenderTexture = oTarget.m_oColor;
    oColor.m_oTexture = oTarget.m_oColor.texture;
    oResult.m_hColor = {static_cast<std::uint32_t>(m_vctResources.size())};
    m_vctResources.push_back(oColor);

    SResourceNode oDepth{};
    oDepth.m_pName = "ViewportDepth";
    oDepth.m_eKind = ERGResourceKind::DepthTexture;
    oDepth.m_bExternal = true;
    oDepth.m_iWidth = oTarget.m_iWidth;
    oDepth.m_iHeight = oTarget.m_iHeight;
    oDepth.m_eFormat = ETextureFormat::D32Float;
    oDepth.m_eInitialState = EResourceState::Undefined;
    oDepth.m_eFinalState = EResourceState::Undefined;
    oDepth.m_oTexture = oTarget.m_oDepth;
    oResult.m_hDepth = {static_cast<std::uint32_t>(m_vctResources.size())};
    m_vctResources.push_back(oDepth);

    m_bCompiled = false;
    return oResult;
  }

  RGResourceHandle CRenderGraph::ImportBuffer(const char *pName, Buffer oBuffer)
  {
    SResourceNode oNode{};
    oNode.m_pName = pName ? pName : "ExternalBuffer";
    oNode.m_eKind = ERGResourceKind::Buffer;
    oNode.m_bExternal = true;
    oNode.m_oBuffer = oBuffer;
    const std::uint32_t uIndex = static_cast<std::uint32_t>(m_vctResources.size());
    m_vctResources.push_back(oNode);
    m_bCompiled = false;
    return {uIndex};
  }

  RGResourceHandle CRenderGraph::CreateTransientTexture(const RGTextureDesc &oDesc)
  {
    SResourceNode oNode{};
    oNode.m_pName = oDesc.m_pName ? oDesc.m_pName : "TransientTexture";
    oNode.m_eKind = (oDesc.m_eFormat == ETextureFormat::D32Float) ? ERGResourceKind::DepthTexture
                                                                  : ERGResourceKind::ColorTexture;
    oNode.m_bExternal = false;
    oNode.m_iWidth = oDesc.m_iWidth;
    oNode.m_iHeight = oDesc.m_iHeight;
    oNode.m_eFormat = oDesc.m_eFormat;
    oNode.m_eInitialState = EResourceState::Undefined;
    oNode.m_eFinalState = EResourceState::Undefined;
    const std::uint32_t uIndex = static_cast<std::uint32_t>(m_vctResources.size());
    m_vctResources.push_back(oNode);
    m_bCompiled = false;
    return {uIndex};
  }

  RGPassHandle CRenderGraph::AddPass(const char *pName, const SetupCallback &fnSetup, ExecuteCallback fnExecute)
  {
    const std::uint32_t uPassIndex = static_cast<std::uint32_t>(m_vctPasses.size());
    SPassNode oPass{};
    oPass.m_pName = pName ? pName : "UnnamedPass";
    oPass.m_fnExecute = std::move(fnExecute);
    m_vctPasses.push_back(std::move(oPass));

    if (fnSetup)
    {
      CRGPassBuilder oBuilder(*this, uPassIndex);
      fnSetup(oBuilder);
    }

    m_bCompiled = false;
    return {uPassIndex};
  }

  RGPassHandle CRenderGraph::AddDepthCopyPass(RGResourceHandle hSrcDepth, RGResourceHandle hDstDepth,
                                              const char *pPassName)
  {
    return AddPass(
        pPassName ? pPassName : "DepthCopyPass",
        [hSrcDepth, hDstDepth](CRGPassBuilder &oBuilder) {
          oBuilder.Read(hSrcDepth, EResourceState::TransferSrc);
          oBuilder.Write(hDstDepth, EResourceState::TransferDst);
        },
        [hSrcDepth, hDstDepth](IRenderDevice &oDevice, const CRGPassContext &oContext) {
          const Texture oSrc = oContext.GetTexture(hSrcDepth);
          const Texture oDst = oContext.GetTexture(hDstDepth);
          (void)oDevice.CopyDepthTexture(oSrc, oDst);
        });
  }

  bool CRenderGraph::Compile()
  {
    m_bCompiled = false;
    m_vctExecutionOrder.clear();
    m_vctFinalBarriers.clear();

    const std::uint32_t uPassCount = static_cast<std::uint32_t>(m_vctPasses.size());
    const std::uint32_t uResCount = static_cast<std::uint32_t>(m_vctResources.size());

    for (SPassNode &oPass : m_vctPasses)
      oPass.m_vctBarriers.clear();
    for (SResourceNode &oRes : m_vctResources)
    {
      oRes.m_uFirstOrder = kInvalidRGPass;
      oRes.m_uLastOrder = kInvalidRGPass;
    }

    if (uPassCount == 0)
    {
      m_bCompiled = true;
      return true;
    }

    // 1. Collect writers and readers per resource (in pass declaration order).
    std::vector<std::vector<std::uint32_t>> vctWriters(uResCount);
    std::vector<std::vector<std::uint32_t>> vctReaders(uResCount);
    for (std::uint32_t uPass = 0; uPass < uPassCount; ++uPass)
    {
      const SPassNode &oPass = m_vctPasses[uPass];
      for (const RGResourceUsage &oUsage : oPass.m_vctWrites)
      {
        if (IsValidResource(oUsage.m_hResource))
          vctWriters[oUsage.m_hResource.m_uIndex].push_back(uPass);
      }
      for (const RGResourceUsage &oUsage : oPass.m_vctReads)
      {
        if (IsValidResource(oUsage.m_hResource))
          vctReaders[oUsage.m_hResource.m_uIndex].push_back(uPass);
      }
    }

    // 2. Build dependency edges (WAW, RAW, WAR).
    std::vector<std::vector<std::uint32_t>> vctAdj(uPassCount);
    std::vector<std::uint32_t> vctInDegree(uPassCount, 0);

    for (std::uint32_t uRes = 0; uRes < uResCount; ++uRes)
    {
      const auto &vctResWriters = vctWriters[uRes];
      const auto &vctResReaders = vctReaders[uRes];

      // WAW: preserve declaration order among multiple writers of the same resource.
      for (std::size_t uIdx = 1; uIdx < vctResWriters.size(); ++uIdx)
        AddUniqueEdge(vctAdj, vctInDegree, vctResWriters[uIdx - 1], vctResWriters[uIdx]);

      // RAW & WAR:
      for (std::uint32_t uReader : vctResReaders)
      {
        if (vctResWriters.empty())
          continue;

        // Find the latest writer declared before uReader.
        std::uint32_t uPrevWriter = kInvalidRGPass;
        std::uint32_t uNextWriter = kInvalidRGPass;
        for (std::uint32_t uWriter : vctResWriters)
        {
          if (uWriter < uReader)
            uPrevWriter = uWriter;
          else if (uWriter > uReader && uNextWriter == kInvalidRGPass)
            uNextWriter = uWriter;
        }

        if (uPrevWriter != kInvalidRGPass)
        {
          // RAW: previous writer produces data consumed by uReader.
          AddUniqueEdge(vctAdj, vctInDegree, uPrevWriter, uReader);
          // WAR: uReader must finish reading before uNextWriter overwrites the resource.
          if (uNextWriter != kInvalidRGPass)
            AddUniqueEdge(vctAdj, vctInDegree, uReader, uNextWriter);
        }
        else
        {
          // Out-of-order registration: consumer declared before producer -> producer runs first.
          AddUniqueEdge(vctAdj, vctInDegree, vctResWriters[0], uReader);
        }
      }
    }

    // 3. Deterministic Kahn topological sort (min-heap by declaration index breaks ties).
    std::priority_queue<std::uint32_t, std::vector<std::uint32_t>, std::greater<std::uint32_t>> oReady;
    for (std::uint32_t uPass = 0; uPass < uPassCount; ++uPass)
    {
      if (vctInDegree[uPass] == 0)
        oReady.push(uPass);
    }

    m_vctExecutionOrder.reserve(uPassCount);
    while (!oReady.empty())
    {
      const std::uint32_t uCurrent = oReady.top();
      oReady.pop();
      m_vctExecutionOrder.push_back(uCurrent);

      for (std::uint32_t uNext : vctAdj[uCurrent])
      {
        if (--vctInDegree[uNext] == 0)
          oReady.push(uNext);
      }
    }

    if (m_vctExecutionOrder.size() != uPassCount)
    {
      // Cycle detected in pass dependency graph.
      m_vctExecutionOrder.clear();
      return false;
    }

    // 4. Track resource states in topological order to emit automatic barriers & lifetimes.
    std::vector<EResourceState> vctCurrentState(uResCount, EResourceState::Undefined);
    for (std::uint32_t uRes = 0; uRes < uResCount; ++uRes)
      vctCurrentState[uRes] = m_vctResources[uRes].m_eInitialState;

    auto fnRecordUsage = [&](std::uint32_t uOrderIdx, SPassNode &oPass, const RGResourceUsage &oUsage) {
      if (!IsValidResource(oUsage.m_hResource))
        return;
      const std::uint32_t uResIdx = oUsage.m_hResource.m_uIndex;
      SResourceNode &oRes = m_vctResources[uResIdx];

      if (oRes.m_uFirstOrder == kInvalidRGPass)
        oRes.m_uFirstOrder = uOrderIdx;
      oRes.m_uLastOrder = uOrderIdx;

      if (oRes.m_eKind == ERGResourceKind::Buffer)
        return;

      const EResourceState eBefore = vctCurrentState[uResIdx];
      const EResourceState eAfter = oUsage.m_eState;
      if (eAfter != EResourceState::Undefined && (eBefore != eAfter || IsWriteState(eBefore)))
      {
        oPass.m_vctBarriers.push_back({oUsage.m_hResource, eBefore, eAfter});
        vctCurrentState[uResIdx] = eAfter;
      }
    };

    for (std::uint32_t uOrderIdx = 0; uOrderIdx < uPassCount; ++uOrderIdx)
    {
      SPassNode &oPass = m_vctPasses[m_vctExecutionOrder[uOrderIdx]];
      for (const RGResourceUsage &oRead : oPass.m_vctReads)
        fnRecordUsage(uOrderIdx, oPass, oRead);
      for (const RGResourceUsage &oWrite : oPass.m_vctWrites)
        fnRecordUsage(uOrderIdx, oPass, oWrite);
    }

    // 5. Emit final state transitions for external resources if requested.
    for (std::uint32_t uResIdx = 0; uResIdx < uResCount; ++uResIdx)
    {
      const SResourceNode &oRes = m_vctResources[uResIdx];
      if (!oRes.m_bExternal || oRes.m_eKind == ERGResourceKind::Buffer)
        continue;
      if (oRes.m_eFinalState != EResourceState::Undefined && vctCurrentState[uResIdx] != oRes.m_eFinalState)
      {
        m_vctFinalBarriers.push_back({{uResIdx}, vctCurrentState[uResIdx], oRes.m_eFinalState});
      }
    }

    m_bCompiled = true;
    return true;
  }

  bool CRenderGraph::Execute(IRenderDevice &oDevice)
  {
    if (!m_bCompiled)
      return false;

    // 1. Acquire transient render targets for all referenced transient color/depth textures.
    for (SResourceNode &oRes : m_vctResources)
    {
      if (oRes.m_bExternal || oRes.m_uFirstOrder == kInvalidRGPass)
        continue;
      if (oRes.m_eKind == ERGResourceKind::ColorTexture && oRes.m_iWidth > 0 && oRes.m_iHeight > 0)
      {
        oRes.m_oRenderTexture = AcquireTransientColorTarget(oDevice, oRes.m_iWidth, oRes.m_iHeight, oRes.m_eFormat);
        oRes.m_oTexture = oRes.m_oRenderTexture.texture;
      }
      else if (oRes.m_eKind == ERGResourceKind::DepthTexture && oRes.m_iWidth > 0 && oRes.m_iHeight > 0)
      {
        oRes.m_oTexture = AcquireTransientDepthTarget(oDevice, oRes.m_iWidth, oRes.m_iHeight);
      }
    }

    // 2. Execute passes in compiled topological order, recording per-pass CPU timings (F5-03c).
    m_vctLastPassTimings.clear();
    m_vctLastPassTimings.reserve(m_vctExecutionOrder.size());
    const auto oGraphStart = std::chrono::steady_clock::now();

    const CRGPassContext oContext(*this);
    for (std::uint32_t uPassIndex : m_vctExecutionOrder)
    {
      const auto oPassStart = std::chrono::steady_clock::now();
      const SPassNode &oPass = m_vctPasses[uPassIndex];
      if (!oPass.m_vctBarriers.empty())
        EmitBarriersForList(oDevice, oPass.m_vctBarriers);

      const bool bIsGraphicsPass = oPass.m_bHasColor || oPass.m_bHasDepth;
      bool bStartedPass = false;
      if (bIsGraphicsPass)
      {
        const RGRenderPassDesc oPassDesc = GetPassRenderDesc(uPassIndex);
        bStartedPass = oDevice.BeginRenderGraphPass(oPassDesc);
      }

      if (oPass.m_fnExecute && (!bIsGraphicsPass || bStartedPass))
        oPass.m_fnExecute(oDevice, oContext);

      if (bStartedPass)
        oDevice.EndRenderGraphPass();

      const auto oPassEnd = std::chrono::steady_clock::now();
      SRGPassTiming oTiming{};
      oTiming.m_uPassIndex = uPassIndex;
      oTiming.m_fCpuTimeMs = std::chrono::duration<float, std::milli>(oPassEnd - oPassStart).count();
      const char *pName = oPass.m_pName ? oPass.m_pName : "UnnamedPass";
      std::strncpy(oTiming.m_acPassName, pName, SRGPassTiming::kMaxPassNameLength - 1u);
      oTiming.m_acPassName[SRGPassTiming::kMaxPassNameLength - 1u] = '\0';
      m_vctLastPassTimings.push_back(oTiming);
    }

    if (!m_vctFinalBarriers.empty())
      EmitBarriersForList(oDevice, m_vctFinalBarriers);

    const auto oGraphEnd = std::chrono::steady_clock::now();
    m_fLastTotalExecuteMs = std::chrono::duration<float, std::milli>(oGraphEnd - oGraphStart).count();

    return true;
  }

  const char *CRenderGraph::GetPassName(std::uint32_t uPassIndex) const noexcept
  {
    if (uPassIndex >= m_vctPasses.size())
      return "";
    return m_vctPasses[uPassIndex].m_pName;
  }

  const std::vector<RGCompiledBarrier> &CRenderGraph::GetPassBarriers(std::uint32_t uPassIndex) const noexcept
  {
    static const std::vector<RGCompiledBarrier> s_vctEmpty;
    if (uPassIndex >= m_vctPasses.size())
      return s_vctEmpty;
    return m_vctPasses[uPassIndex].m_vctBarriers;
  }

  RGRenderPassDesc CRenderGraph::GetPassRenderDesc(std::uint32_t uPassIndex) const noexcept
  {
    RGRenderPassDesc oDesc{};
    oDesc.m_bHasColor = false;
    oDesc.m_bUseBackbuffer = false;
    oDesc.m_bHasDepth = false;

    if (uPassIndex >= m_vctPasses.size())
      return oDesc;

    const SPassNode &oPass = m_vctPasses[uPassIndex];
    if (oPass.m_bHasColor && IsValidResource(oPass.m_hColorTarget))
    {
      const SResourceNode &oColorRes = m_vctResources[oPass.m_hColorTarget.m_uIndex];
      oDesc.m_bHasColor = true;
      oDesc.m_bUseBackbuffer = (oColorRes.m_eKind == ERGResourceKind::Backbuffer);
      oDesc.m_oColorTarget = oColorRes.m_oRenderTexture;
      oDesc.m_eColorLoadOp = oPass.m_eColorLoadOp;
      oDesc.m_eColorStoreOp = oPass.m_eColorStoreOp;
      oDesc.m_oClearColor = oPass.m_oClearColor;
    }

    if (oPass.m_bHasDepth && IsValidResource(oPass.m_hDepthTarget))
    {
      const SResourceNode &oDepthRes = m_vctResources[oPass.m_hDepthTarget.m_uIndex];
      oDesc.m_bHasDepth = true;
      oDesc.m_bDepthReadOnly = oPass.m_bDepthReadOnly;
      oDesc.m_oDepthTarget = oDepthRes.m_oTexture;
      oDesc.m_eDepthLoadOp = oPass.m_eDepthLoadOp;
      oDesc.m_eDepthStoreOp = oPass.m_eDepthStoreOp;
      oDesc.m_fClearDepth = oPass.m_fClearDepth;
    }

    return oDesc;
  }

  bool CRenderGraph::GetResourceLifetime(RGResourceHandle hResource, std::uint32_t &uOutFirstOrder,
                                         std::uint32_t &uOutLastOrder) const noexcept
  {
    if (!m_bCompiled || !IsValidResource(hResource))
      return false;
    const SResourceNode &oRes = m_vctResources[hResource.m_uIndex];
    if (oRes.m_uFirstOrder == kInvalidRGPass)
      return false;
    uOutFirstOrder = oRes.m_uFirstOrder;
    uOutLastOrder = oRes.m_uLastOrder;
    return true;
  }

  void CRenderGraph::AddPassRead(std::uint32_t uPassIndex, RGResourceHandle hResource, EResourceState eState)
  {
    if (uPassIndex >= m_vctPasses.size() || !IsValidResource(hResource))
      return;
    m_vctPasses[uPassIndex].m_vctReads.push_back({hResource, eState});
  }

  void CRenderGraph::AddPassWrite(std::uint32_t uPassIndex, RGResourceHandle hResource, EResourceState eState)
  {
    if (uPassIndex >= m_vctPasses.size() || !IsValidResource(hResource))
      return;
    m_vctPasses[uPassIndex].m_vctWrites.push_back({hResource, eState});
  }

  void CRenderGraph::SetPassColorAttachment(std::uint32_t uPassIndex, RGResourceHandle hResource, ELoadOp eLoadOp,
                                            Color oClearColor, EStoreOp eStoreOp)
  {
    if (uPassIndex >= m_vctPasses.size() || !IsValidResource(hResource))
      return;
    SPassNode &oPass = m_vctPasses[uPassIndex];
    oPass.m_bHasColor = true;
    oPass.m_hColorTarget = hResource;
    oPass.m_eColorLoadOp = eLoadOp;
    oPass.m_eColorStoreOp = eStoreOp;
    oPass.m_oClearColor = oClearColor;
  }

  void CRenderGraph::SetPassDepthAttachment(std::uint32_t uPassIndex, RGResourceHandle hResource, ELoadOp eLoadOp,
                                            float fClearDepth, EStoreOp eStoreOp, bool bReadOnly)
  {
    if (uPassIndex >= m_vctPasses.size() || !IsValidResource(hResource))
      return;
    SPassNode &oPass = m_vctPasses[uPassIndex];
    oPass.m_bHasDepth = true;
    oPass.m_bDepthReadOnly = bReadOnly;
    oPass.m_hDepthTarget = hResource;
    oPass.m_eDepthLoadOp = eLoadOp;
    oPass.m_eDepthStoreOp = eStoreOp;
    oPass.m_fClearDepth = fClearDepth;
  }

  bool CRenderGraph::IsValidResource(RGResourceHandle hResource) const noexcept
  {
    return hResource.m_uIndex < m_vctResources.size();
  }

  RenderTexture CRenderGraph::AcquireTransientColorTarget(IRenderDevice &oDevice, int iWidth, int iHeight,
                                                          ETextureFormat eFormat)
  {
    for (STransientPoolEntry &oEntry : m_vctTransientPool)
    {
      if (!oEntry.m_bInUse && oEntry.m_iWidth == iWidth && oEntry.m_iHeight == iHeight &&
          oEntry.m_eFormat == eFormat && oEntry.m_oTarget)
      {
        oEntry.m_bInUse = true;
        return oEntry.m_oTarget;
      }
    }

    RenderTexture oCreated = oDevice.CreateRenderTexture(iWidth, iHeight);
    if (oCreated)
      m_vctTransientPool.push_back({iWidth, iHeight, eFormat, oCreated, {}, true});
    return oCreated;
  }

  Texture CRenderGraph::AcquireTransientDepthTarget(IRenderDevice &oDevice, int iWidth, int iHeight)
  {
    for (STransientPoolEntry &oEntry : m_vctTransientPool)
    {
      if (!oEntry.m_bInUse && oEntry.m_iWidth == iWidth && oEntry.m_iHeight == iHeight &&
          oEntry.m_eFormat == ETextureFormat::D32Float && oEntry.m_oDepthTexture)
      {
        oEntry.m_bInUse = true;
        return oEntry.m_oDepthTexture;
      }
    }

    SDepthTextureDesc oDesc{};
    oDesc.m_iWidth = iWidth;
    oDesc.m_iHeight = iHeight;
    oDesc.m_eFormat = DepthFormat::D32Float;
    oDesc.m_eFilter = Filter::Nearest;
    oDesc.m_bSampleable = true;
    oDesc.m_pName = "RGTransientDepth";
    Texture oCreated = oDevice.CreateDepthTexture(oDesc);
    if (oCreated)
      m_vctTransientPool.push_back({iWidth, iHeight, ETextureFormat::D32Float, {}, oCreated, true});
    return oCreated;
  }

  void CRenderGraph::EmitBarriersForList(IRenderDevice &oDevice, const std::vector<RGCompiledBarrier> &vctBarriers)
  {
    m_vctScratchBarriers.clear();
    m_vctScratchBarriers.reserve(vctBarriers.size());
    for (const RGCompiledBarrier &oCompiled : vctBarriers)
    {
      if (!IsValidResource(oCompiled.m_hResource))
        continue;
      const SResourceNode &oRes = m_vctResources[oCompiled.m_hResource.m_uIndex];
      RGBarrierDesc oDesc{};
      oDesc.m_oTexture = oRes.m_oRenderTexture ? oRes.m_oRenderTexture.texture : oRes.m_oTexture;
      oDesc.m_bIsDepth = (oRes.m_eKind == ERGResourceKind::DepthTexture);
      oDesc.m_bIsBackbuffer = (oRes.m_eKind == ERGResourceKind::Backbuffer);
      oDesc.m_eBefore = oCompiled.m_eBefore;
      oDesc.m_eAfter = oCompiled.m_eAfter;
      m_vctScratchBarriers.push_back(oDesc);
    }

    if (!m_vctScratchBarriers.empty())
      oDevice.EmitRenderGraphBarriers(m_vctScratchBarriers.data(),
                                      static_cast<std::uint32_t>(m_vctScratchBarriers.size()));
  }
} // namespace render
