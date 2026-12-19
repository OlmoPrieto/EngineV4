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

## Sparse Set ECS y Command Buffer (`ecs`)
- **`Entity` y `DeferredEntity` (`4 bytes`, `alignof == 4`, trivialmente copiables):**
  - `Entity = core::containers::Handle<EntityTag>`: reutiliza el layout generacional de 32 bits (`20 bits` índice de slot hasta `1,048,576` entidades + `12 bits` generación con `0` reservado para `Entity::Invalid()`).
  - `DeferredEntity`: handle temporal ligero (`m_uTempIndex`) devuelto por `CCommandBuffer::CreateEntity()` para adjuntar componentes o encolar operaciones sobre una entidad aún no materializada antes de `Flush()`.
- **Reflexión mínima sin RTTI (`ComponentReflection.h`):**
  - `ComponentType<TComponent>::Id()` asigna `ComponentTypeId` (`uint32_t`) deterministas mediante un contador monótono estático sin `typeid` ni `dynamic_cast` (`-fno-rtti` / `/GR-`).
  - `ComponentDescriptor` y `FieldDescriptor` (`ECS_FIELD` con `offsetof` y `EFieldType`) exponen nombre, tamaño, alineación, trivialidad y layout de campos por bytes para alimentar el futuro Inspector de ImGui (F3-03) y el Serializador JSON de escenas (F3-04), además de consultas type-erased por ID (`HasById`, `TryGetRawById`, `RemoveById`).
- **`CSparseSet<TComponent>` (`SparseSet<TComponent>`) y `SparseSetOps`:**
  - Almacenamiento denso empaquetado (`m_vctDenseEntities` + `m_vctDenseComponents`) sincronizado con tabla sparse (`m_vctSparse` indexada por `Entity::Index()`), garantizando `Emplace`, `Remove` (*swap-and-pop*), `Contains` (validando igualdad completa índice + generación) y `TryGet` en $O(1)$, y recorrido lineal contiguo en caché.
  - `SparseSetOps` encapsula punteros a función planos (`m_pfncDestroyPool`, `m_pfncRemoveEntity`, `m_pfncContainsEntity`, `m_pfncGetRaw`, `m_pfncGetConstRaw`, `m_pfncClear`, `m_pfncSize`, `m_pfncDenseEntities`) permitiendo a `CRegistry` gestionar pools heterogéneos con cero herencia, cero `virtual` y cero vtables.
- **Vistas Multi-Componente (`CView<TComponents...>` / `View<TComponents...>`):**
  - Selecciona automáticamente en construcción el *lead sparse set* de menor cardinalidad (`Size()`) para minimizar comprobaciones en intersecciones multi-componente; seguro frente a pools no registrados (`nullptr` -> vista vacía).
  - Soporta acceso `T` y `const T`, structured bindings C++20 (`for (auto [hEntity, rA, rB] : registry.View<A, B>())`) mediante `CIterator`, wrapper de compatibilidad `registry.view<A, B>()`, e iteración directa de alto rendimiento `Each([](Entity, A&, B&) { ... })`.
- **`CCommandBuffer` (`CommandBuffer`):**
  - Cola FIFO determinista de cambios estructurales diferidos al final de cada fase (`CreateEntity`, `DestroyEntity`, `Emplace<T>`, `Remove<T>` tanto sobre `Entity` vivas como sobre `DeferredEntity`).
  - Los payloads de componentes se construyen *in-place* sobre bloques lineales alineados a 64 bytes (`kArenaBlockAlignment = 64`, soportando tipos SIMD/GPU `alignas(16)` como `Mat4`, `Quat`, `Vec4` y `Frustum`) que nunca relocalizan objetos vivos si crecen, evitando *Undefined Behavior* en tipos no triviales y logrando **cero asignaciones dinámicas por frame** tras `Reserve()` (reutilizando y coalesciendo la capacidad en `Flush()` y `Clear()`).
  - Despacho 100% libre de virtuales mediante registros planos `CommandRecord` (`m_pfncApply` + `m_pfncDiscard`), garantizando destrucción determinista de payloads tanto al aplicar (`Flush`) como al descartar (`Clear` / destructor) y consulta post-flush vía `GetResolvedEntity(DeferredEntity)`.

## Pipeline de Assets
- **AssetManager extensible:** Registro por extensión y `AssetID` (hash 64-bit de ruta virtual).
- **Geometría:** Importadores modulares (`fastgltf`, `ufbx`, `tinyobjloader`) que normalizan todo a `MeshAsset` y `SkeletonAsset` internos.
- **Materiales (`.mat`):** Asset propio en JSON con parámetros PBR, índices de textura y estado de render.
- **Partículas (`.psy`):** Extensión reservada y registrada en el `AssetManager` para el futuro sistema de partículas GPU/CPU.
- **Audio (Reservado):** Interfaz `IAudioBackend` (NullBackend por defecto), `AudioClipHandle` y componentes `AudioSource`/`AudioListener` contemplados en el registro de tipos del ECS para futura implementación sin refactorizar escenas.