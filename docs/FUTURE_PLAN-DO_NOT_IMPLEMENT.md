# FUTURE_PLAN — Roadmap de Producción y Gráficos Avanzados (NO IMPLEMENTAR)

> **ADVERTENCIA PARA AGENTES IA (`@architect`, `@architect_deep`, `@cpp_dev`, `@qa_agent`):**
> **NO implementar ninguna tarea ni preparar código especulativo de este documento.**
> Este archivo es exclusivamente un *backlog* de referencia para futuras versiones de **EngineV4** una vez completadas las fases activas de `PLAN.md`. Ignorar por completo durante la ejecución del plan activo salvo instrucción explícita del usuario.

> **Etiquetas de enrutado y verificación:**
> - `[direct]`: Sin arquitecto; implementación directa con `@cpp_dev` y verificación con `@qa_agent`.
> - `[arch: std]`: Diseño previo de headers `.h` con `@architect` (modelo estándar).
> - `[arch: deep]`: Diseño previo de headers `.h` con `@architect_deep` (modelo superior, 1 solo turno).
> - `[asan]`: Ejecutar `cmake --build --preset debug-asan --target <Target>` y `ctest --preset debug-asan -R "<Patron>"` además del preset `debug` (hitos críticos de memoria y cierre de fase).

---

## Fase 1: Capa de Aplicación de Juego y Runtime de Producción (Prioridad Máxima)

*Desbloquea la creación de juegos completos sobre EngineV4 separando el motor (`engine_core` + runtime) de cada proyecto de juego (`games/<juego>/`), permitiendo encadenar escenas, gestionar estados, entradas, UI jugable, prefabs y audio.*

- [ ] **F1-01 — Arquitectura de Aplicación de Juego (`IGameApp`), `game.json` y `CSceneManager`**:
  - [ ] **F1-01a** `[arch: deep]` `[asan]`: Definir la interfaz `IGameApp` (`OnInit`, `OnFixedUpdate`, `OnUpdate`, `OnRenderUI`, `OnShutdown`), el manifiesto raíz `game.json` (escena de arranque, catálogo de escenas por ID, preset gráfico por defecto, mapa de controles y versión de guardado) y `CGameStateMachine` (Menú, Carga, Gameplay, Pausa, Game Over) con estado persistente entre escenas independiente del `CRegistry` de nivel. *DoD:* Test headless arrancando una app de prueba desde `game.json` y recorriendo transiciones completas de estado sin fugas bajo ASan.
  - [ ] **F1-01b** `[arch: std]` `[asan]`: Implementar `CSceneManager` para carga, descarga y transición limpia de escenas `.scene`/`.sceneb` (limpieza determinista de `CRegistry`, `CPhysicsWorld` y `ParticleSystemInstance` activos, más soporte de pantalla de carga asíncrona sobre `CAssetManager`). *DoD:* Test headless encadenando 10 cambios de escena consecutivos verificando 0 entidades huérfanas, 0 fugas y restauración limpia de memoria.
  - [ ] **F1-01c** `[direct]`: Crear plantilla de proyecto de juego en `games/template_game/` (target CMake independiente enlazando contra el motor, `GAME_SPEC.md` y `game.json` de ejemplo) para que cualquier juego nuevo se monte sin modificar `engine_core`. *DoD:* El target `template_game` compila, arranca en `boot_scene` y cambia a una segunda escena mediante evento de gameplay.

- [ ] **F1-02 — Input System por Acciones (*Action Mapping*)**:
  - [ ] **F1-02a** `[arch: std]` `[asan]`: Implementar `CInputSystem` desacoplado de plataforma (teclado, ratón, gamepad y táctil móvil) con acciones lógicas digitales y analógicas (`"Move"`, `"Look"`, `"Fire"`, `"Jump"`, `"Interact"`), *deadzones*, sensibilidad, inversión de ejes y contextos apilables (`Editor`, `Gameplay`, `Menu`, `Paused`). *DoD:* Test headless inyectando eventos sintéticos de teclado/gamepad/táctil verificando disparo de acciones, consumo por contexto y ausencia de estados atascados al cambiar de foco.
  - [ ] **F1-02b** `[direct]`: Serialización JSON de *bindings* por defecto y reasignación en caliente guardada en perfil de usuario (`user_settings.json`). *DoD:* Test headless de *round-trip* de *bindings* personalizados y restauración a valores de fábrica.

