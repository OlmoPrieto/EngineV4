#pragma once

#include "render/Rhi3D.h"

#include <cstdint>
#include <vector>

// Window/GPU independent slot allocator for global bindless resource tables (F0-04).
// Manages fixed-capacity integer indices [0 .. Capacity() - 1] with O(1) allocation and recycling.
namespace render
{
  class CBindlessSlotAllocator
  {
  public:
    bool Initialize(std::uint32_t uCapacity = kMaxBindlessTextures)
    {
      Reset();
      if (uCapacity == 0 || uCapacity == kInvalidBindlessIndex)
        return false;
      m_uCapacity = uCapacity;
      m_vctOccupied.assign(uCapacity, 0);
      m_vctFreeSlots.clear();
      return true;
    }

    void Reset()
    {
      m_uCapacity = 0;
      m_uNextFresh = 0;
      m_uUsed = 0;
      m_vctOccupied.clear();
      m_vctFreeSlots.clear();
    }

    // Allocates a free bindless index or returns kInvalidBindlessIndex when the table is full.
    std::uint32_t Allocate()
    {
      std::uint32_t uIndex = kInvalidBindlessIndex;
      if (!m_vctFreeSlots.empty())
      {
        uIndex = m_vctFreeSlots.back();
        m_vctFreeSlots.pop_back();
      }
      else if (m_uNextFresh < m_uCapacity)
      {
        uIndex = m_uNextFresh++;
      }
      else
      {
        return kInvalidBindlessIndex;
      }

      m_vctOccupied[uIndex] = 1;
      ++m_uUsed;
      return uIndex;
    }

    // Releases a previously allocated slot back to the free-list. Returns false on invalid or double free.
    bool Free(std::uint32_t uIndex)
    {
      if (uIndex >= m_uCapacity || m_vctOccupied[uIndex] == 0)
        return false;
      m_vctOccupied[uIndex] = 0;
      m_vctFreeSlots.push_back(uIndex);
      --m_uUsed;
      return true;
    }

    bool IsOccupied(std::uint32_t uIndex) const
    {
      return uIndex < m_uCapacity && m_vctOccupied[uIndex] != 0;
    }

    std::uint32_t Capacity() const
    {
      return m_uCapacity;
    }

    std::uint32_t Used() const
    {
      return m_uUsed;
    }

  private:
    std::uint32_t m_uCapacity = 0;
    std::uint32_t m_uNextFresh = 0;
    std::uint32_t m_uUsed = 0;
    std::vector<std::uint8_t> m_vctOccupied;
    std::vector<std::uint32_t> m_vctFreeSlots;
  };
} // namespace render
