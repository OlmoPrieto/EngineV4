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
    // Optional hardware rasterizer depth bias (disabled when both constant and slope are 0.0f).
    // Note: in Reverse-Z (near = 1.0, far = 0.0, GreaterOrEqual), pushing caster depth away from
    // the light source uses negative bias values.
    float depthBiasConstant = 0.0f;
    float depthBiasSlope = 0.0f;
    float depthBiasClamp = 0.0f;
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

  // Maximum 0-based storage buffer slots bound via IRenderDevice::BindStorageBuffer.
  // Backend mapping:
  //   Vulkan (GLSL): set = 0, binding = 0 .. kMaxStorageBufferSlots - 1
  //   Metal  (MSL) : buffer(1 + slot) = buffer(1 .. 6)  (push constants = buffer(8), bindless = buffer(9))
  inline constexpr std::uint32_t kMaxStorageBufferSlots = 6u;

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
    UByte4Norm,
    UShort4 // 8 bytes, 4x uint16 unsigned integers (VK_FORMAT_R16G16B16A16_UINT / MTLVertexFormatUShort4) for JOINTS_0
  };

  inline constexpr std::uint32_t kMaxVertexAttributes = 8;

  struct VertexAttribute
  {
    std::uint32_t location = 0;
    VertexFormat format = VertexFormat::Float3;
    std::uint32_t offset = 0;
  };

  enum class PrimitiveTopology : std::uint8_t
  {
    TriangleList,
    LineList
  };

  struct PipelineDesc3D
  {
    Shader shader{};
    // Vertex input layout. Setting vertexStride == 0 && attributeCount == 0 creates a Vertex-Pulling
    // 3D pipeline with no bound vertex buffer attributes (shader fetches geometry from SSBOs via
    // gl_VertexIndex in GLSL / [[vertex_id]] in MSL, e.g. F6-03a particle sprites).
    std::uint32_t vertexStride = 0;
    std::uint32_t attributeCount = 0;
    VertexAttribute attributes[kMaxVertexAttributes]{};
    DepthState depth{};
    RasterState raster{};
    PrimitiveTopology topology = PrimitiveTopology::TriangleList;
    // true: color + depth render pass (default); false: depth-only render pass (e.g. directional shadow map F3-03a).
    bool hasColorAttachment = true;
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

  struct DrawDesc
  {
    // Vertex buffer range to bind at slot 0. May be empty (vertices.buffer.id == 0) for Vertex-Pulling
    // pipelines created with vertexStride == 0 && attributeCount == 0 when vertexCount > 0 && instanceCount > 0.
    BufferRange vertices{};
    std::uint32_t vertexCount = 0;
    std::uint32_t instanceCount = 1;
    std::uint32_t firstVertex = 0;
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

  // ---- Render Graph RHI primitives (F0-05 / F6-03a) -------------------------------------------
  enum class EResourceState : std::uint8_t
  {
    Undefined,
    ColorAttachment,
    DepthAttachment,
    // Simultaneous read-only hardware depth testing (DepthState::write == false) AND fragment-shader
    // sampling in the same pass on backends supporting SupportsSimultaneousDepthReadAndTest()
    // (Vulkan: VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, F6-03a Soft Particles).
    DepthReadOnly,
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
    // true when the pass binds the depth attachment in EResourceState::DepthReadOnly (DepthWrite OFF,
    // allowing simultaneous hardware depth test + fragment shader sampling on Vulkan without copying).
    bool m_bDepthReadOnly = false;
    Texture m_oDepthTarget{}; // Invalid (id == 0) uses the backend-managed D32Float depth attachment.
    ELoadOp m_eDepthLoadOp = ELoadOp::Clear;
    EStoreOp m_eDepthStoreOp = EStoreOp::DontCare;
    float m_fClearDepth = kReverseZClearDepth;
  };
  // ---- Offscreen render target (F2-02): Color RGBA8 + Depth D32Float, both sampleable. ----
  // Opaque token that UI layers (ImGui) consume as ImTextureID. Never exposes Vulkan/Metal types.
  using UiTextureId = std::uint64_t;
  inline constexpr UiTextureId kInvalidUiTextureId = 0u;

  struct SRenderTargetDesc
  {
    int m_iWidth = 0;  // Clamped to >= 1 by the backend.
    int m_iHeight = 0;
    const char *m_pName = nullptr;
  };

  // Owning handle bundle. Valid iff m_uId != 0. Copyable POD; lifetime is explicit via
  // IRenderDevice::DestroyRenderTarget (deferred kMaxFramesInFlight frames by the backend).
  struct SRenderTarget
  {
    std::uint64_t m_uId = 0;
    int m_iWidth = 0;
    int m_iHeight = 0;
    RenderTexture m_oColor{}; // RGBA8Unorm, ColorAttachment <-> ShaderRead.
    Texture m_oDepth{};       // D32Float Reverse-Z, DepthAttachment (optionally ShaderRead).

    explicit operator bool() const noexcept
    {
      return m_uId != 0 && (bool)m_oColor && (bool)m_oDepth;
    }
  };

  // ---- Sampleable depth texture & RenderGraph depth-barrier telemetry (F3-03a / F6-03a) -------
  // Descriptor for a standalone depth texture (e.g. D32Float Reverse-Z directional shadow map or
  // Soft-Particle depth copy / scene depth target).
  // Lifetime is owned by the backend and retired via IRenderDevice::DestroyTexture (deferred
  // kMaxFramesInFlight frames so in-flight command buffers and Bindless descriptors remain safe).
  struct SDepthTextureDesc
  {
    int m_iWidth = 0;                   // Clamped to >= 1 by the backend (e.g. 2048).
    int m_iHeight = 0;                  // Clamped to >= 1 by the backend (e.g. 2048).
    DepthFormat m_eFormat = DepthFormat::D32Float;
    Filter m_eFilter = Filter::Nearest; // Nearest guarantees Vulkan D32_SFLOAT portability & exact texel fetch.
    bool m_bSampleable = true;          // true: DEPTH_ATTACHMENT + SAMPLED + global Bindless table registration.
    // Expected Vulkan descriptor layout when sampled via the global Bindless table:
    //   - EResourceState::ShaderRead (default): VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL (F3-03a shadow maps,
    //     Metal/copy depth targets).
    //   - EResourceState::DepthReadOnly: VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL (F6-03a scene depth
    //     sampled simultaneously while bound as a read-only depth attachment in Vulkan, avoiding descriptor
    //     layout mismatch VUID-VkDescriptorImageInfo-imageLayout-00344 without per-frame descriptor rewrites).
    EResourceState m_eSampledLayout = EResourceState::ShaderRead;
    const char *m_pName = nullptr;
  };

  // Backend-agnostic telemetry counters verifying RenderGraph barrier, depth-only, read-only depth,
  // and depth-copy pass execution across Vulkan, Metal, and Headless backends without leaking native types.
  struct SRhiBarrierStats
  {
    std::uint32_t m_uTotalBarriersEmitted = 0u;
    std::uint32_t m_uDepthAttachmentToShaderReadCount = 0u;
    std::uint32_t m_uToDepthAttachmentCount = 0u;
    std::uint32_t m_uDepthOnlyPassesBegun = 0u;
    std::uint32_t m_uToDepthReadOnlyCount = 0u;
    std::uint32_t m_uDepthCopyCount = 0u;
  };

  // Validates whether oDesc represents a well-formed DEPTH_ATTACHMENT -> SHADER_READ transition
  // on a concrete depth texture (the post-shadow-pass synchronization contract for F3-03a).
  [[nodiscard]] constexpr bool IsDepthAttachmentToShaderReadBarrier(const RGBarrierDesc &oDesc) noexcept
  {
    return oDesc.m_bIsDepth && !oDesc.m_bIsBackbuffer && oDesc.m_oTexture.id != 0u &&
           oDesc.m_eBefore == EResourceState::DepthAttachment && oDesc.m_eAfter == EResourceState::ShaderRead;
  }

  // Validates whether oDesc transitions a depth resource (explicit texture or default backbuffer depth)
  // into EResourceState::DepthReadOnly for simultaneous read-only depth test + fragment shader sampling (F6-03a).
  [[nodiscard]] constexpr bool IsToDepthReadOnlyBarrier(const RGBarrierDesc &oDesc) noexcept
  {
    return oDesc.m_bIsDepth && !oDesc.m_bIsBackbuffer &&
           (oDesc.m_eBefore == EResourceState::DepthAttachment || oDesc.m_eBefore == EResourceState::Undefined ||
            oDesc.m_eBefore == EResourceState::ShaderRead) &&
           oDesc.m_eAfter == EResourceState::DepthReadOnly;
  }

  // Validates whether oDesc transitions a concrete depth texture into DEPTH_ATTACHMENT for writing.
  [[nodiscard]] constexpr bool IsToDepthAttachmentBarrier(const RGBarrierDesc &oDesc) noexcept
  {
    return oDesc.m_bIsDepth && !oDesc.m_bIsBackbuffer && oDesc.m_oTexture.id != 0u &&
           (oDesc.m_eBefore == EResourceState::Undefined || oDesc.m_eBefore == EResourceState::ShaderRead ||
            oDesc.m_eBefore == EResourceState::DepthReadOnly || oDesc.m_eBefore == EResourceState::TransferSrc) &&
           oDesc.m_eAfter == EResourceState::DepthAttachment;
  }
} // namespace render