- [ ] **F1-03 — Sistema de Prefabs (`.prefab`) y Play-In-Editor (PIE)**:
  - [ ] **F1-03a** `[arch: std]` `[asan]`: Implementar `CPrefabAsset` (serialización e instanciación rápida de sub-jerarquías ECS con remapeo de `Entity` y `Transform` padre/hijo) integrado en `CAssetManager` y listo para spawnear en runtime vía `CCommandBuffer`. *DoD:* Test headless instanciando 500 prefabs jerárquicos con componentes de física/render/partículas y destruyéndolos sin fugas ni referencias rotas.
  - [ ] **F1-03b** `[direct]` `[asan]`: Implementar **Play-In-Editor (PIE)** aprovechando `CSceneSerializer` para hacer *snapshot* en memoria del `CRegistry` al pulsar *Play* y restaurar el estado exacto al pulsar *Stop*, además de arrastrar `.prefab` al viewport desde el editor. *DoD:* Test headless de ciclo *Edit → Play → Mutación de entidades → Stop* comprobando paridad exacta del estado restaurado.

- [ ] **F1-04 — UI In-Game (HUD) Independiente de Dear ImGui**:
  - [ ] **F1-04a** `[arch: deep]` `[asan]`: Diseñar e implementar un pase 2D dedicado al final de `CRenderGraph` (GLSL + MSL, *batching* en SSBO/Vertex Pulling, *anchoring* responsive por resolución/aspect ratio y texto con fuentes SDF/MSDF) para menús, HUD, barras y botones táctiles en móvil. *DoD:* Menú principal y HUD básico renderizando en Vulkan y Metal sin depender de Dear ImGui (compatible con build `shipping`).
  - [ ] **F1-04b** `[direct]`: Implementar navegación de UI por ratón, teclado, gamepad y toque móvil conectada al contexto `Menu` de `CInputSystem`. *DoD:* Test headless de navegación de foco, *hover* y activación de botones/sliders con los 3 métodos de entrada.

- [ ] **F1-05 — Audio Espacial 3D (`miniaudio`)**:
  - [ ] **F1-05a** `[arch: std]` `[asan]`: Sustituir `NullAudioBackend` integrando `miniaudio` (single-header C, compatible con `-fno-exceptions` y `-fno-rtti`) con mezclador por buses (`Master`, `SFX`, `Music`, `UI`, `Voice`) y *streaming* para música larga. *DoD:* Test headless de inicialización en dispositivo nulo, control de volumen por bus y reproducción/parada limpia bajo ASan.
  - [ ] **F1-05b** `[direct]`: Integrar componentes ECS `AudioSource` y `AudioListener` sincronizados con `Transform` (atenuación 3D por distancia, *panning* estéreo y *pooling* de voces). *DoD:* Test headless verificando atenuación y liberación automática de voces al destruir entidades.

---

## Fase 2: Configuración Gráfica Extrema, Presets y Persistencia de Usuario

*Sistema exhaustivo de configuración gráfica que expone prácticamente todos los parámetros del motor, con presets por plataforma (`Mobile_Potato`, `Mobile_Low`, `Mobile_High`, `PC_Low`, `PC_Medium`, `PC_High`, `PC_Ultra`, `Custom`), aplicación en caliente en `CRenderGraph` y persistencia fuera del `.pak`.*

