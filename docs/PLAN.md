# Plan de Implementación — Motor 3D Propio

> **Etiquetas de enrutado y verificación:**
> - `[direct]`: Sin arquitecto; implementación directa con `@cpp_dev` y verificación con `@qa_agent`.
> - `[arch: std]`: Diseño previo de headers `.h` con `@architect` (modelo estándar).
> - `[arch: deep]`: Diseño previo de headers `.h` con `@architect_deep` (modelo superior, 1 solo turno).
> - `[asan]`: Ejecutar `cmake --preset debug-asan` y `ctest --preset debug-asan` además del preset `debug` (hitos críticos de memoria y cierre de fase).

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

## Fase 5: Job System (Multithreading), Animación Esquelética y Partículas (`.psy`)
- [x] **F5-00 — Sistema de Jobs y Multithreading (Fork-Join sin asignaciones)**:
  - [x] **F5-00a** `[arch: deep]` `[asan]`: Implementar `CJobSystem` (`N - 1` worker threads, colas *lock-free* / *work-stealing*, `JobCounter` atómico con *wait-with-help* para evitar *deadlocks* y primitiva `ParallelFor(count, batchSize, fn)`). *DoD:* Test headless de estrés (10.000 jobs anidados y `ParallelFor` sobre array de 100k elementos) sin *deadlocks* ni corrupción de datos. Soporte para modo monohilo (workerCount == 0 / fallback inline).
  - [x] **F5-00b** `[arch: std]` `[asan]`: `CCommandBuffer` por *worker thread* en `ecs::CRegistry` con *flush* determinista en el *sync point* + paralelizar `CTransformHierarchy` por nivel de profundidad y lotes de raycasts del BVH. *DoD:* Test headless verificando resultados 100% idénticos a la ejecución secuencial.
  - [x] **F5-00c** `[direct]`: Carga asíncrona en `CAssetManager` despachando decodificación de `.glb`/`.fbx` y `stb_image` + mipmaps CPU en `CJobSystem`, devolviendo `Handle<T>` en estado `Loading` y subiendo a GPU/Bindless vía `FlushPendingUploads()` en el hilo principal. *DoD:* Test headless cargando múltiples assets en paralelo sin bloquear el hilo principal.
- [x] **F5-01 — Esqueletos y Clips (`.gltf` y `.fbx`)**:
  - [x] **F5-01a** `[arch: std]`: Definir `SkeletonAsset` y `AnimationClip` e implementar extracción desde `fastgltf` + test headless evaluando pose en $t = 0.5s$ sin NaNs.
  - [x] **F5-01b** `[direct]`: Implementar extracción desde `ufbx` al formato interno unificado + test headless en $t = 0.5s$ sin NaNs.
- [x] **F5-02 — Skinning en GPU** `[arch: std]`: Atributos `JOINTS_0`/`WEIGHTS_0`, evaluación paralela de poses/paletas de huesos con `ParallelFor`, subida a SSBO y skinning en Vertex Shader. *DoD:* Personaje animado corriendo en PC y móvil.
- [ ] **F5-03 — Frustum Culling y Optimización Móvil**:
  - [x] **F5-03a** `[direct]`: Frustum Culling en CPU (SIMD-friendly sobre array contiguo de AABBs repartido con `ParallelFor`) + test headless.
  - [x] **F5-03b** `[direct]`: Soporte de texturas comprimidas en RHI/loader (BC7 en PC, ASTC en móvil).
  - [ ] **F5-03c** `[direct]` `[asan]`: Panel de métricas en ImGui (draw calls, triángulos, tiempos de pase y ocupación de workers). *DoD:* Reducción medible de draw calls al girar la cámara fuera de la escena.

## Fase 6: Destrucción de Entornos (2.5D + Pre-Fracturados) y Pathfinding Dinámico
- [ ] **F6-01 — Terreno Deformable 2.5D (Heightmap + Colisión)**:
  - [ ] **F6-01a** `[arch: std]` `[asan]`: Grid contiguo de alturas (`HeightmapField`), operaciones de deformación (cráteres/excavación) y seguimiento de *dirty chunks* + test headless de consulta de altura y normal.
  - [ ] **F6-01b** `[direct]`: Actualización incremental del *vertex buffer* / *displacement* en el `RenderGraph` (solo chunks sucios) y colisión contra el heightmap en `PhysicsWorld`.
