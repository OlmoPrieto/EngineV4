# Fase 0 — Cimientos DOD, Matemáticas, Contenedores y RHI Moderno

## Matemáticas y Convenciones Espaciales (`core::math`)
- **Espacio Mundo y Vista:** Mano derecha (*Right-Handed*), Y-Up (`+X` derecha, `+Y` arriba, `-Z` forward), idéntico a glTF 2.0.
- **Clip Space y Desacoplamiento Vulkan/Metal:** Las proyecciones de `core::math` generan NDC con `+Y` hacia arriba y profundidad `Z` en `[0, 1]` (**Reverse-Z**: `near -> 1.0f`, `far -> 0.0f`, pensado para `D32_SFLOAT` con `GREATER_OR_EQUAL`). Metal consume este clip-space directamente; el backend RHI de Vulkan invierte el eje Y usando *negative viewport height* (`VK_KHR_maintenance1` / Vulkan 1.1+), evitando acoplar `Mat4` al backend y manteniendo el mismo *winding order* (`CCW` front-face) en ambas APIs.
- **Layout GPU / SIMD:**
  - `Mat4` (`64 bytes`, `alignas(16)`): orden **column-major** (`Vec4 m_av4Columns[4]`), binariamente compatible con `mat4` en GLSL y `float4x4` en MSL sin transposición al subir a UBO/SSBO.
  - `Vec4`, `Quat` (identidad `(0, 0, 0, 1)`), `Plane` (`Dot(n, P) + d = 0`) y `Frustum` (`Plane m_aoPlanes[6]`, `96 bytes`) usan `alignas(16)` para cargas vectoriales de 128 bits.
  - `Vec2` (`8 bytes`), `Vec3` (`12 bytes`) y `AABB` (`24 bytes`) se mantienen empaquetados sin *padding* implícito para maximizar densidad de caché en Vertex Buffers y pools de BVH.
- **Extracción de Frustum (Gribb/Hartmann Reverse-Z):** Los 6 planos apuntan hacia el interior del volumen (`SignedDistance(P) >= 0` dentro). Dado `M = Proj * View` con filas `R0..R3`: `Left = R3 + R0`, `Right = R3 - R0`, `Bottom = R3 + R1`, `Top = R3 - R1`, `Near = R3 - R2` (`z_clip <= w_clip`), `Far = R2` (`z_clip >= 0`).

## Contenedores Core y Gestión de Recursos (`core::containers`)
- **`Handle<TTag>` y `RawHandle` (`4 bytes`, `alignof == 4`, trivialmente copiables):**
  - Empaquetados en un único `uint32_t m_uPacked`:
    - **Bits `[0..19]` (`20 bits`, máscara `0x000FFFFF`):** índice de slot sparse (`0 .. 1,048,575`, hasta `1,048,576` slots por pool).
    - **Bits `[20..31]` (`12 bits`, máscara `0x00000FFF`):** generación del slot (`1 .. 4095` válidas). La generación `0` (`kInvalidHandleGeneration`) se reserva exclusivamente para handles nulos/inválidos, garantizando que `Handle<TTag>{}` (`m_uPacked == 0`) sea siempre inválido sin desperdiciar ninguno de los `2^20` índices de slot.
    - `NextGeneration(uint16_t)` incrementa la generación haciendo *wrap-around* `4095 -> 1` (saltando `0`).
- **`CResourcePool<TValue, TTag>` (`ResourcePool<TValue, TTag>`):**
  - **Layout Sparse + Dense Contiguo + Generaciones:**
    - *Dense arrays* (`m_vctDenseValues` y `m_vctDenseHandles`): almacenamiento contiguo `[0 .. Size() - 1]` para recorrido lineal $O(N)$ cache-friendly en sistemas DOD y borrado *swap-and-pop* en $O(1)$.
    - *Sparse table* (`m_vctSparseToDense`, `m_vctGenerations` y *free-list* `m_vctFreeSlots`): resolución `Handle -> DenseIndex` en $O(1)$ (`kInvalidSparseIndex = 0xFFFFFFFFu` marca slots libres) y reciclaje de slots en $O(1)$.
  - **Detección determinista de *use-after-free*:** `Destroy(handle)` y `Clear()` incrementan inmediatamente la generación del slot liberado mediante `NextGeneration` y marcan `m_vctSparseToDense[slot] = kInvalidSparseIndex`, invalidando al instante cualquier copia previa del handle.
  - **Ownership y memoria:** Copia prohibida (`= delete`), movimiento `noexcept` habilitado. `Reserve(capacity)` preasigna almacenamiento denso, sparse y free-list para evitar asignaciones dinámicas en bucle; `Clear()` conserva toda la capacidad reservada.
- **`CEventQueue<TEvent>` (`EventQueue<TEvent>`):**
  - Cola plana contigua por frame (`m_vctEvents`) restringida en tiempo de compilación a tipos planos no polimórficos (`!std::is_polymorphic_v<TEvent>`) y destructores `noexcept`, sin callbacks virtuales ni punteros inteligentes.
  - `Clear() noexcept` vacía los eventos del frame conservando `capacity()`, logrando cero asignaciones dinámicas en frames estables.

