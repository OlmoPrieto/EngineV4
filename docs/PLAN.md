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

## Fase 2: Editor Mínimo Viable (Dear ImGui + ImGuizmo)
- [x] **F2-01** — Pase de Dear ImGui (docking) en el `RenderGraph` (Vulkan + Metal).
- [x] **F2-02** — Viewport Offscreen (`CViewport`, textura `Color + Depth` redimensionable con borrado diferido).
- [ ] **F2-03 — Jerarquía, Inspector, Editor de `.mat` y Gizmos**:
  - [ ] **F2-03a** `[direct]`: Paneles de Jerarquía e Inspector automático por reflexión de componentes.
  - [ ] **F2-03b** `[direct]`: Selector de `.mat` y editor de `.mat` en vivo con guardado a disco.
  - [ ] **F2-03c** `[direct]`: Integración de **ImGuizmo** (Trasladar/Rotar/Escalar) actualizando el render en tiempo real.
- [ ] **F2-04 — Raycast Picking y Serialización de Escenas**:
  - [ ] **F2-04a** `[direct]`: Selección de entidades por rayo desde el viewport contra `AABB` (con feedback visual de selección en Jerarquía/Inspector).
  - [ ] **F2-04b** `[direct]` `[asan]`: Guardado y carga de escenas ECS en JSON (incluyendo referencias a `.mat`, `.psy` y stubs de audio). *DoD:* Test unitario serializa y deserializa una escena completa con igualdad exacta.

## Fase 3: Iluminación PBR y Sombras (sobre Render Graph)
- [ ] **F3-01 — Pase PBR Metallic-Roughness (GLSL + MSL)** `[direct]`: BRDF Cook-Torrance (GGX, Schlick-Fresnel, Smith) leyendo parámetros de un SSBO de materiales y texturas vía índices Bindless. Diseñar el layout `std430` / `alignas(16)` dejando hueco limpio para el SSBO de luces de `F3-02`. *DoD:* Esferas con distintos `.mat` responden correctamente a luz direccional.
- [ ] **F3-02 — Sistema de Luces (Direccional + Puntuales)** `[direct]`: Componente `Light` en ECS sincronizado a un SSBO global por frame (1 direccional + hasta 64 puntuales). *DoD:* Escena con múltiples luces puntuales corriendo a 60+ FPS.
- [ ] **F3-03 — Pase de Shadow Mapping**:
  - [ ] **F3-03a** `[arch: deep]`: Añadir el pase de profundidad direccional al `RenderGraph` y verificar las barreras de transición `DEPTH_ATTACHMENT -> SHADER_READ` en Vulkan/Metal.
  - [ ] **F3-03b** `[direct]` `[asan]`: Integrar el muestreo del shadow map en shaders (PCF 3x3 y *normal offset bias*) validando sombras limpias sin *shadow acne* ni errores de sincronización.

## Fase 4: Físicas y Colisiones Custom (DOD / Headless-first)
- [ ] **F4-01 — Broadphase (Dynamic BVH en pool contiguo)** `[arch: std]` `[asan]`: BVH dinámico con *fat AABBs* usando índices enteros (sin punteros) y soporte para capas/máscaras de colisión (`CollisionLayer` / `uint32_t mask`). *DoD:* Test headless con 1.000 AABBs coincide 100% con fuerza bruta $O(N^2)$.
- [ ] **F4-02 — Narrowphase de Primitivas** `[arch: std]`: Intersección y `ContactManifold` para Esfera, AABB y Cápsula. *DoD:* Batería de tests unitarios cubriendo casos límite.
- [ ] **F4-03 — GJK + EPA para Cascos Convexos**:
  - [ ] **F4-03a** `[arch: deep]`: Implementar GJK para detección de intersección en cascos convexos + tests unitarios.
  - [ ] **F4-03b** `[arch: deep]`: Implementar EPA para profundidad de penetración + tests unitarios con cubos rotados y poliedros convexos.
- [ ] **F4-04 — Solver de Cuerpos Rígidos (SoA + Impulsos Secuenciales)**:
  - [ ] **F4-04a** `[arch: std]`: Pool SoA de cuerpos rígidos (con `CollisionLayer` / `uint32_t mask` para filtrar escombros y raycasts), paso fijo `1/60s`, gravedad y sincronización `PhysicsWorld <-> ECS Transform` vía `PhysicsBodyHandle`.
  - [ ] **F4-04b** `[arch: deep]` `[asan]`: Solver de impulsos secuenciales (restitución, fricción de Coulomb, Baumgarte) + test de pila de 5 cajas estable tras 300 frames simulados.
