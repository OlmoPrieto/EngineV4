#include "render/BindlessTable.h"
#include "render/RenderDevice.h"
#include "render/RingAllocator.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace render
{
  namespace
  {
    // Null-rendering device for non-visual execution; draw and input operations intentionally do nothing.
    class CHeadlessDevice final : public IRenderDevice
    {
    public:
      bool Initialize(const WindowDesc &oDesc) override
      {
        m_oBindlessAllocator.Initialize(kMaxBindlessTextures);
        m_dctTextureBindless.clear();
        m_iWidth = oDesc.width > 0 ? oDesc.width : 800;
        m_iHeight = oDesc.height > 0 ? oDesc.height : 600;
        m_bReady = true;
        SDepthTextureDesc oDefaultDepthDesc{};
        oDefaultDepthDesc.m_iWidth = m_iWidth;
        oDefaultDepthDesc.m_iHeight = m_iHeight;
        oDefaultDepthDesc.m_bSampleable = true;
        oDefaultDepthDesc.m_pName = "HeadlessDefaultDepth";
        m_oDefaultDepthTexture = CreateDepthTexture(oDefaultDepthDesc);
        return true;
      }
      int GetScreenWidth() const override
      {
        return m_iWidth;
      }
      int GetScreenHeight() const override
      {
        return m_iHeight;
      }
      void Shutdown() override
      {
        m_vctRetiredTargets.clear();
        m_dctBuffers.clear();
        m_dctTextureBindless.clear();
        m_oBindlessAllocator.Reset();
        m_oDefaultDepthTexture = {};
        m_oBarrierStats = {};
        m_bInFrame = false;
        m_bReady = false;
      }
      bool BeginFrame(Color) override
      {
        if (!m_bReady)
          return false;
        for (auto &oPair : m_dctBuffers)
          if (oPair.second.m_oAllocator.FrameCount() != 0)
            oPair.second.m_oAllocator.BeginFrame(m_uFrame);
        m_bInFrame = true;
        return true;
      }
      void EndFrame() override
      {
        m_bInFrame = false;
        m_uFrame = (m_uFrame + 1) % kMaxFramesInFlight;
        CollectRetiredTargets();
      }
      void DrawTriangle() override
      {
      }
      bool WindowShouldClose() const override
      {
        return !m_bReady;
      }
      void PollEvents() override
      {
      }
      void DrawRect(Rect, Color, float, float) override
      {
      }
      void DrawLine(Vec2, Vec2, float, Color) override
      {
      }
      void DrawTriangleFilled(Vec2, Vec2, Vec2, Color) override
      {
      }
      void DrawTexture(Texture, Rect, Rect, Color) override
      {
      }
      void DrawText(const char *, Vec2, float, Color) override
      {
      }
      Vec2 MeasureText(const char *pText, float fSize) const override
      {
        std::size_t uCount = 0;
        if (pText)
          while (*pText++)
            ++uCount;
        return {uCount * fSize * 0.6f, fSize};
      }
      Texture CreateTexture(const ImageData &oImage) override
      {
        if (!m_bReady || oImage.width <= 0 || oImage.height <= 0)
          return {};
        const std::uint32_t uBindlessIndex = m_oBindlessAllocator.Allocate();
        const std::uint64_t uId = ++m_uNextId;
        if (uBindlessIndex != kInvalidBindlessIndex)
          m_dctTextureBindless.emplace(uId, uBindlessIndex);
        return {uId, oImage.width, oImage.height, uBindlessIndex, 1u, ETextureFormat::RGBA8Unorm};
      }
      bool SupportsTextureFormat(ETextureFormat eFormat) const override
      {
        if (!m_bReady)
          return false;
        switch (eFormat)
        {
        case ETextureFormat::RGBA8Unorm:
        case ETextureFormat::RGBA8Srgb:
        case ETextureFormat::D32Float:
        case ETextureFormat::BC7Unorm:
        case ETextureFormat::BC7Srgb:
        case ETextureFormat::ASTC_4x4_Unorm:
        case ETextureFormat::ASTC_4x4_Srgb:
        case ETextureFormat::ASTC_6x6_Unorm:
        case ETextureFormat::ASTC_6x6_Srgb:
        case ETextureFormat::ASTC_8x8_Unorm:
        case ETextureFormat::ASTC_8x8_Srgb:
          return true;
        }
        return false;
      }
      Texture CreateTextureWithMips(const TextureUploadDesc &oDesc) override
      {
        const ETextureFormat eFormat = ResolveTextureUploadFormat(oDesc);
        if (!m_bReady || eFormat == ETextureFormat::D32Float || !SupportsTextureFormat(eFormat))
          return {};
        if (oDesc.width <= 0 || oDesc.height <= 0 || oDesc.mipCount == 0 || !oDesc.pMips)
          return {};
        int iExpectedW = oDesc.width;
        int iExpectedH = oDesc.height;
        for (std::uint32_t uMip = 0; uMip < oDesc.mipCount; ++uMip)
        {
          const TextureMipData &oMip = oDesc.pMips[uMip];
          if (oMip.width != iExpectedW || oMip.height != iExpectedH || !oMip.pRgba)
            return {};
          const std::size_t uExpectedBytes =
              CalculateTextureMipByteSize(eFormat, static_cast<std::uint32_t>(oMip.width),
                                          static_cast<std::uint32_t>(oMip.height));
          if (uExpectedBytes == 0u || oMip.uByteSize < uExpectedBytes)
            return {};
          iExpectedW = std::max(1, iExpectedW >> 1);
          iExpectedH = std::max(1, iExpectedH >> 1);
        }
        const std::uint32_t uBindlessIndex = m_oBindlessAllocator.Allocate();
        const std::uint64_t uId = ++m_uNextId;
        if (uBindlessIndex != kInvalidBindlessIndex)
          m_dctTextureBindless.emplace(uId, uBindlessIndex);
        return {uId, oDesc.width, oDesc.height, uBindlessIndex, oDesc.mipCount, eFormat};
      }
      RenderTexture CreateRenderTexture(int iWidth, int iHeight) override
      {
        if (!m_bReady || iWidth <= 0 || iHeight <= 0)
          return {};
        const std::uint32_t uBindlessIndex = m_oBindlessAllocator.Allocate();
        const std::uint64_t uId = ++m_uNextId;
        if (uBindlessIndex != kInvalidBindlessIndex)
          m_dctTextureBindless.emplace(uId, uBindlessIndex);
        return {uId, {uId, iWidth, iHeight, uBindlessIndex}};
      }
      void DestroyRenderTexture(RenderTexture oTarget) override
      {
        DestroyTexture(oTarget.texture);
      }
      void DestroyTexture(Texture oTexture) override
      {
        auto it = m_dctTextureBindless.find(oTexture.id);
        if (it == m_dctTextureBindless.end())
          return;
        m_oBindlessAllocator.Free(it->second);
        m_dctTextureBindless.erase(it);
      }
      SRenderTarget CreateRenderTarget(const SRenderTargetDesc &oDesc) override
      {
        if (!m_bReady)
          return {};
        const int iWidth = std::max(1, oDesc.m_iWidth);
        const int iHeight = std::max(1, oDesc.m_iHeight);
        SRenderTarget oTarget{};
        oTarget.m_oColor = CreateRenderTexture(iWidth, iHeight);
        if (!oTarget.m_oColor)
          return {};
        const std::uint64_t uDepthId = ++m_uNextId;
        oTarget.m_oDepth = {uDepthId, iWidth, iHeight, kInvalidBindlessIndex, 1u};
        oTarget.m_uId = ++m_uNextId;
        oTarget.m_iWidth = iWidth;
        oTarget.m_iHeight = iHeight;
        m_setLiveTargets.insert(oTarget.m_uId);
        return oTarget;
      }
      // Deferred: textures are released only after kMaxFramesInFlight EndFrame calls.
      void DestroyRenderTarget(const SRenderTarget &oTarget) override
      {
        if (oTarget.m_uId == 0 || m_setLiveTargets.erase(oTarget.m_uId) == 0)
          return;
        m_vctRetiredTargets.push_back({oTarget.m_oColor, kMaxFramesInFlight});
      }
      UiTextureId GetUiTextureId(Texture oTexture) override
      {
        if (!m_bReady || !oTexture || m_dctTextureBindless.find(oTexture.id) == m_dctTextureBindless.end())
          return kInvalidUiTextureId;
        return static_cast<UiTextureId>(oTexture.id);
      }
      bool SupportsBindless() const override
      {
        return m_bReady && m_oBindlessAllocator.Capacity() > 0;
      }
      std::uint32_t GetBindlessTextureCapacity() const override
      {
        return m_bReady ? m_oBindlessAllocator.Capacity() : 0u;
      }
      std::uint32_t GetBindlessTextureIndex(Texture oTexture) const override
      {
        if (!m_bReady || !oTexture)
          return kInvalidBindlessIndex;
        auto it = m_dctTextureBindless.find(oTexture.id);
        return it != m_dctTextureBindless.end() ? it->second : kInvalidBindlessIndex;
      }
      void PushScissor(Rect) override
      {
      }
      void PopScissor() override
      {
      }
      void SetBlendMode(BlendMode) override
      {
      }
      // 3D RHI (F0-03): CPU-only buffers so ring logic can be exercised without a window or GPU.
      Buffer CreateBuffer(const BufferDesc &oDesc) override
      {
        if (oDesc.size == 0)
          return {};
        SBuffer oBuffer;
        Buffer oHandle{};
        oHandle.usage = oDesc.usage;
        oHandle.ring = oDesc.ring;
        if (oDesc.ring)
        {
          if (!oBuffer.m_oAllocator.Initialize(oDesc.size, kMaxFramesInFlight))
            return {};
          oBuffer.m_oAllocator.BeginFrame(m_uFrame);
          oHandle.size = oBuffer.m_oAllocator.TotalSize();
        }
        else
          oHandle.size = oDesc.size;
        oBuffer.m_vctBytes.assign(oHandle.size, 0);
        if (!oDesc.ring && oDesc.initialData)
          std::copy_n(static_cast<const std::uint8_t *>(oDesc.initialData), oDesc.size, oBuffer.m_vctBytes.begin());
        oHandle.id = ++m_uNextId;
        m_dctBuffers.emplace(oHandle.id, std::move(oBuffer));
        return oHandle;
      }
      void DestroyBuffer(Buffer oBuffer) override
      {
        m_dctBuffers.erase(oBuffer.id);
      }
      RingAllocation RingAllocate(Buffer oBuffer, std::uint32_t uSize, std::uint32_t uAlignment) override
      {
        auto it = m_dctBuffers.find(oBuffer.id);
        if (!m_bInFrame || it == m_dctBuffers.end() || !oBuffer.ring)
          return {};
        const std::uint32_t uOffset = it->second.m_oAllocator.Allocate(uSize, uAlignment);
        if (uOffset == CRingAllocator::kInvalidOffset)
          return {};
        RingAllocation oAllocation{};
        oAllocation.buffer = oBuffer;
        oAllocation.offset = uOffset;
        oAllocation.size = uSize;
        oAllocation.pData = it->second.m_vctBytes.data() + uOffset;
        return oAllocation;
      }
      Shader LoadShader(const std::string &sVertex, const std::string & /*sFragment*/) override
      {
        if (!m_bReady || sVertex.empty())
          return {};
        return {++m_uNextId};
      }
      Pipeline3D CreatePipeline3D(const PipelineDesc3D &oDesc) override
      {
        if (!m_bReady || !oDesc.shader || oDesc.attributeCount > kMaxVertexAttributes)
          return {};
        if (oDesc.vertexStride == 0u && oDesc.attributeCount != 0u)
          return {};
        return {++m_uNextId};
      }
      void Draw(const DrawDesc &oDesc) override
      {
        if (!m_bInRenderGraphPass || oDesc.vertexCount == 0u || oDesc.instanceCount == 0u)
          return;
        // Vertex Pulling: vertices.buffer.id == 0 is valid when vertexCount > 0 && instanceCount > 0.
        if (oDesc.vertices.buffer.id == 0u)
          return;
        auto it = m_dctBuffers.find(oDesc.vertices.buffer.id);
        if (it == m_dctBuffers.end() || oDesc.vertices.offset >= it->second.m_vctBytes.size())
          return;
      }
      bool BeginScene3D(Color) override
      {
        if (!m_bInFrame || m_bInRenderGraphPass)
          return false;
        m_bInRenderGraphPass = true;
        return true;
      }
      void EndScene3D() override
      {
        m_bInRenderGraphPass = false;
      }
      Texture CreateDepthTexture(const SDepthTextureDesc &oDesc) override
      {
        if (!m_bReady)
          return {};
        const int iWidth = std::max(1, oDesc.m_iWidth);
        const int iHeight = std::max(1, oDesc.m_iHeight);
        std::uint32_t uBindlessIndex = kInvalidBindlessIndex;
        const std::uint64_t uId = ++m_uNextId;
        if (oDesc.m_bSampleable)
        {
          uBindlessIndex = m_oBindlessAllocator.Allocate();
          if (uBindlessIndex != kInvalidBindlessIndex)
            m_dctTextureBindless.emplace(uId, uBindlessIndex);
        }
        return {uId, iWidth, iHeight, uBindlessIndex, 1u, ETextureFormat::D32Float};
      }
      bool SupportsSimultaneousDepthReadAndTest() const noexcept override
      {
        return false;
      }
      Texture GetDefaultDepthTexture() const override
      {
        return m_bReady ? m_oDefaultDepthTexture : Texture{};
      }
      bool CopyDepthTexture(Texture /*oSrcDepth*/, Texture oDstDepth) override
      {
        if (!m_bReady || !m_bInFrame || m_bInRenderGraphPass || !oDstDepth)
          return false;
        ++m_oBarrierStats.m_uDepthCopyCount;
        return true;
      }
      SRhiBarrierStats GetRhiBarrierStats() const noexcept override
      {
        return m_oBarrierStats;
      }
      void ResetRhiBarrierStats() noexcept override
      {
        m_oBarrierStats = {};
      }
      void EmitRenderGraphBarriers(const RGBarrierDesc *pBarriers, std::uint32_t uCount) override
      {
        if (!m_bInFrame || m_bInRenderGraphPass || !pBarriers || uCount == 0u)
          return;
        for (std::uint32_t uIdx = 0u; uIdx < uCount; ++uIdx)
        {
          const RGBarrierDesc &oDesc = pBarriers[uIdx];
          ++m_oBarrierStats.m_uTotalBarriersEmitted;
          if (IsDepthAttachmentToShaderReadBarrier(oDesc))
            ++m_oBarrierStats.m_uDepthAttachmentToShaderReadCount;
          if (IsToDepthAttachmentBarrier(oDesc))
            ++m_oBarrierStats.m_uToDepthAttachmentCount;
          if (IsToDepthReadOnlyBarrier(oDesc))
            ++m_oBarrierStats.m_uToDepthReadOnlyCount;
        }
      }
      bool BeginRenderGraphPass(const RGRenderPassDesc &oDesc) override
      {
        if (!m_bInFrame || m_bInRenderGraphPass)
          return false;
        if (!oDesc.m_bHasColor && !oDesc.m_bHasDepth)
          return false;
        if (!oDesc.m_bHasColor && oDesc.m_bHasDepth)
          ++m_oBarrierStats.m_uDepthOnlyPassesBegun;
        m_bInRenderGraphPass = true;
        return true;
      }
      void EndRenderGraphPass() override
      {
        m_bInRenderGraphPass = false;
      }
      bool InitializeImGuiBackend() override
      {
        if (!m_bReady)
          return false;
        m_bImGuiInitialized = true;
        return true;
      }
      void ShutdownImGuiBackend() override
      {
        m_bImGuiInitialized = false;
      }
      void BeginImGuiBackendFrame() override
      {
      }
      void RenderImGuiDrawData(void *pDrawData) override
      {
        if (m_bImGuiInitialized && m_bInRenderGraphPass && pDrawData != nullptr)
          ++m_uImGuiDrawCount;
      }
      void *NativeWindow() const override
      {
        return nullptr;
      }

    private:
      struct SRetiredTarget
      {
        RenderTexture m_oColor{};
        std::uint32_t m_uFramesLeft = 0;
      };

      void CollectRetiredTargets()
      {
        for (auto it = m_vctRetiredTargets.begin(); it != m_vctRetiredTargets.end();)
        {
          if (--it->m_uFramesLeft == 0)
          {
            DestroyRenderTexture(it->m_oColor);
            it = m_vctRetiredTargets.erase(it);
          }
          else
            ++it;
        }
      }

      struct SBuffer
      {
        CRingAllocator m_oAllocator;
        std::vector<std::uint8_t> m_vctBytes;
      };

      std::unordered_map<std::uint64_t, SBuffer> m_dctBuffers;
      std::unordered_map<std::uint64_t, std::uint32_t> m_dctTextureBindless;
      std::unordered_set<std::uint64_t> m_setLiveTargets;
      std::vector<SRetiredTarget> m_vctRetiredTargets;
      CBindlessSlotAllocator m_oBindlessAllocator{};
      Texture m_oDefaultDepthTexture{};
      SRhiBarrierStats m_oBarrierStats{};
      std::uint32_t m_uFrame = 0;
      int m_iWidth = 800;
      int m_iHeight = 600;
      bool m_bInFrame = false;
      bool m_bInRenderGraphPass = false;
      bool m_bImGuiInitialized = false;
      std::uint64_t m_uImGuiDrawCount = 0;
      std::uint64_t m_uNextId = 0;
      bool m_bReady = false;
    };
  } // namespace

  std::unique_ptr<IRenderDevice> CreateHeadlessDevice()
  {
    return std::make_unique<CHeadlessDevice>();
  }
} // namespace render
