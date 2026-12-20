#pragma once

#include "render/Shader.h"
#include "render/Types.h"

#include <cstddef>
#include <cstdint>

// 3D RHI contracts (F0-03). Backend agnostic: no Vulkan/Metal types here.
// Conventions (see docs/ARCHITECTURE.md): Right-Handed, Y-Up, Reverse-Z, CCW front faces.
namespace render
{
  // ---- Depth (Reverse-Z) ----------------------------------------------------------------------
  enum class DepthFormat : std::uint8_t
  {
    None,
    D32Float // VK_FORMAT_D32_SFLOAT / MTLPixelFormatDepth32Float
  };

  enum class CompareOp : std::uint8_t
  {
    Never,
    Less,
    Equal,
    LessOrEqual,
    Greater,
    NotEqual,
    GreaterOrEqual, // Default for Reverse-Z
    Always
  };

  // Reverse-Z: near -> 1.0, far -> 0.0, so the depth buffer is cleared to 0.0 (far).
  inline constexpr float kReverseZClearDepth = 0.0f;

  struct DepthState
  {
    DepthFormat format = DepthFormat::D32Float;
    bool test = true;
    bool write = true;
    CompareOp compare = CompareOp::GreaterOrEqual;
  };

  // ---- Rasterizer -----------------------------------------------------------------------------
  enum class CullMode : std::uint8_t
  {
    None,
    Front,
    Back
  };

  // Front face is always counter-clockwise (CCW) as seen in NDC with +Y up. Vulkan backends flip
  // Y through a negative viewport height, so the winding does not change per API.
  struct RasterState
  {
    CullMode cull = CullMode::Back;
    bool wireframe = false;
    BlendMode blend = BlendMode::Opaque;
  };

  // ---- Buffers --------------------------------------------------------------------------------
  enum class BufferUsage : std::uint8_t
  {
    Vertex,
    Index,
    Storage
  };

  enum class IndexType : std::uint8_t
  {
    U16,
    U32
  };

  // Frames in flight; each ring buffer owns one region per frame so the CPU never overwrites data
  // still read by the GPU.
  inline constexpr std::uint32_t kMaxFramesInFlight = 2;

  // Conservative offset alignment valid on every backend (>= Vulkan minStorageBufferOffsetAlignment
  // limit of 256 and Metal's 256-byte buffer offset alignment on desktop). Sub-allocations from a
  // ring are aligned to max(requested alignment, kRingMinAlignment).
  inline constexpr std::uint32_t kRingMinAlignment = 256;

  // ---- Bindless textures (F0-04) --------------------------------------------------------------
  // Default global bindless texture table capacity. Backends may clamp to hardware limits.
  // Shader binding contract:
  //   Vulkan (GLSL): set = 1, binding = 0 -> uniform sampler2D uBindlessTextures[]
  //   Metal  (MSL) : buffer(9)            -> const device BindlessTextureEntry * (texture + sampler)
  inline constexpr std::uint32_t kMaxBindlessTextures = 4096;

  // Opaque handle to a GPU buffer or ring buffer. id == 0 is invalid. Owned by the backend until
  // DestroyBuffer or Shutdown.
  struct Buffer
  {
    std::uint64_t id = 0;
    std::uint32_t size = 0; // Total bytes (all frame regions for a ring buffer).
    BufferUsage usage = BufferUsage::Vertex;
    bool ring = false;
    explicit operator bool() const
    {
      return id != 0;
    }
  };

  struct BufferDesc
  {
    std::uint32_t size = 0;                // Bytes; for rings this is the capacity PER FRAME.
    BufferUsage usage = BufferUsage::Vertex;
    bool ring = false;                     // true: persistently mapped, kMaxFramesInFlight regions.
    const void *initialData = nullptr;     // Static (non-ring) buffers only; may be null.
  };