- [ ] **F4-05 — Raycasts, Sweeps y Debug Renderer**:
  - [ ] **F4-05a** `[arch: std]`: Consultas de rayo y cápsula (*sweeps*) contra el BVH respetando `CollisionLayer` + tests headless.
  - [ ] **F4-05b** `[direct]` `[asan]`: Pase de líneas debug en el `RenderGraph` (GLSL + MSL) para visualizar AABBs, colisionadores y vectores. *DoD:* Cápsula caminando sobre suelo y rampas en el editor.

## Fase 5: Animación Esquelética y Sistema de Partículas (`.psy`)
- [ ] **F5-01 — Esqueletos y Clips (`.gltf` y `.fbx`)**:
  - [ ] **F5-01a** `[arch: std]`: Definir `SkeletonAsset` y `AnimationClip` e implementar extracción desde `fastgltf` + test headless evaluando pose en $t = 0.5s$ sin NaNs.
  - [ ] **F5-01b** `[direct]`: Implementar extracción desde `ufbx` al formato interno unificado + test headless en $t = 0.5s$ sin NaNs.
- [ ] **F5-02 — Skinning en GPU** `[arch: std]`: Atributos `JOINTS_0`/`WEIGHTS_0`, matrices de huesos en SSBO y skinning en Vertex Shader. *DoD:* Personaje animado corriendo en PC y móvil.
- [ ] **F5-03 — Base del Sistema de Partículas (`.psy`)**:
  - [ ] **F5-03a** `[arch: deep]` `[asan]`: Implementar loader `.psy` y estructura de datos SoA del simulador de partículas (sin asignaciones por frame).
  - [ ] **F5-03b** `[direct]`: Implementar pase de render instanciado/billboard en el `RenderGraph` con emisor `.psy` de prueba.
- [ ] **F5-04 — Frustum Culling y Optimización Móvil**:
  - [ ] **F5-04a** `[direct]`: Frustum Culling en CPU (SIMD-friendly sobre array contiguo de AABBs) + test headless.
  - [ ] **F5-04b** `[direct]`: Soporte de texturas comprimidas en RHI/loader (BC7 en PC, ASTC en móvil).
  - [ ] **F5-04c** `[direct]` `[asan]`: Panel de métricas en ImGui (draw calls, triángulos, tiempos de pase). *DoD:* Reducción medible de draw calls al girar la cámara fuera de la escena.

## Fase 6: Destrucción de Entornos (2.5D + Pre-Fracturados) y Pathfinding Dinámico
- [ ] **F6-01 — Terreno Deformable 2.5D (Heightmap + Colisión)**:
  - [ ] **F6-01a** `[arch: std]` `[asan]`: Grid contiguo de alturas (`HeightmapField`), operaciones de deformación (cráteres/excavación) y seguimiento de *dirty chunks* + test headless de consulta de altura y normal.
  - [ ] **F6-01b** `[direct]`: Actualización incremental del *vertex buffer* / *displacement* en el `RenderGraph` (solo chunks sucios) y colisión contra el heightmap en `PhysicsWorld`.
- [ ] **F6-02 — Pathfinding Dinámico (Flow Fields / Grid de Costes)**:
  - [ ] **F6-02a** `[arch: deep]` `[asan]`: Mapa de costes sincronizado con el heightmap y obstáculos estáticos/destructibles + generador de *Integration Field* y *Flow Field* (Dijkstra/BFS en array plano sin asignaciones por frame). *DoD:* Test headless verifica que al abrir un hueco o crear un cráter las rutas se actualizan y los agentes flanquean.
  - [ ] **F6-02b** `[direct]`: Componente `NavAgent` en ECS + sistema de *steering* básico y visualización del Flow Field en el Debug Renderer (`F4-05b`).
- [ ] **F6-03 — Props Pre-Fracturados (Destrucción en Runtime)**:
  - [ ] **F6-03a** `[arch: std]`: Asset/componente `DestructibleProp` (malla intacta + sub-chunks pre-fracturados) con transición vía `CommandBuffer` diferido al superar el umbral de daño (desactiva intacto, instancia fragmentos con `PhysicsBodyHandle` en capa de escombros e impulso radial).
  - [ ] **F6-03b** `[direct]` `[asan]`: Notificación al mapa de costes del pathfinding (liberar celdas bloqueadas al romperse un muro) + reciclaje/despawn de escombros por tiempo para mantener el presupuesto de cuerpos rígidos.