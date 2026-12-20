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

## Jerarquía de Escena y Componentes Core (`scene` + `audio`)
- **Handles de Subsistemas (`SceneHandles.h`):**
  - Todos los componentes de escena referencian recursos pesados mediante handles generacionales de 32 bits (`Handle<TTag>`, 4 bytes, `20 bits` índice + `12 bits` generación): `MeshHandle`, `MaterialHandle`, `PhysicsBodyHandle`, `ParticleEmitterHandle`, `ParticleEffectHandle` (`.psy`), `AudioClipHandle` y `AudioSourceHandle`, más `AssetId` (`uint64_t`, `kInvalidAssetId = 0ull`).
- **`Transform` (`192 bytes`, `alignas(16)`, 3 líneas de caché exactas de 64 bytes) y `CTransformHierarchy`:**
  - **Layout SIMD / Cache-Line Friendly:**
    - *Línea de caché 0 (`0..63`)*: TRS local (`m_v3LocalPosition`, `m_qLocalRotation`, `m_v3LocalScale`), `m_uDepth` (`uint16_t`), `m_uDirtyFlags` (`uint8_t`, bits `ETransformDirtyFlags::Local` y `World`) y árbol intrusivo doblemente enlazado mediante `ecs::Entity` (`m_hParent`, `m_hFirstChild`, `m_hNextSibling`, `m_hPrevSibling`) sin punteros crudos ni `std::vector` por nodo.
    - *Línea de caché 1 (`64..127`)*: `m_m4LocalMatrix` (`Mat4` column-major, `alignas(16)`).
    - *Línea de caché 2 (`128..191`)*: `m_m4WorldMatrix` (`Mat4` column-major, `alignas(16)`), binariamente lista para subida a UBO/SSBO en Vulkan (GLSL `mat4`) y Metal (MSL `float4x4`), con helpers espaciales Right-Handed Y-Up (`WorldPosition`, `WorldRight` `+X`, `WorldUp` `+Y`, `WorldForward` `-Z`).
  - **Operaciones Jerárquicas Seguras y Sin Asignaciones:**
    - `SetParent` y `DetachFromParent` validan que las entidades estén vivas y posean `Transform`, rechazan auto-parentesco y ciclos (`IsAncestorOf` acotado), toleran padres previamente destruidos en `CRegistry` y recalculan `m_uDepth` en todo el subárbol de forma iterativa en tiempo $O(N_{\text{subárbol}})$ y memoria auxiliar $O(1)$ recorriendo enlaces intrusivos (sin recursión ni `new`/`malloc`).
  - **Propagación DOD Top-Down Ordenada por Profundidad (`UpdateWorldTransforms`):**
    1. Repara huérfanos cuyos padres hayan sido destruidos directamente en `CRegistry` (reseteando enlaces colgantes, ajustando `m_uDepth` desde `0` y marcando `World` sucio).
    2. Agrupa los índices densos de `CSparseSet<Transform>` por `m_uDepth` (`0, 1, 2, ...`) mediante *counting sort* $O(N + D)$ sobre buffers scratch planos preasignados (`Reserve()`), logrando **cero asignaciones dinámicas por frame** en estado estacionario.
    3. Procesa nivel por nivel desde la raíz (`depth == 0`) hacia las hojas: recalcula `m_m4LocalMatrix` únicamente si `ETransformDirtyFlags::Local` está activo, recalcula `m_m4WorldMatrix` únicamente si `Local`/`World` está activo o si el padre actualizó su matriz mundo en el nivel `depth - 1` (`m_vctWorldUpdatedThisPass`), y limpia `m_uDirtyFlags`.
- **Componentes POD Desacoplados y Registro de Reflexión (`RegisterSceneComponents`):**
  - `MeshRenderer` (`16 bytes`): contiene exclusivamente `MeshHandle`, `MaterialHandle`, `m_uLayerMask` y flags booleanos de visibilidad/sombras (`m_bVisible`, `m_bCastShadows`, `m_bReceiveShadows`), sin acoplamiento a Vulkan/Metal.
  - `ParticleEmitter` (`24 bytes`, `kParticleAssetExtension = ".psy"`): componente stub con `ParticleEmitterHandle`, `ParticleEffectHandle`, `AssetId m_uPsyAssetId` y controles básicos de reproducción/emisión para estabilizar el esquema de escenas antes de F5-03.
  - `AudioSource` (`40 bytes`) y `AudioListener` (`8 bytes`): componentes POD sincronizables con `audio::IAudioBackend`.
  - `audio::IAudioBackend` y `audio::CNullAudioBackend` (`NullAudioBackend`): contrato de audio `noexcept` y sin RTTI en coordenadas Right-Handed Y-Up (`Vec3`/`Quat`). `CNullAudioBackend` reutiliza `core::containers::CResourcePool` para emitir `AudioSourceHandle` generacionales reales y detectar handles obsoletos (*use-after-free*) en modo headless sin dependencias de hardware ni librerías externas.
  - `RegisterSceneComponents(ecs::CRegistry&)` registra los 5 componentes con descriptores completos `ECS_FIELD(...)` para el futuro Inspector ImGui (F3-03) y Serializador JSON (F3-04).

