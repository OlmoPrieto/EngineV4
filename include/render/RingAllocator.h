#pragma once

#include "render/Rhi3D.h"

#include <cstdint>

// Window/GPU independent bookkeeping for ring buffers (F0-03). Both the Vulkan and Metal backends
// own one CRingAllocator per ring buffer and only add the mapped base pointer on top of it.
namespace render
{
  class CRingAllocator
  {
  public:
    static constexpr std::uint32_t kInvalidOffset = 0xFFFFFFFFu;

    // uCapacityPerFrame is rounded up to a multiple of kRingMinAlignment so every frame region base is
    // aligned for any sub-allocation alignment up to kRingMinAlignment. Returns false on invalid input.
    bool Initialize(std::uint32_t uCapacityPerFrame, std::uint32_t uFrameCount = kMaxFramesInFlight)
    {
      m_uFrameCount = 0;
      m_uCapacity = 0;
      m_uCursor = 0;
      m_uFrame = 0;
      if (uCapacityPerFrame == 0 || uFrameCount == 0)
        return false;
      const std::uint64_t uRounded = AlignUp64(uCapacityPerFrame, kRingMinAlignment);
      if (uRounded * uFrameCount > 0xFFFFFFFFull)
        return false;
      m_uCapacity = static_cast<std::uint32_t>(uRounded);
      m_uFrameCount = uFrameCount;
      return true;
    }

    // Selects the frame region and resets its cursor. Call once per frame after the GPU has finished
    // using that slot.
    void BeginFrame(std::uint32_t uFrameIndex)
    {
      m_uFrame = m_uFrameCount ? uFrameIndex % m_uFrameCount : 0;
      m_uCursor = 0;
    }

    // Returns the byte offset into the WHOLE buffer (frame base included) or kInvalidOffset when the
    // current region is exhausted. Never grows.
    std::uint32_t Allocate(std::uint32_t uSize, std::uint32_t uAlignment = 16)
    {
      if (m_uFrameCount == 0 || uSize == 0)
        return kInvalidOffset;
      const std::uint32_t uAlign = EffectiveAlignment(uAlignment);
      const std::uint64_t uStart = AlignUp64(m_uCursor, uAlign);
      if (uStart + uSize > m_uCapacity)
        return kInvalidOffset;
      m_uCursor = static_cast<std::uint32_t>(uStart + uSize);
      return m_uFrame * m_uCapacity + static_cast<std::uint32_t>(uStart);
    }

    // Alignment actually applied: max(request, kRingMinAlignment), rounded up to a power of two.
    static std::uint32_t EffectiveAlignment(std::uint32_t uAlignment)
    {
      std::uint32_t uAlign = uAlignment > kRingMinAlignment ? uAlignment : kRingMinAlignment;
      std::uint32_t uPow2 = 1;
      while (uPow2 < uAlign && uPow2 < 0x80000000u)
        uPow2 <<= 1;
      return uPow2;
    }

    std::uint32_t CapacityPerFrame() const
    {
      return m_uCapacity;
    }
    std::uint32_t TotalSize() const
    {
      return m_uCapacity * m_uFrameCount;
    }
    std::uint32_t FrameCount() const
    {
      return m_uFrameCount;
    }
    std::uint32_t CurrentFrame() const
    {
      return m_uFrame;
    }
    std::uint32_t Used() const
    {
      return m_uCursor;
    }
    std::uint32_t FrameBase() const
    {
      return m_uFrame * m_uCapacity;
    }

  private:
    static std::uint64_t AlignUp64(std::uint64_t uValue, std::uint64_t uAlign)
    {
      return (uValue + uAlign - 1) / uAlign * uAlign;
    }

    std::uint32_t m_uFrameCount = 0;
    std::uint32_t m_uCapacity = 0;
    std::uint32_t m_uCursor = 0;
    std::uint32_t m_uFrame = 0;
  };
} // namespace render
