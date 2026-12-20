#include <catch2/catch_test_macros.hpp>

#include "render/BindlessTable.h"
#include "render/RenderDevice.h"

#include <unordered_set>

using render::CBindlessSlotAllocator;
using render::kInvalidBindlessIndex;
using render::kMaxBindlessTextures;

TEST_CASE("Bindless slot allocator validates capacity and rejects invalid setup", "[render][bindless]")
{
  CBindlessSlotAllocator oAllocator;
  REQUIRE(oAllocator.Capacity() == 0);
  REQUIRE(oAllocator.Used() == 0);
  REQUIRE(oAllocator.Allocate() == kInvalidBindlessIndex);
  REQUIRE_FALSE(oAllocator.Free(0));

  REQUIRE_FALSE(oAllocator.Initialize(0));
  REQUIRE_FALSE(oAllocator.Initialize(kInvalidBindlessIndex));
  REQUIRE(oAllocator.Capacity() == 0);
}

TEST_CASE("Bindless slot allocator allocates sequentially, exhausts cleanly, and recycles slots", "[render][bindless]")
{
  CBindlessSlotAllocator oAllocator;
  REQUIRE(oAllocator.Initialize(4));
  REQUIRE(oAllocator.Capacity() == 4);
  REQUIRE(oAllocator.Used() == 0);

  const std::uint32_t u0 = oAllocator.Allocate();
  const std::uint32_t u1 = oAllocator.Allocate();
  const std::uint32_t u2 = oAllocator.Allocate();
  const std::uint32_t u3 = oAllocator.Allocate();
  REQUIRE(u0 == 0);
  REQUIRE(u1 == 1);
  REQUIRE(u2 == 2);
  REQUIRE(u3 == 3);
  REQUIRE(oAllocator.Used() == 4);
  REQUIRE(oAllocator.Allocate() == kInvalidBindlessIndex);

  REQUIRE(oAllocator.IsOccupied(u1));
  REQUIRE(oAllocator.Free(u1));
  REQUIRE_FALSE(oAllocator.IsOccupied(u1));
  REQUIRE_FALSE(oAllocator.Free(u1)); // double-free rejected
  REQUIRE_FALSE(oAllocator.Free(99)); // out-of-range rejected
  REQUIRE(oAllocator.Used() == 3);

  const std::uint32_t uRecycled = oAllocator.Allocate();
  REQUIRE(uRecycled == u1);
  REQUIRE(oAllocator.IsOccupied(uRecycled));
  REQUIRE(oAllocator.Used() == 4);
  REQUIRE(oAllocator.Allocate() == kInvalidBindlessIndex);
}

TEST_CASE("Headless device assigns unique bindless indices and recycles them on destroy", "[render][bindless][headless]")
{
  auto pDevice = render::CreateHeadlessDevice();
  REQUIRE_FALSE(pDevice->SupportsBindless());
  REQUIRE(pDevice->GetBindlessTextureCapacity() == 0);

  REQUIRE(pDevice->Initialize(render::WindowDesc{}));
  REQUIRE(pDevice->SupportsBindless());
  REQUIRE(pDevice->GetBindlessTextureCapacity() == kMaxBindlessTextures);

  render::ImageData oRed{2, 2, std::vector<std::uint8_t>(16, 255)};
  render::ImageData oBlue{4, 4, std::vector<std::uint8_t>(64, 128)};
  render::Texture oTexA = pDevice->CreateTexture(oRed);
  render::Texture oTexB = pDevice->CreateTexture(oBlue);
  render::RenderTexture oRt = pDevice->CreateRenderTexture(8, 8);

  REQUIRE(oTexA);
  REQUIRE(oTexB);
  REQUIRE(oRt);
  REQUIRE(oTexA.bindlessIndex != kInvalidBindlessIndex);
  REQUIRE(oTexB.bindlessIndex != kInvalidBindlessIndex);
  REQUIRE(oRt.texture.bindlessIndex != kInvalidBindlessIndex);
  REQUIRE(oTexA.bindlessIndex != oTexB.bindlessIndex);
  REQUIRE(oTexA.bindlessIndex != oRt.texture.bindlessIndex);
  REQUIRE(oTexB.bindlessIndex != oRt.texture.bindlessIndex);

  REQUIRE(pDevice->GetBindlessTextureIndex(oTexA) == oTexA.bindlessIndex);
  REQUIRE(pDevice->GetBindlessTextureIndex(oTexB) == oTexB.bindlessIndex);
  REQUIRE(pDevice->GetBindlessTextureIndex(oRt.texture) == oRt.texture.bindlessIndex);

  const std::uint32_t uFreedIndex = oTexA.bindlessIndex;
  pDevice->DestroyTexture(oTexA);
  REQUIRE(pDevice->GetBindlessTextureIndex(oTexA) == kInvalidBindlessIndex);

  render::Texture oTexC = pDevice->CreateTexture(oRed);
  REQUIRE(oTexC);
  REQUIRE(oTexC.bindlessIndex == uFreedIndex);
  REQUIRE(pDevice->GetBindlessTextureIndex(oTexC) == uFreedIndex);

  pDevice->DestroyRenderTexture(oRt);
  REQUIRE(pDevice->GetBindlessTextureIndex(oRt.texture) == kInvalidBindlessIndex);

  pDevice->DestroyTexture(oTexB);
  pDevice->DestroyTexture(oTexC);
  pDevice->Shutdown();
  REQUIRE_FALSE(pDevice->SupportsBindless());
  REQUIRE(pDevice->GetBindlessTextureIndex(oTexC) == kInvalidBindlessIndex);
}