## Pipeline de Assets
- **AssetManager extensible (`assets`, F1-03, `include/assets/AssetTypes.h`, `AssetLoader.h`, `AssetManager.h`):**
  - **`AssetID` (`uint64_t`, `kInvalidAssetID = 0`):** Hash determinista FNV-1a de 64 bits sobre la ruta virtual normalizada (`NormalizeAssetPath`: separadores `/`, minúsculas ASCII, sin `./` o `/` iniciales, sin `//` duplicados), compartido con `scene::AssetId`.
  - **Handles Generacionales y `AssetHandleTraits`:** Cada tipo `TAsset` se almacena en su propio `core::containers::CResourcePool<AssetEntry<TAsset>, TagType>` gestionado de forma *type-erased* mediante tabla de punteros a función (`AssetStorageOps`, sin virtuales ni RTTI). La macro `ASSETS_BIND_HANDLE_TAG(TAsset, TTag)` vincula tipos de assets directamente con los handles de escena (`scene::MeshHandle`, `scene::MaterialHandle`, `scene::ParticleEffectHandle`, `scene::AudioClipHandle`) con deducción automática de plantilla en `Get`/`IsLoaded`/`Unload`/`GetAssetId`/`GetVirtualPath`.
  - **Registro modular de loaders (`IAssetLoader<TAsset>`):** Registro por una o varias extensiones normalizadas (`.gltf`/`.glb`, `.fbx`, `.obj`, `.mat`, `.psy`), con `AssetLoadContext` (incluyendo `CAssetManager*` para carga reentrante de sub-assets), detección de `EAssetLoadStatus` sin excepciones (`Success`, `InvalidPath`, `LoaderNotFound`, `TypeMismatch`, `LoadFailed`, `PoolFull`), deduplicación en caché por `AssetID` y descarga determinista por handle (`Unload`), por ID (`UnloadById`) o global (`UnloadAll`) invocando el hook `Unload()` del loader y avanzando la generación del slot para invalidar handles obsoletos.
