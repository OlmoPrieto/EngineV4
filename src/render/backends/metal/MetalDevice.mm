#ifdef __APPLE__

#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#import <UIKit/UIKit.h>
#else
#import <Cocoa/Cocoa.h>
#endif
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <dispatch/dispatch.h>

#include "render/BindlessTable.h"
#include "render/RenderDevice.h"
#include "render/RingAllocator.h"
#include "render/Texture.h"
#include "render/Window.h"
#include "../../core/DefaultFont.h"

#ifndef ENGINEV4_ENABLE_IMGUI
#define ENGINEV4_ENABLE_IMGUI 1
#endif

#if ENGINEV4_ENABLE_IMGUI
#include "imgui.h"
#include "imgui_impl_metal.h"
#if !TARGET_OS_IPHONE
#include "imgui_impl_osx.h"
#endif
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#if __has_feature(objc_arc)
#define ENGINEV4_RETAIN(obj) (obj)
#define ENGINEV4_RELEASE(obj) ((void)(obj))
#define ENGINEV4_DISPATCH_RELEASE(obj) ((void)(obj))
#define ENGINEV4_BRIDGE_VOID(obj) ((__bridge void *)(obj))
#define ENGINEV4_BRIDGE_OBJ(type, ptr) ((__bridge type)(ptr))
#else
#define ENGINEV4_RETAIN(obj) [(obj) retain]
#define ENGINEV4_RELEASE(obj) [(obj) release]
#define ENGINEV4_DISPATCH_RELEASE(obj) dispatch_release(obj)
#define ENGINEV4_BRIDGE_VOID(obj) ((void *)(obj))
#define ENGINEV4_BRIDGE_OBJ(type, ptr) ((type)(ptr))
#endif

#if !TARGET_OS_IPHONE
@interface EngineV4MetalView : NSView
@property(nonatomic, readonly) CAMetalLayer *metalLayer;
- (void)updateDrawableSize;
@end

@implementation EngineV4MetalView

+ (Class)layerClass
{
  return [CAMetalLayer class];
}

- (BOOL)wantsUpdateLayer
{
  return YES;
}

- (CALayer *)makeBackingLayer
{
  return [CAMetalLayer layer];
}

- (BOOL)acceptsFirstResponder
{
  // Keep ImGui_ImplOSX's KeyEventResponder subview as firstResponder when present so
  // keyDown -> interpretKeyEvents -> insertText continues feeding UTF-8 text to ImGui.
  return self.subviews.count == 0;
}

- (void)keyDown:(NSEvent *)pEvent
{
  NSView *pSubview = self.subviews.firstObject;
  if (pSubview)
  {
    [pSubview keyDown:pEvent];
    return;
  }
  (void)pEvent;
}

- (BOOL)isOpaque
{
  return YES;
}

- (CAMetalLayer *)metalLayer
{
  return (CAMetalLayer *)self.layer;
}

- (void)updateDrawableSize
{
  CAMetalLayer *pLayer = self.metalLayer;
  if (!pLayer)
    return;
  CGFloat fScale = self.window ? self.window.backingScaleFactor : 1.0;
  if (fScale <= 0.0)
    fScale = 1.0;
  pLayer.contentsScale = fScale;
  const CGSize oBounds = self.bounds.size;
  pLayer.drawableSize = CGSizeMake(
      std::floor(oBounds.width * fScale + 0.5),
      std::floor(oBounds.height * fScale + 0.5));
}

- (void)setFrameSize:(NSSize)oNewSize
{
  [super setFrameSize:oNewSize];
  [self updateDrawableSize];
}

- (void)viewDidChangeBackingProperties
{
  [super viewDidChangeBackingProperties];
  [self updateDrawableSize];
}

@end

@interface EngineV4WindowDelegate : NSObject <NSWindowDelegate>
{
  bool *m_pbShouldClose;
  EngineV4MetalView *m_pMetalView;
}
- (instancetype)initWithCloseFlag:(bool *)pbShouldClose view:(EngineV4MetalView *)pMetalView;
@end

@implementation EngineV4WindowDelegate

- (instancetype)initWithCloseFlag:(bool *)pbShouldClose view:(EngineV4MetalView *)pMetalView
{
  self = [super init];
  if (self)
  {
    m_pbShouldClose = pbShouldClose;
    m_pMetalView = pMetalView;
  }
  return self;
}

- (BOOL)windowShouldClose:(NSWindow *)pSender
{
  (void)pSender;
  if (m_pbShouldClose)
    *m_pbShouldClose = true;
  return NO;
}

- (void)windowDidResize:(NSNotification *)pNotification
{
  (void)pNotification;
  [m_pMetalView updateDrawableSize];
}

- (void)windowDidChangeBackingProperties:(NSNotification *)pNotification
{
  (void)pNotification;
  [m_pMetalView updateDrawableSize];
}

- (void)windowDidChangeScreen:(NSNotification *)pNotification
{
  (void)pNotification;
  [m_pMetalView updateDrawableSize];
}

@end
#endif // !TARGET_OS_IPHONE

namespace render
{
  namespace
  {
    constexpr const char *kFallbackSpriteMetalSource = R"(
#include <metal_stdlib>
using namespace metal;

struct VertexIn
{
  float2 position [[attribute(0)]];
  float2 uv       [[attribute(1)]];
  float4 color    [[attribute(2)]];
};

struct VertexOut
{
  float4 position [[position]];
  float2 uv;
  float4 color;
};

struct RendererPush
{
  float2 resolution;
  float renderTargetFlip;
  float time;
  float4 userData[7];
};

vertex VertexOut SpriteVertexMain(VertexIn in [[stage_in]],
                                  constant RendererPush &pushData [[buffer(1)]])
{
  float2 pos = in.position;
  if (pushData.renderTargetFlip > 0.5f)
    pos.y = pushData.resolution.y - pos.y;
  float2 clip;
  clip.x = (pos.x / pushData.resolution.x) * 2.0f - 1.0f;
  clip.y = 1.0f - (pos.y / pushData.resolution.y) * 2.0f;
  VertexOut out;
  out.position = float4(clip, 0.0f, 1.0f);
  out.uv = in.uv;
  out.color = in.color;
  return out;
}

fragment float4 SpriteFragmentMain(VertexOut in [[stage_in]],
                                   texture2d<float> sourceTexture [[texture(0)]],
                                   sampler sourceSampler [[sampler(0)]],
                                   constant RendererPush &pushData [[buffer(1)]])
{
  (void)pushData;
  return sourceTexture.sample(sourceSampler, in.uv) * in.color;
}
)";

