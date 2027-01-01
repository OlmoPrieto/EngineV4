# Plan de Implementación — Motor 3D Propio (EngineV4)

> **Etiquetas de enrutado y verificación:**
> - `[direct]`: Sin arquitecto; implementación directa con `@cpp_dev` y verificación con `@qa_agent`.
> - `[arch: std]`: Diseño previo de headers `.h` con `@architect` (modelo estándar).
> - `[arch: deep]`: Diseño previo de headers `.h` con `@architect_deep` (modelo superior, 1 solo turno).
> - `[asan]`: Ejecutar `cmake --build --preset debug-asan --target <Target>` y `ctest --preset debug-asan -R "<Patron>"` (o la suite completa en cierres de fase) además del preset `debug`.
>
> **Targets del motor:** PC, consolas, Meta Quest (XR), Android e iOS. Todas las interfaces de plataforma, entrada, UI, ciclo de vida, cooking y VFS deben permanecer desacopladas y extensibles para estos entornos.

## Fase 0: Cimientos DOD, Handles y RHI Moderno (Completada)
- [x] **F0-01** — Librería matemática 3D (`core/math`, Reverse-Z, Right-Handed).
- [x] **F0-02** — Handles Generacionales (`Handle<T>`), `ResourcePool<T>` y `EventQueue<T>`.
- [x] **F0-03** — RHI 3D: Depth Buffer (`D32_SFLOAT` Reverse-Z), Culling y ring-buffers (Vulkan + Metal).
- [x] **F0-04** — Infraestructura Bindless (Descriptor Indexing / Argument Buffers).
- [x] **F0-05** — `RenderGraph` ligero con barreras automáticas y pase 3D base.

## Fase 1: Sparse Set ECS y Pipeline de Assets (Completada)
- [x] **F1-01** — Sparse Set ECS (`Registry`, `CommandBuffer` diferido y metadatos de reflexión).
- [x] **F1-02** — Jerarquía de `Transform`, `MeshRenderer` y stubs de Audio/Partículas (`.psy`).
- [x] **F1-03** — `AssetManager` con caché por handle y registro modular de loaders.
- [x] **F1-04** (`a`/`b`/`c`) — Importadores de mallas `.obj` (`tinyobjloader`), `.gltf`/`.glb` (`fastgltf`) y `.fbx` (`ufbx`) normalizados a `MeshAsset`.
- [x] **F1-05** (`a`/`b`) — Esquema JSON `.mat`, loader de texturas (`stb_image` + mipmaps) y subida a tabla Bindless.

## Fase 2: Editor Mínimo Viable (Dear ImGui + ImGuizmo) (Completada)
- [x] **F2-01** — Pase de Dear ImGui (docking) en el `RenderGraph` (Vulkan + Metal).
- [x] **F2-02** — Viewport Offscreen (`CViewport`, textura `Color + Depth` redimensionable con borrado diferido).
- [x] **F2-03** (`a`/`b`/`c`) — Paneles de Jerarquía/Inspector por reflexión, editor de `.mat` en vivo e integración de ImGuizmo.
- [x] **F2-04** (`a`/`b`) — Raycast picking sobre `AABB` en el viewport y serialización/deserialización JSON de escenas ECS.

## Fase 3: Iluminación PBR y Sombras (sobre Render Graph) (Completada)
- [x] **F3-01** — Pase PBR Metallic-Roughness (GLSL + MSL) con BRDF Cook-Torrance, SSBO de materiales y texturas Bindless.
- [x] **F3-02** — Sistema de Luces (1 direccional + hasta 64 puntuales) sincronizado desde ECS a SSBO global.
- [x] **F3-03** (`a`/`b`) — Pase de Shadow Mapping direccional Reverse-Z en `RenderGraph` (`DEPTH_ATTACHMENT -> SHADER_READ`), muestreo en shaders GLSL/MSL con PCF 3x3 y *normal offset bias*.

