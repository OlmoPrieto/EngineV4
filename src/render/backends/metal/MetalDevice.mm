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

#include "render/RenderDevice.h"
#include "render/Texture.h"
#include "render/Window.h"
#include "../../core/DefaultFont.h"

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
#define ALCHEMISTRA_RETAIN(obj) (obj)
#define ALCHEMISTRA_RELEASE(obj) ((void)(obj))
#define ALCHEMISTRA_DISPATCH_RELEASE(obj) ((void)(obj))
#define ALCHEMISTRA_BRIDGE_VOID(obj) ((__bridge void *)(obj))
#define ALCHEMISTRA_BRIDGE_OBJ(type, ptr) ((__bridge type)(ptr))
#else
#define ALCHEMISTRA_RETAIN(obj) [(obj) retain]
#define ALCHEMISTRA_RELEASE(obj) [(obj) release]
#define ALCHEMISTRA_DISPATCH_RELEASE(obj) dispatch_release(obj)
#define ALCHEMISTRA_BRIDGE_VOID(obj) ((void *)(obj))
#define ALCHEMISTRA_BRIDGE_OBJ(type, ptr) ((type)(ptr))
#endif

#if !TARGET_OS_IPHONE
@interface AlchemistraMetalView : NSView
@property(nonatomic, readonly) CAMetalLayer *metalLayer;
- (void)updateDrawableSize;
@end

@implementation AlchemistraMetalView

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
  return YES;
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
  pLayer.drawableSize = CGSizeMake(oBounds.width * fScale, oBounds.height * fScale);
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

@interface AlchemistraWindowDelegate : NSObject <NSWindowDelegate>
{
  bool *m_pbShouldClose;
  AlchemistraMetalView *m_pMetalView;
}
- (instancetype)initWithCloseFlag:(bool *)pbShouldClose view:(AlchemistraMetalView *)pMetalView;
@end

@implementation AlchemistraWindowDelegate

