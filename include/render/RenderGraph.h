#pragma once

#include "render/RenderDevice.h"
#include "render/Rhi3D.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace render
{
  inline constexpr std::uint32_t kInvalidRGResource = 0xFFFFFFFFu;
  inline constexpr std::uint32_t kInvalidRGPass = 0xFFFFFFFFu;

  struct RGResourceHandle
  {
    std::uint32_t m_uIndex = kInvalidRGResource;

    explicit operator bool() const noexcept
    {
      return m_uIndex != kInvalidRGResource;
    }

    bool operator==(const RGResourceHandle &oOther) const noexcept
    {
      return m_uIndex == oOther.m_uIndex;
    }

    bool operator!=(const RGResourceHandle &oOther) const noexcept
    {
      return m_uIndex != oOther.m_uIndex;
    }
  };

  struct RGPassHandle
  {
    std::uint32_t m_uIndex = kInvalidRGPass;

    explicit operator bool() const noexcept
    {
      return m_uIndex != kInvalidRGPass;
    }

    bool operator==(const RGPassHandle &oOther) const noexcept
    {
      return m_uIndex == oOther.m_uIndex;
    }

    bool operator!=(const RGPassHandle &oOther) const noexcept
    {
      return m_uIndex != oOther.m_uIndex;
    }
  };

  enum class ERGResourceKind : std::uint8_t
  {
    ColorTexture,
    DepthTexture,
    Backbuffer,
    Buffer
  };

  struct RGTextureDesc
  {
    const char *m_pName = nullptr;
    int m_iWidth = 0;
    int m_iHeight = 0;
    ETextureFormat m_eFormat = ETextureFormat::RGBA8Unorm;
  };

  struct RGResourceUsage
  {
    RGResourceHandle m_hResource{};
    EResourceState m_eState = EResourceState::Undefined;
  };

  struct RGCompiledBarrier
  {
    RGResourceHandle m_hResource{};
    EResourceState m_eBefore = EResourceState::Undefined;
    EResourceState m_eAfter = EResourceState::Undefined;
  };

  // Per-pass CPU execution timing captured during CRenderGraph::Execute() (F5-03c).
  // Copies the pass name into a fixed buffer so timings remain valid across CRenderGraph::Reset().
  struct SRGPassTiming
  {
    static constexpr std::uint32_t kMaxPassNameLength = 64u;

    char m_acPassName[kMaxPassNameLength]{};
    std::uint32_t m_uPassIndex = kInvalidRGPass;
    float m_fCpuTimeMs = 0.0f;
  };

  class CRenderGraph;

  // Read-only resource resolver passed to each pass's execute callback.
  class CRGPassContext
  {
  public:
    explicit CRGPassContext(const CRenderGraph &oGraph) noexcept;

    Texture GetTexture(RGResourceHandle hResource) const noexcept;
    RenderTexture GetRenderTexture(RGResourceHandle hResource) const noexcept;
    Buffer GetBuffer(RGResourceHandle hResource) const noexcept;

  private:
    const CRenderGraph &m_oGraph;
  };

  // Fluent builder used during pass setup to declare reads, writes, and render pass attachments.
  class CRGPassBuilder
  {
  public:
    CRGPassBuilder(CRenderGraph &oGraph, std::uint32_t uPassIndex) noexcept;

    CRGPassBuilder &Read(RGResourceHandle hResource, EResourceState eState = EResourceState::ShaderRead);
    CRGPassBuilder &Write(RGResourceHandle hResource, EResourceState eState = EResourceState::ColorAttachment);

    // Declares a color attachment write and configures the graphics pass color target.
    CRGPassBuilder &WriteColor(RGResourceHandle hResource, ELoadOp eLoadOp = ELoadOp::Clear,
                               Color oClearColor = {0, 0, 0, 255}, EStoreOp eStoreOp = EStoreOp::Store);

    // Declares a depth attachment write and configures the graphics pass depth target.
    // Pass eStoreOp = EStoreOp::Store when downstream passes read the depth buffer (e.g. F3-03a shadow map
    // or F6-03a Soft Particles).
    CRGPassBuilder &WriteDepth(RGResourceHandle hResource, ELoadOp eLoadOp = ELoadOp::Clear,
                               float fClearDepth = kReverseZClearDepth, EStoreOp eStoreOp = EStoreOp::DontCare);

    // Declares a read-only depth attachment (EResourceState::DepthReadOnly, RGRenderPassDesc::m_bDepthReadOnly = true).
    // Enables hardware depth testing (DepthState::write == false, CompareOp::GreaterOrEqual) while keeping the
    // depth buffer read-only — allowing simultaneous fragment-shader depth sampling on Vulkan
    // (VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL) or hazard-free read-only depth testing alongside a
    // sampled depth copy on Metal (F6-03a).
    CRGPassBuilder &ReadDepthAttachment(RGResourceHandle hResource, ELoadOp eLoadOp = ELoadOp::Load,
                                        EStoreOp eStoreOp = EStoreOp::Store);

  private:
    CRenderGraph &m_oGraph;
    std::uint32_t m_uPassIndex = kInvalidRGPass;
  };

  // Lightweight, frame-resettable Render Graph (F0-05).
  // Declares transient/external resources and pass read/write dependencies, compiles them via
  // deterministic topological sort (detecting cycles), computes automatic resource state barriers,
  // and executes graphics passes through IRenderDevice (Vulkan barriers / Metal pass descriptors).
  class CRenderGraph
  {
  public:
    using SetupCallback = std::function<void(CRGPassBuilder &)>;
    using ExecuteCallback = std::function<void(IRenderDevice &, const CRGPassContext &)>;

    CRenderGraph() = default;
    ~CRenderGraph() = default;

    CRenderGraph(const CRenderGraph &) = delete;
    CRenderGraph &operator=(const CRenderGraph &) = delete;
    CRenderGraph(CRenderGraph &&) noexcept = default;
    CRenderGraph &operator=(CRenderGraph &&) noexcept = default;

    // Resets passes and resource declarations for a new frame while retaining vector capacity
    // and cached transient render targets.
    void Reset() noexcept;

    // Destroys all cached transient GPU resources owned by the graph.
    void ReleaseTransientResources(IRenderDevice &oDevice);

    // ---- External resource imports ----
    RGResourceHandle ImportBackbuffer(const char *pName = "Backbuffer",
                                      EResourceState eInitialState = EResourceState::Present,
                                      EResourceState eFinalState = EResourceState::Present);

    RGResourceHandle ImportTexture(const char *pName, RenderTexture oTarget,
                                   EResourceState eInitialState = EResourceState::ShaderRead,
                                   EResourceState eFinalState = EResourceState::Undefined);

    // Passing a default-constructed Texture{} represents the backend-managed D32Float depth buffer.
    // For sampleable external depth targets (e.g. F3-03a shadow map created via CreateDepthTexture),
    // pass eInitialState = EResourceState::ShaderRead and eFinalState = EResourceState::ShaderRead so
    // Compile() emits ShaderRead -> DepthAttachment before the writer and DepthAttachment -> ShaderRead
    // before the first reader (or at frame end if unread).
    RGResourceHandle ImportDepthTexture(const char *pName, Texture oDepthTexture = {},
                                        EResourceState eInitialState = EResourceState::Undefined,
                                        EResourceState eFinalState = EResourceState::Undefined);

    // F2-02: imports an offscreen SRenderTarget as two external resources (color + depth).
    // Color: initial/final ShaderRead (so ImGui can sample it after the pass); depth: Undefined.
    struct SImportedRenderTarget
    {
      RGResourceHandle m_hColor{};
      RGResourceHandle m_hDepth{};
    };
    SImportedRenderTarget ImportRenderTarget(const char *pName, const SRenderTarget &oTarget);
    RGResourceHandle ImportBuffer(const char *pName, Buffer oBuffer);

    // ---- Transient resource declarations ----
    RGResourceHandle CreateTransientTexture(const RGTextureDesc &oDesc);

    // ---- Pass declaration ----
    RGPassHandle AddPass(const char *pName, const SetupCallback &fnSetup, ExecuteCallback fnExecute);

    // Registers an explicit non-graphics depth-copy transfer pass (Read TransferSrc -> Write TransferDst)
    // invoking IRenderDevice::CopyDepthTexture(src, dst) outside any active render pass encoder.
    // Used on backends where SupportsSimultaneousDepthReadAndTest() is false (e.g. Metal Soft Particles, F6-03a).
    RGPassHandle AddDepthCopyPass(RGResourceHandle hSrcDepth, RGResourceHandle hDstDepth,
                                  const char *pPassName = "DepthCopyPass");

    // ---- Compilation & execution ----
    // Builds dependency DAG, runs deterministic Kahn topological sort, computes lifetimes and
    // automatic state-transition barriers. Returns false if a dependency cycle is detected.
    bool Compile();

    // Allocates any needed transient targets, emits barriers, and executes passes in compiled order.
    bool Execute(IRenderDevice &oDevice);

    // ---- Introspection ----
    bool IsCompiled() const noexcept
    {
      return m_bCompiled;
    }

    std::uint32_t GetResourceCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctResources.size());
    }

    std::uint32_t GetPassCount() const noexcept
    {
      return static_cast<std::uint32_t>(m_vctPasses.size());
    }

    const std::vector<std::uint32_t> &GetExecutionOrder() const noexcept
    {
      return m_vctExecutionOrder;
    }

    const char *GetPassName(std::uint32_t uPassIndex) const noexcept;
    const std::vector<RGCompiledBarrier> &GetPassBarriers(std::uint32_t uPassIndex) const noexcept;
    const std::vector<RGCompiledBarrier> &GetFinalBarriers() const noexcept
    {
      return m_vctFinalBarriers;
    }

    RGRenderPassDesc GetPassRenderDesc(std::uint32_t uPassIndex) const noexcept;

    bool GetResourceLifetime(RGResourceHandle hResource, std::uint32_t &uOutFirstOrder,
                             std::uint32_t &uOutLastOrder) const noexcept;

    // Last executed frame's per-pass CPU timings (persists across Reset() until next Execute()).
    const std::vector<SRGPassTiming> &GetLastPassTimings() const noexcept
    {
      return m_vctLastPassTimings;
    }

    float GetLastTotalExecuteMs() const noexcept
    {
      return m_fLastTotalExecuteMs;
    }

  private:
    friend class CRGPassBuilder;
    friend class CRGPassContext;

    struct SResourceNode
    {
      const char *m_pName = nullptr;
      ERGResourceKind m_eKind = ERGResourceKind::ColorTexture;
      bool m_bExternal = false;
      int m_iWidth = 0;
      int m_iHeight = 0;
      ETextureFormat m_eFormat = ETextureFormat::RGBA8Unorm;
      EResourceState m_eInitialState = EResourceState::Undefined;
      EResourceState m_eFinalState = EResourceState::Undefined;
      RenderTexture m_oRenderTexture{};
      Texture m_oTexture{};
      Buffer m_oBuffer{};
      std::uint32_t m_uFirstOrder = kInvalidRGPass;
      std::uint32_t m_uLastOrder = kInvalidRGPass;
    };

    struct SPassNode
    {
      const char *m_pName = nullptr;
      std::vector<RGResourceUsage> m_vctReads;
      std::vector<RGResourceUsage> m_vctWrites;
      std::vector<RGCompiledBarrier> m_vctBarriers;
      ExecuteCallback m_fnExecute;

      bool m_bHasColor = false;
      RGResourceHandle m_hColorTarget{};
      ELoadOp m_eColorLoadOp = ELoadOp::Clear;
      EStoreOp m_eColorStoreOp = EStoreOp::Store;
      Color m_oClearColor{0, 0, 0, 255};

      bool m_bHasDepth = false;
      bool m_bDepthReadOnly = false;
      RGResourceHandle m_hDepthTarget{};
      ELoadOp m_eDepthLoadOp = ELoadOp::Clear;
      EStoreOp m_eDepthStoreOp = EStoreOp::DontCare;
      float m_fClearDepth = kReverseZClearDepth;
    };

    struct STransientPoolEntry
    {
      int m_iWidth = 0;
      int m_iHeight = 0;
      ETextureFormat m_eFormat = ETextureFormat::RGBA8Unorm;
      RenderTexture m_oTarget{};
      Texture m_oDepthTexture{};
      bool m_bInUse = false;
    };

    void AddPassRead(std::uint32_t uPassIndex, RGResourceHandle hResource, EResourceState eState);
    void AddPassWrite(std::uint32_t uPassIndex, RGResourceHandle hResource, EResourceState eState);
    void SetPassColorAttachment(std::uint32_t uPassIndex, RGResourceHandle hResource, ELoadOp eLoadOp,
                                Color oClearColor, EStoreOp eStoreOp);
    void SetPassDepthAttachment(std::uint32_t uPassIndex, RGResourceHandle hResource, ELoadOp eLoadOp,
                                float fClearDepth, EStoreOp eStoreOp, bool bReadOnly = false);

    bool IsValidResource(RGResourceHandle hResource) const noexcept;
    RenderTexture AcquireTransientColorTarget(IRenderDevice &oDevice, int iWidth, int iHeight,
                                              ETextureFormat eFormat);
    Texture AcquireTransientDepthTarget(IRenderDevice &oDevice, int iWidth, int iHeight);
    void EmitBarriersForList(IRenderDevice &oDevice, const std::vector<RGCompiledBarrier> &vctBarriers);

    std::vector<SResourceNode> m_vctResources;
    std::vector<SPassNode> m_vctPasses;
    std::vector<std::uint32_t> m_vctExecutionOrder;
    std::vector<RGCompiledBarrier> m_vctFinalBarriers;
    std::vector<STransientPoolEntry> m_vctTransientPool;
    std::vector<RGBarrierDesc> m_vctScratchBarriers;
    std::vector<SRGPassTiming> m_vctLastPassTimings;
    float m_fLastTotalExecuteMs = 0.0f;
    bool m_bCompiled = false;
  };

  using RenderGraph = CRenderGraph;
} // namespace render