## Fase 4: Físicas y Colisiones Custom (DOD / Headless-first) (Completada)
- [x] **F4-01** — Broadphase (`CDynamicBVH` en pool contiguo con *fat AABBs* y `CollisionLayer`/`CollisionMask`).
- [x] **F4-02** — Narrowphase de Primitivas (Esfera, AABB, OBB y Cápsula con `ContactManifold`).
- [x] **F4-03** (`a`/`b`) — GJK + EPA para Cascos Convexos (intersección y profundidad de penetración).
- [x] **F4-04** (`a`/`b`) — Solver de Cuerpos Rígidos SoA (`CPhysicsWorld`) con impulsos secuenciales, fricción de Coulomb y Baumgarte.
- [x] **F4-05** (`a`/`b`) — Raycasts, Sweeps de cápsula, pase de líneas debug en `RenderGraph` (GLSL + MSL) y controlador de cápsula sobre suelo y rampas.

## Fase 5: Job System (Multithreading), Animación Esquelética (Completada)
- [x] **F5-00** (`a`/`b`/`c`) — `CJobSystem` lock-free/work-stealing (`ParallelFor`), `CCommandBuffer` por worker en ECS, paralelización de `CTransformHierarchy`/BVH y carga asíncrona en `CAssetManager`.
- [x] **F5-01** (`a`/`b`) — `SkeletonAsset` y `AnimationClip` con extracción unificada desde `fastgltf` y `ufbx`.
- [x] **F5-02** — Skinning en GPU (`JOINTS_0`/`WEIGHTS_0`, evaluación paralela de poses con `ParallelFor`, SSBO y Vertex Shader).
- [x] **F5-03** (`a`/`b`/`c`) — Frustum Culling SIMD en CPU con `ParallelFor`, texturas comprimidas BC7/ASTC (`.ktx`/`.dds`) y panel de métricas en ImGui con telemetría de render y workers.

## Fase 6: Sistema de Partículas PSY (`.psy`) — Spec: `docs/PLAN_PSY.md` (Completada)
> *Nota: La evolución Post-MVP de partículas (Data Interfaces CPU, Light/Decal, LODs y Backend GPU-Driven) se ha movido a `FUTURE_PLAN-DO_NOT_IMPLEMENT.md` (Fase 14).*