- (instancetype)initWithCloseFlag:(bool *)pbShouldClose view:(AlchemistraMetalView *)pMetalView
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
    };

    struct ShaderResource
    {
      std::array<id<MTLRenderPipelineState>, 3> apPipelines{};
      std::array<id<MTLRenderPipelineState>, 3> apTargetPipelines{};
      std::array<float, 28> afUniforms{};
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
            m_pMetalView = ALCHEMISTRA_RETAIN(ALCHEMISTRA_BRIDGE_OBJ(UIView *, pHostView));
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
            NSString *pTitle = [NSString stringWithUTF8String:(oDesc.title ? oDesc.title : "alchemistra")];
            [m_pWindow setTitle:pTitle];
            [m_pWindow center];

            m_pMetalView = [[AlchemistraMetalView alloc] initWithFrame:oFrame];
            if (!m_pMetalView)
              throw std::runtime_error("Failed to create AlchemistraMetalView");
            [m_pMetalView setWantsLayer:YES];
            [m_pWindow setContentView:m_pMetalView];

            m_pWindowDelegate = [[AlchemistraWindowDelegate alloc] initWithCloseFlag:&m_bShouldClose view:m_pMetalView];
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
            ALCHEMISTRA_RELEASE(m_pActiveEncoder);
            m_pActiveEncoder = nil;
          }
          if (m_pActiveCommandBuffer)
          {
            ALCHEMISTRA_RELEASE(m_pActiveCommandBuffer);
            m_pActiveCommandBuffer = nil;
          }
          if (m_pCurrentDrawable)
          {
            ALCHEMISTRA_RELEASE(m_pCurrentDrawable);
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

          if (m_pCommandQueue)
          {
            // Drain all previously committed work and wait for every completion handler before releasing semaphores.
            id<MTLCommandBuffer> pBarrier = [m_pCommandQueue commandBuffer];
            if (pBarrier)
            {
              [pBarrier commit];
              [pBarrier waitUntilCompleted];
            }
          }
          if (m_pFrameSemaphore)
          {
            for (uint32_t uIndex = 0; uIndex < kFrames; ++uIndex)
              dispatch_semaphore_wait(m_pFrameSemaphore, DISPATCH_TIME_FOREVER);
            for (uint32_t uIndex = 0; uIndex < kFrames; ++uIndex)
              dispatch_semaphore_signal(m_pFrameSemaphore);
          }
          if (m_pRenderTargetSemaphore)
          {
            dispatch_semaphore_wait(m_pRenderTargetSemaphore, DISPATCH_TIME_FOREVER);
            dispatch_semaphore_signal(m_pRenderTargetSemaphore);
          }

          FlushAllDeferredDeletes();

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
              ALCHEMISTRA_RELEASE(m_apVertexBuffers[uIndex]);
              m_apVertexBuffers[uIndex] = nil;
            }
            m_apVertexMapped[uIndex] = nullptr;
          }
          if (m_pRenderTargetVertexBuffer)
          {
            ALCHEMISTRA_RELEASE(m_pRenderTargetVertexBuffer);
            m_pRenderTargetVertexBuffer = nil;
          }
          m_pRenderTargetVertexMapped = nullptr;

          for (auto &pPipeline : m_apScreenPipelines)
          {
            if (pPipeline)
            {
              ALCHEMISTRA_RELEASE(pPipeline);
              pPipeline = nil;
            }
          }
          for (auto &pPipeline : m_apTargetPipelines)
          {
            if (pPipeline)
            {
              ALCHEMISTRA_RELEASE(pPipeline);
              pPipeline = nil;
            }
          }
          if (m_pTrianglePipeline)
          {
            ALCHEMISTRA_RELEASE(m_pTrianglePipeline);
            m_pTrianglePipeline = nil;
          }

          if (m_pCommandQueue)
          {
            ALCHEMISTRA_RELEASE(m_pCommandQueue);
            m_pCommandQueue = nil;
          }
          if (m_pDevice)
          {
            ALCHEMISTRA_RELEASE(m_pDevice);
            m_pDevice = nil;
          }

          if (m_pFrameSemaphore)
          {
            ALCHEMISTRA_DISPATCH_RELEASE(m_pFrameSemaphore);
            m_pFrameSemaphore = nil;
          }
          if (m_pRenderTargetSemaphore)
          {
            ALCHEMISTRA_DISPATCH_RELEASE(m_pRenderTargetSemaphore);
            m_pRenderTargetSemaphore = nil;
          }

          m_pMetalLayer = nil;
#if TARGET_OS_IPHONE
          if (m_pMetalView)
          {
            ALCHEMISTRA_RELEASE(m_pMetalView);
            m_pMetalView = nil;
          }
