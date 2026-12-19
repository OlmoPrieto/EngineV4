# Metal Render Backend

`src/render/backends/metal/MetalDevice.mm` implements the `render::IRenderDevice` contract natively for macOS using Objective-C++, Metal, QuartzCore (`CAMetalLayer`), and Cocoa (`NSWindow` / `NSView` / `NSEvent` / `NSPasteboard`).

On non-Apple platforms (such as Windows), `src/render/backends/metal/MetalDevice.cpp` provides a stub `CreateMetalDevice()` returning `nullptr` so the shared `RenderAPI` builds identically everywhere.

---

## 1. Usage

### Building on macOS

Run the macOS build script from the repository root:

```bash
./Mac/build_mac.sh
```

The script compiles all C++ sources (`.cpp`) together with Objective-C++ (`src/render/backends/metal/MetalDevice.mm`), links Apple's `Metal`, `QuartzCore`, `Cocoa`, `CoreVideo`, `IOKit`, and `OpenGL` frameworks alongside `libraylib`, and copies `assets/` (including `assets/shaders/sprite.metal` and `assets/shaders/triangle.metal`) next to the output binary in `build/mac/alchemistra`.

### Selecting the backend at runtime

From the command line:

```bash
cd build/mac
./alchemistra --play-metal   # Native Metal + Cocoa backend
./alchemistra --play-raylib  # Raylib reference backend
```

Programmatically through the shared `render` facade (`include/render/RenderAPI.h`):

```cpp
render::SelectBackend(render::Backend::Metal);
render::InitWindow(768, 1364, "alchemistra");
```

The game loop (`src/main.cpp` and `src/game/game_manager.cpp`) uses the exact same `render::` calls (`PollEvents`, `BeginTextureMode`, `EndTextureMode`, `BeginDrawing`, `EndDrawing`, `DrawTexturePro`, `DrawText`, etc.) regardless of whether Vulkan, Metal, or Raylib is selected.

### Shaders and custom MSL contract

Built-in shaders live in:
- `assets/shaders/sprite.metal` (`SpriteVertexMain`, `SpriteFragmentMain`)
- `assets/shaders/triangle.metal` (`TriangleVertexMain`, `TriangleFragmentMain`)

At startup, `CMetalDevice` loads and compiles those `.metal` files from the working directory (or beside the executable via `_NSGetExecutablePath`), with embedded MSL fallbacks if the files are absent.

Custom shaders can be loaded via `render::LoadShader(vertexPath, fragmentPath)` using either:
- Raw `.metal` MSL source files (compiled at runtime via `newLibraryWithSource:`), or
- Precompiled `.metallib` archives (detected by the `"MTLB"` header magic and loaded via `newLibraryWithData:`).

If `vertexPath == fragmentPath`, both entry points are resolved from the same library. Custom 2D sprite shaders must match the batcher's shared layout:
- **Vertex attributes (`[[stage_in]]`, `buffer(0)`):**
  - `[[attribute(0)]]` `float2 position`
  - `[[attribute(1)]]` `float2 uv`
  - `[[attribute(2)]]` `float4 color`
- **Constant push data (`[[buffer(1)]]` in both vertex and fragment stages, 128 bytes):**
  ```metal
  struct RendererPush
  {
    float2 resolution;
    float renderTargetFlip;
    float time;
    float4 userData[7];
  };
  ```
- **Texture & sampler:** `texture2d<float> [[texture(0)]]` and `sampler [[sampler(0)]]`.
- **Uniform slots:** `render::SetUniform(shader, "user0".."user6" | "userData[0]".."userData[6]", values, count)` writes directly into `userData[0..6]` (other names are FNV-1a hashed identically to Vulkan).

---

## 2. Implementation Architecture

### Native Cocoa windowing without GLFW collisions

On macOS, `libraylib.a` already embeds its own copy of GLFW. Linking a second GLFW build for Metal would produce duplicate linker symbols. Instead, `CMetalDevice` creates a native Cocoa `NSWindow` hosting a custom `AlchemistraMetalView` (`NSView` subclass backed by `CAMetalLayer`) and an `AlchemistraWindowDelegate` (`NSWindowDelegate`):
- `CAMetalLayer` is configured with `MTLPixelFormatBGRA8Unorm`, `framebufferOnly = YES`, and `displaySyncEnabled = desc.vsync`.
- Resize and backing-scale changes (`windowDidResize:`, `windowDidChangeBackingProperties:`, `setFrameSize:`) update `contentsScale` and `drawableSize` automatically.
- `AlchemistraWindowDelegate::windowShouldClose:` sets `m_bShouldClose = true` and returns `NO` so the main loop shuts down cleanly rather than terminating out from under the renderer.
- Memory management uses explicit `ALCHEMISTRA_RETAIN` / `ALCHEMISTRA_RELEASE` macros guarded by `__has_feature(objc_arc)`, plus `@autoreleasepool` scopes on lifecycle and frame boundaries, so `MetalDevice.mm` compiles cleanly both with and without `-fobjc-arc`.

### Coordinate systems, HiDPI scaling, and render targets