- [x] **F6-01 — Core DOD, Ciclo de Vida y Loader `.psy` (Declarativo + Hot-Reload)**:
  - [x] **F6-01a** `[arch: deep]` `[asan]`: Implementar `ChannelStore` SoA dinámico alineado a 32/64B, `ParticleID`/`ribbonId`, PRNG PCG32 por set, buffers *Transient* en pila L1 y compactación dual sin flag `alive` (*Overwrite-and-Pop* y *Ring-Buffer* FIFO con iterador de 1–2 *spans*). Ver `docs/PLAN_PSY.md` §1. *DoD:* Test headless sin asignaciones por frame verificando alineación, estabilidad de IDs y paridad de *Overwrite-and-Pop*/*Ring-Buffer* con *wrap-around*.
  - [x] **F6-01b** `[arch: deep]` `[asan]`: Implementar separación `ParticleSystemAsset`/`Instance` (estados, `autoDestroy`, *pooling*), reloj anti *spiral of death*, `VfxBlackboard`/`IDataProvider`, `EventRingBuffer` de doble buffer *lock-free* y el *tick* determinista de 7 pasos. Ver `docs/PLAN_PSY.md` §2. *DoD:* Test headless verificando ciclo de vida, determinismo por `seed`, doble buffer de eventos y ausencia de NaNs en bordes.
  - [x] **F6-01c** `[arch: std]` `[asan]`: Implementar esquema JSON `.psy`, loader en `CAssetManager` con pre-horneado de LUTs HDR, validación con *rollback*, *hook* de compilación para `F6-02c` y *Hot-Reload* asíncrono (`F5-00c`) sin invalidar `Handle<T>`. Ver `docs/PLAN_PSY.md` §3. *DoD:* Test headless de `.psy` válidos/inválidos (*rollback* sin crash) y recarga en caliente en <100 ms sin fugas.
- [x] **F6-02 — Emisores, `DataSamplers` por Chunks y Bytecode VM**:
  - [x] **F6-02a** `[arch: std]` `[asan]`: Implementar `ParticleModule:Emitter` (*spawn rate*, *bursts*, shapes 0–100%, *sub-stepping*, `inheritVelocityFactor`, escala padre) e interfaz unificada `Initializer`/`Updater` sobre el iterador de 1–2 *spans* de `F6-01a`. Ver `docs/PLAN_PSY.md` §4.1. *DoD:* Test headless validando borde al 100%, *sub-stepping* continuo y paridad con *wrap-around*.
  - [x] **F6-02b** `[direct]` `[asan]`: Implementar catálogo completo de `DataSamplers` por *chunks* (64–128 partículas) y despacho paralelo por `ParticleSet` en `CJobSystem`. Ver `docs/PLAN_PSY.md` §4.2. *DoD:* Test headless de estrés con 50k partículas en paralelo y `seed` determinista sin NaNs ni *data races*.
  - [x] **F6-02c** `[arch: deep]` `[asan]`: Implementar `ExpressionBytecode` (parser de expresiones `.psy` conectado al *hook* de `F6-01c` + mini Bytecode VM plana SIMD-friendly). Ver `docs/PLAN_PSY.md` §4.3. *DoD:* Test headless validando expresiones complejas sobre 10k partículas frente a evaluación de referencia.
- [x] **F6-03 — Pipeline de Renderizado Moderno (Vulkan + Metal, Reverse-Z, sin Geometry Shaders)**:
  - [x] **F6-03a** `[arch: deep]`: Definir `GpuParticleRenderData` en SSBO con ring-buffer (`F0-03`), precalentado de *PSOs*, pases **Opaco/`AlphaTest`** y **Transparente** en `RenderGraph` (GLSL + MSL), gestión de Depth para **Soft Particles** (Vulkan `DEPTH_STENCIL_READ_ONLY` / Metal copia de profundidad) y **Vertex Pulling** base con `indexCountPerSprite` variable. Ver `docs/PLAN_PSY.md` §5.1. *DoD:* Sprites opacos, transparentes y *soft particles* renderizando en Vulkan y Metal sin conflictos de Depth ni tirones de PSO.
  - [x] **F6-03b** `[direct]`: Implementar modos de *Billboard* (`CameraFacing`, `VelocityAligned`, `WorldAligned`, `Axial`), `pivot`/`roll`, modo *Lit* opcional (`F3-02`), primitivas procedurales en Fragment Shader y *Flipbook blending* con `Clamp` UV. Ver `docs/PLAN_PSY.md` §5.2. *DoD:* Efectos procedurales y con flipbook renderizando en Vulkan y Metal.
  - [x] **F6-03c** `[direct]`: Implementar sorting de transparencias a dos niveles (global + intra-set sin reordenar SoA) y **Particle Cutouts** (polígono de 6–8 vértices desde `.psy` o precalculado por *convex hull* alfa en loader, alimentando `indexCountPerSprite` de `F6-03a`). Ver `docs/PLAN_PSY.md` §5.3. *DoD:* Transparencias ordenadas al rotar cámara y reducción medible de *overdraw*.
  - [x] **F6-03d** `[direct]`: Implementar `RenderModule:Mesh` (hardware instancing desde SSBO en pase opaco/transparente) y `RenderModule:Ribbon` (*Trails* desde *Ring-Buffer* de `F6-01a` respetando cortes por `ribbonId` vía Vertex Pulling). Ver `docs/PLAN_PSY.md` §5.4. *DoD:* Set con `Mesh` + `Sprite` simultáneos y set con múltiples cintas `Ribbon` independientes en Vulkan y Metal.
- [x] **F6-04 — Sub-Emitters, Utilidades de Producción e Integración ECS/Editor**:
  - [x] **F6-04a** `[arch: std]` `[asan]`: Implementar **Event Handlers / Sub-Emitters** sobre el doble buffer de `F6-01b`, **Warmup** y **Frustum Culling por AABB** (`Fixed`/`Dynamic Bounds` integrado con `F5-03a`). Ver `docs/PLAN_PSY.md` §6.1. *DoD:* Test headless de cadena Padre→Hijo en paralelo sin *data races* y *warmup* activo en frame 0.
  - [x] **F6-04b** `[direct]` `[asan]`: Integrar `ParticleSystemComponent` en ECS, controles ImGui (`Play/Pause/Restart/Burst`, `Scrubbing` determinista por reset + `Warmup` de `F6-04a`), debug draw (`F4-05b`), métricas (`F5-03c`) y 3 efectos `.psy` de validación generados por IA. Ver `docs/PLAN_PSY.md` §6.2. *DoD:* Escena demo estable en PC y móvil bajo ASan sin fugas ni caídas de frame.

## Fase 7: Capa de Aplicación de Juego y Runtime de Producción (Completada)
- [x] **F7-01** (`a`/`b`) — `CInputSystem` por acciones (teclado, ratón, gamepad, táctil, poses 6DoF, contextos apilables e inyección virtual) y `CUserSettingsStorage` (`user_settings.json` multiplataforma con merge no destructivo).
- [x] **F7-02** (`a`/`b`) — Audio espacial 3D sobre `miniaudio` con buses (`Master`, `SFX`, `Music`, `UI`, `Voice`), streaming, suspend/resume y componentes ECS `AudioSource`/`AudioListener`.
- [x] **F7-03** (`a`/`b`) — Sistema de prefabs (`CPrefabAsset` en `CAssetManager` + `CCommandBuffer`) y Play-In-Editor (PIE) con snapshot/restauración determinista y hook de sesión de juego.
- [x] **F7-04** (`a`/`b`) — UI In-Game (HUD) independiente de Dear ImGui en `CRenderGraph` (SDF/MSDF, layout por anchors, Safe Area, World-Space XR) y `CUiNavigation` multi-input con controles táctiles virtuales.
- [x] **F7-05** (`a`/`b`/`c`) — `IGameApp`, `game.json`, `CGameStateMachine`, `CSceneManager` con carga asíncrona, soporte multi-raíz en `CAssetManager` y plantilla `games/template_game/`.

## Fase 8: Binarización Estándar, Asset Cooker (`engine_cooker`) y Empaquetado (`.pak`)
*Cierra el pipeline de producción para distribuir juegos en PC, consolas, Meta Quest, Android e iOS (`shipping`) sin dependencias de importadores fuente ni editor.*

- [ ] **F8-01 — Formato Binario Estándar Extensible y Codecs Genéricos**:
  - [ ] **F8-01a** `[arch: deep]` `[asan]`: Definir el contenedor binario estándar del motor (`AssetBinaryHeader`: `Magic`, `ContainerVersion`, `AssetTypeId` FourCC/hash, `SchemaVersion`, `PlatformTag` extensible [`Generic`, `PC_Vulkan`, `iOS_Metal`, `Android_Vulkan`, `Quest_Vulkan` + ranuras reservadas para perfiles de consola], `Alignment`, `PayloadSize`, `XXHash64` y tabla opcional de *chunks*/secciones con nombre+offset para añadir campos sin romper lectores), junto a `CBinaryWriter`/`CBinaryReader` y un registro extensible `CAssetCodecRegistry` que valide versiones y rechace de forma segura esquemas incompatibles. *DoD:* Test headless verificando *round-trip* sin asignaciones innecesarias, alineación de buffers, detección de corrupción por checksum, rechazo limpio ante cambio de `SchemaVersion` y registro de un asset ficticio nuevo sin modificar el formato base.
  - [ ] **F8-01b** `[direct]` `[asan]`: Implementar los codecs binarios **independientes de plataforma** (`PlatformTag::Generic`, sin dependencias de importadores ni JSON) sobre el formato estándar de `F8-01a` para todos los assets activos del motor: `MeshAsset` (`.meshb`), `SkeletonAsset`/`AnimationClip` (`.skelb`/`.animb`), materiales (`.matb`), partículas `.psy` (`.psyb` con LUTs, bytecode y *cutouts* pre-horneados), escenas ECS (`.sceneb`), prefabs (`.prefabb`), fuentes UI SDF/MSDF (`.fontb`, métricas + metadatos de atlas), audio empaquetado (`.audiob`) y manifiesto/bindings cocinados (`game.bin`/`.inputb`). *DoD:* Test headless verificando paridad bit a bit (o dentro de epsilon) entre carga desde formato fuente y carga desde binario genérico en todos los tipos de asset.
