#include <catch2/catch_test_macros.hpp>

#include "render/RingAllocator.h"

using render::CRingAllocator;
using render::kMaxFramesInFlight;
using render::kRingMinAlignment;

TEST_CASE("Ring allocator rejects invalid setup", "[render][ring]")
{
  CRingAllocator oRing;
  REQUIRE_FALSE(oRing.Initialize(0));
  REQUIRE_FALSE(oRing.Initialize(1024, 0));
  REQUIRE(oRing.Allocate(16) == CRingAllocator::kInvalidOffset);
  REQUIRE_FALSE(oRing.Initialize(0x80000000u, 2)); // overflows 32-bit total
}

TEST_CASE("Ring allocator rounds capacity and aligns to at least 256", "[render][ring]")
{
  CRingAllocator oRing;
  REQUIRE(oRing.Initialize(1000));
  REQUIRE(oRing.CapacityPerFrame() == 1024);
  REQUIRE(oRing.FrameCount() == kMaxFramesInFlight);
  REQUIRE(oRing.TotalSize() == 1024 * kMaxFramesInFlight);
  oRing.BeginFrame(0);
  REQUIRE(oRing.Allocate(10, 4) == 0);
  // Small request alignment is promoted to kRingMinAlignment.
  REQUIRE(oRing.Allocate(10, 4) == kRingMinAlignment);
  REQUIRE(oRing.Allocate(1, 1) == 2 * kRingMinAlignment);
}

TEST_CASE("Ring allocator honours larger alignments", "[render][ring]")
{
  CRingAllocator oRing;
  REQUIRE(oRing.Initialize(4096));
  oRing.BeginFrame(0);
  REQUIRE(oRing.Allocate(1, 16) == 0);
  REQUIRE(oRing.Allocate(1, 1024) == 1024);
  REQUIRE(oRing.Allocate(1, 300) == 1536); // 300 rounds up to 512
  REQUIRE(CRingAllocator::EffectiveAlignment(300) == 512);
  REQUIRE(CRingAllocator::EffectiveAlignment(0) == kRingMinAlignment);
}

TEST_CASE("Ring allocator exhausts without growing and resets per frame", "[render][ring]")
{
  CRingAllocator oRing;
  REQUIRE(oRing.Initialize(512));
  oRing.BeginFrame(0);
  REQUIRE(oRing.Allocate(512) == 0);
  REQUIRE(oRing.Allocate(1) == CRingAllocator::kInvalidOffset);
  REQUIRE(oRing.Allocate(0) == CRingAllocator::kInvalidOffset);
  oRing.BeginFrame(0);
  REQUIRE(oRing.Allocate(513) == CRingAllocator::kInvalidOffset);
  REQUIRE(oRing.Allocate(100) == 0);
}

TEST_CASE("Ring allocator frame regions are disjoint and offsets include the base", "[render][ring]")
{
  CRingAllocator oRing;
  REQUIRE(oRing.Initialize(1024));
  oRing.BeginFrame(0);
  const std::uint32_t uA = oRing.Allocate(1024);
  oRing.BeginFrame(1);
  const std::uint32_t uB = oRing.Allocate(1024);
  REQUIRE(uA == 0);
  REQUIRE(uB == 1024);
  REQUIRE(oRing.FrameBase() == 1024);
  oRing.BeginFrame(2); // wraps to frame 0
  REQUIRE(oRing.CurrentFrame() == 0);
  REQUIRE(oRing.Allocate(16) == 0);
}

#include "render/RenderDevice.h"

TEST_CASE("Headless device ring buffers follow the frame lifecycle", "[render][ring][headless]")
{
  auto pDevice = render::CreateHeadlessDevice();
  REQUIRE(pDevice->Initialize(render::WindowDesc{}));

  render::BufferDesc oDesc;
  oDesc.size = 1024;
  oDesc.usage = render::BufferUsage::Storage;
  oDesc.ring = true;
  render::Buffer oRing = pDevice->CreateBuffer(oDesc);
  REQUIRE(oRing);
  REQUIRE(oRing.ring);
  REQUIRE(oRing.size == 1024 * kMaxFramesInFlight);

  // Allocation outside a frame is refused: the slot may still be in use by the GPU.
  REQUIRE_FALSE(pDevice->RingAllocate(oRing, 16));

  REQUIRE(pDevice->BeginFrame(render::Color{}));
  render::RingAllocation oA = pDevice->RingAllocate(oRing, 100, 16);
  render::RingAllocation oB = pDevice->RingAllocate(oRing, 100, 16);
  REQUIRE(oA);
  REQUIRE(oB);
  REQUIRE(oB.offset - oA.offset == kRingMinAlignment);
  REQUIRE(oA.offset % kRingMinAlignment == 0);
  REQUIRE(oA.pData != oB.pData);
  REQUIRE_FALSE(pDevice->RingAllocate(oRing, 2048)); // exhausted, never grows
  pDevice->EndFrame();

  REQUIRE(pDevice->BeginFrame(render::Color{}));
  render::RingAllocation oC = pDevice->RingAllocate(oRing, 100, 16);
  REQUIRE(oC);
  REQUIRE(oC.offset >= 1024); // second frame region is disjoint from the first
  pDevice->EndFrame();

  REQUIRE(pDevice->BeginFrame(render::Color{}));
  REQUIRE(pDevice->RingAllocate(oRing, 100, 16).offset == oA.offset); // wrapped back, region reset
  pDevice->EndFrame();

  pDevice->DestroyBuffer(oRing);
  REQUIRE_FALSE(pDevice->RingAllocate(oRing, 16));
  pDevice->Shutdown();
}

TEST_CASE("Headless static buffers keep initial data and are not rings", "[render][ring][headless]")
{
  auto pDevice = render::CreateHeadlessDevice();
  REQUIRE(pDevice->Initialize(render::WindowDesc{}));
  const std::uint32_t auData[4] = {1, 2, 3, 4};
  render::BufferDesc oDesc;
  oDesc.size = sizeof(auData);
  oDesc.usage = render::BufferUsage::Vertex;
  oDesc.initialData = auData;
  render::Buffer oBuffer = pDevice->CreateBuffer(oDesc);
  REQUIRE(oBuffer);
  REQUIRE_FALSE(oBuffer.ring);
  REQUIRE(oBuffer.size == sizeof(auData));
  REQUIRE(pDevice->BeginFrame(render::Color{}));
  REQUIRE_FALSE(pDevice->RingAllocate(oBuffer, 16));
  REQUIRE_FALSE(pDevice->CreateBuffer(render::BufferDesc{}));
  pDevice->EndFrame();
  pDevice->Shutdown();
}