    constexpr const char *kFallbackTriangleMetalSource = R"(
#include <metal_stdlib>
using namespace metal;

struct TriangleOut
{
  float4 position [[position]];
  float3 color;
};

vertex TriangleOut TriangleVertexMain(uint uVertexId [[vertex_id]])
{
  constexpr float2 av2Positions[3] =
  {
    float2( 0.0f,  0.65f),
    float2( 0.65f, -0.55f),
    float2(-0.65f, -0.55f)
  };
  constexpr float3 av3Colors[3] =
  {
    float3(1.0f, 0.20f, 0.15f),
    float3(0.15f, 0.85f, 0.35f),
    float3(0.20f, 0.40f, 1.0f)
  };
  TriangleOut out;
  out.position = float4(av2Positions[uVertexId], 0.0f, 1.0f);
  out.color = av3Colors[uVertexId];
  return out;
}

fragment float4 TriangleFragmentMain(TriangleOut in [[stage_in]])
{
  return float4(in.color, 1.0f);
}
)";

    bool TryReadFileBytes(const std::string &sPath, std::vector<char> &vctOutBytes)
    {
      std::vector<std::uint8_t> vctBytes;
      if (!ReadAssetBytes(sPath, vctBytes) || vctBytes.empty())
        return false;
      vctOutBytes.resize(vctBytes.size());
      std::memcpy(vctOutBytes.data(), vctBytes.data(), vctBytes.size());
      return true;
    }

    struct Vertex
    {
      float x, y, u, v;
      float r, g, b, a;
    };

    struct TextureResource
    {
      id<MTLTexture> pTexture = nil;
      id<MTLSamplerState> pSampler = nil;
      int iWidth = 0;
      int iHeight = 0;
      bool bRenderTarget = false;
      uint32_t uBindlessIndex = kInvalidBindlessIndex;
    };

    struct ShaderResource
    {
      // Entry points (and their libraries) are kept so 2D batcher pipelines (UseShader) and 3D pipelines
      // (CreatePipeline3D) can both be built on demand from the same Shader handle.
      id<MTLLibrary> pVertexLib = nil;
      id<MTLLibrary> pFragmentLib = nil;
      id<MTLFunction> pVertexFn = nil;
      id<MTLFunction> pFragmentFn = nil;
      std::array<id<MTLRenderPipelineState>, 3> apPipelines{};
      std::array<id<MTLRenderPipelineState>, 3> apTargetPipelines{};
      std::array<float, 28> afUniforms{};
    };

    // 3D RHI (F0-03). Buffers use shared storage (persistently mapped for rings).
    struct BufferResource
    {
      id<MTLBuffer> pBuffer = nil;
      void *pMapped = nullptr;
      uint32_t uSize = 0;
      BufferUsage eUsage = BufferUsage::Vertex;
      bool bRing = false;
      CRingAllocator oAllocator{};
    };

    struct Pipeline3DResource
    {
      id<MTLRenderPipelineState> pPipeline = nil;
      id<MTLDepthStencilState> pDepthState = nil;
      MTLCullMode eCull = MTLCullModeBack;
      MTLPrimitiveType ePrimitiveType = MTLPrimitiveTypeTriangle;
      bool bWireframe = false;
      float fDepthBiasConstant = 0.0f;
      float fDepthBiasSlope = 0.0f;
      float fDepthBiasClamp = 0.0f;
    };

    struct PushData
    {
      float width, height, renderTargetFlip, time;
      float user[28];
    };
    static_assert(sizeof(PushData) <= 128, "PushData must match the shared 128-byte push-constant layout");

    struct DeferredDelete
    {
      uint64_t uScreenSerial = 0;
      uint64_t uRtSerial = 0;
      TextureResource oTexture{};
      ShaderResource oShader{};
    };

    class CMetalDevice final : public IRenderDevice
    {
    public:
      ~CMetalDevice() override
      {
        Shutdown();
      }

      bool Initialize(const WindowDesc &oDesc) override
      {
        @autoreleasepool
        {
          try
          {
            m_oWindowDesc = oDesc;
            m_bShouldClose = false;

#if TARGET_OS_IPHONE
            void *pHostView = GetIOSMetalView();
            if (!pHostView)
              throw std::runtime_error("iOS Metal host UIView was not registered before Metal initialization");
            m_pMetalView = ENGINEV4_RETAIN(ENGINEV4_BRIDGE_OBJ(UIView *, pHostView));
            if (![m_pMetalView.layer isKindOfClass:[CAMetalLayer class]])
              throw std::runtime_error("iOS Metal host UIView is not backed by CAMetalLayer");
            m_pMetalLayer = (CAMetalLayer *)m_pMetalView.layer;
#else
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

            NSWindowStyleMask uStyle = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                       NSWindowStyleMaskMiniaturizable;
            if (oDesc.resizable)
              uStyle |= NSWindowStyleMaskResizable;

            const NSRect oFrame = NSMakeRect(0.0, 0.0, (CGFloat)oDesc.width, (CGFloat)oDesc.height);
            m_pWindow = [[NSWindow alloc] initWithContentRect:oFrame
                                                    styleMask:uStyle
                                                      backing:NSBackingStoreBuffered
                                                        defer:NO];
            if (!m_pWindow)
              throw std::runtime_error("Failed to create NSWindow");

            [m_pWindow setReleasedWhenClosed:NO];
            NSString *pTitle = [NSString stringWithUTF8String:(oDesc.title ? oDesc.title : "EngineV4")];
            [m_pWindow setTitle:pTitle];
            [m_pWindow center];

            m_pMetalView = [[EngineV4MetalView alloc] initWithFrame:oFrame];
            if (!m_pMetalView)
              throw std::runtime_error("Failed to create EngineV4MetalView");
            [m_pMetalView setWantsLayer:YES];
            [m_pWindow setContentView:m_pMetalView];

            m_pWindowDelegate = [[EngineV4WindowDelegate alloc] initWithCloseFlag:&m_bShouldClose view:m_pMetalView];
            [m_pWindow setDelegate:m_pWindowDelegate];
            m_pMetalLayer = m_pMetalView.metalLayer;
#endif

            m_pDevice = MTLCreateSystemDefaultDevice();
            if (!m_pDevice)
              throw std::runtime_error("MTLCreateSystemDefaultDevice returned nil (Metal unavailable)");

            m_pCommandQueue = [m_pDevice newCommandQueue];
            if (!m_pCommandQueue)
              throw std::runtime_error("Failed to create MTLCommandQueue");

            if (!m_pMetalLayer)
              throw std::runtime_error("Failed to obtain CAMetalLayer from content view");

            m_pMetalLayer.device = m_pDevice;
            m_pMetalLayer.pixelFormat = kScreenPixelFormat;
            m_pMetalLayer.framebufferOnly = YES;
#if TARGET_OS_IPHONE
            UpdateIOSDrawableSize();
#else
            if ([m_pMetalLayer respondsToSelector:@selector(setDisplaySyncEnabled:)])
              m_pMetalLayer.displaySyncEnabled = oDesc.vsync ? YES : NO;

            [m_pWindow makeKeyAndOrderFront:nil];
            [NSApp activateIgnoringOtherApps:YES];
            [NSApp finishLaunching];
            [m_pMetalView updateDrawableSize];
#endif

            m_oStarted = std::chrono::steady_clock::now();
            m_oLastFrame = m_oStarted;

            CreateSync();
            CreateVertexBuffers();
            CreatePipelines();
            CreateBindlessResources();
            CreateWhiteTexture();
            CreateDefaultFontTexture();

            m_bReady = true;
            return true;
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] Initialization error: " << oError.what() << '\n';
            Shutdown();
            return false;
          }
        }
      }

      void Shutdown() override
      {
        @autoreleasepool
        {
          m_bReady = false;
          m_bRecording = false;
          m_bRenderTargetRecording = false;
          m_bTargetFlip = false;
          m_uActiveShader = 0;
          m_uActiveRenderTarget = 0;
          m_uBatchTexture = 0;
          m_uVertexCount = 0;
          m_uBufferOffset = 0;
          m_vctVertices.clear();
          m_vctScissors.clear();
          m_dqCharQueue.clear();

          if (m_pActiveEncoder)
          {
            [m_pActiveEncoder endEncoding];
            ENGINEV4_RELEASE(m_pActiveEncoder);
            m_pActiveEncoder = nil;
          }
          if (m_pActiveCommandBuffer)
          {
            ENGINEV4_RELEASE(m_pActiveCommandBuffer);
            m_pActiveCommandBuffer = nil;
          }
          if (m_pCurrentDrawable)
          {
            ENGINEV4_RELEASE(m_pCurrentDrawable);
            m_pCurrentDrawable = nil;
          }

          if (m_bFrameSemaphoreHeld && m_pFrameSemaphore)
          {
            dispatch_semaphore_signal(m_pFrameSemaphore);
            m_bFrameSemaphoreHeld = false;
          }
          if (m_bRtSemaphoreHeld && m_pRenderTargetSemaphore)
          {
            dispatch_semaphore_signal(m_pRenderTargetSemaphore);
            m_bRtSemaphoreHeld = false;
          }

          // 1. Drain GPU command queue and completion handlers before releasing ImGui or engine resources.
          WaitIdle();

          // 2. Shut down ImGui backend after GPU is idle.
          ShutdownImGuiBackend();

          // 3. Release RHI/scene resources.
          FlushAllDeferredDeletes();
          Destroy3DResources();

          for (auto &oPair : m_dctShaders)
            DestroyShaderResource(oPair.second);
          m_dctShaders.clear();

          for (auto &oPair : m_dctTextures)
            DestroyTextureResource(oPair.second);
          m_dctTextures.clear();
          m_oWhiteTexture = {};
          m_oFontTexture = {};

          for (uint32_t uIndex = 0; uIndex < kFrames; ++uIndex)
          {
            if (m_apVertexBuffers[uIndex])
            {
              ENGINEV4_RELEASE(m_apVertexBuffers[uIndex]);
              m_apVertexBuffers[uIndex] = nil;
            }
            m_apVertexMapped[uIndex] = nullptr;
          }
          if (m_pRenderTargetVertexBuffer)
          {
            ENGINEV4_RELEASE(m_pRenderTargetVertexBuffer);
            m_pRenderTargetVertexBuffer = nil;
          }
          m_pRenderTargetVertexMapped = nullptr;

          for (auto &pPipeline : m_apScreenPipelines)
          {
            if (pPipeline)
            {
              ENGINEV4_RELEASE(pPipeline);
              pPipeline = nil;
            }
          }
          for (auto &pPipeline : m_apTargetPipelines)
          {
            if (pPipeline)
            {
              ENGINEV4_RELEASE(pPipeline);
              pPipeline = nil;
            }
          }
          if (m_pTrianglePipeline)
          {
            ENGINEV4_RELEASE(m_pTrianglePipeline);
            m_pTrianglePipeline = nil;
          }

          // 4. Detach swapchain/surface layer before releasing RHI device and queue.
          if (m_pMetalLayer)
          {
            m_pMetalLayer.device = nil;
            m_pMetalLayer = nil;
          }

          // 5. Release RHI command queue, device, and synchronization semaphores.
          if (m_pCommandQueue)
          {
            ENGINEV4_RELEASE(m_pCommandQueue);
            m_pCommandQueue = nil;
          }
          if (m_pDevice)
          {
            ENGINEV4_RELEASE(m_pDevice);
            m_pDevice = nil;
          }

          if (m_pFrameSemaphore)
          {
            ENGINEV4_DISPATCH_RELEASE(m_pFrameSemaphore);
            m_pFrameSemaphore = nil;
          }
          if (m_pRenderTargetSemaphore)
          {
            ENGINEV4_DISPATCH_RELEASE(m_pRenderTargetSemaphore);
            m_pRenderTargetSemaphore = nil;
          }

          // 6. Close and release window/view last.
#if TARGET_OS_IPHONE
          if (m_pMetalView)
          {
            ENGINEV4_RELEASE(m_pMetalView);
            m_pMetalView = nil;
          }
#else
          if (m_pWindow)
          {
            [m_pWindow setDelegate:nil];
            [m_pWindow setContentView:nil];
            [m_pWindow close];
            ENGINEV4_RELEASE(m_pWindow);
            m_pWindow = nil;
          }
          if (m_pWindowDelegate)
          {
            ENGINEV4_RELEASE(m_pWindowDelegate);
            m_pWindowDelegate = nil;
          }
          if (m_pMetalView)
          {
            ENGINEV4_RELEASE(m_pMetalView);
            m_pMetalView = nil;
          }
#endif

          m_uScreenSubmitSerial = 0;
          m_uCompletedScreenSerial.store(0);
          m_uRtSubmitSerial = 0;
          m_uCompletedRtSerial.store(0);
          m_uTargetWidth = 0;
          m_uTargetHeight = 0;
          m_bShouldClose = false;
        }
      }

      bool BeginFrame(Color oClear) override
      {
        if (!m_bReady || m_bShouldClose)
          return false;
        if (m_bRecording)
        {
          std::cerr << "[Metal] BeginFrame called while a render pass is already active\n";
          assert(!m_bRecording);
          return false;
        }

        @autoreleasepool
        {
          bool bAcquiredSemaphore = false;
          try
          {
#if TARGET_OS_IPHONE
            UpdateIOSDrawableSize();
            const CGSize oDrawableSize = m_pMetalLayer.drawableSize;
            if (oDrawableSize.width < 1.0 || oDrawableSize.height < 1.0)
              return false;
#else
            [m_pMetalView updateDrawableSize];
            CGSize oDrawableSize = m_pMetalLayer.drawableSize;
            while (oDrawableSize.width < 1.0 || oDrawableSize.height < 1.0)
            {
              if (m_bShouldClose)
                return false;
              PollEvents();
              std::this_thread::sleep_for(std::chrono::milliseconds(16));
              [m_pMetalView updateDrawableSize];
              oDrawableSize = m_pMetalLayer.drawableSize;
            }
#endif

            dispatch_semaphore_wait(m_pFrameSemaphore, DISPATCH_TIME_FOREVER);
            bAcquiredSemaphore = true;
            m_bFrameSemaphoreHeld = true;
            CollectDeferredDeletes();
            BeginFrame3D();

            id<CAMetalDrawable> pDrawable = [m_pMetalLayer nextDrawable];
            if (!pDrawable)
            {
              m_bFrameSemaphoreHeld = false;
              dispatch_semaphore_signal(m_pFrameSemaphore);
              return false;
            }

            id<MTLCommandBuffer> pCommandBuffer = [m_pCommandQueue commandBuffer];
            if (!pCommandBuffer)
              throw std::runtime_error("MTLCommandQueue commandBuffer returned nil");

            MTLRenderPassDescriptor *pPassDesc = [MTLRenderPassDescriptor renderPassDescriptor];
            pPassDesc.colorAttachments[0].texture = pDrawable.texture;
            pPassDesc.colorAttachments[0].loadAction = MTLLoadActionClear;
            pPassDesc.colorAttachments[0].storeAction = MTLStoreActionStore;
            pPassDesc.colorAttachments[0].clearColor =
                MTLClearColorMake(oClear.r / 255.0, oClear.g / 255.0, oClear.b / 255.0, oClear.a / 255.0);

            id<MTLRenderCommandEncoder> pEncoder = [pCommandBuffer renderCommandEncoderWithDescriptor:pPassDesc];
            if (!pEncoder)
              throw std::runtime_error("Failed to create screen MTLRenderCommandEncoder");

            m_pCurrentDrawable = ENGINEV4_RETAIN(pDrawable);
            m_pActiveCommandBuffer = ENGINEV4_RETAIN(pCommandBuffer);
            m_pActiveEncoder = ENGINEV4_RETAIN(pEncoder);
            m_uTargetWidth = (uint32_t)pDrawable.texture.width;
            m_uTargetHeight = (uint32_t)pDrawable.texture.height;
            m_bTargetFlip = false;
            m_bRecording = true;
            m_bRenderTargetRecording = false;
            m_uBatchTexture = m_oWhiteTexture.id;
            m_uVertexCount = 0;
            m_uBufferOffset = 0;
            m_vctScissors.clear();
            m_oCpuFrameStart = std::chrono::steady_clock::now();
            return true;
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] BeginFrame error: " << oError.what() << '\n';
            if (bAcquiredSemaphore)
            {
              m_bFrameSemaphoreHeld = false;
              dispatch_semaphore_signal(m_pFrameSemaphore);
            }
            m_bRecording = false;
            m_vctVertices.clear();
            m_uVertexCount = 0;
            return false;
          }
        }
      }

      void EndFrame() override
      {
        if (!m_bRecording || m_bRenderTargetRecording)
          return;

        @autoreleasepool
        {
          bool bCommitted = false;
          try
          {
            if (m_bScene3DActive)
              EndScene3D();
            Flush();
            [m_pActiveEncoder endEncoding];
            [m_pActiveCommandBuffer presentDrawable:m_pCurrentDrawable];

            const uint64_t uSerial = ++m_uScreenSubmitSerial;
            dispatch_semaphore_t pSemaphore = m_pFrameSemaphore;
            std::atomic<uint64_t> *pCompleted = &m_uCompletedScreenSerial;
            std::atomic<float> *pGpuFrameTimeMs = &m_oGpuFrameTimeMs;
            [m_pActiveCommandBuffer addCompletedHandler:^(id<MTLCommandBuffer> pBuffer)
            {
              const CFTimeInterval dGpuStart = pBuffer.GPUStartTime;
              const CFTimeInterval dGpuEnd = pBuffer.GPUEndTime;
              if (dGpuEnd > dGpuStart && dGpuStart > 0.0)
              {
                pGpuFrameTimeMs->store(static_cast<float>((dGpuEnd - dGpuStart) * 1000.0), std::memory_order_relaxed);
              }
              UpdateAtomicMax(*pCompleted, uSerial);
              dispatch_semaphore_signal(pSemaphore);
            }];
            [m_pActiveCommandBuffer commit];
            bCommitted = true;
            m_bFrameSemaphoreHeld = false;
            m_fCpuFrameTimeMs =
                std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - m_oCpuFrameStart).count();

            m_uFrame = (m_uFrame + 1) % kFrames;
            ThrottleFrame();
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] EndFrame error: " << oError.what() << '\n';
            if (!bCommitted && m_bFrameSemaphoreHeld && m_pFrameSemaphore)
            {
              m_bFrameSemaphoreHeld = false;
              dispatch_semaphore_signal(m_pFrameSemaphore);
            }
          }

          if (m_pActiveEncoder)
          {
            ENGINEV4_RELEASE(m_pActiveEncoder);
            m_pActiveEncoder = nil;
          }
          if (m_pActiveCommandBuffer)
          {
            ENGINEV4_RELEASE(m_pActiveCommandBuffer);
            m_pActiveCommandBuffer = nil;
          }
          if (m_pCurrentDrawable)
          {
            ENGINEV4_RELEASE(m_pCurrentDrawable);
            m_pCurrentDrawable = nil;
          }
          m_bRecording = false;
        }
      }

      void DrawTriangle() override
      {
        if (!m_bRecording || m_bRenderTargetRecording || m_bScene3DActive || !m_pTrianglePipeline)
          return;
        Flush();
        SetViewportAndScissor();
        [m_pActiveEncoder setRenderPipelineState:m_pTrianglePipeline];
        [m_pActiveEncoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
      }

      bool WindowShouldClose() const override
      {
#if TARGET_OS_IPHONE
        return !m_pMetalView || m_bShouldClose;
#else
        return !m_pWindow || m_bShouldClose;
#endif
      }

      void PollEvents() override
      {
        @autoreleasepool
        {
          for (size_t uIndex = 0; uIndex < m_abKeyDown.size(); ++uIndex)
            m_abKeyPrevious[uIndex] = m_abKeyDown[uIndex];
          for (size_t uIndex = 0; uIndex < m_abMouseDown.size(); ++uIndex)
            m_abMousePrevious[uIndex] = m_abMouseDown[uIndex];

#if TARGET_OS_IPHONE
          // Clear previous frame touch edges, then drain queued UIKit touch events into the active table.
          BeginIOSTouchFrame();
          IOSTouchEvent oTouchEvent{};
          while (PopIOSTouchEvent(oTouchEvent))
            ApplyIOSTouchEvent(oTouchEvent);
#else
          for (;;)
          {
            NSEvent *pEvent = [NSApp nextEventMatchingMask:NSEventMaskAny
                                                 untilDate:[NSDate distantPast]
                                                    inMode:NSDefaultRunLoopMode
                                                   dequeue:YES];
            if (!pEvent)
              break;
            HandleCocoaEvent(pEvent);
            [NSApp sendEvent:pEvent];
          }
          [NSApp updateWindows];
          UpdateCursorPosition();
#endif
        }
      }

      void CloseWindow() override
      {
        m_bShouldClose = true;
      }

      void SetTargetFPS(unsigned int uFps) override
      {
        m_uTargetFps = uFps;
      }

      float GetFrameTime() const override
      {
        return m_fFrameTime;
      }

      float GetCpuFrameTimeMs() const override
      {
        return m_fCpuFrameTimeMs;
      }

      float GetGpuFrameTimeMs() const override
      {
        return m_oGpuFrameTimeMs.load(std::memory_order_relaxed);
      }

      double GetTime() const override
      {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - m_oStarted).count();
      }

      int GetScreenWidth() const override
      {
        if (m_pMetalView)
        {
          const int iWidth = (int)std::lround(m_pMetalView.bounds.size.width);
          if (iWidth > 0)
            return iWidth;
        }
        return m_oWindowDesc.width;
      }

      int GetScreenHeight() const override
      {
        if (m_pMetalView)
        {
          const int iHeight = (int)std::lround(m_pMetalView.bounds.size.height);
          if (iHeight > 0)
            return iHeight;
        }
        return m_oWindowDesc.height;
      }

      SafeAreaInsets GetSafeAreaInsets() const override
      {
#if TARGET_OS_IPHONE
        if (m_pMetalView)
        {
          const UIEdgeInsets oInsets = m_pMetalView.safeAreaInsets;
          return {(float)oInsets.left, (float)oInsets.top, (float)oInsets.right, (float)oInsets.bottom};
        }
#endif
        return {};
      }

      Vec2 GetMousePosition() const override
      {
        return m_v2MousePos;
      }

      bool IsKeyPressed(Key eKey) const override
      {
        const size_t uIndex = (size_t)eKey;
        return uIndex < m_abKeyDown.size() && m_abKeyDown[uIndex] && !m_abKeyPrevious[uIndex];
      }

      bool IsKeyDown(Key eKey) const override
      {
        const size_t uIndex = (size_t)eKey;
        return uIndex < m_abKeyDown.size() && m_abKeyDown[uIndex];
      }

      bool IsMouseButtonPressed(MouseButton eButton) const override
      {
        const size_t uIndex = (size_t)eButton;
        return uIndex < m_abMouseDown.size() && m_abMouseDown[uIndex] && !m_abMousePrevious[uIndex];
      }

      bool IsMouseButtonDown(MouseButton eButton) const override
      {
        const size_t uIndex = (size_t)eButton;
        return uIndex < m_abMouseDown.size() && m_abMouseDown[uIndex];
      }

      bool IsMouseButtonReleased(MouseButton eButton) const override
      {
        const size_t uIndex = (size_t)eButton;
        return uIndex < m_abMouseDown.size() && !m_abMouseDown[uIndex] && m_abMousePrevious[uIndex];
      }

      std::size_t GetTouchCount() const override
      {
#if TARGET_OS_IPHONE
        std::size_t uCount = 0;
        for (const TouchPoint &oTouch : m_aoIOSTouches)
          if (oTouch.active)
            ++uCount;
        return uCount;
#else
        return 0;
#endif
      }

      TouchPoint GetTouch(std::size_t uIndex) const override
      {
#if TARGET_OS_IPHONE
        std::size_t uCurrent = 0;
        for (const TouchPoint &oTouch : m_aoIOSTouches)
        {
          if (!oTouch.active)
            continue;
          if (uCurrent == uIndex)
            return oTouch;
          ++uCurrent;
        }
#else
        (void)uIndex;
#endif
        return {};
      }

      int GetCharPressed() override
      {
        if (m_dqCharQueue.empty())
          return 0;
        const int iCodepoint = m_dqCharQueue.front();
        m_dqCharQueue.pop_front();
        return iCodepoint;
      }

      const char *GetClipboardText() const override
      {
        @autoreleasepool
        {
#if TARGET_OS_IPHONE
          NSString *pString = [UIPasteboard generalPasteboard].string;
#else
          NSPasteboard *pPasteboard = [NSPasteboard generalPasteboard];
          NSString *pString = [pPasteboard stringForType:NSPasteboardTypeString];
#endif
          m_sClipboardCache = pString ? [pString UTF8String] : "";
          return m_sClipboardCache.c_str();
        }
      }

      void SetClipboardText(const char *pText) override
      {
        @autoreleasepool
        {
          NSString *pString = [NSString stringWithUTF8String:(pText ? pText : "")];
#if TARGET_OS_IPHONE
          [UIPasteboard generalPasteboard].string = pString;
#else
          NSPasteboard *pPasteboard = [NSPasteboard generalPasteboard];
          [pPasteboard clearContents];
          [pPasteboard setString:pString forType:NSPasteboardTypeString];
#endif
        }
      }

      void *NativeWindow() const override
      {
#if TARGET_OS_IPHONE
        return ENGINEV4_BRIDGE_VOID(m_pMetalView.window ? (id)m_pMetalView.window : (id)m_pMetalView);
#else
        return ENGINEV4_BRIDGE_VOID(m_pWindow);
#endif
      }

      void DrawRect(Rect oRect, Color oColor, float fRadius = 0.0f, float fBorder = 0.0f) override
      {
        if (oRect.width <= 0.0f || oRect.height <= 0.0f)
          return;
        if (fRadius <= 0.01f)
        {
          if (fBorder <= 0.0f)
          {
            AddQuad(m_oWhiteTexture.id, {oRect.x, oRect.y}, {oRect.x + oRect.width, oRect.y},
                    {oRect.x + oRect.width, oRect.y + oRect.height}, {oRect.x, oRect.y + oRect.height}, oColor);
            return;
          }
          DrawLine({oRect.x, oRect.y}, {oRect.x + oRect.width, oRect.y}, fBorder, oColor);
          DrawLine({oRect.x + oRect.width, oRect.y}, {oRect.x + oRect.width, oRect.y + oRect.height}, fBorder, oColor);
          DrawLine({oRect.x + oRect.width, oRect.y + oRect.height}, {oRect.x, oRect.y + oRect.height}, fBorder, oColor);
          DrawLine({oRect.x, oRect.y + oRect.height}, {oRect.x, oRect.y}, fBorder, oColor);
          return;
        }
        fRadius = std::clamp(fRadius, 0.0f, std::min(oRect.width, oRect.height) * 0.5f);
        const std::array<Vec2, 36> av2Outer = RoundedOutline(oRect, fRadius);
        if (fBorder <= 0.0f)
        {
          const Vec2 v2Center{oRect.x + oRect.width * 0.5f, oRect.y + oRect.height * 0.5f};
          for (size_t uIndex = 0; uIndex < av2Outer.size(); ++uIndex)
            AddTriangle(m_oWhiteTexture.id, v2Center, av2Outer[uIndex], av2Outer[(uIndex + 1) % av2Outer.size()],
                        oColor);
          return;
        }
        const Rect oInnerRect{oRect.x + fBorder, oRect.y + fBorder, oRect.width - 2.0f * fBorder,
                              oRect.height - 2.0f * fBorder};
        if (oInnerRect.width <= 0.0f || oInnerRect.height <= 0.0f)
        {
          const Vec2 v2Center{oRect.x + oRect.width * 0.5f, oRect.y + oRect.height * 0.5f};
          for (size_t uIndex = 0; uIndex < av2Outer.size(); ++uIndex)
            AddTriangle(m_oWhiteTexture.id, v2Center, av2Outer[uIndex], av2Outer[(uIndex + 1) % av2Outer.size()],
                        oColor);
          return;
        }
        const std::array<Vec2, 36> av2Inner = RoundedOutline(oInnerRect, std::max(0.0f, fRadius - fBorder));
        for (size_t uIndex = 0; uIndex < av2Outer.size(); ++uIndex)
        {
          const size_t uNext = (uIndex + 1) % av2Outer.size();
          AddTriangle(m_oWhiteTexture.id, av2Outer[uIndex], av2Outer[uNext], av2Inner[uNext], oColor);
          AddTriangle(m_oWhiteTexture.id, av2Outer[uIndex], av2Inner[uNext], av2Inner[uIndex], oColor);
        }
      }

      void DrawLine(Vec2 v2From, Vec2 v2To, float fThickness, Color oColor) override
      {
        const float fDx = v2To.x - v2From.x;
        const float fDy = v2To.y - v2From.y;
        const float fLength = std::sqrt(fDx * fDx + fDy * fDy);
        if (fLength <= 0.001f || fThickness <= 0.0f)
          return;
        const float fNx = -fDy * fThickness * 0.5f / fLength;
        const float fNy = fDx * fThickness * 0.5f / fLength;
        AddQuad(m_oWhiteTexture.id, {v2From.x + fNx, v2From.y + fNy}, {v2To.x + fNx, v2To.y + fNy},
                {v2To.x - fNx, v2To.y - fNy}, {v2From.x - fNx, v2From.y - fNy}, oColor);
      }

      void DrawTriangleFilled(Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor) override
      {
        AddTriangle(m_oWhiteTexture.id, v2A, v2B, v2C, oColor);
      }

      void DrawTexture(Texture oTexture, Rect oSource, Rect oDestination, Color oTint) override
      {
        DrawTexturePro(oTexture, oSource, oDestination, {}, 0.0f, oTint);
      }

      void DrawTexturePro(Texture oTexture, Rect oSource, Rect oDestination, Vec2 v2Origin, float fRotation,
                          Color oTint) override
      {
        auto it = m_dctTextures.find(oTexture.id);
        if (it == m_dctTextures.end() || oDestination.width == 0.0f || oDestination.height == 0.0f)
          return;
        const TextureResource &oImage = it->second;
        float fU0 = oSource.x / (float)oImage.iWidth;
        float fU1 = (oSource.x + std::abs(oSource.width)) / (float)oImage.iWidth;
        float fV0 = oSource.y / (float)oImage.iHeight;
        float fV1 = (oSource.y + std::abs(oSource.height)) / (float)oImage.iHeight;
        if (oSource.width < 0.0f)
          std::swap(fU0, fU1);
        if (oSource.height < 0.0f)
          std::swap(fV0, fV1);
        Vec2 av2Points[4] =
        {
          {-v2Origin.x, -v2Origin.y},
          {oDestination.width - v2Origin.x, -v2Origin.y},
          {oDestination.width - v2Origin.x, oDestination.height - v2Origin.y},
          {-v2Origin.x, oDestination.height - v2Origin.y}
        };
        const float fCos = std::cos(fRotation * 0.017453292519943295f);
        const float fSin = std::sin(fRotation * 0.017453292519943295f);
        for (Vec2 &v2Point : av2Points)
        {
          const float fX = v2Point.x * fCos - v2Point.y * fSin;
          const float fY = v2Point.x * fSin + v2Point.y * fCos;
          v2Point = {oDestination.x + v2Origin.x + fX, oDestination.y + v2Origin.y + fY};
        }
        AddQuad(oTexture.id, av2Points[0], av2Points[1], av2Points[2], av2Points[3], oTint, fU0, fV0, fU1, fV1);
      }

      void DrawText(const char *pText, Vec2 v2Position, float fSize, Color oColor) override
      {
        DrawText(pText, v2Position, fSize, fSize / 10.0f, oColor);
      }

      void DrawText(const char *pText, Vec2 v2Position, float fSize, float fSpacing, Color oColor) override
      {
        if (!pText || !*pText || fSize <= 0.0f || !m_oFontTexture)
          return;
        const float fScale = fSize / (float)kDefaultFontBaseSize;
        const float fInvAtlasW = 1.0f / (float)kDefaultFontAtlasWidth;
        const float fInvAtlasH = 1.0f / (float)kDefaultFontAtlasHeight;
        float fX = v2Position.x;
        float fY = v2Position.y;
        const unsigned char *pBytes = reinterpret_cast<const unsigned char *>(pText);
        while (*pBytes)
        {
          const std::uint32_t uCodepoint = DecodeUtf8Codepoint(pBytes);
          if (uCodepoint == '\n')
          {
            fX = v2Position.x;
            fY += fSize + kDefaultFontLineSpacing;
            continue;
          }
          const DefaultGlyphRect &oGlyph = GetDefaultGlyph(uCodepoint);
          const float fGlyphWidth = (float)oGlyph.width * fScale;
          if (uCodepoint != ' ' && uCodepoint != '\t')
          {
            const float fU0 = (float)oGlyph.x * fInvAtlasW;
            const float fV0 = (float)oGlyph.y * fInvAtlasH;
            const float fU1 = (float)(oGlyph.x + oGlyph.width) * fInvAtlasW;
            const float fV1 = (float)(oGlyph.y + kDefaultFontBaseSize) * fInvAtlasH;
            AddQuad(m_oFontTexture.id, {fX, fY}, {fX + fGlyphWidth, fY}, {fX + fGlyphWidth, fY + fSize},
                    {fX, fY + fSize}, oColor, fU0, fV0, fU1, fV1);
          }
          fX += fGlyphWidth + fSpacing;
        }
      }

      Vec2 MeasureText(const char *pText, float fSize) const override
      {
        return MeasureText(pText, fSize, fSize / 10.0f);
      }

      Vec2 MeasureText(const char *pText, float fSize, float fSpacing) const override
      {
        return MeasureDefaultFontText(pText, fSize, fSpacing);
      }

      Texture CreateTexture(const ImageData &oImage) override
      {
        if (oImage.width <= 0 || oImage.height <= 0 || !m_pDevice)
          return {};
        const size_t uWidth = (size_t)oImage.width;
        const size_t uHeight = (size_t)oImage.height;
        if (uWidth > std::numeric_limits<size_t>::max() / 4 / uHeight)
          return {};
        const size_t uPixelBytes = uWidth * uHeight * 4;
        if (oImage.rgba.size() < uPixelBytes)
          return {};

        @autoreleasepool
        {
          TextureResource oResource{};
          try
          {
            MTLTextureDescriptor *pDesc =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                   width:uWidth
                                                                  height:uHeight
                                                               mipmapped:NO];
            pDesc.usage = MTLTextureUsageShaderRead;
#if TARGET_OS_IPHONE
            pDesc.storageMode = MTLStorageModeShared;
#else
            if (@available(macOS 10.15, *))
              pDesc.storageMode = m_pDevice.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
            else
              pDesc.storageMode = MTLStorageModeManaged;
#endif

            oResource.pTexture = [m_pDevice newTextureWithDescriptor:pDesc];
            if (!oResource.pTexture)
              throw std::runtime_error("Failed to create Metal texture");

            const MTLRegion oRegion = MTLRegionMake2D(0, 0, uWidth, uHeight);
            [oResource.pTexture replaceRegion:oRegion
                                  mipmapLevel:0
                                    withBytes:oImage.rgba.data()
                                  bytesPerRow:uWidth * 4];

            oResource.pSampler = CreateSampler(Filter::Linear);
            oResource.iWidth = oImage.width;
            oResource.iHeight = oImage.height;
            oResource.bRenderTarget = false;
            RegisterBindlessTexture(oResource);

            const uint64_t uId = ++m_uNextTexture;
            m_dctTextures.emplace(uId, oResource);
            return {uId, oImage.width, oImage.height, oResource.uBindlessIndex, 1u};
          }
          catch (const std::exception &oError)
          {
            DestroyTextureResource(oResource);
            std::cerr << "[Metal] CreateTexture error: " << oError.what() << '\n';
            return {};
          }
        }
      }

      static MTLPixelFormat ToMetalTextureFormat(ETextureFormat eFormat) noexcept
      {
        switch (eFormat)
        {
        case ETextureFormat::RGBA8Unorm:
          return MTLPixelFormatRGBA8Unorm;
        case ETextureFormat::RGBA8Srgb:
          return MTLPixelFormatRGBA8Unorm_sRGB;
        case ETextureFormat::D32Float:
          return MTLPixelFormatDepth32Float;
#if !TARGET_OS_IPHONE
        case ETextureFormat::BC7Unorm:
          return MTLPixelFormatBC7_RGBAUnorm;
        case ETextureFormat::BC7Srgb:
          return MTLPixelFormatBC7_RGBAUnorm_sRGB;
#endif
        case ETextureFormat::ASTC_4x4_Unorm:
          if (@available(macOS 11.0, iOS 8.0, *))
            return MTLPixelFormatASTC_4x4_LDR;
          return MTLPixelFormatInvalid;
        case ETextureFormat::ASTC_4x4_Srgb:
          if (@available(macOS 11.0, iOS 8.0, *))
            return MTLPixelFormatASTC_4x4_sRGB;
          return MTLPixelFormatInvalid;
        case ETextureFormat::ASTC_6x6_Unorm:
          if (@available(macOS 11.0, iOS 8.0, *))
            return MTLPixelFormatASTC_6x6_LDR;
          return MTLPixelFormatInvalid;
        case ETextureFormat::ASTC_6x6_Srgb:
          if (@available(macOS 11.0, iOS 8.0, *))
            return MTLPixelFormatASTC_6x6_sRGB;
          return MTLPixelFormatInvalid;
        case ETextureFormat::ASTC_8x8_Unorm:
          if (@available(macOS 11.0, iOS 8.0, *))
            return MTLPixelFormatASTC_8x8_LDR;
          return MTLPixelFormatInvalid;
        case ETextureFormat::ASTC_8x8_Srgb:
          if (@available(macOS 11.0, iOS 8.0, *))
            return MTLPixelFormatASTC_8x8_sRGB;
          return MTLPixelFormatInvalid;
        default:
          return MTLPixelFormatInvalid;
        }
      }

      bool SupportsTextureFormat(ETextureFormat eFormat) const override
      {
        if (!m_pDevice)
          return false;
        switch (eFormat)
        {
        case ETextureFormat::RGBA8Unorm:
        case ETextureFormat::RGBA8Srgb:
        case ETextureFormat::D32Float:
          return true;
        case ETextureFormat::BC7Unorm:
        case ETextureFormat::BC7Srgb:
#if TARGET_OS_IPHONE
          return false;
#else
          if (@available(macOS 11.0, *))
            return [m_pDevice supportsBCTextureCompression] ? true : false;
          return true;
#endif
        case ETextureFormat::ASTC_4x4_Unorm:
        case ETextureFormat::ASTC_4x4_Srgb:
        case ETextureFormat::ASTC_6x6_Unorm:
        case ETextureFormat::ASTC_6x6_Srgb:
        case ETextureFormat::ASTC_8x8_Unorm:
        case ETextureFormat::ASTC_8x8_Srgb:
#if TARGET_OS_IPHONE
          return true;
#else
          if (@available(macOS 11.0, *))
            return [m_pDevice supportsFamily:MTLGPUFamilyApple2] ? true : false;
          return false;
#endif
        }
        return false;
      }

      Texture CreateTextureWithMips(const TextureUploadDesc &oDesc) override
      {
        const ETextureFormat eFormat = ResolveTextureUploadFormat(oDesc);
        if (eFormat == ETextureFormat::D32Float || !SupportsTextureFormat(eFormat))
          return {};
        const MTLPixelFormat eMetalFormat = ToMetalTextureFormat(eFormat);
        if (eMetalFormat == MTLPixelFormatInvalid)
          return {};
        if (oDesc.width <= 0 || oDesc.height <= 0 || oDesc.mipCount == 0 || !oDesc.pMips || !m_pDevice)
          return {};

        int iExpectedW = oDesc.width;
        int iExpectedH = oDesc.height;
        for (uint32_t uMip = 0; uMip < oDesc.mipCount; ++uMip)
        {
          const TextureMipData &oMip = oDesc.pMips[uMip];
          if (oMip.width != iExpectedW || oMip.height != iExpectedH || !oMip.pRgba)
            return {};
          const size_t uExpectedBytes =
              CalculateTextureMipByteSize(eFormat, (uint32_t)oMip.width, (uint32_t)oMip.height);
          if (uExpectedBytes == 0u || oMip.uByteSize < uExpectedBytes)
            return {};
          iExpectedW = std::max(1, iExpectedW >> 1);
          iExpectedH = std::max(1, iExpectedH >> 1);
        }

        @autoreleasepool
        {
          TextureResource oResource{};
          try
          {
            MTLTextureDescriptor *pDesc =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:eMetalFormat
                                                                   width:(NSUInteger)oDesc.width
                                                                  height:(NSUInteger)oDesc.height
                                                               mipmapped:(oDesc.mipCount > 1)];
            pDesc.mipmapLevelCount = (NSUInteger)oDesc.mipCount;
            pDesc.usage = MTLTextureUsageShaderRead;
#if TARGET_OS_IPHONE
            pDesc.storageMode = MTLStorageModeShared;
#else
            if (@available(macOS 10.15, *))
              pDesc.storageMode = m_pDevice.hasUnifiedMemory ? MTLStorageModeShared : MTLStorageModeManaged;
            else
              pDesc.storageMode = MTLStorageModeManaged;
#endif

            oResource.pTexture = [m_pDevice newTextureWithDescriptor:pDesc];
            if (!oResource.pTexture)
              throw std::runtime_error("Failed to create mipmapped Metal texture");

            for (uint32_t uMip = 0; uMip < oDesc.mipCount; ++uMip)
            {
              const TextureMipData &oMip = oDesc.pMips[uMip];
              const NSUInteger uBytesPerRow =
                  (NSUInteger)CalculateTextureMipRowPitch(eFormat, (uint32_t)oMip.width);
              const MTLRegion oRegion = MTLRegionMake2D(0, 0, (NSUInteger)oMip.width, (NSUInteger)oMip.height);
              [oResource.pTexture replaceRegion:oRegion
                                    mipmapLevel:(NSUInteger)uMip
                                      withBytes:oMip.pRgba
                                    bytesPerRow:uBytesPerRow];
            }

            oResource.pSampler = CreateSampler(Filter::Linear, oDesc.mipCount > 1, true);
            oResource.iWidth = oDesc.width;
            oResource.iHeight = oDesc.height;
            oResource.bRenderTarget = false;
            RegisterBindlessTexture(oResource);

            const uint64_t uId = ++m_uNextTexture;
            m_dctTextures.emplace(uId, oResource);
            return {uId, oDesc.width, oDesc.height, oResource.uBindlessIndex, oDesc.mipCount, eFormat};
          }
          catch (const std::exception &oError)
          {
            DestroyTextureResource(oResource);
            std::cerr << "[Metal] CreateTextureWithMips error: " << oError.what() << '\n';
            return {};
          }
        }
      }

      RenderTexture CreateRenderTexture(int iWidth, int iHeight) override
      {
        if (iWidth <= 0 || iHeight <= 0 || !m_pDevice)
          return {};

        @autoreleasepool
        {
          TextureResource oResource{};
          try
          {
            MTLTextureDescriptor *pDesc =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kTargetPixelFormat
                                                                   width:(NSUInteger)iWidth
                                                                  height:(NSUInteger)iHeight
                                                               mipmapped:NO];
            pDesc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            pDesc.storageMode = MTLStorageModePrivate;

            oResource.pTexture = [m_pDevice newTextureWithDescriptor:pDesc];
            if (!oResource.pTexture)
              throw std::runtime_error("Failed to create Metal render target texture");

            oResource.pSampler = CreateSampler(Filter::Linear);
            oResource.iWidth = iWidth;
            oResource.iHeight = iHeight;
            oResource.bRenderTarget = true;
            RegisterBindlessTexture(oResource);

            const uint64_t uId = ++m_uNextTexture;
            m_dctTextures.emplace(uId, oResource);
            return {uId, {uId, iWidth, iHeight, oResource.uBindlessIndex}};
          }
          catch (const std::exception &oError)
          {
            DestroyTextureResource(oResource);
            std::cerr << "[Metal] CreateRenderTexture error: " << oError.what() << '\n';
            return {};
          }
        }
      }

      void DestroyTexture(Texture oTexture) override
      {
        if (oTexture.id == m_oWhiteTexture.id || oTexture.id == m_oFontTexture.id || !m_pDevice)
          return;
        auto it = m_dctTextures.find(oTexture.id);
        if (it == m_dctTextures.end())
          return;
        try
        {
          FlushIfTexture(oTexture.id);
          DeferredDelete oRetired{};
          oRetired.oTexture = it->second;
          m_dctTextures.erase(it);
          EnqueueDeferredDelete(std::move(oRetired));
        }
        catch (const std::exception &oError)
        {
          std::cerr << "[Metal] DestroyTexture error: " << oError.what() << '\n';
        }
      }

      void DestroyRenderTexture(RenderTexture oTarget) override
      {
        DestroyTexture(oTarget.texture);
      }

      // F2-02: offscreen Color+Depth target for the Viewport. Color uses kScreenPixelFormat because the 3D
      // pipelines are baked against the swapchain pixel format.
      SRenderTarget CreateRenderTarget(const SRenderTargetDesc &oDesc) override
      {
        if (!m_bReady || !m_pDevice)
          return {};
        const int iWidth = std::max(1, oDesc.m_iWidth);
        const int iHeight = std::max(1, oDesc.m_iHeight);

        @autoreleasepool
        {
          TextureResource oColor{};
          TextureResource oDepth{};
          try
          {
            MTLTextureDescriptor *pColorDesc =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kScreenPixelFormat
                                                                   width:(NSUInteger)iWidth
                                                                  height:(NSUInteger)iHeight
                                                               mipmapped:NO];
            pColorDesc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
            pColorDesc.storageMode = MTLStorageModePrivate;
            oColor.pTexture = [m_pDevice newTextureWithDescriptor:pColorDesc];
            if (!oColor.pTexture)
              throw std::runtime_error("Failed to create Metal viewport color texture");
            oColor.pSampler = CreateSampler(Filter::Linear);
            oColor.iWidth = iWidth;
            oColor.iHeight = iHeight;
            RegisterBindlessTexture(oColor);

            MTLTextureDescriptor *pDepthDesc =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kDepthPixelFormat
                                                                   width:(NSUInteger)iWidth
                                                                  height:(NSUInteger)iHeight
                                                               mipmapped:NO];
            pDepthDesc.usage = MTLTextureUsageRenderTarget;
            pDepthDesc.storageMode = MTLStorageModePrivate;
            oDepth.pTexture = [m_pDevice newTextureWithDescriptor:pDepthDesc];
            if (!oDepth.pTexture)
              throw std::runtime_error("Failed to create Metal viewport depth texture");
            oDepth.iWidth = iWidth;
            oDepth.iHeight = iHeight;

            const uint64_t uColorId = ++m_uNextTexture;
            const uint64_t uDepthId = ++m_uNextTexture;
            SRenderTarget oTarget{};
            oTarget.m_oColor = {uColorId, {uColorId, iWidth, iHeight, oColor.uBindlessIndex}};
            oTarget.m_oDepth = {uDepthId, iWidth, iHeight, kInvalidBindlessIndex};
            oTarget.m_uId = ++m_uNextTexture;
            oTarget.m_iWidth = iWidth;
            oTarget.m_iHeight = iHeight;
            m_dctTextures.emplace(uColorId, oColor);
            m_dctTextures.emplace(uDepthId, oDepth);
            return oTarget;
          }
          catch (const std::exception &oError)
          {
            DestroyTextureResource(oColor);
            DestroyTextureResource(oDepth);
            std::cerr << "[Metal] CreateRenderTarget error: " << oError.what() << '\n';
            return {};
          }
        }
      }

      Texture CreateDepthTexture(const SDepthTextureDesc &oDesc) override
      {
        if (!m_bReady || !m_pDevice)
          return {};
        const int iWidth = std::max(1, oDesc.m_iWidth);
        const int iHeight = std::max(1, oDesc.m_iHeight);

        @autoreleasepool
        {
          TextureResource oDepth{};
          try
          {
            MTLTextureDescriptor *pDepthDesc =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kDepthPixelFormat
                                                                   width:(NSUInteger)iWidth
                                                                  height:(NSUInteger)iHeight
                                                               mipmapped:NO];
            pDepthDesc.usage = MTLTextureUsageRenderTarget | (oDesc.m_bSampleable ? MTLTextureUsageShaderRead : 0);
            pDepthDesc.storageMode = MTLStorageModePrivate;
            oDepth.pTexture = [m_pDevice newTextureWithDescriptor:pDepthDesc];
            if (!oDepth.pTexture)
              throw std::runtime_error("Failed to create Metal depth texture");
            oDepth.iWidth = iWidth;
            oDepth.iHeight = iHeight;
            if (oDesc.m_bSampleable)
            {
              oDepth.pSampler = CreateSampler(oDesc.m_eFilter, false, false);
              RegisterBindlessTexture(oDepth);
            }

            const uint64_t uDepthId = ++m_uNextTexture;
            m_dctTextures.emplace(uDepthId, oDepth);
            return {uDepthId, iWidth, iHeight, oDepth.uBindlessIndex, 1u, ETextureFormat::D32Float};
          }
          catch (const std::exception &oError)
          {
            DestroyTextureResource(oDepth);
            std::cerr << "[Metal] CreateDepthTexture error: " << oError.what() << '\n';
            return {};
          }
        }
      }

      bool SupportsSimultaneousDepthReadAndTest() const noexcept override
      {
        return false;
      }

      Texture GetDefaultDepthTexture() const override
      {
        return {};
      }

      bool CopyDepthTexture(Texture oSrcDepth, Texture oDstDepth) override
      {
        if (!m_bReady || !m_bRecording || m_bRenderTargetRecording || m_bScene3DActive || !m_pActiveCommandBuffer ||
            !oDstDepth)
          return false;
        @autoreleasepool
        {
          auto itDst = m_dctTextures.find(oDstDepth.id);
          if (itDst == m_dctTextures.end() || !itDst->second.pTexture)
            return false;
          id<MTLTexture> pDst = itDst->second.pTexture;
          id<MTLTexture> pSrc = nil;
          if (oSrcDepth)
          {
            auto itSrc = m_dctTextures.find(oSrcDepth.id);
            if (itSrc == m_dctTextures.end() || !itSrc->second.pTexture)
              return false;
            pSrc = itSrc->second.pTexture;
          }
          else
          {
            EnsureDepthTexture(m_uFrame);
            pSrc = m_apDepthTextures[m_uFrame];
          }
          if (!pSrc)
            return false;
          const NSUInteger uCopyW = std::min(pSrc.width, pDst.width);
          const NSUInteger uCopyH = std::min(pSrc.height, pDst.height);
          if (uCopyW == 0 || uCopyH == 0)
            return false;
          if (m_pActiveEncoder)
          {
            Flush();
            [m_pActiveEncoder endEncoding];
            ENGINEV4_RELEASE(m_pActiveEncoder);
            m_pActiveEncoder = nil;
          }
          id<MTLBlitCommandEncoder> pBlit = [m_pActiveCommandBuffer blitCommandEncoder];
          if (!pBlit)
            return false;
          [pBlit copyFromTexture:pSrc
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(uCopyW, uCopyH, 1)
                       toTexture:pDst
                destinationSlice:0
                destinationLevel:0
               destinationOrigin:MTLOriginMake(0, 0, 0)];
          [pBlit endEncoding];
          ++m_oBarrierStats.m_uDepthCopyCount;
          return true;
        }
      }

      SRhiBarrierStats GetRhiBarrierStats() const noexcept override
      {
        return m_oBarrierStats;
      }

      void ResetRhiBarrierStats() noexcept override
      {
        m_oBarrierStats = {};
      }

      // Deferred through DestroyTexture -> m_dqDeferredDeletes: the MTLTextures (and the Bindless slot) are
      // released only once the command buffers that may reference them have completed.
      void DestroyRenderTarget(const SRenderTarget &oTarget) override
      {
        if (oTarget.m_uId == 0)
          return;
        if (m_bScene3DActive)
        {
          std::cerr << "[Metal] DestroyRenderTarget called inside a render graph pass\n";
          assert(false && "DestroyRenderTarget called inside a render graph pass");
          return;
        }
        DestroyTexture(oTarget.m_oColor.texture);
        DestroyTexture(oTarget.m_oDepth);
      }

      UiTextureId GetUiTextureId(Texture oTexture) override
      {
        if (!m_bImGuiInitialized)
          return kInvalidUiTextureId;
        auto it = m_dctTextures.find(oTexture.id);
        if (it == m_dctTextures.end() || !it->second.pTexture)
          return kInvalidUiTextureId;
        return static_cast<UiTextureId>(reinterpret_cast<std::uintptr_t>(ENGINEV4_BRIDGE_VOID(it->second.pTexture)));
      }

      void BeginRenderTexture(RenderTexture oTarget) override
      {
        if (m_bRecording)
        {
          std::cerr << "[Metal] BeginRenderTexture called while a render pass is already active\n";
          assert(!m_bRecording);
          return;
        }
        auto it = m_dctTextures.find(oTarget.texture.id);
        if (it == m_dctTextures.end() || !it->second.bRenderTarget)
        {
          std::cerr << "[Metal] BeginRenderTexture called with an invalid render texture\n";
          assert(false && "BeginRenderTexture called with an invalid render texture");
          return;
        }

        @autoreleasepool
        {
          bool bAcquiredSemaphore = false;
          try
          {
            dispatch_semaphore_wait(m_pRenderTargetSemaphore, DISPATCH_TIME_FOREVER);
            bAcquiredSemaphore = true;
            m_bRtSemaphoreHeld = true;
            CollectDeferredDeletes();

            id<MTLCommandBuffer> pCommandBuffer = [m_pCommandQueue commandBuffer];
            if (!pCommandBuffer)
              throw std::runtime_error("MTLCommandQueue commandBuffer returned nil for render texture");

            MTLRenderPassDescriptor *pPassDesc = [MTLRenderPassDescriptor renderPassDescriptor];
            pPassDesc.colorAttachments[0].texture = it->second.pTexture;
            pPassDesc.colorAttachments[0].loadAction = MTLLoadActionClear;
            pPassDesc.colorAttachments[0].storeAction = MTLStoreActionStore;
            pPassDesc.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 0.0);

            id<MTLRenderCommandEncoder> pEncoder = [pCommandBuffer renderCommandEncoderWithDescriptor:pPassDesc];
            if (!pEncoder)
              throw std::runtime_error("Failed to create offscreen MTLRenderCommandEncoder");

            m_pActiveCommandBuffer = ENGINEV4_RETAIN(pCommandBuffer);
            m_pActiveEncoder = ENGINEV4_RETAIN(pEncoder);
            m_uTargetWidth = (uint32_t)it->second.iWidth;
            m_uTargetHeight = (uint32_t)it->second.iHeight;
            m_bTargetFlip = false;
            m_uActiveRenderTarget = oTarget.texture.id;
            m_bRenderTargetRecording = true;
            m_bRecording = true;
            m_uVertexCount = 0;
            m_uBufferOffset = 0;
            m_vctScissors.clear();
            m_uBatchTexture = m_oWhiteTexture.id;
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] BeginRenderTexture error: " << oError.what() << '\n';
            if (bAcquiredSemaphore)
            {
              m_bRtSemaphoreHeld = false;
              dispatch_semaphore_signal(m_pRenderTargetSemaphore);
            }
            m_bRecording = false;
            m_bRenderTargetRecording = false;
            m_uActiveRenderTarget = 0;
          }
        }
      }

      void EndRenderTexture() override
      {
        if (!m_bRenderTargetRecording)
        {
          std::cerr << "[Metal] EndRenderTexture called without a matching BeginRenderTexture\n";
          assert(m_bRenderTargetRecording);
          return;
        }

        @autoreleasepool
        {
          bool bCommitted = false;
          try
          {
            Flush();
            [m_pActiveEncoder endEncoding];

            const uint64_t uSerial = ++m_uRtSubmitSerial;
            dispatch_semaphore_t pSemaphore = m_pRenderTargetSemaphore;
            std::atomic<uint64_t> *pCompleted = &m_uCompletedRtSerial;
            [m_pActiveCommandBuffer addCompletedHandler:^(id<MTLCommandBuffer> pBuffer)
            {
              (void)pBuffer;
              UpdateAtomicMax(*pCompleted, uSerial);
              dispatch_semaphore_signal(pSemaphore);
            }];
            [m_pActiveCommandBuffer commit];
            bCommitted = true;
            m_bRtSemaphoreHeld = false;
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] EndRenderTexture error: " << oError.what() << '\n';
            if (!bCommitted && m_bRtSemaphoreHeld && m_pRenderTargetSemaphore)
            {
              m_bRtSemaphoreHeld = false;
              dispatch_semaphore_signal(m_pRenderTargetSemaphore);
            }
          }

          if (m_pActiveEncoder)
          {
            ENGINEV4_RELEASE(m_pActiveEncoder);
            m_pActiveEncoder = nil;
          }
          if (m_pActiveCommandBuffer)
          {
            ENGINEV4_RELEASE(m_pActiveCommandBuffer);
            m_pActiveCommandBuffer = nil;
          }
          m_bRecording = false;
          m_bRenderTargetRecording = false;
          m_bTargetFlip = false;
          m_uActiveRenderTarget = 0;
        }
      }

      void Clear(Color oColor) override
      {
        if (!m_bRecording)
          return;
        Flush();
        // Metal encoders cannot re-run loadAction clear mid-pass; draw an opaque full-target quad instead.
        float fLogicalWidth = 0.0f;
        float fLogicalHeight = 0.0f;
        GetLogicalExtent(fLogicalWidth, fLogicalHeight);
        const BlendMode ePrevBlend = m_eBlendMode;
        const uint64_t uPrevShader = m_uActiveShader;
        std::vector<Rect> vctPrevScissors = std::move(m_vctScissors);
        m_vctScissors.clear();
        m_eBlendMode = BlendMode::Opaque;
        m_uActiveShader = 0;
        AddQuad(m_oWhiteTexture.id, {0.0f, 0.0f}, {fLogicalWidth, 0.0f}, {fLogicalWidth, fLogicalHeight},
                {0.0f, fLogicalHeight}, oColor);
        Flush();
        m_eBlendMode = ePrevBlend;
        m_uActiveShader = uPrevShader;
        m_vctScissors = std::move(vctPrevScissors);
      }

      void PushScissor(Rect oRect) override
      {
        Flush();
        if (!m_vctScissors.empty())
        {
          const Rect oParent = m_vctScissors.back();
          const float fLeft = std::max(oRect.x, oParent.x);
          const float fTop = std::max(oRect.y, oParent.y);
          const float fRight = std::min(oRect.x + oRect.width, oParent.x + oParent.width);
          const float fBottom = std::min(oRect.y + oRect.height, oParent.y + oParent.height);
          oRect = {fLeft, fTop, std::max(0.0f, fRight - fLeft), std::max(0.0f, fBottom - fTop)};
        }
        m_vctScissors.push_back(oRect);
      }

      void PopScissor() override
      {
        Flush();
        if (!m_vctScissors.empty())
          m_vctScissors.pop_back();
      }

      void SetBlendMode(BlendMode eMode) override
      {
        const int iIndex = (int)eMode;
        if (iIndex < 0 || iIndex >= (int)m_apScreenPipelines.size())
        {
          std::cerr << "[Metal] SetBlendMode received an unsupported blend mode\n";
          return;
        }
        Flush();
        m_eBlendMode = eMode;
      }

      void SetTextureFilter(Texture oTexture, Filter eFilter) override
      {
        auto it = m_dctTextures.find(oTexture.id);
        if (it == m_dctTextures.end())
          return;
        @autoreleasepool
        {
          try
          {
            FlushIfTexture(oTexture.id);
            id<MTLSamplerState> pNewSampler = CreateSampler(eFilter);
            DeferredDelete oRetired{};
            oRetired.oTexture.pSampler = it->second.pSampler;
            it->second.pSampler = pNewSampler;
            if (m_bBindlessReady && it->second.uBindlessIndex != kInvalidBindlessIndex)
              WriteBindlessTexture(it->second.uBindlessIndex, it->second.pTexture, it->second.pSampler);
            EnqueueDeferredDelete(std::move(oRetired));
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] SetTextureFilter error: " << oError.what() << '\n';
          }
        }
      }

      Shader LoadShader(const std::string &sVertexPath, const std::string &sFragmentPath) override
      {
        @autoreleasepool
        {
          ShaderResource oShader{};
          id<MTLLibrary> pVertexLib = nil;
          id<MTLLibrary> pFragmentLib = nil;
          id<MTLFunction> pVertexFn = nil;
          id<MTLFunction> pFragmentFn = nil;
          try
          {
            pVertexLib = LoadMetalLibrary(sVertexPath);
            pVertexFn = FindShaderFunction(pVertexLib, MTLFunctionTypeVertex,
                                           {"SpriteVertexMain", "VertexMain", "vertexMain", "main0"});
            if (!sFragmentPath.empty())
            {
              if (sFragmentPath == sVertexPath)
                pFragmentLib = ENGINEV4_RETAIN(pVertexLib);
              else
                pFragmentLib = LoadMetalLibrary(sFragmentPath);

              pFragmentFn = FindShaderFunction(pFragmentLib, MTLFunctionTypeFragment,
                                               {"SpriteFragmentMain", "FragmentMain", "fragmentMain", "main0"});
            }

            // Ownership of the entry points and libraries moves into the resource. The 2D batcher pipelines are
            // built lazily in UseShader so shaders meant for the 3D RHI never need the sprite vertex layout.
            oShader.pVertexLib = pVertexLib;
            oShader.pFragmentLib = pFragmentLib;
            oShader.pVertexFn = pVertexFn;
            oShader.pFragmentFn = pFragmentFn;
            pVertexLib = nil;
            pFragmentLib = nil;
            pVertexFn = nil;
            pFragmentFn = nil;

            const uint64_t uId = ++m_uNextShader;
            m_dctShaders.emplace(uId, std::move(oShader));
            return {uId};
          }
          catch (const std::exception &oError)
          {
            if (pVertexFn)
              ENGINEV4_RELEASE(pVertexFn);
            if (pFragmentFn)
              ENGINEV4_RELEASE(pFragmentFn);
            if (pVertexLib)
              ENGINEV4_RELEASE(pVertexLib);
            if (pFragmentLib)
              ENGINEV4_RELEASE(pFragmentLib);
            DestroyShaderResource(oShader);
            std::cerr << "[Metal] Shader load error: " << oError.what() << '\n';
            return {};
          }
        }
      }

      void UseShader(Shader oShader) override
      {
        Flush();
        m_uActiveShader = m_dctShaders.count(oShader.id) ? oShader.id : 0;
        if (m_uActiveShader && !EnsureShaderPipelines(m_dctShaders[m_uActiveShader]))
          m_uActiveShader = 0;
      }

      void SetUniform(Shader oShader, const char *pName, float fValue) override
      {
        SetUniform(oShader, pName, &fValue, 1);
      }

      void SetUniform(Shader oShader, const char *pName, const float *afValues, uint32_t uCount) override
      {
        auto it = m_dctShaders.find(oShader.id);
        if (it == m_dctShaders.end() || !afValues || !uCount)
          return;
        Flush();
        const size_t uSlot = UniformSlot(pName);
        for (uint32_t uIndex = 0; uIndex < uCount && uIndex < it->second.afUniforms.size(); ++uIndex)
          it->second.afUniforms[(uSlot + uIndex) % it->second.afUniforms.size()] = afValues[uIndex];
      }

      void DestroyShader(Shader oShader) override
      {
        auto it = m_dctShaders.find(oShader.id);
        if (it == m_dctShaders.end())
          return;
        try
        {
          if (m_uActiveShader == oShader.id)
          {
            Flush();
            m_uActiveShader = 0;
          }
          DeferredDelete oRetired{};
          oRetired.oShader = std::move(it->second);
          m_dctShaders.erase(it);
          EnqueueDeferredDelete(std::move(oRetired));
        }
        catch (const std::exception &oError)
        {
          std::cerr << "[Metal] DestroyShader error: " << oError.what() << '\n';
        }
      }

      // ---- 3D RHI (F0-03) -------------------------------------------------------------------------
      // MSL binding contract (see assets/shaders/mesh.metal): buffer(0) vertex stream, buffer(1 + slot)
      // storage buffers, buffer(8) push constants.
      Buffer CreateBuffer(const BufferDesc &oDesc) override
      {
        if (!m_bReady || oDesc.size == 0)
          return {};
        @autoreleasepool
        {
          BufferResource oResource{};
          oResource.eUsage = oDesc.usage;
          oResource.bRing = oDesc.ring;
          if (oDesc.ring)
          {
            if (!oResource.oAllocator.Initialize(oDesc.size, kFrames))
              return {};
            oResource.oAllocator.BeginFrame(m_uFrame);
            oResource.uSize = oResource.oAllocator.TotalSize();
            // Rings are CPU write-only, so write-combined memory is the fastest choice.
            oResource.pBuffer = [m_pDevice newBufferWithLength:oResource.uSize
                                                       options:MTLResourceStorageModeShared |
                                                               MTLResourceCPUCacheModeWriteCombined];
          }
          else
          {
            oResource.uSize = oDesc.size;
            oResource.pBuffer = oDesc.initialData
                                    ? [m_pDevice newBufferWithBytes:oDesc.initialData
                                                             length:oDesc.size
                                                            options:MTLResourceStorageModeShared]
                                    : [m_pDevice newBufferWithLength:oDesc.size options:MTLResourceStorageModeShared];
          }
          if (!oResource.pBuffer)
          {
            std::cerr << "[Metal] CreateBuffer failed to allocate " << oResource.uSize << " bytes\n";
            return {};
          }
          oResource.pMapped = [oResource.pBuffer contents];
          Buffer oHandle{};
          oHandle.id = ++m_uNextBuffer;
          oHandle.size = oResource.uSize;
          oHandle.usage = oDesc.usage;
          oHandle.ring = oDesc.ring;
          m_dctBuffers.emplace(oHandle.id, std::move(oResource));
          return oHandle;
        }
      }

      void DestroyBuffer(Buffer oBuffer) override
      {
        auto it = m_dctBuffers.find(oBuffer.id);
        if (it == m_dctBuffers.end())
          return;
        // Command buffers retain the resources they reference, so releasing here is safe for in-flight work.
        if (it->second.pBuffer)
          ENGINEV4_RELEASE(it->second.pBuffer);
        m_dctBuffers.erase(it);
      }

      RingAllocation RingAllocate(Buffer oBuffer, std::uint32_t uSize, std::uint32_t uAlignment) override
      {
        // The frame region is only writable once BeginFrame waited for this slot's semaphore.
        if (!m_bRecording || m_bRenderTargetRecording)
          return {};
        auto it = m_dctBuffers.find(oBuffer.id);
        if (it == m_dctBuffers.end() || !it->second.bRing)
          return {};
        const std::uint32_t uOffset = it->second.oAllocator.Allocate(uSize, uAlignment);
        if (uOffset == CRingAllocator::kInvalidOffset)
          return {};
        RingAllocation oAllocation{};
        oAllocation.buffer = oBuffer;
        oAllocation.offset = uOffset;
        oAllocation.size = uSize;
        oAllocation.pData = static_cast<char *>(it->second.pMapped) + uOffset;
        return oAllocation;
      }

      Pipeline3D CreatePipeline3D(const PipelineDesc3D &oDesc) override
      {
        if (!m_bReady || (oDesc.vertexStride == 0 && oDesc.attributeCount != 0) ||
            oDesc.attributeCount > kMaxVertexAttributes)
          return {};
        auto oShaderIt = m_dctShaders.find(oDesc.shader.id);
        if (oShaderIt == m_dctShaders.end() || !oShaderIt->second.pVertexFn)
          return {};
        if (oDesc.hasColorAttachment && !oShaderIt->second.pFragmentFn)
          return {};
        @autoreleasepool
        {
          Pipeline3DResource oResource{};
          try
          {
            MTLRenderPipelineDescriptor *pDesc = [[MTLRenderPipelineDescriptor alloc] init];
            pDesc.vertexFunction = oShaderIt->second.pVertexFn;
            pDesc.fragmentFunction = oDesc.hasColorAttachment ? oShaderIt->second.pFragmentFn : nil;

            if (oDesc.vertexStride > 0u)
            {
              MTLVertexDescriptor *pVertexDesc = [MTLVertexDescriptor vertexDescriptor];
              for (uint32_t uIndex = 0; uIndex < oDesc.attributeCount; ++uIndex)
              {
                const VertexAttribute &oAttr = oDesc.attributes[uIndex];
                MTLVertexFormat eFormat = MTLVertexFormatFloat3;
                switch (oAttr.format)
                {
                case VertexFormat::Float1:
                  eFormat = MTLVertexFormatFloat;
                  break;
                case VertexFormat::Float2:
                  eFormat = MTLVertexFormatFloat2;
                  break;
                case VertexFormat::Float3:
                  eFormat = MTLVertexFormatFloat3;
                  break;
                case VertexFormat::Float4:
                  eFormat = MTLVertexFormatFloat4;
                  break;
                case VertexFormat::UByte4Norm:
                  eFormat = MTLVertexFormatUChar4Normalized;
                  break;
                case VertexFormat::UShort4:
                  eFormat = MTLVertexFormatUShort4;
                  break;
                }
                pVertexDesc.attributes[oAttr.location].format = eFormat;
                pVertexDesc.attributes[oAttr.location].offset = oAttr.offset;
                pVertexDesc.attributes[oAttr.location].bufferIndex = 0;
              }
              pVertexDesc.layouts[0].stride = oDesc.vertexStride;
              pVertexDesc.layouts[0].stepRate = 1;
              pVertexDesc.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
              pDesc.vertexDescriptor = pVertexDesc;
            }
            else
            {
              // Vertex Pulling: no vertex buffer attributes bound; shader pulls from SSBO via [[vertex_id]].
              pDesc.vertexDescriptor = nil;
            }

            MTLRenderPipelineColorAttachmentDescriptor *pColor = pDesc.colorAttachments[0];
            if (oDesc.hasColorAttachment)
            {
              pColor.pixelFormat = kScreenPixelFormat;
              pColor.writeMask = MTLColorWriteMaskAll;
              if (oDesc.raster.blend != BlendMode::Opaque)
              {
                pColor.blendingEnabled = YES;
                pColor.rgbBlendOperation = MTLBlendOperationAdd;
                pColor.alphaBlendOperation = MTLBlendOperationAdd;
                if (oDesc.raster.blend == BlendMode::PremultipliedAlpha)
                {
                  pColor.sourceRGBBlendFactor = MTLBlendFactorOne;
                  pColor.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                }
                else
                {
                  pColor.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                  pColor.destinationRGBBlendFactor = oDesc.raster.blend == BlendMode::Additive
                                                         ? MTLBlendFactorOne
                                                         : MTLBlendFactorOneMinusSourceAlpha;
                }
                pColor.sourceAlphaBlendFactor = MTLBlendFactorOne;
                pColor.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
              }
            }
            else
            {
              pColor.pixelFormat = MTLPixelFormatInvalid;
            }
            // The 3D pass always has a Depth32Float attachment, so every 3D pipeline declares it.
            pDesc.depthAttachmentPixelFormat = kDepthPixelFormat;

            NSError *pError = nil;
            oResource.pPipeline = [m_pDevice newRenderPipelineStateWithDescriptor:pDesc error:&pError];
            ENGINEV4_RELEASE(pDesc);
            if (!oResource.pPipeline)
            {
              const char *pReason = pError ? [[pError localizedDescription] UTF8String] : "pipeline creation failed";
              throw std::runtime_error(std::string("Failed to create Metal 3D pipeline: ") + pReason);
            }

            static const MTLCompareFunction aeCompare[] = {
                MTLCompareFunctionNever,        MTLCompareFunctionLess,         MTLCompareFunctionEqual,
                MTLCompareFunctionLessEqual,    MTLCompareFunctionGreater,      MTLCompareFunctionNotEqual,
                MTLCompareFunctionGreaterEqual, MTLCompareFunctionAlways};
            const bool bDepth = oDesc.depth.format != DepthFormat::None;
            MTLDepthStencilDescriptor *pDepthDesc = [[MTLDepthStencilDescriptor alloc] init];
            pDepthDesc.depthCompareFunction =
                (bDepth && oDesc.depth.test) ? aeCompare[(size_t)oDesc.depth.compare] : MTLCompareFunctionAlways;
            pDepthDesc.depthWriteEnabled = (bDepth && oDesc.depth.write) ? YES : NO;
            oResource.pDepthState = [m_pDevice newDepthStencilStateWithDescriptor:pDepthDesc];
            ENGINEV4_RELEASE(pDepthDesc);
            if (!oResource.pDepthState)
              throw std::runtime_error("Failed to create Metal depth-stencil state");

            oResource.eCull = oDesc.raster.cull == CullMode::Back    ? MTLCullModeBack
                              : oDesc.raster.cull == CullMode::Front ? MTLCullModeFront
                                                                      : MTLCullModeNone;
            oResource.ePrimitiveType =
                oDesc.topology == PrimitiveTopology::LineList ? MTLPrimitiveTypeLine : MTLPrimitiveTypeTriangle;
            oResource.bWireframe = oDesc.raster.wireframe;
            oResource.fDepthBiasConstant = oDesc.raster.depthBiasConstant;
            oResource.fDepthBiasSlope = oDesc.raster.depthBiasSlope;
            oResource.fDepthBiasClamp = oDesc.raster.depthBiasClamp;
            const uint64_t uId = ++m_uNextPipeline3D;
            m_dctPipelines3D.emplace(uId, std::move(oResource));
            return {uId};
          }
          catch (const std::exception &oError)
          {
            DestroyPipeline3DResource(oResource);
            std::cerr << "[Metal] CreatePipeline3D error: " << oError.what() << '\n';
            return {};
          }
        }
      }

      void DestroyPipeline3D(Pipeline3D oPipeline) override
      {
        auto it = m_dctPipelines3D.find(oPipeline.id);
        if (it == m_dctPipelines3D.end())
          return;
        if (m_uBoundPipeline3D == oPipeline.id)
          m_uBoundPipeline3D = 0;
        DestroyPipeline3DResource(it->second);
        m_dctPipelines3D.erase(it);
      }

      bool BeginScene3D(Color oClear) override
      {
        if (!m_bReady || !m_bRecording || m_bRenderTargetRecording || m_bScene3DActive || !m_pActiveCommandBuffer ||
            !m_pCurrentDrawable)
          return false;
        @autoreleasepool
        {
          try
          {
            Flush();
            EnsureDepthTexture(m_uFrame);
            // alpha == 0 keeps the 2D content already drawn this frame; otherwise the color is cleared.
            const bool bClearColor = oClear.a != 0;
            MTLRenderPassDescriptor *pPassDesc = [MTLRenderPassDescriptor renderPassDescriptor];
            pPassDesc.colorAttachments[0].texture = m_pCurrentDrawable.texture;
            pPassDesc.colorAttachments[0].loadAction = bClearColor ? MTLLoadActionClear : MTLLoadActionLoad;
            pPassDesc.colorAttachments[0].storeAction = MTLStoreActionStore;
            pPassDesc.colorAttachments[0].clearColor =
                MTLClearColorMake(oClear.r / 255.0, oClear.g / 255.0, oClear.b / 255.0, oClear.a / 255.0);
            pPassDesc.depthAttachment.texture = m_apDepthTextures[m_uFrame];
            pPassDesc.depthAttachment.loadAction = MTLLoadActionClear;
            pPassDesc.depthAttachment.storeAction = MTLStoreActionDontCare;
            pPassDesc.depthAttachment.clearDepth = kReverseZClearDepth;
            ReplaceActiveEncoder(pPassDesc);

            // Metal NDC already has +Y up and z in [0, 1]; CCW front faces match the Vulkan path.
            const MTLViewport oViewport{0.0, 0.0, (double)m_uTargetWidth, (double)m_uTargetHeight, 0.0, 1.0};
            [m_pActiveEncoder setViewport:oViewport];
            const MTLScissorRect oScissor{0, 0, m_uTargetWidth, m_uTargetHeight};
            [m_pActiveEncoder setScissorRect:oScissor];
            [m_pActiveEncoder setFrontFacingWinding:MTLWindingCounterClockwise];
            m_pActivePassColorTexture = m_pCurrentDrawable.texture;
            m_pActivePassDepthTexture = m_apDepthTextures[m_uFrame];
            BindBindlessTable();
            m_bScene3DActive = true;
            m_uBoundPipeline3D = 0;
            return true;
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] BeginScene3D error: " << oError.what() << '\n';
            return false;
          }
        }
      }

      void EndScene3D() override
      {
        if (!m_bScene3DActive)
          return;
        @autoreleasepool
        {
          m_bScene3DActive = false;
          m_uBoundPipeline3D = 0;
          m_pActivePassColorTexture = nil;
          m_pActivePassDepthTexture = nil;
          // Resume the 2D pass on the same drawable, preserving what was drawn so far.
          MTLRenderPassDescriptor *pPassDesc = [MTLRenderPassDescriptor renderPassDescriptor];
          pPassDesc.colorAttachments[0].texture = m_pCurrentDrawable.texture;
          pPassDesc.colorAttachments[0].loadAction = MTLLoadActionLoad;
          pPassDesc.colorAttachments[0].storeAction = MTLStoreActionStore;
          try
          {
            ReplaceActiveEncoder(pPassDesc);
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] EndScene3D error: " << oError.what() << '\n';
          }
        }
      }

      void EmitRenderGraphBarriers(const RGBarrierDesc *pBarriers, std::uint32_t uCount) override
      {
        // Metal tracks resource hazards automatically across MTLRenderCommandEncoders for private textures.
        // We still record validated barrier telemetry so cross-backend RenderGraph synchronization is observable.
        if (!pBarriers || uCount == 0u)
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
        if (!m_bReady || !m_bRecording || m_bRenderTargetRecording || m_bScene3DActive || !m_pActiveCommandBuffer ||
            !m_pCurrentDrawable)
          return false;
        if (!oDesc.m_bHasColor && !oDesc.m_bHasDepth)
          return false;
        @autoreleasepool
        {
          try
          {
            Flush();
            auto fnToLoadAction = [](ELoadOp eOp) -> MTLLoadAction {
              switch (eOp)
              {
              case ELoadOp::Clear:
                return MTLLoadActionClear;
              case ELoadOp::DontCare:
                return MTLLoadActionDontCare;
              case ELoadOp::Load:
              default:
                return MTLLoadActionLoad;
              }
            };
            auto fnToStoreAction = [](EStoreOp eOp) -> MTLStoreAction {
              return eOp == EStoreOp::DontCare ? MTLStoreActionDontCare : MTLStoreActionStore;
            };

            MTLRenderPassDescriptor *pPassDesc = [MTLRenderPassDescriptor renderPassDescriptor];
            NSUInteger uWidth = m_uTargetWidth;
            NSUInteger uHeight = m_uTargetHeight;
            id<MTLTexture> pColorTexture = nil;
            id<MTLTexture> pDepthTexture = nil;

            if (oDesc.m_bHasColor)
            {
              if (oDesc.m_bUseBackbuffer)
              {
                pColorTexture = m_pCurrentDrawable.texture;
              }
              else if (oDesc.m_oColorTarget)
              {
                auto it = m_dctTextures.find(oDesc.m_oColorTarget.texture.id);
                if (it == m_dctTextures.end() || !it->second.pTexture)
                  return false;
                pColorTexture = it->second.pTexture;
                uWidth = pColorTexture.width;
                uHeight = pColorTexture.height;
              }
              if (!pColorTexture)
                return false;
              pPassDesc.colorAttachments[0].texture = pColorTexture;
              pPassDesc.colorAttachments[0].loadAction = fnToLoadAction(oDesc.m_eColorLoadOp);
              pPassDesc.colorAttachments[0].storeAction = fnToStoreAction(oDesc.m_eColorStoreOp);
              pPassDesc.colorAttachments[0].clearColor =
                  MTLClearColorMake(oDesc.m_oClearColor.r / 255.0, oDesc.m_oClearColor.g / 255.0,
                                    oDesc.m_oClearColor.b / 255.0, oDesc.m_oClearColor.a / 255.0);
            }

            if (oDesc.m_bHasDepth)
            {
              if (oDesc.m_oDepthTarget)
              {
                auto it = m_dctTextures.find(oDesc.m_oDepthTarget.id);
                if (it != m_dctTextures.end())
                  pDepthTexture = it->second.pTexture;
              }
              else
              {
                EnsureDepthTexture(m_uFrame);
                pDepthTexture = m_apDepthTextures[m_uFrame];
              }
              if (!pDepthTexture)
              {
                if (!oDesc.m_bHasColor)
                  return false;
              }
              else
              {
                pPassDesc.depthAttachment.texture = pDepthTexture;
                pPassDesc.depthAttachment.loadAction = fnToLoadAction(oDesc.m_eDepthLoadOp);
                pPassDesc.depthAttachment.storeAction = fnToStoreAction(oDesc.m_eDepthStoreOp);
                pPassDesc.depthAttachment.clearDepth = oDesc.m_fClearDepth;
                if (!oDesc.m_bHasColor)
                {
                  uWidth = pDepthTexture.width;
                  uHeight = pDepthTexture.height;
                }
              }
            }

            ReplaceActiveEncoder(pPassDesc);
            const MTLViewport oViewport{0.0, 0.0, (double)uWidth, (double)uHeight, 0.0, 1.0};
            [m_pActiveEncoder setViewport:oViewport];
            const MTLScissorRect oScissor{0, 0, uWidth, uHeight};
            [m_pActiveEncoder setScissorRect:oScissor];
            [m_pActiveEncoder setFrontFacingWinding:MTLWindingCounterClockwise];
            m_pActivePassColorTexture = pColorTexture;
            m_pActivePassDepthTexture = pDepthTexture;
            if (oDesc.m_bHasDepth)
              BindBindlessTable();
            if (!oDesc.m_bHasColor && oDesc.m_bHasDepth)
              ++m_oBarrierStats.m_uDepthOnlyPassesBegun;
            m_bScene3DActive = true;
            m_uBoundPipeline3D = 0;
            return true;
          }
          catch (const std::exception &oError)
          {
            std::cerr << "[Metal] BeginRenderGraphPass error: " << oError.what() << '\n';
            return false;
          }
        }
      }

      void EndRenderGraphPass() override
      {
        EndScene3D();
      }

      bool InitializeImGuiBackend() override
      {
#if ENGINEV4_ENABLE_IMGUI
        if (!m_bReady || !m_pDevice || ImGui::GetCurrentContext() == nullptr)
          return false;
        if (m_bImGuiInitialized)
          ShutdownImGuiBackend();

        @autoreleasepool
        {
          if (!ImGui_ImplMetal_Init(m_pDevice))
            return false;
#if !TARGET_OS_IPHONE
          if (m_pMetalView)
          {
            if (!ImGui_ImplOSX_Init(m_pMetalView))
            {
              ImGui_ImplMetal_Shutdown();
              return false;
            }
            m_bImGuiOsxInitialized = true;
          }
#endif
          m_bImGuiInitialized = true;
          return true;
        }
#else
        return false;
#endif
      }

      void WaitIdle() override
      {
        @autoreleasepool
        {
          if (m_pCommandQueue)
          {
            id<MTLCommandBuffer> pBarrier = [m_pCommandQueue commandBuffer];
            if (pBarrier)
            {
              [pBarrier commit];
              [pBarrier waitUntilCompleted];
            }
          }
          if (!m_bFrameSemaphoreHeld && m_pFrameSemaphore)
          {
            for (uint32_t uIndex = 0; uIndex < kFrames; ++uIndex)
              dispatch_semaphore_wait(m_pFrameSemaphore, DISPATCH_TIME_FOREVER);
            for (uint32_t uIndex = 0; uIndex < kFrames; ++uIndex)
              dispatch_semaphore_signal(m_pFrameSemaphore);
          }
          if (!m_bRtSemaphoreHeld && m_pRenderTargetSemaphore)
          {
            dispatch_semaphore_wait(m_pRenderTargetSemaphore, DISPATCH_TIME_FOREVER);
            dispatch_semaphore_signal(m_pRenderTargetSemaphore);
          }
        }
      }

      void ShutdownImGuiBackend() override
      {
#if ENGINEV4_ENABLE_IMGUI
        if (!m_bImGuiInitialized)
          return;
        WaitIdle();
        @autoreleasepool
        {
#if !TARGET_OS_IPHONE
          if (m_bImGuiOsxInitialized)
          {
            ImGui_ImplOSX_Shutdown();
            m_bImGuiOsxInitialized = false;
          }
#endif
          ImGui_ImplMetal_Shutdown();
          m_bImGuiInitialized = false;
        }
#endif
      }

      void BeginImGuiBackendFrame() override
      {
#if ENGINEV4_ENABLE_IMGUI
        if (!m_bImGuiInitialized)
          return;
        @autoreleasepool
        {
          MTLRenderPassDescriptor *pImGuiPassDesc = [MTLRenderPassDescriptor renderPassDescriptor];
          if (m_pCurrentDrawable && m_pCurrentDrawable.texture)
          {
            pImGuiPassDesc.colorAttachments[0].texture = m_pCurrentDrawable.texture;
            pImGuiPassDesc.colorAttachments[0].loadAction = MTLLoadActionLoad;
            pImGuiPassDesc.colorAttachments[0].storeAction = MTLStoreActionStore;
          }
          ImGui_ImplMetal_NewFrame(pImGuiPassDesc);
#if !TARGET_OS_IPHONE
          if (m_bImGuiOsxInitialized && m_pMetalView)
            ImGui_ImplOSX_NewFrame(m_pMetalView);
#endif
          if (m_pMetalView)
          {
            ImGuiIO &rIo = ImGui::GetIO();
            const CGSize oBounds = m_pMetalView.bounds.size;
            if (oBounds.width > 0.0 && oBounds.height > 0.0)
            {
              rIo.DisplaySize = ImVec2((float)oBounds.width, (float)oBounds.height);
              if (m_uTargetWidth > 0 && m_uTargetHeight > 0)
              {
                rIo.DisplayFramebufferScale = ImVec2(
                    (float)m_uTargetWidth / rIo.DisplaySize.x,
                    (float)m_uTargetHeight / rIo.DisplaySize.y);
              }
              else
              {
#if !TARGET_OS_IPHONE
                CGFloat fScale = m_pMetalView.window ? m_pMetalView.window.backingScaleFactor : 1.0;
#else
                CGFloat fScale = m_pMetalView.contentScaleFactor;
#endif
                if (fScale <= 0.0)
                  fScale = 1.0;
                rIo.DisplayFramebufferScale = ImVec2((float)fScale, (float)fScale);
              }
            }
          }
        }
#endif
      }

      void RenderImGuiDrawData(void *pDrawData) override
      {
#if ENGINEV4_ENABLE_IMGUI
        if (!m_bImGuiInitialized || !m_bRecording || !m_bScene3DActive || !m_pActiveCommandBuffer ||
            !m_pActiveEncoder || !pDrawData)
          return;
        @autoreleasepool
        {
          ImGui_ImplMetal_RenderDrawData(static_cast<ImDrawData *>(pDrawData), m_pActiveCommandBuffer,
                                         m_pActiveEncoder);
        }
#else
        (void)pDrawData;
#endif
      }

      void BindPipeline3D(Pipeline3D oPipeline) override
      {
        if (!m_bScene3DActive)
          return;
        auto it = m_dctPipelines3D.find(oPipeline.id);
        if (it == m_dctPipelines3D.end())
          return;
        [m_pActiveEncoder setRenderPipelineState:it->second.pPipeline];
        [m_pActiveEncoder setDepthStencilState:it->second.pDepthState];
        [m_pActiveEncoder setCullMode:it->second.eCull];
        [m_pActiveEncoder setFrontFacingWinding:MTLWindingCounterClockwise];
        [m_pActiveEncoder setTriangleFillMode:it->second.bWireframe ? MTLTriangleFillModeLines
                                                                    : MTLTriangleFillModeFill];
        [m_pActiveEncoder setDepthBias:it->second.fDepthBiasConstant
                            slopeScale:it->second.fDepthBiasSlope
                                 clamp:it->second.fDepthBiasClamp];
        m_uBoundPipeline3D = oPipeline.id;
      }

      void BindStorageBuffer(std::uint32_t uSlot, const BufferRange &oRange) override
      {
        if (!m_bScene3DActive || uSlot >= kMaxStorageSlots)
          return;
        auto it = m_dctBuffers.find(oRange.buffer.id);
        if (it == m_dctBuffers.end() || it->second.eUsage != BufferUsage::Storage || oRange.offset >= it->second.uSize)
          return;
        [m_pActiveEncoder setVertexBuffer:it->second.pBuffer offset:oRange.offset atIndex:kStorageBufferBaseIndex + uSlot];
        [m_pActiveEncoder setFragmentBuffer:it->second.pBuffer
                                     offset:oRange.offset
                                    atIndex:kStorageBufferBaseIndex + uSlot];
      }

      void BindTexture3D(std::uint32_t uSlot, Texture oTexture) override
      {
        if (!m_bScene3DActive || !m_pActiveEncoder || !oTexture)
          return;
        auto it = m_dctTextures.find(oTexture.id);
        if (it == m_dctTextures.end() || !it->second.pTexture)
          return;
        [m_pActiveEncoder setFragmentTexture:it->second.pTexture atIndex:uSlot];
        if (it->second.pSampler)
          [m_pActiveEncoder setFragmentSamplerState:it->second.pSampler atIndex:uSlot];
      }

      void SetPushConstants(const void *pData, std::uint32_t uSize) override
      {
        if (!m_bScene3DActive || !pData || uSize == 0 || uSize > kMaxPushConstantBytes || (uSize & 3u) != 0)
          return;
        [m_pActiveEncoder setVertexBytes:pData length:uSize atIndex:kPushConstantIndex];
        [m_pActiveEncoder setFragmentBytes:pData length:uSize atIndex:kPushConstantIndex];
      }

      void Draw(const DrawDesc &oDesc) override
      {
        if (!m_bScene3DActive || !m_uBoundPipeline3D || oDesc.vertexCount == 0 || oDesc.instanceCount == 0)
          return;
        auto oPipelineIt = m_dctPipelines3D.find(m_uBoundPipeline3D);
        if (oPipelineIt == m_dctPipelines3D.end())
          return;
        if (oDesc.vertices.buffer.id == 0)
        {
          [m_pActiveEncoder drawPrimitives:oPipelineIt->second.ePrimitiveType
                               vertexStart:oDesc.firstVertex
                               vertexCount:oDesc.vertexCount
                             instanceCount:oDesc.instanceCount];
          return;
        }
        auto oVertexIt = m_dctBuffers.find(oDesc.vertices.buffer.id);
        if (oVertexIt == m_dctBuffers.end() || oVertexIt->second.eUsage != BufferUsage::Vertex ||
            oDesc.vertices.offset >= oVertexIt->second.uSize)
          return;
        [m_pActiveEncoder setVertexBuffer:oVertexIt->second.pBuffer offset:oDesc.vertices.offset atIndex:0];
        [m_pActiveEncoder drawPrimitives:oPipelineIt->second.ePrimitiveType
                             vertexStart:oDesc.firstVertex
                             vertexCount:oDesc.vertexCount
                           instanceCount:oDesc.instanceCount];
      }

      void DrawIndexed(const DrawIndexedDesc &oDesc) override
      {
        if (!m_bScene3DActive || !m_uBoundPipeline3D || oDesc.indexCount == 0 || oDesc.instanceCount == 0)
          return;
        auto oPipelineIt = m_dctPipelines3D.find(m_uBoundPipeline3D);
        auto oVertexIt = m_dctBuffers.find(oDesc.vertices.buffer.id);
        auto oIndexIt = m_dctBuffers.find(oDesc.indices.buffer.id);
        if (oPipelineIt == m_dctPipelines3D.end() || oVertexIt == m_dctBuffers.end() ||
            oIndexIt == m_dctBuffers.end() || oVertexIt->second.eUsage != BufferUsage::Vertex ||
            oIndexIt->second.eUsage != BufferUsage::Index || oDesc.vertices.offset >= oVertexIt->second.uSize ||
            oDesc.indices.offset >= oIndexIt->second.uSize)
          return;
        const uint32_t uIndexBytes = oDesc.indexType == IndexType::U16 ? 2u : 4u;
        if ((uint64_t)oDesc.indices.offset + (uint64_t)oDesc.indexCount * uIndexBytes > oIndexIt->second.uSize)
        {
          std::cerr << "[Metal] DrawIndexed index range exceeds the index buffer\n";
          return;
        }
        [m_pActiveEncoder setVertexBuffer:oVertexIt->second.pBuffer offset:oDesc.vertices.offset atIndex:0];
        [m_pActiveEncoder drawIndexedPrimitives:oPipelineIt->second.ePrimitiveType
                                     indexCount:oDesc.indexCount
                                      indexType:oDesc.indexType == IndexType::U16 ? MTLIndexTypeUInt16
                                                                                  : MTLIndexTypeUInt32
                                    indexBuffer:oIndexIt->second.pBuffer
                              indexBufferOffset:oDesc.indices.offset
                                  instanceCount:oDesc.instanceCount
                                     baseVertex:oDesc.baseVertex
                                   baseInstance:0];
      }

      bool SupportsBindless() const override
      {
        return m_bBindlessReady;
      }

      std::uint32_t GetBindlessTextureCapacity() const override
      {
        return m_bBindlessReady ? m_oBindlessAllocator.Capacity() : 0u;
      }

      std::uint32_t GetBindlessTextureIndex(Texture oTexture) const override
      {
        if (!m_bBindlessReady || !oTexture)
          return kInvalidBindlessIndex;
        auto it = m_dctTextures.find(oTexture.id);
        return it != m_dctTextures.end() ? it->second.uBindlessIndex : kInvalidBindlessIndex;
      }

    private:
      static constexpr uint32_t kFrames = 2;
      static constexpr size_t kMaxBatchVertices = 131072;
      static constexpr size_t kVertexBufferBytes = sizeof(Vertex) * kMaxBatchVertices;
      static constexpr MTLPixelFormat kScreenPixelFormat = MTLPixelFormatBGRA8Unorm;
      static constexpr MTLPixelFormat kTargetPixelFormat = MTLPixelFormatRGBA8Unorm;

      WindowDesc m_oWindowDesc{};
