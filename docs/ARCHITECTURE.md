# Arquitectura del Motor 3D

## Principios Core (DOD)
- **Handles Generacionales (`Handle<T>`):** `uint32_t` (20 bits índice, 12 bits generación). Prohibido usar punteros crudos o `std::shared_ptr` para referenciar entidades, recursos GPU, assets o cuerpos físicos.
- **ECS (Sparse Set):** Almacenamiento contiguo por tipo de componente, inserción/borrado $O(1)$ y *Command Buffer* diferido para cambios estructurales al final de cada fase.
- **Subsistemas desacoplados:** El ECS solo guarda handles (`MeshHandle`, `MaterialHandle`, `PhysicsBodyHandle`, `ParticleEmitterHandle`, `AudioSourceHandle`). Los datos pesados viven en pools SoA dentro de cada subsistema.
- **Comunicación:** Colas de eventos planas por frame (`EventQueue<T>`) sin callbacks virtuales ni herencia profunda.

## Render (Vulkan + Metal)
- **Coordenadas y Profundidad:** Right-Handed, Y-Up, Reverse-Z (`D32_SFLOAT`, near = 1.0, far = 0.0).
- **Bindless:** Tabla global de descriptores de texturas (Descriptor Indexing en Vulkan / Argument Buffers Tier 2 en Metal) indexada por `uint32_t` desde shaders y materiales.
- **Render Graph ligero:** Declaración de pases (Shadow, Main PBR, Offscreen Viewport, ImGui) con dependencias de lectura/escritura para generar barreras (`vkCmdPipelineBarrier`) y *load/store ops* automáticamente.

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

## Pipeline de Assets
- **AssetManager extensible:** Registro por extensión y `AssetID` (hash 64-bit de ruta virtual).
- **Geometría:** Importadores modulares (`fastgltf`, `ufbx`, `tinyobjloader`) que normalizan todo a `MeshAsset` y `SkeletonAsset` internos.
- **Materiales (`.mat`):** Asset propio en JSON con parámetros PBR, índices de textura y estado de render.
- **Partículas (`.psy`):** Extensión reservada y registrada en el `AssetManager` para el futuro sistema de partículas GPU/CPU.
- **Audio (Reservado):** Interfaz `IAudioBackend` (NullBackend por defecto), `AudioClipHandle` y componentes `AudioSource`/`AudioListener` contemplados en el registro de tipos del ECS para futura implementación sin refactorizar escenas.