- [ ] **F2-01 — Arquitectura de `SGraphicsSettings`, Presets y Persistencia**:
  - [ ] **F2-01a** `[arch: deep]` `[asan]`: Definir `SGraphicsSettings` (struct plano y versionado) cubriendo todas las categorías del motor:
    - **Pantalla y Frame Pacing:** modo de ventana (`Windowed`, `Borderless`, `Fullscreen`), resolución de salida, `fRenderScale` (`0.35`–`2.0` *supersampling*), `ePresentMode` (`Immediate`, `VSync`, `Mailbox`), `uMaxFps` (`30`/`60`/`90`/`120`/`144`/`0` ilimitado) y `uFramesInFlight` (`2`/`3`).
    - **Sombras:** activación global, resolución del *Shadow Map* (`512`/`1024`/`2048`/`4096`), número de cascadas CSM (`1`–`4`), distancia máxima de sombras, modo de filtrado (`Hard`, `PCF 3x3`, `PCF 5x5`), *normal/depth bias* y sombras en partículas/props.
    - **Iluminación PBR e IBL:** calidad de IBL (`Off`, `DiffuseOnly`, `Full`), intensidad ambiental, límite máximo de luces puntuales activas (`8`/`16`/`32`/`64`/Clustered) y distancia de *culling* de luces.
    - **Oclusión Ambiental (SSAO/GTAO):** modo (`Off`, `SSAO`, `GTAO`), resolución (`Half`, `Full`), muestras por píxel (`4`/`8`/`16`/`32`), radio, intensidad y calidad de *bilateral blur*.
    - **Post-Procesado:** pipeline HDR (`RGBA16F` vs SDR rápido), *Tone Mapper* (`None`, `Reinhard`, `ACES`, `AgX`), exposición/gamma, *Bloom* (`Off`/`Low`/`High`, umbral, intensidad, nº de mips), Antialiasing (`Off`, `FXAA`, `SMAA`, `MSAA 2x/4x`), niebla de distancia/altura y *vignette*/*sharpening*.
    - **Texturas y Geometría:** nivel de *Mip Bias* (`Full`/`Half`/`Quarter`), filtrado anisotrópico (`1x`/`2x`/`4x`/`8x`/`16x`), multiplicador de distancia de *Frustum Culling*/LOD y calidad de *skinning* (evaluación completa vs reducida a distancia).
    - **Partículas (`PSY`):** escala global de presupuesto (`0.25`–`2.0`), límite máximo de partículas activas, *Soft Particles* (`On`/`Off`), calidad de *sorting* de transparencias, *Particle Cutouts* (`On`/`Off`), *Lit Particles* (`On`/`Off`) y resolución de *ribbons*.
    - **Físicas y Telemetría (avanzado):** substeps máximos de `CPhysicsWorld`, límite de escombros activos (Fase 7) y *overlay* de FPS/frame-time.
    - Implementar serialización JSON con validación de rangos (*clamping* seguro), perfiles de solo lectura (`assets/config/graphics_presets.json`), detección automática de perfil inicial por plataforma y guardado de *overrides* en `user_settings.json` en la carpeta de datos de usuario del SO (fuera del `.pak`). *DoD:* Test headless de *round-trip* de todos los campos, *clamping* ante valores corruptos y fusión `Preset + UserOverrides`.
  - [ ] **F2-01b** `[arch: std]` `[asan]`: Implementar `CGraphicsConfigSystem` con *dirty flags* granulares por subsistema (`SwapchainDirty`, `ViewportDirty`, `ShadowsDirty`, `RenderGraphDirty`, `ParticlesDirty`, `TexturesDirty`) para que cambiar cualquier opción en caliente solo recree los recursos estrictamente afectados (sin reiniciar la app ni provocar fugas en recursos diferidos). *DoD:* Test headless simulando cambios masivos entre todos los presets y *toggles* individuales verificando reconstrucción selectiva y 0 fugas bajo ASan.
  - [ ] **F2-01c** `[direct]`: Exponer el selector completo de configuración gráfica tanto en un panel de Dear ImGui (Editor) como en el menú de opciones In-Game (`F1-04`), con pestañas por categoría, modo *Básico* (selector de preset) y modo *Extremo/Avanzado* (todos los controles individuales), botón *Aplicar/Revertir* con temporizador de seguridad para resolución y vista previa en vivo del impacto en FPS/memoria. *DoD:* Cambio en vivo de presets y parámetros individuales en Vulkan y Metal sin crashes ni artefactos de *swapchain*.

