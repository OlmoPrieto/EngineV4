# Plan de Implementación — Motor 3D Propio

> **Etiquetas de enrutado de arquitectura:**
> - `[direct]`: Sin arquitecto; implementación directa con `@cpp_dev` y verificación con `@qa_agent`.
> - `[arch: std]`: Diseño previo de headers `.h` con `@architect` (modelo estándar).
> - `[arch: deep]`: Diseño previo de headers `.h` con `@architect_deep` (modelo superior, 1 solo turno).

## Fase 0: Cimientos DOD, Handles y RHI Moderno (Vulkan + Metal)
- [x] **F0-01 — Librería matemática 3D (`core/math`)**: `Vec2`, `Vec3`, `Vec4`, `Mat4`, `Quat`, `AABB`, `Frustum`, proyección perspectiva Reverse-Z (Right-Handed). *DoD:* Tests unitarios pasando (inversas, slerp, planos de frustum).
- [x] **F0-02 — Handles Generacionales y Pool de Recursos (`core/containers`)**: Implementar `Handle<T>`, `ResourcePool<T>` (array denso + generaciones) y `EventQueue<T>`. *DoD:* Tests unitarios de creación, reciclaje de slots y detección de *use-after-free* por generación inválida.
- [x] **F0-03 — RHI 3D: Depth Buffer, Culling y Buffers**: Añadir a Vulkan y Metal soporte para `D32_SFLOAT` (Reverse-Z, `GREATER_OR_EQUAL`), *backface culling* (CCW) y ring-buffers para Vertex/Index/Storage Buffers. *DoD:* Compila sin errores de Validation Layers en Vulkan/Metal.
- [x] **F0-04 — Infraestructura Bindless**: Implementar tabla global de texturas en Vulkan (*Descriptor Indexing*) y Metal (*Argument Buffers*) devolviendo un `uint32_t bindlessIndex` por textura. *DoD:* Shader muestrea 2 texturas distintas en el mismo draw call usando solo sus índices enteros.
- [x] **F0-05 — Render Graph ligero**: Implementar `RenderGraph` minimalista con declaración de recursos transitorios/externos, pases (lectura/escritura) y emisión automática de barreras (Vulkan) y *render pass descriptors* (Metal). *DoD:* Test unitario de orden topológico + render de un cubo 3D con cámara orbital pasando por el Render Graph.

## Fase 1: Sparse Set ECS y Pipeline de Assets
- [x] **F1-01 — Sparse Set ECS y Command Buffer**: Implementar `Registry` basado en Sparse Sets, vistas multi-componente (`view<A, B>()`), `CommandBuffer` diferido y metadatos mínimos de reflexión por componente (para serialización e inspector). *DoD:* Tests unitarios de iteración, borrado diferido y rendimiento con 10.000 entidades.
- [x] **F1-02 — Jerarquía de Transforms y Stubs de Audio/Partículas**: Implementar `Transform` (local/global + *dirty flags* propagados por profundidad), `MeshRenderer`, y definir los tipos base/stubs de `ParticleEmitter` (`.psy`) y `AudioSource`/`AudioListener` (`IAudioBackend` nulo). *DoD:* Tests unitarios de propagación padre-hijo y registro correcto de todos los componentes.
- [x] **F1-03 — AssetManager e Interfaz de Importación**: Crear `AssetManager` con `AssetID`, caché por handle y registro modular de loaders por extensión (`.gltf`/`.glb`, `.fbx`, `.obj`, `.mat`, `.psy`). *DoD:* Test headless registra loaders mock y resuelve/descarga assets por handle.
- [x] **F1-04 — Importadores de Mallas (`.gltf`, `.fbx`, `.obj`)**: Integrar `fastgltf`, `ufbx` y `tinyobjloader` vía CMake `FetchContent`, normalizando todos a `MeshAsset` (`pos`, `normal`, `tangent`, `uv`, índices `uint32_t`, `AABB` local). *DoD:* Test headless carga un `.glb`, un `.fbx` y un `.obj` de prueba validando vértices, tangentes y AABB.
  - [x] **F1-04a**: Integrar `fastgltf`, `ufbx` y `tinyobjloader` vía CMake `FetchContent` y definir `MeshAsset` (`pos`, `normal`, `tangent`, `uv`, índices `uint32_t`, `AABB` local).
  - [x] **F1-04b**: Implementar importadores `.obj` (`tinyobjloader`) y `.gltf`/`.glb` (`fastgltf`) + test headless validando vértices, tangentes y AABB.
  - [x] **F1-04c** `[direct]`: Implementar importador `.fbx` (`ufbx`) normalizado a `MeshAsset` + test headless.
