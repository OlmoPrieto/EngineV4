# Arquitectura del Motor 3D — Índice Maestro
<!-- ARCH_INDEX_MARKER -->

> **Regla para agentes IA (`@architect`, `@architect_deep`, `@cpp_dev`, `@qa_agent`):**
> Este archivo es un **índice ligero**. NO vuelques especificaciones completas aquí.
> Lee primero este índice y abre **únicamente los 1–2 archivos de `docs/arch/`** estrictamente relevantes para la tarea actual.
> Documenta nuevas decisiones de diseño en el archivo correspondiente de `docs/arch/<fase>.md` (y añade una fila a la tabla solo si creas un módulo nuevo).

## Principios Core (DOD)
- **Handles Generacionales (`Handle<T>`):** `uint32_t` (20 bits índice, 12 bits generación). Prohibido usar punteros crudos o `std::shared_ptr` para referenciar entidades, recursos GPU, assets o cuerpos físicos.
- **ECS (Sparse Set):** Almacenamiento contiguo por tipo de componente, inserción/borrado $O(1)$ y *Command Buffer* diferido para cambios estructurales al final de cada fase.
- **Subsistemas desacoplados:** El ECS solo guarda handles (`MeshHandle`, `MaterialHandle`, `PhysicsBodyHandle`, `ParticleEmitterHandle`, `AudioSourceHandle`). Los datos pesados viven en pools SoA dentro de cada subsistema.
- **Comunicación:** Colas de eventos planas por frame (`EventQueue<T>`) sin callbacks virtuales ni herencia profunda.

## Render (Vulkan + Metal)
- **Coordenadas y Profundidad:** Right-Handed, Y-Up, Reverse-Z (`D32_SFLOAT`, near = 1.0, far = 0.0).
- **Bindless:** Tabla global de descriptores de texturas (Descriptor Indexing en Vulkan / Argument Buffers Tier 2 en Metal) indexada por `uint32_t` desde shaders y materiales.
- **Render Graph ligero:** Declaración de pases (Shadow, Main PBR, Offscreen Viewport, ImGui) con dependencias de lectura/escritura para generar barreras (`vkCmdPipelineBarrier`) y *load/store ops* automáticamente.

## Mapa de Módulos (`docs/arch/`)

| Archivo | Fase / Dominio | Contenido principal | Secciones |
| :--- | :--- | :--- | :---: |
| [`docs/arch/00_core_rhi.md`](arch/00_core_rhi.md) | Fase 0 — Cimientos DOD, Matemáticas, Contenedores y RHI Moderno | `core::math`, `Handle<T>`, `CResourcePool`, `CEventQueue`, RHI 3D (Reverse-Z), Bindless y `CRenderGraph`. | 5 |
| [`docs/arch/01_ecs_assets.md`](arch/01_ecs_assets.md) | Fase 1 — Sparse Set ECS, Escena y Pipeline de Assets | `CRegistry`, `CSparseSet`, `CCommandBuffer`, `Transform`, `CAssetManager`, mallas (OBJ/glTF/FBX), `.mat` y texturas Bindless. | 3 |
| [`docs/arch/02_editor_viewport.md`](arch/02_editor_viewport.md) | Fase 2 — Editor Dear ImGui y Viewport Offscreen | Pase ImGui, `CViewport` offscreen redimensionable con borrado diferido, paneles, gizmos y serialización. | 1 |
| [`docs/arch/03_pbr_shadows.md`](arch/03_pbr_shadows.md) | Fase 3 — Iluminación PBR y Sombras Direccionales | Pase PBR Metallic-Roughness, luces en SSBO, Shadow Mapping Reverse-Z y barreras `DEPTH_ATTACHMENT -> SHADER_READ`. | 1 |
| [`docs/arch/04_physics.md`](arch/04_physics.md) | Fase 4 — Físicas y Colisiones Custom (DOD) | `CDynamicBVH`, Narrowphase, GJK, EPA, `CRigidBodyPool` SoA, `CContactSolver` PGS/NGS, raycasts y capsule sweeps. | 7 |
| [`docs/arch/05_jobs_skinning.md`](arch/05_jobs_skinning.md) | Fase 5 — Job System, Paralelismo Determinista y Skinning GPU | `CJobSystem` lock-free, `CCommandBuffer` por worker, paralelización de transforms/BVH, `SkeletonAsset`, `AnimationClip` y GPU Skinning. | 4 |
| [`docs/arch/06_psy_particles.md`](arch/06_psy_particles.md) | Fase 6 — Sistema de Partículas PSY (`.psy`) | `CChannelStore` SoA 64B, compactación dual, tick de 7 pasos, `.psy` + LUTs HDR + Hot-Reload, emisores, Bytecode VM, Vertex Pulling, Sub-Emitters, Warmup y Frustum Culling SIMD. | 7 |
| [`docs/arch/phase7.md`](arch/phase7.md) | Fase 7 — Capa de Aplicación de Juego y Runtime de Producción | `CInputSystem` + `user_settings.json`, Audio 3D `miniaudio` + buses, `CPrefabAsset` + PIE, UI In-Game SDF/MSDF (2D/3D XR) e `IGameApp` / `CSceneManager`. | 6 |
| [`docs/arch/phase8.md`](arch/phase8.md) | Fase 8 — Binarización Estándar, `engine_cooker`, `.pak` y Preset `shipping` | `AssetBinaryHeader` + `CAssetCodecRegistry`, codecs `.meshb`..`game.bin`, `engine_cooker` incremental (`IPlatformCookerTarget`), `.pak` + `CVirtualFileSystem` (`ma_vfs`) y guards `shipping`. | 5 |

### Próximos módulos reservados
- `docs/arch/07_destruction_nav.md` — Fase 7 — Terreno deformable 2.5D, Flow Fields y props pre-fracturados (pendiente).
- `docs/arch/08_cooker_pak.md` — Fase 8 — Formato binario estándar, `engine_cooker`, `.pak` y preset `shipping` (pendiente).

## Compilación del documento maestro
Para unificar las invariantes globales y todos los módulos en `docs/FULL_ARCHITECTURE.md` (archivo ignorado en Git para no inflar el contexto de los agentes):
```bash
python3 scripts/arch_docs.py merge
```