---

## Fase 3: Calidad Visual Core — HDR, IBL y Post-Procesado

*El mayor salto visual sobre el pase PBR de `F3-01` y las partículas HDR de `F6-01c`. Todo gobernado dinámicamente por `SGraphicsSettings`.*

- [ ] **F3-01 — Pipeline HDR (`RGBA16F`) y Post-Procesado en `CRenderGraph`**:
  - [ ] **F3-01a** `[arch: deep]`: Migrar el color attachment principal de `CViewport` a `RGBA16F` (con fallback opcional a SDR según `SGraphicsSettings`) e implementar el pase final de Post-Procesado (GLSL + MSL) con *Tone Mapping* seleccionable (`ACES`, `AgX`, `Reinhard`), control de exposición y conversión lineal $\to$ sRGB. *DoD:* Escena con luces y partículas HDR renderizando sin *clipping* duro en Vulkan y Metal.
  - [ ] **F3-01b** `[direct]`: Implementar *Bloom* físico en `CRenderGraph` (cadena de *downsample*/*upsample* en mipmaps con filtro de Karis para evitar *fireflies*), *Fog* exponencial/altura y pase opcional de Antialiasing en espacio de pantalla (`FXAA`/`SMAA`). *DoD:* Todos los pases se activan y omiten limpiamente según `SGraphicsSettings` sin asignar *render targets* cuando están desactivados.

- [ ] **F3-02 — Image-Based Lighting (IBL) y Skybox**:
  - [ ] **F3-02a** `[arch: deep]` `[asan]`: Implementar carga/generación de *Environment Cubemap* (`.hdr`/`.ktx`), *Irradiance Map* (difuso ambiental), *Prefiltered Environment Map* (especular por rugosidad) y *BRDF Integration LUT*, registrados directamente en la tabla Bindless global. *DoD:* Test headless validando generación/carga de LUTs y cubemaps y su ciclo de vida Bindless bajo ASan.
  - [ ] **F3-02b** `[direct]`: Integrar muestreo IBL en los shaders PBR (GLSL + MSL) y añadir pase de *Skybox* con Reverse-Z (`z = 0.0`). *DoD:* Materiales metálicos y dieléctricos reflejan correctamente el entorno en Vulkan y Metal respetando el nivel de calidad IBL de `SGraphicsSettings`.

---

## Fase 4: Sombras Avanzadas (CSM) y Oclusión Ambiental (SSAO / GTAO)

*Mejora de profundidad espacial y calidad de sombreado en escenarios grandes, con escalabilidad configurable para móvil y PC.*

- [ ] **F4-01 — Cascaded Shadow Maps (CSM)**:
  - [ ] **F4-01a** `[arch: deep]`: Evolucionar el pase de `ShadowPass` a un `Texture2DArray` de 1 a 4 cascadas (configurable vía `SGraphicsSettings`) con partición logarítmica-lineal del frustum y *texel snapping* para eliminar el *shadow shimmering* al mover la cámara. *DoD:* Test headless verificando matrices de cascadas, partición Reverse-Z y estabilidad de *texel snapping*.
  - [ ] **F4-01b** `[direct]`: Actualizar shaders PBR (GLSL + MSL) para selección de cascada, *blending* suave entre bordes de cascada y modo de filtrado seleccionable (`Hard`, `PCF 3x3`, `PCF 5x5`). *DoD:* Escenario extenso con sombras nítidas de cerca y estables a distancia en Vulkan y Metal.

- [ ] **F4-02 — Oclusión Ambiental en Espacio de Pantalla (SSAO / GTAO)**:
  - [ ] **F4-02a** `[arch: deep]`: Implementar pase de SSAO/GTAO en `CRenderGraph` (GLSL + MSL) leyendo el *Depth Buffer* Reverse-Z (y normales reconstruidas o de *pre-pass*) con soporte de resolución completa o media (`Half-Res`) y pase de *bilateral blur* consciente de profundidad. *DoD:* Sombreado de contacto visible en esquinas y bases de objetos en Vulkan y Metal, con *toggle* limpio desde `SGraphicsSettings`.

---

## Fase 5: Workflow de Iteración — Hot-Reloading Completo

*Acelera el desarrollo visual en builds de Editor aprovechando los `Handle<T>` generacionales de `CAssetManager` (nota: `.psy` ya dispone de Hot-Reload desde `F6-01c`).*

- [ ] **F5-01 — Hot-Reload de Shaders, Materiales y Texturas**:
  - [ ] **F5-01a** `[arch: std]` `[asan]`: Implementar `CFileWatcher` multiplataforma (solo en builds de Editor, excluido en `shipping`) vigilando marcas de tiempo en `assets/` para recargar `.mat`, texturas y recompilar shaders GLSL/MSL en caliente con *rollback* seguro ante errores de sintaxis. *DoD:* Test headless modificando un `.mat` y un shader inválido/válido verificando *rollback* sin crash y actualización del recurso sin invalidar handles.

---

## Fase 6: Compute Shaders, Clustered Forward+ y GPU-Driven Rendering

*Escalabilidad masiva en número de luces y draw calls mediante ampliación del RHI con Compute Pipelines e Indirect Drawing.*

- [ ] **F6-01 — Ampliación del RHI: Compute Pipelines y `DrawIndexedIndirect`**:
  - [ ] **F6-01a** `[arch: deep]` `[asan]`: Exponer `ComputePipeline`, `Dispatch` / `DispatchIndirect`, pases de cómputo en `CRenderGraph` (con barreras `COMPUTE <-> GRAPHICS`) y `DrawIndexedIndirect` en Vulkan y Metal. *DoD:* Test de integración ejecutando un Compute Shader que rellena un buffer indirecto consumido por un pase gráfico en ambos backends.

- [ ] **F6-02 — Clustered Forward+ (Miles de Luces Dinámicas)**:
  - [ ] **F6-02a** `[arch: deep]`: Implementar división del frustum en *clusters* 3D y *light culling* por *cluster* en *Compute Shader* (GLSL + MSL), integrándolo con el pase PBR para escalar más allá del límite de 64 luces puntuales/spot. *DoD:* Escena de estrés con >500 luces dinámicas manteniendo frame-time estable en Vulkan y Metal.

- [ ] **F6-03 — GPU-Driven Culling y Hi-Z Occlusion**:
  - [ ] **F6-03a** `[arch: deep]`: Mover el *Frustum Culling* a *Compute Shader*, generar pirámide *Hi-Z* desde el Depth Reverse-Z para *Occlusion Culling* y emitir la escena mediante buffers `DrawIndexedIndirect`. *DoD:* Reducción medible de *draw calls* y triángulos procesados en escenas densas frente al culling en CPU.

---

## Fase 7: Frontera AAA / Experimental (Solo bajo demanda)

*Tecnologías de alto coste de ingeniería o que alteran contratos estructurales del motor. Evaluar únicamente si un juego concreto las exige.*

- [ ] **F7-01 — Iluminación Global Dinámica (DDGI / Radiance Cascades)** `[arch: deep]`: Rebote de luz difusa en tiempo real sin *ray tracing* por hardware mediante volumen de sondas/cascadas en *Compute Shaders* dentro de `CRenderGraph`.
- [ ] **F7-02 — Mesh Shaders / Meshlets** `[arch: deep]`: Geometría dividida en *clusters* de 64–128 triángulos con *culling* por triángulo (impacto alto en `MeshAsset`, importadores y compatibilidad con GPUs antiguas).
- [ ] **F7-03 — Scripting Embebido (Lua / AngelScript)** `[arch: std]`: Iteración de gameplay sin recompilar C++ apoyándose en la reflexión ECS (innecesario si el gameplay se desarrolla en C++).
- [ ] **F7-04 — Networking y Rollback ECS** `[arch: deep]` `[asan]`: Multijugador con replicación de estado o predicción de cliente exigiendo determinismo estricto y serialización completa de físicas y gameplay por *tick*.