- [x] **F1-05 — Asset de Material Custom (`.mat`) y Texturas**: Definir el esquema JSON de `.mat` (albedo, metallic, roughness, normal, emissive, factores escalares, alpha mode), loader de texturas (`stb_image` + mipmaps) y subida a tabla Bindless. *DoD:* Malla cargada desde `.fbx` o `.obj` renderizada aplicando un archivo `.mat` custom.
  - [x] **F1-05a** `[direct]`: Definir el esquema JSON de `.mat` (albedo, metallic, roughness, normal, emissive, factores escalares, alpha mode) y su loader.
  - [x] **F1-05b** `[direct]`: Implementar loader de texturas (`stb_image` + mipmaps), subida a tabla Bindless y validación renderizando una malla `.fbx` o `.obj` con un `.mat` custom.

## Fase 2: Editor Mínimo Viable (Dear ImGui + ImGuizmo)
- [x] **F2-01 — Pase de Dear ImGui en el Render Graph** `[direct]`: Integrar Dear ImGui (docking) como pase final del `RenderGraph` sobre Vulkan y Metal. *DoD:* Ventana de demo renderizando sin interferir con el pase 3D.
- [x] **F2-02 — Viewport Offscreen** `[arch: std]`: Configurar el pase 3D del `RenderGraph` para escribir a una textura `Color + Depth` redimensionable e inyectarla en una ventana de ImGui. *DoD:* Redimensionar el viewport reconstruye targets y actualiza la cámara sin fugas ni crashes.
- [ ] **F2-03 — Jerarquía, Inspector, Editor de `.mat` y Gizmos**: Paneles de Jerarquía, Inspector automático por reflexión de componentes (incluyendo selector de `.mat` y edición en vivo con guardado a disco) e **ImGuizmo** (Trasladar/Rotar/Escalar). *DoD:* Editar un `.mat` o mover un gizmo actualiza el render en tiempo real.
  - [ ] **F2-03a** `[direct]`: Paneles de Jerarquía e Inspector automático por reflexión de componentes.
  - [ ] **F2-03b** `[direct]`: Selector de `.mat` y editor de `.mat` en vivo con guardado a disco.
  - [ ] **F2-03c** `[direct]`: Integración de **ImGuizmo** (Trasladar/Rotar/Escalar) actualizando el render en tiempo real.
- [ ] **F2-04 — Raycast Picking y Serialización de Escenas** `[direct]`: Selección de entidades por rayo desde el viewport contra AABB + guardado/carga de escenas ECS en JSON (incluyendo referencias a `.mat`, `.psy` y stubs de audio). *DoD:* Test unitario serializa y deserializa una escena completa con igualdad exacta.

## Fase 3: Iluminación PBR y Sombras (sobre Render Graph)
- [ ] **F3-01 — Pase PBR Metallic-Roughness (GLSL + MSL)** `[direct]`: BRDF Cook-Torrance (GGX, Schlick-Fresnel, Smith) leyendo parámetros de un SSBO de materiales y texturas vía índices Bindless. *DoD:* Esferas con distintos `.mat` responden correctamente a luz direccional.
- [ ] **F3-02 — Sistema de Luces (Direccional + Puntuales)** `[direct]`: Componente `Light` en ECS sincronizado a un SSBO global por frame (1 direccional + hasta 64 puntuales). *DoD:* Escena con múltiples luces puntuales corriendo a 60+ FPS.
- [ ] **F3-03 — Pase de Shadow Mapping**: Añadir pase de profundidad direccional al `RenderGraph` (las barreras de transición `DEPTH_ATTACHMENT -> SHADER_READ` las resuelve el grafo) con PCF 3x3 y *normal offset bias*. *DoD:* Sombras limpias sin *shadow acne* ni errores de sincronización en Vulkan/Metal.
  - [ ] **F3-03a** `[arch: deep]`: Añadir el pase de profundidad direccional al `RenderGraph` y verificar las barreras de transición `DEPTH_ATTACHMENT -> SHADER_READ` en Vulkan/Metal.
  - [ ] **F3-03b** `[direct]`: Integrar el muestreo del shadow map en shaders (PCF 3x3 y *normal offset bias*) validando sombras sin *shadow acne*.

