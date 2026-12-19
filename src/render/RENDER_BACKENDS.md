# Render backend guide

## Layout and frame flow

- `include/render/Types.h` defines the shared value types, window options, filters, blend modes, and backend selector.
- `include/render/RenderDevice.h` is the backend contract; methods with defaults are optional features, while pure virtual methods must be implemented by each device.
- `src/render/core/RenderDevice.cpp` owns the single active device; `Device()` provides checked access and `SetDevice()` transfers ownership.
- `src/render/core/RenderAPI.cpp` implements the public facade, selects and initializes a device, and tracks whether a frame is open so unmatched or nested frame calls are ignored.
- Typical use is `Initialize` → `PollEvents` / `BeginDrawing` → issue draw calls → `EndDrawing` → `Shutdown`; `BeginDrawing` can return false when no frame was acquired.
- `src/render/core/Texture.cpp` decodes image files to RGBA CPU memory; GPU texture creation and destruction belong to the selected backend.
- `include/render/RenderAPI.h`, `Texture.h`, `Shader.h`, and `Window.h` expose the Raylib-style facade and resource/window declarations; most inline draw helpers forward to `IRenderDevice`.

## Vulkan backend

`src/render/backends/vulkan/VulkanDevice.cpp` is the implemented windowed backend. Its main lifecycle is `Initialize` → instance/surface/device setup → swapchain and render resources → frame loop → `Shutdown`.

- `Check` converts failed Vulkan results into exceptions caught during initialization; debug-only helpers enable validation reporting when requested and available.
- `ReadFile` loads SPIR-V from the working directory or beside the executable; `CreateShaderModule` checks the binary size and SPIR-V magic before Vulkan consumes it.
- `QueueFamilies`, `Vertex`, `TextureResource`, `ShaderResource`, and `PushData` describe queue selection, the 2D vertex format, GPU image ownership, shader pipelines/uniforms, and per-draw constants.
- `Initialize` creates GLFW without an OpenGL context, installs character input callbacks, and constructs Vulkan resources in dependency order; failures log the cause and enter `Shutdown` for partial cleanup.
- `Shutdown` waits for device work, releases shader/texture resources and synchronization objects, then destroys swapchain objects, device, surface, instance, and GLFW window in dependency order.
- `BeginFrame` waits for a nonzero GLFW framebuffer, waits for the current frame fence, acquires a swapchain image, and begins recording into that frame's command buffer.
- `EndFrame` flushes pending 2D geometry, submits with the frame's acquire semaphore/fence, signals the semaphore associated with the acquired image, presents, and advances the frame slot.
- Acquisition or presentation returning `OUT_OF_DATE` / `SUBOPTIMAL` routes through `RecreateSwapchain`; recreation waits for a drawable framebuffer and idle device before rebuilding extent-dependent views, render passes, pipelines, and framebuffers.
- `PollEvents` updates previous/current key and mouse snapshots around GLFW polling; `GetScreenWidth/Height` report framebuffer pixels, while cursor coordinates remain GLFW window coordinates.
- `DrawRect`, `DrawLine`, `DrawTexture(Pro)`, and `DrawText` turn primitives into vertices; text currently uses a built-in bitmap glyph table, with unsupported Unicode shown as `?`.
- `CreateTexture` stages CPU RGBA pixels into a device image; `DestroyTextureResource` releases its framebuffer/descriptor/sampler/view/image/memory, and `SetTextureFilter` replaces the sampler for nearest or linear sampling.
- `CreateRenderTexture` allocates a sampled color image and framebuffer; `BeginRenderTexture` switches recording to its render pass and `EndRenderTexture` submits that offscreen work.
- `PushScissor` / `PopScissor` maintain nested clip rectangles; viewport and scissor are set from the active render target extent at each draw batch.
- `CreateGraphicsPipeline` defines vertex layout, triangle topology, dynamic viewport/scissor, and alpha/additive/opaque blend state; `CreatePipelines` builds the standard sprite and diagnostic triangle pipelines.
- `CreateCommands`, `CreateVertexBuffers`, and `CreateSync` allocate one command buffer, mapped dynamic vertex buffer, acquire semaphore, and fence per frame in flight; presentation semaphores are sized and indexed by swapchain image.
- `AddTriangle` / `AddQuad` append geometry to the active CPU batch; a texture change or capacity limit flushes the batch, and `Flush` copies it to the current mapped GPU buffer and records one draw.
- `BindAndDraw` binds the texture descriptor and chosen pipeline, pushes resolution/time/user uniforms, binds the batch buffer, applies clipping, and issues the batched draw.
- Shader uniform names `user0`…`user6` and `userData[0]`…`userData[6]` map to fixed push-constant slots; other names are deterministically hashed to a slot.
- `RoundedOutline`, `DecodeCodepoint`, `GlyphRow`, and `UniformSlot` are geometry/text/uniform helpers used by the public drawing methods.
- The vertex shader in `assets/shaders/sprite.vert` maps top-left-origin 2D coordinates to Vulkan clip coordinates; render-target sampling applies the explicit Y flip there.

## Other backends

- `src/render/backends/metal/MetalDevice.mm` implements the native macOS Metal + Cocoa backend with feature parity against `VulkanDevice` (see `src/render/METAL_BACKEND.md`). `MetalDevice.cpp` returns `nullptr` on non-Apple platforms.
- `src/render/backends/raylib/RaylibDevice.cpp` wraps Raylib behind `IRenderDevice` as a reference and compatibility backend.
- `src/render/backends/headless/HeadlessDevice.cpp` is a no-op device for running code without a window; it provides lightweight fake texture IDs and approximate text measurement.

## Ownership notes

- Textures and shaders are identified by small public IDs; the active backend owns their Vulkan objects and callers release them through the facade before shutdown when practical.
- Swapchain recreation preserves user textures and shaders, while rebuilding only objects tied to swapchain format or extent.
- Validation output is emitted to stderr in debug builds when validation is requested and the required layer/extension are installed.