## RHI 3D (F0-03, contrato en `include/render/Rhi3D.h`)
- **Depth:** `DepthFormat::D32Float`, `CompareOp::GreaterOrEqual` por defecto, clear a `kReverseZClearDepth = 0.0f`. `BeginScene3D` crea/limpia el depth attachment; el estado de depth y raster se hornea en `Pipeline3D` (`PipelineDesc3D`).
- **Culling:** front-face siempre CCW; `CullMode::Back` por defecto. Vulkan compensa Y con viewport negativo, sin cambiar el winding.
- **Buffers:** `Buffer` (handle opaco `id`) con `BufferUsage` Vertex/Index/Storage. `BufferDesc::ring` crea un ring persistentemente mapeado con `kMaxFramesInFlight = 2` regiones; `RingAllocate` sub-asigna con alineacion `max(req, kRingMinAlignment = 256)`, devuelve alloc invalida si se agota (sin crecimiento implicito) y la region se resetea en `BeginFrame`.
- **Compatibilidad:** todo se anade a `IRenderDevice` como virtuales con default no-op, asi raylib/headless compilan sin cambios. `Rhi3D.h` no incluye tipos Vulkan/Metal.

## Infraestructura Bindless (F0-04, `include/render/BindlessTable.h`)
- **Contrato RHI:** `Texture::bindlessIndex` (`uint32_t`, `kInvalidBindlessIndex = 0xFFFFFFFFu` si no soportado) se asigna automáticamente en `CreateTexture` y `CreateRenderTexture`, y `IRenderDevice` expone `SupportsBindless()`, `GetBindlessTextureCapacity()` y `GetBindlessTextureIndex(Texture)` (con defaults seguros para backends sin soporte).
- **Gestión de slots (`CBindlessSlotAllocator`):** Asignador fijo de índices `[0 .. capacity - 1]` (por defecto `kMaxBindlessTextures = 4096`, acotado a límites de hardware en Vulkan) con reciclaje $O(1)$ mediante *free-list* y protección contra doble liberación. Los slots solo se liberan en `DestroyTextureResource` tras el drenaje diferido (*DeferredDelete*) para evitar sobrescribir descriptores aún referenciados por frames en vuelo.
- **Vulkan (Descriptor Indexing, Vulkan 1.2):** `set = 1, binding = 0` (`VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER`, `PARTIALLY_BOUND_BIT | UPDATE_AFTER_BIND_BIT`, `nonuniformEXT` y `runtimeDescriptorArray`). Enlazado una vez al inicio de `BeginScene3D` en el `m_layout3D` compartido (`set 0` = storage buffers, `set 1` = tabla global bindless).
- **Metal (Argument Buffers Tier 2):** `buffer(9)` contiene un array contiguo de `BindlessTextureEntry` (`texture2d<float> [[id(0)]]`, `sampler [[id(1)]]`) codificado con `MTLArgumentEncoder` (`supportArgumentBuffers = YES`). En `BeginScene3D` se enlaza `buffer(9)` a vertex/fragment y se declara la residencia de las texturas activas mediante `useResources:count:usage:stages:`.
- **Shaders base (`bindless.vert`/`bindless.frag` y `bindless.metal`):** Muestrean dos texturas distintas en el mismo *draw call* usando únicamente sus índices enteros (`texIndexA`, `texIndexB`) vía *push constants*.

## Render Graph ligero (F0-05, `include/render/RenderGraph.h`)
- **Contrato RHI (`include/render/Rhi3D.h` + `IRenderDevice`):**
  - Estados de recurso (`EResourceState`: `Undefined`, `ColorAttachment`, `DepthAttachment`, `ShaderRead`, `TransferSrc`, `TransferDst`, `Present`), operaciones de carga/almacenamiento (`ELoadOp`, `EStoreOp`), `RGBarrierDesc` y `RGRenderPassDesc`.
  - `IRenderDevice` expone `EmitRenderGraphBarriers`, `BeginRenderGraphPass` y `EndRenderGraphPass` con defaults no-op para backends sin soporte.
- **Declaración y Compilación (`CRenderGraph`):**
  - **Recursos:** externos (`ImportBackbuffer`, `ImportTexture`, `ImportDepthTexture`, `ImportBuffer`) y transitorios (`CreateTransientTexture`), con pool interno reutilizable entre frames tras `Reset()` y liberación explícita vía `ReleaseTransientResources`.
  - **Pases y dependencias (`CRGPassBuilder`):** `Read`, `Write`, `WriteColor` y `WriteDepth`. `Compile()` construye aristas de dependencia WAW/RAW/WAR (soportando registro fuera de orden), ejecuta ordenamiento topológico determinista de Kahn con detección de ciclos, calcula ventanas de vida `[firstOrder, lastOrder]` y genera automáticamente barreras por pase y transiciones finales.
- **Ejecución por Backend:**
  - **Vulkan (`VulkanDevice.cpp`):** suspende el pase 2D si sigue activo para emitir `vkCmdPipelineBarrier` fuera de `VkRenderPass`, inicia el `VkRenderPass` (backbuffer + `D32_SFLOAT` Reverse-Z o `RenderTexture` offscreen) con viewport negativo y enlaza la tabla Bindless.
  - **Metal (`MetalDevice.mm`):** construye `MTLRenderPassDescriptor` explícito a partir de `RGRenderPassDesc` (`MTLLoadAction` / `MTLStoreAction`, color y profundidad) y crea el `MTLRenderCommandEncoder`; las barreras son no-op aprovechando el hazard tracking del driver.
  - **Headless (`HeadlessDevice.cpp`):** valida y registra pases/barreras para pruebas unitarias y ejecución sin ventana.
- **Demo 3D (`include/render/CubeOrbitDemo.h`, CLI `--demo-cube`):** `COrbitCamera` (Right-Handed Y-Up + `PerspectiveReverseZ`) + `CCubeOrbitDemo` renderizan un cubo 3D con `mesh.vert`/`mesh.frag`/`mesh.metal` pasando por `CRenderGraph`.