## Fase 4: Físicas y Colisiones Custom (DOD / Headless-first)
- [ ] **F4-01 — Broadphase (Dynamic BVH en pool contiguo)** `[arch: std]`: BVH dinámico con *fat AABBs* usando índices enteros (sin punteros). *DoD:* Test headless con 1.000 AABBs coincide 100% con fuerza bruta $O(N^2)$.
- [ ] **F4-02 — Narrowphase de Primitivas** `[arch: std]`: Intersección y `ContactManifold` para Esfera, AABB y Cápsula. *DoD:* Batería de tests unitarios cubriendo casos límite.
- [ ] **F4-03 — GJK + EPA para Cascos Convexos**: Detección y profundidad de penetración para mallas convexas arbitrarias. *DoD:* Tests unitarios con cubos rotados y poliedros convexos.
  - [ ] **F4-03a** `[arch: deep]`: Implementar GJK para detección de intersección en cascos convexos + tests unitarios.
  - [ ] **F4-03b** `[arch: deep]`: Implementar EPA para profundidad de penetración + tests unitarios con cubos rotados y poliedros convexos.
- [ ] **F4-04 — Solver de Cuerpos Rígidos (SoA + Impulsos Secuenciales)**: Pool SoA de cuerpos rígidos, paso fijo `1/60s`, gravedad, restitución, fricción de Coulomb, Baumgarte y sincronización `PhysicsWorld <-> ECS Transform` vía `PhysicsBodyHandle`. *DoD:* Pila de 5 cajas estable tras 300 frames simulados.
  - [ ] **F4-04a** `[arch: deep]`: Pool SoA de cuerpos rígidos, paso fijo `1/60s`, gravedad y sincronización `PhysicsWorld <-> ECS Transform` vía `PhysicsBodyHandle`.
  - [ ] **F4-04b** `[arch: deep]`: Solver de impulsos secuenciales (restitución, fricción de Coulomb, Baumgarte) + test de pila de 5 cajas estable tras 300 frames simulados.
- [ ] **F4-05 — Raycasts, Sweeps y Debug Renderer** `[arch: std]`: Consultas de rayo/cápsula contra el BVH y pase de líneas debug en el `RenderGraph`. *DoD:* Cápsula caminando sobre suelo y rampas en el editor.

## Fase 5: Animación Esquelética y Sistema de Partículas (`.psy`)
- [ ] **F5-01 — Esqueletos y Clips (`.gltf` y `.fbx`)**: Extraer `SkeletonAsset` y `AnimationClip` desde `fastgltf` y `ufbx` a un formato interno unificado. *DoD:* Test headless evalúa la pose en $t = 0.5s$ sin NaNs en ambos formatos.
  - [ ] **F5-01a** `[arch: std]`: Definir `SkeletonAsset` y `AnimationClip` e implementar extracción desde `fastgltf` + test headless en $t = 0.5s$ sin NaNs.
  - [ ] **F5-01b** `[direct]`: Implementar extracción desde `ufbx` al formato interno unificado + test headless en $t = 0.5s$ sin NaNs.
- [ ] **F5-02 — Skinning en GPU** `[arch: std]`: Atributos `JOINTS_0`/`WEIGHTS_0`, matrices de huesos en SSBO y skinning en Vertex Shader. *DoD:* Personaje animado corriendo en PC y móvil.
- [ ] **F5-03 — Base del Sistema de Partículas (`.psy`)**: Implementar el loader y estructura de datos SoA del simulador de partículas leyendo archivos `.psy` (según la especificación que definas al llegar a esta fase) + pase de render instanciado/billboard en el `RenderGraph`. *DoD:* Emisor `.psy` de prueba renderizando miles de partículas sin asignaciones por frame.
  - [ ] **F5-03a** `[arch: deep]`: Implementar loader `.psy` y estructura de datos SoA del simulador de partículas (sin asignaciones por frame).
  - [ ] **F5-03b** `[direct]`: Implementar pase de render instanciado/billboard en el `RenderGraph` con emisor `.psy` de prueba.
- [ ] **F5-04 — Frustum Culling y Optimización Móvil** `[direct]`: Culling en CPU (SIMD-friendly sobre array contiguo de AABBs), soporte de texturas comprimidas (BC7 en PC, ASTC en móvil) y panel de métricas en ImGui. *DoD:* Reducción medible de draw calls al girar la cámara fuera de la escena.
