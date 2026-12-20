#include "render/RenderDevice.h"
#include "render/RingAllocator.h"

#include <algorithm>
#include <unordered_map>
#include <vector>

namespace render
{
  namespace
  {
    // Null-rendering device for non-visual execution; draw and input operations intentionally do nothing.
    class CHeadlessDevice final : public IRenderDevice
    {
    public:
      bool Initialize(const WindowDesc &) override
      {
        m_bReady = true;
        return true;
      }
      void Shutdown() override
      {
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
        return {++m_uNextId, oImage.width, oImage.height};
      }
      void DestroyTexture(Texture) override
      {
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
      void *NativeWindow() const override
      {
        return nullptr;
      }

    private:
      struct SBuffer
      {
        CRingAllocator m_oAllocator;
        std::vector<std::uint8_t> m_vctBytes;
      };

      std::unordered_map<std::uint64_t, SBuffer> m_dctBuffers;
      std::uint32_t m_uFrame = 0;
      bool m_bInFrame = false;
      std::uint64_t m_uNextId = 0;
      bool m_bReady = false;
    };
  } // namespace

  std::unique_ptr<IRenderDevice> CreateHeadlessDevice()
  {
    return std::make_unique<CHeadlessDevice>();
  }
} // namespace render