#if TARGET_OS_IPHONE
      UIView *m_pMetalView = nil;
      std::array<TouchPoint, kMaxTouches> m_aoIOSTouches{};
#else
      NSWindow *m_pWindow = nil;
      EngineV4MetalView *m_pMetalView = nil;
      EngineV4WindowDelegate *m_pWindowDelegate = nil;
#endif
      CAMetalLayer *m_pMetalLayer = nil;
      id<MTLDevice> m_pDevice = nil;
      id<MTLCommandQueue> m_pCommandQueue = nil;
      id<CAMetalDrawable> m_pCurrentDrawable = nil;
      id<MTLCommandBuffer> m_pActiveCommandBuffer = nil;
      id<MTLRenderCommandEncoder> m_pActiveEncoder = nil;

      std::array<id<MTLRenderPipelineState>, 3> m_apScreenPipelines{};
      std::array<id<MTLRenderPipelineState>, 3> m_apTargetPipelines{};
      id<MTLRenderPipelineState> m_pTrianglePipeline = nil;

      id<MTLBuffer> m_apVertexBuffers[kFrames]{};
      void *m_apVertexMapped[kFrames]{};
      id<MTLBuffer> m_pRenderTargetVertexBuffer = nil;
      void *m_pRenderTargetVertexMapped = nullptr;

      dispatch_semaphore_t m_pFrameSemaphore = nil;
      dispatch_semaphore_t m_pRenderTargetSemaphore = nil;
      uint64_t m_uScreenSubmitSerial = 0;
      std::atomic<uint64_t> m_uCompletedScreenSerial{0};
      uint64_t m_uRtSubmitSerial = 0;
      std::atomic<uint64_t> m_uCompletedRtSerial{0};
      std::deque<DeferredDelete> m_dqDeferredDeletes;

      uint32_t m_uFrame = 0;
      uint32_t m_uTargetWidth = 0;
      uint32_t m_uTargetHeight = 0;
      size_t m_uVertexCount = 0;
      size_t m_uBufferOffset = 0;
      uint64_t m_uNextTexture = 0;
      uint64_t m_uNextShader = 0;
      uint64_t m_uActiveShader = 0;
      uint64_t m_uBatchTexture = 0;
      uint64_t m_uActiveRenderTarget = 0;
      Texture m_oWhiteTexture{};
      Texture m_oFontTexture{};
      BlendMode m_eBlendMode = BlendMode::Alpha;

      std::vector<Vertex> m_vctVertices;
      std::vector<Rect> m_vctScissors;
      std::unordered_map<uint64_t, TextureResource> m_dctTextures;
      std::unordered_map<uint64_t, ShaderResource> m_dctShaders;

      std::array<bool, (size_t)Key::Count> m_abKeyDown{};
      std::array<bool, (size_t)Key::Count> m_abKeyPrevious{};
      std::array<bool, (size_t)MouseButton::Count> m_abMouseDown{};
      std::array<bool, (size_t)MouseButton::Count> m_abMousePrevious{};
      std::deque<int> m_dqCharQueue;
      Vec2 m_v2MousePos{};
      mutable std::string m_sClipboardCache;

      std::chrono::steady_clock::time_point m_oStarted{};
      std::chrono::steady_clock::time_point m_oLastFrame{};
      std::chrono::steady_clock::time_point m_oCpuFrameStart{};
      unsigned int m_uTargetFps = 0;
      float m_fFrameTime = 1.0f / 60.0f;
      float m_fCpuFrameTimeMs = 0.0f;
      std::atomic<float> m_oGpuFrameTimeMs{0.0f};
      bool m_bReady = false;
      bool m_bRecording = false;
      bool m_bRenderTargetRecording = false;
      bool m_bFrameSemaphoreHeld = false;
      bool m_bRtSemaphoreHeld = false;
      bool m_bTargetFlip = false;
      bool m_bShouldClose = false;

      // 3D RHI state (F0-03) and bindless Argument Buffers (F0-04).
      static constexpr MTLPixelFormat kDepthPixelFormat = MTLPixelFormatDepth32Float;
      static constexpr uint32_t kMaxStorageSlots = kMaxStorageBufferSlots;
      static constexpr uint32_t kStorageBufferBaseIndex = 1;
      static constexpr uint32_t kPushConstantIndex = 8;
      static constexpr uint32_t kBindlessBufferIndex = 9;
      static constexpr uint32_t kMaxPushConstantBytes = 128;
      id<MTLTexture> m_apDepthTextures[kFrames]{};
      id<MTLArgumentEncoder> m_pBindlessEncoder = nil;
      id<MTLBuffer> m_pBindlessBuffer = nil;
      NSUInteger m_uBindlessEntryStride = 0;
      CBindlessSlotAllocator m_oBindlessAllocator{};
      std::vector<id<MTLResource>> m_vctBindlessResidency;
      bool m_bBindlessReady = false;
      std::unordered_map<uint64_t, BufferResource> m_dctBuffers;
      std::unordered_map<uint64_t, Pipeline3DResource> m_dctPipelines3D;
      uint64_t m_uNextBuffer = 0;
      uint64_t m_uNextPipeline3D = 0;
      uint64_t m_uBoundPipeline3D = 0;
      id<MTLTexture> m_pActivePassColorTexture = nil;
      id<MTLTexture> m_pActivePassDepthTexture = nil;
      SRhiBarrierStats m_oBarrierStats{};
      bool m_bScene3DActive = false;
      bool m_bImGuiInitialized = false;
      bool m_bImGuiOsxInitialized = false;

      void DestroyPipeline3DResource(Pipeline3DResource &oResource)
      {
        if (oResource.pPipeline)
          ENGINEV4_RELEASE(oResource.pPipeline);
        if (oResource.pDepthState)
          ENGINEV4_RELEASE(oResource.pDepthState);
        oResource = {};
      }

      // Builds (once) the 2D batcher pipelines of a user shader.
      bool EnsureShaderPipelines(ShaderResource &oShader)
      {
        if (oShader.apPipelines[0])
          return true;
        if (!oShader.pVertexFn || !oShader.pFragmentFn)
          return false;
        try
        {
          for (int iBlend = 0; iBlend < 3; ++iBlend)
          {
            oShader.apPipelines[iBlend] = CreateGraphicsPipeline(oShader.pVertexFn, oShader.pFragmentFn,
                                                                 kScreenPixelFormat, true, (BlendMode)iBlend);
            oShader.apTargetPipelines[iBlend] = CreateGraphicsPipeline(oShader.pVertexFn, oShader.pFragmentFn,
                                                                       kTargetPixelFormat, true, (BlendMode)iBlend);
          }
          return true;
        }
        catch (const std::exception &oError)
        {
          for (auto &pPipeline : oShader.apPipelines)
          {
            if (pPipeline)
              ENGINEV4_RELEASE(pPipeline);
            pPipeline = nil;
          }
          for (auto &pPipeline : oShader.apTargetPipelines)
          {
            if (pPipeline)
              ENGINEV4_RELEASE(pPipeline);
            pPipeline = nil;
          }
          std::cerr << "[Metal] Shader pipeline error: " << oError.what() << '\n';
          return false;
        }
      }

      void BeginFrame3D()
      {
        m_bScene3DActive = false;
        m_uBoundPipeline3D = 0;
        // The frame semaphore was acquired: this slot's ring regions are no longer read by the GPU.
        for (auto &oPair : m_dctBuffers)
          if (oPair.second.bRing)
            oPair.second.oAllocator.BeginFrame(m_uFrame);
      }

      void EnsureDepthTexture(uint32_t uFrame)
      {
        if (m_apDepthTextures[uFrame] && m_apDepthTextures[uFrame].width == m_uTargetWidth &&
            m_apDepthTextures[uFrame].height == m_uTargetHeight)
          return;
        if (m_apDepthTextures[uFrame])
        {
          ENGINEV4_RELEASE(m_apDepthTextures[uFrame]);
          m_apDepthTextures[uFrame] = nil;
        }
        MTLTextureDescriptor *pDesc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kDepthPixelFormat
                                                                                         width:m_uTargetWidth
                                                                                        height:m_uTargetHeight
                                                                                     mipmapped:NO];
        pDesc.usage = MTLTextureUsageRenderTarget;
        pDesc.storageMode = MTLStorageModePrivate;
        m_apDepthTextures[uFrame] = [m_pDevice newTextureWithDescriptor:pDesc];
        if (!m_apDepthTextures[uFrame])
          throw std::runtime_error("Failed to allocate Metal depth texture");
      }

      // Ends the current encoder and starts a new one on the same command buffer.
      void ReplaceActiveEncoder(MTLRenderPassDescriptor *pPassDesc)
      {
        if (m_pActiveEncoder)
        {
          [m_pActiveEncoder endEncoding];
          ENGINEV4_RELEASE(m_pActiveEncoder);
          m_pActiveEncoder = nil;
        }
        id<MTLRenderCommandEncoder> pEncoder = [m_pActiveCommandBuffer renderCommandEncoderWithDescriptor:pPassDesc];
        if (!pEncoder)
          throw std::runtime_error("Failed to create MTLRenderCommandEncoder");
        m_pActiveEncoder = ENGINEV4_RETAIN(pEncoder);
      }

      void CreateBindlessResources()
      {
        m_bBindlessReady = false;
        if (@available(macOS 10.13, iOS 11.0, *))
        {
          if (m_pDevice.argumentBuffersSupport != MTLArgumentBuffersTier2)
            return;
          MTLArgumentDescriptor *pTexDesc = [MTLArgumentDescriptor argumentDescriptor];
          pTexDesc.dataType = MTLDataTypeTexture;
          pTexDesc.textureType = MTLTextureType2D;
          pTexDesc.index = 0;
          pTexDesc.access = MTLArgumentAccessReadOnly;

          MTLArgumentDescriptor *pSmpDesc = [MTLArgumentDescriptor argumentDescriptor];
          pSmpDesc.dataType = MTLDataTypeSampler;
          pSmpDesc.index = 1;
          pSmpDesc.access = MTLArgumentAccessReadOnly;

          m_pBindlessEncoder = [m_pDevice newArgumentEncoderWithArguments:@[pTexDesc, pSmpDesc]];
          if (!m_pBindlessEncoder)
            return;
          const NSUInteger uAlign = std::max<NSUInteger>(1u, [m_pBindlessEncoder alignment]);
          m_uBindlessEntryStride = (([m_pBindlessEncoder encodedLength] + uAlign - 1u) / uAlign) * uAlign;
          const NSUInteger uTotalBytes = m_uBindlessEntryStride * (NSUInteger)kMaxBindlessTextures;
          m_pBindlessBuffer = [m_pDevice newBufferWithLength:uTotalBytes options:MTLResourceStorageModeShared];
          if (!m_pBindlessBuffer)
          {
            ENGINEV4_RELEASE(m_pBindlessEncoder);
            m_pBindlessEncoder = nil;
            m_uBindlessEntryStride = 0;
            return;
          }
          std::memset([m_pBindlessBuffer contents], 0, uTotalBytes);
          if (!m_oBindlessAllocator.Initialize(kMaxBindlessTextures))
          {
            DestroyBindlessResources();
            return;
          }
          m_bBindlessReady = true;
        }
      }

      void DestroyBindlessResources()
      {
        m_bBindlessReady = false;
        m_oBindlessAllocator.Reset();
        m_vctBindlessResidency.clear();
        m_uBindlessEntryStride = 0;
        if (m_pBindlessBuffer)
        {
          ENGINEV4_RELEASE(m_pBindlessBuffer);
          m_pBindlessBuffer = nil;
        }
        if (m_pBindlessEncoder)
        {
          ENGINEV4_RELEASE(m_pBindlessEncoder);
          m_pBindlessEncoder = nil;
        }
      }

      void WriteBindlessTexture(uint32_t uIndex, id<MTLTexture> pTexture, id<MTLSamplerState> pSampler)
      {
        if (!m_bBindlessReady || !m_pBindlessEncoder || !m_pBindlessBuffer ||
            uIndex >= m_oBindlessAllocator.Capacity())
          return;
        [m_pBindlessEncoder setArgumentBuffer:m_pBindlessBuffer
                                       offset:(NSUInteger)uIndex * m_uBindlessEntryStride];
        [m_pBindlessEncoder setTexture:pTexture atIndex:0];
        [m_pBindlessEncoder setSamplerState:pSampler atIndex:1];
      }

      void RegisterBindlessTexture(TextureResource &oResource)
      {
        if (!m_bBindlessReady || oResource.uBindlessIndex != kInvalidBindlessIndex)
          return;
        const uint32_t uIndex = m_oBindlessAllocator.Allocate();
        if (uIndex == kInvalidBindlessIndex)
        {
          std::cerr << "[Metal] Bindless texture table is full (" << m_oBindlessAllocator.Capacity() << ")\n";
          return;
        }
        oResource.uBindlessIndex = uIndex;
        WriteBindlessTexture(uIndex, oResource.pTexture, oResource.pSampler);
      }

      void BindBindlessTable()
      {
        if (!m_bBindlessReady || !m_pBindlessBuffer || !m_pActiveEncoder)
          return;
        [m_pActiveEncoder setVertexBuffer:m_pBindlessBuffer offset:0 atIndex:kBindlessBufferIndex];
        [m_pActiveEncoder setFragmentBuffer:m_pBindlessBuffer offset:0 atIndex:kBindlessBufferIndex];
        m_vctBindlessResidency.clear();
        m_vctBindlessResidency.reserve(m_dctTextures.size());
        for (const auto &oPair : m_dctTextures)
        {
          if (oPair.second.uBindlessIndex != kInvalidBindlessIndex && oPair.second.pTexture &&
              oPair.second.pTexture != m_pActivePassColorTexture &&
              oPair.second.pTexture != m_pActivePassDepthTexture)
            m_vctBindlessResidency.push_back(oPair.second.pTexture);
        }
        if (!m_vctBindlessResidency.empty())
        {
          if (@available(macOS 10.15, iOS 13.0, *))
          {
            [m_pActiveEncoder useResources:m_vctBindlessResidency.data()
                                     count:m_vctBindlessResidency.size()
                                     usage:MTLResourceUsageRead
                                    stages:MTLRenderStageVertex | MTLRenderStageFragment];
          }
          else
          {
            [m_pActiveEncoder useResources:m_vctBindlessResidency.data()
                                     count:m_vctBindlessResidency.size()
                                     usage:MTLResourceUsageRead];
          }
        }
      }

      void Destroy3DResources()
      {
        m_bScene3DActive = false;
        m_uBoundPipeline3D = 0;
        m_pActivePassColorTexture = nil;
        m_pActivePassDepthTexture = nil;
        m_oBarrierStats = {};
        for (auto &oPair : m_dctPipelines3D)
          DestroyPipeline3DResource(oPair.second);
        m_dctPipelines3D.clear();
        for (auto &oPair : m_dctBuffers)
        {
          if (oPair.second.pBuffer)
            ENGINEV4_RELEASE(oPair.second.pBuffer);
          oPair.second.pBuffer = nil;
        }
        m_dctBuffers.clear();
        for (uint32_t uIndex = 0; uIndex < kFrames; ++uIndex)
        {
          if (m_apDepthTextures[uIndex])
          {
            ENGINEV4_RELEASE(m_apDepthTextures[uIndex]);
            m_apDepthTextures[uIndex] = nil;
          }
        }
        DestroyBindlessResources();
      }

      static void UpdateAtomicMax(std::atomic<uint64_t> &oTarget, uint64_t uValue)
      {
        uint64_t uCurrent = oTarget.load(std::memory_order_relaxed);
        while (uCurrent < uValue &&
               !oTarget.compare_exchange_weak(uCurrent, uValue, std::memory_order_release, std::memory_order_relaxed))
        {
        }
      }

      void CreateSync()
      {
        m_pFrameSemaphore = dispatch_semaphore_create(kFrames);
        m_pRenderTargetSemaphore = dispatch_semaphore_create(1);
        if (!m_pFrameSemaphore || !m_pRenderTargetSemaphore)
          throw std::runtime_error("Failed to create Metal dispatch semaphores");
      }

      void CreateVertexBuffers()
      {
        for (uint32_t uIndex = 0; uIndex < kFrames; ++uIndex)
        {
          m_apVertexBuffers[uIndex] = [m_pDevice newBufferWithLength:kVertexBufferBytes
                                                            options:MTLResourceStorageModeShared];
          if (!m_apVertexBuffers[uIndex])
            throw std::runtime_error("Failed to allocate Metal frame vertex buffer");
          m_apVertexMapped[uIndex] = [m_apVertexBuffers[uIndex] contents];
        }
        m_pRenderTargetVertexBuffer = [m_pDevice newBufferWithLength:kVertexBufferBytes
                                                             options:MTLResourceStorageModeShared];
        if (!m_pRenderTargetVertexBuffer)
          throw std::runtime_error("Failed to allocate Metal render-target vertex buffer");
        m_pRenderTargetVertexMapped = [m_pRenderTargetVertexBuffer contents];
      }

      id<MTLLibrary> CompileMetalSource(const std::string &sSource, const char *pLabel)
      {
        NSError *pError = nil;
        NSString *pCode = [NSString stringWithUTF8String:sSource.c_str()];
        MTLCompileOptions *pOptions = [[MTLCompileOptions alloc] init];
        pOptions.preprocessorMacros = @{@"ENGINEV4_BINDLESS" : (m_bBindlessReady ? @1 : @0)};
        id<MTLLibrary> pLibrary = [m_pDevice newLibraryWithSource:pCode options:pOptions error:&pError];
        ENGINEV4_RELEASE(pOptions);
        if (!pLibrary)
        {
          const char *pReason = pError ? [[pError localizedDescription] UTF8String] : "unknown MSL compile error";
          throw std::runtime_error(std::string("Failed to compile Metal shader ") + pLabel + ": " + pReason);
        }
        return pLibrary;
      }

      id<MTLLibrary> LoadMetalLibrary(const std::string &sPath)
      {
        std::vector<char> vctBytes;
        if (!TryReadFileBytes(sPath, vctBytes))
          throw std::runtime_error("Cannot open Metal shader file: " + sPath);

        if (vctBytes.size() >= 4 && std::memcmp(vctBytes.data(), "MTLB", 4) == 0)
        {
          NSError *pError = nil;
          dispatch_data_t pData =
              dispatch_data_create(vctBytes.data(), vctBytes.size(), nil, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
          id<MTLLibrary> pLibrary = [m_pDevice newLibraryWithData:pData error:&pError];
          ENGINEV4_DISPATCH_RELEASE(pData);
          if (!pLibrary)
          {
            const char *pReason = pError ? [[pError localizedDescription] UTF8String] : "invalid metallib";
            throw std::runtime_error(std::string("Failed to load metallib ") + sPath + ": " + pReason);
          }
          return pLibrary;
        }

        const std::string sSource(vctBytes.begin(), vctBytes.end());
        return CompileMetalSource(sSource, sPath.c_str());
      }

      id<MTLFunction> FindShaderFunction(id<MTLLibrary> pLibrary, MTLFunctionType eType,
                                         std::initializer_list<const char *> lstPreferredNames)
      {
        for (const char *pName : lstPreferredNames)
        {
          id<MTLFunction> pFunction = [pLibrary newFunctionWithName:[NSString stringWithUTF8String:pName]];
          if (pFunction)
          {
            if (pFunction.functionType == eType)
              return pFunction;
            ENGINEV4_RELEASE(pFunction);
          }
        }
        for (NSString *pName in [pLibrary functionNames])
        {
          id<MTLFunction> pFunction = [pLibrary newFunctionWithName:pName];
          if (pFunction)
          {
            if (pFunction.functionType == eType)
              return pFunction;
            ENGINEV4_RELEASE(pFunction);
          }
        }
        throw std::runtime_error("Metal library does not contain a matching entry point");
      }

      id<MTLRenderPipelineState> CreateGraphicsPipeline(id<MTLFunction> pVertexFn, id<MTLFunction> pFragmentFn,
                                                        MTLPixelFormat ePixelFormat, bool bVertexInput,
                                                        BlendMode eBlendMode)
      {
        MTLRenderPipelineDescriptor *pDesc = [[MTLRenderPipelineDescriptor alloc] init];
        pDesc.vertexFunction = pVertexFn;
        pDesc.fragmentFunction = pFragmentFn;

        if (bVertexInput)
        {
          MTLVertexDescriptor *pVertexDesc = [MTLVertexDescriptor vertexDescriptor];
          pVertexDesc.attributes[0].format = MTLVertexFormatFloat2;
          pVertexDesc.attributes[0].offset = offsetof(Vertex, x);
          pVertexDesc.attributes[0].bufferIndex = 0;

          pVertexDesc.attributes[1].format = MTLVertexFormatFloat2;
          pVertexDesc.attributes[1].offset = offsetof(Vertex, u);
          pVertexDesc.attributes[1].bufferIndex = 0;

          pVertexDesc.attributes[2].format = MTLVertexFormatFloat4;
          pVertexDesc.attributes[2].offset = offsetof(Vertex, r);
          pVertexDesc.attributes[2].bufferIndex = 0;

          pVertexDesc.layouts[0].stride = sizeof(Vertex);
          pVertexDesc.layouts[0].stepRate = 1;
          pVertexDesc.layouts[0].stepFunction = MTLVertexStepFunctionPerVertex;
          pDesc.vertexDescriptor = pVertexDesc;
        }

        MTLRenderPipelineColorAttachmentDescriptor *pColor = pDesc.colorAttachments[0];
        pColor.pixelFormat = ePixelFormat;
        pColor.writeMask = MTLColorWriteMaskAll;
        if (eBlendMode != BlendMode::Opaque)
        {
          pColor.blendingEnabled = YES;
          pColor.rgbBlendOperation = MTLBlendOperationAdd;
          pColor.alphaBlendOperation = MTLBlendOperationAdd;
          pColor.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
          pColor.destinationRGBBlendFactor =
              eBlendMode == BlendMode::Additive ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
          pColor.sourceAlphaBlendFactor = MTLBlendFactorOne;
          pColor.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        }

        NSError *pError = nil;
        id<MTLRenderPipelineState> pPipeline = [m_pDevice newRenderPipelineStateWithDescriptor:pDesc error:&pError];
        ENGINEV4_RELEASE(pDesc);
        if (!pPipeline)
        {
          const char *pReason = pError ? [[pError localizedDescription] UTF8String] : "pipeline creation failed";
          throw std::runtime_error(std::string("Failed to create Metal render pipeline: ") + pReason);
        }
        return pPipeline;
      }

      void CreatePipelines()
      {
        std::vector<char> vctSpriteBytes;
        id<MTLLibrary> pSpriteLib = TryReadFileBytes("assets/shaders/sprite.metal", vctSpriteBytes)
                                        ? CompileMetalSource(std::string(vctSpriteBytes.begin(), vctSpriteBytes.end()),
                                                             "assets/shaders/sprite.metal")
                                        : CompileMetalSource(kFallbackSpriteMetalSource, "embedded sprite.metal");
        id<MTLFunction> pSpriteVert = nil;
        id<MTLFunction> pSpriteFrag = nil;
        try
        {
          pSpriteVert = FindShaderFunction(pSpriteLib, MTLFunctionTypeVertex, {"SpriteVertexMain"});
          pSpriteFrag = FindShaderFunction(pSpriteLib, MTLFunctionTypeFragment, {"SpriteFragmentMain"});
          for (int iBlend = 0; iBlend < 3; ++iBlend)
          {
            m_apScreenPipelines[iBlend] =
                CreateGraphicsPipeline(pSpriteVert, pSpriteFrag, kScreenPixelFormat, true, (BlendMode)iBlend);
            m_apTargetPipelines[iBlend] =
                CreateGraphicsPipeline(pSpriteVert, pSpriteFrag, kTargetPixelFormat, true, (BlendMode)iBlend);
          }
          ENGINEV4_RELEASE(pSpriteVert);
          ENGINEV4_RELEASE(pSpriteFrag);
          ENGINEV4_RELEASE(pSpriteLib);
        }
        catch (...)
        {
          if (pSpriteVert)
            ENGINEV4_RELEASE(pSpriteVert);
          if (pSpriteFrag)
            ENGINEV4_RELEASE(pSpriteFrag);
          ENGINEV4_RELEASE(pSpriteLib);
          throw;
        }

        std::vector<char> vctTriangleBytes;
        id<MTLLibrary> pTriangleLib =
            TryReadFileBytes("assets/shaders/triangle.metal", vctTriangleBytes)
                ? CompileMetalSource(std::string(vctTriangleBytes.begin(), vctTriangleBytes.end()),
                                     "assets/shaders/triangle.metal")
                : CompileMetalSource(kFallbackTriangleMetalSource, "embedded triangle.metal");
        id<MTLFunction> pTriangleVert = nil;
        id<MTLFunction> pTriangleFrag = nil;
        try
        {
          pTriangleVert = FindShaderFunction(pTriangleLib, MTLFunctionTypeVertex, {"TriangleVertexMain"});
          pTriangleFrag = FindShaderFunction(pTriangleLib, MTLFunctionTypeFragment, {"TriangleFragmentMain"});
          m_pTrianglePipeline =
              CreateGraphicsPipeline(pTriangleVert, pTriangleFrag, kScreenPixelFormat, false, BlendMode::Opaque);
          ENGINEV4_RELEASE(pTriangleVert);
          ENGINEV4_RELEASE(pTriangleFrag);
          ENGINEV4_RELEASE(pTriangleLib);
        }
        catch (...)
        {
          if (pTriangleVert)
            ENGINEV4_RELEASE(pTriangleVert);
          if (pTriangleFrag)
            ENGINEV4_RELEASE(pTriangleFrag);
          ENGINEV4_RELEASE(pTriangleLib);
          throw;
        }
      }

      id<MTLSamplerState> CreateSampler(Filter eFilter, bool bMipmapped = false, bool bRepeatAddress = false)
      {
        MTLSamplerDescriptor *pDesc = [[MTLSamplerDescriptor alloc] init];
        pDesc.minFilter = eFilter == Filter::Nearest ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        pDesc.magFilter = pDesc.minFilter;
        pDesc.mipFilter = bMipmapped ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNotMipmapped;
        const MTLSamplerAddressMode eAddr =
            bRepeatAddress ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        pDesc.sAddressMode = eAddr;
        pDesc.tAddressMode = eAddr;
        pDesc.rAddressMode = eAddr;
        if (@available(macOS 10.13, iOS 11.0, *))
        {
          if (m_pDevice.argumentBuffersSupport != MTLArgumentBuffersTier1 || m_bBindlessReady)
            pDesc.supportArgumentBuffers = YES;
        }
        id<MTLSamplerState> pSampler = [m_pDevice newSamplerStateWithDescriptor:pDesc];
        ENGINEV4_RELEASE(pDesc);
        if (!pSampler)
          throw std::runtime_error("Failed to create MTLSamplerState");
        return pSampler;
      }

      void CreateWhiteTexture()
      {
        ImageData oPixel{1, 1, {255, 255, 255, 255}};
        m_oWhiteTexture = CreateTexture(oPixel);
      }

      void CreateDefaultFontTexture()
      {
        m_oFontTexture = CreateTexture(BuildDefaultFontAtlasImage());
        SetTextureFilter(m_oFontTexture, Filter::Nearest);
      }

      void DestroyTextureResource(TextureResource &oResource)
      {
        if (oResource.uBindlessIndex != kInvalidBindlessIndex)
        {
          WriteBindlessTexture(oResource.uBindlessIndex, nil, nil);
          m_oBindlessAllocator.Free(oResource.uBindlessIndex);
          oResource.uBindlessIndex = kInvalidBindlessIndex;
        }
        if (oResource.pSampler)
          ENGINEV4_RELEASE(oResource.pSampler);
        if (oResource.pTexture)
          ENGINEV4_RELEASE(oResource.pTexture);
        oResource = {};
      }

      void DestroyShaderResource(ShaderResource &oResource)
      {
        for (auto &pPipeline : oResource.apPipelines)
          if (pPipeline)
            ENGINEV4_RELEASE(pPipeline);
        for (auto &pPipeline : oResource.apTargetPipelines)
          if (pPipeline)
            ENGINEV4_RELEASE(pPipeline);
        if (oResource.pVertexFn)
          ENGINEV4_RELEASE(oResource.pVertexFn);
        if (oResource.pFragmentFn)
          ENGINEV4_RELEASE(oResource.pFragmentFn);
        if (oResource.pVertexLib)
          ENGINEV4_RELEASE(oResource.pVertexLib);
        if (oResource.pFragmentLib)
          ENGINEV4_RELEASE(oResource.pFragmentLib);
        oResource = {};
      }

      void EnqueueDeferredDelete(DeferredDelete &&oEntry)
      {
        const uint64_t uRetireScreen =
            (m_bRecording && !m_bRenderTargetRecording) ? m_uScreenSubmitSerial + 1 : m_uScreenSubmitSerial;
        const uint64_t uRetireRt = m_bRenderTargetRecording ? m_uRtSubmitSerial + 1 : m_uRtSubmitSerial;
        if (uRetireScreen <= m_uCompletedScreenSerial.load(std::memory_order_acquire) &&
            uRetireRt <= m_uCompletedRtSerial.load(std::memory_order_acquire))
        {
          DestroyShaderResource(oEntry.oShader);
          DestroyTextureResource(oEntry.oTexture);
          return;
        }
        oEntry.uScreenSerial = uRetireScreen;
        oEntry.uRtSerial = uRetireRt;
        m_dqDeferredDeletes.push_back(std::move(oEntry));
      }

      void CollectDeferredDeletes()
      {
        if (m_dqDeferredDeletes.empty())
          return;
        const uint64_t uDoneScreen = m_uCompletedScreenSerial.load(std::memory_order_acquire);
        const uint64_t uDoneRt = m_uCompletedRtSerial.load(std::memory_order_acquire);
        while (!m_dqDeferredDeletes.empty())
        {
          DeferredDelete &oFront = m_dqDeferredDeletes.front();
          if (oFront.uScreenSerial > uDoneScreen || oFront.uRtSerial > uDoneRt)
            break;
          DestroyShaderResource(oFront.oShader);
          DestroyTextureResource(oFront.oTexture);
          m_dqDeferredDeletes.pop_front();
        }
      }

      void FlushAllDeferredDeletes()
      {
        for (DeferredDelete &oEntry : m_dqDeferredDeletes)
        {
          DestroyShaderResource(oEntry.oShader);
          DestroyTextureResource(oEntry.oTexture);
        }
        m_dqDeferredDeletes.clear();
      }

      void GetLogicalExtent(float &fOutWidth, float &fOutHeight) const
      {
        fOutWidth = (float)m_uTargetWidth;
        fOutHeight = (float)m_uTargetHeight;
        if (!m_bRenderTargetRecording && m_pMetalView)
        {
          const float fViewWidth = (float)m_pMetalView.bounds.size.width;
          const float fViewHeight = (float)m_pMetalView.bounds.size.height;
          if (fViewWidth > 0.0f && fViewHeight > 0.0f)
          {
            fOutWidth = fViewWidth;
            fOutHeight = fViewHeight;
          }
        }
      }

      void SetViewportAndScissor()
      {
        const MTLViewport oViewport{0.0, 0.0, (double)m_uTargetWidth, (double)m_uTargetHeight, 0.0, 1.0};
        [m_pActiveEncoder setViewport:oViewport];

        Rect oRect = m_vctScissors.empty() ? Rect{0.0f, 0.0f, (float)m_uTargetWidth, (float)m_uTargetHeight}
                                           : m_vctScissors.back();
        if (!m_vctScissors.empty())
        {
          float fLogicalWidth = 0.0f;
          float fLogicalHeight = 0.0f;
          GetLogicalExtent(fLogicalWidth, fLogicalHeight);
          if (fLogicalWidth > 0.0f && fLogicalHeight > 0.0f)
          {
            const float fScaleX = (float)m_uTargetWidth / fLogicalWidth;
            const float fScaleY = (float)m_uTargetHeight / fLogicalHeight;
            oRect.x *= fScaleX;
            oRect.y *= fScaleY;
            oRect.width *= fScaleX;
            oRect.height *= fScaleY;
          }
        }
        const float fRightEdge = oRect.x + oRect.width;
        const float fBottomEdge = oRect.y + oRect.height;
        if (!std::isfinite(oRect.x) || !std::isfinite(oRect.y) || !std::isfinite(fRightEdge) ||
            !std::isfinite(fBottomEdge))
          oRect = {0.0f, 0.0f, 0.0f, 0.0f};
        const float fMaxX = (float)m_uTargetWidth;
        const float fMaxY = (float)m_uTargetHeight;
        const float fLeft = std::clamp(oRect.x, 0.0f, fMaxX);
        const float fTop = std::clamp(oRect.y, 0.0f, fMaxY);
        const float fClippedRight = std::clamp(oRect.x + oRect.width, fLeft, fMaxX);
        const float fClippedBottom = std::clamp(oRect.y + oRect.height, fTop, fMaxY);
        const NSUInteger uX = (NSUInteger)std::floor(fLeft);
        const NSUInteger uY = (NSUInteger)std::floor(fTop);
        const NSUInteger uRight = (NSUInteger)std::ceil(fClippedRight);
        const NSUInteger uBottom = (NSUInteger)std::ceil(fClippedBottom);
        const MTLScissorRect oScissor{uX, uY, uRight > uX ? (uRight - uX) : 0, uBottom > uY ? (uBottom - uY) : 0};
        [m_pActiveEncoder setScissorRect:oScissor];
      }

      void BindAndDraw(uint64_t uTextureId, const float *afUniforms)
      {
        auto oTexIt = m_dctTextures.find(uTextureId);
        if (oTexIt == m_dctTextures.end())
          oTexIt = m_dctTextures.find(m_oWhiteTexture.id);
        if (oTexIt == m_dctTextures.end())
          return;

        id<MTLRenderPipelineState> pPipeline =
            m_bRenderTargetRecording ? m_apTargetPipelines[(int)m_eBlendMode] : m_apScreenPipelines[(int)m_eBlendMode];
        auto oShaderIt = m_dctShaders.find(m_uActiveShader);
        if (m_uActiveShader && oShaderIt != m_dctShaders.end() && oShaderIt->second.apPipelines[0])
        {
          pPipeline = m_bRenderTargetRecording ? oShaderIt->second.apTargetPipelines[(int)m_eBlendMode]
                                               : oShaderIt->second.apPipelines[(int)m_eBlendMode];
          afUniforms = oShaderIt->second.afUniforms.data();
        }

        [m_pActiveEncoder setRenderPipelineState:pPipeline];
        [m_pActiveEncoder setFragmentTexture:oTexIt->second.pTexture atIndex:0];
        [m_pActiveEncoder setFragmentSamplerState:oTexIt->second.pSampler atIndex:0];

        PushData oPush{};
        GetLogicalExtent(oPush.width, oPush.height);
        oPush.renderTargetFlip = m_bTargetFlip ? 1.0f : 0.0f;
        oPush.time = (float)GetTime();
        if (afUniforms)
          std::memcpy(oPush.user, afUniforms, sizeof(oPush.user));
        [m_pActiveEncoder setVertexBytes:&oPush length:sizeof(oPush) atIndex:1];
        [m_pActiveEncoder setFragmentBytes:&oPush length:sizeof(oPush) atIndex:1];

        id<MTLBuffer> pVertexBuffer =
            m_bRenderTargetRecording ? m_pRenderTargetVertexBuffer : m_apVertexBuffers[m_uFrame];
        [m_pActiveEncoder setVertexBuffer:pVertexBuffer offset:m_uBufferOffset atIndex:0];
        SetViewportAndScissor();
        [m_pActiveEncoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:m_uVertexCount];
      }

      void Flush()
      {
        if (!m_bRecording || m_bScene3DActive || m_vctVertices.empty())
          return;
        if (m_uVertexCount != m_vctVertices.size())
          m_uVertexCount = m_vctVertices.size();

        const size_t uSize = m_vctVertices.size() * sizeof(Vertex);
        if (m_uBufferOffset > kVertexBufferBytes || uSize > kVertexBufferBytes - m_uBufferOffset)
        {
          std::cerr << "[Metal] 2D batch exceeded per-frame vertex buffer capacity; dropping overflow batch\n";
          m_vctVertices.clear();
          m_uVertexCount = 0;
          return;
        }

        void *pVertexData = m_bRenderTargetRecording ? m_pRenderTargetVertexMapped : m_apVertexMapped[m_uFrame];
        std::memcpy(static_cast<char *>(pVertexData) + m_uBufferOffset, m_vctVertices.data(), uSize);

        auto oShaderIt = m_dctShaders.find(m_uActiveShader);
        BindAndDraw(m_uBatchTexture, oShaderIt == m_dctShaders.end() ? nullptr : oShaderIt->second.afUniforms.data());

        m_uBufferOffset += uSize;
        m_vctVertices.clear();
        m_uVertexCount = 0;
      }

      void FlushIfTexture(uint64_t uTextureId)
      {
        if (m_uBatchTexture == uTextureId)
          Flush();
      }

      void AddTriangle(uint64_t uTextureId, Vec2 v2A, Vec2 v2B, Vec2 v2C, Color oColor)
      {
        if (!m_bRecording)
          return;
        if (m_bRenderTargetRecording && uTextureId == m_uActiveRenderTarget)
        {
          std::cerr << "[Metal] Render target cannot be sampled while it is being rendered\n";
          return;
        }
        if (m_uBatchTexture != uTextureId)
        {
          Flush();
          m_uBatchTexture = uTextureId;
        }
        if (m_vctVertices.size() + 3 > kMaxBatchVertices)
          Flush();
        const float fR = oColor.r / 255.0f;
        const float fG = oColor.g / 255.0f;
        const float fB = oColor.b / 255.0f;
        const float fA = oColor.a / 255.0f;
        m_vctVertices.push_back({v2A.x, v2A.y, 0.0f, 0.0f, fR, fG, fB, fA});
        m_vctVertices.push_back({v2B.x, v2B.y, 0.0f, 0.0f, fR, fG, fB, fA});
        m_vctVertices.push_back({v2C.x, v2C.y, 0.0f, 0.0f, fR, fG, fB, fA});
        m_uVertexCount += 3;
      }

      void AddQuad(uint64_t uTextureId, Vec2 v2A, Vec2 v2B, Vec2 v2C, Vec2 v2D, Color oTint, float fU0 = 0.0f,
                   float fV0 = 0.0f, float fU1 = 1.0f, float fV1 = 1.0f)
      {
        if (!m_bRecording)
          return;
        if (m_bRenderTargetRecording && uTextureId == m_uActiveRenderTarget)
        {
          std::cerr << "[Metal] Render target cannot be sampled while it is being rendered\n";
          return;
        }
        if (m_uBatchTexture != uTextureId)
        {
          Flush();
          m_uBatchTexture = uTextureId;
        }
        if (m_vctVertices.size() + 6 > kMaxBatchVertices)
          Flush();
        const float fR = oTint.r / 255.0f;
        const float fG = oTint.g / 255.0f;
        const float fB = oTint.b / 255.0f;
        const float fA = oTint.a / 255.0f;
        const Vertex oVa{v2A.x, v2A.y, fU0, fV0, fR, fG, fB, fA};
        const Vertex oVb{v2B.x, v2B.y, fU1, fV0, fR, fG, fB, fA};
        const Vertex oVc{v2C.x, v2C.y, fU1, fV1, fR, fG, fB, fA};
        const Vertex oVd{v2D.x, v2D.y, fU0, fV1, fR, fG, fB, fA};
        m_vctVertices.insert(m_vctVertices.end(), {oVa, oVb, oVc, oVa, oVc, oVd});
        m_uVertexCount += 6;
      }

      std::array<Vec2, 36> RoundedOutline(Rect oRect, float fRadius)
      {
        std::array<Vec2, 36> av2Points{};
        const Vec2 av2Centers[4] =
        {
          {oRect.x + oRect.width - fRadius, oRect.y + fRadius},
          {oRect.x + oRect.width - fRadius, oRect.y + oRect.height - fRadius},
          {oRect.x + fRadius, oRect.y + oRect.height - fRadius},
          {oRect.x + fRadius, oRect.y + fRadius}
        };
        const float afStarts[4] = {-90.0f, 0.0f, 90.0f, 180.0f};
        size_t uIndex = 0;
        for (int iCorner = 0; iCorner < 4; ++iCorner)
        {
          for (int iStep = 0; iStep <= 8; ++iStep)
          {
            const float fAngle = (afStarts[iCorner] + iStep * 90.0f / 8.0f) * 0.017453292519943295f;
            av2Points[uIndex++] = {av2Centers[iCorner].x + std::cos(fAngle) * fRadius,
                                   av2Centers[iCorner].y + std::sin(fAngle) * fRadius};
          }
        }
        return av2Points;
      }

      size_t UniformSlot(const char *pName) const
      {
        if (pName)
        {
          for (size_t uIndex = 0; uIndex < 7; ++uIndex)
          {
            if (std::string("user") + std::to_string(uIndex) == pName)
              return uIndex * 4;
            if (std::string("userData[") + std::to_string(uIndex) + "]" == pName)
              return uIndex * 4;
          }
          uint32_t uHash = 2166136261u;
          for (const unsigned char *pBytes = reinterpret_cast<const unsigned char *>(pName); *pBytes; ++pBytes)
            uHash = (uHash ^ *pBytes) * 16777619u;
          return (uHash % 7) * 4;
        }
        return 0;
      }

#if TARGET_OS_IPHONE
      void BeginIOSTouchFrame()
      {
        for (TouchPoint &oTouch : m_aoIOSTouches)
        {
          oTouch.pressed = false;
          if (oTouch.released)
            oTouch = {};
        }
      }

      void ApplyIOSTouchEvent(const IOSTouchEvent &oEvent)
      {
        if (oEvent.phase == TouchPhase::Cancelled && oEvent.id < 0)
        {
          for (TouchPoint &oTouch : m_aoIOSTouches)
            if (oTouch.active)
              oTouch.released = true;
          return;
        }
        TouchPoint *pExisting = nullptr;
        TouchPoint *pFree = nullptr;
        for (TouchPoint &oTouch : m_aoIOSTouches)
        {
          if (oTouch.active && oTouch.id == oEvent.id)
          {
            pExisting = &oTouch;
            break;
          }
          if (!oTouch.active && !pFree)
            pFree = &oTouch;
        }
        if (oEvent.phase == TouchPhase::Began)
        {
          TouchPoint *pTarget = pExisting ? pExisting : pFree;
          if (!pTarget)
            return;
          pTarget->id = oEvent.id;
          pTarget->position = oEvent.position;
          pTarget->active = true;
          pTarget->pressed = true;
          pTarget->released = false;
          m_v2MousePos = oEvent.position;
        }
        else if (oEvent.phase == TouchPhase::Moved)
        {
          if (!pExisting)
            return;
          pExisting->position = oEvent.position;
          m_v2MousePos = oEvent.position;
        }
        else if (oEvent.phase == TouchPhase::Ended || oEvent.phase == TouchPhase::Cancelled)
        {
          if (!pExisting)
            return;
          pExisting->position = oEvent.position;
          pExisting->released = true;
          m_v2MousePos = oEvent.position;
        }
      }

      void UpdateIOSDrawableSize()
      {
        if (!m_pMetalView || !m_pMetalLayer)
          return;
        CGFloat fScale = m_pMetalView.contentScaleFactor;
        if (fScale <= 0.0 && m_pMetalView.window && m_pMetalView.window.windowScene)
          fScale = m_pMetalView.window.windowScene.screen.nativeScale;
        else if (fScale <= 0.0 && m_pMetalView.traitCollection.displayScale > 0.0)
          fScale = m_pMetalView.traitCollection.displayScale;
        if (fScale <= 0.0)
          fScale = 1.0;
        m_pMetalLayer.contentsScale = fScale;
        const CGSize oBounds = m_pMetalView.bounds.size;
        const CGSize oNewSize =
            CGSizeMake(std::floor(oBounds.width * fScale + 0.5), std::floor(oBounds.height * fScale + 0.5));
        if (m_pMetalLayer.drawableSize.width != oNewSize.width ||
            m_pMetalLayer.drawableSize.height != oNewSize.height)
          m_pMetalLayer.drawableSize = oNewSize;
      }
#else
      static Key TranslateMacKey(unsigned short uKeyCode)
      {
        switch (uKeyCode)
        {
        case 0x35:
          return Key::Escape;
        case 0x7B:
          return Key::Left;
        case 0x7C:
          return Key::Right;
        case 0x33:
          return Key::Backspace;
        case 0x75:
          return Key::Delete;
        case 0x3B:
        case 0x37:
          return Key::LeftControl;
        case 0x3E:
        case 0x36:
          return Key::RightControl;
        case 0x09:
          return Key::V;
        case 0x0F:
          return Key::R;
        case 0x23:
          return Key::P;
        default:
          return Key::Count;
        }
      }

      void HandleCocoaEvent(NSEvent *pEvent)
      {
#if ENGINEV4_ENABLE_IMGUI
        bool bImGuiBlocksKeyboard = false;
        if (m_bImGuiInitialized && ImGui::GetCurrentContext() != nullptr)
        {
          const ImGuiIO &rIo = ImGui::GetIO();
          bImGuiBlocksKeyboard = rIo.WantCaptureKeyboard || rIo.WantTextInput;
        }
#else
        constexpr bool bImGuiBlocksKeyboard = false;
#endif
        switch (pEvent.type)
        {
        case NSEventTypeKeyDown:
        {
          if (bImGuiBlocksKeyboard)
            break;
          const Key eKey = TranslateMacKey(pEvent.keyCode);
          if (eKey != Key::Count)
            m_abKeyDown[(size_t)eKey] = true;
          const NSEventModifierFlags uMods = pEvent.modifierFlags;
          const bool bHasCommandOrControl =
              (uMods & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) != 0;
          if (!bHasCommandOrControl && pEvent.characters)
          {
            const char *pUtf8 = [pEvent.characters UTF8String];
            if (pUtf8)
            {
              const unsigned char *pBytes = reinterpret_cast<const unsigned char *>(pUtf8);
              while (*pBytes)
              {
                const std::uint32_t uCodepoint = DecodeUtf8Codepoint(pBytes);
                if (uCodepoint >= 32u && uCodepoint != 127u && (uCodepoint < 0xF700u || uCodepoint > 0xF8FFu))
                  m_dqCharQueue.push_back((int)uCodepoint);
              }
            }
          }
          break;
        }
        case NSEventTypeKeyUp:
        {
          const Key eKey = TranslateMacKey(pEvent.keyCode);
          if (eKey != Key::Count)
            m_abKeyDown[(size_t)eKey] = false;
          break;
        }
        case NSEventTypeFlagsChanged:
        {
          const NSEventModifierFlags uMods = pEvent.modifierFlags;
          const bool bCtrlDown = (uMods & (NSEventModifierFlagControl | NSEventModifierFlagCommand)) != 0;
          if (!bCtrlDown || !bImGuiBlocksKeyboard)
          {
            m_abKeyDown[(size_t)Key::LeftControl] = bCtrlDown;
            m_abKeyDown[(size_t)Key::RightControl] = bCtrlDown;
          }
          break;
        }
        case NSEventTypeLeftMouseDown:
          m_abMouseDown[(size_t)MouseButton::Left] = true;
          break;
        case NSEventTypeLeftMouseUp:
          m_abMouseDown[(size_t)MouseButton::Left] = false;
          break;
        case NSEventTypeRightMouseDown:
          m_abMouseDown[(size_t)MouseButton::Right] = true;
          break;
        case NSEventTypeRightMouseUp:
          m_abMouseDown[(size_t)MouseButton::Right] = false;
          break;
        case NSEventTypeOtherMouseDown:
          if (pEvent.buttonNumber == 2)
            m_abMouseDown[(size_t)MouseButton::Middle] = true;
          break;
        case NSEventTypeOtherMouseUp:
          if (pEvent.buttonNumber == 2)
            m_abMouseDown[(size_t)MouseButton::Middle] = false;
          break;
        default:
          break;
        }
      }

      void UpdateCursorPosition()
      {
        if (!m_pWindow || !m_pMetalView)
          return;
        const NSPoint oWindowPos = [m_pWindow mouseLocationOutsideOfEventStream];
        const NSPoint oViewPos = [m_pMetalView convertPoint:oWindowPos fromView:nil];
        const CGFloat fHeight = m_pMetalView.bounds.size.height;
        m_v2MousePos = {(float)oViewPos.x, (float)(fHeight - oViewPos.y)};
      }
#endif

      void ThrottleFrame()
      {
        static constexpr float kMaxFrameTime = 0.1f;
        static constexpr float kResumeResetThreshold = 0.25f;
        auto oNow = std::chrono::steady_clock::now();
#if !TARGET_OS_IPHONE
        if (m_uTargetFps)
        {
          const auto oTarget = std::chrono::duration<double>(1.0 / m_uTargetFps);
          const auto oElapsed = oNow - m_oLastFrame;
          if (oElapsed < oTarget)
            std::this_thread::sleep_for(oTarget - oElapsed);
        }
        oNow = std::chrono::steady_clock::now();
#endif
        const float fRawDelta = std::chrono::duration<float>(oNow - m_oLastFrame).count();
        if (!std::isfinite(fRawDelta) || fRawDelta < 0.0f || fRawDelta > kResumeResetThreshold)
          m_fFrameTime = 1.0f / 60.0f;
        else
          m_fFrameTime = std::min(fRawDelta, kMaxFrameTime);
        m_oLastFrame = oNow;
      }
    };
  } // namespace

  std::unique_ptr<IRenderDevice> CreateMetalDevice()
  {
    return std::make_unique<CMetalDevice>();
  }
} // namespace render

#endif // __APPLE__