- **Geometría (`MeshAsset` e `IMeshImporter`, F1-04a, `include/assets/MeshAsset.h`, `MeshImporter.h`):**
  - **Dependencias privadas vía CMake `FetchContent`:** `fastgltf::fastgltf`, `ufbx::ufbx` y `tinyobjloader_c` se declaran en `CMakeLists.txt` vía `FetchContent` (reutilizando submódulos locales en `dependencies/` cuando existen, con fallback a repositorio Git) y se enlazan como `PRIVATE` a `engine_core` para impedir que sus tipos se filtren fuera de `src/assets/`.
  - **`MeshVertex` (`48 bytes`, `alignas(16)`, cero *padding* implícito):** `Vec3 m_v3Position` (`offset 0`), `Vec3 m_v3Normal` (`offset 12`), `Vec2 m_v2Uv` (`offset 24`), `Vec4 m_v4Tangent` (`offset 32`, `xyz` = tangente unitaria, `w` = *handedness* de bitangente `+1/-1` según convención glTF 2.0 / MikkTSpace), normalizado a espacio Right-Handed Y-Up y *winding* CCW.
  - **`MeshSubmesh` (`40 bytes`, POD) y `MeshAsset`:** Índices `uint32_t`, submeshes por rango contiguo (`m_uFirstIndex`, `m_uIndexCount`, `m_uBaseVertex`, `m_uMaterialSlot`, `m_oLocalBounds`), `AABB m_oLocalBounds` local y utilidades deterministas `GenerateMissingNormals()`, `GenerateMissingTangents()` (ortogonalización Gram-Schmidt + fallback determinista ante UVs degeneradas), `RecalculateBounds()` y `Finalize()`. Vinculado directamente a `scene::MeshHandle` mediante `ASSETS_BIND_HANDLE_TAG(assets::MeshAsset, scene::MeshTag)`.
  - **`IMeshImporter`:** Subcontrato de `IAssetLoader<MeshAsset>` con `ImportFile(std::string_view, MeshAsset&)` para desacoplar todos los importadores (`.gltf`/`.glb`, `.fbx`, `.obj`) tanto al usarse con `CAssetManager` como en pruebas headless directas.
  - **Importadores `.obj` y `.gltf`/`.glb` (F1-04b, `include/assets/ObjMeshImporter.h`, `GltfMeshImporter.h`):**
    - `CObjMeshImporter` (`src/assets/ObjMeshImporter.cpp`): respaldado de forma privada por `tinyobjloader_c` (`tiny_obj_c.h` con guarda RAII `tobj_scene_free_f`), triangula quads/polígonos por *fan* CCW, deduplica vértices por tupla `(v, vn, vt)`, agrupa `MeshSubmesh` por `material_id` y ejecuta `Finalize()`.
    - `CGltfMeshImporter` (`src/assets/GltfMeshImporter.cpp`): respaldado de forma privada por `fastgltf` (`fastgltf::Parser` + `GltfDataBuffer::FromPath`, compatible con `.gltf` y `.glb` sin excepciones ni RTTI), recorre la jerarquía de nodos aplicando transformaciones en Right-Handed Y-Up (invirtiendo *winding* y quiralidad `w` de tangentes en reflexiones de determinante negativo y transformando normales con la traspuesta de la inversa lineal), valida límites de *accessors*, genera índices secuenciales si la primitiva no está indexada y emite un `MeshSubmesh` por primitiva antes de `Finalize()`.
  - **Importador `.fbx` (F1-04c, `include/assets/FbxMeshImporter.h`):**
    - `CFbxMeshImporter` (`src/assets/FbxMeshImporter.cpp`): respaldado de forma privada por `ufbx` (`ufbx_load_file_len` con guarda RAII `ufbx_free_scene`), normaliza ejes y unidades a Right-Handed Y-Up en metros (`ufbx_axes_right_handed_y_up`, `target_unit_meters = 1.0`, `UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY`), aplica `geometry_to_world` por nodo (invirtiendo *winding* y quiralidad de tangentes en reflexiones de determinante negativo y transformando normales con la traspuesta de la inversa lineal), triangula polígonos arbitrarios con `ufbx_triangulate_face`, divide submeshes por `material_parts`, deduplica vértices por tupla de índices de atributos y ejecuta `Finalize()`.
- **Materiales (`.mat`, F1-05a, `include/assets/MaterialAsset.h`, `MaterialLoader.h`):**
  - **`MaterialTextureSlot`:** Referencia a un mapa de textura almacenando ruta virtual normalizada (`m_sPath`), `AssetID` determinista (`m_uAssetId`) e índice global Bindless en tiempo de ejecución (`m_uBindlessIndex`, inicializado a `kInvalidBindlessIndex = 0xFFFFFFFFu` para su resolución GPU en F1-05b sin acoplar headers de `assets` a headers RHI).
  - **`MaterialAsset` y esquema JSON v1 (`kMaterialSchemaVersion = 1`):** Asset PBR Metallic-Roughness vinculado directamente a `scene::MaterialHandle` mediante `ASSETS_BIND_HANDLE_TAG(assets::MaterialAsset, scene::MaterialTag)`. Contiene los 5 slots de textura (`albedo`, `metallic`, `roughness`, `normal`, `emissive`), factores escalares/color (`albedoFactor` `Vec4`, `metallicFactor`, `roughnessFactor`, `normalScale`, `emissiveFactor` `Vec3`) y estado de transparencia/rasterizado (`EMaterialAlphaMode`: `Opaque`/`Mask`/`Blend`, `alphaCutoff`, `doubleSided`), con validación determinista de finitud y rangos (`IsValid()`).
  - **`CMaterialLoader` (`IAssetLoader<MaterialAsset>`):** Loader y serializador modular `.mat` respaldado de forma privada por `nlohmann::json` (enlazado `PRIVATE` vía `FetchContent` en `engine_core`, sin fugas en headers públicos, sin excepciones ni RTTI). Expone `Load`/`Unload` para integración con `CAssetManager` y helpers estáticos `LoadFromFile`, `LoadFromJsonString`, `SerializeToJsonString` y `SaveToFile` para pruebas headless y el futuro editor `.mat` en vivo (F3-03b).
- **Partículas (`.psy`):** Extensión reservada y registrada en el `AssetManager` para el futuro sistema de partículas GPU/CPU.
- **Audio (Reservado):** Interfaz `IAudioBackend` (NullBackend por defecto), `AudioClipHandle` y componentes `AudioSource`/`AudioListener` contemplados en el registro de tipos del ECS para futura implementación sin refactorizar escenas.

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