- **Logical vs. backing coordinates:** `GetScreenWidth()`, `GetScreenHeight()`, and `GetMousePosition()` operate in logical Cocoa view points (converted from Cocoa's bottom-left origin to top-left `(0, 0)`). `GetLogicalExtent()` passes logical window dimensions in `PushData.resolution` for screen passes and pixel dimensions for offscreen `RenderTexture`s, while `SetViewportAndScissor()` scales logical scissor rectangles to backing drawable pixels (`m_uTargetWidth × m_uTargetHeight`) so Retina displays remain crisp and UI hitboxes stay aligned.
- **Top-down orientation:** Metal textures, render-target attachments, and `MTLScissorRect` all use a top-left `(0, 0)` origin (just like Vulkan). Metal clip space (`NDC`), however, has `+Y` pointing **up** (`+1` top, `-1` bottom), so `SpriteVertexMain` maps `clip.y = 1.0f - (pos.y / resolution.y) * 2.0f`. Because render targets render top-down (`m_bTargetFlip = false`), `CGameManager::Draw()` presents them with a positive source height `{0, 0, w, +h}` on both Metal and Vulkan (only Raylib's OpenGL FBO flips Y).
- **Decoupled pixel formats:** Screen pipelines target `MTLPixelFormatBGRA8Unorm` (matching `CAMetalLayer`), while offscreen `RenderTexture`s and `m_apTargetPipelines` always target `MTLPixelFormatRGBA8Unorm` (`MTLStorageModePrivate`), keeping offscreen render targets decoupled from window/layer state.

### 2D batching, shapes, text, and mid-pass clears

- **Vertex buffers:** Two `MTLResourceStorageModeShared` ring buffers (`m_apVertexBuffers[kFrames]`, `kFrames = 2`) plus a dedicated `m_pRenderTargetVertexBuffer`, each sized to `kMaxBatchVertices = 131072` vertices (`~4 MB`), permanently mapped via `[buffer contents]`.
- **Batching:** `AddQuad` and `AddTriangle` accumulate compatible vertices in `m_vctVertices` and flush into the current buffer offset on texture, shader, blend-mode, scissor, or capacity transitions.
- **Rounded rectangles:** `RoundedOutline()` builds 36 corner-arc vertices in a stack-allocated `std::array<Vec2, 36>` (zero heap allocations per draw).
- **Default font:** Reuses `src/render/core/DefaultFont.h` (`128×128` 1-bit-packed bitmap atlas, 224 glyphs, `baseSize = 10`, `Filter::Nearest`) so text metrics and pixels match Vulkan and Raylib exactly.
- **Mid-pass `Clear()`:** `BeginFrame` and `BeginRenderTexture` clear natively via `MTLLoadActionClear`. Subsequent `ClearBackground()` calls inside an already-open `MTLRenderCommandEncoder` flush pending batches and draw an opaque full-target quad (restoring prior blend mode, shader, and scissor stack) because Metal encoders cannot re-execute `MTLLoadActionClear` mid-pass.

### Frame synchronization and deferred resource deletion

- **In-flight throttling:** `m_pFrameSemaphore` (initialized to `kFrames = 2`) throttles CPU frame recording against GPU execution, and `m_pRenderTargetSemaphore` (initialized to `1`) protects `m_pRenderTargetVertexBuffer` across offscreen submissions.
- **Serial ordering:** Both offscreen and screen `MTLCommandBuffer`s commit to the same serial `id<MTLCommandQueue>`, guaranteeing that offscreen render-target writes complete before subsequent screen fragment shaders sample them.
- **Deferred deletion queue (`m_dqDeferredDeletes`):** Every committed screen and offscreen command buffer registers an `addCompletedHandler:` updating `m_uCompletedScreenSerial` / `m_uCompletedRtSerial` (`std::atomic<uint64_t>`) before signaling its semaphore. `DestroyTexture()`, `DestroyRenderTexture()`, `DestroyShader()`, and `SetTextureFilter()` retire old Metal objects to `m_dqDeferredDeletes` with zero GPU stalls; `CollectDeferredDeletes()` frees retired entries once both serials have completed.
- **Clean shutdown:** `Shutdown()` is idempotent, releases any held semaphore tokens, submits a barrier command buffer with `waitUntilCompleted`, drains all semaphore tokens (guaranteeing every completion handler has exited before releasing semaphores), flushes `m_dqDeferredDeletes`, and tears down all Metal and Cocoa objects.

### Input and clipboard

- `PollEvents()` snapshots previous key/mouse state, drains `NSEvent`s from `NSApp`, translates macOS virtual keycodes (and `NSEventTypeFlagsChanged` for Control/Command modifiers), enqueues printable UTF-32 codepoints for `GetCharPressed()` (filtering macOS private-use function keys `0xF700..0xF8FF`), and updates logical cursor coordinates via `mouseLocationOutsideOfEventStream`.
- `GetClipboardText()` / `SetClipboardText()` bridge directly to `[NSPasteboard generalPasteboard]`.

---

## 3. Similarities and Mapping with the Vulkan Backend

`CMetalDevice` (`MetalDevice.mm`) was intentionally designed as a structural mirror of `CVulkanDevice` (`VulkanDevice.cpp`) behind `IRenderDevice`:

| Concept | Vulkan (`VulkanDevice.cpp`) | Metal (`MetalDevice.mm`) |
| --- | --- | --- |
| **Window & surface** | GLFW (`GLFW_NO_API`) + `VkSurfaceKHR` | Native Cocoa `NSWindow` + `AlchemistraMetalView` (`CAMetalLayer`) |
| **GPU device & queue** | `VkInstance` + `VkPhysicalDevice` + `VkDevice` + `VkQueue` | `MTLCreateSystemDefaultDevice()` + `id<MTLCommandQueue>` |
| **Presentation target** | `VkSwapchainKHR` + `m_imageViews` + `m_framebuffers` + `RecreateSwapchain()` | `CAMetalLayer` + `[layer nextDrawable]` (resize handled automatically via `drawableSize`) |
| **Command recording** | `VkCommandBuffer` (`m_commands[kFrames]` + `m_renderTargetCommand`) | `id<MTLCommandBuffer>` + `id<MTLRenderCommandEncoder>` per pass |
| **Render pass setup** | Pre-built `m_screenRenderPass` (`m_format`) & `m_targetRenderPass` (`RGBA8_UNORM`) | Per-pass `MTLRenderPassDescriptor` targeting `BGRA8Unorm` (screen) or `RGBA8Unorm` (offscreen) |
| **Pipelines & blending** | `m_pipelines[3]`, `m_targetPipelines[3]`, `m_trianglePipeline` (`VkPipeline`) | `m_apScreenPipelines[3]`, `m_apTargetPipelines[3]`, `m_pTrianglePipeline` (`id<MTLRenderPipelineState>`) |
| **Shaders** | Offline GLSL → SPIR-V (`*.vert.spv`, `*.frag.spv`) | MSL source (`*.metal`) or precompiled `.metallib` |
| **Per-draw constants** | `vkCmdPushConstants` (`PushData`, 128 bytes) | `setVertexBytes` / `setFragmentBytes` at `buffer(1)` (`PushData`, exact same 128 bytes) |
| **Vertex buffers** | `HOST_VISIBLE \| HOST_COHERENT` mapped `VkBuffer` (`kFrames` + RT) | `MTLResourceStorageModeShared` `id<MTLBuffer>` (`kFrames` + RT) |
| **Texture upload** | Staging `VkBuffer` + `vkCmdCopyBufferToImage` + layout barriers | `replaceRegion:mipmapLevel:withBytes:bytesPerRow:` (`Shared` on Apple Silicon / `Managed` on discrete Intel GPUs) |
| **Texture/sampler binding** | `VkDescriptorSet` + growable `VkDescriptorPool` chunks | Direct binding via `setFragmentTexture:atIndex:0` & `setFragmentSamplerState:atIndex:0` |
| **In-flight sync** | `VkFence m_fences[kFrames]` + `m_renderTargetFence` + `VkSemaphore`s | `dispatch_semaphore_t m_pFrameSemaphore` (`kFrames`) + `m_pRenderTargetSemaphore` (`1`) + `addCompletedHandler:` |
| **Deferred deletion** | `m_deferredDeletes` keyed by screen & RT fence serials | `m_dqDeferredDeletes` keyed by atomic screen & RT completion serials |
| **Default font** | Shared `DefaultFont.h` (`128×128` nearest texture) | Shared `DefaultFont.h` (`128×128` nearest texture) |
| **Nested-pass guards** | `std::cerr` + Debug `assert` in `BeginFrame` / `BeginRenderTexture` / `EndRenderTexture` | Identical `std::cerr` + Debug `assert` guards |

### Key API-specific differences to keep in mind

1. **Clip-space Y axis:** Vulkan NDC has `-Y` up, whereas Metal NDC has `+Y` up. This is absorbed entirely inside `sprite.metal` and `triangle.metal`; all C++ game/UI code and `CGameManager::Draw()` treat Vulkan and Metal identically (top-down textures, top-down render targets, top-down scissors).
2. **No explicit image layout transitions or swapchain recreation:** Metal tracks texture hazard/layout transitions implicitly between encoders on the same `MTLCommandQueue`, and `CAMetalLayer` handles window resizing without tearing down render passes or pipelines.
3. **No descriptor pools:** Metal binds textures and samplers directly on the `MTLRenderCommandEncoder`, so `SetTextureFilter()` only replaces `MTLSamplerState` and defers releasing the old sampler.
4. **Mid-pass clear:** Vulkan uses `vkCmdClearAttachments`; Metal draws an opaque full-target quad inside the active encoder.
5. **Validation:** In Vulkan, Debug builds enable `VK_LAYER_KHRONOS_validation` in code. In Metal, GPU API validation is enabled externally via Xcode's Metal Validation scheme option or by running with `MTL_DEBUG_LAYER=1` (`MTL_SHADER_VALIDATION=1` for shader checks) in the environment:
   ```bash
   MTL_DEBUG_LAYER=1 ./alchemistra --play-metal
   ```