- [ ] **F8-02 — Herramienta Standalone Binarizadora (`engine_cooker`)**:
  - [ ] **F8-02a** `[arch: std]` `[asan]`: Crear el ejecutable CLI independiente `engine_cooker` (con soporte `--game <ruta_proyecto>` para cocinar assets de motor + juego) con registro modular de *cookers*, interfaz extensible `IPlatformCookerTarget` (para enchufar nuevos targets o SDKs propietarios de consola sin modificar el núcleo), manifiesto de dependencias y caché incremental (hash de archivo fuente + `SchemaVersion` + versión de herramienta), separando estrictamente las salidas en `cooked/generic/` (compartida entre plataformas, optimizando caché de vértices en mallas y pre-horneando `.psy` y fuentes UI) y `cooked/<target>/` (assets dependientes de plataforma). *DoD:* Re-ejecutar `engine_cooker` sin cambios completa en <1 s omitiendo assets al día; incrementar la `SchemaVersion` de un tipo de asset re-cocina únicamente los assets de ese tipo.
  - [ ] **F8-02b** `[direct]` `[asan]`: Implementar sobre `IPlatformCookerTarget` los *cookers* **dependientes de plataforma** para los targets abiertos actuales usando el contenedor estándar (`PlatformTag` por target): `pc-vulkan` (texturas y atlas SDF con mipmaps comprimidas a BC7 + shaders GLSL a SPIR-V), `android-vulkan` y `quest-vulkan` (texturas y atlas SDF con mipmaps comprimidas a ASTC + shaders GLSL a SPIR-V) e `ios-metal` (texturas y atlas SDF comprimidas a ASTC en cualquier host + shaders MSL a `.metallib` en macOS/CI, con fallback a fuente MSL empaquetada si se cocina desde Windows/Linux). *DoD:* El CLI genera árboles `cooked/generic/`, `cooked/pc-vulkan/`, `cooked/android-vulkan/`, `cooked/quest-vulkan/` y `cooked/ios-metal/` completos desde assets fuente y valida cabeceras y checksums de salida.