  // Sub-allocation from a ring buffer. pData is CPU write-only memory valid until the same frame
  // slot is recycled (kMaxFramesInFlight frames later). Invalid (buffer.id == 0, pData == nullptr)
  // when the current frame region is exhausted; rings never grow implicitly.
  struct RingAllocation
  {
    Buffer buffer{};
    std::uint32_t offset = 0; // Byte offset into the whole buffer (frame region base included).
    std::uint32_t size = 0;
    void *pData = nullptr;
    explicit operator bool() const
    {
      return pData != nullptr;
    }
  };

  // A buffer range to bind (storage buffers) or to draw from (vertex/index).
  struct BufferRange
  {
    Buffer buffer{};
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
  };

  // ---- Pipeline / draw ------------------------------------------------------------------------
  enum class VertexFormat : std::uint8_t
  {
    Float1,
    Float2,
    Float3, // 12 bytes, tightly packed (matches core::math::Vec3)
    Float4,
    UByte4Norm
  };

  inline constexpr std::uint32_t kMaxVertexAttributes = 8;

  struct VertexAttribute
  {
    std::uint32_t location = 0;
    VertexFormat format = VertexFormat::Float3;
    std::uint32_t offset = 0;
  };

  struct PipelineDesc3D
  {
    Shader shader{};
    std::uint32_t vertexStride = 0;
    std::uint32_t attributeCount = 0;
    VertexAttribute attributes[kMaxVertexAttributes]{};
    DepthState depth{};
    RasterState raster{};
  };

  // Opaque pipeline handle (id == 0 invalid).
  struct Pipeline3D
  {
    std::uint64_t id = 0;
    explicit operator bool() const
    {
      return id != 0;
    }
  };

  struct DrawIndexedDesc
  {
    BufferRange vertices{};
    BufferRange indices{};
    IndexType indexType = IndexType::U32;
    std::uint32_t indexCount = 0;
    std::uint32_t instanceCount = 1;
    std::int32_t baseVertex = 0;
  };

  // ---- Render Graph RHI primitives (F0-05) ----------------------------------------------------
  enum class EResourceState : std::uint8_t
  {
    Undefined,
    ColorAttachment,
    DepthAttachment,
    ShaderRead,
    TransferSrc,
    TransferDst,
    Present
  };

  enum class ELoadOp : std::uint8_t
  {
    Load,
    Clear,
    DontCare
  };

  enum class EStoreOp : std::uint8_t
  {
    Store,
    DontCare
  };

  enum class ETextureFormat : std::uint8_t
  {
    RGBA8Unorm,
    D32Float
  };

  // Describes a single resource state transition emitted by CRenderGraph before/after a pass.
  struct RGBarrierDesc
  {
    Texture m_oTexture{};       // Invalid (id == 0) when targeting the swapchain backbuffer or default depth.
    bool m_bIsDepth = false;
    bool m_bIsBackbuffer = false;
    EResourceState m_eBefore = EResourceState::Undefined;
    EResourceState m_eAfter = EResourceState::Undefined;
  };

  // Describes a graphics pass begun by CRenderGraph (translated to VkRenderPass / MTLRenderPassDescriptor).
  struct RGRenderPassDesc
  {
    bool m_bHasColor = true;
    bool m_bUseBackbuffer = true;
    RenderTexture m_oColorTarget{}; // Used when m_bHasColor && !m_bUseBackbuffer.
    ELoadOp m_eColorLoadOp = ELoadOp::Clear;
    EStoreOp m_eColorStoreOp = EStoreOp::Store;
    Color m_oClearColor{0, 0, 0, 255};

    bool m_bHasDepth = true;
    Texture m_oDepthTarget{}; // Invalid (id == 0) uses the backend-managed D32Float depth attachment.
    ELoadOp m_eDepthLoadOp = ELoadOp::Clear;
    EStoreOp m_eDepthStoreOp = EStoreOp::DontCare;
    float m_fClearDepth = kReverseZClearDepth;
  };
} // namespace render
