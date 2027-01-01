#pragma once

#include "render/Rhi3D.h"
#include "render/Shader.h"
#include "render/Texture.h"
#include "render/Types.h"

#include <memory>

namespace render
{
  // Backend contract: the core owns one implementation and forwards the public render API to it.
  class IRenderDevice
  {
  public:
    virtual ~IRenderDevice() = default;
    // Initialize acquires backend resources; Shutdown must safely release partial or complete initialization.
    virtual bool Initialize(const WindowDesc &oWindowDesc) = 0;
    virtual void WaitIdle()
    {
    }
    virtual void Shutdown() = 0;
    // BeginFrame returns false when no drawable frame is available; draw calls are valid only after true.
    virtual bool BeginFrame(Color oClear) = 0;
    virtual void EndFrame() = 0;
    virtual void DrawTriangle() = 0;
    virtual bool WindowShouldClose() const = 0;
    virtual void PollEvents() = 0;
    virtual void CloseWindow()
    {
    }
    virtual void SetTargetFPS(unsigned int)
    {
    }
    virtual float GetFrameTime() const
    {
      return 0.0f;
    }
    virtual float GetCpuFrameTimeMs() const
    {
      return 0.0f;
    }
    virtual float GetGpuFrameTimeMs() const
    {
      return 0.0f;
    }
    virtual double GetTime() const
    {
      return 0.0;
    }
    virtual int GetScreenWidth() const
    {
      return 0;
    }
    virtual int GetScreenHeight() const
    {
      return 0;
    }
    virtual SafeAreaInsets GetSafeAreaInsets() const
    {
      return {};
    }
    virtual Vec2 GetMousePosition() const
    {
      return {};
    }
    virtual bool IsKeyPressed(Key) const
    {
      return false;
    }
    virtual bool IsKeyDown(Key) const
    {
      return false;
    }
    virtual bool IsMouseButtonPressed(MouseButton) const
    {
      return false;
    }
    virtual bool IsMouseButtonDown(MouseButton) const
    {
      return false;
    }
    virtual bool IsMouseButtonReleased(MouseButton) const
    {
      return false;
    }
    virtual std::size_t GetTouchCount() const
    {
      return 0;
    }
    virtual TouchPoint GetTouch(std::size_t) const
    {
      return {};
    }
    virtual int GetCharPressed()
    {
      return 0;
    }
    virtual const char *GetClipboardText() const
    {
      return "";
    }
    virtual void SetClipboardText(const char *)
    {
    }
    // Drawing calls enqueue or record 2D content; implementations may batch compatible primitives.
    virtual void DrawRect(Rect oRect, Color oColor, float fRadius = 0.0f, float fBorder = 0.0f) = 0;
    virtual void DrawLine(Vec2 v2From, Vec2 v2To, float fThickness, Color oColor) = 0;
    virtual void DrawTriangleFilled(Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor) = 0;
    virtual void DrawTexture(Texture oTexture, Rect oSource, Rect oDestination, Color oTint) = 0;
    virtual void DrawTexturePro(Texture oTexture, Rect oSource, Rect oDestination, Vec2, float, Color oTint)
    {
      DrawTexture(oTexture, oSource, oDestination, oTint);
    }
    virtual void DrawText(const char *pText, Vec2 v2Position, float fSize, Color oColor) = 0;
    virtual void DrawText(const char *pText, Vec2 v2Position, float fSize, float, Color oColor)
    {
      DrawText(pText, v2Position, fSize, oColor);
    }
    virtual Vec2 MeasureText(const char *pText, float fSize) const = 0;
    virtual Vec2 MeasureText(const char *pText, float fSize, float fSpacing) const
    {
      Vec2 v2Measured = MeasureText(pText, fSize);
      std::size_t uCount = 0;
      if (pText)
        for (const unsigned char *pCharacter = reinterpret_cast<const unsigned char *>(pText); *pCharacter;
             ++pCharacter)
          if ((*pCharacter & 0xc0) != 0x80)
            ++uCount;
      if (uCount > 1)
        v2Measured.x += fSpacing * (float)(uCount - 1);
      return v2Measured;
    }
    // Returned resource handles are owned by the backend until their matching destroy call or Shutdown.
    virtual Texture CreateTexture(const ImageData &oImage) = 0;
    // Queries whether the active backend/GPU supports sampling textures in the given format
    // (e.g. BC7 on PC, ASTC on mobile / Apple Silicon).
    virtual bool SupportsTextureFormat(ETextureFormat eFormat) const
    {
      return eFormat == ETextureFormat::RGBA8Unorm || eFormat == ETextureFormat::RGBA8Srgb ||
             eFormat == ETextureFormat::D32Float;
    }
    // Uploads a 2D texture (uncompressed RGBA8 or block-compressed BC7/ASTC) with an explicit
    // mipmap chain, registering it in the global Bindless table when supported.
    virtual Texture CreateTextureWithMips(const TextureUploadDesc &oDesc)
    {
      const ETextureFormat eFormat = ResolveTextureUploadFormat(oDesc);
      if (eFormat != ETextureFormat::RGBA8Unorm && eFormat != ETextureFormat::RGBA8Srgb)
        return {};
      if (oDesc.width <= 0 || oDesc.height <= 0 || oDesc.mipCount == 0 || !oDesc.pMips || !oDesc.pMips[0].pRgba)
        return {};
      const TextureMipData &oBaseMip = oDesc.pMips[0];
      if (oBaseMip.width != oDesc.width || oBaseMip.height != oDesc.height)
        return {};
      const std::size_t uExpectedBytes =
          CalculateTextureMipByteSize(eFormat, static_cast<std::uint32_t>(oBaseMip.width),
                                      static_cast<std::uint32_t>(oBaseMip.height));
      if (uExpectedBytes == 0u || oBaseMip.uByteSize < uExpectedBytes)
        return {};
      ImageData oBase{};
      oBase.width = oBaseMip.width;
      oBase.height = oBaseMip.height;
      oBase.rgba.assign(oBaseMip.pRgba, oBaseMip.pRgba + uExpectedBytes);
      return CreateTexture(oBase);
    }
    virtual RenderTexture CreateRenderTexture(int, int)
    {
      return {};
    }
    virtual void DestroyRenderTexture(RenderTexture)
    {
    }
    virtual void BeginRenderTexture(RenderTexture)
    {
    }
    virtual void EndRenderTexture()
    {
    }
    virtual void Clear(Color)
    {
    }
    virtual void DestroyTexture(Texture oTexture) = 0;
    virtual void SetTextureFilter(Texture, Filter)
    {
    }
    virtual void PushScissor(Rect oRect) = 0;
    virtual void PopScissor() = 0;
    virtual void SetBlendMode(BlendMode eMode) = 0;
    // Loads a vertex + fragment shader pair. For depth-only 3D pipelines (PipelineDesc3D::hasColorAttachment == false),
    // sFragmentPath may either point to a fragment shader or be empty ("") for vertex-only depth rasterization.
    virtual Shader LoadShader(const std::string & /*sVertexPath*/, const std::string & /*sFragmentPath*/)
    {
      return {};
    }
    virtual void UseShader(Shader)
    {
    }
    virtual void SetUniform(Shader, const char *, float)
    {
    }
    virtual void SetUniform(Shader, const char *, const float *, std::uint32_t)
    {
    }
    virtual void DestroyShader(Shader)
    {
    }
    // ---- 3D (F0-03). All defaulted so raylib/headless backends keep compiling (no-op / invalid). ----
    // Buffers: BufferDesc::ring creates a persistently mapped ring with kMaxFramesInFlight regions.
    virtual Buffer CreateBuffer(const BufferDesc &)
    {
      return {};
    }
    virtual void DestroyBuffer(Buffer)
    {
    }
    // Sub-allocates from the current frame region (offset aligned to max(uAlignment, kRingMinAlignment)).
    // The region is reset automatically in BeginFrame once the GPU has finished that frame slot.
    virtual RingAllocation RingAllocate(Buffer, std::uint32_t /*uSize*/, std::uint32_t /*uAlignment*/ = 16)
    {
      return {};
    }
    // Pipelines bake DepthState + RasterState; CreatePipeline3D returns an invalid handle if unsupported.
    virtual Pipeline3D CreatePipeline3D(const PipelineDesc3D &)
    {
      return {};
    }
    virtual void DestroyPipeline3D(Pipeline3D)
    {
    }
    // Starts 3D rendering into the current target with a D32Float depth attachment cleared to
    // kReverseZClearDepth. Must be paired with EndScene3D inside BeginFrame/EndFrame.
    virtual bool BeginScene3D(Color)
    {
      return false;
    }
    virtual void EndScene3D()
    {
    }
    virtual void BindPipeline3D(Pipeline3D)
    {
    }
    // Storage buffer slot bound for the next draws (set index/binding chosen by the backend, slot is 0-based).
    virtual void BindStorageBuffer(std::uint32_t /*uSlot*/, const BufferRange &)
    {
    }
    // Binds a texture and its sampler to a 3D fragment slot for non-bindless fallback paths.
    virtual void BindTexture3D(std::uint32_t /*uSlot*/, Texture /*oTexture*/)
    {
    }
    // Small per-draw constants (<= 128 bytes): push constants (Vulkan) / setBytes (Metal).
    virtual void SetPushConstants(const void *, std::uint32_t /*uSize*/)
    {
    }
    virtual void Draw(const DrawDesc &)
    {
    }
    virtual void DrawIndexed(const DrawIndexedDesc &)
    {
    }
    // ---- Bindless textures (F0-04). Defaulted so unsupported backends return invalid/false. ----
    virtual bool SupportsBindless() const
    {
      return false;
    }
    virtual std::uint32_t GetBindlessTextureCapacity() const
    {
      return 0;
    }
    virtual std::uint32_t GetBindlessTextureIndex(Texture) const
    {
      return kInvalidBindlessIndex;
    }
    // ---- Render Graph execution hooks (F0-05 / F3-03a). Defaulted to no-op for unsupported backends. ----
    virtual void EmitRenderGraphBarriers(const RGBarrierDesc * /*pBarriers*/, std::uint32_t /*uCount*/)
    {
    }
    virtual bool BeginRenderGraphPass(const RGRenderPassDesc & /*oDesc*/)
    {
      return false;
    }
    virtual void EndRenderGraphPass()
    {
    }
    // Creates a standalone D32Float depth texture (F3-03a directional shadow map / F6-03a depth copy).
    // When oDesc.m_bSampleable == true:
    //   - Allocated with DEPTH_ATTACHMENT + SHADER_READ usage and clamp-to-edge sampler.
    //   - Initialized in oDesc.m_eSampledLayout (ShaderRead by default, or DepthReadOnly for scene depth)
    //     and registered in the global Bindless texture table when SupportsBindless() == true.
    //   - Destroyed via DestroyTexture(Texture), which retires GPU resources and the Bindless slot after
    //     kMaxFramesInFlight frames have completed.
    virtual Texture CreateDepthTexture(const SDepthTextureDesc & /*oDesc*/)
    {
      return {};
    }
    // Soft-Particles RHI capability & depth-copy contract (F6-03a):
    // - SupportsSimultaneousDepthReadAndTest():
    //     * Vulkan returns true: transparent passes bind the opaque depth buffer directly in
    //       EResourceState::DepthReadOnly (VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL) to run
    //       read-only hardware depth testing (DepthWrite OFF) while simultaneously sampling depth in
    //       the fragment shader with zero texture copies.
    //     * Metal returns false: reading the active MTLRenderPassDescriptor.depthAttachment inside a
    //       fragment shader causes a read/write hazard, so CRenderGraph executes CopyDepthTexture()
    //       before the transparent pass and samples the copied texture instead.
    virtual bool SupportsSimultaneousDepthReadAndTest() const noexcept
    {
      return false;
    }
    // Returns a sampleable Texture view (including Bindless index when supported) for the current frame's
    // backend-managed swapchain D32Float depth buffer, or an invalid Texture{} if unsupported.
    virtual Texture GetDefaultDepthTexture() const
    {
      return {};
    }
    // Copies a D32Float depth texture (or the current frame's default swapchain depth buffer when
    // oSrcDepth.id == 0) into a standalone sampleable D32Float destination texture (oDstDepth).
    // Must be called outside BeginRenderGraphPass / EndRenderGraphPass (e.g. inside a non-graphics
    // CRenderGraph::AddDepthCopyPass transfer pass). Increments SRhiBarrierStats::m_uDepthCopyCount.
    virtual bool CopyDepthTexture(Texture /*oSrcDepth*/, Texture /*oDstDepth*/)
    {
      return false;
    }
    // Telemetry counters tracking validated RenderGraph barriers (including DEPTH_ATTACHMENT -> SHADER_READ,
    // -> DEPTH_READ_ONLY, and CopyDepthTexture) and depth-only passes executed on the backend.
    virtual SRhiBarrierStats GetRhiBarrierStats() const noexcept
    {
      return {};
    }
    virtual void ResetRhiBarrierStats() noexcept
    {
    }
    // ---- Offscreen render targets (F2-02). Defaulted: invalid / no-op / kInvalidUiTextureId. ----
    // Creates Color+Depth textures of the requested size (>= 1x1). Returns an invalid target on failure.
    virtual SRenderTarget CreateRenderTarget(const SRenderTargetDesc & /*oDesc*/)
    {
      return {};
    }
    // Deferred destruction: the backend retires the target's textures (and Bindless/UI slots) only after
    // kMaxFramesInFlight frames have completed, so it is safe to call while prior frames are in flight.
    // Idempotent on invalid targets. Must not be called between Begin/EndRenderGraphPass.
    virtual void DestroyRenderTarget(const SRenderTarget & /*oTarget*/)
    {
    }
    // Resolves a texture to an opaque token usable by the UI layer (ImGui::Image). The token stays valid
    // until the owning texture is retired; it must be re-queried after a target is recreated.
    virtual UiTextureId GetUiTextureId(Texture /*oTexture*/)
    {
      return kInvalidUiTextureId;
    }
    // ---- Dear ImGui backend hooks (F2-01). Defaulted to no-op/false for unsupported backends. ----
    virtual bool InitializeImGuiBackend()
    {
      return false;
    }
    virtual void ShutdownImGuiBackend()
    {
    }
    virtual void BeginImGuiBackendFrame()
    {
    }
    virtual void RenderImGuiDrawData(void * /*pDrawData*/)
    {
    }
    virtual void *NativeWindow() const = 0;
  };

  std::unique_ptr<IRenderDevice> CreateVulkanDevice();
  std::unique_ptr<IRenderDevice> CreateRaylibDevice();
  std::unique_ptr<IRenderDevice> CreateMetalDevice();
  std::unique_ptr<IRenderDevice> CreateHeadlessDevice();
  IRenderDevice &Device();
  void SetDevice(std::unique_ptr<IRenderDevice> spDevice);
} // namespace render