#else
          if (m_pWindow)
          {
            [m_pWindow setDelegate:nil];
            [m_pWindow setContentView:nil];
            [m_pWindow close];
            ALCHEMISTRA_RELEASE(m_pWindow);
            m_pWindow = nil;
          }
          if (m_pWindowDelegate)
          {
            ALCHEMISTRA_RELEASE(m_pWindowDelegate);
            m_pWindowDelegate = nil;
          }
          if (m_pMetalView)
          {
            ALCHEMISTRA_RELEASE(m_pMetalView);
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

            m_pCurrentDrawable = ALCHEMISTRA_RETAIN(pDrawable);
            m_pActiveCommandBuffer = ALCHEMISTRA_RETAIN(pCommandBuffer);
            m_pActiveEncoder = ALCHEMISTRA_RETAIN(pEncoder);
            m_uTargetWidth = (uint32_t)pDrawable.texture.width;
            m_uTargetHeight = (uint32_t)pDrawable.texture.height;
            m_bTargetFlip = false;
            m_bRecording = true;
            m_bRenderTargetRecording = false;
            m_uBatchTexture = m_oWhiteTexture.id;
            m_uVertexCount = 0;
            m_uBufferOffset = 0;
            m_vctScissors.clear();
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
            Flush();
            [m_pActiveEncoder endEncoding];
            [m_pActiveCommandBuffer presentDrawable:m_pCurrentDrawable];

            const uint64_t uSerial = ++m_uScreenSubmitSerial;
            dispatch_semaphore_t pSemaphore = m_pFrameSemaphore;
            std::atomic<uint64_t> *pCompleted = &m_uCompletedScreenSerial;
            [m_pActiveCommandBuffer addCompletedHandler:^(id<MTLCommandBuffer> pBuffer)
            {
              (void)pBuffer;
              UpdateAtomicMax(*pCompleted, uSerial);
              dispatch_semaphore_signal(pSemaphore);
            }];
            [m_pActiveCommandBuffer commit];
            bCommitted = true;
            m_bFrameSemaphoreHeld = false;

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
            ALCHEMISTRA_RELEASE(m_pActiveEncoder);
            m_pActiveEncoder = nil;
          }
          if (m_pActiveCommandBuffer)
          {
            ALCHEMISTRA_RELEASE(m_pActiveCommandBuffer);
            m_pActiveCommandBuffer = nil;
          }
          if (m_pCurrentDrawable)
          {
            ALCHEMISTRA_RELEASE(m_pCurrentDrawable);
            m_pCurrentDrawable = nil;
          }
          m_bRecording = false;
        }
      }

      void DrawTriangle() override
      {
        if (!m_bRecording || m_bRenderTargetRecording || !m_pTrianglePipeline)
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
        return ALCHEMISTRA_BRIDGE_VOID(m_pMetalView.window ? (id)m_pMetalView.window : (id)m_pMetalView);
#else
        return ALCHEMISTRA_BRIDGE_VOID(m_pWindow);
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

            const uint64_t uId = ++m_uNextTexture;
            m_dctTextures.emplace(uId, oResource);
            return {uId, oImage.width, oImage.height};
          }
          catch (const std::exception &oError)
          {
            DestroyTextureResource(oResource);
            std::cerr << "[Metal] CreateTexture error: " << oError.what() << '\n';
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

            const uint64_t uId = ++m_uNextTexture;
            m_dctTextures.emplace(uId, oResource);
            return {uId, {uId, iWidth, iHeight}};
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

            m_pActiveCommandBuffer = ALCHEMISTRA_RETAIN(pCommandBuffer);
            m_pActiveEncoder = ALCHEMISTRA_RETAIN(pEncoder);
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
            ALCHEMISTRA_RELEASE(m_pActiveEncoder);
            m_pActiveEncoder = nil;
          }
          if (m_pActiveCommandBuffer)
          {
            ALCHEMISTRA_RELEASE(m_pActiveCommandBuffer);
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
            if (sFragmentPath == sVertexPath)
              pFragmentLib = ALCHEMISTRA_RETAIN(pVertexLib);
            else
              pFragmentLib = LoadMetalLibrary(sFragmentPath);

            pVertexFn = FindShaderFunction(pVertexLib, MTLFunctionTypeVertex,
                                           {"SpriteVertexMain", "VertexMain", "vertexMain", "main0"});
            pFragmentFn = FindShaderFunction(pFragmentLib, MTLFunctionTypeFragment,
                                             {"SpriteFragmentMain", "FragmentMain", "fragmentMain", "main0"});

            for (int iBlend = 0; iBlend < 3; ++iBlend)
            {
              oShader.apPipelines[iBlend] = CreateGraphicsPipeline(pVertexFn, pFragmentFn, kScreenPixelFormat, true,
                                                                   (BlendMode)iBlend);
              oShader.apTargetPipelines[iBlend] = CreateGraphicsPipeline(pVertexFn, pFragmentFn, kTargetPixelFormat,
                                                                         true, (BlendMode)iBlend);
            }

            ALCHEMISTRA_RELEASE(pVertexFn);
            ALCHEMISTRA_RELEASE(pFragmentFn);
            ALCHEMISTRA_RELEASE(pVertexLib);
            ALCHEMISTRA_RELEASE(pFragmentLib);

            const uint64_t uId = ++m_uNextShader;
            m_dctShaders.emplace(uId, std::move(oShader));
            return {uId};
          }
          catch (const std::exception &oError)
          {
            if (pVertexFn)
              ALCHEMISTRA_RELEASE(pVertexFn);
            if (pFragmentFn)
              ALCHEMISTRA_RELEASE(pFragmentFn);
            if (pVertexLib)
              ALCHEMISTRA_RELEASE(pVertexLib);
            if (pFragmentLib)
              ALCHEMISTRA_RELEASE(pFragmentLib);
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
      AlchemistraMetalView *m_pMetalView = nil;
      AlchemistraWindowDelegate *m_pWindowDelegate = nil;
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
      unsigned int m_uTargetFps = 0;
      float m_fFrameTime = 1.0f / 60.0f;
      bool m_bReady = false;
      bool m_bRecording = false;
      bool m_bRenderTargetRecording = false;
      bool m_bFrameSemaphoreHeld = false;
      bool m_bRtSemaphoreHeld = false;
      bool m_bTargetFlip = false;
      bool m_bShouldClose = false;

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
        id<MTLLibrary> pLibrary = [m_pDevice newLibraryWithSource:pCode options:nil error:&pError];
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
          ALCHEMISTRA_DISPATCH_RELEASE(pData);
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
            ALCHEMISTRA_RELEASE(pFunction);
          }
        }
        for (NSString *pName in [pLibrary functionNames])
        {
          id<MTLFunction> pFunction = [pLibrary newFunctionWithName:pName];
          if (pFunction)
          {
            if (pFunction.functionType == eType)
              return pFunction;
            ALCHEMISTRA_RELEASE(pFunction);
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
        ALCHEMISTRA_RELEASE(pDesc);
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
          ALCHEMISTRA_RELEASE(pSpriteVert);
          ALCHEMISTRA_RELEASE(pSpriteFrag);
          ALCHEMISTRA_RELEASE(pSpriteLib);
        }
        catch (...)
        {
          if (pSpriteVert)
            ALCHEMISTRA_RELEASE(pSpriteVert);
          if (pSpriteFrag)
            ALCHEMISTRA_RELEASE(pSpriteFrag);
          ALCHEMISTRA_RELEASE(pSpriteLib);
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
          ALCHEMISTRA_RELEASE(pTriangleVert);
          ALCHEMISTRA_RELEASE(pTriangleFrag);
          ALCHEMISTRA_RELEASE(pTriangleLib);
        }
        catch (...)
        {
          if (pTriangleVert)
            ALCHEMISTRA_RELEASE(pTriangleVert);
          if (pTriangleFrag)
            ALCHEMISTRA_RELEASE(pTriangleFrag);
          ALCHEMISTRA_RELEASE(pTriangleLib);
          throw;
        }
      }

      id<MTLSamplerState> CreateSampler(Filter eFilter)
      {
        MTLSamplerDescriptor *pDesc = [[MTLSamplerDescriptor alloc] init];
        pDesc.minFilter = eFilter == Filter::Nearest ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear;
        pDesc.magFilter = pDesc.minFilter;
        pDesc.mipFilter = MTLSamplerMipFilterNotMipmapped;
        pDesc.sAddressMode = MTLSamplerAddressModeClampToEdge;
        pDesc.tAddressMode = MTLSamplerAddressModeClampToEdge;
        pDesc.rAddressMode = MTLSamplerAddressModeClampToEdge;
        id<MTLSamplerState> pSampler = [m_pDevice newSamplerStateWithDescriptor:pDesc];
        ALCHEMISTRA_RELEASE(pDesc);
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
        if (oResource.pSampler)
          ALCHEMISTRA_RELEASE(oResource.pSampler);
        if (oResource.pTexture)
          ALCHEMISTRA_RELEASE(oResource.pTexture);
        oResource = {};
      }

      void DestroyShaderResource(ShaderResource &oResource)
      {
        for (auto &pPipeline : oResource.apPipelines)
          if (pPipeline)
            ALCHEMISTRA_RELEASE(pPipeline);
        for (auto &pPipeline : oResource.apTargetPipelines)
          if (pPipeline)
            ALCHEMISTRA_RELEASE(pPipeline);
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
        if (m_uActiveShader && oShaderIt != m_dctShaders.end())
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
        if (!m_bRecording || m_vctVertices.empty())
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
        switch (pEvent.type)
        {
        case NSEventTypeKeyDown:
        {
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
          m_abKeyDown[(size_t)Key::LeftControl] = bCtrlDown;
          m_abKeyDown[(size_t)Key::RightControl] = bCtrlDown;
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