- [ ] **F8-03 — Empaquetado `.pak` por Plataforma, VFS y Build de Producción (`shipping`)**:
  - [ ] **F8-03a** `[arch: std]` `[asan]`: Implementar el empaquetador `.pak` en `engine_cooker --pack <target>` combinando `cooked/generic/` + `cooked/<target>/` en un único paquete por plataforma con tabla de índices por hash de 64 bits, soporte de alineación y compresión rápida por bloque (LZ4/Zstd), junto a `CVirtualFileSystem` con capa de montaje abstraída por plataforma (filesystem estándar en PC/consolas, bundle en iOS y `AAssetManager`/APK-OBB en Android y Meta Quest; resolución transparente entre directorios sueltos con *Hot-Reload* en desarrollo y `.pak` en producción), integrado en `CAssetManager` asíncrono (`F5-00c`), `CSceneManager` (`F7-05b`) y un adaptador `ma_vfs` para streaming de audio en `miniaudio` (`F7-02a`). *DoD:* Test headless cargando en paralelo una escena completa con prefabs, UI, audio en streaming y texturas/shaders de plataforma desde un único `.pak` bajo ASan sin fugas ni colisiones de hash.
  - [ ] **F8-03b** `[direct]` `[asan]`: Añadir preset CMake `shipping` multiplataforma (PC, Android/Meta Quest, iOS y listo para toolchains de consola) que compile fuera Dear ImGui, ImGuizmo, PIE (`F7-03b`), *Hot-Reload*, `DebugRenderer` (`F4-05b`) y todos los importadores/loaders de assets fuente (`ufbx`, `fastgltf`, `tinyobjloader`, `stb_image` y loaders JSON de `.mat`/`.psy`/`.scene`/`.prefab`), arrancando únicamente desde `.pak` cocinados y conservando exclusivamente el parser JSON ligero para `user_settings.json` en disco (`F7-01b`). *DoD:* Ejecutable `shipping` de `template_game` en PC y móvil arrancando y ejecutando el bucle completo desde `.pak` con reducción medible de tamaño de binario y tiempo de arranque frente a builds de desarrollo.