- [ ] **F6-02 — Pathfinding Dinámico (Flow Fields / Grid de Costes)**:
  - [ ] **F6-02a** `[arch: deep]` `[asan]`: Mapa de costes sincronizado con el heightmap y obstáculos estáticos/destructibles + generador de *Integration Field* y *Flow Field* (Dijkstra/BFS en array plano sin asignaciones por frame, ejecutable en `CJobSystem`). *DoD:* Test headless verifica que al abrir un hueco o crear un cráter las rutas se actualizan y los agentes flanquean.
  - [ ] **F6-02b** `[direct]`: Componente `NavAgent` en ECS + sistema de *steering* básico (paralelizado con `ParallelFor`) y visualización del Flow Field en el Debug Renderer (`F4-05b`).
- [ ] **F6-03 — Props Pre-Fracturados (Destrucción en Runtime)**:
  - [ ] **F6-03a** `[arch: std]`: Asset/componente `DestructibleProp` (malla intacta + sub-chunks pre-fracturados) con transición vía `CommandBuffer` diferido al superar el umbral de daño (desactiva intacto, instancia fragmentos con `PhysicsBodyHandle` en capa de escombros e impulso radial).
  - [ ] **F6-03b** `[direct]` `[asan]`: Notificación al mapa de costes del pathfinding (liberar celdas bloqueadas al romperse un muro) + reciclaje/despawn de escombros por tiempo para mantener el presupuesto de cuerpos rígidos.

## Fase 7: Sistema de Partículas PSY (`.psy`)
- [ ] **F7-01 — Core DOD, Contratos de Memoria y Loader `.psy` (Declarativo + Hot-Reload)**:
  - [ ] **F7-01a** `[arch: deep]` `[asan]`: Definir separación inmutable `ParticleSystemAsset` vs `ParticleSystemInstance`, jerarquía `System -> Set -> Modules`, políticas `Kill`/`Complete`, espacio `Local`/`World` y *fixed-step* opcional. Implementar `ChannelStore` SoA dinámico alineado a 32/64B (sin layout fijo ni campo `extra`, con *Namespaces* `System.`, `Set.`, `Particle.`), compactación contigua sin flag `alive` (*Overwrite-and-Pop* sobre `[0..aliveCount - 1]`), buffers *Transient* en pila L1 por *chunk* (64–128 partículas), `VfxBlackboard`/`IDataProvider` (contrato abierto a BVH/Skeletal/Gameplay) y `EventRingBuffer` por `ParticleSet`. *DoD:* Test headless verificando cero asignaciones por frame, estabilidad de *Overwrite-and-Pop* tras miles de spawns/muertes y alineación de canales.
  - [ ] **F7-01b** `[arch: std]` `[asan]`: Definir esquema JSON declarativo `.psy` (pensado para autoría e iteración directa con IA), implementar loader en `CAssetManager` con pre-horneado de LUTs (`CurveLUT` y `ColorGradientLUT` de 64–128 floats) y añadir *Hot-Reload* vía *file watcher* que recompile el asset y reinicie instancias activas en <100 ms. *DoD:* Test headless cargando `.psy` válidos/inválidos y verificando actualización en caliente sin fugas de memoria.
- [ ] **F7-02 — Emisores, Catálogo de `DataSamplers` por Chunks y Bytecode VM**:
  - [ ] **F7-02a** `[arch: std]` `[asan]`: Implementar `ParticleModule:Emitter` (*spawn rate* continuo + *bursts*, shapes: punto, esfera, caja, cono y anillo con distribución 0–100% volumen→borde, y **sub-stepping** interpolando `prevTransform -> currentTransform`) y unificar `Initializer`/`Updater` ejecutando la misma interfaz sobre `[oldAlive..newAlive)` y `[0..alive)`. *DoD:* Test headless validando distribución en borde (100%), *sub-stepping* continuo en emisores rápidos y paridad de rangos.
  - [ ] **F7-02b** `[direct]` `[asan]`: Implementar catálogo completo de `DataSamplers` procesados por *chunks* de 64–128 partículas (SIMD-friendly) con todos los `InterpolationModes` (dt, system/set/particle lifetime, atributo normalizado):
    - Generación: `Constant`, `UniformRandom`, `GaussianRandom`, `WeightedChoice`, `ParticleHash`.
    - Curvas y remapeo: `Linear` (con *easing*), `CurveLUT`, `ColorGradientLUT`, `Remap`.
    - Ruido y movimiento orgánico: `CurlNoise3D`, `SimplexNoise` (1D/3D), `Oscillator`.
    - Fuerzas y orientación: `Drag`, `PointForce` (Attractor/Repulsor), `Vortex`, `RotationFacingVelocity`, `StretchByVelocity`.
    - Texturas y externo: `Flipbook` (con factor de mezcla), `RandomSubUV`, `BlackboardParam`.
    Despachar cada `ParticleSet` activo como Job independiente en `CJobSystem`. *DoD:* Test headless de estrés simulando 50k partículas en paralelo sin NaNs ni *data races*.
  - [ ] **F7-02c** `[arch: deep]` `[asan]`: Implementar `ExpressionBytecode` (evolución de `AttributeOperatorDataSampler`): parser de expresiones legibles en el JSON `.psy` compiladas al cargar a una mini **Bytecode VM** plana ejecutable sobre *chunks* SIMD (aritmética, trig, `dot`, `cross`, `normalize`, `min/max`, `clamp`, `step`, `select` sin ramas). *DoD:* Test headless validando expresiones complejas sobre 10k partículas con resultados exactos frente a evaluación de referencia.
- [ ] **F7-03 — Pipeline de Renderizado Moderno (Vulkan + Metal, sin Geometry Shaders)**:
  - [ ] **F7-03a** `[arch: std]`: Definir layout fijo `GpuParticleRenderData` en SSBO (contrato abierto a Compute Shaders + `DrawIndirect`), soportar múltiples `RenderModules` por `ParticleSet` e implementar pase de **Sprites por SSBO + Vertex Pulling** (`6 * aliveCount` vértices) en `RenderGraph` (GLSL + MSL). Incluir **Fragment Shader con primitivas procedurales integradas** (círculo suave, anillo, destello, ruido simplex/voronoi para fuego/humo y *dissolve* por alfa) además de texturas Bindless y Flipbooks. *DoD:* Efectos procedurales y con flipbook renderizando en Vulkan y Metal sin Geometry Shaders.
  - [ ] **F7-03b** `[direct]`: Implementar **Sorting de transparencias** sin reordenar el SoA (ordenar array ligero `{distancia, índice}` y hacer *gather* ordenado al SSBO) y **Particle Cutouts** (polígono ajustado de 6–8 vértices alrededor de la silueta opaca para reducir *overdraw* en móvil). *DoD:* Transparencias correctamente ordenadas al rotar la cámara y reducción medible de *overdraw*.
  - [ ] **F7-03c** `[direct]`: Implementar `RenderModule:Mesh` (hardware instancing leyendo transform/color por `instanceID` desde el SSBO) y `RenderModule:Ribbon` (*Trails* conectando partículas consecutivas por orden de nacimiento con UVs estiradas mediante SSBO + Vertex Pulling). *DoD:* Proyectil con malla instanciada y estela en ribbon renderizando simultáneamente desde el mismo `ParticleSet`.
- [ ] **F7-04 — Sub-Emitters, Utilidades de Producción e Integración ECS/Editor**:
  - [ ] **F7-04a** `[arch: std]` `[asan]`: Implementar **Event Handlers / Sub-Emitters** consumiendo `EventRingBuffer` (*Death*, *Location* y *Collision* preparado para BVH) para disparar spawns en otros `ParticleSets`, **Warmup** (pre-simulación de *N* segundos al instanciar) y **Frustum Culling por AABB** integrado con `F5-03a`. *DoD:* Test headless de cadena Padre→Hijo (explosión + chispas al morir) y sistema con *warmup* activo en el frame 0.
  - [ ] **F7-04b** `[direct]` `[asan]`: Integrar `ParticleSystemComponent` en ECS, añadir controles en el Inspector/panel de métricas de ImGui (recarga `.psy`, partículas vivas, tiempo de simulación) y crear una batería de 3 efectos `.psy` de validación generados por IA (explosión con sub-emitters, fuego procedural con `CurlNoise3D` + `ColorGradientLUT`, e impacto con `Ribbon`). *DoD:* Escena demo estable en PC y móvil bajo ASan sin fugas ni caídas de frame.
- [ ] **F7-05 — Evolución Futura (Puertas Abiertas — Opcional / Post-MVP)**:
  - [ ] **F7-05a** `[arch: std]`: *Data Interfaces* de mundo en CPU vía `IDataProvider`: colisiones contra `CDynamicBVH` (`F4-01`), *Skeletal/Static Mesh Sampling* (`F5-01`), `RenderModule:Light` / `Decal`, LODs de simulación por distancia y presupuestos globales de partículas.
  - [ ] **F7-05b** `[arch: deep]`: Backend **GPU-Driven** (Compute Shaders escribiendo en `GpuParticleRenderData` + `DrawIndirect`, colisiones por Depth Buffer/SDF y *Grid2D/3D* con *Simulation Stages*) compilando desde el mismo JSON `.psy`.